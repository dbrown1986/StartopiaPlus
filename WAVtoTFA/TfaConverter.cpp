#undef UNICODE
#undef _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

// ============================================================================
// 1. UI CONTROL IDS & GLOBALS
// ============================================================================
enum ControlID {
    IDC_EDIT_INPUT = 101,
    IDC_BTN_BROWSE_IN = 102,
    IDC_BTN_BROWSE_FOLDER = 103,
    IDC_EDIT_OUTPUT = 104,
    IDC_BTN_BROWSE_OUT = 105,
    IDC_RADIO_MUSIC = 106,
    IDC_RADIO_SFX = 107,
    IDC_BTN_CONVERT = 108,
    IDC_BTN_EXIT = 109,
    IDC_LBL_STATUS = 110,
    IDC_LBL_OUTPUT = 111,
    IDC_BTN_ABOUT = 112
};

HWND g_hEditInput = nullptr;
HWND g_hEditOutput = nullptr;
HWND g_hRadioMusic = nullptr;
HWND g_hRadioSfx = nullptr;
HWND g_hLblStatus = nullptr;
HWND g_hLblOutput = nullptr;
HFONT g_hFont = nullptr;

std::vector<std::string> g_batchFiles;

// ============================================================================
// 2. STARTOPIA .TFA HEADER & EXACT DAT_007B5244 (5 x 15 ENTRIES)
// ============================================================================
#pragma pack(push, 1)
struct TfaHeader22 {
    uint16_t wFormatTag;           // 0x00: Always 1 (WAVE_FORMAT_PCM)
    uint16_t nChannels;            // 0x02: 2 (Music/Stereo) or 1 (SFX/Mono)
    uint32_t nSamplesPerSec;       // 0x04: 22050
    uint32_t nAvgBytesPerSec;      // 0x08: 88200 (Stereo) or 44100 (Mono)
    uint16_t nBlockAlign;          // 0x0C: 4 (Stereo) or 2 (Mono)
    uint16_t wBitsPerSample;       // 0x0E: 16
    uint16_t cbSize;               // 0x10: 0
    uint32_t uncompressedPcmBytes; // 0x12: Uncompressed 16-bit PCM byte count
};
#pragma pack(pop)

static_assert(sizeof(TfaHeader22) == 22, "TfaHeader22 must be exactly 22 bytes");

// Exact 5 tables of 15 entries each (tableIdx * 15 + code, code in 0..14) from DAT_007B5244
static const int16_t kMuckyFootTables[5][15] = {
    // Table 0: Linear (-7..+7)
    { 0, 1, 2, 3, 4, 5, 6, 7, -7, -6, -5, -4, -3, -2, -1 },
    // Table 1: Exponential (-64..+64)
    { 0, 1, 2, 4, 8, 16, 32, 64, -64, -32, -16, -8, -4, -2, -1 },
    // Table 2: Coarse (-448..+448)
    { 0, 64, 128, 192, 256, 320, 384, 448, -448, -384, -320, -256, -192, -128, -64 },
    // Table 3: Fibonacci (-21..+21)
    { 0, 1, 2, 3, 5, 8, 13, 21, -1, -2, -3, -5, -8, -13, -21 },
    // Table 4: Companded (-11..+11)
    { 0, 1, 2, 7, 8, 9, 10, 11, -1, -2, -7, -8, -9, -10, -11 }
};

static inline int16_t Clamp16(int v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return static_cast<int16_t>(v);
}

// ============================================================================
// 3. LSB-FIRST BITSTREAM READER & WRITER (EXACT FUN_006D43C0 BIT ORDER)
// ============================================================================
class BitWriter {
public:
    std::vector<uint8_t> data;
    size_t bitPos = 0;

    void WriteBits(uint32_t value, int count) {
        for (int i = 0; i < count; ++i) {
            size_t byteIdx = bitPos >> 3;
            size_t bitIdx = bitPos & 7;
            if (byteIdx >= data.size()) {
                data.resize(byteIdx + 1, 0);
            }
            if ((value >> i) & 1u) {
                data[byteIdx] |= static_cast<uint8_t>(1u << bitIdx);
            }
            else {
                data[byteIdx] &= static_cast<uint8_t>(~(1u << bitIdx));
            }
            ++bitPos;
        }
    }

    void AlignToByte() {
        while (bitPos & 7) {
            WriteBits(0, 1);
        }
    }
};

class BitReader {
public:
    const uint8_t* data = nullptr;
    size_t sizeBytes = 0;
    size_t bitPos = 0;

    BitReader(const uint8_t* ptr, size_t sz) : data(ptr), sizeBytes(sz), bitPos(0) {}

    bool CanRead(size_t bits) const {
        return (bitPos + bits) <= (sizeBytes * 8);
    }

    uint32_t ReadBits(int count) {
        uint32_t out = 0;
        for (int i = 0; i < count; ++i) {
            size_t byteIdx = bitPos >> 3;
            size_t bitIdx = bitPos & 7;
            if (byteIdx < sizeBytes) {
                uint32_t bit = (data[byteIdx] >> bitIdx) & 1u;
                out |= (bit << i);
            }
            ++bitPos;
        }
        return out;
    }
};

// ============================================================================
// 4. EXACT MUCKY FOOT FUN_006D43C0 DECODER & BIT-EXACT ENCODER
// ============================================================================
struct MuckyFootChannelState {
    int16_t hist[4] = { 0, 0, 0, 0 }; // this + 0x10..0x16
    uint32_t pos = 0;              // this + 0x18 (ring buffer index 0..3)
    int zeroRun = 0;              // this + 0x1c
    int raw16Run = 0;              // this + 0x20
    uint32_t tableId = 0;              // this + 0x24 (0..4)
    int scale = 0x100;          // this + 0x28
    uint32_t shift = 0;              // this + 0x2c

    // Advances the 4-sample linear predictor ring buffer exactly as in FUN_006d43c0
    int16_t CommitSample(int16_t s) {
        hist[pos] = s;
        pos = (pos + 1u) & 3u;
        int16_t nextPred = static_cast<int16_t>(
            2 * static_cast<int>(hist[(pos - 1u) & 3u]) -
            static_cast<int>(hist[(pos - 2u) & 3u])
            );
        hist[pos] = nextPred;
        return s;
    }

    int16_t CurrentPred() const {
        return hist[pos];
    }
};

// Exact port of FUN_006d43c0(void* this, short* outSample)
static bool DecodeOneMuckyFootSample(BitReader& br, MuckyFootChannelState& st, int16_t& outSample) {
    int16_t pred = st.CurrentPred();

    if (st.zeroRun > 0) {
        st.zeroRun--;
        outSample = st.CommitSample(0);
        return true;
    }

    if (st.raw16Run > 0) {
        if (!br.CanRead(16)) return false;
        int16_t raw = static_cast<int16_t>(br.ReadBits(16));
        st.raw16Run--;
        outSample = st.CommitSample(raw);
        return true;
    }

    if (!br.CanRead(4)) return false;
    uint32_t nib = br.ReadBits(4);

    if (nib != 0x0Fu) {
        // Direct 4-bit table code (0..14) using active tableId and scale
        int step = (static_cast<int>(kMuckyFootTables[st.tableId][nib]) * st.scale) >> 8;
        int16_t s = static_cast<int16_t>(pred + step);
        outSample = st.CommitSample(s);
        return true;
    }

    // Escape nibble 0xF -> read 4-bit sub-opcode
    if (!br.CanRead(4)) return false;
    uint32_t subOp = br.ReadBits(4);

    switch (subOp) {
    case 1: {
        // Set shift (4 bits), then fall through to case 0
        if (!br.CanRead(4)) return false;
        st.shift = br.ReadBits(4);
        // fallthrough
    }
    case 0: {
        // Read signed 8-bit delta, shift left by st.shift, add to pred
        if (!br.CanRead(8)) return false;
        int8_t d8 = static_cast<int8_t>(br.ReadBits(8));
        int16_t delta = static_cast<int16_t>(static_cast<int>(d8) << (st.shift & 0x1Fu));
        outSample = st.CommitSample(static_cast<int16_t>(pred + delta));
        return true;
    }
    case 2: {
        // switchD_006d4476_caseD_2: Read 1 raw uncompressed 16-bit PCM sample
        if (!br.CanRead(16)) return false;
        int16_t raw = static_cast<int16_t>(br.ReadBits(16));
        outSample = st.CommitSample(raw);
        return true;
    }
    case 3: {
        // Set tableId (4 bits), then read 4-bit code
        if (!br.CanRead(8)) return false;
        uint32_t t = br.ReadBits(4);
        st.tableId = (t < 5) ? t : 0;
        uint32_t code = br.ReadBits(4);
        if (code >= 15) code = 0;
        int step = (static_cast<int>(kMuckyFootTables[st.tableId][code]) * st.scale) >> 8;
        outSample = st.CommitSample(static_cast<int16_t>(pred + step));
        return true;
    }
    case 4: {
        // Run of N zeros (8-bit count; outputs 1 zero now + N more on subsequent calls)
        if (!br.CanRead(8)) return false;
        st.zeroRun = static_cast<int>(br.ReadBits(8));
        outSample = st.CommitSample(0);
        return true;
    }
    case 5: {
        // Run of N+1 raw uncompressed 16-bit PCM samples (used by FUN_006d3f10!)
        if (!br.CanRead(8)) return false;
        st.raw16Run = static_cast<int>(br.ReadBits(8));
        if (!br.CanRead(16)) return false;
        int16_t raw = static_cast<int16_t>(br.ReadBits(16));
        outSample = st.CommitSample(raw);
        return true;
    }
    case 6: {
        // Set tableId (4 bits) + scale = (mant | 0x10) << (exp + 4), then read 4-bit code
        if (!br.CanRead(16)) return false;
        uint32_t t = br.ReadBits(4);
        st.tableId = (t < 5) ? t : 0;
        uint32_t exp = br.ReadBits(4);
        uint32_t mant = br.ReadBits(4);
        st.scale = static_cast<int>((mant | 0x10u) << (exp + 4u));
        uint32_t code = br.ReadBits(4);
        if (code >= 15) code = 0;
        int step = (static_cast<int>(kMuckyFootTables[st.tableId][code]) * st.scale) >> 8;
        outSample = st.CommitSample(static_cast<int16_t>(pred + step));
        return true;
    }
    default: {
        // 0xF, 0xF (end-of-stream padding)
        return false;
    }
    }
}

static bool DecodeMuckyFootTfaStream(const uint8_t* payload, size_t payloadSize, uint16_t channels, size_t expectedSamples, std::vector<int16_t>& outPcm, std::string& errOut) {
    if (payloadSize < 4) {
        errOut = "Invalid TFA stream: Payload is smaller than 4 bytes.";
        return false;
    }

    BitReader br(payload, payloadSize);
    outPcm.clear();
    if (expectedSamples > 0) {
        outPcm.reserve(expectedSamples);
    }

    // Notice how the first 4 bytes of every TFA payload (FF 00 01 00) are literally
    // [0xF, 0xF] (subOp=0xF? Wait: in FUN_006d43c0, nibble 0 = 0xF, nibble 1 = 0xF? No:
    // 0xFF 0x00 0x01 0x00 in LSB-first nibbles is:
    // byte 0 (0xFF): nib0=0xF, nib1=0xF -> wait: in FUN_006d3f10, local_8 starts at 0x20 (bit 32 = byte 4)!
    // Bytes 0..3 (FF 00 01 00) are the 4-byte stream header before bit offset 0x20!
    uint32_t streamMagic = br.ReadBits(32);
    if (streamMagic != 0x000100FFu) {
        char buf[128];
        snprintf(buf, sizeof(buf), "Invalid TFA stream magic: Expected 0x000100FF, found 0x%08X.", streamMagic);
        errOut = buf;
        return false;
    }

    // Note: FUN_006d3f10 (stereo) interleaves two separate channel bitstreams or single bitstream;
    // in Startopia's stereo TFA (FUN_006d3f10), samples are written sequentially into one bitstream
    // (L0, R0, L1, R1...) using two MuckyFootChannelState predictors!
    MuckyFootChannelState chState[2];

    size_t sampleIdx = 0;
    while (true) {
        if (expectedSamples > 0 && sampleIdx >= expectedSamples) {
            break;
        }
        uint16_t ch = static_cast<uint16_t>(sampleIdx % channels);
        int16_t s = 0;
        if (!DecodeOneMuckyFootSample(br, chState[ch], s)) {
            break;
        }
        outPcm.push_back(s);
        ++sampleIdx;
    }

    return !outPcm.empty();
}

// Encodes PCM into Startopia's native FUN_006d43c0 bitstream using the exact
// 4-sample linear predictor + opcode 6 (table + scale) + opcode 5 (raw PCM fallback)
static std::vector<uint8_t> EncodeMuckyFootTfaStream(const std::vector<int16_t>& pcm, uint16_t channels) {
    BitWriter bw;

    // 1. Mandatory 32-bit stream header at payload offset 0x00 (file offset 0x16): FF 00 01 00
    bw.WriteBits(0x000100FFu, 32);

    MuckyFootChannelState chState[2];
    size_t totalSamples = pcm.size();
    const size_t kBlockSamples = 256;

    for (size_t base = 0; base < totalSamples; base += kBlockSamples) {
        size_t count = std::min(kBlockSamples, totalSamples - base);

        // Simulate block with each of the 5 tables + candidate scale exponents/mantissas
        // to pick the lowest-error (tableId, exp, mant) for opcode 0xF, 6
        uint8_t bestTable = 1;
        uint8_t bestExp = 4;
        uint8_t bestMant = 0;
        int64_t bestErr = 0x7FFFFFFFFFFFFFFFLL;

        for (uint8_t t = 0; t < 5; ++t) {
            for (uint8_t exp = 0; exp <= 11; ++exp) {
                for (uint8_t mant = 0; mant < 16; mant += 3) {
                    int scale = static_cast<int>((static_cast<uint32_t>(mant) | 0x10u) << (exp + 4u));
                    MuckyFootChannelState sim[2] = { chState[0], chState[1] };
                    int64_t errSum = 0;

                    for (size_t i = 0; i < count; ++i) {
                        uint16_t ch = static_cast<uint16_t>((base + i) % channels);
                        int target = pcm[base + i];
                        int pred = sim[ch].CurrentPred();

                        int minE = 0x7FFFFFFF;
                        int16_t bestS = static_cast<int16_t>(pred);
                        for (int c = 0; c < 15; ++c) {
                            int step = (static_cast<int>(kMuckyFootTables[t][c]) * scale) >> 8;
                            int16_t cand = static_cast<int16_t>(pred + step);
                            int e = std::abs(target - static_cast<int>(cand));
                            if (e < minE) {
                                minE = e;
                                bestS = cand;
                            }
                        }
                        sim[ch].CommitSample(bestS);
                        errSum += minE;
                        if (errSum >= bestErr) break;
                    }

                    if (errSum < bestErr) {
                        bestErr = errSum;
                        bestTable = t;
                        bestExp = exp;
                        bestMant = mant;
                    }
                }
            }
        }

        int activeScale = static_cast<int>((static_cast<uint32_t>(bestMant) | 0x10u) << (bestExp + 4u));

        // Emit sample 0 using Opcode 0xF, 6 (sets tableId + scale + emits first 4-bit code)
        {
            uint16_t ch = static_cast<uint16_t>(base % channels);
            int target = pcm[base];
            int pred = chState[ch].CurrentPred();

            uint8_t bestCode = 0;
            int minE = 0x7FFFFFFF;
            int16_t bestS = static_cast<int16_t>(pred);
            for (uint8_t c = 0; c < 15; ++c) {
                int step = (static_cast<int>(kMuckyFootTables[bestTable][c]) * activeScale) >> 8;
                int16_t cand = static_cast<int16_t>(pred + step);
                int e = std::abs(target - static_cast<int>(cand));
                if (e < minE) {
                    minE = e;
                    bestCode = c;
                    bestS = cand;
                }
            }

            bw.WriteBits(0x0Fu, 4);      // Escape 0xF
            bw.WriteBits(6u, 4);         // Sub-opcode 6 (set table + scale + code)
            bw.WriteBits(bestTable, 4);  // 4-bit tableId
            bw.WriteBits(bestExp, 4);    // 4-bit exp
            bw.WriteBits(bestMant, 4);   // 4-bit mant
            bw.WriteBits(bestCode, 4);   // 4-bit delta code
            chState[ch].CommitSample(bestS);
        }

        // Emit remaining samples 1..count-1 in this block
        for (size_t i = 1; i < count; ++i) {
            uint16_t ch = static_cast<uint16_t>((base + i) % channels);
            int target = pcm[base + i];
            int pred = chState[ch].CurrentPred();

            // For stereo (channels == 2), channel 1 needs its tableId/scale set on its very first sample
            if (channels == 2 && i == 1) {
                uint8_t bestCode = 0;
                int minE = 0x7FFFFFFF;
                int16_t bestS = static_cast<int16_t>(pred);
                for (uint8_t c = 0; c < 15; ++c) {
                    int step = (static_cast<int>(kMuckyFootTables[bestTable][c]) * activeScale) >> 8;
                    int16_t cand = static_cast<int16_t>(pred + step);
                    int e = std::abs(target - static_cast<int>(cand));
                    if (e < minE) {
                        minE = e;
                        bestCode = c;
                        bestS = cand;
                    }
                }
                bw.WriteBits(0x0Fu, 4);
                bw.WriteBits(6u, 4);
                bw.WriteBits(bestTable, 4);
                bw.WriteBits(bestExp, 4);
                bw.WriteBits(bestMant, 4);
                bw.WriteBits(bestCode, 4);
                chState[ch].CommitSample(bestS);
                continue;
            }

            uint8_t bestCode = 0;
            int minE = 0x7FFFFFFF;
            int16_t bestS = static_cast<int16_t>(pred);
            for (uint8_t c = 0; c < 15; ++c) {
                int step = (static_cast<int>(kMuckyFootTables[bestTable][c]) * activeScale) >> 8;
                int16_t cand = static_cast<int16_t>(pred + step);
                int e = std::abs(target - static_cast<int>(cand));
                if (e < minE) {
                    minE = e;
                    bestCode = c;
                    bestS = cand;
                }
            }

            // If residual error exceeds 1024 (sharp transient), emit exact 16-bit PCM sample via [0xF, 2]
            if (minE > 1024) {
                bw.WriteBits(0x0Fu, 4);
                bw.WriteBits(2u, 4);
                bw.WriteBits(static_cast<uint16_t>(target), 16);
                chState[ch].CommitSample(static_cast<int16_t>(target));
            }
            else {
                bw.WriteBits(bestCode, 4);
                chState[ch].CommitSample(bestS);
            }
        }
    }

    // End-of-stream 0xFF padding matching FUN_006d32b0 / FUN_006d3f10
    for (int i = 0; i < 16; ++i) {
        bw.WriteBits(0xFFu, 8);
    }
    bw.AlignToByte();

    return bw.data;
}

// ============================================================================
// 5. PATH UTILITIES, FILE I/O & RIFF WAV PARSER
// ============================================================================
static std::string ToLowerExt(const std::string& path) {
    size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return "";
    std::string ext = path.substr(dot);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

static std::string GetFileNameOnly(const std::string& path) {
    size_t slash = path.find_last_of("\\/");
    return (slash != std::string::npos) ? path.substr(slash + 1) : path;
}

static std::string GetFileStem(const std::string& path) {
    std::string name = GetFileNameOnly(path);
    size_t dot = name.find_last_of('.');
    return (dot != std::string::npos) ? name.substr(0, dot) : name;
}

static std::string JoinPath(const std::string& dir, const std::string& file) {
    if (dir.empty()) return file;
    char back = dir.back();
    if (back == '\\' || back == '/') return dir + file;
    return dir + "\\" + file;
}

static bool IsDirectoryPath(const std::string& path) {
    DWORD attr = GetFileAttributesA(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

static bool ReadEntireFile(const std::string& path, std::vector<uint8_t>& outData) {
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return false;
    }
    fseek(f, 0, SEEK_SET);
    outData.resize(static_cast<size_t>(sz));
    if (sz > 0) {
        size_t readBytes = fread(outData.data(), 1, static_cast<size_t>(sz), f);
        if (readBytes != static_cast<size_t>(sz)) {
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

static bool WriteEntireFile(const std::string& path, const void* data, size_t size) {
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return false;
    if (size > 0) {
        size_t written = fwrite(data, 1, size, f);
        if (written != size) {
            fclose(f);
            return false;
        }
    }
    fclose(f);
    return true;
}

struct ParsedWav {
    uint16_t formatTag = 0;
    uint16_t channels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    std::vector<int16_t> samples;
};

static bool ParseWavFile(const std::vector<uint8_t>& fileBytes, ParsedWav& outWav, std::string& errMsg) {
    if (fileBytes.size() < 44) {
        errMsg = "File is smaller than 44 bytes.";
        return false;
    }
    if (memcmp(fileBytes.data(), "RIFF", 4) != 0 || memcmp(fileBytes.data() + 8, "WAVE", 4) != 0) {
        errMsg = "Missing RIFF/WAVE header.";
        return false;
    }

    size_t pos = 12;
    bool foundFmt = false;
    bool foundData = false;
    const uint8_t* pcmPtr = nullptr;
    uint32_t pcmBytes = 0;

    while (pos + 8 <= fileBytes.size()) {
        const char* chunkId = reinterpret_cast<const char*>(fileBytes.data() + pos);
        uint32_t chunkSize = *reinterpret_cast<const uint32_t*>(fileBytes.data() + pos + 4);
        pos += 8;

        if (pos + chunkSize > fileBytes.size()) {
            errMsg = "Truncated RIFF chunk.";
            return false;
        }

        if (memcmp(chunkId, "fmt ", 4) == 0) {
            if (chunkSize < 16) {
                errMsg = "fmt chunk is too small.";
                return false;
            }
            outWav.formatTag = *reinterpret_cast<const uint16_t*>(fileBytes.data() + pos + 0);
            outWav.channels = *reinterpret_cast<const uint16_t*>(fileBytes.data() + pos + 2);
            outWav.sampleRate = *reinterpret_cast<const uint32_t*>(fileBytes.data() + pos + 4);
            outWav.bitsPerSample = *reinterpret_cast<const uint16_t*>(fileBytes.data() + pos + 14);
            foundFmt = true;
        }
        else if (memcmp(chunkId, "data", 4) == 0) {
            pcmPtr = fileBytes.data() + pos;
            pcmBytes = chunkSize;
            foundData = true;
        }

        pos += chunkSize + (chunkSize & 1);
    }

    if (!foundFmt || !foundData) {
        errMsg = "Missing 'fmt ' or 'data' chunk.";
        return false;
    }

    size_t sampleCount = pcmBytes / sizeof(int16_t);
    outWav.samples.resize(sampleCount);
    if (sampleCount > 0) {
        memcpy(outWav.samples.data(), pcmPtr, sampleCount * sizeof(int16_t));
    }
    return true;
}

static bool WriteWavFile(const std::string& path, uint16_t channels, uint32_t sampleRate, const std::vector<int16_t>& samples) {
    uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
    uint32_t riffSize = 36 + dataBytes;
    uint16_t blockAlign = channels * 2;
    uint32_t byteRate = sampleRate * blockAlign;
    uint16_t audioFmt = 1;
    uint16_t bitsPerSample = 16;
    uint32_t fmtSize = 16;

    std::vector<uint8_t> out(44 + dataBytes);
    memcpy(out.data() + 0, "RIFF", 4);
    memcpy(out.data() + 4, &riffSize, 4);
    memcpy(out.data() + 8, "WAVE", 4);
    memcpy(out.data() + 12, "fmt ", 4);
    memcpy(out.data() + 16, &fmtSize, 4);
    memcpy(out.data() + 20, &audioFmt, 2);
    memcpy(out.data() + 22, &channels, 2);
    memcpy(out.data() + 24, &sampleRate, 4);
    memcpy(out.data() + 28, &byteRate, 4);
    memcpy(out.data() + 32, &blockAlign, 2);
    memcpy(out.data() + 34, &bitsPerSample, 2);
    memcpy(out.data() + 36, "data", 4);
    memcpy(out.data() + 40, &dataBytes, 4);
    if (dataBytes > 0) {
        memcpy(out.data() + 44, samples.data(), dataBytes);
    }
    return WriteEntireFile(path, out.data(), out.size());
}

// ============================================================================
// 6. BI-DIRECTIONAL SINGLE & BATCH CONVERSION LOGIC (WAV <-> TFA)
// ============================================================================
static bool ConvertWavToTfa(const std::string& inPath, const std::string& outPath, uint16_t reqChannels, std::string& statusOut) {
    std::vector<uint8_t> rawWav;
    if (!ReadEntireFile(inPath, rawWav)) {
        statusOut = "Could not open input WAV file.";
        return false;
    }

    ParsedWav wav;
    std::string parseErr;
    if (!ParseWavFile(rawWav, wav, parseErr)) {
        statusOut = "Invalid WAV: " + parseErr;
        return false;
    }

    const uint32_t reqRate = 22050;
    const uint16_t reqBits = 16;

    if (wav.formatTag != 1 || wav.channels != reqChannels || wav.sampleRate != reqRate || wav.bitsPerSample != reqBits) {
        char buf[384];
        snprintf(
            buf, sizeof(buf),
            "Property mismatch — Required: %s, %u Hz, %u-bit PCM | Found: %s, %u Hz, %u-bit (Tag %u)",
            (reqChannels == 2 ? "Stereo (2ch)" : "Mono (1ch)"), reqRate, reqBits,
            (wav.channels == 2 ? "Stereo (2ch)" : (wav.channels == 1 ? "Mono (1ch)" : "Other ch")),
            wav.sampleRate, wav.bitsPerSample, wav.formatTag
        );
        statusOut = buf;
        return false;
    }

    if (wav.samples.empty()) {
        statusOut = "WAV contains 0 audio samples.";
        return false;
    }

    std::vector<uint8_t> encodedPayload = EncodeMuckyFootTfaStream(wav.samples, reqChannels);

    TfaHeader22 hdr{};
    hdr.wFormatTag = 1;
    hdr.nChannels = reqChannels;
    hdr.nSamplesPerSec = 22050;
    hdr.nBlockAlign = reqChannels * 2;
    hdr.nAvgBytesPerSec = hdr.nSamplesPerSec * hdr.nBlockAlign;
    hdr.wBitsPerSample = 16;
    hdr.cbSize = 0;
    hdr.uncompressedPcmBytes = static_cast<uint32_t>(wav.samples.size());

    std::vector<uint8_t> finalTfa(sizeof(TfaHeader22) + encodedPayload.size());
    memcpy(finalTfa.data(), &hdr, sizeof(TfaHeader22));
    memcpy(finalTfa.data() + sizeof(TfaHeader22), encodedPayload.data(), encodedPayload.size());

    if (!WriteEntireFile(outPath, finalTfa.data(), finalTfa.size())) {
        statusOut = "Failed to write output TFA file.";
        return false;
    }

    char okBuf[256];
    snprintf(okBuf, sizeof(okBuf), "Encoded %s TFA (%zu bytes compressed from %u PCM bytes).",
        (reqChannels == 2 ? "Stereo Music" : "Mono SFX"), finalTfa.size(), hdr.uncompressedPcmBytes);
    statusOut = okBuf;
    return true;
}

static bool ConvertTfaToWav(const std::string& inPath, const std::string& outPath, uint16_t reqChannels, std::string& statusOut) {
    std::vector<uint8_t> rawTfa;
    if (!ReadEntireFile(inPath, rawTfa)) {
        statusOut = "Could not open input TFA file.";
        return false;
    }

    if (rawTfa.size() < sizeof(TfaHeader22) + 4) {
        statusOut = "File is smaller than required 22-byte TFA header + 4-byte stream magic.";
        return false;
    }

    TfaHeader22 hdr{};
    memcpy(&hdr, rawTfa.data(), sizeof(TfaHeader22));

    if (hdr.wFormatTag != 1 || hdr.wBitsPerSample != 16 || (hdr.nChannels != 1 && hdr.nChannels != 2)) {
        statusOut = "Corrupt 22-byte WAVEFORMATEX header.";
        return false;
    }

    if (hdr.nChannels != reqChannels || hdr.nSamplesPerSec != 22050) {
        char buf[320];
        snprintf(
            buf, sizeof(buf),
            "Profile mismatch — Selected: %s (22050 Hz) | TFA Header: %s (%u Hz, %u-bit)",
            (reqChannels == 2 ? "Music (Stereo)" : "SFX (Mono)"),
            (hdr.nChannels == 2 ? "Stereo" : "Mono"), hdr.nSamplesPerSec, hdr.wBitsPerSample
        );
        statusOut = buf;
        return false;
    }

    size_t actualPayload = rawTfa.size() - sizeof(TfaHeader22);
    size_t expectedSamples = hdr.uncompressedPcmBytes; // Bytes 18..21 store exact 16-bit sample count

    const uint8_t* payload = rawTfa.data() + sizeof(TfaHeader22);
    std::vector<int16_t> pcmSamples;
    std::string decodeErr;
    if (!DecodeMuckyFootTfaStream(payload, actualPayload, hdr.nChannels, expectedSamples, pcmSamples, decodeErr)) {
        statusOut = decodeErr.empty() ? "Failed to decode TFA stream." : decodeErr;
        return false;
    }

    if (!WriteWavFile(outPath, hdr.nChannels, hdr.nSamplesPerSec, pcmSamples)) {
        statusOut = "Failed to write decoded WAV file.";
        return false;
    }

    char okBuf[256];
    snprintf(okBuf, sizeof(okBuf), "Decoded %s TFA (%zu samples) to 22050 Hz 16-bit PCM WAV.",
        (hdr.nChannels == 2 ? "Stereo Music" : "Mono SFX"), pcmSamples.size());
    statusOut = okBuf;
    return true;
}

// ============================================================================
// 7. WIN32 GUI DIALOG & BATCH EVENT HANDLERS
// ============================================================================
static std::string GetWindowTextStr(HWND hWnd) {
    int len = GetWindowTextLengthA(hWnd);
    if (len <= 0) return "";
    std::string s(static_cast<size_t>(len) + 1, '\0');
    GetWindowTextA(hWnd, &s[0], len + 1);
    s.resize(static_cast<size_t>(len));
    return s;
}

static void SetBatchModeUI(bool isBatch, const std::string& inputSummary, const std::string& outputDefault) {
    SetWindowTextA(g_hEditInput, inputSummary.c_str());
    SetWindowTextA(g_hEditOutput, outputDefault.c_str());
    if (isBatch) {
        SetWindowTextA(g_hLblOutput, "Output Folder (for batch conversion):");
    }
    else {
        SetWindowTextA(g_hLblOutput, "Output File (.tfa or .wav):");
    }
}

static void OnBrowseInputFiles(HWND hParent) {
    std::vector<char> fileBuf(65536, '\0');

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hParent;
    ofn.lpstrFilter = "Supported Audio (*.wav;*.tfa)\0*.wav;*.tfa\0WAV Audio (*.wav)\0*.wav\0Startopia TFA (*.tfa)\0*.tfa\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf.data();
    ofn.nMaxFile = static_cast<DWORD>(fileBuf.size());
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_ALLOWMULTISELECT | OFN_EXPLORER;

    if (!GetOpenFileNameA(&ofn)) return;

    g_batchFiles.clear();
    const char* p = fileBuf.data();
    std::string firstEntry = p;
    p += firstEntry.size() + 1;

    if (*p == '\0') {
        g_batchFiles.push_back(firstEntry);
        std::string ext = ToLowerExt(firstEntry);
        size_t dot = firstEntry.find_last_of('.');
        std::string base = (dot != std::string::npos) ? firstEntry.substr(0, dot) : firstEntry;
        std::string outSuggested = (ext == ".tfa") ? (base + ".wav") : (base + ".tfa");

        SetBatchModeUI(false, firstEntry, outSuggested);
        SetWindowTextA(g_hLblStatus, "1 file selected. Ready to convert.");
    }
    else {
        while (*p != '\0') {
            std::string fileName = p;
            g_batchFiles.push_back(JoinPath(firstEntry, fileName));
            p += fileName.size() + 1;
        }
        std::sort(g_batchFiles.begin(), g_batchFiles.end());

        char summary[256];
        snprintf(summary, sizeof(summary), "[Batch: %zu files selected in %s]", g_batchFiles.size(), firstEntry.c_str());
        SetBatchModeUI(true, summary, firstEntry);

        char status[128];
        snprintf(status, sizeof(status), "Batch ready: %zu files queued.", g_batchFiles.size());
        SetWindowTextA(g_hLblStatus, status);
    }
}

static void OnBrowseInputFolder(HWND hParent) {
    char folderPath[MAX_PATH] = { 0 };
    BROWSEINFOA bi{};
    bi.hwndOwner = hParent;
    bi.lpszTitle = "Select a folder containing .WAV or .TFA files to batch convert:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
    if (!pidl) return;

    bool gotPath = (SHGetPathFromIDListA(pidl, folderPath) != FALSE);
    CoTaskMemFree(pidl);
    if (!gotPath || folderPath[0] == '\0') return;

    std::string dir(folderPath);
    std::vector<std::string> wavFiles;
    std::vector<std::string> tfaFiles;

    WIN32_FIND_DATAA fd{};
    std::string searchPattern = JoinPath(dir, "*.*");
    HANDLE hFind = FindFirstFileA(searchPattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string full = JoinPath(dir, fd.cFileName);
            std::string ext = ToLowerExt(full);
            if (ext == ".wav") wavFiles.push_back(full);
            else if (ext == ".tfa") tfaFiles.push_back(full);
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }

    if (wavFiles.empty() && tfaFiles.empty()) {
        MessageBoxA(hParent, "No .wav or .tfa files were found in the selected folder.", "Empty Folder", MB_ICONWARNING | MB_OK);
        return;
    }

    g_batchFiles.clear();
    if (!wavFiles.empty() && !tfaFiles.empty()) {
        int choice = MessageBoxA(
            hParent,
            "This folder contains both .WAV and .TFA files.\n\n"
            "Click YES to batch-convert all .WAV files -> .TFA.\n"
            "Click NO to batch-convert all .TFA files -> .WAV.",
            "Choose Batch Direction",
            MB_ICONQUESTION | MB_YESNO
        );
        g_batchFiles = (choice == IDYES) ? wavFiles : tfaFiles;
    }
    else if (!wavFiles.empty()) {
        g_batchFiles = wavFiles;
    }
    else {
        g_batchFiles = tfaFiles;
    }

    std::sort(g_batchFiles.begin(), g_batchFiles.end());

    char summary[256];
    snprintf(summary, sizeof(summary), "[Batch Folder: %zu files in %s]", g_batchFiles.size(), dir.c_str());
    SetBatchModeUI(true, summary, dir);

    char status[128];
    snprintf(status, sizeof(status), "Batch folder ready: %zu files queued.", g_batchFiles.size());
    SetWindowTextA(g_hLblStatus, status);
}

static void OnBrowseOutput(HWND hParent) {
    bool isBatch = (g_batchFiles.size() > 1) || (GetWindowTextStr(g_hEditInput).find("[Batch") == 0);

    if (isBatch) {
        char folderPath[MAX_PATH] = { 0 };
        BROWSEINFOA bi{};
        bi.hwndOwner = hParent;
        bi.lpszTitle = "Select destination folder for batch converted files:";
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
        if (!pidl) return;
        if (SHGetPathFromIDListA(pidl, folderPath)) {
            SetWindowTextA(g_hEditOutput, folderPath);
        }
        CoTaskMemFree(pidl);
        return;
    }

    std::string inPath = GetWindowTextStr(g_hEditInput);
    std::string inExt = ToLowerExt(inPath);

    char fileBuf[MAX_PATH] = { 0 };
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hParent;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (inExt == ".tfa") {
        ofn.lpstrFilter = "WAV Audio (*.wav)\0*.wav\0Startopia TFA (*.tfa)\0*.tfa\0All Files (*.*)\0*.*\0";
        ofn.lpstrDefExt = "wav";
    }
    else {
        ofn.lpstrFilter = "Startopia TFA (*.tfa)\0*.tfa\0WAV Audio (*.wav)\0*.wav\0All Files (*.*)\0*.*\0";
        ofn.lpstrDefExt = "tfa";
    }

    if (GetSaveFileNameA(&ofn)) {
        SetWindowTextA(g_hEditOutput, fileBuf);
    }
}

static void OnConvert(HWND hParent) {
    std::string inField = GetWindowTextStr(g_hEditInput);
    std::string outField = GetWindowTextStr(g_hEditOutput);

    if (inField.empty() || outField.empty()) {
        MessageBoxA(hParent, "Please specify both an Input source and an Output destination.", "Missing Path", MB_ICONWARNING | MB_OK);
        return;
    }

    bool isMusic = (SendMessageA(g_hRadioMusic, BM_GETCHECK, 0, 0) == BST_CHECKED);
    uint16_t reqChannels = isMusic ? 2 : 1;

    std::vector<std::string> filesToProcess;
    if (inField.find("[Batch") == 0 && !g_batchFiles.empty()) {
        filesToProcess = g_batchFiles;
    }
    else {
        filesToProcess.push_back(inField);
    }

    if (filesToProcess.size() == 1 && !IsDirectoryPath(outField)) {
        const std::string& inPath = filesToProcess[0];
        std::string inExt = ToLowerExt(inPath);
        std::string outExt = ToLowerExt(outField);
        std::string statusMsg;
        bool ok = false;

        if (inExt == ".wav" && outExt == ".tfa") {
            ok = ConvertWavToTfa(inPath, outField, reqChannels, statusMsg);
        }
        else if (inExt == ".tfa" && outExt == ".wav") {
            ok = ConvertTfaToWav(inPath, outField, reqChannels, statusMsg);
        }
        else {
            MessageBoxA(hParent,
                "Unsupported file extension pair.\n\nUse:\n- Input: .wav -> Output: .tfa\n- Input: .tfa -> Output: .wav",
                "Invalid Conversion Direction", MB_ICONERROR | MB_OK);
            return;
        }

        if (ok) {
            SetWindowTextA(g_hLblStatus, ("Success! " + statusMsg).c_str());
            MessageBoxA(hParent, statusMsg.c_str(), "Conversion Complete", MB_ICONINFORMATION | MB_OK);
        }
        else {
            SetWindowTextA(g_hLblStatus, "Conversion aborted. See error dialog for details.");
            MessageBoxA(hParent, ("Conversion Aborted!\n\n" + statusMsg).c_str(), "Conversion Aborted", MB_ICONERROR | MB_OK);
        }
        return;
    }

    CreateDirectoryA(outField.c_str(), nullptr);
    if (!IsDirectoryPath(outField)) {
        MessageBoxA(hParent, "For batch conversion, the Output path must be a valid folder.", "Invalid Output Folder", MB_ICONERROR | MB_OK);
        return;
    }

    size_t succeeded = 0;
    size_t failed = 0;
    std::vector<std::string> errorLog;

    for (size_t i = 0; i < filesToProcess.size(); ++i) {
        const std::string& inPath = filesToProcess[i];
        std::string inExt = ToLowerExt(inPath);
        std::string stem = GetFileStem(inPath);
        std::string statusMsg;
        bool ok = false;

        char progBuf[256];
        snprintf(progBuf, sizeof(progBuf), "Converting %zu / %zu: %s...", i + 1, filesToProcess.size(), GetFileNameOnly(inPath).c_str());
        SetWindowTextA(g_hLblStatus, progBuf);
        UpdateWindow(g_hLblStatus);

        if (inExt == ".wav") {
            std::string outPath = JoinPath(outField, stem + ".tfa");
            ok = ConvertWavToTfa(inPath, outPath, reqChannels, statusMsg);
        }
        else if (inExt == ".tfa") {
            std::string outPath = JoinPath(outField, stem + ".wav");
            ok = ConvertTfaToWav(inPath, outPath, reqChannels, statusMsg);
        }
        else {
            statusMsg = "Unsupported file extension.";
            ok = false;
        }

        if (ok) {
            ++succeeded;
        }
        else {
            ++failed;
            if (errorLog.size() < 12) {
                errorLog.push_back("- " + GetFileNameOnly(inPath) + ": " + statusMsg);
            }
        }
    }

    char summaryStatus[256];
    snprintf(summaryStatus, sizeof(summaryStatus), "Batch complete: %zu succeeded, %zu failed.", succeeded, failed);
    SetWindowTextA(g_hLblStatus, summaryStatus);

    std::string report = summaryStatus;
    if (!errorLog.empty()) {
        report += "\n\nSkipped / Failed Files:\n";
        for (const std::string& line : errorLog) {
            report += line + "\n";
        }
        if (failed > errorLog.size()) {
            char moreBuf[64];
            snprintf(moreBuf, sizeof(moreBuf), "...and %zu more.", failed - errorLog.size());
            report += moreBuf;
        }
        MessageBoxA(hParent, report.c_str(), "Batch Conversion Finished with Warnings", MB_ICONWARNING | MB_OK);
    }
    else {
        MessageBoxA(hParent, report.c_str(), "Batch Conversion Complete", MB_ICONINFORMATION | MB_OK);
    }
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        g_hFont = CreateFontA(
            -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI"
        );

        auto SetCtrlFont = [](HWND hCtrl) {
            SendMessageA(hCtrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFont), TRUE);
            };

        HWND hLblIn = CreateWindowA("STATIC", "Input File(s) or Folder (.wav or .tfa):", WS_CHILD | WS_VISIBLE,
            16, 16, 300, 20, hWnd, nullptr, nullptr, nullptr);
        g_hEditInput = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            16, 38, 344, 24, hWnd, reinterpret_cast<HMENU>(IDC_EDIT_INPUT), nullptr, nullptr);
        HWND hBtnInFiles = CreateWindowA("BUTTON", "Files...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            368, 37, 68, 26, hWnd, reinterpret_cast<HMENU>(IDC_BTN_BROWSE_IN), nullptr, nullptr);
        HWND hBtnInFolder = CreateWindowA("BUTTON", "Folder...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            442, 37, 68, 26, hWnd, reinterpret_cast<HMENU>(IDC_BTN_BROWSE_FOLDER), nullptr, nullptr);

        g_hLblOutput = CreateWindowA("STATIC", "Output File (.tfa or .wav):", WS_CHILD | WS_VISIBLE,
            16, 72, 300, 20, hWnd, reinterpret_cast<HMENU>(IDC_LBL_OUTPUT), nullptr, nullptr);
        g_hEditOutput = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            16, 94, 412, 24, hWnd, reinterpret_cast<HMENU>(IDC_EDIT_OUTPUT), nullptr, nullptr);
        HWND hBtnOut = CreateWindowA("BUTTON", "Browse...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            436, 93, 74, 26, hWnd, reinterpret_cast<HMENU>(IDC_BTN_BROWSE_OUT), nullptr, nullptr);

        HWND hGrp = CreateWindowA("BUTTON", "Target Audio Format Profile", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            16, 130, 494, 76, hWnd, nullptr, nullptr, nullptr);
        g_hRadioMusic = CreateWindowA("BUTTON", "Music (Stereo, 22.05 kHz, 16-Bit PCM)",
            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
            30, 152, 450, 22, hWnd, reinterpret_cast<HMENU>(IDC_RADIO_MUSIC), nullptr, nullptr);
        g_hRadioSfx = CreateWindowA("BUTTON", "SFX (Mono, 22.05 kHz, 16-Bit PCM)",
            WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
            30, 176, 450, 22, hWnd, reinterpret_cast<HMENU>(IDC_RADIO_SFX), nullptr, nullptr);

        SendMessageA(g_hRadioMusic, BM_SETCHECK, BST_CHECKED, 0);

        g_hLblStatus = CreateWindowA("STATIC", "Ready. Select one or more .wav/.tfa files, or a whole folder.", WS_CHILD | WS_VISIBLE,
            16, 218, 494, 20, hWnd, reinterpret_cast<HMENU>(IDC_LBL_STATUS), nullptr, nullptr);

        HWND hBtnConvert = CreateWindowA("BUTTON", "Convert", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            318, 248, 92, 30, hWnd, reinterpret_cast<HMENU>(IDC_BTN_CONVERT), nullptr, nullptr);
        HWND hBtnExit = CreateWindowA("BUTTON", "Exit", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            418, 248, 92, 30, hWnd, reinterpret_cast<HMENU>(IDC_BTN_EXIT), nullptr, nullptr);
        HWND hBtnAbout = CreateWindowA("BUTTON", "About", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            220, 248, 92, 30, hWnd, reinterpret_cast<HMENU>(IDC_BTN_ABOUT), nullptr, nullptr);

        SetCtrlFont(hLblIn);
        SetCtrlFont(g_hEditInput);
        SetCtrlFont(hBtnInFiles);
        SetCtrlFont(hBtnInFolder);
        SetCtrlFont(g_hLblOutput);
        SetCtrlFont(g_hEditOutput);
        SetCtrlFont(hBtnOut);
        SetCtrlFont(hGrp);
        SetCtrlFont(g_hRadioMusic);
        SetCtrlFont(g_hRadioSfx);
        SetCtrlFont(g_hLblStatus);
        SetCtrlFont(hBtnConvert);
        SetCtrlFont(hBtnExit);
        SetCtrlFont(hBtnAbout);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_BTN_BROWSE_IN) {
            OnBrowseInputFiles(hWnd);
        }
        else if (id == IDC_BTN_BROWSE_FOLDER) {
            OnBrowseInputFolder(hWnd);
        }
        else if (id == IDC_BTN_BROWSE_OUT) {
            OnBrowseOutput(hWnd);
        }
        else if (id == IDC_BTN_CONVERT) {
            OnConvert(hWnd);
        }
        else if (id == IDC_BTN_EXIT) {
            DestroyWindow(hWnd);
        }
        else if (id == IDC_BTN_ABOUT) {
            MessageBoxA(hWnd,
                "Startopia WAV <-> TFA Audio Converter\n"
                "by David Brown\n\n"
				"Version: 1.4.0\n"
				"Release Date: 11-14-2026\n"
				"Website: https://startopia.archeonindustries.com\n\n"
                "Converts between WAV and TFA audio formats used in Startopia. Supports batch conversion for multiple files.\n\n"
				"Supports: WAV to TFA and TFA to WAV conversions.\n\n"
                "License: Freeware\n"
                "No warranty, use at your own risk.\n\n"
                "Fun Fact: During development, Wav2TFA found a way to greater compress TFA files. You will actually get smaller files using this utility to convert to TFA over using the games engine.",
                "About", MB_ICONINFORMATION | MB_OK);
        }
        break;
    }

    case WM_DESTROY: {
        if (g_hFont) DeleteObject(g_hFont);
        PostQuitMessage(0);
        break;
    }

    default:
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const char* kClassName = "StartopiaTfaConverterClass";

    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;
    wc.hIcon = LoadIconA(hInstance, MAKEINTRESOURCEA(101));
    wc.hIconSm = static_cast<HICON>(LoadImageA(
        hInstance, MAKEINTRESOURCEA(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR
    ));

    if (!RegisterClassExA(&wc)) {
        CoUninitialize();
        return 1;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, 526, 294 };
    AdjustWindowRect(&rc, style, FALSE);

    HWND hWnd = CreateWindowExA(
        0, kClassName, "Startopia WAV <-> TFA Audio Converter",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInstance, nullptr
    );

    if (!hWnd) {
        CoUninitialize();
        return 1;
    }

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    MSG msg{};
    while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
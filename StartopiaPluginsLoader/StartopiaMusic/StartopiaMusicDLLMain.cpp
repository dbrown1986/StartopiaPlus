// Startopia Hi-Fi Music Plugin (StartopiaAudio)
// Supports Startopia 1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug and 1.02.
// Recommended to use with Startopia+

#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN

// MinGW headers default _WIN32_WINNT to Windows Server 2003 (0x0502), which hides
// GetTickCount64 and SetFilePointerEx. Ask for Vista or newer explicitly.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

#include <windows.h>
#include <winioctl.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cstdarg>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <thread>
#include <atomic>
#include <mutex>
#include <algorithm>
#include <cctype>

#include "../../Shared/MinHook.h"
#include "StartopiaPluginAPI.h"

#define DR_MP3_IMPLEMENTATION
#include "../../Shared/dr_mp3.h"

#define DR_FLAC_IMPLEMENTATION
#include "../../Shared/dr_flac.h"

#if !defined(_MSC_VER)
    #undef __try
    #undef __except
    #define __try           if (true)
    #define __except(expr)  else if (false)
    #ifndef EXCEPTION_EXECUTE_HANDLER
        #define EXCEPTION_EXECUTE_HANDLER 1
    #endif
    #undef GetExceptionCode
    #define GetExceptionCode() 0
#endif

extern "C" {
    typedef struct stb_vorbis stb_vorbis;
    stb_vorbis* stb_vorbis_open_filename(const char* filename, int* error, const void* alloc_buffer);
    float stb_vorbis_stream_length_in_seconds(stb_vorbis* f);
    void stb_vorbis_close(stb_vorbis* f);
    int stb_vorbis_decode_filename(const char* filename, int* channels, int* sample_rate, short** output);
}

#if defined(_MSC_VER)
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dsound.lib")
#endif

// ==============================================================================
// Startopia Audio Engine Addresses - one table per supported game build
//
//   1.00            TimeDateStamp 0x3B1043EA
//   1.01            TimeDateStamp 0x3B727110
//   1.01.1-b3       TimeDateStamp 0x60985B0A
//   1.01.1-b3_debug TimeDateStamp 0x625AC486
//   1.02            TimeDateStamp 0x4129209B
//
// Every address below was matched from the verified 1.01 addresses through the
// Ghidra dumps of each build and confirmed against the exe bytes
// (tools/verify_music_addresses.py). streamIsPlaying = 0 means the build has
// no standalone "is playing" helper; the plugin then uses the active byte.
// ==============================================================================
struct MusicOffsets {
    const char* label;
    uintptr_t forceTfaExt;      // force ".wav" extension on a path
    uintptr_t tfaPackFlag;      // non-zero while the game packs /tfa files
    uintptr_t streamStartTrack; // void __thiscall(pStreamer, path, p2, loop, p4)
    uintptr_t streamStopTrack;  // void __thiscall(pStreamer, immediate)
    uintptr_t streamIsPlaying;  // int __fastcall(pStreamer), 0 = inline check
    uintptr_t streamSetVolume;  // void __thiscall(pStreamer, v1, v2)
    uintptr_t missionDestroy;   // clears mission-active ptr, stops both streams
    uintptr_t mainMusicStreamer;// music streamer object address
    uintptr_t speechStreamer;   // speech streamer object address
    uintptr_t musicStateVar;    // 1=tune1, 2=menu/esc, 3=gameplay, 4=viewport, 5=credits
    uintptr_t missionActivePtr; // non-null while a level/sandbox session is loaded
    uint32_t streamVolumeOffset;// streamer + this = float volume
    uint32_t streamActiveOffset;// streamer + this = active byte
    uint32_t streamerObjOffset; // streamer + this = DSP object pointer
    const uint8_t* sig;         // fallback code signature at forceTfaExt
    uint32_t sigLen;
};

static const uint8_t kMusicSig_1_00[36] = { 0x53,0x8B,0xD9,0x8B,0xC3,0x80,0x3B,0x00,0x74,0x10,0x80,0x38,0x5F,0x75,0x03,0xC6,0x00,0x5C,0x8A,0x48,0x01,0x40,0x84,0xC9,0x75,0xF0,0x68,0xFC,0x87,0x78,0x00,0x53,0xE8,0x3A,0x05,0x05 };
static const uint8_t kMusicSig_1_01[36] = { 0x53,0x8B,0xD9,0x8B,0xC3,0x80,0x3B,0x00,0x74,0x10,0x80,0x38,0x5F,0x75,0x03,0xC6,0x00,0x5C,0x8A,0x48,0x01,0x40,0x84,0xC9,0x75,0xF0,0x68,0x74,0x4D,0x79,0x00,0x53,0xE8,0x3A,0x05,0x05 };
static const uint8_t kMusicSig_b3[36] = { 0x56,0x8B,0xF1,0x8B,0xC6,0x8A,0x16,0x84,0xD2,0x74,0x15,0x0F,0x1F,0x44,0x00,0x00,0x80,0xFA,0x5F,0x75,0x03,0xC6,0x00,0x5C,0x8A,0x50,0x01,0x40,0x84,0xD2,0x75,0xF0,0x68,0xF0,0x34,0x7A };
static const uint8_t kMusicSig_b3d[36] = { 0x56,0x8B,0xF1,0x8B,0xC6,0x8A,0x16,0x84,0xD2,0x74,0x15,0x0F,0x1F,0x44,0x00,0x00,0x80,0xFA,0x5F,0x75,0x03,0xC6,0x00,0x5C,0x8A,0x50,0x01,0x40,0x84,0xD2,0x75,0xF0,0x68,0x90,0xD8,0x7A };
static const uint8_t kMusicSig_1_02[36] = { 0x55,0x8B,0xEC,0x83,0xEC,0x40,0x56,0x57,0x89,0x55,0xF4,0x89,0x4D,0xF8,0x8B,0x0D,0x74,0x6E,0xD6,0x00,0xE8,0x07,0xF9,0xFF,0xFF,0x89,0x45,0xF0,0x8B,0x45,0xF4,0x89,0x45,0xEC,0x8B,0x4D };

static const MusicOffsets OFFSETS_1_00 = {
    "1.00", 0x006BCD10, 0x007908A4, 0x006C6730, 0x006C6910, 0x006C6960,
    0x006C6F80, 0x004F5DC0, 0x00CAEFA0, 0x00CAEDC0, 0x009AC144, 0x009AC41C,
    0x14B, 0x14F, 0x12B, kMusicSig_1_00, 36
};
static const MusicOffsets OFFSETS_1_01 = {
    "1.01", 0x006C8930, 0x0079CE9C, 0x006D2350, 0x006D2530, 0x006D2580,
    0x006D2BA0, 0x004FDB20, 0x00CBD978, 0x00CBD798, 0x009B91CC, 0x009B94A4,
    0x14B, 0x14F, 0x12B, kMusicSig_1_01, 36
};
static const MusicOffsets OFFSETS_B3 = {
    "1.01.1-b3", 0x00562E40, 0x0080E6A8, 0x0056DC80, 0x0056E9D0, 0x0056DC00,
    0x0056D2D0, 0x0068E410, 0x0080DE50, 0x00A6D428, 0x0083E3B4, 0x00BFBD80,
    0x14B, 0x14F, 0x12B, kMusicSig_b3, 36
};
static const MusicOffsets OFFSETS_B3_DEBUG = {
    "1.01.1-b3_debug", 0x005651C0, 0x0081B6C0, 0x005710E0, 0x00572E10, 0,
    0x00570380, 0x00692FC0, 0x0081AE50, 0x00A7A960, 0x0084B574, 0x00C092E0,
    0x163, 0x167, 0x143, kMusicSig_b3d, 36
};
static const MusicOffsets OFFSETS_1_02 = {
    "1.02", 0x007AE650, 0x00907AD4, 0x007BD110, 0x007BD3C0, 0x007BD440,
    0x007BDDB0, 0x00529EB0, 0x00D7FDD8, 0x00D7FBE8, 0x00A7BC60, 0x00A7B2F0,
    0x14B, 0x14F, 0x12B, kMusicSig_1_02, 36
};

static MusicOffsets g_offsets = {};
static bool g_engineBuildSupported = false;

static bool DetectEngineOffsets()
{
    const MusicOffsets* candidates[5] = {
        &OFFSETS_1_00, &OFFSETS_1_01, &OFFSETS_B3, &OFFSETS_B3_DEBUG, &OFFSETS_1_02
    };
    const DWORD timestamps[5] = {
        0x3B1043EAu, 0x3B727110u, 0x60985B0Au, 0x625AC486u, 0x4129209Bu
    };

    DWORD timestamp = 0;
    __try {
        auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(GetModuleHandleA(nullptr));
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const BYTE*>(dos) + dos->e_lfanew);
        timestamp = nt->FileHeader.TimeDateStamp;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        timestamp = 0;
    }

    for (int i = 0; i < 5; ++i) {
        if (timestamp == timestamps[i]) {
            g_offsets = *candidates[i];
            return true;
        }
    }

    // Repacked builds may change the PE TimeDateStamp without touching code:
    // compare the bytes at the forceTfaExt function instead.
    __try {
        for (int i = 0; i < 5; ++i) {
            const MusicOffsets* c = candidates[i];
            bool match = true;
            for (uint32_t j = 0; j < c->sigLen; ++j) {
                if (*reinterpret_cast<const volatile uint8_t*>(c->forceTfaExt + j) != c->sig[j]) {
                    match = false;
                    break;
                }
            }
            if (match) {
                g_offsets = *c;
                return true;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    g_offsets = MusicOffsets{};
    return false;
}

enum class CustomAudioExt { None, Mp3, Flac, Ogg };

using tForceTfaExt = void(__fastcall*)(char* pszPath);
using tStreamStartTrack = void(__thiscall*)(void* pStreamer, const char* pszPath, int param2, int loopFlag, int param4);
using tStreamStopTrack = void(__thiscall*)(void* pStreamer, char immediate);
using tStreamSetVolume = void(__thiscall*)(void* pStreamer, float param1, float param2);
using tMissionDestroy = void(__fastcall*)(int param1);
using tStreamIsPlaying = int(__fastcall*)(uintptr_t pStreamer);
using tDirectSoundCreate = HRESULT(WINAPI*)(LPCGUID lpGuid, LPDIRECTSOUND* ppDS, LPUNKNOWN pUnkOuter);
using tDS_CreateSoundBuffer = HRESULT(STDMETHODCALLTYPE*)(IDirectSound* pThis, LPCDSBUFFERDESC pcDSBufferDesc, LPDIRECTSOUNDBUFFER* ppDSBuffer, LPUNKNOWN pUnkOuter);
using tDSB_Play = HRESULT(STDMETHODCALLTYPE*)(IDirectSoundBuffer* pThis, DWORD dwReserved1, DWORD dwPriority, DWORD dwFlags);
using tDSB_Stop = HRESULT(STDMETHODCALLTYPE*)(IDirectSoundBuffer* pThis);
using tDSB_Release = ULONG(STDMETHODCALLTYPE*)(IDirectSoundBuffer* pThis);
using tCreateFileA = HANDLE(WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using tGetFileAttributesA = DWORD(WINAPI*)(LPCSTR);

static tForceTfaExt          oForceTfaExt = nullptr;
static tStreamStartTrack     oStreamStartTrack = nullptr;
static tStreamStopTrack      oStreamStopTrack = nullptr;
static tStreamSetVolume      oStreamSetVolume = nullptr;
static tMissionDestroy       oMissionDestroy = nullptr;
static tStreamIsPlaying      fnStreamIsPlaying = nullptr;
static tDirectSoundCreate    oDirectSoundCreate = nullptr;
static tDS_CreateSoundBuffer oDS_CreateSoundBuffer = nullptr;
static tDSB_Play             oDSB_Play = nullptr;
static tDSB_Stop             oDSB_Stop = nullptr;
static tDSB_Release          oDSB_Release = nullptr;
static tCreateFileA          oCreateFileA = nullptr;
static tGetFileAttributesA   oGetFileAttributesA = nullptr;

static IDirectSound* g_pDS = nullptr;
static bool                  g_hooksInstalled = false;
static bool                  g_dsVtableHooked = false;
static bool                  g_dsbVtableHooked = false;
static std::string           g_pluginDir;
static std::string           g_pluginLogPath;

struct SilentTfaCacheEntry {
    std::string path;
    uint32_t    payloadBytes = 0;
    double      extraSec = 0.0;
};

static std::mutex                                              g_silentCacheMutex;
static std::unordered_map<std::string, SilentTfaCacheEntry>    g_trackToSilentTfaCache;

// Live dialogue/notification ducking scale (1.0f = full volume, 0.40f = ducked during speech)
static std::atomic<float>    g_engineMusicDuckScale{ 1.0f };

// Pooled 2D Battle SFX DirectSoundBuffer tracking (binds on IDirectSoundBuffer::Play as well as CreateSoundBuffer)
static std::mutex            g_battleBufMutex;
static IDirectSoundBuffer* g_battleEngineDSB = nullptr;
static ULONGLONG             g_pendingBattleBufOpenTick = 0;
static IDirectSoundBuffer* g_ownCustomMusicDSB = nullptr;

// ==============================================================================
// Plugin Directory, Log Writer & Proprietary 22-Byte Header Silent .TFA Cache
// ==============================================================================
static std::string GetOwnDllDirectory()
{
    HMODULE hSelf = nullptr;
    if (GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(&GetOwnDllDirectory),
        &hSelf) && hSelf != nullptr)
    {
        char dllPath[MAX_PATH] = {};
        DWORD len = GetModuleFileNameA(hSelf, dllPath, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            std::string dir(dllPath, len);
            size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) {
                return dir.substr(0, slash + 1);
            }
        }
    }
    return "plugins\\";
}

static void InitPluginPaths()
{
    if (g_pluginDir.empty()) {
        g_pluginDir = GetOwnDllDirectory();
        g_pluginLogPath = g_pluginDir + "StartopiaMusic.log";
    }
}

static void CleanupOldSilentTfas()
{
    InitPluginPaths();
    const char* patterns[2] = { "silence_*.tfa", "silent_*.tfa" };
    for (const char* pat : patterns) {
        std::string fullPat = g_pluginDir + pat;
        WIN32_FIND_DATAA fd{};
        HANDLE hFind = FindFirstFileA(fullPat.c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    std::string fileToDel = g_pluginDir + fd.cFileName;
                    DeleteFileA(fileToDel.c_str());
                }
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
    }
}

static void LogAudio(const char* fmt, ...)
{
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    if (SP_LogWrite("StartopiaMusic", "INFO", msg)) return;

    InitPluginPaths();
    FILE* f = std::fopen(g_pluginLogPath.c_str(), "a");
    if (!f) return;
    std::fputs(msg, f);
    std::fclose(f);
}

static bool IsStartopiaWindowFocused()
{
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    return fgPid == GetCurrentProcessId();
}

static int ReadEngineMusicState()
{
    if (!g_engineBuildSupported) return 0;
    __try {
        return *reinterpret_cast<const int*>(g_offsets.musicStateVar);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static bool IsMissionObjectAlive()
{
    if (!g_engineBuildSupported) return false;
    __try {
        return (*reinterpret_cast<const uintptr_t*>(g_offsets.missionActivePtr)) != 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool IsSpeechStreamerActiveInEngine()
{
    if (!g_engineBuildSupported) return false;
    __try {
        uintptr_t streamer = g_offsets.speechStreamer;
        uint8_t activeFlag = *reinterpret_cast<const uint8_t*>(streamer + g_offsets.streamActiveOffset);
        // Builds without a standalone "is playing" helper (1.01.1-b3_debug)
        // rely on the active byte alone; their start/stop functions set and
        // clear that byte.
        int dsPlaying = (g_offsets.streamIsPlaying && fnStreamIsPlaying)
            ? fnStreamIsPlaying(streamer) : 0;
        return (activeFlag != 0) || (dsPlaying != 0);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool IsBattleBufferStillPlaying()
{
    IDirectSoundBuffer* pBattleBuf = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_battleBufMutex);
        pBattleBuf = g_battleEngineDSB;
        if (pBattleBuf) pBattleBuf->AddRef();
    }
    if (!pBattleBuf) return false;

    DWORD status = 0;
    HRESULT hr = pBattleBuf->GetStatus(&status);
    pBattleBuf->Release();
    return SUCCEEDED(hr) && ((status & DSBSTATUS_PLAYING) != 0);
}

// ==============================================================================
// String & Path Helpers
// ==============================================================================
static std::string ToLowerStr(const char* s)
{
    std::string out(s ? s : "");
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

static bool EndsWith(const std::string& str, const char* suffix)
{
    size_t sLen = std::strlen(suffix);
    return str.size() >= sLen && str.compare(str.size() - sLen, sLen, suffix) == 0;
}

static bool FileExistsRaw(const char* path)
{
    if (!path || !*path) return false;
    DWORD attr = oGetFileAttributesA ? oGetFileAttributesA(path) : GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string ExtractStemLower(const char* pszPath)
{
    if (!pszPath || !*pszPath) return "";
    std::string s = ToLowerStr(pszPath);
    size_t slash = s.find_last_of("\\/");
    if (slash != std::string::npos) s = s.substr(slash + 1);

    while (true) {
        size_t dot = s.find_last_of('.');
        if (dot == std::string::npos) break;
        std::string ext = s.substr(dot);
        if (ext == ".tfa" || ext == ".tfb" || ext == ".wav" ||
            ext == ".mp3" || ext == ".flac" || ext == ".ogg")
        {
            s.resize(dot);
        }
        else {
            break;
        }
    }
    return s;
}

static CustomAudioExt ResolveTrackFiles(
    const char* pszRequested,
    std::string& outCustomPath,
    std::string& outMatchingTfaPath)
{
    outCustomPath.clear();
    outMatchingTfaPath.clear();
    if (!pszRequested || !*pszRequested) return CustomAudioExt::None;

    std::string clean = pszRequested;
    while (clean.size() >= 2 && clean[0] == '.' && (clean[1] == '\\' || clean[1] == '/')) {
        clean.erase(0, 2);
    }

    std::string lower = ToLowerStr(clean.c_str());

    if (EndsWith(lower, ".mp3.tfa") || EndsWith(lower, ".mp3.tfb") || EndsWith(lower, ".mp3.wav") ||
        EndsWith(lower, ".ogg.tfa") || EndsWith(lower, ".ogg.tfb") || EndsWith(lower, ".ogg.wav"))
    {
        clean.resize(clean.size() - 4);
        lower.resize(lower.size() - 4);
    }
    else if (EndsWith(lower, ".flac.tfa") || EndsWith(lower, ".flac.tfb") || EndsWith(lower, ".flac.wav")) {
        clean.resize(clean.size() - 4);
        lower.resize(lower.size() - 4);
    }

    std::string stem = clean;
    size_t dotPos = stem.find_last_of('.');
    size_t slashPos = stem.find_last_of("\\/");
    if (dotPos != std::string::npos && (slashPos == std::string::npos || dotPos > slashPos)) {
        stem.resize(dotPos);
    }

    const std::string prefixes[6] = {
        "",
        "data\\",
        "data\\sfx\\music\\",
        "data\\sfx\\hi\\sfx\\system\\",
        "data\\sfx\\hi\\",
        "data\\sfx\\"
    };

    for (const auto& pre : prefixes) {
        std::string tfaCand = pre + stem + ".TFA";
        if (FileExistsRaw(tfaCand.c_str())) {
            outMatchingTfaPath = tfaCand;
            break;
        }
    }
    if (outMatchingTfaPath.empty()) {
        outMatchingTfaPath = FileExistsRaw("data\\sfx\\music\\menu.TFA")
            ? "data\\sfx\\music\\menu.TFA"
            : "data\\sfx\\music\\tune1.TFA";
    }

    for (const auto& pre : prefixes) {
        if (FileExistsRaw((pre + stem + ".flac").c_str())) {
            outCustomPath = pre + stem + ".flac";
            return CustomAudioExt::Flac;
        }
        if (FileExistsRaw((pre + stem + ".mp3").c_str())) {
            outCustomPath = pre + stem + ".mp3";
            return CustomAudioExt::Mp3;
        }
        if (FileExistsRaw((pre + stem + ".ogg").c_str())) {
            outCustomPath = pre + stem + ".ogg";
            return CustomAudioExt::Ogg;
        }
    }

    return CustomAudioExt::None;
}

static double GetCustomTrackDurationSeconds(const std::string& path, CustomAudioExt ext)
{
    if (ext == CustomAudioExt::Mp3) {
        drmp3 mp3{};
        if (drmp3_init_file(&mp3, path.c_str(), nullptr)) {
            drmp3_uint64 frames = drmp3_get_pcm_frame_count(&mp3);
            uint32_t sr = mp3.sampleRate;
            drmp3_uninit(&mp3);
            if (frames > 0 && sr > 0) return static_cast<double>(frames) / static_cast<double>(sr);
        }
    }
    else if (ext == CustomAudioExt::Flac) {
        drflac* pFlac = drflac_open_file(path.c_str(), nullptr);
        if (pFlac) {
            drflac_uint64 frames = pFlac->totalPCMFrameCount;
            uint32_t sr = pFlac->sampleRate;
            drflac_close(pFlac);
            if (frames > 0 && sr > 0) return static_cast<double>(frames) / static_cast<double>(sr);
        }
    }
    else if (ext == CustomAudioExt::Ogg) {
        int err = 0;
        stb_vorbis* v = stb_vorbis_open_filename(path.c_str(), &err, nullptr);
        if (v) {
            float sec = stb_vorbis_stream_length_in_seconds(v);
            stb_vorbis_close(v);
            if (sec > 0.0f) return static_cast<double>(sec);
        }
    }
    return 180.0;
}

// The engine reads a .TFA as: 18-byte WAVEFORMATEX + 4-byte payload size + raw PCM
// (FUN_006d5c50 / FUN_006d5d80). It then streams for payloadBytes / nAvgBytesPerSec
// seconds. So the silent stand-in MUST declare a format whose byte rate matches the
// payload it carries, or the engine's track length differs from the real audio and the
// music restarts / cuts early. Format is kept at the engine's native 22050 Hz stereo 16-bit.
static constexpr uint16_t kSilentChannels = 2;
static constexpr uint16_t kSilentBits = 16;
static constexpr uint32_t kSilentSampleRate = 22050;
static constexpr uint16_t kSilentBlockAlign = kSilentChannels * (kSilentBits / 8); // 4 bytes
static constexpr uint32_t kSilentByteRate = kSilentSampleRate * kSilentBlockAlign; // 88200 B/s
static constexpr uint32_t kSilentHeaderSize = 22;

// Extra silence that a deck track's silent stand-in carries after the real audio ends.
// The engine keeps the track "playing" (silently) for this time and only then asks for
// the next track, so the old song never repeats and the tracks do not overlap.
static constexpr double   kDeckTrackGapSeconds = 15.0;

// Exact payload length for a track of durSec seconds, rounded to a whole PCM block.
static uint32_t DurationToSilentPayloadBytes(double durSec)
{
    if (!(durSec > 0.0) || durSec > 172800.0) durSec = 180.0;
    double raw = durSec * static_cast<double>(kSilentByteRate);
    uint64_t bytes = static_cast<uint64_t>(raw + 0.5);
    uint64_t align = kSilentBlockAlign;
    bytes = (bytes + align - 1) & ~(align - 1);
    if (bytes < align) bytes = align;
    if (bytes > 0xFFFFFFFFull - kSilentHeaderSize) bytes = 0xFFFFFFFFull - kSilentHeaderSize;
    return static_cast<uint32_t>(bytes);
}

static bool SilentTfaFileHasSize(const std::string& path, uint32_t payloadBytes)
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad)) return false;
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    ULONGLONG size = (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
    return size == static_cast<ULONGLONG>(kSilentHeaderSize) + payloadBytes;
}

// Writes header + a zero-filled payload of exactly payloadBytes. The payload is only
// sized (no bytes are written), so this is instant even for long tracks and the file
// still reads back as silence.
static bool WriteSilentTfaFile(const std::string& path, uint32_t payloadBytes)
{
    uint8_t hdr[kSilentHeaderSize] = {};
    auto put16 = [&](size_t off, uint16_t v) {
        hdr[off] = static_cast<uint8_t>(v & 0xFF);
        hdr[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
        };
    auto put32 = [&](size_t off, uint32_t v) {
        for (int i = 0; i < 4; ++i) hdr[off + i] = static_cast<uint8_t>((v >> (8 * i)) & 0xFF);
        };
    put16(0, 1);                 // wFormatTag      = WAVE_FORMAT_PCM
    put16(2, kSilentChannels);
    put32(4, kSilentSampleRate);
    put32(8, kSilentByteRate);
    put16(12, kSilentBlockAlign);
    put16(14, kSilentBits);
    put16(16, 0);                // cbSize          = 0 (engine rejects anything else)
    put32(18, payloadBytes);

    HANDLE h = CreateFileA(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    // NTFS sparse: the zero payload costs no disk space. Ignored on FAT32, where
    // the file simply takes its full (zeroed) size.
    DWORD bytesReturned = 0;
    DeviceIoControl(h, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &bytesReturned, nullptr);

    DWORD written = 0;
    bool ok = WriteFile(h, hdr, kSilentHeaderSize, &written, nullptr) &&
        written == kSilentHeaderSize;

    LARGE_INTEGER endPos{};
    endPos.QuadPart = static_cast<LONGLONG>(kSilentHeaderSize) + payloadBytes;
    if (ok && SetFilePointerEx(h, endPos, nullptr, FILE_BEGIN) && SetEndOfFile(h)) {
        ok = true;
    }
    else {
        ok = false;
    }
    CloseHandle(h);
    if (!ok) DeleteFileA(path.c_str());
    return ok;
}

static bool GetOrCreateCachedSilentTfa(
    const std::string& customPath,
    CustomAudioExt ext,
    std::string& outSilentPath,
    double extraSilenceSec = 0.0)
{
    InitPluginPaths();
    if (!(extraSilenceSec > 0.0)) extraSilenceSec = 0.0;

    {
        std::lock_guard<std::mutex> lock(g_silentCacheMutex);
        auto it = g_trackToSilentTfaCache.find(customPath);
        if (it != g_trackToSilentTfaCache.end()) {
            if (it->second.extraSec == extraSilenceSec &&
                SilentTfaFileHasSize(it->second.path, it->second.payloadBytes)) {
                outSilentPath = it->second.path;
                return true;
            }
            g_trackToSilentTfaCache.erase(it);
        }
    }

    std::string baseName = customPath;
    size_t slash = baseName.find_last_of("\\/");
    if (slash != std::string::npos) baseName = baseName.substr(slash + 1);
    size_t dot = baseName.find_last_of('.');
    if (dot != std::string::npos) baseName.resize(dot);

    std::string candidatePath = g_pluginDir + "silent_" + baseName + ".tfa";

    double durSec = GetCustomTrackDurationSeconds(customPath, ext);
    double silentSec = durSec + extraSilenceSec;
    uint32_t payloadBytes = DurationToSilentPayloadBytes(silentSec);

    if (!WriteSilentTfaFile(candidatePath, payloadBytes)) {
        LogAudio("[SilentTFA] ERROR: Could not write '%s' (payloadBytes=%u, %.3fs)\n",
            candidatePath.c_str(), payloadBytes, silentSec);
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(g_silentCacheMutex);
        g_trackToSilentTfaCache[customPath] = SilentTfaCacheEntry{ candidatePath, payloadBytes, extraSilenceSec };
    }

    outSilentPath = candidatePath;
    LogAudio("[SilentTFA] Cached '%s' (payloadBytes=%u @ %u B/s = %.3fs, audio=%.3fs, gap=%.1fs)\n",
        candidatePath.c_str(), payloadBytes, kSilentByteRate,
        static_cast<double>(payloadBytes) / static_cast<double>(kSilentByteRate), durSec, extraSilenceSec);
    return true;
}

// ==============================================================================
// Dynamic music.txt Deck Playlist & Persistent Deck Timeline Manager
// ==============================================================================
struct DeckTrackEntry {
    std::string    rawEntry;
    std::string    stemLower;
    std::string    customDiskPath;
    CustomAudioExt ext = CustomAudioExt::None;
    double         durationSec = 180.0;
};

struct DeckTimelineState {
    std::vector<DeckTrackEntry> playlist;
    int       currentTrackIdx = 0;
    ULONGLONG trackStartTick = 0;
    bool      initialized = false;
};

static std::mutex                          g_deckMutex;
static DeckTimelineState                   g_decks[3]; // 0 = Engineering, 1 = Pleasure, 2 = Biodeck
static std::unordered_map<std::string, int> g_stemToDeckMap;
static int                                 g_activeDeckIndex = -1; // 0..2 when in gameplay deck, -1 when menu/credits
static int                                 g_lastGameplayDeck = -1; // >= 0 while a mission/sandbox session is active
static bool                                g_inGameplaySession = false;
static bool                                g_inBattleMusic = false;
static bool                                g_battleBufferObserved = false;
static ULONGLONG                           g_battleStartTick = 0;
static bool                                g_inEscPauseMenu = false;
static ULONGLONG                           g_escPauseStartTick = 0;
static bool                                g_musicTxtParsed = false;

static void ParseMusicTxtPlaylists()
{
    std::lock_guard<std::mutex> lock(g_deckMutex);
    if (g_musicTxtParsed) return;
    g_musicTxtParsed = true;

    for (int d = 0; d < 3; ++d) {
        g_decks[d].playlist.clear();
        g_decks[d].currentTrackIdx = 0;
        g_decks[d].trackStartTick = 0;
        g_decks[d].initialized = false;
    }
    g_stemToDeckMap.clear();

    const char* candidates[2] = { "data\\sfx\\Music\\music.txt", "data\\sfx\\music\\music.txt" };
    FILE* f = nullptr;
    for (const char* p : candidates) {
        f = std::fopen(p, "r");
        if (f) break;
    }
    if (!f) {
        LogAudio("[MusicTxt] WARNING: Could not open data\\sfx\\Music\\music.txt\n");
        return;
    }

    char line[512];
    while (std::fgets(line, sizeof(line), f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
        if (*p == '\0' || *p == '#' || *p == ';') continue;

        int deckId = -1;
        if (_strnicmp(p, "deck0", 5) == 0) deckId = 0;
        else if (_strnicmp(p, "deck1", 5) == 0) deckId = 1;
        else if (_strnicmp(p, "deck2", 5) == 0) deckId = 2;
        if (deckId < 0) continue;

        char* colon = std::strchr(p, ':');
        if (!colon) continue;
        char* name = colon + 1;
        while (*name == ' ' || *name == '\t') ++name;

        size_t len = std::strlen(name);
        while (len > 0 && (name[len - 1] == ' ' || name[len - 1] == '\t' || name[len - 1] == '\r' || name[len - 1] == '\n')) {
            name[--len] = '\0';
        }
        if (len == 0) continue;

        DeckTrackEntry entry{};
        entry.rawEntry = name;
        entry.stemLower = ExtractStemLower(name);

        std::string dummyTfa;
        entry.ext = ResolveTrackFiles(name, entry.customDiskPath, dummyTfa);
        if (entry.ext != CustomAudioExt::None) {
            entry.durationSec = GetCustomTrackDurationSeconds(entry.customDiskPath, entry.ext);
        }

        g_decks[deckId].playlist.push_back(entry);
        g_stemToDeckMap[entry.stemLower] = deckId;
    }
    std::fclose(f);

    LogAudio("[MusicTxt] Parsed playlists: deck0=%zu tracks, deck1=%zu tracks, deck2=%zu tracks\n",
        g_decks[0].playlist.size(), g_decks[1].playlist.size(), g_decks[2].playlist.size());
}

static void HandleBattleExited();

// ==============================================================================
// Dedicated 44.1 kHz Stereo DirectSound Streaming Ring-Buffer Player
// ==============================================================================
class CustomMusicPlayer {
public:
    void PlayTrackAtOffset(
        const std::string& diskPath,
        CustomAudioExt ext,
        double startOffsetSec,
        bool loopTrack = true,
        bool forceRestart = false)
    {
        std::lock_guard<std::mutex> lock(m_cmdMutex);
        if (!forceRestart && _stricmp(m_activeOrLoadingPath.c_str(), diskPath.c_str()) == 0) {
            return;
        }
        m_activeOrLoadingPath = diskPath;
        m_nextPath = diskPath;
        m_nextExt = ext;
        m_nextStartOffsetSec = (startOffsetSec > 0.0) ? startOffsetSec : 0.0;
        m_nextLoop = loopTrack;
        m_command = Command::Play;

        if (!m_workerStarted) {
            m_shutdown.store(false);
            m_workerStarted = true;
            m_worker = std::thread(&CustomMusicPlayer::WorkerLoop, this);
        }
    }

    void Stop()
    {
        std::lock_guard<std::mutex> lock(m_cmdMutex);
        m_activeOrLoadingPath.clear();
        if (m_isPlaying || m_command == Command::Play) {
            m_command = Command::Stop;
        }
    }

    void Shutdown()
    {
        m_shutdown.store(true);
        std::thread toJoin;
        {
            std::lock_guard<std::mutex> lock(m_cmdMutex);
            if (m_worker.joinable()) {
                toJoin = std::move(m_worker);
            }
            m_workerStarted = false;
            m_activeOrLoadingPath.clear();
        }
        if (toJoin.joinable()) {
            toJoin.join();
        }
    }

    bool IsCustomTrackActive() const
    {
        return m_isPlaying.load();
    }

private:
    enum class Command { None, Play, Stop };

    std::mutex       m_cmdMutex;
    Command          m_command = Command::None;
    std::string      m_activeOrLoadingPath;
    std::string      m_nextPath;
    CustomAudioExt   m_nextExt = CustomAudioExt::None;
    double           m_nextStartOffsetSec = 0.0;
    bool             m_nextLoop = true;
    bool             m_workerStarted = false;

    std::atomic<bool> m_isPlaying{ false };
    std::atomic<bool> m_shutdown{ false };
    std::thread       m_worker;

    static LONG LinearVolumeToDirectSoundDb(float linearVol)
    {
        if (linearVol <= 0.0001f) return DSBVOLUME_MIN;
        if (linearVol >= 1.0f)    return DSBVOLUME_MAX;
        double db = 2000.0 * std::log10(static_cast<double>(linearVol));
        if (db < DSBVOLUME_MIN) return DSBVOLUME_MIN;
        if (db > DSBVOLUME_MAX) return DSBVOLUME_MAX;
        return static_cast<LONG>(db);
    }

    static float ReadEffectiveMusicVolume()
    {
        float baseVol = 1.0f;
        __try {
            const float* pVol = reinterpret_cast<const float*>(g_offsets.mainMusicStreamer + g_offsets.streamVolumeOffset);
            float v = *pVol;
            if (v >= 0.0f && v <= 1.0f) baseVol = v;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}

        // Duck to 40% whenever Startopia's speech/notification streamer (0x00CBD798) is speaking
        float duck = IsSpeechStreamerActiveInEngine() ? 0.40f : g_engineMusicDuckScale.load();
        if (duck < 0.0f) duck = 0.0f;
        if (duck > 1.0f) duck = 1.0f;

        float eff = baseVol * duck;
        if (eff < 0.0f) eff = 0.0f;
        if (eff > 1.0f) eff = 1.0f;
        return eff;
    }

    static bool DecodeEntireTrackToPcm(
        const std::string& path,
        CustomAudioExt ext,
        std::vector<int16_t>& outPcm,
        uint32_t& outSampleRate,
        uint16_t& outChannels)
    {
        outPcm.clear();
        if (ext == CustomAudioExt::Mp3) {
            drmp3 mp3{};
            if (!drmp3_init_file(&mp3, path.c_str(), nullptr)) return false;
            drmp3_uint64 totalFrames = drmp3_get_pcm_frame_count(&mp3);
            if (totalFrames == 0 || mp3.channels == 0 || mp3.sampleRate == 0) {
                drmp3_uninit(&mp3);
                return false;
            }
            outPcm.resize(static_cast<size_t>(totalFrames * mp3.channels));
            drmp3_uint64 readFrames = drmp3_read_pcm_frames_s16(&mp3, totalFrames, outPcm.data());
            outSampleRate = mp3.sampleRate;
            outChannels = static_cast<uint16_t>(mp3.channels);
            drmp3_uninit(&mp3);
            if (readFrames == 0) return false;
            outPcm.resize(static_cast<size_t>(readFrames * outChannels));
            return true;
        }
        if (ext == CustomAudioExt::Flac) {
            unsigned int ch = 0, sr = 0;
            drflac_uint64 totalFrames = 0;
            drflac_int16* raw = drflac_open_file_and_read_pcm_frames_s16(path.c_str(), &ch, &sr, &totalFrames, nullptr);
            if (!raw || totalFrames == 0 || ch == 0 || sr == 0) {
                if (raw) drflac_free(raw, nullptr);
                return false;
            }
            outPcm.assign(raw, raw + static_cast<size_t>(totalFrames * ch));
            outSampleRate = sr;
            outChannels = static_cast<uint16_t>(ch);
            drflac_free(raw, nullptr);
            return true;
        }
        if (ext == CustomAudioExt::Ogg) {
            int ch = 0, sr = 0;
            short* raw = nullptr;
            int samplesPerChan = stb_vorbis_decode_filename(path.c_str(), &ch, &sr, &raw);
            if (samplesPerChan <= 0 || !raw || ch <= 0 || sr <= 0) {
                if (raw) std::free(raw);
                return false;
            }
            outPcm.assign(raw, raw + static_cast<size_t>(samplesPerChan * ch));
            outSampleRate = static_cast<uint32_t>(sr);
            outChannels = static_cast<uint16_t>(ch);
            std::free(raw);
            return true;
        }
        return false;
    }

    void WorkerLoop()
    {
        IDirectSoundBuffer* pBuf = nullptr;
        std::vector<uint8_t> pcmBytes;
        size_t pcmCursor = 0;
        DWORD  ringSize = 0;
        DWORD  writePos = 0;
        LONG   lastDb = 1;
        bool   looping = true;
        bool   wasFocusPaused = false;

        auto releaseBuffer = [&]() {
            if (pBuf) {
                {
                    std::lock_guard<std::mutex> lock(g_battleBufMutex);
                    if (g_ownCustomMusicDSB == pBuf) g_ownCustomMusicDSB = nullptr;
                }
                pBuf->Stop();
                pBuf->Release();
                pBuf = nullptr;
            }
            pcmBytes.clear();
            pcmCursor = 0;
            ringSize = 0;
            writePos = 0;
            lastDb = 1;
            wasFocusPaused = false;
            m_isPlaying.store(false);
            };

        auto writeChunkToRing = [&](DWORD bytesToWrite) {
            if (!pBuf || pcmBytes.empty() || bytesToWrite == 0) return;

            void* p1 = nullptr; DWORD len1 = 0;
            void* p2 = nullptr; DWORD len2 = 0;
            HRESULT hr = pBuf->Lock(writePos, bytesToWrite, &p1, &len1, &p2, &len2, 0);
            if (hr == DSERR_BUFFERLOST) {
                pBuf->Restore();
                hr = pBuf->Lock(writePos, bytesToWrite, &p1, &len1, &p2, &len2, 0);
            }
            if (FAILED(hr)) return;

            auto fillRegion = [&](void* dst, DWORD len) {
                uint8_t* out = static_cast<uint8_t*>(dst);
                DWORD copied = 0;
                while (copied < len) {
                    size_t avail = pcmBytes.size() - pcmCursor;
                    if (avail == 0) {
                        if (looping) {
                            pcmCursor = 0;
                            avail = pcmBytes.size();
                        }
                        else {
                            std::memset(out + copied, 0, len - copied);
                            break;
                        }
                    }
                    DWORD step = static_cast<DWORD>(std::min<size_t>(len - copied, avail));
                    std::memcpy(out + copied, pcmBytes.data() + pcmCursor, step);
                    pcmCursor += step;
                    copied += step;
                }
                };

            if (p1 && len1 > 0) fillRegion(p1, len1);
            if (p2 && len2 > 0) fillRegion(p2, len2);

            pBuf->Unlock(p1, len1, p2, len2);
            writePos = (writePos + len1 + len2) % ringSize;
            };

        while (!m_shutdown.load()) {
            // 1. Check if combat audio has finished playing
            bool shouldExitBattle = false;
            {
                std::lock_guard<std::mutex> lock(g_deckMutex);
                if (g_inBattleMusic) {
                    bool battleBufPlaying = IsBattleBufferStillPlaying();
                    if (battleBufPlaying) {
                        g_battleBufferObserved = true;
                    }
                    int engineState = ReadEngineMusicState();
                    ULONGLONG battleAge = GetTickCount64() - g_battleStartTick;
                    if (engineState == 1 || engineState == 5 || !IsMissionObjectAlive()) {
                        shouldExitBattle = true;
                    }
                    else if (g_battleBufferObserved && !battleBufPlaying) {
                        shouldExitBattle = true;
                    }
                    else if (!g_battleBufferObserved && battleAge > 60000) {
                        // Safety fallback if pooled buffer was never bound
                        shouldExitBattle = true;
                    }
                }
            }
            if (shouldExitBattle) {
                HandleBattleExited();
            }

            Command cmd = Command::None;
            std::string targetPath;
            CustomAudioExt targetExt = CustomAudioExt::None;
            double startOffsetSec = 0.0;
            bool targetLoop = true;

            {
                std::lock_guard<std::mutex> lock(m_cmdMutex);
                if (m_command != Command::None) {
                    cmd = m_command;
                    targetPath = m_nextPath;
                    targetExt = m_nextExt;
                    startOffsetSec = m_nextStartOffsetSec;
                    targetLoop = m_nextLoop;
                    m_command = Command::None;
                }
            }

            if (cmd == Command::Stop) {
                releaseBuffer();
                LogAudio("[Player] Stopped custom music playback.\n");
            }
            else if (cmd == Command::Play) {
                releaseBuffer();
                looping = targetLoop;

                if (!g_pDS) {
                    for (int i = 0; i < 50 && !g_pDS && !m_shutdown.load(); ++i) {
                        Sleep(20);
                    }
                }

                std::vector<int16_t> samples;
                uint32_t sampleRate = 0;
                uint16_t channels = 0;

                if (g_pDS && DecodeEntireTrackToPcm(targetPath, targetExt, samples, sampleRate, channels)) {
                    size_t totalBytes = samples.size() * sizeof(int16_t);
                    pcmBytes.resize(totalBytes);
                    std::memcpy(pcmBytes.data(), samples.data(), totalBytes);
                    samples.clear();
                    samples.shrink_to_fit();

                    WAVEFORMATEX wfx{};
                    wfx.wFormatTag = WAVE_FORMAT_PCM;
                    wfx.nChannels = channels;
                    wfx.nSamplesPerSec = sampleRate;
                    wfx.wBitsPerSample = 16;
                    wfx.nBlockAlign = channels * 2;
                    wfx.nAvgBytesPerSec = sampleRate * wfx.nBlockAlign;
                    wfx.cbSize = 0;

                    ringSize = wfx.nAvgBytesPerSec * 2;

                    size_t startByte = static_cast<size_t>(startOffsetSec * static_cast<double>(wfx.nAvgBytesPerSec));
                    startByte &= ~static_cast<size_t>(wfx.nBlockAlign - 1);
                    if (!pcmBytes.empty()) {
                        pcmCursor = startByte % pcmBytes.size();
                    }
                    else {
                        pcmCursor = 0;
                    }

                    DSBUFFERDESC dsbd{};
                    dsbd.dwSize = sizeof(DSBUFFERDESC);
                    dsbd.dwFlags = DSBCAPS_CTRLVOLUME | DSBCAPS_GETCURRENTPOSITION2;
                    dsbd.dwBufferBytes = ringSize;
                    dsbd.lpwfxFormat = &wfx;

                    HRESULT hr = oDS_CreateSoundBuffer
                        ? oDS_CreateSoundBuffer(g_pDS, &dsbd, &pBuf, nullptr)
                        : g_pDS->CreateSoundBuffer(&dsbd, &pBuf, nullptr);

                    if (SUCCEEDED(hr) && pBuf) {
                        {
                            std::lock_guard<std::mutex> lock(g_battleBufMutex);
                            g_ownCustomMusicDSB = pBuf;
                        }

                        writePos = 0;
                        writeChunkToRing(ringSize);

                        LONG initDb = LinearVolumeToDirectSoundDb(ReadEffectiveMusicVolume());
                        pBuf->SetVolume(initDb);
                        lastDb = initDb;

                        if (IsStartopiaWindowFocused()) {
                            pBuf->Play(0, 0, DSBPLAY_LOOPING);
                            wasFocusPaused = false;
                        }
                        else {
                            wasFocusPaused = true;
                        }

                        m_isPlaying.store(true);
                        LogAudio("[DSP_Play] Streaming %s (%u Hz, %u ch, offset=%.1fs)\n",
                            targetPath.c_str(), sampleRate, channels, startOffsetSec);
                    }
                    else {
                        LogAudio("[DSP_Play] ERROR: CreateSoundBuffer failed (hr=0x%08X) for %s\n",
                            static_cast<unsigned int>(hr), targetPath.c_str());
                        pcmBytes.clear();
                        std::lock_guard<std::mutex> lock(m_cmdMutex);
                        if (_stricmp(m_activeOrLoadingPath.c_str(), targetPath.c_str()) == 0) {
                            m_activeOrLoadingPath.clear();
                        }
                    }
                }
                else {
                    LogAudio("[DSP_Play] ERROR: Failed to decode %s\n", targetPath.c_str());
                    std::lock_guard<std::mutex> lock(m_cmdMutex);
                    if (_stricmp(m_activeOrLoadingPath.c_str(), targetPath.c_str()) == 0) {
                        m_activeOrLoadingPath.clear();
                    }
                }
            }

            if (pBuf && m_isPlaying.load()) {
                bool focused = IsStartopiaWindowFocused();
                if (!focused && !wasFocusPaused) {
                    pBuf->Stop();
                    wasFocusPaused = true;
                }
                else if (focused && wasFocusPaused) {
                    pBuf->Play(0, 0, DSBPLAY_LOOPING);
                    wasFocusPaused = false;
                }

                if (focused) {
                    LONG targetDb = LinearVolumeToDirectSoundDb(ReadEffectiveMusicVolume());
                    if (targetDb != lastDb) {
                        pBuf->SetVolume(targetDb);
                        lastDb = targetDb;
                    }

                    DWORD playCursor = 0;
                    DWORD safeWrite = 0;
                    if (SUCCEEDED(pBuf->GetCurrentPosition(&playCursor, &safeWrite))) {
                        DWORD freeBytes = (playCursor >= writePos)
                            ? (playCursor - writePos)
                            : (ringSize - writePos + playCursor);

                        if (freeBytes >= 32768) {
                            writeChunkToRing(freeBytes);
                        }
                    }
                }
            }

            Sleep(25);
        }

        releaseBuffer();
    }
};

static CustomMusicPlayer g_musicPlayer;

// ==============================================================================
// DirectSound COM Vtable Hooks (Bind Pooled & Newly Created Battle SFX Buffers)
// ==============================================================================
static void TryBindBattleBuffer(IDirectSoundBuffer* pBuf, DWORD bufferBytes, const char* sourceTag)
{
    if (!pBuf || pBuf == g_ownCustomMusicDSB) return;

    DSBCAPS caps{};
    caps.dwSize = sizeof(DSBCAPS);
    if (SUCCEEDED(pBuf->GetCaps(&caps))) {
        if ((caps.dwFlags & DSBCAPS_PRIMARYBUFFER) != 0) return;
        if ((caps.dwFlags & DSBCAPS_CTRL3D) != 0) return;
    }

    std::lock_guard<std::mutex> lock(g_battleBufMutex);
    if (g_pendingBattleBufOpenTick != 0 && (GetTickCount64() - g_pendingBattleBufOpenTick) <= 1000) {
        g_battleEngineDSB = pBuf;
        g_pendingBattleBufOpenTick = 0;
        LogAudio("[BattleBuf] Bound via %s: 0x%p (bytes=%u)\n", sourceTag, pBuf, bufferBytes);
    }
}

static HRESULT STDMETHODCALLTYPE hkDSB_Play(IDirectSoundBuffer* pThis, DWORD dwReserved1, DWORD dwPriority, DWORD dwFlags)
{
    TryBindBattleBuffer(pThis, 0, "DSB_Play");
    return oDSB_Play(pThis, dwReserved1, dwPriority, dwFlags);
}

static HRESULT STDMETHODCALLTYPE hkDSB_Stop(IDirectSoundBuffer* pThis)
{
    bool wasBattleBuf = false;
    {
        std::lock_guard<std::mutex> lock(g_battleBufMutex);
        if (pThis && pThis == g_battleEngineDSB) {
            g_battleEngineDSB = nullptr;
            wasBattleBuf = true;
        }
    }
    if (wasBattleBuf) {
        LogAudio("[BattleBuf] Engine stopped battle SFX buffer 0x%p\n", pThis);
        HandleBattleExited();
    }
    return oDSB_Stop(pThis);
}

static ULONG STDMETHODCALLTYPE hkDSB_Release(IDirectSoundBuffer* pThis)
{
    ULONG ref = oDSB_Release(pThis);
    if (ref == 0) {
        bool wasBattleBuf = false;
        {
            std::lock_guard<std::mutex> lock(g_battleBufMutex);
            if (pThis && pThis == g_battleEngineDSB) {
                g_battleEngineDSB = nullptr;
                wasBattleBuf = true;
            }
        }
        if (wasBattleBuf) {
            LogAudio("[BattleBuf] Engine released battle SFX buffer 0x%p\n", pThis);
            HandleBattleExited();
        }
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE hkDS_CreateSoundBuffer(
    IDirectSound* pThis,
    LPCDSBUFFERDESC pcDSBufferDesc,
    LPDIRECTSOUNDBUFFER* ppDSBuffer,
    LPUNKNOWN pUnkOuter)
{
    HRESULT hr = oDS_CreateSoundBuffer(pThis, pcDSBufferDesc, ppDSBuffer, pUnkOuter);
    if (SUCCEEDED(hr) && ppDSBuffer && *ppDSBuffer && pcDSBufferDesc) {
        IDirectSoundBuffer* pBuf = *ppDSBuffer;

        if (!g_dsbVtableHooked) {
            void** vtable = *reinterpret_cast<void***>(pBuf);
            // IDirectSoundBuffer vtable: [2]=Release, [12]=Play, [18]=Stop
            if (MH_CreateHook(vtable[12], reinterpret_cast<LPVOID>(&hkDSB_Play), reinterpret_cast<LPVOID*>(&oDSB_Play)) == MH_OK &&
                MH_CreateHook(vtable[18], reinterpret_cast<LPVOID>(&hkDSB_Stop), reinterpret_cast<LPVOID*>(&oDSB_Stop)) == MH_OK &&
                MH_CreateHook(vtable[2], reinterpret_cast<LPVOID>(&hkDSB_Release), reinterpret_cast<LPVOID*>(&oDSB_Release)) == MH_OK)
            {
                MH_EnableHook(vtable[12]);
                MH_EnableHook(vtable[18]);
                MH_EnableHook(vtable[2]);
                g_dsbVtableHooked = true;
                LogAudio("[DirectSound] Hooked IDirectSoundBuffer vtable (Play/Stop/Release).\n");
            }
        }

        TryBindBattleBuffer(pBuf, pcDSBufferDesc->dwBufferBytes, "CreateSoundBuffer");
    }
    return hr;
}

static HRESULT WINAPI HookedDirectSoundCreate(LPCGUID lpGuid, LPDIRECTSOUND* ppDS, LPUNKNOWN pUnkOuter)
{
    HRESULT hr = oDirectSoundCreate(lpGuid, ppDS, pUnkOuter);
    if (SUCCEEDED(hr) && ppDS && *ppDS) {
        if (!g_pDS) {
            g_pDS = *ppDS;
            g_pDS->AddRef();
            LogAudio("[DirectSound] Captured IDirectSound device at 0x%p\n", g_pDS);
        }
        if (!g_dsVtableHooked) {
            void** vtable = *reinterpret_cast<void***>(*ppDS);
            if (MH_CreateHook(vtable[3], reinterpret_cast<LPVOID>(&hkDS_CreateSoundBuffer), reinterpret_cast<LPVOID*>(&oDS_CreateSoundBuffer)) == MH_OK) {
                MH_EnableHook(vtable[3]);
                g_dsVtableHooked = true;
                LogAudio("[DirectSound] Hooked IDirectSound::CreateSoundBuffer.\n");
            }
        }
    }
    return hr;
}

// ==============================================================================
// Deck Switching, Battle Interruption/Resume, and Numpad 4/6 Hotkey Coordinator
// ==============================================================================
static void ActivateDeckPlayback(int deckId, bool forceRestartFromZero = false)
{
    ParseMusicTxtPlaylists();
    if (deckId < 0 || deckId >= 3) return;

    std::string    trackPath;
    CustomAudioExt trackExt = CustomAudioExt::None;
    double         resumeOffsetSec = 0.0;
    bool           inGap = false;
    bool           advancedSlot = false;
    int            slotFromIdx = -1;
    int            slotToIdx = -1;
    ULONGLONG      now = GetTickCount64();

    {
        std::lock_guard<std::mutex> lock(g_deckMutex);
        DeckTimelineState& ds = g_decks[deckId];
        if (ds.playlist.empty()) return;

        // If returning from ESC pause menu, shift all deck clocks forward by the exact pause duration
        if (g_inEscPauseMenu && g_escPauseStartTick != 0) {
            ULONGLONG pauseDelta = now - g_escPauseStartTick;
            for (int d = 0; d < 3; ++d) {
                if (g_decks[d].initialized) {
                    g_decks[d].trackStartTick += pauseDelta;
                }
            }
            LogAudio("[EscResume] Shifted deck timelines by %llums\n", pauseDelta);
        }

        g_inGameplaySession = true;
        g_activeDeckIndex = deckId;
        g_lastGameplayDeck = deckId;
        g_inBattleMusic = false;
        g_battleBufferObserved = false;
        g_inEscPauseMenu = false;
        g_escPauseStartTick = 0;

        if (!ds.initialized || forceRestartFromZero) {
            ds.initialized = true;
            ds.trackStartTick = now;
            resumeOffsetSec = 0.0;
        }
        else if (!ds.playlist.empty()) {
            // Each deck track owns a timeline slot of (audio length + gap). The engine's
            // silent TFA has the same length, so the real audio and the engine stream stay
            // in step: audio plays for `dur` seconds, then silence for `gap` seconds.
            const int n = static_cast<int>(ds.playlist.size());
            double elapsedTotal = static_cast<double>(now - ds.trackStartTick) / 1000.0;

            auto getSlot = [&](int idx, double& outDur, double& outSlot) {
                outDur = ds.playlist[idx].durationSec;
                if (outDur <= 1.0) outDur = 180.0;
                outSlot = outDur + kDeckTrackGapSeconds;
                };

            double curDur = 0.0, curSlot = 0.0;
            getSlot(ds.currentTrackIdx, curDur, curSlot);

            if (elapsedTotal >= curSlot) {
                // The engine's silent stand-in finished and the engine is starting the
                // next track now. Move to the next slot and start that track at 0:00.
                int steps = 0;
                while (elapsedTotal >= curSlot && steps < n) {
                    elapsedTotal -= curSlot;
                    ds.currentTrackIdx = (ds.currentTrackIdx + 1) % n;
                    ++steps;
                    getSlot(ds.currentTrackIdx, curDur, curSlot);
                }
                ds.trackStartTick = now;
                resumeOffsetSec = 0.0;
                advancedSlot = true;
                slotFromIdx = (ds.currentTrackIdx - steps % n + n) % n;
                slotToIdx = ds.currentTrackIdx;
            }
            else if (elapsedTotal >= curDur) {
                // Real audio has ended; the silent gap is running. Keep the custom player
                // silent until the engine moves to the next track.
                inGap = true;
                resumeOffsetSec = 0.0;
            }
            else {
                resumeOffsetSec = elapsedTotal;
            }
        }

        const DeckTrackEntry& active = ds.playlist[ds.currentTrackIdx];
        trackPath = active.customDiskPath;
        trackExt = active.ext;
    }

    if (inGap) {
        // Silence between tracks: stop the real audio so nothing overlaps or loops.
        g_musicPlayer.Stop();
        return;
    }

    if (trackExt != CustomAudioExt::None && !trackPath.empty()) {
        if (advancedSlot) {
            LogAudio("[DeckGap] Deck %d finished track %d -> starting track %d at 0.0s after %.1fs gap\n",
                deckId, slotFromIdx, slotToIdx, kDeckTrackGapSeconds);
        }
        LogAudio("[DeckFocus] Deck %d active -> '%s' at %.1fs\n", deckId, trackPath.c_str(), resumeOffsetSec);
        // Deck tracks play once. At the end the player outputs silence until the engine
        // asks for the next track, so the old song never repeats a few seconds.
        // advancedSlot: always restart, so a one-track playlist repeats cleanly instead
        // of hitting the "same path already playing" early return.
        g_musicPlayer.PlayTrackAtOffset(trackPath, trackExt, resumeOffsetSec, false,
            forceRestartFromZero || advancedSlot);
    }
    else {
        g_musicPlayer.Stop();
    }
}

static void HandleTrackTransitionRequest(void* pStreamer, const char* pszRequestedPath)
{
    if (!pszRequestedPath || !*pszRequestedPath) return;
    ParseMusicTxtPlaylists();

    int engineState = ReadEngineMusicState();
    uintptr_t streamerAddr = reinterpret_cast<uintptr_t>(pStreamer);

    std::string stemLower = ExtractStemLower(pszRequestedPath);
    std::string lowerPath = ToLowerStr(pszRequestedPath);

    // 0. Ignore speech/voiceover lines on 0x00CBD798 (ducking is handled automatically via ReadEffectiveMusicVolume)
    if (streamerAddr == g_offsets.speechStreamer || lowerPath.find("speech") != std::string::npos) {
        return;
    }

    // 0.5. Combat Lock: ignore background deck music scheduler ticks while battle music is actively playing!
    {
        std::lock_guard<std::mutex> lock(g_deckMutex);
        if (g_inBattleMusic && (IsBattleBufferStillPlaying() || !g_battleBufferObserved)) {
            if (g_stemToDeckMap.find(stemLower) != g_stemToDeckMap.end()) {
                LogAudio("[BattleLock] Suppressed background deck timer '%s' while combat is active\n", pszRequestedPath);
                return;
            }
        }
    }

    std::string customPath, matchingTfa;
    CustomAudioExt ext = ResolveTrackFiles(pszRequestedPath, customPath, matchingTfa);

    // 1. Check if this track belongs to Deck 0, Deck 1, or Deck 2 in music.txt
    int mappedDeck = -1;
    {
        std::lock_guard<std::mutex> lock(g_deckMutex);
        auto it = g_stemToDeckMap.find(stemLower);
        if (it != g_stemToDeckMap.end()) {
            mappedDeck = it->second;
        }
    }

    if (mappedDeck >= 0) {
        if (engineState != 3 && engineState != 4) {
            return;
        }

        {
            std::lock_guard<std::mutex> lock(g_deckMutex);
            DeckTimelineState& ds = g_decks[mappedDeck];
            if (!ds.initialized) {
                for (size_t i = 0; i < ds.playlist.size(); ++i) {
                    if (ds.playlist[i].stemLower == stemLower) {
                        ds.currentTrackIdx = static_cast<int>(i);
                        break;
                    }
                }
            }
        }
        ActivateDeckPlayback(mappedDeck, false);
        return;
    }

    // 2. Menu, ESC Pause Menu, Credits, or Outside Viewport
    if (stemLower == "menu") {
        {
            std::lock_guard<std::mutex> lock(g_deckMutex);
            if (g_inGameplaySession && IsMissionObjectAlive() && g_lastGameplayDeck >= 0) {
                if (!g_inEscPauseMenu) {
                    g_inEscPauseMenu = true;
                    g_escPauseStartTick = GetTickCount64();
                    LogAudio("[EscPause] In-game ESC menu opened -> froze deck %d timeline & playing menu music\n", g_lastGameplayDeck);
                }
            }
            else {
                g_inEscPauseMenu = false;
                g_escPauseStartTick = 0;
                g_inGameplaySession = false;
                g_activeDeckIndex = -1;
                g_lastGameplayDeck = -1;
                g_inBattleMusic = false;
                for (int d = 0; d < 3; ++d) g_decks[d].initialized = false;
            }
        }

        // Play menu.flac on BOTH the Main Menu and the in-game ESC Pause Menu!
        if (ext != CustomAudioExt::None) {
            g_musicPlayer.PlayTrackAtOffset(customPath, ext, 0.0, true, false);
        }
        else {
            g_musicPlayer.Stop();
        }
        return;
    }

    if (stemLower == "credits" || stemLower == "outside") {
        {
            std::lock_guard<std::mutex> lock(g_deckMutex);
            g_activeDeckIndex = -1;
            g_inBattleMusic = false;
            g_inEscPauseMenu = false;
            g_escPauseStartTick = 0;
        }
        if (ext != CustomAudioExt::None) {
            g_musicPlayer.PlayTrackAtOffset(customPath, ext, 0.0, (stemLower != "credits"), false);
        }
        else {
            g_musicPlayer.Stop();
        }
        return;
    }

    // 3. Battle / Combat Music (strictly battleSound*.TFA or sfx\system\battle* — never room ambient loops!)
    bool isBattleTrigger = (lowerPath.find("battlesound") != std::string::npos) ||
        (lowerPath.find("sfx\\system\\battle") != std::string::npos);

    if (isBattleTrigger) {
        {
            std::lock_guard<std::mutex> lock(g_deckMutex);
            g_inBattleMusic = true;
            g_battleBufferObserved = false;
            g_battleStartTick = GetTickCount64();
        }
        {
            std::lock_guard<std::mutex> lock(g_battleBufMutex);
            g_battleEngineDSB = nullptr;
            g_pendingBattleBufOpenTick = GetTickCount64();
        }

        if (ext != CustomAudioExt::None) {
            LogAudio("[BattleMusic] Starting custom battle theme '%s'\n", customPath.c_str());
            g_musicPlayer.PlayTrackAtOffset(customPath, ext, 0.0, true, false);
        }
        else {
            LogAudio("[BattleMusic] Vanilla battle theme '%s' -> pausing custom player\n", pszRequestedPath);
            g_musicPlayer.Stop();
        }
    }
}

static void HandleBattleExited()
{
    int deckToResume = -1;
    {
        std::lock_guard<std::mutex> lock(g_deckMutex);
        if (g_inBattleMusic) {
            g_inBattleMusic = false;
            g_battleBufferObserved = false;
            deckToResume = g_lastGameplayDeck;
        }
    }

    if (deckToResume >= 0) {
        LogAudio("[BattleExit] Combat ended -> resuming Deck %d music at live timeline.\n", deckToResume);
        ActivateDeckPlayback(deckToResume, false);
    }
}

static void SkipActiveDeckTrack(int delta)
{
    ParseMusicTxtPlaylists();
    int targetDeck = -1;
    {
        std::lock_guard<std::mutex> lock(g_deckMutex);
        if (g_inEscPauseMenu) return;
        targetDeck = (g_activeDeckIndex >= 0) ? g_activeDeckIndex : g_lastGameplayDeck;
        if (targetDeck < 0 || targetDeck >= 3) return;

        DeckTimelineState& ds = g_decks[targetDeck];
        if (ds.playlist.empty()) return;

        ULONGLONG now = GetTickCount64();
        double elapsedCur = static_cast<double>(now - ds.trackStartTick) / 1000.0;

        if (delta < 0 && elapsedCur > 3.0) {
            ds.trackStartTick = now;
        }
        else {
            int n = static_cast<int>(ds.playlist.size());
            ds.currentTrackIdx = (ds.currentTrackIdx + delta % n + n) % n;
            ds.trackStartTick = now;
        }
        ds.initialized = true;
    }

    LogAudio("[Hotkey] Numpad %s on Deck %d\n", (delta < 0 ? "4 (Prev/Rewind)" : "6 (Next)"), targetDeck);
    ActivateDeckPlayback(targetDeck, true);
}

static void HotkeyWatcherLoop()
{
    bool prevNum4 = false;
    bool prevNum6 = false;

    while (g_hooksInstalled) {
        if (IsStartopiaWindowFocused()) {
            bool num4 = (GetAsyncKeyState(VK_NUMPAD4) & 0x8000) != 0;
            bool num6 = (GetAsyncKeyState(VK_NUMPAD6) & 0x8000) != 0;

            if (num4 && !prevNum4) {
                SkipActiveDeckTrack(-1);
            }
            if (num6 && !prevNum6) {
                SkipActiveDeckTrack(+1);
            }

            prevNum4 = num4;
            prevNum6 = num6;
        }
        else {
            prevNum4 = false;
            prevNum6 = false;
        }
        Sleep(40);
    }
}

// ==============================================================================
// Engine Hooks (FUN_006d2350, FUN_006d2530, FUN_006d2ba0, FUN_004fdb20, CreateFileA)
// ==============================================================================
static void __fastcall HookedForceTfaExt(char* pszPath)
{
    uint8_t isTfaPackMode = *reinterpret_cast<const uint8_t*>(g_offsets.tfaPackFlag);
    if (isTfaPackMode == 0 && pszPath) {
        std::string customPath, matchingTfa;
        if (ResolveTrackFiles(pszPath, customPath, matchingTfa) != CustomAudioExt::None) {
            return;
        }
    }
    oForceTfaExt(pszPath);
}

static void __fastcall HookedStreamStartTrack(
    void* pStreamer, void* /*edx*/, const char* pszPath, int param2, int loopFlag, int param4)
{
    if (pszPath) {
        LogAudio("[EngineStart] FUN_006d2350(0x%p, '%s', loop=%d, state=%d)\n",
            pStreamer, pszPath, loopFlag, ReadEngineMusicState());
        HandleTrackTransitionRequest(pStreamer, pszPath);
    }
    oStreamStartTrack(pStreamer, pszPath, param2, loopFlag, param4);
}

static void __fastcall HookedStreamStopTrack(void* pStreamer, void* /*edx*/, char immediate)
{
    oStreamStopTrack(pStreamer, immediate);
}

static void __fastcall HookedStreamSetVolume(void* pStreamer, void* /*edx*/, float param1, float param2)
{
    uintptr_t addr = reinterpret_cast<uintptr_t>(pStreamer);
    if (addr == g_offsets.mainMusicStreamer) {
        if (param2 > 0.001f && param2 < 0.99f) {
            float duckLevel = (param2 < 0.35f) ? 0.40f : param2;
            g_engineMusicDuckScale.store(duckLevel);
        }
        else if (param2 >= 0.99f) {
            g_engineMusicDuckScale.store(1.0f);
        }
    }
    oStreamSetVolume(pStreamer, param1, param2);
}

// Called when Startopia destroys/unloads a level or sandbox mission back to the Main Menu
static void __fastcall HookedMissionDestroy(int param1)
{
    {
        std::lock_guard<std::mutex> lock(g_deckMutex);
        g_inGameplaySession = false;
        g_inEscPauseMenu = false;
        g_escPauseStartTick = 0;
        g_inBattleMusic = false;
        g_battleBufferObserved = false;
        g_activeDeckIndex = -1;
        g_lastGameplayDeck = -1;
        for (int d = 0; d < 3; ++d) {
            g_decks[d].initialized = false;
        }
    }
    LogAudio("[MissionExit] FUN_004fdb20 -> cleared gameplay session & reset deck states\n");
    oMissionDestroy(param1);
}

static DWORD WINAPI HookedGetFileAttributesA(LPCSTR lpFileName)
{
    if (lpFileName) {
        std::string lower = ToLowerStr(lpFileName);
        if (lower.find("music") != std::string::npos || lower.find("sfx\\system") != std::string::npos) {
            std::string customPath, matchingTfa;
            if (ResolveTrackFiles(lpFileName, customPath, matchingTfa) != CustomAudioExt::None) {
                return FILE_ATTRIBUTE_ARCHIVE;
            }
        }
    }
    return oGetFileAttributesA(lpFileName);
}

static HANDLE WINAPI HookedCreateFileA(
    LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes, HANDLE hTemplateFile)
{
    if (lpFileName && (dwDesiredAccess & GENERIC_READ) != 0) {
        std::string lower = ToLowerStr(lpFileName);
        bool isMusicPath = (lower.find("music") != std::string::npos);
        bool isBattlePath = (lower.find("battlesound") != std::string::npos) ||
            (lower.find("sfx\\system\\battle") != std::string::npos);

        if ((isMusicPath || isBattlePath) && (EndsWith(lower, ".tfb") || EndsWith(lower, ".tfa") || EndsWith(lower, ".wav"))) {
            std::string customPath, matchingTfa;
            CustomAudioExt ext = ResolveTrackFiles(lpFileName, customPath, matchingTfa);

            if (EndsWith(lower, ".tfb")) {
                if (ext != CustomAudioExt::None) {
                    return oCreateFileA(matchingTfa.c_str(), dwDesiredAccess, dwShareMode,
                        lpSecurityAttributes, OPEN_EXISTING, dwFlagsAndAttributes, hTemplateFile);
                }
            }
            else if (EndsWith(lower, ".tfa") || EndsWith(lower, ".wav")) {
                if (ext != CustomAudioExt::None) {
                    // Deck tracks get a silent gap after the real audio, so the engine
                    // waits before it asks for the next track.
                    double gapSec = 0.0;
                    ParseMusicTxtPlaylists();
                    {
                        std::string stem = ExtractStemLower(lpFileName);
                        std::lock_guard<std::mutex> lock(g_deckMutex);
                        if (g_stemToDeckMap.find(stem) != g_stemToDeckMap.end()) {
                            gapSec = kDeckTrackGapSeconds;
                        }
                    }

                    std::string silentPath;
                    const char* silentTarget = GetOrCreateCachedSilentTfa(customPath, ext, silentPath, gapSec)
                        ? silentPath.c_str()
                        : matchingTfa.c_str();

                    HandleTrackTransitionRequest(nullptr, lpFileName);
                    return oCreateFileA(silentTarget, dwDesiredAccess,
                        dwShareMode | FILE_SHARE_READ,
                        lpSecurityAttributes, OPEN_EXISTING, dwFlagsAndAttributes, hTemplateFile);
                }
                else if (isMusicPath) {
                    HandleTrackTransitionRequest(nullptr, lpFileName);
                }
            }
        }
    }

    return oCreateFileA(lpFileName, dwDesiredAccess, dwShareMode,
        lpSecurityAttributes, dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

// ==============================================================================
// Initialization
// ==============================================================================
static void InstallAudioHooks()
{
    if (g_hooksInstalled) return;
    InitPluginPaths();
    CleanupOldSilentTfas();

    if (MH_Initialize() != MH_OK && MH_Initialize() != MH_ERROR_ALREADY_INITIALIZED) return;

    g_engineBuildSupported = DetectEngineOffsets();
    if (!g_engineBuildSupported) {
        // The engine hooks, the DirectSound hooks and the hotkey thread need
        // build-specific game addresses. On an unknown build stay inert so the
        // game's own audio start-up is not touched.
        g_hooksInstalled = true;
        LogAudio("[Init] Unknown Startopia build; plugin disabled.\n");
        return;
    }
    LogAudio("[Init] Detected Startopia %s engine.\n", g_offsets.label);
    fnStreamIsPlaying = g_offsets.streamIsPlaying
        ? reinterpret_cast<tStreamIsPlaying>(g_offsets.streamIsPlaying)
        : nullptr;
    MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.forceTfaExt), reinterpret_cast<LPVOID>(&HookedForceTfaExt), reinterpret_cast<LPVOID*>(&oForceTfaExt));
    MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.streamStartTrack), reinterpret_cast<LPVOID>(&HookedStreamStartTrack), reinterpret_cast<LPVOID*>(&oStreamStartTrack));
    MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.streamStopTrack), reinterpret_cast<LPVOID>(&HookedStreamStopTrack), reinterpret_cast<LPVOID*>(&oStreamStopTrack));
    MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.streamSetVolume), reinterpret_cast<LPVOID>(&HookedStreamSetVolume), reinterpret_cast<LPVOID*>(&oStreamSetVolume));
    MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.missionDestroy), reinterpret_cast<LPVOID>(&HookedMissionDestroy), reinterpret_cast<LPVOID*>(&oMissionDestroy));
    MH_CreateHookApi(L"dsound.dll", "DirectSoundCreate", reinterpret_cast<LPVOID>(&HookedDirectSoundCreate), reinterpret_cast<LPVOID*>(&oDirectSoundCreate));
    MH_CreateHookApi(L"kernel32.dll", "GetFileAttributesA", reinterpret_cast<LPVOID>(&HookedGetFileAttributesA), reinterpret_cast<LPVOID*>(&oGetFileAttributesA));
    MH_CreateHookApi(L"kernel32.dll", "CreateFileA", reinterpret_cast<LPVOID>(&HookedCreateFileA), reinterpret_cast<LPVOID*>(&oCreateFileA));

    if (MH_EnableHook(MH_ALL_HOOKS) == MH_OK) {
        g_hooksInstalled = true;
        std::thread(HotkeyWatcherLoop).detach();
        LogAudio("[Init] StartopiaAudio v17 (ESC Menu Music + Frozen Timeline + %.0fs Deck Gap + Pooled Battle DSB_Play Hook) active.\n", kDeckTrackGapSeconds);
    }
}

extern "C" __declspec(dllexport) void InitializeASI()
{
    InstallAudioHooks();
    if (g_engineBuildSupported) {
        char status[128];
        std::snprintf(status, sizeof(status), "active (%s)", g_offsets.label);
        SP_LogSetStatus("StartopiaMusic", status);
    } else {
        SP_LogSetStatus("StartopiaMusic", "disabled (unknown build)");
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        InstallAudioHooks();
    }
    else if (reason == DLL_PROCESS_DETACH) {
        g_hooksInstalled = false;
        SP_LogSetStatus("StartopiaMusic", "stopped");
        g_musicPlayer.Shutdown();
        if (g_pDS) {
            g_pDS->Release();
            g_pDS = nullptr;
        }
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}

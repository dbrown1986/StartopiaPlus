// DDSConvCore.cpp - image <-> Startopia DDT texture converter.
// Uses the public domain single-header libraries stb_image, stb_image_write
// and stb_dxt. No Windows dependencies.

#define _CRT_SECURE_NO_WARNINGS

#include "DDSConvCore.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4100 4244 4245 4456 4457 4458 4505 4701 4703 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#endif

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

const int kMaxDdtSize = 4096;
const int kMinDdtSize = 4;
const int kMaxDecodeSize = 32768;
const uint64_t kMaxDecodePixels = 64ull * 1024ull * 1024ull; // 64 megapixels

enum class SourceCodec {
    Dxt1,
    Dxt3,
    Dxt5,
    Uncompressed
};

struct DdsInfo {
    int width = 0;
    int height = 0;
    int declaredMips = 1;
    SourceCodec codec = SourceCodec::Dxt1;
    int blockBytes = 8;
    int bitsPerPixel = 0;
    bool palette = false;
    uint32_t masks[4] = { 0, 0, 0, 0 };
    size_t dataOffset = 128;
    std::string formatLabel;
};

uint16_t GetU16(const unsigned char* p)
{
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t GetU32(const unsigned char* p)
{
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

void PutU32(unsigned char* p, uint32_t v)
{
    p[0] = static_cast<unsigned char>(v & 0xFF);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
    p[2] = static_cast<unsigned char>((v >> 16) & 0xFF);
    p[3] = static_cast<unsigned char>((v >> 24) & 0xFF);
}

std::string ToLower(std::string text)
{
    for (size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return text;
}

bool EndsWithNoCase(const std::string& text, const char* suffix)
{
    size_t suffixLen = strlen(suffix);
    if (text.size() < suffixLen) return false;
    return ToLower(text.substr(text.size() - suffixLen)) == ToLower(suffix);
}

void AddRepair(DdsConversionReport& report, const std::string& text)
{
    if (!report.repairs.empty()) report.repairs += "\n";
    report.repairs += text;
    report.repaired = true;
}

void SetError(DdsConversionReport& report, const std::string& text)
{
    report.success = false;
    report.error = text;
}

// Nearest power of two, limited to the range Startopia and DXT blocks accept.
// Ties round down. Values below 4 become 4 because one DXT block is 4x4.
int TargetPowerOfTwo(int value)
{
    if (value >= kMaxDdtSize) return kMaxDdtSize;
    if (value <= kMinDdtSize) return kMinDdtSize;

    int lower = kMinDdtSize;
    while (lower * 2 <= value) lower *= 2;
    int upper = lower * 2;
    if (upper > kMaxDdtSize) upper = kMaxDdtSize;
    if (upper == lower) return lower;
    return (value - lower <= upper - value) ? lower : upper;
}

int FullMipCount(int width, int height)
{
    int largest = (width > height) ? width : height;
    int count = 1;
    while (largest > 1) {
        largest >>= 1;
        ++count;
    }
    return count;
}

bool HasAlpha(const unsigned char* pixels, int width, int height)
{
    size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < count; ++i) {
        if (pixels[i * 4 + 3] != 255) return true;
    }
    return false;
}

// GIMP, Photoshop and other editors sometimes export a 32-bit image whose
// color channels are one solid color (often white) while the alpha channel
// holds the real texture, or they attach an empty alpha channel that makes the
// whole image invisible. Repair both cases so the real texture is kept.
void RepairAlphaAndSolidColor(std::vector<unsigned char>& pixels, int width, int height,
                              DdsConversionReport& report)
{
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    if (count == 0) return;

    const unsigned char firstAlpha = pixels[3];
    bool alphaUniform = true;
    for (size_t i = 1; i < count; ++i) {
        if (pixels[i * 4 + 3] != firstAlpha) {
            alphaUniform = false;
            break;
        }
    }
    if (alphaUniform && firstAlpha != 255) {
        for (size_t i = 0; i < count; ++i) pixels[i * 4 + 3] = 255;
        AddRepair(report, firstAlpha == 0
            ? "The alpha channel was empty (fully transparent). Dropped it so the real image is kept"
            : "The alpha channel was one solid value. Dropped it so the image stays visible");
    }

    const unsigned char r0 = pixels[0];
    const unsigned char g0 = pixels[1];
    const unsigned char b0 = pixels[2];
    bool rgbUniform = true;
    bool alphaVaries = false;
    for (size_t i = 0; i < count; ++i) {
        if (pixels[i * 4 + 0] != r0 || pixels[i * 4 + 1] != g0 || pixels[i * 4 + 2] != b0) {
            rgbUniform = false;
        }
        if (pixels[i * 4 + 3] != pixels[3]) alphaVaries = true;
    }
    if (rgbUniform && alphaVaries) {
        for (size_t i = 0; i < count; ++i) {
            const unsigned char a = pixels[i * 4 + 3];
            pixels[i * 4 + 0] = a;
            pixels[i * 4 + 1] = a;
            pixels[i * 4 + 2] = a;
        }
        AddRepair(report,
            "The color channels were one solid color (for example white from an editor export). "
            "Rebuilt the image from the alpha channel so the real texture is kept");
    }
}

bool ReadWholeFile(const char* path, std::vector<unsigned char>& data, std::string& error)
{
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path, "rb") != 0) file = nullptr;
#else
    file = fopen(path, "rb");
#endif
    if (!file) {
        error = "file could not be opened";
        return false;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        error = "file could not be read";
        return false;
    }
    long size = ftell(file);
    if (size < 0) {
        fclose(file);
        error = "file could not be read";
        return false;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        error = "file could not be read";
        return false;
    }
    data.resize(static_cast<size_t>(size));
    if (size > 0 && fread(data.data(), 1, data.size(), file) != data.size()) {
        fclose(file);
        error = "file could not be read completely";
        return false;
    }
    fclose(file);
    return true;
}

// Bilinear resize with premultiplied alpha, so transparent edges do not bleed
// dark colors into the image.
void ResizeRgba(const unsigned char* src, int sw, int sh,
                unsigned char* dst, int dw, int dh)
{
    const float scaleX = static_cast<float>(sw) / static_cast<float>(dw);
    const float scaleY = static_cast<float>(sh) / static_cast<float>(dh);

    for (int dy = 0; dy < dh; ++dy) {
        float fy = (static_cast<float>(dy) + 0.5f) * scaleY - 0.5f;
        int y0 = static_cast<int>(std::floor(fy));
        float ty = fy - static_cast<float>(y0);
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0;
        if (y0 >= sh) y0 = sh - 1;
        if (y1 < 0) y1 = 0;
        if (y1 >= sh) y1 = sh - 1;

        for (int dx = 0; dx < dw; ++dx) {
            float fx = (static_cast<float>(dx) + 0.5f) * scaleX - 0.5f;
            int x0 = static_cast<int>(std::floor(fx));
            float tx = fx - static_cast<float>(x0);
            int x1 = x0 + 1;
            if (x0 < 0) x0 = 0;
            if (x0 >= sw) x0 = sw - 1;
            if (x1 < 0) x1 = 0;
            if (x1 >= sw) x1 = sw - 1;

            const unsigned char* p00 = src + (static_cast<size_t>(y0) * sw + x0) * 4;
            const unsigned char* p10 = src + (static_cast<size_t>(y0) * sw + x1) * 4;
            const unsigned char* p01 = src + (static_cast<size_t>(y1) * sw + x0) * 4;
            const unsigned char* p11 = src + (static_cast<size_t>(y1) * sw + x1) * 4;

            float w00 = (1.0f - tx) * (1.0f - ty);
            float w10 = tx * (1.0f - ty);
            float w01 = (1.0f - tx) * ty;
            float w11 = tx * ty;

            float a = w00 * p00[3] + w10 * p10[3] + w01 * p01[3] + w11 * p11[3];
            float rgb[3];
            for (int k = 0; k < 3; ++k) {
                float premul = w00 * (p00[k] * p00[3] / 255.0f)
                             + w10 * (p10[k] * p10[3] / 255.0f)
                             + w01 * (p01[k] * p01[3] / 255.0f)
                             + w11 * (p11[k] * p11[3] / 255.0f);
                rgb[k] = (a > 0.001f) ? (premul * 255.0f / a) : 0.0f;
            }

            unsigned char* out = dst + (static_cast<size_t>(dy) * dw + dx) * 4;
            for (int k = 0; k < 3; ++k) {
                float v = rgb[k];
                if (v < 0.0f) v = 0.0f;
                if (v > 255.0f) v = 255.0f;
                out[k] = static_cast<unsigned char>(v + 0.5f);
            }
            if (a < 0.0f) a = 0.0f;
            if (a > 255.0f) a = 255.0f;
            out[3] = static_cast<unsigned char>(a + 0.5f);
        }
    }
}

// 2x2 box filter for the next mip level. Edge pixels repeat when one side is 1.
void BuildMip(const unsigned char* src, int sw, int sh, unsigned char* dst, int dw, int dh)
{
    for (int y = 0; y < dh; ++y) {
        int y0 = y * 2;
        int y1 = (y0 + 1 < sh) ? (y0 + 1) : y0;
        for (int x = 0; x < dw; ++x) {
            int x0 = x * 2;
            int x1 = (x0 + 1 < sw) ? (x0 + 1) : x0;
            const unsigned char* a = src + (static_cast<size_t>(y0) * sw + x0) * 4;
            const unsigned char* b = src + (static_cast<size_t>(y0) * sw + x1) * 4;
            const unsigned char* c = src + (static_cast<size_t>(y1) * sw + x0) * 4;
            const unsigned char* d = src + (static_cast<size_t>(y1) * sw + x1) * 4;
            unsigned char* o = dst + (static_cast<size_t>(y) * dw + x) * 4;
            for (int k = 0; k < 4; ++k) {
                o[k] = static_cast<unsigned char>((a[k] + b[k] + c[k] + d[k] + 2) >> 2);
            }
        }
    }
}

// Compresses one mip level into DXT1 (8 bytes per block) or DXT5 (16 bytes).
size_t CompressLevel(const unsigned char* pixels, int w, int h, bool withAlpha, unsigned char* out)
{
    const int blocksX = (w + 3) >> 2;
    const int blocksY = (h + 3) >> 2;
    const int blockBytes = withAlpha ? 16 : 8;
    unsigned char block[64];
    unsigned char* dst = out;

    for (int by = 0; by < blocksY; ++by) {
        for (int bx = 0; bx < blocksX; ++bx) {
            for (int y = 0; y < 4; ++y) {
                int sy = by * 4 + y;
                if (sy >= h) sy = h - 1;
                for (int x = 0; x < 4; ++x) {
                    int sx = bx * 4 + x;
                    if (sx >= w) sx = w - 1;
                    memcpy(block + (y * 4 + x) * 4,
                           pixels + (static_cast<size_t>(sy) * w + sx) * 4, 4);
                }
            }
            stb_compress_dxt_block(dst, block, withAlpha ? 1 : 0, STB_DXT_HIGHQUAL);
            dst += blockBytes;
        }
    }
    return static_cast<size_t>(dst - out);
}

void BuildDdtHeader(unsigned char* header, int w, int h, int mips, const char* fourcc, uint32_t topLevelBytes)
{
    memset(header, 0, 128);
    memcpy(header, "DDS ", 4);
    PutU32(header + 4, 124);            // header size
    PutU32(header + 8, 0x001A1007u);    // flags, same as the game's own DDT files
    PutU32(header + 12, static_cast<uint32_t>(h));
    PutU32(header + 16, static_cast<uint32_t>(w));
    PutU32(header + 20, topLevelBytes); // linear size of the biggest level
    PutU32(header + 24, 0);
    PutU32(header + 28, static_cast<uint32_t>(mips));
    // 44 reserved bytes stay zero
    PutU32(header + 76, 32);            // pixel format size
    PutU32(header + 80, 4);             // pixel format flag: four character code
    memcpy(header + 84, fourcc, 4);
    PutU32(header + 88, 0);             // bits per pixel (compressed)
    PutU32(header + 92, 0x00FF0000u);
    PutU32(header + 96, 0x0000FF00u);
    PutU32(header + 100, 0x000000FFu);
    PutU32(header + 104, 0xFF000000u);
    PutU32(header + 108, 0x00401008u);  // caps: texture, mipmap, complex
}

bool WriteBytes(const char* path, const unsigned char* data, size_t size, std::string& error)
{
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path, "wb") != 0) file = nullptr;
#else
    file = fopen(path, "wb");
#endif
    if (!file) {
        error = "the output file could not be opened for writing";
        return false;
    }
    bool ok = (size == 0) || (fwrite(data, 1, size, file) == size);
    if (fclose(file) != 0) ok = false;
    if (!ok) {
        remove(path);
        error = "the output file could not be written";
        return false;
    }
    return true;
}

// Uncompressed true-color TGA, top-left origin, 24-bit when opaque and
// 32-bit when the image uses alpha.
bool WriteTga(const char* path, const unsigned char* pixels, int width, int height, bool withAlpha, std::string& error)
{
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path, "wb") != 0) file = nullptr;
#else
    file = fopen(path, "wb");
#endif
    if (!file) {
        error = "the output file could not be opened for writing";
        return false;
    }

    const int channels = withAlpha ? 4 : 3;
    unsigned char header[18] = { 0 };
    header[2] = 2; // uncompressed true-color
    header[12] = static_cast<unsigned char>(width & 0xFF);
    header[13] = static_cast<unsigned char>((width >> 8) & 0xFF);
    header[14] = static_cast<unsigned char>(height & 0xFF);
    header[15] = static_cast<unsigned char>((height >> 8) & 0xFF);
    header[16] = static_cast<unsigned char>(channels * 8);
    header[17] = static_cast<unsigned char>((withAlpha ? 8 : 0) | 0x20); // top-left origin

    bool ok = (fwrite(header, 1, sizeof(header), file) == sizeof(header));
    std::vector<unsigned char> row(static_cast<size_t>(width) * channels);
    for (int y = 0; y < height && ok; ++y) {
        const unsigned char* src = pixels + static_cast<size_t>(y) * width * 4;
        for (int x = 0; x < width; ++x) {
            unsigned char* dst = row.data() + static_cast<size_t>(x) * channels;
            dst[0] = src[x * 4 + 2]; // B
            dst[1] = src[x * 4 + 1]; // G
            dst[2] = src[x * 4 + 0]; // R
            if (withAlpha) dst[3] = src[x * 4 + 3];
        }
        ok = (fwrite(row.data(), 1, row.size(), file) == row.size());
    }
    if (fclose(file) != 0) ok = false;
    if (!ok) {
        remove(path);
        error = "the output TGA file could not be written";
        return false;
    }
    return true;
}

std::string FourCcText(const unsigned char* p)
{
    std::string text;
    for (int i = 0; i < 4; ++i) {
        unsigned char c = p[i];
        text += (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
    }
    return text;
}

void Expand565(uint16_t color, int& r, int& g, int& b)
{
    int r5 = (color >> 11) & 0x1F;
    int g6 = (color >> 5) & 0x3F;
    int b5 = color & 0x1F;
    r = (r5 << 3) | (r5 >> 2);
    g = (g6 << 2) | (g6 >> 4);
    b = (b5 << 3) | (b5 >> 2);
}

void DecodeColorBlock(const unsigned char* src, bool forceFourColor, unsigned char out[16][4])
{
    uint16_t c0 = GetU16(src);
    uint16_t c1 = GetU16(src + 2);
    int r[4], g[4], b[4];
    Expand565(c0, r[0], g[0], b[0]);
    Expand565(c1, r[1], g[1], b[1]);

    bool fourColor = forceFourColor || (c0 > c1);
    if (fourColor) {
        r[2] = (2 * r[0] + r[1] + 1) / 3;
        g[2] = (2 * g[0] + g[1] + 1) / 3;
        b[2] = (2 * b[0] + b[1] + 1) / 3;
        r[3] = (r[0] + 2 * r[1] + 1) / 3;
        g[3] = (g[0] + 2 * g[1] + 1) / 3;
        b[3] = (b[0] + 2 * b[1] + 1) / 3;
    }
    else {
        r[2] = (r[0] + r[1]) / 2;
        g[2] = (g[0] + g[1]) / 2;
        b[2] = (b[0] + b[1]) / 2;
        r[3] = 0;
        g[3] = 0;
        b[3] = 0;
    }

    for (int i = 0; i < 16; ++i) {
        int row = i >> 2;
        int col = i & 3;
        int code = (src[4 + row] >> (col * 2)) & 3;
        out[i][0] = static_cast<unsigned char>(r[code]);
        out[i][1] = static_cast<unsigned char>(g[code]);
        out[i][2] = static_cast<unsigned char>(b[code]);
        out[i][3] = (code == 3 && !fourColor) ? 0 : 255;
    }
}

void DecodeAlphaBlockBc3(const unsigned char* src, unsigned char out[16][4])
{
    unsigned char a[8];
    a[0] = src[0];
    a[1] = src[1];
    if (a[0] > a[1]) {
        for (int i = 1; i <= 6; ++i) {
            a[i + 1] = static_cast<unsigned char>(((7 - i) * a[0] + i * a[1] + 3) / 7);
        }
    }
    else {
        for (int i = 1; i <= 4; ++i) {
            a[i + 1] = static_cast<unsigned char>(((5 - i) * a[0] + i * a[1] + 2) / 5);
        }
        a[6] = 0;
        a[7] = 255;
    }

    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) {
        bits |= static_cast<uint64_t>(src[2 + i]) << (8 * i);
    }
    for (int i = 0; i < 16; ++i) {
        int code = static_cast<int>((bits >> (3 * i)) & 7u);
        out[i][3] = a[code];
    }
}

void DecodeAlphaBlockBc2(const unsigned char* src, unsigned char out[16][4])
{
    for (int i = 0; i < 16; ++i) {
        int nibble = (src[i >> 1] >> ((i & 1) ? 4 : 0)) & 0x0F;
        out[i][3] = static_cast<unsigned char>(nibble * 17);
    }
}

int MaskChannel(uint32_t pixel, uint32_t mask)
{
    if (mask == 0) return 0;
    int shift = 0;
    while (shift < 32 && ((mask >> shift) & 1u) == 0) ++shift;
    uint32_t maxValue = mask >> shift;
    if (maxValue == 0) return 0;
    uint32_t value = (pixel >> shift) & maxValue;
    return static_cast<int>((value * 255u + maxValue / 2u) / maxValue);
}

bool DecodeDds(const std::vector<unsigned char>& file, std::vector<unsigned char>& rgba,
               DdsInfo& info, std::string& error)
{
    if (file.size() < 128 || memcmp(file.data(), "DDS ", 4) != 0) {
        error = "not a valid DDS/DDT file (missing DDS header)";
        return false;
    }

    uint32_t width = GetU32(file.data() + 16);
    uint32_t height = GetU32(file.data() + 12);
    if (width == 0 || height == 0 || width > static_cast<uint32_t>(kMaxDecodeSize)
        || height > static_cast<uint32_t>(kMaxDecodeSize)
        || static_cast<uint64_t>(width) * static_cast<uint64_t>(height) > kMaxDecodePixels) {
        error = "DDS/DDT size is invalid or above the supported limit of 64 megapixels";
        return false;
    }

    info.width = static_cast<int>(width);
    info.height = static_cast<int>(height);
    info.declaredMips = static_cast<int>(GetU32(file.data() + 28));
    if (info.declaredMips <= 0) info.declaredMips = 1;

    uint32_t pfFlags = GetU32(file.data() + 80);
    const unsigned char* fourcc = file.data() + 84;
    std::string fourccText = FourCcText(fourcc);
    size_t dataOffset = 128;

    if (memcmp(fourcc, "DX10", 4) == 0) {
        if (file.size() < 148) {
            error = "DDS file has a DX10 header but is too short";
            return false;
        }
        uint32_t dxgi = GetU32(file.data() + 128);
        dataOffset = 148;
        if (dxgi == 70 || dxgi == 71 || dxgi == 72) {
            info.codec = SourceCodec::Dxt1;
            info.blockBytes = 8;
            info.formatLabel = "DXT1 (DX10)";
        }
        else if (dxgi == 73 || dxgi == 74 || dxgi == 75) {
            info.codec = SourceCodec::Dxt3;
            info.blockBytes = 16;
            info.formatLabel = "DXT3 (DX10)";
        }
        else if (dxgi == 76 || dxgi == 77 || dxgi == 78) {
            info.codec = SourceCodec::Dxt5;
            info.blockBytes = 16;
            info.formatLabel = "DXT5 (DX10)";
        }
        else {
            char text[160];
            snprintf(text, sizeof(text), "unsupported DX10 pixel format %lu (only DXT1, DXT3 and DXT5 can be read)",
                     static_cast<unsigned long>(dxgi));
            error = text;
            return false;
        }
    }
    else if (memcmp(fourcc, "DXT1", 4) == 0) {
        info.codec = SourceCodec::Dxt1;
        info.blockBytes = 8;
        info.formatLabel = "DXT1";
    }
    else if (memcmp(fourcc, "DXT3", 4) == 0) {
        info.codec = SourceCodec::Dxt3;
        info.blockBytes = 16;
        info.formatLabel = "DXT3";
    }
    else if (memcmp(fourcc, "DXT5", 4) == 0) {
        info.codec = SourceCodec::Dxt5;
        info.blockBytes = 16;
        info.formatLabel = "DXT5";
    }
    else if ((pfFlags & 0x20u) != 0) {
        // 8-bit palettized DDS: a 256-entry BGRA palette follows the header.
        info.codec = SourceCodec::Uncompressed;
        info.bitsPerPixel = 8;
        info.palette = true;
        info.dataOffset = 128 + 1024;
        info.formatLabel = "8-bit palettized";
    }
    else if ((pfFlags & 0x40u) != 0 || (pfFlags & 0x20000u) != 0) {
        // RGB or luminance uncompressed pixels.
        info.codec = SourceCodec::Uncompressed;
        info.bitsPerPixel = static_cast<int>(GetU32(file.data() + 88));
        info.masks[0] = GetU32(file.data() + 92);
        info.masks[1] = GetU32(file.data() + 96);
        info.masks[2] = GetU32(file.data() + 100);
        info.masks[3] = GetU32(file.data() + 104);
        if (info.bitsPerPixel != 8 && info.bitsPerPixel != 16
            && info.bitsPerPixel != 24 && info.bitsPerPixel != 32) {
            char text[160];
            snprintf(text, sizeof(text), "unsupported uncompressed DDS pixel size %d bits (only 8, 16, 24 and 32 are read)",
                     info.bitsPerPixel);
            error = text;
            return false;
        }
        char label[80];
        snprintf(label, sizeof(label), "uncompressed %d-bit%s", info.bitsPerPixel,
                 info.masks[3] ? " RGBA" : " RGB");
        info.formatLabel = label;
    }
    else {
        error = "unsupported DDS/DDT pixel format '" + fourccText + "' (only DXT1, DXT3 and DXT5 can be read)";
        return false;
    }

    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    rgba.assign(pixelCount * 4, 0);

    if (info.codec == SourceCodec::Uncompressed) {
        const size_t bytesPerPixel = static_cast<size_t>(info.bitsPerPixel / 8);
        const size_t needed = dataOffset + pixelCount * bytesPerPixel;
        if (file.size() < needed) {
            error = "DDS pixel data is truncated";
            return false;
        }
        const unsigned char* src = file.data() + dataOffset;
        if (info.palette) {
            const unsigned char* palette = file.data() + 128;
            for (size_t i = 0; i < pixelCount; ++i) {
                const unsigned char* entry = palette + static_cast<size_t>(src[i]) * 4;
                unsigned char* out = rgba.data() + i * 4;
                out[0] = entry[2];
                out[1] = entry[1];
                out[2] = entry[0];
                out[3] = entry[3];
            }
            return true;
        }
        for (size_t i = 0; i < pixelCount; ++i) {
            uint32_t pixel = 0;
            for (size_t b = 0; b < bytesPerPixel; ++b) {
                pixel |= static_cast<uint32_t>(src[i * bytesPerPixel + b]) << (8 * b);
            }
            unsigned char* out = rgba.data() + i * 4;
            if (info.bitsPerPixel == 8 && info.masks[1] == 0 && info.masks[2] == 0) {
                // 8-bit luminance or 8-bit R-only DDS: repeat the value to RGB.
                unsigned char lum = static_cast<unsigned char>(MaskChannel(pixel, info.masks[0] ? info.masks[0] : 0xFFu));
                out[0] = lum;
                out[1] = lum;
                out[2] = lum;
                out[3] = info.masks[3] ? static_cast<unsigned char>(MaskChannel(pixel, info.masks[3])) : 255;
                continue;
            }
            out[0] = static_cast<unsigned char>(MaskChannel(pixel, info.masks[0]));
            out[1] = static_cast<unsigned char>(MaskChannel(pixel, info.masks[1]));
            out[2] = static_cast<unsigned char>(MaskChannel(pixel, info.masks[2]));
            out[3] = info.masks[3] ? static_cast<unsigned char>(MaskChannel(pixel, info.masks[3])) : 255;
        }
        return true;
    }

    const size_t blocksX = (static_cast<size_t>(width) + 3) / 4;
    const size_t blocksY = (static_cast<size_t>(height) + 3) / 4;
    const size_t needed = dataOffset + blocksX * blocksY * static_cast<size_t>(info.blockBytes);
    if (file.size() < needed) {
        error = "DDS pixel data is truncated";
        return false;
    }

    for (size_t by = 0; by < blocksY; ++by) {
        for (size_t bx = 0; bx < blocksX; ++bx) {
            const unsigned char* blk = file.data() + dataOffset
                + (by * blocksX + bx) * static_cast<size_t>(info.blockBytes);
            unsigned char pixels[16][4];
            if (info.codec == SourceCodec::Dxt1) {
                DecodeColorBlock(blk, false, pixels);
            }
            else {
                DecodeColorBlock(blk + 8, true, pixels);
                if (info.codec == SourceCodec::Dxt3) DecodeAlphaBlockBc2(blk, pixels);
                else DecodeAlphaBlockBc3(blk, pixels);
            }
            for (int y = 0; y < 4; ++y) {
                size_t py = by * 4 + static_cast<size_t>(y);
                if (py >= static_cast<size_t>(height)) continue;
                for (int x = 0; x < 4; ++x) {
                    size_t px = bx * 4 + static_cast<size_t>(x);
                    if (px >= static_cast<size_t>(width)) continue;
                    memcpy(rgba.data() + (py * width + px) * 4, pixels[y * 4 + x], 4);
                }
            }
        }
    }
    return true;
}

std::string ImageFormatName(const char* path, const unsigned char* magic, size_t magicSize)
{
    if (magicSize >= 8 && memcmp(magic, "\x89PNG\r\n\x1a\n", 8) == 0) return "PNG";
    if (magicSize >= 3 && magic[0] == 0xFF && magic[1] == 0xD8 && magic[2] == 0xFF) return "JPEG";
    if (magicSize >= 2 && magic[0] == 'B' && magic[1] == 'M') return "BMP";
    if (magicSize >= 4 && memcmp(magic, "GIF8", 4) == 0) return "GIF";
    if (magicSize >= 4 && memcmp(magic, "8BPS", 4) == 0) return "PSD";

    std::string lower = ToLower(path ? path : "");
    if (EndsWithNoCase(lower, ".tga")) return "TGA";
    if (EndsWithNoCase(lower, ".bmp")) return "BMP";
    if (EndsWithNoCase(lower, ".png")) return "PNG";
    if (EndsWithNoCase(lower, ".jpg") || EndsWithNoCase(lower, ".jpeg")) return "JPEG";
    return "image";
}

std::string ImageFormatFromFile(const char* path)
{
    unsigned char magic[8] = { 0 };
    size_t got = 0;
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path, "rb") != 0) file = nullptr;
#else
    file = fopen(path, "rb");
#endif
    if (file) {
        got = fread(magic, 1, sizeof(magic), file);
        fclose(file);
    }
    return ImageFormatName(path, magic, got);
}

std::string BaseName(const std::string& path)
{
    size_t pos = path.find_last_of("\\/");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

// Bilinear resize for one-channel data (alpha masks).
std::vector<unsigned char> ResizeGray(const std::vector<unsigned char>& src, int sw, int sh,
                                      int dw, int dh)
{
    std::vector<unsigned char> dst(static_cast<size_t>(dw) * static_cast<size_t>(dh));
    const float scaleX = static_cast<float>(sw) / static_cast<float>(dw);
    const float scaleY = static_cast<float>(sh) / static_cast<float>(dh);
    for (int dy = 0; dy < dh; ++dy) {
        float fy = (static_cast<float>(dy) + 0.5f) * scaleY - 0.5f;
        int y0 = static_cast<int>(std::floor(fy));
        float ty = fy - static_cast<float>(y0);
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0;
        if (y0 >= sh) y0 = sh - 1;
        if (y1 < 0) y1 = 0;
        if (y1 >= sh) y1 = sh - 1;
        for (int dx = 0; dx < dw; ++dx) {
            float fx = (static_cast<float>(dx) + 0.5f) * scaleX - 0.5f;
            int x0 = static_cast<int>(std::floor(fx));
            float tx = fx - static_cast<float>(x0);
            int x1 = x0 + 1;
            if (x0 < 0) x0 = 0;
            if (x0 >= sw) x0 = sw - 1;
            if (x1 < 0) x1 = 0;
            if (x1 >= sw) x1 = sw - 1;
            const float top = src[static_cast<size_t>(y0) * sw + x0] * (1.0f - tx)
                            + src[static_cast<size_t>(y0) * sw + x1] * tx;
            const float bottom = src[static_cast<size_t>(y1) * sw + x0] * (1.0f - tx)
                               + src[static_cast<size_t>(y1) * sw + x1] * tx;
            float value = top * (1.0f - ty) + bottom * ty;
            if (value < 0.0f) value = 0.0f;
            if (value > 255.0f) value = 255.0f;
            dst[static_cast<size_t>(dy) * dw + dx] = static_cast<unsigned char>(value + 0.5f);
        }
    }
    return dst;
}

// Reads one value per pixel from a mask file. DDT/DDS masks use their alpha
// channel. Image masks use their alpha channel when it varies, and otherwise
// the luminance (for example a greyscale PNG mask).
bool LoadMaskGray(const char* maskPath, int& width, int& height,
                  std::vector<unsigned char>& gray, std::string& error)
{
    std::vector<unsigned char> rgba;
    bool fromDds = false;
    unsigned char magic[8] = { 0 };
    size_t magicSize = 0;
    {
        FILE* file = nullptr;
#if defined(_MSC_VER)
        if (fopen_s(&file, maskPath, "rb") != 0) file = nullptr;
#else
        file = fopen(maskPath, "rb");
#endif
        if (!file) {
            error = "the file could not be opened";
            return false;
        }
        magicSize = fread(magic, 1, sizeof(magic), file);
        fclose(file);
    }
    if (magicSize >= 4 && memcmp(magic, "DDS ", 4) == 0) {
        std::vector<unsigned char> bytes;
        DdsInfo info;
        if (!ReadWholeFile(maskPath, bytes, error)) return false;
        if (!DecodeDds(bytes, rgba, info, error)) return false;
        width = info.width;
        height = info.height;
        fromDds = true;
    }
    else {
        int channels = 0;
        if (!stbi_info(maskPath, &width, &height, &channels)) {
            error = "not a readable image or DDT/DDS texture";
            return false;
        }
        if (width <= 0 || height <= 0 || width > kMaxDecodeSize || height > kMaxDecodeSize
            || static_cast<uint64_t>(width) * static_cast<uint64_t>(height) > kMaxDecodePixels) {
            error = "the image size is invalid or above the supported limit of 64 megapixels";
            return false;
        }
        int fileChannels = 0;
        unsigned char* decoded = stbi_load(maskPath, &width, &height, &fileChannels, 4);
        if (!decoded) {
            error = "the image data could not be decoded";
            return false;
        }
        const size_t byteCount = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
        rgba.assign(decoded, decoded + byteCount);
        stbi_image_free(decoded);
    }

    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    gray.resize(count);
    if (fromDds || HasAlpha(rgba.data(), width, height)) {
        for (size_t i = 0; i < count; ++i) gray[i] = rgba[i * 4 + 3];
    }
    else {
        for (size_t i = 0; i < count; ++i) {
            gray[i] = static_cast<unsigned char>(
                (77u * rgba[i * 4 + 0] + 150u * rgba[i * 4 + 1] + 29u * rgba[i * 4 + 2] + 128u) >> 8);
        }
    }
    return true;
}

// Combines the alpha of maskPath into the RGBA pixels. The mask is resized to
// the image size when needed and multiplied with the existing alpha, so an
// opaque image gets the mask alpha unchanged.
bool ApplyAlphaMask(const char* maskPath, std::vector<unsigned char>& pixels, int width, int height,
                    std::string& applied, std::string& error)
{
    int maskW = 0;
    int maskH = 0;
    std::vector<unsigned char> gray;
    if (!LoadMaskGray(maskPath, maskW, maskH, gray, error)) {
        error = std::string("alpha mask '") + BaseName(maskPath) + "': " + error;
        return false;
    }
    if (maskW != width || maskH != height) {
        gray = ResizeGray(gray, maskW, maskH, width, height);
    }
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < count; ++i) {
        const unsigned int a = pixels[i * 4 + 3];
        const unsigned int m = gray[i];
        pixels[i * 4 + 3] = static_cast<unsigned char>((a * m + 127u) / 255u);
    }
    char text[280];
    snprintf(text, sizeof(text), "Applied alpha from mask %s (%dx%d%s)",
             BaseName(maskPath).c_str(), maskW, maskH,
             (maskW != width || maskH != height) ? ", resized to the image size" : "");
    applied = text;
    return true;
}

bool EncodeDdt(const char* destPath, const unsigned char* srcPixels, int srcW, int srcH,
               bool sourceIsDds, const DdsInfo& ddsInfo, DdsConversionReport& report)
{
    const int targetW = TargetPowerOfTwo(srcW);
    const int targetH = TargetPowerOfTwo(srcH);
    std::vector<unsigned char> resized;
    const unsigned char* top = srcPixels;

    if (targetW != srcW || targetH != srcH) {
        char text[220];
        if (srcW > kMaxDdtSize || srcH > kMaxDdtSize) {
            snprintf(text, sizeof(text),
                     "Reduced %dx%d to %dx%d to meet the 4096 pixel Startopia limit and power-of-two rule",
                     srcW, srcH, targetW, targetH);
        }
        else {
            snprintf(text, sizeof(text),
                     "Resized %dx%d to %dx%d to meet the power-of-two and 4x4 DXT block rules",
                     srcW, srcH, targetW, targetH);
        }
        AddRepair(report, text);
        resized.resize(static_cast<size_t>(targetW) * static_cast<size_t>(targetH) * 4);
        ResizeRgba(srcPixels, srcW, srcH, resized.data(), targetW, targetH);
        top = resized.data();
    }

    if (sourceIsDds) {
        if (ddsInfo.codec != SourceCodec::Dxt1 && ddsInfo.codec != SourceCodec::Dxt5) {
            AddRepair(report, "Re-encoded the non-DXT1/5 DDS pixels (" + ddsInfo.formatLabel
                              + ") into a compliant DXT texture");
        }
        int fullMips = FullMipCount(targetW, targetH);
        if (ddsInfo.declaredMips < fullMips) {
            char text[160];
            snprintf(text, sizeof(text),
                     "Rebuilt the full mip chain: source declared %d level%s, Startopia needs %d",
                     ddsInfo.declaredMips, ddsInfo.declaredMips == 1 ? "" : "s", fullMips);
            AddRepair(report, text);
        }
    }

    const bool alpha = HasAlpha(top, targetW, targetH);
    const int levelCount = FullMipCount(targetW, targetH);
    if (levelCount > 16) {
        SetError(report, "mip chain is too long");
        return false;
    }

    std::vector<int> lw(static_cast<size_t>(levelCount), 1);
    std::vector<int> lh(static_cast<size_t>(levelCount), 1);
    size_t chainPixels = 0;
    lw[0] = targetW;
    lh[0] = targetH;
    chainPixels = static_cast<size_t>(targetW) * static_cast<size_t>(targetH);
    for (int i = 1; i < levelCount; ++i) {
        lw[i] = lw[i - 1] > 1 ? (lw[i - 1] >> 1) : 1;
        lh[i] = lh[i - 1] > 1 ? (lh[i - 1] >> 1) : 1;
        chainPixels += static_cast<size_t>(lw[i]) * static_cast<size_t>(lh[i]);
    }

    std::vector<unsigned char> chain(chainPixels * 4);
    memcpy(chain.data(), top, static_cast<size_t>(targetW) * static_cast<size_t>(targetH) * 4);
    std::vector<size_t> offsets(static_cast<size_t>(levelCount), 0);
    size_t offset = static_cast<size_t>(targetW) * static_cast<size_t>(targetH);
    for (int i = 1; i < levelCount; ++i) {
        offsets[i] = offset;
        unsigned char* prev = chain.data() + offsets[i - 1] * 4;
        unsigned char* next = chain.data() + offsets[i] * 4;
        BuildMip(prev, lw[i - 1], lh[i - 1], next, lw[i], lh[i]);
        offset += static_cast<size_t>(lw[i]) * static_cast<size_t>(lh[i]);
    }

    const int blockBytes = alpha ? 16 : 8;
    const char* fourcc = alpha ? "DXT5" : "DXT1";
    size_t dataBytes = 0;
    for (int i = 0; i < levelCount; ++i) {
        size_t bx = static_cast<size_t>((lw[i] + 3) >> 2);
        size_t by = static_cast<size_t>((lh[i] + 3) >> 2);
        dataBytes += bx * by * static_cast<size_t>(blockBytes);
    }

    std::vector<unsigned char> out(128 + dataBytes, 0);
    const uint32_t topLevelBytes = static_cast<uint32_t>(
        ((targetW + 3) >> 2) * ((targetH + 3) >> 2) * blockBytes);
    unsigned char header[128];
    BuildDdtHeader(header, targetW, targetH, levelCount, fourcc, topLevelBytes);
    memcpy(out.data(), header, sizeof(header));

    unsigned char* dst = out.data() + 128;
    for (int i = 0; i < levelCount; ++i) {
        dst += CompressLevel(chain.data() + offsets[i] * 4, lw[i], lh[i], alpha, dst);
    }

    std::string error;
    if (!WriteBytes(destPath, out.data(), out.size(), error)) {
        SetError(report, error);
        return false;
    }

    report.width = targetW;
    report.height = targetH;
    report.mipCount = levelCount;
    report.alpha = alpha;
    report.outputFormat = alpha ? "DDT (DXT5)" : "DDT (DXT1)";
    return true;
}

bool WriteImage(const char* destPath, DdsOutputFormat format, const unsigned char* pixels,
                int width, int height, bool hasAlpha, DdsConversionReport& report)
{
    std::string error;
    if (format == DdsOutputFormat::TGA) {
        if (!WriteTga(destPath, pixels, width, height, hasAlpha, error)) {
            SetError(report, error);
            return false;
        }
        report.outputFormat = hasAlpha ? "TGA (32-bit)" : "TGA (24-bit)";
        return true;
    }

    // JPEG never stores alpha, so it always uses 3 packed color channels.
    const bool writeAlpha = hasAlpha && (format != DdsOutputFormat::JPEG);
    const int comp = writeAlpha ? 4 : 3;
    // stb_image_write expects tightly packed pixels. The decoder always works
    // in RGBA, so pack RGB rows when the image has no alpha.
    std::vector<unsigned char> packed;
    const unsigned char* writePixels = pixels;
    if (comp == 3) {
        packed.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 3);
        for (size_t i = 0; i < static_cast<size_t>(width) * static_cast<size_t>(height); ++i) {
            packed[i * 3 + 0] = pixels[i * 4 + 0];
            packed[i * 3 + 1] = pixels[i * 4 + 1];
            packed[i * 3 + 2] = pixels[i * 4 + 2];
        }
        writePixels = packed.data();
    }

    int ok = 0;
    if (format == DdsOutputFormat::PNG) {
        ok = stbi_write_png(destPath, width, height, comp, writePixels, width * comp);
        if (ok) report.outputFormat = hasAlpha ? "PNG (RGBA)" : "PNG (RGB)";
    }
    else if (format == DdsOutputFormat::BMP) {
        ok = stbi_write_bmp(destPath, width, height, comp, writePixels);
        if (ok) report.outputFormat = hasAlpha ? "BMP (32-bit)" : "BMP (24-bit)";
    }
    else if (format == DdsOutputFormat::JPEG) {
        ok = stbi_write_jpg(destPath, width, height, 3, writePixels, 95);
        if (ok) report.outputFormat = "JPEG (quality 95)";
    }

    if (!ok) {
        remove(destPath);
        SetError(report, "the output image could not be written");
        return false;
    }
    return true;
}

} // namespace

bool IsDdtFile(const char* sourcePath)
{
    if (!sourcePath || !sourcePath[0]) return false;
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, sourcePath, "rb") != 0) file = nullptr;
#else
    file = fopen(sourcePath, "rb");
#endif
    if (!file) return false;
    unsigned char magic[4] = { 0 };
    size_t got = fread(magic, 1, 4, file);
    fclose(file);
    return got == 4 && memcmp(magic, "DDS ", 4) == 0;
}

DdsOutputFormat ResolveDdsOutputFormat(const char* sourcePath, DdsOutputFormat requested)
{
    if (requested != DdsOutputFormat::Auto) return requested;
    return IsDdtFile(sourcePath) ? DdsOutputFormat::TGA : DdsOutputFormat::DDT;
}

const char* DdsOutputExtension(DdsOutputFormat format)
{
    switch (format) {
    case DdsOutputFormat::TGA: return ".tga";
    case DdsOutputFormat::PNG: return ".png";
    case DdsOutputFormat::BMP: return ".bmp";
    case DdsOutputFormat::JPEG: return ".jpg";
    case DdsOutputFormat::DDT:
    case DdsOutputFormat::Auto:
    default: return ".ddt";
    }
}

const char* DdsOutputFormatName(DdsOutputFormat format)
{
    switch (format) {
    case DdsOutputFormat::Auto: return "Auto";
    case DdsOutputFormat::DDT: return "DDT";
    case DdsOutputFormat::TGA: return "TGA";
    case DdsOutputFormat::PNG: return "PNG";
    case DdsOutputFormat::BMP: return "BMP";
    case DdsOutputFormat::JPEG: return "JPEG";
    default: return "DDT";
    }
}

bool DecodeDdsPreview(const char* sourcePath, DdsPreviewImage* image, const char* alphaMaskPath) try
{
    if (!image) return false;
    *image = DdsPreviewImage();
    if (!sourcePath || !sourcePath[0]) return false;

    std::vector<unsigned char> pixels;
    DdsInfo ddsInfo;
    int width = 0;
    int height = 0;
    std::string label;

    unsigned char magic[8] = { 0 };
    size_t magicSize = 0;
    {
        FILE* file = nullptr;
#if defined(_MSC_VER)
        if (fopen_s(&file, sourcePath, "rb") != 0) file = nullptr;
#else
        file = fopen(sourcePath, "rb");
#endif
        if (!file) return false;
        magicSize = fread(magic, 1, sizeof(magic), file);
        fclose(file);
    }

    if (magicSize >= 4 && memcmp(magic, "DDS ", 4) == 0) {
        std::vector<unsigned char> bytes;
        std::string error;
        if (!ReadWholeFile(sourcePath, bytes, error)) return false;
        if (!DecodeDds(bytes, pixels, ddsInfo, error)) return false;
        width = ddsInfo.width;
        height = ddsInfo.height;
        label = ddsInfo.formatLabel + " DDS/DDT";
    }
    else {
        int channels = 0;
        if (!stbi_info(sourcePath, &width, &height, &channels)) return false;
        if (width <= 0 || height <= 0 || width > kMaxDecodeSize || height > kMaxDecodeSize
            || static_cast<uint64_t>(width) * static_cast<uint64_t>(height) > kMaxDecodePixels) {
            return false;
        }
        int fileChannels = 0;
        unsigned char* decoded = stbi_load(sourcePath, &width, &height, &fileChannels, 4);
        if (!decoded) return false;
        pixels.assign(decoded, decoded + static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
        stbi_image_free(decoded);

        char text[96];
        snprintf(text, sizeof(text), "%s (%d channel%s)", ImageFormatFromFile(sourcePath).c_str(),
                 channels, channels == 1 ? "" : "s");
        label = text;
    }

    DdsConversionReport report;
    if (alphaMaskPath && alphaMaskPath[0]) {
        std::string applied;
        std::string maskError;
        if (!ApplyAlphaMask(alphaMaskPath, pixels, width, height, applied, maskError)) return false;
        image->alphaMask = applied;
    }
    RepairAlphaAndSolidColor(pixels, width, height, report);

    image->width = width;
    image->height = height;
    image->alpha = HasAlpha(pixels.data(), width, height);
    image->sourceFormat = label;
    image->repairs = report.repairs;
    image->rgba.swap(pixels);
    return true;
}
catch (const std::bad_alloc&) {
    if (image) *image = DdsPreviewImage();
    return false;
}

bool ConvertDdsTexture(const char* sourcePath, const char* destPath,
                       DdsOutputFormat requestedFormat, DdsConversionReport* report,
                       const char* alphaMaskPath) try
{
    DdsConversionReport local;
    DdsConversionReport& r = report ? *report : local;
    r = DdsConversionReport();

    if (!sourcePath || !sourcePath[0] || !destPath || !destPath[0]) {
        SetError(r, "missing file name");
        return false;
    }

    std::vector<unsigned char> pixels;
    DdsInfo ddsInfo;
    bool sourceIsDds = false;
    int srcW = 0;
    int srcH = 0;

    unsigned char magic[8] = { 0 };
    size_t magicSize = 0;
    {
        FILE* file = nullptr;
#if defined(_MSC_VER)
        if (fopen_s(&file, sourcePath, "rb") != 0) file = nullptr;
#else
        file = fopen(sourcePath, "rb");
#endif
        if (!file) {
            SetError(r, "the source file could not be opened");
            return false;
        }
        magicSize = fread(magic, 1, sizeof(magic), file);
        fclose(file);
    }

    if (magicSize >= 4 && memcmp(magic, "DDS ", 4) == 0) {
        std::vector<unsigned char> fileBytes;
        std::string error;
        if (!ReadWholeFile(sourcePath, fileBytes, error)) {
            SetError(r, error);
            return false;
        }
        if (!DecodeDds(fileBytes, pixels, ddsInfo, error)) {
            SetError(r, error);
            return false;
        }
        sourceIsDds = true;
        srcW = ddsInfo.width;
        srcH = ddsInfo.height;
        r.sourceFormat = ddsInfo.formatLabel + " DDS/DDT";
    }
    else {
        int width = 0;
        int height = 0;
        int channels = 0;
        if (!stbi_info(sourcePath, &width, &height, &channels)) {
            SetError(r, "not a readable TGA, PNG, JPG, JPEG or BMP image, and not a DDT/DDS texture");
            return false;
        }
        if (width <= 0 || height <= 0 || width > kMaxDecodeSize || height > kMaxDecodeSize
            || static_cast<uint64_t>(width) * static_cast<uint64_t>(height) > kMaxDecodePixels) {
            char text[160];
            snprintf(text, sizeof(text),
                     "image size %dx%d is invalid or above the supported limit of 64 megapixels",
                     width, height);
            SetError(r, text);
            return false;
        }

        int fileChannels = 0;
        unsigned char* decoded = stbi_load(sourcePath, &width, &height, &fileChannels, 4);
        if (!decoded) {
            SetError(r, "image data could not be decoded");
            return false;
        }
        const size_t byteCount = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
        pixels.assign(decoded, decoded + byteCount);
        stbi_image_free(decoded);
        srcW = width;
        srcH = height;

        char label[96];
        snprintf(label, sizeof(label), "%s (%d channel%s)", ImageFormatFromFile(sourcePath).c_str(),
                 channels, channels == 1 ? "" : "s");
        r.sourceFormat = label;
        if (stbi_is_16_bit(sourcePath)) {
            AddRepair(r, "Converted 16-bit source pixels to 8-bit");
        }
    }

    r.sourceWidth = srcW;
    r.sourceHeight = srcH;
    if (alphaMaskPath && alphaMaskPath[0]) {
        std::string applied;
        std::string maskError;
        if (!ApplyAlphaMask(alphaMaskPath, pixels, srcW, srcH, applied, maskError)) {
            SetError(r, maskError);
            return false;
        }
        r.alphaMask = applied;
    }
    RepairAlphaAndSolidColor(pixels, srcW, srcH, r);
    r.alpha = HasAlpha(pixels.data(), srcW, srcH);

    const DdsOutputFormat actualFormat = ResolveDdsOutputFormat(sourcePath, requestedFormat);

    if (actualFormat == DdsOutputFormat::DDT) {
        if (!EncodeDdt(destPath, pixels.data(), srcW, srcH, sourceIsDds, ddsInfo, r)) {
            return false;
        }
        r.success = true;
        r.error.clear();
        return true;
    }

    if (actualFormat == DdsOutputFormat::Auto) {
        SetError(r, "could not choose an output format");
        return false;
    }

    const bool alpha = r.alpha;
    const unsigned char* outputPixels = pixels.data();
    std::vector<unsigned char> flattened;
    if (actualFormat == DdsOutputFormat::JPEG && alpha) {
        flattened.resize(pixels.size());
        for (size_t i = 0; i < pixels.size(); i += 4) {
            unsigned int a = pixels[i + 3];
            flattened[i + 0] = static_cast<unsigned char>((pixels[i + 0] * a + 127) / 255);
            flattened[i + 1] = static_cast<unsigned char>((pixels[i + 1] * a + 127) / 255);
            flattened[i + 2] = static_cast<unsigned char>((pixels[i + 2] * a + 127) / 255);
            flattened[i + 3] = 255;
        }
        outputPixels = flattened.data();
        AddRepair(r, "Flattened transparency onto black for JPEG output");
    }

    if (!WriteImage(destPath, actualFormat, outputPixels, srcW, srcH, alpha, r)) {
        return false;
    }

    r.width = srcW;
    r.height = srcH;
    r.mipCount = 0;
    r.success = true;
    r.error.clear();
    return true;
}
catch (const std::bad_alloc&) {
    if (report) {
        report->success = false;
        report->error = "not enough memory to convert this file (the image is too large for a 32-bit process)";
    }
    return false;
}

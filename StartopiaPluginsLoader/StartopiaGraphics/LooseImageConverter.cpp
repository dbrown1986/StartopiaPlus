// Loose image (.tga / .png / .jpg) to DDT texture converter for StartopiaGraphics.
// Uses the public domain single-header libraries stb_image and stb_dxt.
// This file has no Windows dependencies, so it can also be built and tested
// on any host compiler.

#include "LooseImageConverter.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4100 4244 4245 4456 4457 4458 4505 4701 4703 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wtype-limits"
#endif

#define STB_IMAGE_STATIC
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

const int kMaxSize = 4096;

bool IsPowerOfTwo(int v)
{
    return v > 0 && (v & (v - 1)) == 0;
}

void PutU32(unsigned char* p, uint32_t v)
{
    p[0] = static_cast<unsigned char>(v & 0xFF);
    p[1] = static_cast<unsigned char>((v >> 8) & 0xFF);
    p[2] = static_cast<unsigned char>((v >> 16) & 0xFF);
    p[3] = static_cast<unsigned char>((v >> 24) & 0xFF);
}

void Fail(LooseImageResult* r, const char* text)
{
    snprintf(r->message, sizeof(r->message), "%s", text);
}

// Simple 2x2 box filter, edge pixels clamp for non-square 1-pixel edges.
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

// Compresses one mip level. Returns the number of bytes written.
size_t CompressLevel(const unsigned char* pixels, int w, int h, int withAlpha, unsigned char* out)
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
            stb_compress_dxt_block(dst, block, withAlpha, STB_DXT_HIGHQUAL);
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

} // namespace

bool ConvertLooseImageToDdt(const char* sourcePath, const char* destPath, LooseImageResult* result)
{
    LooseImageResult local;
    LooseImageResult& r = result ? *result : local;
    r = LooseImageResult();

    if (!sourcePath || !sourcePath[0] || !destPath || !destPath[0]) {
        Fail(&r, "missing file name");
        return false;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    if (!stbi_info(sourcePath, &width, &height, &channels)) {
        Fail(&r, "not a readable TGA, PNG or JPG image");
        return false;
    }
    if (!IsPowerOfTwo(width) || !IsPowerOfTwo(height)) {
        char text[160];
        snprintf(text, sizeof(text),
                 "size %dx%d is not a power of two; use 256, 512, 1024, 2048 and so on",
                 width, height);
        Fail(&r, text);
        return false;
    }
    if (width > kMaxSize || height > kMaxSize) {
        char text[160];
        snprintf(text, sizeof(text), "size %dx%d is above the limit of %d pixels",
                 width, height, kMaxSize);
        Fail(&r, text);
        return false;
    }

    unsigned char* top = stbi_load(sourcePath, &width, &height, &channels, 4);
    if (!top) {
        Fail(&r, "image data could not be decoded");
        return false;
    }

    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    int alpha = 0;
    for (size_t i = 0; i < pixelCount; ++i) {
        if (top[i * 4 + 3] != 255) {
            alpha = 1;
            break;
        }
    }

    // Build the whole mip chain in one buffer. Level 0 is the decoded image.
    int levelCount = 1;
    for (int s = (width > height ? width : height); s > 1; s >>= 1) ++levelCount;

    size_t chainPixels = 0;
    {
        int w = width;
        int h = height;
        for (int i = 0; i < levelCount; ++i) {
            chainPixels += static_cast<size_t>(w) * static_cast<size_t>(h);
            if (w > 1) w >>= 1;
            if (h > 1) h >>= 1;
        }
    }
    unsigned char* chain = static_cast<unsigned char*>(malloc(chainPixels * 4));
    if (!chain) {
        stbi_image_free(top);
        Fail(&r, "not enough memory for the mip chain");
        return false;
    }
    memcpy(chain, top, pixelCount * 4);
    stbi_image_free(top);
    top = nullptr;

    int lw[16];
    int lh[16];
    unsigned char* level[16];
    size_t offset = pixelCount;
    lw[0] = width;
    lh[0] = height;
    level[0] = chain;
    for (int i = 1; i < levelCount; ++i) {
        lw[i] = lw[i - 1] > 1 ? (lw[i - 1] >> 1) : 1;
        lh[i] = lh[i - 1] > 1 ? (lh[i - 1] >> 1) : 1;
        level[i] = chain + offset * 4;
        BuildMip(level[i - 1], lw[i - 1], lh[i - 1], level[i], lw[i], lh[i]);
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

    unsigned char* out = static_cast<unsigned char*>(malloc(128 + dataBytes));
    if (!out) {
        free(chain);
        Fail(&r, "not enough memory for the compressed texture");
        return false;
    }

    const uint32_t topLevelBytes =
        static_cast<uint32_t>(((width + 3) >> 2) * ((height + 3) >> 2) * blockBytes);
    BuildDdtHeader(out, width, height, levelCount, fourcc, topLevelBytes);

    unsigned char* dst = out + 128;
    for (int i = 0; i < levelCount; ++i) {
        dst += CompressLevel(level[i], lw[i], lh[i], alpha, dst);
    }
    free(chain);

    bool ok = false;
    FILE* f = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&f, destPath, "wb") != 0) f = nullptr;
#else
    f = fopen(destPath, "wb");
#endif
    if (f) {
        size_t total = static_cast<size_t>(dst - out);
        ok = (fwrite(out, 1, total, f) == total);
        if (fclose(f) != 0) ok = false;
    }
    free(out);
    if (!ok) {
        Fail(&r, "the converted texture could not be written to disk");
        remove(destPath);
        return false;
    }

    r.width = width;
    r.height = height;
    r.mips = levelCount;
    r.alpha = alpha != 0;
    snprintf(r.format, sizeof(r.format), "%s", fourcc);
    Fail(&r, "");
    return true;
}

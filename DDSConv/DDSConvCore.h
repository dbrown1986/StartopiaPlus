#pragma once

#include <string>
#include <vector>

// DDSConvCore: converts Startopia DDT textures (DDS containers with DXT1 or
// DXT5 pixels and a full mip chain) to and from ordinary images.
//
// Input images:  TGA, PNG, JPG/JPEG, BMP (any format stb_image can decode).
// Input textures: DDT/DDS with DXT1, DXT3 or DXT5 pixels, an optional DX10
//                 header, or uncompressed 16/24/32-bit pixels.
//
// The core has no Windows dependencies, so it can be built and tested on any
// host compiler.

enum class DdsOutputFormat {
    Auto = 0,   // Images -> DDT, DDT/DDS -> TGA
    DDT,        // Startopia DDT texture (DXT1 when opaque, DXT5 with alpha)
    TGA,
    PNG,
    BMP,
    JPEG
};

struct DdsConversionReport {
    bool success = false;
    bool repaired = false;
    int sourceWidth = 0;
    int sourceHeight = 0;
    int width = 0;
    int height = 0;
    int mipCount = 0;
    bool alpha = false;
    std::string sourceFormat;
    std::string outputFormat;
    std::string alphaMask; // Filled when an alpha mask was applied
    std::string repairs;   // One repair per line, in the order applied
    std::string error;
};

// Decoded image for the preview window. Pixels are top-down RGBA, 4 bytes each.
// Applies the same alpha and solid-color repair as conversion, so the preview
// shows the texture as it will be converted.
struct DdsPreviewImage {
    int width = 0;
    int height = 0;
    bool alpha = false;
    std::string sourceFormat;
    std::string repairs;   // One repair per line
    std::string alphaMask; // Filled when an alpha mask was applied
    std::vector<unsigned char> rgba;
};

// Decodes an image or DDT/DDS texture for display. Returns false when the file
// cannot be read or the format is not supported. When alphaMaskPath is set,
// the alpha of that image or texture is applied first.
bool DecodeDdsPreview(const char* sourcePath, DdsPreviewImage* image,
                      const char* alphaMaskPath = nullptr);

// Returns true when the file starts with the "DDS " magic used by DDT files.
bool IsDdtFile(const char* sourcePath);

// Turns Auto into TGA for DDT/DDS input and DDT for every other input.
DdsOutputFormat ResolveDdsOutputFormat(const char* sourcePath, DdsOutputFormat requested);

// File name for the format: ".ddt", ".tga", ".png", ".bmp" or ".jpg".
const char* DdsOutputExtension(DdsOutputFormat format);

// Display name for the format: "Auto", "DDT", "TGA", "PNG", "BMP" or "JPEG".
const char* DdsOutputFormatName(DdsOutputFormat format);

// Converts sourcePath to destPath. On DDT output, any mismatch with the DXT
// and Startopia rules is repaired automatically (resize to the nearest power
// of two, limit to 4096 pixels, pad to 4x4, choose DXT1/DXT5, build all mip
// levels, rebuild non-DXT pixels). When alphaMaskPath is set, the alpha
// channel (or luminance for an opaque image mask) of that file is applied to
// the source image before conversion, so an upscaler that dropped alpha does
// not make the texture opaque. On failure, report->error says why.
bool ConvertDdsTexture(const char* sourcePath, const char* destPath,
                       DdsOutputFormat requestedFormat, DdsConversionReport* report,
                       const char* alphaMaskPath = nullptr);

#pragma once
#include <cstddef>

// Converts a loose image (.tga, .png, .jpg) into the DDT texture format the
// game reads. A DDT file is a normal DDS file ("DDS " header, DXT1 or DXT5
// pixels, full mip chain). Startopia 1.00, 1.01, 1.01.1-b3 and 1.02 all read
// this format through their own DDT loader, so no game code is involved.

struct LooseImageResult {
    int  width = 0;
    int  height = 0;
    int  mips = 0;
    bool alpha = false;
    char format[8]{};      // "DXT1" or "DXT5"
    char message[160]{};   // reason when the conversion fails
};

// Reads sourcePath, encodes it and writes the DDT to destPath.
// Returns true on success. On failure result->message says why.
bool ConvertLooseImageToDdt(const char* sourcePath, const char* destPath, LooseImageResult* result);

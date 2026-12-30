#pragma once

#include <cstddef>
#include <string>
#include <vector>

// GeminiUpscale: sends a texture image to the Gemini API and returns the
// upscaled image. Uses WinHTTP; the rest of DDSConv does not depend on it.

struct GeminiUpscaleResult {
    bool success = false;
    std::string mimeType;
    std::string model;
    std::vector<unsigned char> imageBytes;
    std::string error;
};

// Folder that contains DDSConv.exe (empty when it cannot be found).
std::string GeminiExeDir();

// Reads AGENTS.md next to DDSConv.exe. Returns the built-in default prompt
// when the file is missing or empty.
std::string LoadUpscaleInstructions();

// Built-in prompt used when AGENTS.md is not present.
const char* DefaultUpscaleInstructions();

// Gemini API key from gemini_key.txt next to DDSConv.exe, or from the
// GEMINI_API_KEY environment variable when the file is missing.
std::string LoadGeminiApiKey();

// Writes the key to gemini_key.txt next to DDSConv.exe.
bool SaveGeminiApiKey(const std::string& key);

// Encodes top-down RGBA pixels as PNG bytes.
bool EncodePngRgba(const unsigned char* rgba, int width, int height,
                   std::vector<unsigned char>& pngBytes);

// Sends a PNG image and the prompt to the Gemini API. Requests a 2K output
// and returns the first image in the response. The models are read from
// gemini_model.txt next to DDSConv.exe when that file exists, otherwise a
// built-in list is tried.
bool UpscaleImageWithGemini(const unsigned char* pngBytes, size_t pngSize,
                            int srcWidth, int srcHeight, const std::string& apiKey,
                            const std::string& prompt, GeminiUpscaleResult* result);

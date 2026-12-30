#pragma once

#include <string>
#include <vector>

// UpscaylUpscale: runs the Upscayl ncnn-Vulkan upscaler (upscayl-bin.exe) that
// ships in the "Upscayl" folder next to DDSConv.exe. It uses the same engine
// and models as the Upscayl app, without the app or an internet connection.

struct UpscaylModel {
    std::string id;     // Model name without extension, e.g. "upscayl-standard-4x"
    std::string label;  // Friendly name, e.g. "Upscayl Standard 4x"
};

// Folder with the bundled Upscayl engine and models (next to DDSConv.exe).
std::string UpscaylFolder();

// Lists the models found in <Upscayl>\models (each needs a .param and .bin).
// The preferred model comes first.
std::vector<UpscaylModel> ListUpscaylModels();

// True when upscayl-bin.exe and at least one model are present. When not,
// error explains what is missing.
bool UpscaylAvailable(std::string* error = nullptr);

// Upscales inputPng (PNG file) with the named model and writes outputPng.
// Returns false and fills error on failure. log receives the engine output
// tail when there is one.
bool RunUpscayl(const std::string& inputPng, const std::string& outputPng,
                const std::string& modelId, std::string& log, std::string& error);

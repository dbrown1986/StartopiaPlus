#pragma once

#include <string>
#include <vector>

// UpscaylUpscale: runs the Upscayl ncnn-Vulkan upscaler (upscayl-bin.exe) that
// is embedded into DDSConv.exe as resources. On first use it unpacks the engine,
// its DLL and the models to %LOCALAPPDATA%\DDSConv\Upscayl, then starts it with
// CreateProcess. If the build has no embedded files, it falls back to an
// "Upscayl" folder next to DDSConv.exe.

struct UpscaylModel {
    std::string id;     // Model name without extension, e.g. "upscayl-standard-4x"
    std::string label;  // Friendly name, e.g. "Upscayl Standard 4x"
};

// Folder that holds the Upscayl engine and models. This is the unpack folder
// for embedded builds, or the "Upscayl" folder next to DDSConv.exe otherwise.
std::string UpscaylFolder();

// Lists the available models (each needs a .param and .bin). The preferred
// model comes first. For embedded builds the engine is not unpacked yet.
std::vector<UpscaylModel> ListUpscaylModels();

// True when the engine and at least one model are ready. Embedded builds
// unpack the files here on first use. When not, error explains what is missing.
bool UpscaylAvailable(std::string* error = nullptr);

// Upscales inputPng (PNG file) with the named model and writes outputPng.
// Returns false and fills error on failure. log receives the engine output
// tail when there is one.
bool RunUpscayl(const std::string& inputPng, const std::string& outputPng,
                const std::string& modelId, std::string& log, std::string& error);

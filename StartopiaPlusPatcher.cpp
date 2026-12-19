#define _CRT_SECURE_NO_WARNINGS
// =============================================================================
// Startopia+ Patcher - entry point
//
// This file only does three things:
//   1. prepare a clean startopia.exe from startopia.exe.bak
//   2. detect the game version
//   3. hand the image to that version's patch in versions/
// =============================================================================
#include "PatcherTypes.h"

#include <cstdio>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

static void PrintBuildFingerprint(const std::vector<uint8_t>& image)
{
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
    if (image.size() < sizeof(IMAGE_DOS_HEADER) || dos->e_magic != IMAGE_DOS_SIGNATURE) {
        std::cerr << "[ERROR] Not a PE file.\n";
        return;
    }
    if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > image.size()) {
        std::cerr << "[ERROR] Not a PE file.\n";
        return;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image.data() + dos->e_lfanew);
    std::printf("[INFO] Build fingerprint: TimeDateStamp=0x%08X SizeOfImage=0x%08X\n",
        static_cast<unsigned>(nt->FileHeader.TimeDateStamp),
        static_cast<unsigned>(nt->OptionalHeader.SizeOfImage));
}

static void PrintKnownVersions()
{
    size_t count = 0;
    const VersionPatch* const* registry = patcher::ListVersions(count);
    std::cout << "[INFO] Known builds:\n";
    for (size_t i = 0; i < count; ++i) {
        const VersionPatch* v = registry[i];
        std::cout << "         " << v->name;
        if (v->status != VersionStatus::Supported) {
            std::cout << " (not patchable yet)";
        }
        if (v->note) {
            std::cout << " - " << v->note;
        }
        std::cout << "\n";
    }
}

int main(int argc, char* argv[])
{
    std::string exePath = (argc > 1) ? argv[1] : "startopia.exe";
    std::string bakPath = exePath + ".bak";
    std::string err;

    if (!patcher::PrepareBase(exePath.c_str(), bakPath.c_str(), err)) {
        std::cerr << err;
        return 1;
    }

    std::vector<uint8_t> image;
    if (!patcher::LoadBinary(bakPath.c_str(), image, err)) {
        std::cerr << err;
        return 1;
    }

    const VersionPatch* version = patcher::FindVersion(image);
    if (!version) {
        std::cerr << "[ERROR] PE fingerprint mismatch! This startopia.exe build is not supported.\n";
        PrintBuildFingerprint(image);
        PrintKnownVersions();
        return 1;
    }
    if (version->status != VersionStatus::Supported) {
        std::cerr << "[ERROR] Startopia " << version->name << " is recognized but not patchable yet";
        if (version->note) std::cerr << " (" << version->note << ")";
        std::cerr << ".\n";
        PrintBuildFingerprint(image);
        return 1;
    }

    std::cout << "[INFO] Detected Startopia " << version->name;
    if (version->note) std::cout << " (" << version->note << ")";
    std::cout << "\n";

    if (!patcher::ApplyVersionPatch(*version, image, exePath.c_str(), err)) {
        std::cerr << err;
        return 1;
    }

    std::printf("[SUCCESS] Patched %s cleanly (CreateWindowExA Plugin Loader + Expanded Campaign + Version Label)!\n",
        exePath.c_str());
    return 0;
}

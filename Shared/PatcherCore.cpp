#define _CRT_SECURE_NO_WARNINGS
// =============================================================================
// Patcher core - everything that is the same for every game version:
//   file backup/restore, PE parsing, section append, import lookup,
//   hook writing, payload emission and the config block.
// =============================================================================
#include "PatcherTypes.h"

#include <cstdio>
#include <cstring>
#include <fstream>

namespace patcher {
namespace {

ProgressFn g_progressFn = nullptr;

void ReportProgress(int percent, const char* stage)
{
    if (g_progressFn) g_progressFn(percent, stage);
}

struct FnSpan {
    uintptr_t start;
    uintptr_t end;
    size_t    size;
};

uintptr_t UnwrapJumpThunk(const void* fnPtr)
{
    const auto* p = static_cast<const uint8_t*>(fnPtr);
    if (p[0] == 0xE9) {
        int32_t rel = 0;
        std::memcpy(&rel, p + 1, sizeof(rel));
        return reinterpret_cast<uintptr_t>(p + 5 + rel);
    }
    return reinterpret_cast<uintptr_t>(p);
}

int RvaToRawOffset(const std::vector<uint8_t>& pe, uint32_t rva)
{
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(pe.data() + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        uint32_t span = (sec[i].Misc.VirtualSize > sec[i].SizeOfRawData)
            ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (rva >= sec[i].VirtualAddress && rva < sec[i].VirtualAddress + span) {
            return static_cast<int>(rva - sec[i].VirtualAddress + sec[i].PointerToRawData);
        }
    }
    return -1;
}

uint32_t ResolveImportIAT(const std::vector<uint8_t>& pe, const char* targetFunc)
{
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(pe.data() + dos->e_lfanew);
    uint32_t impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;

    int impRaw = RvaToRawOffset(pe, impRva);
    if (impRaw < 0) return 0;

    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(pe.data() + impRaw);
    while (desc->Name != 0 || desc->FirstThunk != 0) {
        uint32_t lookupRva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
        int lookupRaw = RvaToRawOffset(pe, lookupRva);
        if (lookupRaw >= 0) {
            const auto* thunk = reinterpret_cast<const uint32_t*>(pe.data() + lookupRaw);
            for (uint32_t idx = 0; thunk[idx] != 0; ++idx) {
                if ((thunk[idx] & 0x80000000) == 0) {
                    int hintRaw = RvaToRawOffset(pe, thunk[idx]);
                    if (hintRaw >= 0) {
                        const char* fnName = reinterpret_cast<const char*>(pe.data() + hintRaw + 2);
                        if (std::strcmp(fnName, targetFunc) == 0) {
                            return nt->OptionalHeader.ImageBase + desc->FirstThunk + (idx * 4);
                        }
                    }
                }
            }
        }
        ++desc;
    }
    return 0;
}

bool WriteJumpHook(std::vector<uint8_t>& pe, uint32_t siteVA, uint32_t targetVA, size_t patchLen)
{
    if (patchLen < 5) return false;
    int raw = RvaToRawOffset(pe, siteVA - PatchLayout::kImageBase);
    if (raw < 0 || static_cast<size_t>(raw) + patchLen > pe.size()) return false;

    std::memset(pe.data() + raw, 0x90, patchLen);
    pe[raw] = 0xE9;
    int32_t rel = static_cast<int32_t>(targetVA - (siteVA + 5));
    std::memcpy(pe.data() + raw + 1, &rel, sizeof(rel));
    return true;
}

bool WriteCallHook(std::vector<uint8_t>& pe, uint32_t siteVA, uint32_t targetVA)
{
    int raw = RvaToRawOffset(pe, siteVA - PatchLayout::kImageBase);
    if (raw < 0 || static_cast<size_t>(raw) + 5 > pe.size()) return false;

    uint8_t call[5] = { 0xE8, 0, 0, 0, 0 };
    int32_t rel = static_cast<int32_t>(targetVA - (siteVA + 5));
    std::memcpy(call + 1, &rel, sizeof(rel));
    std::memcpy(pe.data() + raw, call, sizeof(call));
    return true;
}

// The startup screen formats the lower-left version label with the stock
// "%d.%02d" string. Point that PUSH at our own format string. The scan is
// limited to the startup/apology renderer so other "%d.%02d" uses (timers,
// scores) are untouched.
int RedirectStartupVersionFormat(std::vector<uint8_t>& pe, const VersionTargets& t, uint32_t newFmtVA)
{
    int textRaw = RvaToRawOffset(pe, t.textVA - PatchLayout::kImageBase);
    if (textRaw < 0) return 0;

    const size_t textSize = t.textVSize;
    size_t scanStart = (t.versionFmtScanStart >= t.textVA) ? (t.versionFmtScanStart - t.textVA) : 0;
    size_t scanEnd = (t.versionFmtScanEnd >= t.textVA) ? (t.versionFmtScanEnd - t.textVA) : 0;
    if (scanEnd > textSize) scanEnd = textSize;
    if (static_cast<size_t>(textRaw) + textSize > pe.size()) return 0;

    int patchedCount = 0;
    for (size_t off = scanStart; off + 5 <= scanEnd; ++off) {
        uint8_t* p = pe.data() + textRaw + off;
        uint32_t pushed = 0;
        std::memcpy(&pushed, p + 1, sizeof(pushed));
        if (p[0] == 0x68 && pushed == t.versionFmtStringVA) {
            uint32_t siteVA = t.textVA + static_cast<uint32_t>(off);
            std::memcpy(p + 1, &newFmtVA, sizeof(newFmtVA));
            patchedCount++;
            std::printf("[OK] Redirected startup version format PUSH 0x%08X at 0x%08X -> 0x%08X\n",
                t.versionFmtStringVA, siteVA, newFmtVA);
        }
    }
    return patchedCount;
}

// Every 6-byte indirect call FF 15 <iatCreateWindowExA> is redirected to the
// plugin-loader trampoline (E8 <rel32> 90).
int RedirectCreateWindowExCalls(std::vector<uint8_t>& pe, const VersionTargets& t,
                                uint32_t iatSlot, uint32_t trampolineVA)
{
    int textRaw = RvaToRawOffset(pe, t.textVA - PatchLayout::kImageBase);
    if (textRaw < 0) return 0;

    const size_t textSize = t.textVSize;
    if (static_cast<size_t>(textRaw) + textSize > pe.size()) return 0;

    int patched = 0;
    for (size_t off = 0; off + 6 <= textSize; ++off) {
        uint8_t* p = pe.data() + textRaw + off;
        if (p[0] == 0xFF && p[1] == 0x15) {
            uint32_t targetSlot = 0;
            std::memcpy(&targetSlot, p + 2, sizeof(targetSlot));
            if (targetSlot == iatSlot) {
                uint32_t callSiteVA = t.textVA + static_cast<uint32_t>(off);
                p[0] = 0xE8; // CALL rel32
                int32_t rel = static_cast<int32_t>(trampolineVA - (callSiteVA + 5));
                std::memcpy(p + 1, &rel, sizeof(rel));
                p[5] = 0x90; // NOP
                patched++;
            }
        }
    }
    return patched;
}

FnSpan MakeSpan(const PayloadSpan& span)
{
    uintptr_t s = UnwrapJumpThunk(span.start);
    uintptr_t e = UnwrapJumpThunk(span.end);
    return { s, e, (e > s) ? static_cast<size_t>(e - s) : 0 };
}

static bool ReadFileImage(const char* path, std::vector<uint8_t>& image)
{
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    std::streamoff sz = in.tellg();
    if (sz <= 0) return false;
    in.seekg(0, std::ios::beg);
    image.resize(static_cast<size_t>(sz));
    in.read(reinterpret_cast<char*>(image.data()), sz);
    return in.good() || in.eof();
}

static bool HasPatchedSections(const std::vector<uint8_t>& image)
{
    if (image.size() < sizeof(IMAGE_DOS_HEADER)) return false;
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > image.size()) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::memcmp(sec[i].Name, ".mod", 4) == 0 &&
            (sec[i].Name[4] == 0 || std::memcmp(sec[i].Name, ".moddat", 7) == 0)) return true;
    }
    return false;
}

static void PrintImageInfo(const char* label, const std::vector<uint8_t>& image)
{
    if (image.size() < sizeof(IMAGE_DOS_HEADER)) return;
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > image.size()) return;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    std::printf("  [INFO] %s fingerprint: TimeDateStamp=0x%08X SizeOfImage=0x%08X Sections=%u Size=%u\n",
        label,
        static_cast<unsigned>(nt->FileHeader.TimeDateStamp),
        static_cast<unsigned>(nt->OptionalHeader.SizeOfImage),
        static_cast<unsigned>(nt->FileHeader.NumberOfSections),
        static_cast<unsigned>(image.size()));
}

} // namespace

// =============================================================================
// Public API
// =============================================================================
void SetProgressCallback(ProgressFn fn)
{
    g_progressFn = fn;
}

bool IsAlreadyPatched(const std::vector<uint8_t>& image)
{
    return HasPatchedSections(image);
}

bool PrepareBase(const char* exePath, const char* bakPath, std::string& err)
{
    ReportProgress(3, "Checking the game file and the backup");
    std::vector<uint8_t> exeImg, bakImg;
    bool exeRead = ReadFileImage(exePath, exeImg);
    bool bakRead = ReadFileImage(bakPath, bakImg);

    auto isSupportedStock = [](const std::vector<uint8_t>& img) {
        const VersionPatch* v = FindVersion(img);
        return v != nullptr && v->status == VersionStatus::Supported;
    };

    // The exe that sits in the game folder is the source of truth when it is a
    // clean build. Refresh the backup from it so a backup left over from another
    // version (or an old broken patched exe) can never be patched by mistake.
    if (exeRead && isSupportedStock(exeImg)) {
        if (!bakRead || bakImg != exeImg) {
            if (!CopyFileA(exePath, bakPath, FALSE)) {
                err = std::string("[ERROR] Could not write backup ") + bakPath + "\n";
                return false;
            }
            std::printf("[OK] Created clean backup: %s\n", bakPath);
        } else {
            std::printf("[INFO] Clean game exe and backup match.\n");
        }
        return true;
    }

    // The exe is already patched or damaged: restore it from a clean backup.
    if (bakRead && isSupportedStock(bakImg)) {
        std::printf("[INFO] Restoring clean base from: %s\n", bakPath);
        if (!CopyFileA(bakPath, exePath, FALSE)) {
            err = std::string("[ERROR] Could not restore ") + exePath + " from " + bakPath + "\n";
            return false;
        }
        return true;
    }

    err = "[ERROR] No clean supported startopia.exe found. Nothing was written.\n";
    if (exeRead) {
        err += std::string("  ") + exePath +
            (HasPatchedSections(exeImg)
                ? " is already a patched exe (it has .mod sections), not an original game exe.\n"
                : " is not a known clean game build.\n");
        PrintImageInfo("exe", exeImg);
    } else {
        err += std::string("  Cannot read ") + exePath + ".\n";
    }
    if (bakRead) {
        err += std::string("  ") + bakPath +
            (HasPatchedSections(bakImg)
                ? " is also an already patched exe.\n"
                : " is not a known clean game build.\n");
        PrintImageInfo("bak", bakImg);
    } else {
        err += std::string("  No backup found at ") + bakPath + ".\n";
    }
    err += "  Put the original game exe in place (and delete the old .bak file), then run the patcher again.\n";
    return false;
}

bool LoadBinary(const char* path, std::vector<uint8_t>& image, std::string& err)
{
    std::ifstream inFile(path, std::ios::binary | std::ios::ate);
    if (!inFile) {
        err = std::string("[ERROR] Failed to read ") + path + "\n";
        return false;
    }
    size_t fileSize = static_cast<size_t>(inFile.tellg());
    inFile.seekg(0, std::ios::beg);
    image.resize(fileSize);
    inFile.read(reinterpret_cast<char*>(image.data()), fileSize);
    inFile.close();
    if (image.size() < sizeof(IMAGE_DOS_HEADER)) {
        err = std::string("[ERROR] ") + path + " is too small to be a PE image.\n";
        return false;
    }
    return true;
}

const VersionPatch* const* ListVersions(size_t& count)
{
    static const VersionPatch* const kRegistry[] = {
        &kVersion_1_01,
        &kVersion_1_00,
        &kVersion_1_01_1_b3,
        &kVersion_1_01_1_b3_debug,
        &kVersion_1_02,
    };
    count = sizeof(kRegistry) / sizeof(kRegistry[0]);
    return kRegistry;
}

const VersionPatch* FindVersion(const std::vector<uint8_t>& image)
{
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
    if (image.size() < sizeof(IMAGE_DOS_HEADER) || dos->e_magic != IMAGE_DOS_SIGNATURE) return nullptr;
    if (static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > image.size()) return nullptr;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return nullptr;

    size_t count = 0;
    const VersionPatch* const* registry = ListVersions(count);
    for (size_t i = 0; i < count; ++i) {
        const VersionPatch* v = registry[i];
        // PendingMapping entries have no mapping yet; they only carry the
        // fingerprint so the patcher can name the build it refused.
        if (v->status == VersionStatus::Supported && (!v->targets || !v->trampolines)) continue;
        if (v->timestamp != 0 && v->timestamp != nt->FileHeader.TimeDateStamp) continue;
        if (v->sizeOfImage != 0 && v->sizeOfImage != nt->OptionalHeader.SizeOfImage) continue;
        return v;
    }
    return nullptr;
}

bool ApplyVersionPatch(const VersionPatch& version,
                       std::vector<uint8_t>& pe,
                       const char* exePath,
                       std::string& err)
{
    ReportProgress(20, "Checking the PE header");
    if (!version.targets || !version.trampolines || !version.payloadSpans) {
        err = std::string("[ERROR] No patch mapping for Startopia ") + version.name + ".\n";
        return false;
    }
    const VersionTargets& t = *version.targets;

    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(pe.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE ||
        static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > pe.size())
    {
        err = "[ERROR] Not a valid 32-bit PE image.\n";
        return false;
    }
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(pe.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
    {
        err = "[ERROR] Not a valid 32-bit PE image.\n";
        return false;
    }
    if (nt->OptionalHeader.ImageBase != PatchLayout::kImageBase) {
        err = "[ERROR] Unexpected image base.\n";
        return false;
    }
    // Each build appends its own .mod/.moddat pair directly after its own
    // image. The addresses are fixed per version because the injected code has
    // them baked in, so verify the layout and that it does not overlap.
    const uint32_t modVA = t.modSectionVA;
    const uint32_t stateVA = t.stateVA;
    const uint32_t sectionAlign0 = nt->OptionalHeader.SectionAlignment;
    if (modVA == 0 || stateVA == 0 || sectionAlign0 == 0 ||
        (modVA % sectionAlign0) != 0 || (stateVA % sectionAlign0) != 0 ||
        stateVA != modVA + PatchLayout::kModSectionSize)
    {
        err = "[ERROR] Version layout table has invalid .mod/.moddat addresses.\n";
        return false;
    }
    if (static_cast<uint64_t>(nt->OptionalHeader.ImageBase) + nt->OptionalHeader.SizeOfImage
        > static_cast<uint64_t>(modVA))
    {
        err = "[ERROR] Image is too large for this version's .mod address.\n";
        return false;
    }

    ReportProgress(35, "Checking the injected code");
    // ---- Collect and verify the payload spans --------------------------------
    // A nullptr start marks an unused (optional) slot. Used spans must be
    // non-empty and follow each other in slot order.
    FnSpan spans[kSlotCount];
    bool used[kSlotCount];
    for (int i = 0; i < kCommonSlotCount; ++i) {
        spans[i] = MakeSpan(version.payloadSpans[i]);
        used[i] = true;
    }
    for (int i = 0; i < kTrampolineSlotCount; ++i) {
        const PayloadSpan& src = version.trampolines[i];
        used[kCommonSlotCount + i] = (src.start != nullptr);
        spans[kCommonSlotCount + i] = src.start ? MakeSpan(src) : FnSpan{ 0, 0, 0 };
    }

    size_t totalSize = 0;
    int prevUsed = -1;
    for (int i = 0; i < kSlotCount; ++i) {
        if (!used[i]) continue;
        if (!spans[i].size) {
            err = "[ERROR] Empty payload sub-segment (compiler merged code).\n";
            return false;
        }
        if (prevUsed >= 0 && spans[prevUsed].end > spans[i].start) {
            err = "[ERROR] Payload sub-segment ordering/ICF check failed.\n";
            return false;
        }
        prevUsed = i;
        totalSize += spans[i].size;
    }
    if (totalSize > PatchLayout::kModSectionSize - PatchLayout::kConstantsReserve) {
        err = "[ERROR] Payload does not fit in the .mod section.\n";
        return false;
    }

    ReportProgress(50, "Adding the Startopia+ sections");
    // ---- Append .mod and .moddat --------------------------------------------
    WORD numSections = nt->FileHeader.NumberOfSections;
    IMAGE_SECTION_HEADER* secTable = IMAGE_FIRST_SECTION(nt);

    // Raw data goes right after the last section when the file only carries
    // alignment padding past it (the original 1.01 patcher did this and 1.01
    // loaded fine). When the file has real extra data past the last section
    // (1.00 carries about 800 KB), append after the end of the file so that
    // data survives.
    const uint32_t fileAlign = nt->OptionalHeader.FileAlignment;
    uint32_t modRawOffset = 0;
    if (numSections > 0) {
        const IMAGE_SECTION_HEADER& lastSec = secTable[numSections - 1];
        uint32_t lastEnd = lastSec.PointerToRawData + lastSec.SizeOfRawData;
        if (pe.size() >= lastEnd && pe.size() - lastEnd <= fileAlign) {
            modRawOffset = lastEnd;
        }
    }
    if (modRawOffset == 0) {
        modRawOffset = static_cast<uint32_t>((pe.size() + fileAlign - 1) / fileAlign * fileAlign);
    }
    uint32_t moddatRawOffset = modRawOffset + PatchLayout::kModSectionSize;

    uintptr_t headerEndOffset = reinterpret_cast<uint8_t*>(&secTable[numSections + 2]) - pe.data();
    if (headerEndOffset > secTable[0].PointerToRawData) {
        err = "[ERROR] Not enough PE header slack for 2 new section headers.\n";
        return false;
    }

    // The injected code uses the fixed .mod/.moddat addresses, so the image
    // must stay at its preferred base. Clear DYNAMIC_BASE for builds that have
    // it set (1.01.1-b3, b3_debug).
    nt->OptionalHeader.DllCharacteristics &= ~0x0040;

    IMAGE_SECTION_HEADER secMod{};
    std::memcpy(secMod.Name, ".mod\0\0\0\0", 8);
    secMod.Misc.VirtualSize = PatchLayout::kModSectionSize;
    secMod.VirtualAddress = modVA - PatchLayout::kImageBase;
    secMod.SizeOfRawData = PatchLayout::kModSectionSize;
    secMod.PointerToRawData = modRawOffset;
    secMod.Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;

    IMAGE_SECTION_HEADER secModDat{};
    std::memcpy(secModDat.Name, ".moddat\0", 8);
    secModDat.Misc.VirtualSize = PatchLayout::kStateSize;
    secModDat.VirtualAddress = stateVA - PatchLayout::kImageBase;
    secModDat.SizeOfRawData = PatchLayout::kStateSize;
    secModDat.PointerToRawData = moddatRawOffset;
    secModDat.Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

    secTable[numSections] = secMod;
    secTable[numSections + 1] = secModDat;
    nt->FileHeader.NumberOfSections = numSections + 2;

    // SizeOfImage must cover every section, not just grow by the two section
    // sizes. The builds end at different addresses (1.02 is the largest), so
    // the old sum left the new sections outside the image and Windows refused
    // to start the game ("This app can't run on your PC").
    const uint32_t sectionAlign = nt->OptionalHeader.SectionAlignment;
    uint32_t imageEnd = stateVA - PatchLayout::kImageBase + PatchLayout::kStateSize;
    imageEnd = (imageEnd + sectionAlign - 1) / sectionAlign * sectionAlign;
    if (nt->OptionalHeader.SizeOfImage < imageEnd)
        nt->OptionalHeader.SizeOfImage = imageEnd;

    if (pe.size() < static_cast<size_t>(moddatRawOffset) + PatchLayout::kStateSize) {
        pe.resize(static_cast<size_t>(moddatRawOffset) + PatchLayout::kStateSize, 0x00);
    }

    ReportProgress(65, "Writing the plugin loader and mission code");
    // ---- Emit the payload in slot order -------------------------------------
    uint8_t* dst = pe.data() + modRawOffset + PatchLayout::kConstantsReserve;
    uint32_t curVA = modVA + PatchLayout::kConstantsReserve;
    uint32_t va[kSlotCount];

    for (int i = 0; i < kSlotCount; ++i) {
        if (!used[i]) {
            va[i] = 0;
            continue;
        }
        va[i] = curVA;
        std::memcpy(dst, reinterpret_cast<const void*>(spans[i].start), spans[i].size);
        dst += spans[i].size;
        curVA += static_cast<uint32_t>(spans[i].size);
    }

    // ---- Fill the constants block -------------------------------------------
    auto* cfg = reinterpret_cast<PatchConstants*>(pe.data() + modRawOffset);

    uintptr_t iatCreateFileA = ResolveImportIAT(pe, "CreateFileA");
    uintptr_t iatReadFile = ResolveImportIAT(pe, "ReadFile");
    uintptr_t iatCloseHandle = ResolveImportIAT(pe, "CloseHandle");
    uintptr_t iatLoadLibraryA = ResolveImportIAT(pe, "LoadLibraryA");
    uintptr_t iatCreateWindowExA = ResolveImportIAT(pe, "CreateWindowExA");

    if (!iatCreateFileA || !iatReadFile || !iatCloseHandle || !iatLoadLibraryA || !iatCreateWindowExA) {
        err = "[ERROR] Failed to resolve Win32 imports in IAT.\n";
        return false;
    }

    *reinterpret_cast<uint32_t*>(&cfg->pBuildExtraList) = va[kSlotBuildList];
    *reinterpret_cast<uint32_t*>(&cfg->pGetExtraTitle) = va[kSlotGetTitle];
    *reinterpret_cast<uint32_t*>(&cfg->pGetExtraId) = va[kSlotGetId];
    *reinterpret_cast<uint32_t*>(&cfg->pGetTotalCount) = va[kSlotGetCount];
    *reinterpret_cast<uint32_t*>(&cfg->pEnsurePluginsLoaded) = va[kSlotEnsurePlugins];

    *reinterpret_cast<uintptr_t*>(&cfg->ppCreateFileA) = iatCreateFileA;
    *reinterpret_cast<uintptr_t*>(&cfg->ppReadFile) = iatReadFile;
    *reinterpret_cast<uintptr_t*>(&cfg->ppCloseHandle) = iatCloseHandle;
    *reinterpret_cast<uintptr_t*>(&cfg->ppLoadLibraryA) = iatLoadLibraryA;
    *reinterpret_cast<uintptr_t*>(&cfg->ppCreateWindowExA) = iatCreateWindowExA;
    *reinterpret_cast<uintptr_t*>(&cfg->pInitMission) = t.initMissionFn;

    cfg->addrProfilePtr = t.profilePtrAddr;
    cfg->addrMissionStruct1 = t.missionStructA;
    cfg->addrMissionStruct2 = t.missionStructB;
    cfg->addrProfileCapacity = t.profileCapacityAddr;
    std::strcpy(cfg->szLevelsTxt, "missions\\levels.txt");
    std::strcpy(cfg->szLevTxtFmt, "Text\\English\\Lev00.txt");
    std::strcpy(cfg->szTitleTag, "title01");
    std::strcpy(cfg->szPrefixMission, "Mission ");
    std::strcpy(cfg->szPluginLoader, "StartopiaPluginsLoader.dll");
    std::strcpy(cfg->szVersionFmt, t.versionFmt ? t.versionFmt : "%d.%02d-StartopiaPlus");

    ReportProgress(80, "Adding the Startopia+ version label");
    // ---- Version label -------------------------------------------------------
    uint32_t vaVersionFmt = modVA +
        static_cast<uint32_t>(offsetof(PatchConstants, szVersionFmt));
    if (RedirectStartupVersionFormat(pe, t, vaVersionFmt) == 0) {
        std::printf("[WARN] Could not locate the startup version format PUSH in 0x%08X..0x%08X.\n",
            t.versionFmtScanStart, t.versionFmtScanEnd);
    }

    ReportProgress(85, "Adding the game hooks");
    // ---- Plugin loader on the first GetCommandLineA call ---------------------
    // Some builds (1.00) read GetCommandLineA in WinMain before the first
    // CreateWindowExA, so plugins that patch the command line (Display adds
    // "/rWxHx16") would load too late. Replace the CRT startup's indirect
    // GetCommandLineA call with a CALL to the GetCommandLineA trampoline; it
    // loads the plugins first and then jumps through the (possibly hooked)
    // exe IAT slot. 0 = this build keeps loading plugins at CreateWindowExA.
    if (t.hooks.cmdLineSite != 0) {
        uintptr_t iatGetCommandLineA = ResolveImportIAT(pe, "GetCommandLineA");
        int raw = RvaToRawOffset(pe, t.hooks.cmdLineSite - PatchLayout::kImageBase);
        bool okSite = false;
        if (iatGetCommandLineA && raw >= 0 && static_cast<size_t>(raw) + 6 <= pe.size()) {
            uint8_t* p = pe.data() + raw;
            uint32_t slot = 0;
            std::memcpy(&slot, p + 2, sizeof(slot));
            okSite = (p[0] == 0xFF && p[1] == 0x15 && slot == iatGetCommandLineA);
        }
        if (!okSite || va[kSlotTrampolineGetCommandLine] == 0) {
            err = "[ERROR] GetCommandLineA hook site does not match the expected indirect call.\n";
            return false;
        }
        uint8_t* p = pe.data() + raw;
        const uint32_t siteVA = t.hooks.cmdLineSite;
        p[0] = 0xE8; // CALL rel32
        int32_t rel = static_cast<int32_t>(va[kSlotTrampolineGetCommandLine] - (siteVA + 5));
        std::memcpy(p + 1, &rel, sizeof(rel));
        p[5] = 0x90; // NOP (the original instruction was 6 bytes)
        std::printf("[OK] Redirected GetCommandLineA at 0x%08X -> plugins load before the game reads its arguments\n",
            siteVA);
    }

    // ---- Plugin loader on window creation -----------------------------------
    int patchedWindowCalls = RedirectCreateWindowExCalls(
        pe, t, static_cast<uint32_t>(iatCreateWindowExA), va[kSlotTrampolineCreateWindowEx]);

    if (patchedWindowCalls == 0) {
        err = "[ERROR] Could not locate any CreateWindowExA call sites in .text!\n";
        return false;
    }
    std::printf("[OK] Redirected %d CreateWindowExA call site(s) -> StartopiaPluginsLoader.dll\n",
        patchedWindowCalls);

    // ---- Campaign menu hooks -------------------------------------------------
    // A site of 0 is unused: some builds need fewer hook points, and their
    // trampoline slot stays empty (for example 1.00 has no per-index title
    // lookup inside the builder).
    struct SiteHook { uint32_t site; uint8_t len; int slot; };
    const SiteHook menuHooks[] = {
        { t.hooks.menuEntrySite,   t.hooks.menuEntryLen,   kSlotTrampolineMenuEntry },
        { t.hooks.getTitleSite,    t.hooks.getTitleLen,    kSlotTrampolineGetTitle },
        { t.hooks.getFolderIdSite, t.hooks.getFolderIdLen, kSlotTrampolineGetFolderId },
        { t.hooks.loopBoundSite,   t.hooks.loopBoundLen,   kSlotTrampolineLoopBound },
    };
    for (const SiteHook& h : menuHooks) {
        if (h.site == 0) continue;
        if (!WriteJumpHook(pe, h.site, va[h.slot], h.len)) {
            err = "[ERROR] Campaign menu hook sites are outside the image.\n";
            return false;
        }
    }
    if (t.hooks.menuGuardSite != 0 &&
        !WriteJumpHook(pe, t.hooks.menuGuardSite, va[kSlotTrampolineMenuGuard], t.hooks.menuGuardLen))
    {
        err = "[ERROR] Campaign menu guard hook site is outside the image.\n";
        return false;
    }

    // ---- Mission start sync --------------------------------------------------
    // 0 = this build starts missions in a way the 1.01-style sync does not fit.
    if (t.hooks.missionStartSite != 0 &&
        !WriteCallHook(pe, t.hooks.missionStartSite, va[kSlotSyncMission])) {
        err = "[ERROR] Mission start hook site is outside the image.\n";
        return false;
    }

    ReportProgress(92, "Checking the patched file");
    // ---- Validate the finished PE header before writing ---------------------
    {
        auto* outDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
        auto* outNt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(pe.data() + outDos->e_lfanew);
        const IMAGE_SECTION_HEADER* outSec = IMAGE_FIRST_SECTION(outNt);
        const WORD outCount = outNt->FileHeader.NumberOfSections;
        const uint32_t outSoi = outNt->OptionalHeader.SizeOfImage;
        const uint32_t outSalign = outNt->OptionalHeader.SectionAlignment;
        bool ok = (outCount == static_cast<WORD>(numSections + 2)) &&
                  (outSalign != 0) && (outSoi % outSalign == 0);
        uint32_t maxEnd = 0;
        for (WORD i = 0; i < outCount && ok; ++i) {
            uint32_t vsz = outSec[i].Misc.VirtualSize;
            uint32_t rsz = outSec[i].SizeOfRawData;
            uint32_t span = (vsz > rsz) ? vsz : rsz;
            uint32_t end = outSec[i].VirtualAddress + span;
            if (end > maxEnd) maxEnd = end;
            if (outSec[i].SizeOfRawData != 0 &&
                static_cast<size_t>(outSec[i].PointerToRawData) + outSec[i].SizeOfRawData > pe.size()) {
                ok = false;
            }
        }
        if (outSoi < maxEnd) ok = false;
        if (!ok) {
            err = "[ERROR] Patched PE header validation failed; the output file was not written.\n";
            return false;
        }
        std::printf("[OK] Output image: SizeOfImage=0x%08X sections=%u .mod VA=0x%08X .moddat VA=0x%08X\n",
            outSoi, static_cast<unsigned>(outCount), modVA, stateVA);
    }

    ReportProgress(97, "Saving the patched game file");
    // ---- Write the patched exe ----------------------------------------------
    std::ofstream outFile(exePath, std::ios::binary);
    if (!outFile) {
        err = std::string("[ERROR] Could not write ") + exePath + "\n";
        return false;
    }
    outFile.write(reinterpret_cast<const char*>(pe.data()), static_cast<std::streamsize>(pe.size()));
    outFile.close();
    return true;
}

} // namespace patcher

#pragma once
// =============================================================================
// Startopia+ Patcher - shared types
//
// Every supported game build gets its own translation unit in versions/.
// That file owns the build fingerprints, the byte-level hook sites and the
// version-specific trampolines. The patcher core (PatcherCore.cpp) only knows
// the generic PE work, and StartopiaPlusPatcher.cpp only picks a version.
// =============================================================================
#include <windows.h>
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

// -----------------------------------------------------------------------------
// Appended section layout. Every game version gets its own .mod/.moddat pair
// placed directly after that build's own image (see modSectionVA/stateVA in
// VersionTargets). There is no shared address between builds: the payload and
// trampolines of each version have that build's addresses baked in.
// -----------------------------------------------------------------------------
namespace PatchLayout {

constexpr uint32_t kImageBase        = 0x00400000;

constexpr uint32_t kModSectionSize   = 0x00002000;  // .mod    (RX)  8 KB
constexpr uint32_t kConstantsReserve = 0x000000C0;  // constants block at .mod+0
constexpr uint32_t kStateSize        = 0x00003000;  // .moddat (RW)  12 KB

} // namespace PatchLayout

// -----------------------------------------------------------------------------
// Runtime data shared by the injected code
// -----------------------------------------------------------------------------
struct ExtraMissionEntry {
    uint8_t missionId;
    char    title[64];
};

struct PatchRuntimeState {
    int               extraCount;
    int               extraFirstIndex; // list index where extras start (INT_MAX if none)
    int               bPluginsLoaded;
    ExtraMissionEntry entries[85];
    char              fileBuf[4096];
    char              levBuf[2048];
    char              emptyTitle;   // "" returned by GetExtraTitle for out-of-range indexes
};

static_assert(offsetof(PatchRuntimeState, extraFirstIndex) == 4,
    "1.00 trampoline reads extraFirstIndex at .moddat + 4");
static_assert(offsetof(PatchRuntimeState, entries) == 12,
    "1.00 trampoline reads entries at .moddat + 12");

// Constants block copied into .mod. Field order and size must not change:
// the injected code reads it at fixed offsets from the start of .mod.
#pragma pack(push, 1)
struct PatchConstants {
    // 0x00..0x13: function pointers inside .mod
    void(__stdcall* pBuildExtraList)();
    const char* (__stdcall* pGetExtraTitle)(int index);
    uint8_t(__stdcall* pGetExtraId)(int index);
    int(__stdcall* pGetTotalCount)();
    void(__stdcall* pEnsurePluginsLoaded)();

    // 0x14..0x2B: double-pointers to startopia.exe's IAT slots
    HANDLE(WINAPI** ppCreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    BOOL(WINAPI** ppReadFile)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
    BOOL(WINAPI** ppCloseHandle)(HANDLE);
    HMODULE(WINAPI** ppLoadLibraryA)(LPCSTR);
    HWND(WINAPI** ppCreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
    void(__thiscall* pInitMission)(void* pStruct, short missionId, int flag);

    // 0x2C..0xB7: constants and relative paths
    uint32_t addrProfilePtr;      // pointer to the loaded profile
    uint32_t addrMissionStruct1;  // live mission descriptor
    uint32_t addrMissionStruct2;  // second mission descriptor
    uint32_t addrProfileCapacity; // byte to grow (0 = do not touch)
    char     szLevelsTxt[24];     // "missions\\levels.txt"
    char     szLevTxtFmt[28];     // "Text\\English\\Lev00.txt"
    char     szTitleTag[12];      // "title01"
    char     szPrefixMission[12]; // "Mission "
    char     szPluginLoader[32];  // "StartopiaPluginsLoader.dll"
    char     szVersionFmt[24];    // "%d.%02d-StartopiaPlus"
};
#pragma pack(pop)

static_assert(sizeof(PatchConstants) <= PatchLayout::kConstantsReserve,
    "PatchConstants must fit in the 192-byte .mod header");

// -----------------------------------------------------------------------------
// Payload description
//
// A payload span is a start function plus the end marker that follows it.
// The patcher copies [start, end) into .mod in this order:
//   0 EnsurePluginsLoaded   (shared)   4 GetTotalCount     (shared)
//   1 BuildExtraList        (shared)   5 SyncMissionStart  (shared)
//   2 GetExtraTitle         (shared)   6..10 trampolines   (per version)
//   3 GetExtraId            (shared)
//
// A span with start == nullptr is unused. Versions that do not need the
// optional menu guard trampoline leave that slot empty.
// -----------------------------------------------------------------------------
struct PayloadSpan {
    const void* start;
    const void* end;
};

enum PayloadSlot {
    kSlotEnsurePlugins = 0,
    kSlotBuildList,
    kSlotGetTitle,
    kSlotGetId,
    kSlotGetCount,
    kSlotSyncMission,
    kSlotTrampolineMenuEntry,
    kSlotTrampolineGetTitle,
    kSlotTrampolineGetFolderId,
    kSlotTrampolineLoopBound,
    kSlotTrampolineCreateWindowEx,
    kSlotTrampolineMenuGuard,
    kSlotTrampolineGetCommandLine,
    kSlotCount
};

constexpr int kCommonSlotCount      = 6;
constexpr int kTrampolineSlotCount  = kSlotCount - kCommonSlotCount;

// -----------------------------------------------------------------------------
// Per-build addresses and byte-level hook sites
// -----------------------------------------------------------------------------
// Every site is replaced by a 5-byte JMP plus NOP padding, so the length is
// the size of the original instruction sequence the trampoline must replay.
struct VersionHooks {
    uint32_t menuEntrySite;
    uint8_t  menuEntryLen;
    uint32_t getTitleSite;
    uint8_t  getTitleLen;
    uint32_t getFolderIdSite;
    uint8_t  getFolderIdLen;
    uint32_t loopBoundSite;
    uint8_t  loopBoundLen;
    uint32_t menuGuardSite;    // 0 = no separate guard, the loop bound is enough
    uint8_t  menuGuardLen;
    uint32_t missionStartSite; // 5 bytes, replaced by CALL -> SyncMissionStart
    uint32_t cmdLineSite;      // 6-byte CALL [iatGetCommandLineA]: load plugins
                               // before the game reads its arguments; 0 = off
};

struct VersionTargets {
    // Game functions and globals used by the injected payload
    uint32_t initMissionFn;
    uint32_t profilePtrAddr;
    uint32_t missionStructA;
    uint32_t missionStructB;
    uint32_t profileCapacityAddr; // profile byte the menu grows; 0 = none

    // Startup version label: the stock format string and the code range that
    // pushes it (scan window keeps other "%d.%02d" uses untouched)
    uint32_t versionFmtStringVA;
    uint32_t versionFmtScanStart;
    uint32_t versionFmtScanEnd;

    // .text range scanned for indirect CreateWindowExA calls
    uint32_t textVA;
    uint32_t textVSize;

    // Replacement for the stock version format string. nullptr uses the
    // shared "%d.%02d-StartopiaPlus".
    const char* versionFmt;

    VersionHooks hooks;

    // Appended sections for this build, placed right after its own image.
    // stateVA must equal modSectionVA + PatchLayout::kModSectionSize.
    uint32_t modSectionVA;
    uint32_t stateVA;
};

enum class VersionStatus {
    Supported,
    PendingMapping
};

struct VersionPatch {
    const char*          name;
    uint32_t             timestamp;    // PE TimeDateStamp, 0 = accept any
    uint32_t             sizeOfImage;  // PE SizeOfImage, 0 = accept any
    VersionStatus        status;
    const char*          note;         // shown for pending or wildcard builds
    const VersionTargets* targets;
    const PayloadSpan*   trampolines;  // exactly kTrampolineSlotCount entries
    const PayloadSpan*   payloadSpans; // exactly kCommonSlotCount entries (this build's copy)
};

// Defined by the translation units in versions/
extern const VersionPatch kVersion_1_00;
extern const VersionPatch kVersion_1_01;
extern const VersionPatch kVersion_1_01_1_b3;
extern const VersionPatch kVersion_1_01_1_b3_debug;
extern const VersionPatch kVersion_1_02;

// Per-version payload copies defined by Payload_*.cpp
extern const PayloadSpan kPayloadSpans_1_00[kCommonSlotCount];
extern const PayloadSpan kPayloadSpans_1_01[kCommonSlotCount];
extern const PayloadSpan kPayloadSpans_1_01_1_b3[kCommonSlotCount];
extern const PayloadSpan kPayloadSpans_1_01_1_b3_debug[kCommonSlotCount];
extern const PayloadSpan kPayloadSpans_1_02[kCommonSlotCount];

// -----------------------------------------------------------------------------
// Patcher core API
// -----------------------------------------------------------------------------
namespace patcher {

// Optional progress sink. A GUI front end sets this to show a progress bar.
// percent runs from 0 to 100; stage is a short English description.
typedef void (*ProgressFn)(int percent, const char* stage);
void SetProgressCallback(ProgressFn fn);

// True when the image already carries the patcher's .mod/.moddat sections.
bool IsAlreadyPatched(const std::vector<uint8_t>& image);

// Restores or creates <exe>.bak and leaves the clean base there.
bool PrepareBase(const char* exePath, const char* bakPath, std::string& err);

bool LoadBinary(const char* path, std::vector<uint8_t>& image, std::string& err);

// Finds the registered build that matches this image, or nullptr.
const VersionPatch* FindVersion(const std::vector<uint8_t>& image);

// Every registered build, so the patcher can report what it knows.
const VersionPatch* const* ListVersions(size_t& count);

// Applies the version patch and writes the result back to exePath.
bool ApplyVersionPatch(const VersionPatch& version,
                       std::vector<uint8_t>& image,
                       const char* exePath,
                       std::string& err);

} // namespace patcher

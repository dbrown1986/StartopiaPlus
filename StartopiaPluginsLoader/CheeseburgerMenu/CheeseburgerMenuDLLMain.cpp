// Cheeseburger Menu plugin for StartopiaPluginsLoader.dll.
// Loads from the plugins folder and works across all versions of Startopia.

#include <windows.h>
#include <commctrl.h>
#include <d3d11.h>
#include <dxgi.h>
#include <psapi.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <string>
#include <vector>
#include <queue>
#include <mutex>
#include "../../Shared/MinHook.h"
#include "StartopiaPluginAPI.h"

// Dear ImGui Headers (External DX11 + Win32 Overlay)
#include "../../Shared/imgui.h"
#include "../../Shared/imgui_impl_win32.h"
#include "../../Shared/imgui_impl_dx11.h"

#if defined(_MSC_VER)
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "Psapi.lib")
#endif

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ==============================================================================
// Global Configuration & Runtime State
// ==============================================================================
struct ModConfig {
    bool toggleConsole = false;
    bool useImGUI = true;
    int  hotkeyVK = VK_F12;
    char hotkeyName[32] = "F12";
    bool outputCrashLog = false;
    bool showMenuOnStart = true;
};

char g_iniPath[MAX_PATH]{};
ModConfig g_config;

DWORD   g_baseAddress = 0;
FILE* g_logFile = nullptr;
HWND    g_gameHwnd = nullptr;
WNDPROC pOriginalGameWndProc = nullptr;
HWND    g_menuHwnd = nullptr;
HWND    g_tabHwnd = nullptr;
HFONT   g_uiFont = nullptr;
bool    g_menuVisible = true;
bool    g_alwaysOnTop = true;
bool    g_freeNewSegments = false;
bool    g_zeroSegmentCost = false;
bool    g_freezeEnergy = false;
bool    g_disableCrateRot = false;
static float g_savedCrateRotRate = -1.0f;
static int g_savedSegmentCost = -1;
static int  g_frozenEnergy = 0;
static int  g_frozenDebt = 0;
static bool g_freezeEnergyCaptured = false;
static void* g_frozenPlayer = nullptr;
static bool  g_fastPlantGrowth = false;
static int   g_plantGrowthMultiplier = 10;   // 1..10, chosen in the Misc tab
typedef void(__fastcall* TreeUpdateFn)(int* pTree);
static TreeUpdateFn g_pOriginalTreeUpdate = nullptr;
static bool g_pluginInitialized = false;
static RECT g_savedMenuRect = { 35, 35, 580, 650 };

#define GAME_QUEUE_TIMER_ID    0x5A70
#define GAME_CENSUS_TIMER_ID   0x5A71
#define GAME_FREEZE_TIMER_ID   0x5A72
#define CENSUS_REFRESH_MS      15000

int ClampInt(int val, int minVal, int maxVal);
void LoadAutoMaintainFromIni();
void SaveAutoMaintainToIni();
void LoadMiscOptionsFromIni();
void SaveMiscOptionsToIni();
void ProcessCommandQueueOnMainThread();
void ApplyEnergyFreeze();
void ApplyZeroSegmentCost();
void ApplyCrateRotFreeze();
void SetFastPlantGrowth(bool enable);
void RefreshLiveEntityCounts(void* pPlayer);
void EvaluateAutoMaintainRules(void* pPlayer);
void UpdateClassicCountLabels();

static void ResolvePluginDirPath(const char* fileName, char* outPath, size_t outSize)
{
    HMODULE hSelf = nullptr;
    if (GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(&ResolvePluginDirPath),
        &hSelf) && hSelf != nullptr)
    {
        char dllPath[MAX_PATH]{};
        DWORD len = GetModuleFileNameA(hSelf, dllPath, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            char* lastSlash = strrchr(dllPath, '\\');
            if (!lastSlash) lastSlash = strrchr(dllPath, '/');
            if (lastSlash) {
                *(lastSlash + 1) = '\0';
                snprintf(outPath, outSize, "%s%s", dllPath, fileName);
                return;
            }
        }
    }
    GetFullPathNameA(fileName, (DWORD)outSize, outPath, nullptr);
}

static bool IsReadableMemory(const void* ptr, size_t size)
{
    if (!ptr || reinterpret_cast<uintptr_t>(ptr) < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(ptr, &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    DWORD prot = mbi.Protect & 0xFF;
    if (prot == PAGE_NOACCESS || prot == PAGE_EXECUTE) return false;
    uintptr_t start = reinterpret_cast<uintptr_t>(ptr);
    uintptr_t end = start + size;
    uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return end <= regionEnd;
}

void LogMsg(const char* fmt, ...)
{
    char msgBuf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
    va_end(args);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char finalBuf[1200];
    snprintf(finalBuf, sizeof(finalBuf), "[%04d-%02d-%02d %02d:%02d:%02d.%03d] %s",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        msgBuf);

    if (SP_LogWrite("CheeseburgerMenu", "INFO", msgBuf)) {
        // The loader owns the shared log and console. Keep the old console
        // option working when the loader console is disabled.
        if (g_config.toggleConsole && !SP_IsConsoleEnabled()) {
            printf("%s", finalBuf);
        }
        return;
    }

    if (!g_config.toggleConsole && (!g_config.outputCrashLog || g_logFile == nullptr)) {
        return;
    }
    if (g_config.toggleConsole) {
        printf("%s", finalBuf);
    }
    if (g_config.outputCrashLog && g_logFile) {
        fprintf(g_logFile, "%s", finalBuf);
        fflush(g_logFile);
    }
}

void SetMenuVisibility(bool visible)
{
    g_menuVisible = visible;
    if (!g_menuHwnd) return;

    if (!visible) {
        RECT rc{};
        if (GetWindowRect(g_menuHwnd, &rc) && rc.left > -10000) {
            g_savedMenuRect = rc;
        }
        SetWindowPos(g_menuHwnd, nullptr, -32000, -32000, 0, 0,
            SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
    }
    else {
        SetWindowPos(g_menuHwnd, g_alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
            g_savedMenuRect.left, g_savedMenuRect.top, 0, 0,
            SWP_NOSIZE | SWP_SHOWWINDOW);
    }
}

// ==============================================================================
// Multi-Version Offset Table (Retail 1.00, Retail/Steam 1.01, 1.01.1-b3, Debug, 1.02)
// ==============================================================================
struct GameOffsets {
    const char* versionLabel;
    DWORD deductEnergy;
    DWORD scriptAddEnergy;
    DWORD discoverTech;
    DWORD spawnPeepSP;
    DWORD spawnPeepMP;
    DWORD spawnPortable;
    DWORD getPlayerSector;
    DWORD packCoords;        // 0 if packed inline via bitshift
    DWORD speciesTable;      // 0 if validated natively by SpawnPeep
    DWORD flagMpMode;        // 0 if single unified SpawnPeep is used
    DWORD playerPtr;
    DWORD buildSlongsList;
    DWORD buildFloatsList;
    DWORD entityTable;       // Global entity slot array (8 bytes per slot)
    DWORD storeCrate;        // FUN_0044a460: send crate to the Cargo Bay (droid pickup); 0 = disabled
    DWORD segFromScratchCost; // DAT_009b5670 "seg_from_scratch_cost" (energy price of a new segment)
    DWORD treeFirstGrowRate;  // DAT_007de5a0 "TREE_FIRST_GROW_RATE" (registered only, not read)
    DWORD treeUpdate;         // FUN_0044cd10 per-tree growth update (growth value at treeGrowthOffset)
    DWORD plantHarvest;       // FUN_0041c900 plant harvest drop (same call the player right-click uses)
    DWORD crateDestroy;       // FUN_004063b0 crate destroy (puff effect, then remove the entity)
    DWORD crateRotCheck;      // FUN_004063e0 apply-rot callback (this, float); hooked to a no-op
    DWORD yieldTable;         // 16-byte {idA, idB, countA, countB} plant yield table (0 = none)
    DWORD treeGrowthOffset;   // growth float inside the tree object (0x7E, or 0x82 in 1.01.1-b3)
    DWORD crateIdOffset;      // cargo id inside the crate object (0x77, or 0x7B in 1.01.1-b3)
    DWORD peepBucketBase;     // class-1 owned Peep bucket base; live count is at +2 (1.01: 0x1AE1D, 1.00: 0x1AE14)
    DWORD cargoBayBucketBase; // class-8 room bucket base; Cargo Bay list head is at +10*10 (1.01: 0x1B0CF, 1.00: 0x1B0C6)
};

// Profile 0: Startopia Retail 1.00 (TimeDateStamp: 0x3B1043EA)
// All values below were checked against the Ghidra dump startopia.exe_1.00.c:
//   AddEnergy       FUN_0049ec90  (message 0x35, "add energy")
//   DiscoverTech    FUN_004fcb50  (called with 0xFFFFFFFE in 1.00)
//   SpawnPeep       FUN_004347b0  (one function serves SP and MP in 1.00)
//   SpawnPortable   FUN_00402c90  (message 0x28)
//   GetPlayerSector FUN_004d5890
//   Player          DAT_009a7c9c
//   Slong/Float list DAT_007eb458 / DAT_007eb454
//   Entity slots    DAT_007ff544  (8-byte slots, same layout as 1.01 DAT_0080c02c)
//   StoreCrate      FUN_00449800  (same body as 1.01 FUN_0044a460)
//   Seg cost        DAT_009a85e8  (build changer seg_from_scratch_cost)
//   Tree update     FUN_0044b8f0  (same body as 1.01 FUN_0044cd10)
//   Plant harvest   FUN_0041c580  (same body as 1.01 FUN_0041c900)
//   Crate destroy   FUN_004062e0  (puff 0x43800000, same as 1.01 FUN_004063b0)
static const GameOffsets OFFSETS_RETAIL_1_00 = {
    "Retail 1.00",
    0x00000000, // deductEnergy (disabled; zero-cost segments do not need it)
    0x0009EC90, // FUN_0049ec90
    0x000FCB50, // FUN_004fcb50
    0x000347B0, // FUN_004347b0
    0x000347B0, // FUN_004347b0 (unified in 1.00)
    0x00002C90, // FUN_00402c90
    0x000D5890, // FUN_004d5890
    0x00000000, // Packed inline via bitshift
    0x00000000, // Validated natively inside SpawnPeep
    0x00000000, // No separate MP spawner in 1.00
    0x005A7C9C, // DAT_009a7c9c
    0x003EB458, // DAT_007eb458
    0x003EB454, // DAT_007eb454
    0x003FF544, // DAT_007ff544 entity slot array
    0x00049800, // FUN_00449800 crate -> Cargo Bay store message
    0x005A85E8, // DAT_009a85e8 seg_from_scratch_cost
    0x00000000, // treeFirstGrowRate (no such build changer in 1.00)
    0x0004B8F0, // FUN_0044b8f0 tree growth update
    0x0001C580, // FUN_0041c580 plant harvest drop
    0x000062E0, // FUN_004062e0 crate destroy
    0x00006310, // FUN_00406310 rot apply (this, float); threshold _DAT_00730a5c = 0.3
    0x003B6100, // DAT_007b6100 plant yield table (16-byte rows: idA, idB, countA, countB)
    0x0000007E, // tree growth float at tree + 0x7E
    0x00000077, // crate cargo id at crate + 0x77
    0x0001AE14, // peep owned-count bucket base (count at +2)
    0x0001B0C6  // Cargo Bay room bucket base (10-byte buckets)
};

// Profile 1: Startopia 1.01/1.01b (Retail/Steam/GOG) (TimeDateStamp: 0x3B727110)
static const GameOffsets OFFSETS_STEAM_1_01 = {
    "1.01 / 1.01b (Retail/Steam/GOG)",
    0x00000000, // deductEnergy (disabled)
    0x000A0F60, // FUN_004a0f60
    0x00104940, // FUN_00504940
    0x00035100, // FUN_00435100
    0x00035320, // FUN_00435320
    0x00002C90, // FUN_00402c90
    0x000D82F0, // FUN_004d82f0
    0x00000000, // Packed inline via bitshift
    0x00000000, // Validated natively inside SpawnPeep
    0x005B5588, // DAT_009b5588
    0x005B4CD4, // DAT_009b4cd4
    0x003F7D18, // DAT_007f7d18
    0x003F7D14, // DAT_007f7d14
    0x0040C02C, // DAT_0080c02c (0x0080C02C - 0x00400000)
    0x0004A460, // FUN_0044a460 (crate -> Cargo Bay store message)
    0x005B5670, // DAT_009b5670 seg_from_scratch_cost (0x009B5670 - 0x00400000)
    0x003DE5A0, // DAT_007de5a0 TREE_FIRST_GROW_RATE (0x007DE5A0 - 0x00400000)
    0x0004CD10, // FUN_0044cd10 tree growth update (0x0044CD10 - 0x00400000)
    0x0001C900, // FUN_0041c900 plant harvest drop (0x0041C900 - 0x00400000)
    0x000063B0, // FUN_004063b0 crate destroy (0x004063B0 - 0x00400000)
    0x000063E0, // FUN_004063e0 rot apply (0x004063E0 - 0x00400000)
    0x003C28F0, // DAT_007c28f0 plant yield table (16-byte rows: idA, idB, countA, countB)
    0x0000007E, // tree growth float at tree + 0x7E
    0x00000077, // crate cargo id at crate + 0x77
    0x0001AE1D, // peep owned-count bucket base (count at +2)
    0x0001B0CF  // Cargo Bay room bucket base (10-byte buckets)
};

// Profile 2: Startopia 1.01.1-b3 (Non-Debug)
// All new values checked against the Ghidra dump startopia.exe_1.01.1-b3.c:
//   StoreCrate      FUN_006a50b0  (message 0xb)
//   Seg cost        DAT_00bf6480  (seg_from_scratch_cost)
//   TreeFirstRate   DAT_00c02ad8  (TREE_FIRST_GROW_RATE)
//   Tree update     FUN_006af4f0  (calls FUN_005d96b0; growth at tree + 0x82)
//   Plant harvest   FUN_005d96b0
//   Crate destroy   FUN_0058bb00
//   Rot apply       FUN_0058b2b0  (threshold 0.3, cargo 0xb/0xc/0x11)
// This build has no CARGO_ROT_RATE build changer string, so crate rot is
// stopped through crateRotCheck instead.
static const GameOffsets OFFSETS_1_01_1_B3 = {
    "1.01.1-b3",
    0x00000000, // deductEnergy (disabled)
    0x001AB390, // FUN_005ab390
    0x0029AEA0, // FUN_0069aea0
    0x00229B80, // FUN_00629b80
    0x00229CA0, // FUN_00629ca0
    0x0018B9B0, // FUN_0058b9b0
    0x00237F10, // FUN_00637f10
    0x0005EE30, // FUN_0045ee30
    0x00000000, // Validated natively inside FUN_0062a2e0
    0x007F0C4C, // DAT_00bf0c4c
    0x007E7C2C, // DAT_00be7c2c
    0x0067632C, // DAT_00a7632c
    0x00676330, // DAT_00a76330
    0x00695B14, // DAT_00a95b14 entity slot array (FUN_005727a0: [*handle * 2])
    0x002A50B0, // FUN_006a50b0 crate -> Cargo Bay store message (message 0xb)
    0x007F6480, // DAT_00bf6480 seg_from_scratch_cost
    0x00802AD8, // DAT_00c02ad8 TREE_FIRST_GROW_RATE (registered only, not read)
    0x002AF4F0, // FUN_006af4f0 tree growth update (0x006AF4F0 - 0x00400000)
    0x001D96B0, // FUN_005d96b0 plant harvest drop (0x005D96B0 - 0x00400000)
    0x0018BB00, // FUN_0058bb00 crate destroy (0x0058BB00 - 0x00400000)
    0x0018B2B0, // FUN_0058b2b0 rot apply (0x0058B2B0 - 0x00400000)
    0x00415788, // DAT_00815788 plant yield table (16-byte rows: idA, idB, countA, countB)
    0x00000082, // tree growth float at tree + 0x82 (layout is +4 in this build)
    0x0000007B, // crate cargo id at crate + 0x7B (layout is +4 in this build)
    0x0001AE1D, // peep owned-count bucket base (count at +2)
    0x0001B0CF  // Cargo Bay room bucket base (10-byte buckets)
};

// Profile 3: Startopia 1.01.1-b3_debug
// All new values checked against the Ghidra dump startopia.exe_1.01.1-b3_debug.c:
//   StoreCrate      FUN_006aa050  (message 0xb)
//   Seg cost        DAT_00c039e0  (seg_from_scratch_cost)
//   TreeFirstRate   DAT_00c10038  (TREE_FIRST_GROW_RATE)
//   Tree update     FUN_006b44c0  (calls FUN_005ddf50; growth at tree + 0x82)
//   Plant harvest   FUN_005ddf50
//   Crate destroy   FUN_0058fb20
//   Rot apply       FUN_0058f2d0  (threshold 0.3, cargo 0xb/0xc/0x11)
static const GameOffsets OFFSETS_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug",
    0x00000000, // deductEnergy (disabled: zero-cost segments do not need it)
    0x001AEEC0, // FUN_005aeec0 (message 0x35 = add energy)
    0x002A0430, // FUN_006a0430
    0x0022E2B0, // FUN_0062e2b0
    0x0022E3D0, // FUN_0062e3d0
    0x0018F9D0, // FUN_0058f9d0
    0x0023C680, // FUN_0063c680
    0x00061280, // FUN_00461280
    0x004D9AF8, // DAT_008d9af8
    0x007FE1AC, // DAT_00bfe1ac
    0x007F5170, // DAT_00bf5170
    0x0068387C, // DAT_00a8387c
    0x00683880, // DAT_00a83880
    0x006A306C, // DAT_00aa306c entity slot array (FUN_00576c10: [*handle * 2])
    0x002AA050, // FUN_006aa050 crate -> Cargo Bay store message (message 0xb)
    0x008039E0, // DAT_00c039e0 seg_from_scratch_cost
    0x00810038, // DAT_00c10038 TREE_FIRST_GROW_RATE (registered only, not read)
    0x002B44C0, // FUN_006b44c0 tree growth update (0x006B44C0 - 0x00400000)
    0x001DDF50, // FUN_005ddf50 plant harvest drop (0x005DDF50 - 0x00400000)
    0x0018FB20, // FUN_0058fb20 crate destroy (0x0058FB20 - 0x00400000)
    0x0018F2D0, // FUN_0058f2d0 rot apply (0x0058F2D0 - 0x00400000)
    0x00422948, // DAT_00822948 plant yield table (16-byte rows: idA, idB, countA, countB)
    0x00000082, // tree growth float at tree + 0x82 (layout is +4 in this build)
    0x0000007B, // crate cargo id at crate + 0x7B (layout is +4 in this build)
    0x0001AE1D, // peep owned-count bucket base (count at +2)
    0x0001B0CF  // Cargo Bay room bucket base (10-byte buckets)
};

// Profile 4: 1.02 Experimental Patch
// All values checked against the Ghidra dump startopia.exe_1.02.c and the
// message ids the engine sends for each command:
//   AddEnergy       FUN_004bdb50  (message 0x35)
//   DiscoverTech    FUN_005320c0  (message 0x31)
//   SpawnPeepSP     FUN_0043c820  (message 0x1a)
//   SpawnPeepMP     FUN_0043cac0  (direct spawn, same role as 1.01 FUN_00435320)
//   SpawnPortable   FUN_004033c0  (message 0x28)
//   GetPlayerSector FUN_004fb130
//   StoreCrate      FUN_00454bb0  (message 0xb)
//   Seg cost        DAT_00a7b250  (seg_from_scratch_cost)
//   TreeFirstRate   DAT_00936238  (TREE_FIRST_GROW_RATE)
//   Tree update     FUN_00456a70  (calls FUN_00421960; growth at tree + 0x7E)
//   Plant harvest   FUN_00421960
//   Crate destroy   FUN_00406f40
//   Rot apply       FUN_00406f90  (threshold 0.3, cargo 0xb/0xc/0x11)
//   Rot rate        DAT_00915338  (CARGO_ROT_RATE, live build changer)
//   Build lists     DAT_00950688 (slongs) / DAT_00950684 (floats)
static const GameOffsets OFFSETS_1_02_EXP = {
    "1.02 Experimental",
    0x00000000, // deductEnergy (disabled)
    0x000BDB50, // scriptAddEnergy  (FUN_004bdb50, message 0x35)
    0x001320C0, // discoverTech     (FUN_005320c0, message 0x31)
    0x0003C820, // spawnPeepSP      (FUN_0043c820, message 0x1a)
    0x0003CAC0, // spawnPeepMP      (FUN_0043cac0, direct spawn)
    0x000033C0, // spawnPortable    (FUN_004033c0, message 0x28)
    0x000FB130, // getPlayerSector  (FUN_004fb130)
    0x00000000, // packCoords
    0x00000000, // speciesTable
    0x00677804, // flagMpMode       (DAT_00a77804, network session flag)
    0x00676100, // playerPtr        (DAT_00a76100)
    0x00550688, // buildSlongsList  (DAT_00950688, BUILD SLONGS list head)
    0x00550684, // buildFloatsList  (DAT_00950684, BUILD FLOATS list head)
    0x0056478C, // DAT_0096478c entity slot array (handle * 8 bytes)
    0x00054BB0, // FUN_00454bb0 crate -> Cargo Bay store message (message 0xb)
    0x0067B250, // DAT_00a7b250 seg_from_scratch_cost
    0x00536238, // DAT_00936238 TREE_FIRST_GROW_RATE (registered only, not read)
    0x00056A70, // FUN_00456a70 tree growth update
    0x00021960, // FUN_00421960 plant harvest drop
    0x00006F40, // FUN_00406f40 crate destroy
    0x00006F90, // FUN_00406f90 rot apply (this, float)
    0x0051B188, // DAT_0091b188 plant yield table (16-byte rows: idA, idB, countA, countB)
    0x0000007E, // tree growth float at tree + 0x7E
    0x00000077, // crate cargo id at crate + 0x77
    0x0001AE1D, // peep owned-count bucket base (count at +2)
    0x0001B0CF  // Cargo Bay room bucket base (10-byte buckets)
};

GameOffsets g_offsets = OFFSETS_STEAM_1_01;

// ==============================================================================
// Runtime Version Detector
// ==============================================================================
bool CheckBytesAtRVA(DWORD rva, const BYTE* expected, size_t len)
{
    __try {
        const BYTE* ptr = (const BYTE*)(g_baseAddress + rva);
        return memcmp(ptr, expected, len) == 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void DetectGameVersion()
{
    DWORD timeStamp = 0;
    __try {
        auto* dos = (IMAGE_DOS_HEADER*)g_baseAddress;
        auto* nt = (IMAGE_NT_HEADERS*)(g_baseAddress + dos->e_lfanew);
        timeStamp = nt->FileHeader.TimeDateStamp;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        timeStamp = 0;
    }

    // Repacked builds keep the code bytes but may change the PE TimeDateStamp.
    // These are the first 8 bytes of the AddEnergy function in each build.
    const BYTE sig100[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x28, 0x39 };
    const BYTE sig101[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0xD8, 0xF7 };
    const BYTE sig102[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x08, 0x3F };
    const BYTE sigB3[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0x8D, 0x07 };
    const BYTE sigB3D[] = { 0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0xCD, 0xA7 };

    if (timeStamp == 0x3B1043EA) {
        g_offsets = OFFSETS_RETAIL_1_00;
    }
    else if (timeStamp == 0x3B727110) {
        g_offsets = OFFSETS_STEAM_1_01;
    }
    else if (timeStamp == 0x4129209B) {
        g_offsets = OFFSETS_1_02_EXP;
    }
    else if (timeStamp == 0x60985B0A) {
        g_offsets = OFFSETS_1_01_1_B3;
    }
    else if (timeStamp == 0x625AC486) {
        g_offsets = OFFSETS_1_01_1_B3_DEBUG;
    }
    // Fallback for repacked builds whose TimeDateStamp differs from the stock one.
    else if (CheckBytesAtRVA(OFFSETS_1_01_1_B3.scriptAddEnergy, sigB3, sizeof(sigB3))) {
        g_offsets = OFFSETS_1_01_1_B3;
    }
    else if (CheckBytesAtRVA(OFFSETS_1_01_1_B3_DEBUG.scriptAddEnergy, sigB3D, sizeof(sigB3D))) {
        g_offsets = OFFSETS_1_01_1_B3_DEBUG;
    }
    else if (CheckBytesAtRVA(OFFSETS_1_02_EXP.scriptAddEnergy, sig102, sizeof(sig102))) {
        g_offsets = OFFSETS_1_02_EXP;
    }
    else if (CheckBytesAtRVA(OFFSETS_RETAIL_1_00.scriptAddEnergy, sig100, sizeof(sig100))) {
        g_offsets = OFFSETS_RETAIL_1_00;
    }
    else if (CheckBytesAtRVA(OFFSETS_STEAM_1_01.scriptAddEnergy, sig101, sizeof(sig101))) {
        g_offsets = OFFSETS_STEAM_1_01;
    }
    else {
        g_offsets = OFFSETS_STEAM_1_01;
    }

    LogMsg("[VERSION] Detected Startopia build: %s (TimeStamp=0x%08X, AddEnergy=0x%08X, PlayerPtr=0x%08X)\n",
        g_offsets.versionLabel, timeStamp, g_offsets.scriptAddEnergy, g_offsets.playerPtr);
}

// ==============================================================================
// INI Configuration Settings (Auto-generated beside DLL in plugins\)
// ==============================================================================
int ParseHotkeyString(const char* rawStr)
{
    if (!rawStr || !rawStr[0]) return VK_F12;
    std::string s;
    for (const char* p = rawStr; *p; ++p) {
        if (!isspace((unsigned char)*p)) {
            s.push_back((char)toupper((unsigned char)*p));
        }
    }
    if (s.empty()) return VK_F12;

    if (s == "F1")  return VK_F1;
    if (s == "F2")  return VK_F2;
    if (s == "F3")  return VK_F3;
    if (s == "F4")  return VK_F4;
    if (s == "F5")  return VK_F5;
    if (s == "F6")  return VK_F6;
    if (s == "F7")  return VK_F7;
    if (s == "F8")  return VK_F8;
    if (s == "F9")  return VK_F9;
    if (s == "F10") return VK_F10;
    if (s == "F11") return VK_F11;
    if (s == "F12") return VK_F12;
    if (s == "INSERT" || s == "INS")    return VK_INSERT;
    if (s == "DELETE" || s == "DEL")    return VK_DELETE;
    if (s == "HOME")                    return VK_HOME;
    if (s == "END")                     return VK_END;
    if (s == "PAGEUP" || s == "PGUP")   return VK_PRIOR;
    if (s == "PAGEDOWN" || s == "PGDN") return VK_NEXT;
    if (s == "TILDE" || s == "~" || s == "`") return VK_OEM_3;
    if (s == "TAB")                     return VK_TAB;
    if (s == "PAUSE")                   return VK_PAUSE;

    if (s.size() == 1 && isalnum((unsigned char)s[0])) {
        return (int)s[0];
    }
    if (s.rfind("0X", 0) == 0) {
        int val = (int)strtol(s.c_str(), nullptr, 16);
        if (val > 0 && val < 256) return val;
    }
    return VK_F12;
}

bool ParseIniBool(const char* val, bool defaultVal)
{
    if (!val || !val[0]) return defaultVal;
    if (_stricmp(val, "true") == 0 || strcmp(val, "1") == 0 || _stricmp(val, "yes") == 0) return true;
    if (_stricmp(val, "false") == 0 || strcmp(val, "0") == 0 || _stricmp(val, "no") == 0) return false;
    return defaultVal;
}

void LoadOrCreateIniConfig()
{
    ResolvePluginDirPath("StartopiaCheeseburger.ini", g_iniPath, sizeof(g_iniPath));

    DWORD attrs = GetFileAttributesA(g_iniPath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        FILE* f = nullptr;
        if (fopen_s(&f, g_iniPath, "w") == 0 && f != nullptr) {
            fprintf(f,
                "; Startopia Cheeseburger Menu Plugin Configuration\n"
                "[General]\n"
                "ToggleConsole=false\n"
                "UseImGUI=true\n"
                "Hotkey=F12\n"
                "OutputCrashLog=false\n"
                "ShowMenuOnStart=true\n");
            fclose(f);
        }
    }

    char buf[64]{};
    GetPrivateProfileStringA("General", "ToggleConsole", "false", buf, sizeof(buf), g_iniPath);
    g_config.toggleConsole = ParseIniBool(buf, false);

    GetPrivateProfileStringA("General", "UseImGUI", "true", buf, sizeof(buf), g_iniPath);
    g_config.useImGUI = ParseIniBool(buf, true);

    GetPrivateProfileStringA("General", "Hotkey", "F12", buf, sizeof(buf), g_iniPath);
    strncpy_s(g_config.hotkeyName, buf, sizeof(g_config.hotkeyName) - 1);
    g_config.hotkeyVK = ParseHotkeyString(buf);

    GetPrivateProfileStringA("General", "OutputCrashLog", "false", buf, sizeof(buf), g_iniPath);
    g_config.outputCrashLog = ParseIniBool(buf, false);

    GetPrivateProfileStringA("General", "ShowMenuOnStart", "true", buf, sizeof(buf), g_iniPath);
    g_config.showMenuOnStart = ParseIniBool(buf, true);

    g_menuVisible = g_config.showMenuOnStart;

    LoadMiscOptionsFromIni();
    LoadAutoMaintainFromIni();
}

// ==============================================================================
// Verified Crate, Tech Theory, Room Hard-Plan, Furniture Plan & Peep Catalogs
// ==============================================================================
struct SubTypeEntry {
    unsigned int id;
    const char* label;
};

static const SubTypeEntry g_techTheoryCatalog[] = {
    { 42 , "Alien Artifact (@alien_artifact)" },
    { 76 , "Analysis Bin (@analysis_bin)" },
    { 94 , "Art: Endeavour (@art_endeavour)" },
    { 95 , "Art: Furies (@art_furies)" },
    { 88 , "Art: Gnmerich (@art_gnmerich)" },
    { 89 , "Art: Kategukhat (@art_kategukhat)" },
    { 90 , "Art: Legacy (@art_legacy)" },
    { 91 , "Art: Matter (@art_matter)" },
    { 92 , "Art: Mother (@art_mother)" },
    { 93 , "Art: Planetscape (@art_planetscape)" },
    { 96 , "Art: U-Planter (@art_uplanter)" },
    { 150, "Beer Bar (@beer_bar)" },
    { 108, "Beer Bar Counter (@beer_bar_bar)" },
    { 86 , "Beer Bar Table (@beer_bar_table)" },
    { 121, "Berths (@berths)" },
    { 40 , "Black Market Goods (@black_market_goods)" },
    { 153, "Brig (@brig)" },
    { 78 , "Bunk Bed (@bunk)" },
    { 126, "Cargo Bay (@cargo_bay)" },
    { 151, "Casino (@casino)" },
    { 98 , "Cell (@cell)" },
    { 128, "Charger (@charger)" },
    { 114, "Clock (@clock)" },
    { 149, "Cocktail Bar (@cocktail_bar)" },
    { 109, "Cocktail Bar Counter (@cocktail_bar_bar)" },
    { 97 , "Cocktail Bar Table (@cocktail_bar_table)" },
    { 119, "Collector (@collector)" },
    { 120, "Collector Node (@collector_node)" },
    { 131, "Def-Con (@def_con)" },
    { 132, "Disco (@disco)" },
    { 81 , "Dispenser (@dispenser)" },
    { 117, "Docking Port (@docking_port)" },
    { 124, "Dry Dock (@dry_dock)" },
    { 133, "Fighting Pit (@fighting_pit)" },
    { 35 , "Food Supply (@food_supply)" },
    { 157, "Fountain (@fountain)" },
    { 152, "Gallery (@gallery)" },
    { 154, "Gunner Turret (@gunner2)" },
    { 36 , "Hardware (@hardware)" },
    { 79 , "Health Charts (@health_charts)" },
    { 134, "Holosuite / Suites (@suites)" },
    { 33 , "Industrial (@industrial)" },
    { 73 , "Lab Bench (@lab_bench)" },
    { 123, "Laboratory (@laboratory)" },
    { 113, "Lava Lamp (@lavalamp)" },
    { 140, "Lavotron (@lavotron)" },
    { 87 , "Litter Bin (@litter_bin)" },
    { 106, "Love Bench (@love_bench)" },
    { 105, "Love Chair (@love_chair)" },
    { 155, "Love Nest (@love_nest)" },
    { 38 , "Luxury Item (@luxury_item)" },
    { 83 , "Machine That Pings (@machine_that_pings)" },
    { 82 , "Medi-Bed (@medi_bed)" },
    { 34 , "Medical Supply (@medical_supply)" },
    { 74 , "Microscope (@microscope)" },
    { 39 , "Ore (@ore)" },
    { 135, "Orophux (@orophux)" },
    { 115, "Plant Pot (@plantpot)" },
    { 99 , "Plaza Bench (@plaza_bench)" },
    { 103, "Plaza Fountain (@plaza_fountain)" },
    { 100, "Plaza Lamp (@plaza_lamp)" },
    { 101, "Plaza Monk (@plaza_monk)" },
    { 104, "Plaza Monument (@plaza_monument)" },
    { 102, "Plaza Tower (@plaza_tower)" },
    { 14 , "Police Scutter (@police_scutter)" },
    { 71 , "Projector (@projector)" },
    { 125, "Recycler (@recycler)" },
    { 75 , "Replicator (@replicator)" },
    { 148, "Rough Bar (@rough_bar)" },
    { 107, "Rough Bar Counter (@rough_bar_bar)" },
    { 85 , "Rough Bar Table (@rough_bar_table)" },
    { 130, "Satcom (@satcom)" },
    { 11 , "Scutter Mk I (@scutter_level1)" },
    { 12 , "Scutter Mk II (@scutter_level2)" },
    { 13 , "Scutter Mk III (@scutter_level3)" },
    { 146, "Shop: Army (@shop_army)" },
    { 144, "Shop: Curio (@shop_curio)" },
    { 147, "Shop: General (@shop_general)" },
    { 142, "Shop: Music (@shop_music)" },
    { 143, "Shop: Pooter (@shop_pooter)" },
    { 145, "Shop: Sport (@shop_sport)" },
    { 122, "Sick Bay (@sick_bay)" },
    { 110, "Slug Bar Counter (@slug_bar_bar)" },
    { 111, "Slug Bar Table (@slug_bar_table)" },
    { 141, "Slugpartments (@slugpartments)" },
    { 137, "Star Hotel 1 (@hotel_one)" },
    { 138, "Star Hotel 2 (@hotel_two)" },
    { 139, "Star Hotel 3 (@hotel_three)" },
    { 112, "TeeVee (@teevee)" },
    { 156, "Temple (@temple)" },
    { 129, "Vendor / Dine-O-Mat (@vendor)" },
    { 80 , "Waiting Chair (@waiting_chair)" },
    { 127, "Workshop / Factory (@workshop)" },
    { 72 , "Workstation (@workstation)" },
    { 84 , "X-Ray Machine (@x_ray_machine)" },
};
static const int TECH_THEORY_COUNT = sizeof(g_techTheoryCatalog) / sizeof(g_techTheoryCatalog[0]);

static const SubTypeEntry g_roomPlanCatalog[] = {
    { 5,  "Berth" },
    { 41, "Bio-Deck Fountain" },
    { 10, "Cargo Bay" },
    { 35, "Casino" },
    { 33, "Cocktail Bar" },
    { 4,  "Collector Node" },
    { 30, "Combat Store" },
    { 27, "Computer Shop" },
    { 14, "Comsensor" },
    { 28, "Curiosity Shop" },
    { 13, "Dine-O-Mat" },
    { 16, "Disco" },
    { 1,  "Docking Port" },
    { 3,  "Energy Collector" },
    { 11, "Factory" },
    { 17, "Fighting Pit [!]" },
    { 31, "General Store" },
    { 18, "Holodeck" },
    { 7,  "Laboratory" },
    { 24, "Lavotron" },
    { 29, "Leisure Store" },
    { 37, "Lockdown Brig" },
    { 39, "Love Nest" },
    { 26, "Music Shop" },
    { 19, "Orophux" },
    { 23, "Palace Galactica" },
    { 12, "Recharger" },
    { 34, "Recreational Bar" },
    { 9,  "Recycler" },
    { 32, "Rough Bar" },
    { 38, "Security Column" },
    { 15, "Security Control" },
    { 6,  "Sick Bay" },
    { 25, "Slugpartments" },
    { 22, "Space Inn" },
    { 21, "Star Motel" },
    { 8,  "Stardock" },
    { 36, "Viewing Gallery" },
    { 40, "Zedem Temple (Biodeck Only)" },
    { 20, "Zero-G Gyro [!]" },
};
static const int ROOM_PLAN_COUNT = sizeof(g_roomPlanCatalog) / sizeof(g_roomPlanCatalog[0]);

static const SubTypeEntry g_furniturePlanCatalog[] = {
    { 24, "Art: Endeavour (FURN_ART_ENDEAVOUR)" },
    { 25, "Art: Furies (FURN_ART_FURIES)" },
    { 18, "Art: Gnmerich (FURN_ART_GNMERICH)" },
    { 19, "Art: Kategukhat (FURN_ART_KATEGUKHAT)" },
    { 20, "Art: Legacy (FURN_ART_LEGACY)" },
    { 21, "Art: Matter (FURN_ART_MATTER)" },
    { 22, "Art: Mother (FURN_ART_MOTHER)" },
    { 23, "Art: Planetscape (FURN_ART_PLANETSCAPE)" },
    { 26, "Art: U-Planter (FURN_ART_UPLANTER)" },
    { 38, "Beer Bar Counter (FURN_BEERBAR)" },
    { 16, "Beer Bar Table (FURN_BEERBAR_TABLE)" },
    { 28, "Brig Cell (FURN_CELL)" },
    { 8,  "Bunk Bed (FURN_BUNK)" },
    { 44, "Clock (FURN_CLOCK)" },
    { 39, "Cocktail Bar Counter (FURN_COCKTAILBAR)" },
    { 27, "Cocktail Bar Table (FURN_COCKTAILBAR_TABLE)" },
    { 11, "Dispenser (FURN_DISPENSER)" },
    { 9,  "Health Charts (FURN_HEALTH_CHARTS)" },
    { 3,  "Lab Bench (FURN_LabBench)" },
    { 43, "Lava Lamp (FURN_LAVALAMP)" },
    { 17, "Litter Bin (FURN_LITTER_BIN)" },
    { 36, "Love Bench (FURN_LOVE_BENCH)" },
    { 35, "Love Chair (FURN_LOVE_CHAIR)" },
    { 13, "Machine That Pings (FURN_MACHINE_THAT_PINGS)" },
    { 12, "Medi-Bed (FURN_MEDI_BED)" },
    { 4,  "Microscope (FURN_Microscope)" },
    { 45, "Plant Pot (FURN_PLANTPOT)" },
    { 29, "Plaza Bench (FURN_PLAZA_BENCH)" },
    { 33, "Plaza Fountain (FURN_PLAZA_FOUNTAIN)" },
    { 30, "Plaza Lamp (FURN_PLAZA_LAMP)" },
    { 31, "Plaza Monk Statue (FURN_PLAZA_MONK)" },
    { 34, "Plaza Monument (FURN_PLAZA_MONUMENT)" },
    { 32, "Plaza Tower (FURN_PLAZA_TOWER)" },
    { 1,  "Projector (FURN_Projector)" },
    { 5,  "Replicator (FURN_Replicator)" },
    { 37, "Rough Bar Counter (FURN_ROUGHBAR)" },
    { 15, "Rough Bar Table (FURN_ROUGHBAR_TABLE)" },
    { 40, "Slug Bar Counter (FURN_SLUGBAR)" },
    { 41, "Slug Bar Table (FURN_SLUGBAR_TABLE)" },
    { 42, "TeeVee (FURN_TEEVEE)" },
    { 10, "Waiting Chair (FURN_WAITING_CHAIR)" },
    { 2,  "Workstation (FURN_Workstation)" },
    { 14, "X-Ray Machine (FURN_XRAY_MACHINE)" },
};
static const int FURN_PLAN_COUNT = sizeof(g_furniturePlanCatalog) / sizeof(g_furniturePlanCatalog[0]);

struct CrateCatalogEntry {
    unsigned int id;
    const char* label;
    int subTypeMode; // 0 = standard (maintainable), 1..4 = sub-type crate (non-maintainable)
};

static const CrateCatalogEntry g_crateCatalog[] = {
    { 10, "Alien Artifact",         0 },
    { 8,  "Black Market Supplies",  0 },
    { 9,  "BOMB!",                  0 },
    { 17, "Damaged Goods",          0 },
    { 14, "Droid Crate",            2 },
    { 3,  "Food Crate",             0 },
    { 16, "Furniture Crate",        4 },
    { 15, "Hardplan Crate",         3 },
    { 4,  "Hardware Crate",         0 },
    { 1,  "Industrial Crate",       0 },
    { 11, "Junk",                   0 },
    { 12, "Litter",                 0 },
    { 6,  "Luxury Goods",           0 },
    { 2,  "Medical Supplies",       0 },
    { 7,  "Ore Crate",              0 },
    { 5,  "Technology Crate",       1 },
    { 13, "Turdite",                0 },
};
static const int CRATE_CATALOG_COUNT = sizeof(g_crateCatalog) / sizeof(g_crateCatalog[0]);

struct PeepCatalogEntry {
    unsigned int id;
    const char* label;
    bool canBeResident;
};

static const PeepCatalogEntry g_peepCatalog[] = {
    { 12, "Dahanese Siren (Female)",          true  },
    { 13, "Dahanese Siren (Male)",            true  },
    { 14, "Gem Slug",                         false },
    { 6,  "Gray",                             true  },
    { 8,  "Grekka Targ",                      true  },
    { 9,  "Karmarama",                        true  },
    { 7,  "Kasvagorian",                      true  },
    { 20, "Memau",                            false },
    { 15, "Penitent",                         false },
    { 5,  "Salt Hog",                         true  },
    { 1,  "Scutter Mk I (Maintenance Droid)", false },
    { 2,  "Scutter Mk II (Wheel)",            false },
    { 3,  "Scutter Mk III (Hover)",           false },
    { 4,  "Security Scutter",                 false },
    { 21, "Skrasher",                         false },
    { 19, "Space Vermin",                     false },
    { 22, "Spy",                              false },
    { 11, "Turakken",                         true  },
    { 10, "Zedem Monk",                       true  },
};
static const int PEEP_CATALOG_COUNT = sizeof(g_peepCatalog) / sizeof(g_peepCatalog[0]);

#pragma pack(push, 1)
struct PeepAttributesFull {
    unsigned int peepType;
    unsigned short flags;
    unsigned char moodData[54];
    unsigned int defaultFlag;
    unsigned char skill;
    unsigned char loyalty;
    unsigned char dedication;
    unsigned char infected;
    unsigned char reserved[4];
};
#pragma pack(pop)

// ==============================================================================
// Live Station Census & Stepped Auto-Maintain State
// ==============================================================================
struct PeepMaintainRule {
    bool enabled = false;
    int targetCount = 0;
    int localX = 6;
    int localZ = 6;
    int deck = 0;
    bool resident = true;
    unsigned char skill = 5;
    unsigned char dedication = 5;
    unsigned char loyalty = 5;
};

struct CrateMaintainRule {
    bool enabled = false;
    int targetCount = 0;
    int localX = 8;
    int localZ = 6;
    int deck = 0;
};

static PeepMaintainRule  g_peepMaintainRules[24]{};
static CrateMaintainRule g_crateMaintainRules[18]{};
static std::mutex        g_maintainMutex;

static int g_livePeepResidentCounts[24]{};
static int g_livePeepVisitorCounts[24]{};
// Engine per-species owned Peep count: pPlayer + sp*10 + 0x1AE1D + 2.
// FUN_004f3ee0 ("Normal_Peep_Count") sums these exact ints
// (0x1AE51 = 5*10 + 0x1AE1D + 2), so this is the game's own number.
static int g_livePeepOwnedCounts[24]{};

// Dead-man switch for auto-maintain: after a spawn, remember the count.
// If the count did not rise at the next check, do not spawn again.
static bool g_peepSpawnBaselineValid[24]{};
static int  g_peepSpawnBaselineCount[24]{};
static bool g_peepSpawnPaused[24]{};
static bool g_crateSpawnBaselineValid[18]{};
static int  g_crateSpawnBaselineCount[18]{};
static bool g_crateSpawnPaused[18]{};
static int g_totalLiveResidents = 0;
static int g_totalLiveVisitors = 0;

static int g_liveCrateCounts[18]{};
static int g_liveCrateOwnerCounts[18]{};
static int g_liveCrateBucketCounts[18]{};
static int g_liveCrateListCounts[18]{};
static int g_liveCrateMyCounts[18]{};   // Live class-2 crates whose owner handle is this player
static int g_liveHardplanSubCounts[45]{};
static int g_liveTechSubCounts[165]{};
static int g_totalLiveCrates = 0;
static bool g_hasActiveCargoBay = false;

// ==============================================================================
// Peep Moods (the ATTRIBUTE MODIFIER DATA table in `moods.txt`)
// ==============================================================================
// FUN_004bcfa0 (startopia_part_03.txt) fills nine floats at `peep + 0x186`:
//   `0x186 + index * 4`, index 0..8, each clamped to 0..10000 by FUN_004bde10.
// The mood file lists the attributes in this exact order (`moods in00.txt`, line 30):
//   mind, body, soul, love, nourishment, sleep, fun, toilet, drunkness
// FUN_004bdd00 (startopia_part_03.txt) confirms the offsets:
//   body   = +0x18A   love = +0x192   nourishment = +0x196
//   sleep  = +0x19A   fun  = +0x19E   toilet      = +0x1A2
//   soul   = +0x18E   mind = +0x186   (drunkness = +0x1A6)
static const int PEEP_MOOD_COUNT = 9;
static const int PEEP_MOOD_OFFSET = 0x186;   // nine floats, 0..10000
static const int PEEP_MOOD_MAX = 10000;
static const char* const g_moodLabels[PEEP_MOOD_COUNT] = {
    "Mind", "Body", "Soul", "Love", "Nourishment", "Sleep", "Fun", "Toilet", "Drunkness"
};

// Live Peep list for the Moods tab, rebuilt by the census on the game thread.
struct MoodPeepEntry {
    DWORD ptr;
    int species;
    bool resident;
};
static const int MOOD_PEEP_LIST_MAX = 512;
static MoodPeepEntry g_moodPeepList[MOOD_PEEP_LIST_MAX]{};
static int g_moodPeepListCount = 0;

// Read-back values for the UI (filled on the game thread).
static int g_moodReadValues[PEEP_MOOD_COUNT]{};
static volatile bool g_moodReadReady = false;

// "Keep applied": the game thread rewrites these values at a slow pace.
// A 500 ms rewrite made a busy station (about 330 Peeps) stop responding,
// so the default is now 3 s and the user can pick a faster or slower rate.
static bool g_moodLockEnabled = false;
static int  g_moodLockTarget = 0;      // 0 = all residents, 1 = all visitors, 2 = one Peep
static DWORD g_moodLockPeep = 0;
static int  g_moodLockValues[PEEP_MOOD_COUNT]{};
static DWORD g_moodLockTickMs = 0;
static DWORD g_moodLockIntervalMs = 3000;

// Rates offered in both menus for the "Keep applied" rewrite.
static const int MOOD_RATE_COUNT = 5;
static const DWORD kMoodRates[MOOD_RATE_COUNT] = { 1000, 2000, 3000, 5000, 10000 };
static const char* const kMoodRateLabels[MOOD_RATE_COUNT] = {
    "Every 1 s", "Every 2 s", "Every 3 s", "Every 5 s", "Every 10 s"
};

static int MoodRateIndex(DWORD ms)
{
    int best = 2; // 3 s
    DWORD bestDiff = 0xFFFFFFFFu;
    for (int i = 0; i < MOOD_RATE_COUNT; i++) {
        DWORD diff = (ms > kMoodRates[i]) ? (ms - kMoodRates[i]) : (kMoodRates[i] - ms);
        if (diff < bestDiff) { bestDiff = diff; best = i; }
    }
    return best;
}

static const char* PeepSpeciesLabel(int speciesId)
{
    static char fallback[48];
    for (int i = 0; i < PEEP_CATALOG_COUNT; i++) {
        if ((int)g_peepCatalog[i].id == speciesId) return g_peepCatalog[i].label;
    }
    sprintf_s(fallback, "Species %d", speciesId);
    return fallback;
}

// Species 1..4 are Scutters (droids). They have no mood data; writing moods
// to them crashes the game, so the Moods tab never touches them.
static bool IsScutterSpecies(int speciesId)
{
    return speciesId >= 1 && speciesId <= 4;
}

static DWORD g_lastCensusTickMs = 0;
static bool  g_forceCensusRefresh = true;

// Census stability tracking. A save load rebuilds the player object, the Peep
// entities and the owned-count buckets over several frames. While that happens,
// Peeps can exist before their hire bit is restored, so they look like visitors
// and auto-maintain would spawn replacements from the INI targets. Auto-maintain
// only acts when the counts stayed exactly the same for a full census period and
// no load transition is open.
static void* g_lastCensusPlayer = nullptr;
static USHORT g_lastCensusPlayerHandle = 0;
static DWORD g_censusSuspectUntilMs = 0;
static bool  g_censusTrustworthy = false;
static bool  g_censusHavePrevSnapshot = false;
static DWORD g_prevCensusSnapshotMs = 0;
static DWORD g_censusStableSinceMs = 0;
static int   g_prevCensusResidentCounts[24]{};
static int   g_prevCensusVisitorCounts[24]{};
static int   g_prevCensusOwnedCounts[24]{};

// After a save load or a map change, auto-maintain waits this long before it
// trusts the census again. A half-loaded save can look like a station with
// missing staff, so nothing may spawn during this window.
static const DWORD CENSUS_SETTLE_MS = 20000;

// ==============================================================================
// Save / load the preferred auto-maintain numbers
// The Save button in the Peeps and Crates tabs writes the current rules to the
// plugin INI. The DLL loads them again at the next game start.
// ==============================================================================
void LoadAutoMaintainFromIni()
{
    if (g_iniPath[0] == 0) return;

    char key[32]{};
    char buf[192]{};

    for (int i = 0; i < 24; i++) {
        sprintf_s(key, "Peep%d", i);
        buf[0] = '\0';
        GetPrivateProfileStringA("AutoMaintain", key, "", buf, sizeof(buf), g_iniPath);
        if (buf[0] == '\0') continue;

        int en = 0, target = 0, x = 6, z = 6, deck = 0, res = 1, sk = 5, de = 5, lo = 5;
        if (sscanf_s(buf, "%d,%d,%d,%d,%d,%d,%d,%d,%d",
            &en, &target, &x, &z, &deck, &res, &sk, &de, &lo) != 9) continue;

        PeepMaintainRule& r = g_peepMaintainRules[i];
        r.enabled = (en != 0);
        r.targetCount = ClampInt(target, 0, 999);
        r.localX = ClampInt(x, 0, 15);
        r.localZ = ClampInt(z, 0, 31);
        r.deck = ClampInt(deck, 0, 2);
        r.resident = (res != 0);
        r.skill = (unsigned char)ClampInt(sk, 0, 5);
        r.dedication = (unsigned char)ClampInt(de, 0, 5);
        r.loyalty = (unsigned char)ClampInt(lo, 0, 5);
    }

    for (int i = 1; i < 18; i++) {
        sprintf_s(key, "Crate%d", i);
        buf[0] = '\0';
        GetPrivateProfileStringA("AutoMaintain", key, "", buf, sizeof(buf), g_iniPath);
        if (buf[0] == '\0') continue;

        int en = 0, target = 0, x = 8, z = 6, deck = 0;
        if (sscanf_s(buf, "%d,%d,%d,%d,%d", &en, &target, &x, &z, &deck) != 5) continue;

        CrateMaintainRule& r = g_crateMaintainRules[i];
        r.enabled = (en != 0);
        r.targetCount = ClampInt(target, 0, 999);
        r.localX = ClampInt(x, 0, 15);
        r.localZ = ClampInt(z, 0, 31);
        r.deck = ClampInt(deck, 0, 2);
    }

    g_forceCensusRefresh = true;
    LogMsg("[INI] Loaded saved auto-maintain rules.\n");
}

void SaveAutoMaintainToIni()
{
    if (g_iniPath[0] == 0) {
        LogMsg("[INI] No INI path, auto-maintain rules not saved.\n");
        return;
    }

    char key[32]{};
    char buf[192]{};
    int saved = 0;

    {
        std::lock_guard<std::mutex> lock(g_maintainMutex);

        for (int i = 0; i < 24; i++) {
            const PeepMaintainRule& r = g_peepMaintainRules[i];
            sprintf_s(buf, "%d,%d,%d,%d,%d,%d,%d,%d,%d",
                r.enabled ? 1 : 0, r.targetCount, r.localX, r.localZ, r.deck,
                r.resident ? 1 : 0, (int)r.skill, (int)r.dedication, (int)r.loyalty);
            sprintf_s(key, "Peep%d", i);
            WritePrivateProfileStringA("AutoMaintain", key, buf, g_iniPath);
            saved++;
        }

        for (int i = 1; i < 18; i++) {
            const CrateMaintainRule& r = g_crateMaintainRules[i];
            sprintf_s(buf, "%d,%d,%d,%d,%d",
                r.enabled ? 1 : 0, r.targetCount, r.localX, r.localZ, r.deck);
            sprintf_s(key, "Crate%d", i);
            WritePrivateProfileStringA("AutoMaintain", key, buf, g_iniPath);
            saved++;
        }
    }

    LogMsg("[INI] Saved %d auto-maintain rule(s) to %s\n", saved, g_iniPath);
}

// ==============================================================================
// Save / load the Misc tab check boxes
// The Save button in the Misc tab writes the box states to the plugin INI.
// The DLL loads them again at the next game start. The plant growth hook needs
// the game running, so the load only sets the flags and the game timer turns the
// hook on.
// ==============================================================================
static bool g_pendingMiscApply = false;

void LoadMiscOptionsFromIni()
{
    if (g_iniPath[0] == 0) return;

    char buf[64]{};

    GetPrivateProfileStringA("Misc", "ZeroSegmentCost", "false", buf, sizeof(buf), g_iniPath);
    g_zeroSegmentCost = ParseIniBool(buf, false);
    g_freeNewSegments = g_zeroSegmentCost;

    GetPrivateProfileStringA("Misc", "FastPlantGrowth", "false", buf, sizeof(buf), g_iniPath);
    g_fastPlantGrowth = ParseIniBool(buf, false);

    GetPrivateProfileStringA("Misc", "PlantGrowthSpeed", "10", buf, sizeof(buf), g_iniPath);
    g_plantGrowthMultiplier = ClampInt(atoi(buf), 1, 10);

    GetPrivateProfileStringA("Misc", "DisableCrateRot", "false", buf, sizeof(buf), g_iniPath);
    g_disableCrateRot = ParseIniBool(buf, false);

    // The game timer does the memory writes and the hook install.
    g_pendingMiscApply = true;

    LogMsg("[INI] Loaded Misc options: zero-cost segments=%d, faster plants=%d (x%d), no crate rot=%d\n",
        g_zeroSegmentCost ? 1 : 0, g_fastPlantGrowth ? 1 : 0,
        g_plantGrowthMultiplier, g_disableCrateRot ? 1 : 0);
}

void SaveMiscOptionsToIni()
{
    if (g_iniPath[0] == 0) {
        LogMsg("[INI] No INI path, Misc options not saved.\n");
        return;
    }

    char speedBuf[16]{};
    sprintf_s(speedBuf, "%d", ClampInt(g_plantGrowthMultiplier, 1, 10));

    WritePrivateProfileStringA("Misc", "ZeroSegmentCost", g_zeroSegmentCost ? "true" : "false", g_iniPath);
    WritePrivateProfileStringA("Misc", "FastPlantGrowth", g_fastPlantGrowth ? "true" : "false", g_iniPath);
    WritePrivateProfileStringA("Misc", "PlantGrowthSpeed", speedBuf, g_iniPath);
    WritePrivateProfileStringA("Misc", "DisableCrateRot", g_disableCrateRot ? "true" : "false", g_iniPath);

    LogMsg("[INI] Saved Misc options to %s: zero-cost segments=%d, faster plants=%d (x%d), no crate rot=%d\n",
        g_iniPath, g_zeroSegmentCost ? 1 : 0, g_fastPlantGrowth ? 1 : 0,
        g_plantGrowthMultiplier, g_disableCrateRot ? 1 : 0);
}

// Fast non-VirtualQuery pointer sanity check (for hot-path SEH-guarded loops)
// Startopia's pool allocator packs entities at arbitrary byte alignments (non-4-byte aligned),
// so we check user-mode address bounds without requiring (v & 3) == 0.
static inline bool IsPlausibleUserPtr(const void* ptr)
{
    uintptr_t v = reinterpret_cast<uintptr_t>(ptr);
    return (v >= 0x00010000U && v < 0x7FFF0000U);
}

int ReadIntGetterFromVTable(BYTE* pEnt, int vtableByteOffset)
{
    if (!IsPlausibleUserPtr(pEnt)) return -1;
    DWORD* vtable = *(DWORD**)pEnt;
    if (!IsPlausibleUserPtr(vtable)) return -1;
    BYTE* fn = (BYTE*)vtable[vtableByteOffset / 4];
    uintptr_t fnAddr = reinterpret_cast<uintptr_t>(fn);
    if (fnAddr < 0x00010000U || fnAddr >= 0x7FFF0000U) return -1;

    // B8 XX XX XX XX C3 -> mov eax, imm32; ret
    if (fn[0] == 0xB8 && fn[5] == 0xC3) {
        return *(int*)(fn + 1);
    }
    // 8B 81 XX XX 00 00 -> mov eax, [ecx + disp32]
    if (fn[0] == 0x8B && fn[1] == 0x81) {
        int disp = *(int*)(fn + 2);
        return (disp >= 0 && disp < 0x2000) ? *(int*)(pEnt + disp) : -1;
    }
    // 8B 41 XX -> mov eax, [ecx + disp8]
    if (fn[0] == 0x8B && fn[1] == 0x41) {
        int disp = *(char*)(fn + 2);
        return (disp >= 0 && disp < 0x2000) ? *(int*)(pEnt + disp) : -1;
    }
    // 0F B6 81 XX XX 00 00 -> movzx eax, byte ptr [ecx + disp32]
    if (fn[0] == 0x0F && fn[1] == 0xB6 && fn[2] == 0x81) {
        int disp = *(int*)(fn + 3);
        return (disp >= 0 && disp < 0x2000) ? *(BYTE*)(pEnt + disp) : -1;
    }
    // 0F B6 41 XX -> movzx eax, byte ptr [ecx + disp8]
    if (fn[0] == 0x0F && fn[1] == 0xB6 && fn[2] == 0x41) {
        int disp = *(char*)(fn + 3);
        return (disp >= 0 && disp < 0x2000) ? *(BYTE*)(pEnt + disp) : -1;
    }
    // 0F B7 81 XX XX 00 00 -> movzx eax, word ptr [ecx + disp32]
    if (fn[0] == 0x0F && fn[1] == 0xB7 && fn[2] == 0x81) {
        int disp = *(int*)(fn + 3);
        return (disp >= 0 && disp < 0x2000) ? *(USHORT*)(pEnt + disp) : -1;
    }
    // 0F B7 41 XX -> movzx eax, word ptr [ecx + disp8]
    if (fn[0] == 0x0F && fn[1] == 0xB7 && fn[2] == 0x41) {
        int disp = *(char*)(fn + 3);
        return (disp >= 0 && disp < 0x2000) ? *(USHORT*)(pEnt + disp) : -1;
    }
    return -1;
}

// ==============================================================================
// Global Entity Table Helpers (Verified against FUN_004028c0 / FUN_004328c0)
// ==============================================================================
// The engine entity pool holds 0x9C41 (40001) handles. FUN_0049a0b0 allocates
// them and FUN_0049a590 walks the whole pool with `uVar4 < 0x9c41`. The old
// limit of 8192 hid every crate and plant that got a high handle, so the
// counters read 0 and the harvest found no plants.
static constexpr int MAX_ENTITY_SLOTS = 40001;
static DWORD g_resolvedEntityTableVA = 0;
static bool  g_entityTableChecked = false;

DWORD ResolveLiveEntityTableVA()
{
    if (g_resolvedEntityTableVA != 0) return g_resolvedEntityTableVA;
    if (g_entityTableChecked) return 0;
    g_entityTableChecked = true;

    // 1. Direct O(1) check of FUN_004028c0 instruction bytes (0F B7 01 66 85 C0 75 03 33 C0 C3 8B 04 85 [imm32] C3)
    const BYTE patGetEntity[] = { 0x0F, 0xB7, 0x01, 0x66, 0x85, 0xC0, 0x75, 0x03, 0x33, 0xC0, 0xC3, 0x8B, 0x04, 0x85 };
    BYTE* fnGetEnt = (BYTE*)(g_baseAddress + 0x000028C0);
    if (IsReadableMemory(fnGetEnt, 19) &&
        memcmp(fnGetEnt, patGetEntity, sizeof(patGetEntity)) == 0 &&
        fnGetEnt[18] == 0xC3)
    {
        DWORD tableVA = *(DWORD*)(fnGetEnt + 14);
        if (IsReadableMemory((void*)tableVA, 64)) {
            g_resolvedEntityTableVA = tableVA;
            LogMsg("[CENSUS] Resolved live entity table VA = 0x%08X via FUN_004028c0\n", tableVA);
            return g_resolvedEntityTableVA;
        }
    }

    // 2. Fallback to build-specific static RVA
    if (g_offsets.entityTable != 0) {
        DWORD tableVA = g_baseAddress + g_offsets.entityTable;
        if (IsReadableMemory((void*)tableVA, 64)) {
            g_resolvedEntityTableVA = tableVA;
            LogMsg("[CENSUS] Using static entity table VA = 0x%08X\n", tableVA);
            return g_resolvedEntityTableVA;
        }
    }

    LogMsg("[CENSUS] Entity table VA not resolved for this build; census disabled.\n");
    return 0;
}

// ==============================================================================
// Native Entity & Per-Player Stats Reader (Verified in FUN_004dcad0 / FUN_004e5820 / FUN_004b1150)
// ==============================================================================
// Verified in startopia_part_03.txt & startopia_part_04.txt:
// 1. Global entity linked-list (FUN_004b10f0 / FUN_004b1950):
//    - Every active entity in the world has a slot handle in `DAT_0080c02c[handle * 2]`.
//    - Each 8-byte slot entry at `0x0080C028 + handle * 8` stores:
//        +0x00 (USHORT): prev entity handle in global list
//        +0x02 (USHORT): next entity handle in global list
//        +0x04 (void*) : entity pointer (`DAT_0080c02c`)
// 2. Per-player owned-entity counts & linked lists (`FUN_004dcad0` & `FUN_004e5820`):
//    - `FUN_004dcad0(pPlayer, entClass, subTypeId)` returns a 10-byte bucket struct for
//      entities OWNED by `pPlayer` of that class & subtype:
//        * entClass == 1 (Peeps & Droids owned by pPlayer -> Residents + Player Droids):
//          bucket base = `(BYTE*)pPlayer + subTypeId * 10 + 0x1AE1D`
//          - `+0x00` (USHORT): head entity handle in pPlayer's owned list
//          - `+0x02` (USHORT): tail entity handle in pPlayer's owned list
//          - `+0x04` (int)   : EXACT LIVE OWNED COUNT for that species!
//          (Confirmed by `FUN_004f3ee0`: sums `*(int*)(pPlayer + 0x1ae51)` [species 5: 5*10 + 0x1AE1D + 4 = 0x1AE53],
//           `0x1ae5b` [species 6], `0x1ae65` [species 7 Kasvagorian], ..., `0x1aefb` [species 22]!)
//        * entClass == 2 (Crates & Portables owned by pPlayer):
//          bucket base = `(BYTE*)pPlayer + (subTypeId * 5 + 0xB31) * 2` (`0x1662 + subTypeId * 10`)
//          - `+0x04` (int)   : EXACT LIVE OWNED COUNT for that crate ID!
//        * entClass == 8 (Rooms & Buildings owned by pPlayer):
//          bucket base = `(BYTE*)pPlayer + subTypeId * 10 + 0x1B0CF`
//          - `+0x04` (int)   : EXACT LIVE OWNED COUNT for that room type! (Cargo Bay = 10 -> `0x1B0CF + 100 + 4`)
//    - Total Peeps on Station (Residents + Visitors combined):
//        `*(int*)((BYTE*)pPlayer + 0x15CE)` (confirmed in `FUN_004e5820`: `"Peep_Count", (int)param_1 + 0x15ce`).

int GetEntityClassId(BYTE* pEnt)
{
    int cls = ReadIntGetterFromVTable(pEnt, 0x18);
    if (cls == 1 || cls == 2 || cls == 8) return cls;
    int alt = ReadIntGetterFromVTable(pEnt, 0x1C);
    if (alt == 1 || alt == 2 || alt == 8) return alt;
    return cls;
}

int GetEntitySubTypeId(BYTE* pEnt, int entClass)
{
    int vSub = ReadIntGetterFromVTable(pEnt, 0x1C);
    if (entClass == 8) {
        if (vSub >= 1 && vSub <= 45) return vSub;
        int rType = *(int*)(pEnt + 0xD2);
        return (rType >= 1 && rType <= 45) ? rType : -1;
    }

    if (vSub >= 1 && vSub <= 23) return vSub;
    int subByte = *(BYTE*)(pEnt + 0xDD);
    return (subByte >= 1 && subByte <= 23) ? subByte : -1;
}

// ==============================================================================
// Peep Owner (Resident vs. Visitor) - Verified in startopia_part_03.txt
// ==============================================================================
// FUN_004d50f0(pPeep, pPlayer) is the engine's owner setter:
//   - clears the old owner:   `*(USHORT*)(pPeep + 0x16) = *(USHORT*)(pPlayer + 0x14)`
//     (the owner is stored as an entity handle, not a raw pointer)
//   - or sets it to 0 when the Peep is fired / not employed
//   - and maintains the per-species counters at `pPlayer + species * 10 + 0x1AE1D + 2`
// FUN_004d50d0(pPeep) resolves that handle back to a pointer:
//   `return (&DAT_0080c02c)[*(USHORT*)(pPeep + 0x16) * 2];`
// IMPORTANT: the owner handle is NOT the hire flag. `FUN_00435650` also calls the owner
// setter for a Peep spawned as a Visitor, so both Residents and Visitors can point at the
// player. Use `IsPeepHired()` (employee bit `peep + 0xBC & 4`) for the census.
// NOTE: `*(BYTE*)(pEnt + 0xAD)` is NOT a hired flag. The engine increments that byte over time
// (startopia_part_04.txt, ~line 27977: `*(char*)(peep + 0xad) = *(char*)(peep + 0xad) + 1;` until
// it saturates at 0xFF), so a long-staying Visitor ends up looking "hired" by that test.
DWORD GetPeepOwnerPlayer(BYTE* pEnt)
{
    if (!IsPlausibleUserPtr(pEnt)) return 0;

    USHORT ownerHandle = 0;
    memcpy(&ownerHandle, pEnt + 0x16, sizeof(USHORT));
    if (ownerHandle == 0 || ownerHandle >= MAX_ENTITY_SLOTS) return 0;

    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) return 0;

    DWORD* entitySlots = (DWORD*)tableVA;
    DWORD owner = entitySlots[(size_t)ownerHandle * 2];
    if (!IsPlausibleUserPtr((void*)owner)) return 0;
    return owner;
}

// ==============================================================================
// Peep Employee bit (Resident vs. Visitor) - Verified in startopia_part_01.txt
// ==============================================================================
// The real "hired" flag is bit 2 (0x04) of the byte at `peep + 0xBC`:
//   - hire path (`startopia_part_01.txt`, ~line 48150):
//         `(**(code **)(*this + 0xc))(pPlayer); *(byte *)(this + 0xbc) |= 4;`
//   - FUN_0042b030 (hire) sets the bit, FUN_0042b070 (fire) clears it.
//   - the save/load path stores it separately from the "leaving" bit 0x80.
// The owner handle at `peep + 0x16` is NOT a hire flag: `FUN_00435650` calls the owner
// setter (`vtable + 0x0C`) with the spawning player for EVERY Peep, so a spawned
// Visitor also points at the player. That is why Visitors were counted as Residents.
// The engine also keeps a persistent hire flag in bit 0x20 of the DWORD at
// `peep + 0xB8`. The game sets it when a Peep is hired and clears it when a
// Peep is fired. The engine's own save loader rebuilds the employee bit from
// this flag for older save formats. Check both bits so loaded Residents are
// not shown as Visitors when only one of the two flags came back from the save.
bool IsPeepHired(BYTE* pEnt)
{
    if (!IsPlausibleUserPtr(pEnt)) return false;
    if ((*(BYTE*)(pEnt + 0xBC) & 0x04) != 0) return true;
    return (*(BYTE*)(pEnt + 0xB8) & 0x20) != 0;
}

// Dead / dying Peep check. The game engine uses this exact test on all five builds:
//   - body mood (`peep + 0x18A`, second of the nine mood floats at 0x186) below 1.0
//   - action state byte (`peep + 0x29`) is ',' (0x2C, the dead pose state)
// A dead Peep stays in the entity table as a corpse until a scuzzer removes it.
// The census skips these Peeps so the shown counts and auto-maintain see the real total.
bool IsPeepDead(BYTE* pEnt)
{
    if (!IsPlausibleUserPtr(pEnt)) return false;
    if (*(char*)(pEnt + 0x29) == ',') return true;
    float body = *(float*)(pEnt + PEEP_MOOD_OFFSET + 4);
    return body < 1.0f;
}

// ==============================================================================
// Locate a DROP TILE just OUTSIDE the Player's Active Cargo Bay (entClass == 8,
// Room Type 10).
// A crate placed on a tile INSIDE the bay is absorbed into the bay inventory at
// once: no crate on the deck, no cargo-droid animation, no shelf entry (only the
// HUD count goes up). The engine's own crate deliveries land next to the bay and
// a droid carries them in, so we drop just outside the bay footprint.
// ==============================================================================
bool FindPlayerCargoBayDropTile(void* pPlayer, int slotIndex, unsigned int& outPackedCoord)
{
    if (!IsPlausibleUserPtr(pPlayer)) return false;
    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) return false;

    DWORD* entitySlots = (DWORD*)tableVA;

    __try {
        // Walk pPlayer's exact Cargo Bay room list from FUN_004dcad0(pPlayer, 8, 10):
        // head handle is in the class-8 room bucket for Cargo Bay (type 10)
        USHORT curHandle = *(USHORT*)((BYTE*)pPlayer + 10 * 10 + g_offsets.cargoBayBucketBase);
        int guard = 0;
        while (curHandle != 0 && curHandle < MAX_ENTITY_SLOTS && guard++ < 512) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)curHandle * 2];
            if (!IsPlausibleUserPtr(pEnt)) break;

            USHORT nextHandle = *(USHORT*)(pEnt + 0x20);
            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x10) == 0 && GetEntityClassId(pEnt) == 8 && GetEntitySubTypeId(pEnt, 8) == 10) {
                int minX = *(int*)(pEnt + 0xAE);
                int minZ = *(int*)(pEnt + 0xB2);
                int maxX = *(int*)(pEnt + 0xB6);
                int maxZ = *(int*)(pEnt + 0xBA);

                int tileMinX = (minX >> 8) & 0xFF;
                int tileMinZ = (minZ >> 8) & 0x1F;
                int tileMaxX = (maxX >> 8) & 0xFF;
                int tileMaxZ = (maxZ >> 8) & 0x1F;

                // Build the ring of tiles that touch the bay footprint from the outside.
                unsigned int cand[512];
                int nCand = 0;
                for (int x = tileMinX; x <= tileMaxX && nCand < 512; x++) {
                    if (tileMinZ - 1 >= 0) cand[nCand++] = ((unsigned int)x << 8) | (unsigned int)(tileMinZ - 1);
                }
                for (int x = tileMinX; x <= tileMaxX && nCand < 512; x++) {
                    if (tileMaxZ + 1 <= 31) cand[nCand++] = ((unsigned int)x << 8) | (unsigned int)(tileMaxZ + 1);
                }
                for (int z = tileMinZ; z <= tileMaxZ && nCand < 512; z++) {
                    if (tileMinX - 1 >= 0) cand[nCand++] = ((unsigned int)(tileMinX - 1) << 8) | (unsigned int)z;
                }
                for (int z = tileMinZ; z <= tileMaxZ && nCand < 512; z++) {
                    if (tileMaxX + 1 <= 255) cand[nCand++] = ((unsigned int)(tileMaxX + 1) << 8) | (unsigned int)z;
                }
                if (nCand == 0) return false;

                unsigned int cell = cand[slotIndex % nCand];
                unsigned int targetX = (cell >> 8) & 0xFFU;
                unsigned int targetZ = cell & 0xFFU;

                unsigned int deck = 0;
                int worldY = *(int*)(pEnt + 0x40);
                if (worldY >= 0x4000) deck = 2;
                else if (worldY >= 0x2000) deck = 1;

                outPackedCoord = (((deck & 3U) << 5 | (targetZ & 0x1FU)) << 8) | (targetX & 0xFFU);
                return true;
            }
            if (nextHandle == curHandle) break;
            curHandle = nextHandle;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return false;
}

void RefreshLiveEntityCounts(void* pPlayer)
{
    if (!IsPlausibleUserPtr(pPlayer)) return;
    g_censusTrustworthy = false;
    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) return;

    DWORD* entitySlots = (DWORD*)tableVA;

    int resCounts[24]{};
    int visCounts[24]{};
    int totRes = 0;
    int totVis = 0;
    int legacyHiredCount = 0;

    int crateCounts[18]{};
    int crateOwnerCounts[18]{};
    int crateBucketCounts[18]{};
    int crateListCounts[18]{};
    int crateMyCounts[18]{};

    // Crate owner handle sits at crate + 0x16 and holds the owner's handle
    // (`*(short *)(this + 0x16) = param_1[5]` in FUN_004d5830). The player's own
    // handle is pPlayer + 0x14. This lets us count only THIS player's crates of
    // one cargo id, instead of every crate on the station.
    USHORT myPlayerHandle = 0;
    memcpy(&myPlayerHandle, (BYTE*)pPlayer + 0x14, sizeof(USHORT));
    int peepOwnedCounts[24]{};
    int deadOwnedCounts[24]{};
    int totDeadOwned = 0;
    int hpSubCounts[45]{};
    int techSubCounts[165]{};
    int totCrates = 0;
    int class2Total = 0;
    int crateMyTotal = 0;
    bool foundCargoBay = false;

    MoodPeepEntry moodPeeps[MOOD_PEEP_LIST_MAX]{};
    int moodPeepCount = 0;

    __try {
        // 0. Read the engine's own per-species owned Peep count.
        //    FUN_004f3ee0 sums `pPlayer + sp*10 + 0x1AE1D + 2` for species 5..22
        //    (startopia_part_04.txt ~line 23824). This number moves as soon as a
        //    spawn finishes, so auto-maintain can trust it.
        for (int sp = 1; sp <= 23; sp++) {
            int owned = 0;
            memcpy(&owned, (BYTE*)pPlayer + sp * 10 + g_offsets.peepBucketBase + 2, sizeof(int));
            if (owned < 0 || owned > 10000) owned = 0;
            peepOwnedCounts[sp] = owned;
        }

        // 1 & 2. Single authoritative scan of the global entity slot table (`DAT_0080c02c`) for all
        //        active Peeps & Droids (entClass == 1):
        //        - Do NOT walk `pPlayer + sp * 10 + 0x1AE1D` via `+0x20`, because `+0x20` is the
        //          doubly-linked list PREV pointer (`FUN_004b1dd0`), which breaks when the head Peep is fired.
        //        - Do NOT filter out `(stateFlags & 0x01) == 0`, because Startopia clears bit `0x01`
        //          (`FUN_0042e9a0`) whenever a Peep enters a room, berth, or turbolift!
        //        - Instead, check `deck = *(char*)(pEnt + 0x3F)` (`0..2` = Sub/Leisure/Bio deck), which is
        //          `0..2` for every real Peep/Droid on the station (even inside rooms/lifts) and `-1` (0xFF)
        //          for the 3 unplaced background map-controller entities on a fresh sandbox!
        //        - Resident vs. Visitor: use the engine's employee bit `pEnt + 0xBC & 4`
        //          (see IsPeepHired()), not the owner handle and not the `+0xAD` byte.
        for (int slot = 1; slot < MAX_ENTITY_SLOTS; slot++) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)slot * 2];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue; // stale table slot

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x10) != 0) continue; // Destroyed / free slot
            if ((stateFlags & 0x08) != 0) continue; // Departing / boarded ship

            if (GetEntityClassId(pEnt) == 2) {
                // Crate count by type, for this player only. The owner handle is at
                // crate + 0x16 (FUN_004d5750/FUN_004d5830 copy the owner's handle from
                // owner + 0x14 into it). Crates that leave the player's owned list (a
                // droid carries one, or it sits in the Cargo Bay) still have this owner
                // handle, so they are still counted. Other companies' crates are not.
                class2Total++;
                int cid = GetEntitySubTypeId(pEnt, 2);
                if (cid >= 1 && cid <= 17) {
                    crateOwnerCounts[cid]++;
                    USHORT ownerHandle = 0;
                    memcpy(&ownerHandle, pEnt + 0x16, sizeof(USHORT));
                    if (myPlayerHandle != 0 && ownerHandle == myPlayerHandle) {
                        crateMyCounts[cid]++;
                        crateMyTotal++;
                    }
                }
            }

            if (GetEntityClassId(pEnt) == 1) {
                signed char deck = *(signed char*)(pEnt + 0x3F);
                if (deck < 0 || deck > 2) continue; // Skip unplaced background/template entities

                int sp = GetEntitySubTypeId(pEnt, 1);
                if (sp >= 1 && sp <= 23) {
                    // A Peep is a Hired Resident when the engine's employee bit is set
                    // (`peep + 0xBC & 4`: FUN_0042b030 sets it on hire, FUN_0042b070 clears
                    // it on fire). The owner handle (`peep + 0x16`) is NOT a hire flag, because
                    // the spawn call gives every Peep the spawning player as owner.
                    bool hireBit = (*(BYTE*)(pEnt + 0xBC) & 0x04) != 0;
                    bool legacyHireBit = (*(BYTE*)(pEnt + 0xB8) & 0x20) != 0;
                    bool isHired = hireBit || legacyHireBit;
                    if (!hireBit && legacyHireBit) legacyHiredCount++;

                    if (IsPeepDead(pEnt)) {
                        // A corpse still belongs to the player until a scuzzer removes it,
                        // so remember it and take it out of the engine owned count below.
                        USHORT ownerHandle = 0;
                        memcpy(&ownerHandle, pEnt + 0x16, sizeof(USHORT));
                        if (myPlayerHandle != 0 && ownerHandle == myPlayerHandle) {
                            deadOwnedCounts[sp]++;
                        }
                        continue; // do not count in the census or the Moods list
                    }

                    if (moodPeepCount < MOOD_PEEP_LIST_MAX && !IsScutterSpecies(sp)) {
                        MoodPeepEntry& me = moodPeeps[moodPeepCount++];
                        me.ptr = (DWORD)pEnt;
                        me.species = sp;
                        me.resident = isHired;
                    }

                    if (isHired) {
                        resCounts[sp]++;
                        totRes++;
                    }
                    else {
                        visCounts[sp]++;
                        totVis++;
                    }
                }
            }
        }

        // Remove dead Peeps from the engine owned count. The engine decrements that
        // count only when the corpse is removed, so otherwise auto-maintain sees a
        // full station while the floor is still covered with corpses.
        for (int sp = 1; sp <= 23; sp++) {
            if (deadOwnedCounts[sp] > 0) {
                totDeadOwned += deadOwnedCounts[sp];
                peepOwnedCounts[sp] -= deadOwnedCounts[sp];
                if (peepOwnedCounts[sp] < 0) peepOwnedCounts[sp] = 0;
            }
        }

        // 3. Walk pPlayer's native owned-crate linked list per Cargo ID (`FUN_004dcad0(pPlayer, 2, cargoId)`):
        //    - Head handle at `(cargoId * 5 + 0xB31) * 2` (USHORT), next handle at `pEnt + 0x20` (USHORT)
        for (int cid = 1; cid <= 17; cid++) {
            size_t bucketOff = (size_t)(cid * 5 + 0xB31) * 2;

            // The bucket is { USHORT head, int liveCount, DWORD flags } (10 bytes).
            // The count sits at +2: the engine does `*(int *)(bucket + 2) += 1` when a
            // crate becomes owned (FUN_004d5830) and `-= 1` when it is released
            // (FUN_004d59d0), startopia_part_03.txt ~line 52758. The old read at +4 was
            // the high half of this int and always 0, so the count never moved. This count
            // is per cargo id and also includes crates inside the Cargo Bay.
            int bucketLive = 0;
            memcpy(&bucketLive, (BYTE*)pPlayer + bucketOff + 2, sizeof(int));
            if (bucketLive < 0 || bucketLive > 10000) bucketLive = 0;
            crateBucketCounts[cid] = bucketLive;

            USHORT curHandle = 0;
            memcpy(&curHandle, (BYTE*)pPlayer + bucketOff, sizeof(USHORT));
            int guard = 0;
            while (curHandle != 0 && curHandle < MAX_ENTITY_SLOTS && guard++ < 1024) {
                BYTE* pEnt = (BYTE*)entitySlots[(size_t)curHandle * 2];
                if (!IsPlausibleUserPtr(pEnt)) break;
                USHORT nextHandle = 0;
                memcpy(&nextHandle, pEnt + 0x20, sizeof(USHORT));
                BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
                if ((stateFlags & 0x10) == 0 && GetEntityClassId(pEnt) == 2) {
                    crateListCounts[cid]++;
                    totCrates++;
                    USHORT subTypeId = *(USHORT*)(pEnt + 0xDE);
                    if (subTypeId == 0) subTypeId = *(USHORT*)(pEnt + 0xE0);
                    if (cid == 15 && subTypeId >= 1 && subTypeId < 45) hpSubCounts[subTypeId]++;
                    else if (cid == 5 && subTypeId >= 1 && subTypeId < 165) techSubCounts[subTypeId]++;
                }
                if (nextHandle == curHandle) break;
                curHandle = nextHandle;
            }

            // Per-type count for the menu and the auto-maintain rule.
            // The engine bucket at +2 (FUN_004dcad0 + FUN_004d5980) is the exact
            // player-owned number and also counts crates inside the Cargo Bay.
            // Use it when it is bigger than the live scan.
            crateCounts[cid] = crateMyCounts[cid];
            if (crateBucketCounts[cid] > crateCounts[cid]) crateCounts[cid] = crateBucketCounts[cid];
        }

        // 4. Cargo Bay count from FUN_004dcad0(pPlayer, 8, 10).
        //    The 10-byte bucket is { USHORT headHandle, int count, DWORD flags }, so the count
        //    sits at bucket + 2 (`*(int*)(bucket + 2) += 1` in FUN_004d50f0, and FUN_004f3ee0
        //    sums `pPlayer + species * 10 + 0x1AE1D + 2` as "Normal_Peep_Count").
        int cargoBayCount = *(int*)((BYTE*)pPlayer + 10 * 10 + g_offsets.cargoBayBucketBase + 2);
        foundCargoBay = (cargoBayCount > 0 && cargoBayCount < 100);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }

    g_hasActiveCargoBay = foundCargoBay;

    memcpy(g_moodPeepList, moodPeeps, sizeof(MoodPeepEntry) * (size_t)moodPeepCount);
    g_moodPeepListCount = moodPeepCount;

    memcpy(g_livePeepResidentCounts, resCounts, sizeof(resCounts));
    memcpy(g_livePeepVisitorCounts, visCounts, sizeof(visCounts));
    memcpy(g_livePeepOwnedCounts, peepOwnedCounts, sizeof(peepOwnedCounts));
    g_totalLiveResidents = totRes;
    g_totalLiveVisitors = totVis;

    memcpy(g_liveCrateCounts, crateCounts, sizeof(crateCounts));
    memcpy(g_liveCrateOwnerCounts, crateOwnerCounts, sizeof(crateOwnerCounts));
    memcpy(g_liveCrateBucketCounts, crateBucketCounts, sizeof(crateBucketCounts));
    memcpy(g_liveCrateListCounts, crateListCounts, sizeof(crateListCounts));
    memcpy(g_liveCrateMyCounts, crateMyCounts, sizeof(crateMyCounts));
    memcpy(g_liveHardplanSubCounts, hpSubCounts, sizeof(hpSubCounts));
    memcpy(g_liveTechSubCounts, techSubCounts, sizeof(techSubCounts));
    g_totalLiveCrates = totCrates;

    const DWORD now = GetTickCount();

    int enginePeepTotal = 0;
    __try {
        enginePeepTotal = *(int*)((BYTE*)pPlayer + 0x15CE);
        if (enginePeepTotal < 0 || enginePeepTotal > 100000) enginePeepTotal = 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        enginePeepTotal = 0;
    }

    int ownedSum = 0;
    for (int sp = 5; sp <= 22; sp++) ownedSum += peepOwnedCounts[sp];

    // A save load or a new map replaces the player object and rebuilds the
    // entities. Also watch the player's entity handle: the game can place a new
    // player object at the same address, so the pointer alone is not enough.
    USHORT myHandleNow = 0;
    memcpy(&myHandleNow, (BYTE*)pPlayer + 0x14, sizeof(USHORT));
    const bool playerChanged =
        (g_lastCensusPlayer != pPlayer) ||
        (g_lastCensusPlayerHandle != 0 && myHandleNow != 0 && myHandleNow != g_lastCensusPlayerHandle);
    if (playerChanged) {
        // The first census of a session counts as a transition too, so
        // auto-maintain waits for the counts to settle after a map load.
        g_censusSuspectUntilMs = now + CENSUS_SETTLE_MS;
        g_censusHavePrevSnapshot = false;
        g_censusStableSinceMs = 0;
        for (int sp = 0; sp < 24; sp++) {
            g_peepSpawnBaselineValid[sp] = false;
            g_peepSpawnPaused[sp] = false;
        }
        for (int cid = 0; cid < 18; cid++) {
            g_crateSpawnBaselineValid[cid] = false;
            g_crateSpawnPaused[cid] = false;
        }
        LogMsg("[CENSUS] Load/map transition (player=0x%p handle=%u). Auto-maintain paused for %u ms while counts settle.\n",
            pPlayer, (unsigned)myHandleNow, (unsigned)CENSUS_SETTLE_MS);
        g_lastCensusPlayer = pPlayer;
        g_lastCensusPlayerHandle = myHandleNow;
    }
    else if (g_lastCensusPlayerHandle == 0 && myHandleNow != 0) {
        g_lastCensusPlayerHandle = myHandleNow;
    }

    // Engine says there are Peeps, but the live scan sees none: the load is not
    // finished. Retry on the fast queue timer until it settles. Do NOT use the
    // engine owned count here: it counts owned Visitors too, so a station with
    // Visitors but no hired Residents would never look settled.
    const bool inconsistent = (enginePeepTotal > 0 && (totRes + totVis) == 0);
    if (inconsistent) {
        g_censusSuspectUntilMs = now + 5000;
        g_censusHavePrevSnapshot = false;
        g_censusStableSinceMs = 0;
        g_forceCensusRefresh = true;
        static DWORD s_lastInconsistentLogMs = 0;
        if ((DWORD)(now - s_lastInconsistentLogMs) >= 2000) {
            s_lastInconsistentLogMs = now;
            LogMsg("[CENSUS] Counts not settled (EnginePeepCount=%d OwnedSum=%d Res=%d Vis=%d LegacyHired=%d). Retrying; auto-maintain paused.\n",
                enginePeepTotal, ownedSum, totRes, totVis, legacyHiredCount);
        }
    }

    const bool sameAsPrev = g_censusHavePrevSnapshot &&
        memcmp(g_prevCensusResidentCounts, resCounts, sizeof(resCounts)) == 0 &&
        memcmp(g_prevCensusVisitorCounts, visCounts, sizeof(visCounts)) == 0 &&
        memcmp(g_prevCensusOwnedCounts, peepOwnedCounts, sizeof(peepOwnedCounts)) == 0;
    if (!sameAsPrev || g_censusStableSinceMs == 0) {
        g_censusStableSinceMs = now;
    }

    // Auto-maintain trusts the census when the load transition window is over
    // and the scan agrees with the engine. Do NOT require the whole snapshot to
    // be frozen: Visitors come and go every tick, so an identical-snapshot rule
    // would keep auto-maintain off on every live station.
    g_censusTrustworthy = !inconsistent && (LONG)(now - g_censusSuspectUntilMs) >= 0;

    memcpy(g_prevCensusResidentCounts, resCounts, sizeof(resCounts));
    memcpy(g_prevCensusVisitorCounts, visCounts, sizeof(visCounts));
    memcpy(g_prevCensusOwnedCounts, peepOwnedCounts, sizeof(peepOwnedCounts));
    g_prevCensusSnapshotMs = now;
    g_censusHavePrevSnapshot = true;

    static bool s_loggedFirstCensus = false;
    if (!s_loggedFirstCensus && (totRes + totVis) > 0) {
        s_loggedFirstCensus = true;
        int bucketTotal = 0;
        for (int cid = 1; cid <= 17; cid++) bucketTotal += crateBucketCounts[cid];
        LogMsg("[CENSUS-DIAG] pPlayer=0x%p | Res=%d Vis=%d (EnginePeepCount=%d OwnedSum=%d DeadOwned=%d LegacyHired=%d) Crates=%d Class2=%d BucketTotal=%d MyCrates=%d CargoBay=%d\n",
            pPlayer, totRes, totVis, enginePeepTotal, ownedSum, totDeadOwned, legacyHiredCount, totCrates, class2Total,
            bucketTotal, crateMyTotal, foundCargoBay ? 1 : 0);
    }

    g_lastCensusTickMs = now;
    if (!inconsistent) {
        g_forceCensusRefresh = false;
    }

    if (!g_config.useImGUI && g_menuHwnd != nullptr) {
        UpdateClassicCountLabels();
    }
}

// ==============================================================================
// Thread-Safe Main-Thread Command Queue
// ==============================================================================
enum CommandType {
    CMD_ADD_ENERGY,
    CMD_UNLOCK_ALL_TECH,
    CMD_SPAWN_PEEP,
    CMD_SPAWN_CRATE,
    CMD_REFRESH_CENSUS,
    CMD_HARVEST_ALL_TREES,
    CMD_SET_MOODS,
    CMD_READ_MOODS,
    CMD_REMOVE_DAMAGED_CRATES
};

struct ModCommand {
    CommandType type;
    int amount;
    unsigned int id;
    unsigned int extraData;
    int localX;
    int localZ;
    int deck;
    bool resident;
    unsigned char skill;
    unsigned char dedication;
    unsigned char loyalty;
    int batchSlotIndex;
    int moodValues[9];
};

std::queue<ModCommand> g_cmdQueue;
std::mutex g_cmdMutex;

void EnqueueCommand(const ModCommand& cmd)
{
    LogMsg("[CMD-QUEUE] Enqueued command type=%d (id=%u, amount=%d)\n", (int)cmd.type, cmd.id, cmd.amount);
    std::lock_guard<std::mutex> lock(g_cmdMutex);
    g_cmdQueue.push(cmd);
}

void EvaluateAutoMaintainRules(void* pPlayer)
{
    if (pPlayer == nullptr) return;

    {
        std::lock_guard<std::mutex> lock(g_cmdMutex);
        if (!g_cmdQueue.empty()) return;
    }

    // Never act on a half-loaded or shifting census. Wait until the load has
    // finished and two snapshots agree, so loaded residents are not mistaken
    // for visitors and replaced from the saved INI targets.
    if (!g_censusTrustworthy) {
        static DWORD s_lastSkippedLogMs = 0;
        DWORD now = GetTickCount();
        if ((DWORD)(now - s_lastSkippedLogMs) >= 5000) {
            s_lastSkippedLogMs = now;
            LogMsg("[AUTO-MAINTAIN] Skipped: census not settled yet (Res=%d Vis=%d stableMs=%u suspectInMs=%d).\n",
                g_totalLiveResidents, g_totalLiveVisitors,
                (unsigned)(now - g_censusStableSinceMs),
                (int)(LONG)(g_censusSuspectUntilMs - now));
        }
        return;
    }

    std::lock_guard<std::mutex> lock(g_maintainMutex);

    // 1. Replenish any Peep species below target count (strictly Resident for hireable species)
    for (int id = 1; id <= 22; id++) {
        const auto& rule = g_peepMaintainRules[id];
        if (!rule.enabled || rule.targetCount <= 0) continue;

        // Count hired Residents from the live scan only. The engine owned count
        // also counts owned Visitors, so it is not a Resident count; it is logged
        // for diagnostics. The census trust gate already holds auto-maintain
        // back during a load or map change.
        int scanCount = g_livePeepResidentCounts[id];
        int ownedCount = g_livePeepOwnedCounts[id];
        int currentCount = scanCount;

        if (currentCount >= rule.targetCount) {
            g_peepSpawnBaselineValid[id] = false;
            g_peepSpawnPaused[id] = false;
            continue;
        }

        // Dead-man switch: if the count did not rise after the last spawn,
        // stop and log once. This stops endless spawning.
        if (g_peepSpawnBaselineValid[id] && currentCount <= g_peepSpawnBaselineCount[id]) {
            if (!g_peepSpawnPaused[id]) {
                g_peepSpawnPaused[id] = true;
                LogMsg("[AUTO-PEEP] ID %d count=%d (scan=%d owned=%d) did not rise after the last spawn. Auto-maintain paused for this species.\n",
                    id, currentCount, scanCount, ownedCount);
            }
            continue;
        }
        g_peepSpawnPaused[id] = false;

        {
            int deficit = rule.targetCount - currentCount;
            if (deficit > 10) deficit = 10;
            LogMsg("[AUTO-PEEP] ID %d count=%d < target=%d (scan=%d owned=%d) -> Spawning %d replacement(s)\n",
                id, currentCount, rule.targetCount, scanCount, ownedCount, deficit);
            g_peepSpawnBaselineValid[id] = true;
            g_peepSpawnBaselineCount[id] = currentCount;

            for (int i = 0; i < deficit; i++) {
                int sx = (rule.localX + (i % 6)) & 0x0F;
                int sy = (rule.localZ + (i / 6)) & 0x1F;
                EnqueueCommand({
                    CMD_SPAWN_PEEP, 0, (unsigned int)id, 0,
                    sx, sy, rule.deck,
                    rule.resident, rule.skill, rule.dedication, rule.loyalty, i
                    });
            }
            g_forceCensusRefresh = true;
        }
    }

    // 2. Replenish any Standard Crate below target count
    for (int id = 1; id <= 17; id++) {
        const auto& rule = g_crateMaintainRules[id];
        if (!rule.enabled || rule.targetCount <= 0) continue;

        // Count only THIS player's live crates of this cargo id:
        //   - live class-2 crates whose owner handle is the player (g_liveCrateMyCounts).
        // The owned-list walk double counts (one crate appears in more than one step),
        // and the engine bucket can hold stored cargo. Both are logged only.
        // The engine bucket at `(id*5 + 0xB31)*2 + 2` is the player's owned
        // count for this cargo id (it also holds crates inside the Cargo Bay).
        // Take the larger of that and the live scan.
        int mineCount = g_liveCrateMyCounts[id];
        int bucketCount = g_liveCrateBucketCounts[id];
        int currentCount = bucketCount > mineCount ? bucketCount : mineCount;

        LogMsg("[AUTO-CRATE] CargoID %d target=%d count=%d (mine=%d, list=%d, allOwner=%d, bucket=%d)\n",
            id, rule.targetCount, currentCount, mineCount,
            g_liveCrateListCounts[id], g_liveCrateOwnerCounts[id], bucketCount);

        if (currentCount >= rule.targetCount) {
            g_crateSpawnBaselineValid[id] = false;
            g_crateSpawnPaused[id] = false;
            continue;
        }

        if (g_crateSpawnBaselineValid[id] && currentCount <= g_crateSpawnBaselineCount[id]) {
            if (!g_crateSpawnPaused[id]) {
                g_crateSpawnPaused[id] = true;
                LogMsg("[AUTO-CRATE] CargoID %d count=%d did not rise after the last spawn. Auto-maintain paused for this cargo.\n",
                    id, currentCount);
            }
            continue;
        }
        g_crateSpawnPaused[id] = false;

        {
            int deficit = rule.targetCount - currentCount;
            if (deficit > 10) deficit = 10;
            g_crateSpawnBaselineValid[id] = true;
            g_crateSpawnBaselineCount[id] = currentCount;

            // Spread replacement crates over nearby tiles. Two spawns on the same
            // tile often fail, because the first crate already sits there.
            static int s_crateSpawnRotate[18]{};
            for (int i = 0; i < deficit; i++) {
                int slot = s_crateSpawnRotate[id]++;
                int sx = (rule.localX + (slot % 6)) & 0x0F;
                int sy = (rule.localZ + ((slot / 6) % 4)) & 0x1F;
                EnqueueCommand({
                    CMD_SPAWN_CRATE, 0, (unsigned int)id, 0,
                    sx, sy, rule.deck,
                    false, 0, 0, 0, i
                    });
            }
            g_forceCensusRefresh = true;
        }
    }
}

// ==============================================================================
// Subclassed Game Main-Thread WndProc (Paced Command Queue + 15s Census/Maintain)
// ==============================================================================
LRESULT CALLBACK SubclassGameWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_TIMER) {
        if (wParam == GAME_QUEUE_TIMER_ID) {
            ProcessCommandQueueOnMainThread();
        }
        else if (wParam == GAME_CENSUS_TIMER_ID) {
            void* pPlayer = *(void**)(g_baseAddress + g_offsets.playerPtr);
            if (pPlayer != nullptr) {
                RefreshLiveEntityCounts(pPlayer);
                {
                    DWORD now = GetTickCount();
                    LogMsg("[CENSUS] Tick: Res=%d Vis=%d trustworthy=%d stableMs=%u suspectInMs=%d\n",
                        g_totalLiveResidents, g_totalLiveVisitors, g_censusTrustworthy ? 1 : 0,
                        (unsigned)(now - g_censusStableSinceMs),
                        (int)(LONG)(g_censusSuspectUntilMs - now));
                }
                EvaluateAutoMaintainRules(pPlayer);
            }
        }
        else if (wParam == GAME_FREEZE_TIMER_ID) {
            ApplyEnergyFreeze();
        }
    }
    return CallWindowProcA(pOriginalGameWndProc, hwnd, uMsg, wParam, lParam);
}

LONG WINAPI GlobalVectoredCrashHandler(PEXCEPTION_POINTERS ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code == 0x406D1388 || code == 0xE06D7363 || code == 0x40010006 || code == EXCEPTION_BREAKPOINT) {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // Ignore internal SEH probes inside our own DLL (handled safely by __try / __except)
    // Instruction pointer: `Eip` is 32-bit only, `Rip` is 64-bit only.
#if defined(_WIN64)
    uintptr_t eip = (uintptr_t)ep->ContextRecord->Rip;
#else
    uintptr_t eip = (uintptr_t)ep->ContextRecord->Eip;
#endif
    if (g_baseAddress != 0 && eip >= g_baseAddress && eip < g_baseAddress + 0x00400000) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    HMODULE hFaultMod = nullptr;
    if (GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCSTR>(static_cast<uintptr_t>(eip)),
        &hFaultMod) && hFaultMod != nullptr)
    {
        HMODULE hSelf = nullptr;
        if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&GlobalVectoredCrashHandler),
            &hSelf) && hFaultMod == hSelf)
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
    }

    DWORD ghidraAddr = (DWORD)((g_baseAddress != 0 && eip >= g_baseAddress) ? (eip - g_baseAddress + 0x00400000) : 0);

    LogMsg("\n[FATAL CRASH] =====================================\n");
    LogMsg("Exception Code : 0x%08X | Live EIP: 0x%08X | Ghidra: 0x%08X\n", code, (unsigned int)eip, ghidraAddr);
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        LogMsg("Access Type    : %s memory at 0x%08X\n",
            ep->ExceptionRecord->ExceptionInformation[0] ? "WRITING" : "READING",
            (DWORD)ep->ExceptionRecord->ExceptionInformation[1]);
    }
    LogMsg("===================================================\n");
    return EXCEPTION_CONTINUE_SEARCH;
}

void ApplyMenuAlwaysOnTop(bool alwaysOnTop)
{
    g_alwaysOnTop = alwaysOnTop;
    if (g_menuHwnd != nullptr && g_menuVisible) {
        SetWindowPos(
            g_menuHwnd,
            g_alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
            0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE
        );
    }
}

// ==============================================================================
// Engine Function Typedefs & Execution Helpers
// ==============================================================================
typedef unsigned int(__fastcall* tScriptAddEnergy)(void* pPlayer, int amount);
typedef void(__fastcall* tDiscoverTech)(void* pPlayer, unsigned int techId);
typedef int(__fastcall* tGetPlayerSector)(void* pPlayer, int unusedDeck);
typedef unsigned int* (__thiscall* tPackCoords)(unsigned int* outPacked, char x, unsigned int z, unsigned int deck);
typedef unsigned int(__fastcall* tSpawnPeepSP)(int mode, unsigned int* pPackedCoords, unsigned int peepType, unsigned short angle, void* pPlayer, void* pAttr);
typedef void(__fastcall* tSpawnPeepMP)(int mode, unsigned int* pPackedCoords, int peepType, unsigned int angle, void* pPlayer, int* pAttr);
typedef unsigned int(__fastcall* tSpawnPortable)(unsigned int* pPackedCoords, unsigned int cargoType, unsigned int angle, void* pPlayer, unsigned int extraData, int flag);
typedef unsigned int(__fastcall* tStoreCrate)(void* pCrate, void* pPlayer);

unsigned int GetSafePlayerTile(void* pPlayer, int localOffsetX, int localZ, int deck)
{
    auto GetSector = (tGetPlayerSector)(g_baseAddress + g_offsets.getPlayerSector);

    unsigned int minX = *(unsigned int*)((BYTE*)pPlayer + 0x1785 + deck * 4);
    unsigned int maxX = *(unsigned int*)((BYTE*)pPlayer + 0x1791 + deck * 4);
    int sector = GetSector(pPlayer, deck);

    unsigned char finalX = (unsigned char)((minX + localOffsetX) & 0xFF);
    if (minX == 0 && maxX == 0) {
        finalX = (unsigned char)((sector * 0x10 + localOffsetX) & 0xFF);
    }

    unsigned int packedCoord = 0;
    if (g_offsets.packCoords != 0) {
        auto PackCoords = (tPackCoords)(g_baseAddress + g_offsets.packCoords);
        PackCoords(&packedCoord, (char)finalX, (unsigned int)localZ, (unsigned int)deck);
    }
    else {
        packedCoord = ((((unsigned int)deck & 3U) << 5 | ((unsigned int)localZ & 0x1FU)) << 8) |
            ((unsigned int)finalX & 0xFFU);
    }
    return packedCoord;
}

void ExecuteAddEnergy(void* pPlayer, int amount)
{
    auto ScriptAddEnergy = (tScriptAddEnergy)(g_baseAddress + g_offsets.scriptAddEnergy);
    LogMsg("[EXEC-ENERGY] Modifying player energy by %+d (pPlayer=0x%p)\n", amount, pPlayer);
    ScriptAddEnergy(pPlayer, amount);
}

typedef void(__thiscall* tDeductEnergy)(void* pThis, int amount, void* pPlayer);
tDeductEnergy pOriginalDeductEnergy = nullptr;

void __fastcall HookedDeductEnergy(void* pThis, void* /*edx*/, int amount, void* pPlayer)
{
    pOriginalDeductEnergy(pThis, amount, pPlayer);

    if (g_freeNewSegments && amount == 10000 && pPlayer != nullptr) {
        void* pLocalPlayer = *(void**)(g_baseAddress + g_offsets.playerPtr);
        if (pPlayer == pLocalPlayer) {
            LogMsg("[REFUND-SEG] Refunding %d energy for segment unlock (pPlayer=0x%p)\n", amount, pPlayer);
            ExecuteAddEnergy(pPlayer, amount);
        }
    }
}

void ExecuteUnlockAllTech(void* pPlayer)
{
    auto DiscoverTech = (tDiscoverTech)(g_baseAddress + g_offsets.discoverTech);
    LogMsg("[EXEC-TECH] Discovering @alltech (0xFFFFFFFF) for pPlayer=0x%p\n", pPlayer);
    DiscoverTech(pPlayer, 0xFFFFFFFF);
}

void ExecuteSpawnPeep(const ModCommand& cmd, void* pPlayer)
{
    if (cmd.id < 1 || cmd.id > 23) return;

    if (g_offsets.speciesTable != 0) {
        void** speciesTable = (void**)(g_baseAddress + g_offsets.speciesTable);
        if (speciesTable[cmd.id] == nullptr) {
            LogMsg("[PEEP-SKIP] Peep ID %u is NOT loaded in species table for this map.\n", cmd.id);
            return;
        }
    }

    int mpFlag = (g_offsets.flagMpMode != 0) ? *(int*)(g_baseAddress + g_offsets.flagMpMode) : 0;
    unsigned int packedCoord = GetSafePlayerTile(pPlayer, cmd.localX, cmd.localZ, cmd.deck);

    PeepAttributesFull attr{};
    attr.peepType = cmd.id;
    attr.flags = cmd.resident ? 1 : 0;
    attr.defaultFlag = 1;
    attr.skill = cmd.skill;
    attr.loyalty = cmd.loyalty;
    attr.dedication = cmd.dedication;
    attr.infected = 0;

    LogMsg("[EXEC-PEEP] ID=%u | Pos=(%d,%d) Deck=%d | Res=%d | S/D/L=%u/%u/%u | Packed=0x%08X\n",
        cmd.id, cmd.localX, cmd.localZ, cmd.deck, cmd.resident ? 1 : 0,
        cmd.skill, cmd.dedication, cmd.loyalty, packedCoord);

    unsigned int spawnedHandle = 0;
    if (mpFlag == 0) {
        auto SpawnSP = (tSpawnPeepSP)(g_baseAddress + g_offsets.spawnPeepSP);
        spawnedHandle = SpawnSP(0, &packedCoord, cmd.id, 0, pPlayer, &attr);
    }
    else {
        auto SpawnMP = (tSpawnPeepMP)(g_baseAddress + g_offsets.spawnPeepMP);
        SpawnMP(0, &packedCoord, (int)cmd.id, 0, pPlayer, (int*)&attr);
    }

    // Mirror the engine hire path for Residents: it sets the persistent hire
    // flag `peep + 0xB8` bit 0x20 together with `peep + 0xBC` bit 4. The spawn
    // path (FUN_0042b030) sets only the 0xBC bit, so set the 0xB8 bit here.
    // The engine's save loader rebuilds the employee bit from 0xB8 for older
    // save formats, so this keeps spawned Residents as Residents after a load.
    if (cmd.resident && spawnedHandle != 0) {
        __try {
            DWORD tableVA = ResolveLiveEntityTableVA();
            if (tableVA != 0) {
                DWORD* entitySlots = (DWORD*)tableVA;
                USHORT h = (USHORT)(spawnedHandle & 0xFFFFU);
                if (h > 0 && h < MAX_ENTITY_SLOTS) {
                    BYTE* pNew = (BYTE*)entitySlots[(size_t)h * 2];
                    if (IsPlausibleUserPtr(pNew) && IsReadableMemory(pNew, 0x200) &&
                        GetEntityClassId(pNew) == 1 && GetEntitySubTypeId(pNew, 1) == (int)cmd.id) {
                        *(DWORD*)(pNew + 0xB8) |= 0x20;
                        *(BYTE*)(pNew + 0xBC) |= 0x04;
                    }
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            LogMsg("[EXEC-PEEP] Persistent hire flag update skipped (exception)\n");
        }
    }

    // Do NOT change the engine state after the spawn call.
    // `FUN_00435650` already:
    //   - sets the owner handle at `peep + 0x16` to pPlayer for EVERY Peep (Visitors too),
    //   - sets the employee bit `peep + 0xBC & 4` only when `attr.flags & 1` (Resident) is set,
    //     through FUN_0042b030.
    // Calling the engine's fire / owner functions on the new Peep crashed the game
    // (mod_crash.log, 2026-12-10 02:13:17), and the census only needs the employee bit.
    if (g_offsets.scriptAddEnergy == 0x000A0F60) {
        __try {
            DWORD tableVA = ResolveLiveEntityTableVA();
            if (tableVA != 0) {
                DWORD* entitySlots = (DWORD*)tableVA;
                BYTE* pNewPeep = nullptr;

                USHORT h = (USHORT)(spawnedHandle & 0xFFFFU);
                if (h > 0 && h < MAX_ENTITY_SLOTS && IsPlausibleUserPtr((void*)entitySlots[(size_t)h * 2])) {
                    BYTE* cand = (BYTE*)entitySlots[(size_t)h * 2];
                    if (GetEntityClassId(cand) == 1 && GetEntitySubTypeId(cand, 1) == (int)cmd.id) {
                        pNewPeep = cand;
                    }
                }

                // Fallback: newest Peep of this species that matches the wanted hire state.
                if (pNewPeep == nullptr) {
                    for (int slot = MAX_ENTITY_SLOTS - 1; slot >= 1; slot--) {
                        BYTE* cand = (BYTE*)entitySlots[(size_t)slot * 2];
                        if (!IsPlausibleUserPtr(cand)) continue;
                        if (!IsReadableMemory(cand, 0x200)) continue;
                        BYTE flags = *(BYTE*)(cand + 0x3E);
                        if ((flags & 0x10) != 0) continue;
                        if (GetEntityClassId(cand) != 1) continue;
                        if (GetEntitySubTypeId(cand, 1) != (int)cmd.id) continue;
                        if (IsPeepHired(cand) != cmd.resident) continue;
                        pNewPeep = cand;
                        break;
                    }
                }

                if (pNewPeep != nullptr) {
                    LogMsg("[EXEC-PEEP] %s Peep 0x%p hired=%d owner=0x%p\n",
                        cmd.resident ? "Resident" : "Visitor", pNewPeep,
                        IsPeepHired(pNewPeep) ? 1 : 0, (void*)GetPeepOwnerPlayer(pNewPeep));
                }
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            LogMsg("[EXEC-PEEP] Post-spawn check skipped (exception)\n");
        }
    }
}

void ExecuteSpawnCrate(void* pPlayer, unsigned int cargoTypeId, unsigned int extraData, int localX, int localZ, int deck, int batchSlotIndex)
{
    if (cargoTypeId < 1 || cargoTypeId > 17) return;

    (void)batchSlotIndex;

    // Crates drop on the chosen deck tile. Do not hand them to the Cargo Bay here:
    // a stored crate leaves the player's owned-crate list, so the 15 s census stops
    // seeing it and auto-maintain spawns a new one every 15 s.
    auto SpawnPortable = (tSpawnPortable)(g_baseAddress + g_offsets.spawnPortable);
    unsigned int packedCoord = GetSafePlayerTile(pPlayer, localX, localZ, deck);

    int flag = (cargoTypeId == 0xB || cargoTypeId == 0xC) ? 0 : 1;

    LogMsg("[EXEC-CRATE] CargoID=%u | Extra=%u | DeckTile | Packed=0x%08X\n",
        cargoTypeId, extraData, packedCoord);

    unsigned int res = SpawnPortable(&packedCoord, cargoTypeId, 0, pPlayer, extraData, flag);
    LogMsg("[EXEC-CRATE] SpawnPortable returned: %u\n", res);
}

// ==============================================================================
// Live BUILD SLONGS & BUILD FLOATS Discovery & Editor
// ==============================================================================
struct BuildVarEntry {
    std::string name;
    int category;
    bool isFloat;
    void* pValueAddr;
    int defaultInt;
    float defaultFloat;
    int minInt;
    int maxInt;
    float minFloat;
    float maxFloat;
};

static std::vector<BuildVarEntry> g_buildVars;
static int g_lastScannedBuildCount = -1;

static const char* g_buildCategoryNames[] = {
    "All Categories",
    "Segments & Station",
    "Factory & Cargo",
    "Rooms & Furniture",
    "Droids & Peeps",
    "Combat & AI",
    "Economy & Costs",
    "Environment & Misc"
};
static const int BUILD_CATEGORY_COUNT = 8;

int ClassifyBuildVarCategory(const char* name)
{
    if (strstr(name, "SEG") || strstr(name, "SEGMENT") || strstr(name, "STATION_YUMNESS") ||
        strstr(name, "ENERGY_HEALTHY") || strstr(name, "ENERGY_YELLOW")) {
        return 1;
    }
    if (strstr(name, "CARGO_") || strstr(name, "VENDOR_") || strstr(name, "SHOP_")) {
        return 2;
    }
    if (strstr(name, "ROOM_") || strstr(name, "FURNITURE_") || strstr(name, "COLLECTOR_")) {
        return 3;
    }
    if (strstr(name, "SCUTTER_") || strstr(name, "SCUZZER_") || strstr(name, "PEEP_") ||
        strstr(name, "PENITENT_") || strstr(name, "GEMSLUG_") || strstr(name, "MEMAU_") ||
        strstr(name, "DISEASE_") || strstr(name, "TRADER_")) {
        return 4;
    }
    if (strstr(name, "AI_") || strstr(name, "LASER") || strstr(name, "BLAST_") ||
        strstr(name, "CRIMINALS_") || strstr(name, "DISABLE_WAR") || strstr(name, "GUNNER2_") ||
        strstr(name, "SPAWN_ROOM")) {
        return 5;
    }
    if (strstr(name, "COST") || strstr(name, "RRP") || strstr(name, "PROFIT") || strstr(name, "HANDOUT")) {
        return 6;
    }
    return 7;
}

void ComputeSmartRangeInt(const char* name, int defVal, int& outMin, int& outMax)
{
    if (strstr(name, "UNLOCK_ALL_SEGS") || strstr(name, "DISABLE_WAR") || strstr(name, "AI_FIGHT_")) {
        outMin = 0; outMax = 1; return;
    }
    if (strstr(name, "PERCENT") || strstr(name, "PROBABILITY") || strstr(name, "CHANCE")) {
        outMin = (defVal < 0) ? defVal : 0;
        outMax = (defVal > 100) ? defVal * 2 : 100;
        return;
    }
    if (strstr(name, "LEVEL") && defVal <= 255) {
        outMin = 0; outMax = 255; return;
    }
    outMin = (defVal < 0) ? (defVal * 2) : 0;
    int absDef = (defVal < 0) ? -defVal : defVal;
    if (absDef == 0) outMax = 1000;
    else if (absDef <= 20) outMax = 100;
    else if (absDef <= 500) outMax = absDef * 5;
    else outMax = absDef * 4;
}

void ComputeSmartRangeFloat(const char* name, float defVal, float& outMin, float& outMax)
{
    if (strstr(name, "BUILD_SUN_")) {
        outMin = -2.0f; outMax = 2.0f; return;
    }
    if (strstr(name, "CHANCE")) {
        outMin = 0.0f; outMax = 100.0f; return;
    }
    outMin = (defVal < 0.0f) ? (defVal * 2.0f) : 0.0f;
    float absDef = (defVal < 0.0f) ? -defVal : defVal;
    if (absDef < 0.0001f) outMax = 10.0f;
    else if (absDef < 0.05f) outMax = absDef * 20.0f;
    else if (absDef <= 5.0f) outMax = absDef * 10.0f;
    else outMax = absDef * 4.0f;
}

struct RawBuildNode {
    const char* name;
    void* pValueAddr;
    bool isFloat;
};

int ReadBuildVarsRaw(RawBuildNode* outNodes, int maxNodes)
{
    int count = 0;
    __try {
        DWORD node = *(DWORD*)(g_baseAddress + g_offsets.buildSlongsList);
        int guard = 0;
        while (node != 0 && node > 0x10000 && guard++ < 2048 && count < maxNodes) {
            const char* varName = *(const char**)(node + 0x0C);
            int* pVal = (int*)(node + 0x14);
            if (varName != nullptr && (uintptr_t)varName > 0x10000 && varName[0] != '\0') {
                outNodes[count++] = { varName, pVal, false };
            }
            node = *(DWORD*)(node + 0x08);
        }

        node = *(DWORD*)(g_baseAddress + g_offsets.buildFloatsList);
        guard = 0;
        while (node != 0 && node > 0x10000 && guard++ < 2048 && count < maxNodes) {
            const char* varName = *(const char**)(node + 0x0C);
            float* pVal = (float*)(node + 0x14);
            if (varName != nullptr && (uintptr_t)varName > 0x10000 && varName[0] != '\0') {
                outNodes[count++] = { varName, pVal, true };
            }
            node = *(DWORD*)(node + 0x08);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
    return count;
}

void EnsureBuildVarsLoaded(bool forceRescan = false)
{
    if (g_baseAddress == 0) return;

    RawBuildNode rawNodes[2048]{};
    int count = ReadBuildVarsRaw(rawNodes, 2048);
    if (count < 0) {
        LogMsg("[BUILD-VARS] Exception while scanning build changer lists.\n");
        return;
    }
    if (count == 0) return;

    if (!forceRescan && count == g_lastScannedBuildCount) {
        return;
    }

    g_buildVars.clear();
    g_buildVars.reserve(count);

    for (int i = 0; i < count; i++) {
        BuildVarEntry entry{};
        entry.name = rawNodes[i].name;
        entry.category = ClassifyBuildVarCategory(rawNodes[i].name);
        entry.isFloat = rawNodes[i].isFloat;
        entry.pValueAddr = rawNodes[i].pValueAddr;

        if (!entry.isFloat) {
            entry.defaultInt = *(int*)entry.pValueAddr;
            ComputeSmartRangeInt(rawNodes[i].name, entry.defaultInt, entry.minInt, entry.maxInt);
        }
        else {
            entry.defaultFloat = *(float*)entry.pValueAddr;
            ComputeSmartRangeFloat(rawNodes[i].name, entry.defaultFloat, entry.minFloat, entry.maxFloat);
        }
        g_buildVars.push_back(entry);
    }

    g_lastScannedBuildCount = count;
    LogMsg("[BUILD-VARS] Indexed %zu live BUILD SLONG/FLOAT entries.\n", g_buildVars.size());
}

bool MatchesBuildFilter(const BuildVarEntry& entry, int catFilter, const char* searchFilter)
{
    if (catFilter > 0 && entry.category != catFilter) return false;
    if (!searchFilter || searchFilter[0] == '\0') return true;

    std::string hay = entry.name;
    std::string needle = searchFilter;
    for (char& c : hay) c = (char)toupper((unsigned char)c);
    for (char& c : needle) c = (char)toupper((unsigned char)c);
    return hay.find(needle) != std::string::npos;
}

// ==============================================================================
// Zero-Cost New Segments
// The build changer `seg_from_scratch_cost` is a live 32-bit global (DAT_009b5670
// in 1.01). FUN_004fb3a0 (segment build) compares it with the player's energy and
// then subtracts it through FUN_004a1970. When the value is 0 the check always
// passes and 0 energy is taken, so new and repaired segments are free.
// Missions can load their own value (10000 or 15000), so we keep writing 0.
// ==============================================================================
void ApplyZeroSegmentCost()
{
    if (g_offsets.segFromScratchCost == 0) return;

    __try {
        int* pCost = (int*)(g_baseAddress + g_offsets.segFromScratchCost);

        if (g_zeroSegmentCost) {
            if (g_savedSegmentCost < 0 && *pCost != 0) {
                g_savedSegmentCost = *pCost;
                LogMsg("[SEG-COST] Saving original seg_from_scratch_cost = %d\n", g_savedSegmentCost);
            }
            if (*pCost != 0) {
                LogMsg("[SEG-COST] seg_from_scratch_cost %d -> 0 (free segments)\n", *pCost);
                *pCost = 0;
            }
        }
        else if (g_savedSegmentCost > 0) {
            LogMsg("[SEG-COST] Restoring seg_from_scratch_cost = %d\n", g_savedSegmentCost);
            *pCost = g_savedSegmentCost;
            g_savedSegmentCost = -1;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[SEG-COST] Could not write seg_from_scratch_cost (exception).\n");
    }
}

// ==============================================================================
// Freeze Crate Rot
// Every build has a rot apply function (1.01: FUN_004063e0, called with the
// new rot amount). The mod hooks it and returns at once while the box is
// ticked, so crates never rot. This is needed because 1.00, 1.01.1-b3 and
// 1.01.1-b3_debug have no live CARGO_ROT_RATE value in the dump.
// If a profile has no rot function address, the old fallback keeps the live
// CARGO_ROT_RATE float at 0 instead (1.01 and 1.02 both have that value).
// ==============================================================================
void* FindLiveBuildFloat(const char* name)
{
    void* result = nullptr;
    __try {
        DWORD node = *(DWORD*)(g_baseAddress + g_offsets.buildFloatsList);
        int guard = 0;
        while (node != 0 && node > 0x10000 && guard++ < 2048) {
            const char* varName = *(const char**)(node + 0x0C);
            if (varName != nullptr && (uintptr_t)varName > 0x10000 && strcmp(varName, name) == 0) {
                result = (void*)(node + 0x14);
                break;
            }
            node = *(DWORD*)(node + 0x08);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return result;
}

// The rot apply function is called with the new rot amount. It decides if the
// crate is damaged goods and then applies rot. Return early when the box is
// ticked, so no crate ever rots. (1.01.1-b3 and 1.01.1-b3_debug have no
// CARGO_ROT_RATE build changer, so this hook is the only way there.)
// The game calls it as __thiscall (this, float); keep that register/stack shape.
static void(__fastcall* g_pOriginalCrateRotCheck)(void*, void*, float) = nullptr;
static bool g_crateRotHookTried = false;

static void __fastcall HookedCrateRotCheck(void* self, void* unused, float amount)
{
    if (g_disableCrateRot) return;
    if (g_pOriginalCrateRotCheck != nullptr) g_pOriginalCrateRotCheck(self, unused, amount);
}

static bool InstallCrateRotHook()
{
    if (g_pOriginalCrateRotCheck != nullptr) return true;
    if (g_offsets.crateRotCheck == 0) return false;

    if (MH_Initialize() != MH_OK && MH_Initialize() != MH_ERROR_ALREADY_INITIALIZED) {
        LogMsg("[WARN] MinHook init failed for the crate rot hook.\n");
        return false;
    }

    void* pTarget = (void*)(g_baseAddress + g_offsets.crateRotCheck);
    if (MH_CreateHook(pTarget, reinterpret_cast<LPVOID>(&HookedCrateRotCheck), reinterpret_cast<LPVOID*>(&g_pOriginalCrateRotCheck)) == MH_OK &&
        MH_EnableHook(pTarget) == MH_OK) {
        LogMsg("[ROT] Hooked the rot apply function at 0x%p\n", pTarget);
        return true;
    }

    LogMsg("[WARN] Failed to hook the rot apply function at 0x%p.\n", pTarget);
    g_pOriginalCrateRotCheck = nullptr;
    return false;
}

void ApplyCrateRotFreeze()
{
    if (g_offsets.crateRotCheck != 0) {
        if (!g_crateRotHookTried) {
            g_crateRotHookTried = true;
            InstallCrateRotHook();
        }
        return;
    }

    if (!g_disableCrateRot && g_savedCrateRotRate < 0.0f) return;

    float* pRate = (float*)FindLiveBuildFloat("CARGO_ROT_RATE");
    if (pRate == nullptr) return;

    __try {
        if (g_disableCrateRot) {
            if (g_savedCrateRotRate < 0.0f && *pRate > 0.0f) {
                g_savedCrateRotRate = *pRate;
                LogMsg("[ROT] Saving original CARGO_ROT_RATE = %.4f\n", g_savedCrateRotRate);
            }
            if (*pRate != 0.0f) {
                LogMsg("[ROT] CARGO_ROT_RATE %.4f -> 0 (crate rot off)\n", *pRate);
                *pRate = 0.0f;
            }
        }
        else if (g_savedCrateRotRate >= 0.0f) {
            if (*pRate == 0.0f) *pRate = g_savedCrateRotRate;
            LogMsg("[ROT] Restoring CARGO_ROT_RATE = %.4f\n", g_savedCrateRotRate);
            g_savedCrateRotRate = -1.0f;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[ROT] Could not write CARGO_ROT_RATE (exception).\n");
    }
}

// ==============================================================================
// Freeze Current Energy
// The player's spendable energy is the 32-bit value at player + 0x36 (wallet
// struct at player + 0x2A, field + 0xC; see FUN_004a18d0 and FUN_004a1970 in
// the 1.01 dump). player + 0x4E is the energy debt. While the box is ticked we
// copy both values back on a fast timer, so income and expenses change nothing.
// ==============================================================================
void SetEnergyFreeze(bool freeze)
{
    g_freezeEnergy = freeze;
    g_freezeEnergyCaptured = false;
    g_frozenPlayer = nullptr;
    LogMsg("[FREEZE] Freeze current energy = %d\n", freeze ? 1 : 0);
}

void ApplyEnergyFreeze()
{
    if (!g_freezeEnergy) return;

    void* pPlayer = *(void**)(g_baseAddress + g_offsets.playerPtr);
    if (pPlayer == nullptr) return;

    __try {
        if (!g_freezeEnergyCaptured || pPlayer != g_frozenPlayer) {
            g_frozenEnergy = *(int*)((BYTE*)pPlayer + 0x36);
            g_frozenDebt = *(int*)((BYTE*)pPlayer + 0x4E);
            g_frozenPlayer = pPlayer;
            g_freezeEnergyCaptured = true;
            LogMsg("[FREEZE] Holding energy at %d (debt %d, pPlayer=0x%p)\n",
                g_frozenEnergy, g_frozenDebt, pPlayer);
        }
        *(int*)((BYTE*)pPlayer + 0x36) = g_frozenEnergy;
        *(int*)((BYTE*)pPlayer + 0x4E) = g_frozenDebt;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[FREEZE] Could not write the energy field (exception).\n");
    }
}

// ==============================================================================
// Faster Plant Growth (Biodeck Trees)
// The engine grows a tree in FUN_0044cd10. About every 4 ticks it adds a small
// step to the growth value and clamps it to the maximum. The offsets differ by
// build: 1.00, 1.01 and 1.02 use growth 0x7E / max 0x7A; 1.01.1-b3 (both
// variants) uses growth 0x82 / max 0x7E. treeGrowthOffset in the profile
// carries the growth offset and the maximum is always 4 bytes below it.
// TREE_FIRST_GROW_RATE (DAT_007de5a0) is only registered by Tree.cpp and is not
// read in this path, so writing it does nothing. Instead we hook the tree update
// and make the growth step 10 times bigger.
// ==============================================================================
// The growth step is multiplied by g_plantGrowthMultiplier (1..10, Misc tab).

void* FindBuildFloatByName(const char* name)
{
    EnsureBuildVarsLoaded(false);
    for (size_t i = 0; i < g_buildVars.size(); i++) {
        if (g_buildVars[i].isFloat && g_buildVars[i].name == name) {
            return g_buildVars[i].pValueAddr;
        }
    }
    return nullptr;
}

// Every plant the game updates is kept here. The harvest button uses this list
// as a second source, so a plant is found even when the entity table walk
// misses it. The game calls the tree update for each planted tree.
static const int SEEN_PLANT_CAP = 2048;
// Tree object layout: growth float, then the maximum 4 bytes below it.
// 1.00/1.01/1.02: growth 0x7E, max 0x7A. 1.01.1-b3: growth 0x82, max 0x7E.
static int TreeGrowthOffset()
{
    return (g_offsets.treeGrowthOffset != 0) ? (int)g_offsets.treeGrowthOffset : 0x7E;
}
static int TreeMaxGrowthOffset()
{
    return TreeGrowthOffset() - 4;
}

static void* g_seenPlants[SEEN_PLANT_CAP]{};
static int g_seenPlantCount = 0;
static int g_seenPlantNext = 0;

static void RememberPlant(void* pTree)
{
    if (pTree == nullptr) return;
    g_seenPlants[g_seenPlantNext] = pTree;
    g_seenPlantNext = (g_seenPlantNext + 1) % SEEN_PLANT_CAP;
    if (g_seenPlantCount < SEEN_PLANT_CAP) g_seenPlantCount++;
}

void __fastcall HookedTreeUpdate(int* pTree)
{
    if (g_pOriginalTreeUpdate == nullptr) return;

    RememberPlant(pTree);

    int growthOff = TreeGrowthOffset();
    int maxOff = TreeMaxGrowthOffset();

    float before = 0.0f;
    bool boost = g_fastPlantGrowth && pTree != nullptr;
    if (boost) {
        __try {
            before = *(float*)((BYTE*)pTree + growthOff);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            boost = false;
        }
    }

    g_pOriginalTreeUpdate(pTree);

    if (!boost) return;

    __try {
        float after = *(float*)((BYTE*)pTree + growthOff);
        float maxGrowth = *(float*)((BYTE*)pTree + maxOff);
        float step = after - before;
        if (step > 0.0f) {
            float mult = (float)ClampInt(g_plantGrowthMultiplier, 1, 10);
            float grown = before + step * mult;
            if (maxGrowth > 0.0f && grown > maxGrowth) grown = maxGrowth;
            *(float*)((BYTE*)pTree + growthOff) = grown;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool InstallTreeGrowthHook()
{
    if (g_pOriginalTreeUpdate != nullptr) return true;

    if (g_offsets.treeUpdate == 0) {
        LogMsg("[PLANTS] No tree update address for this game version.\n");
        return false;
    }

    if (MH_Initialize() != MH_OK && MH_Initialize() != MH_ERROR_ALREADY_INITIALIZED) {
        LogMsg("[WARN] MinHook init failed for the plant hook.\n");
        return false;
    }

    void* pTarget = (void*)(g_baseAddress + g_offsets.treeUpdate);
    // Never hook the middle of a function: only accept a normal prologue.
    bool looksLikeFunction = false;
    __try {
        const BYTE* p = (const BYTE*)pTarget;
        looksLikeFunction = (p[0] == 0x55 && p[1] == 0x8B && p[2] == 0xEC) ||
            (p[0] == 0x6A && p[1] == 0xFF && p[2] == 0x68) ||
            (p[0] == 0x53 && p[1] == 0x8B);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        looksLikeFunction = false;
    }
    if (!looksLikeFunction) {
        LogMsg("[PLANTS] Target 0x%p is not a function start; hook skipped.\n", pTarget);
        return false;
    }
    if (MH_CreateHook(pTarget, reinterpret_cast<LPVOID>(&HookedTreeUpdate), reinterpret_cast<LPVOID*>(&g_pOriginalTreeUpdate)) == MH_OK &&
        MH_EnableHook(pTarget) == MH_OK) {
        LogMsg("[PLANTS] Hooked tree growth update at 0x%p\n", pTarget);
        return true;
    }

    LogMsg("[WARN] Failed to hook the tree growth update at 0x%p.\n", pTarget);
    g_pOriginalTreeUpdate = nullptr;
    return false;
}

void SetFastPlantGrowth(bool enable)
{
    if (enable && !InstallTreeGrowthHook()) {
        g_fastPlantGrowth = false;
        LogMsg("[PLANTS] Fast plant growth is not available for this game version.\n");
        return;
    }

    g_fastPlantGrowth = enable;
    LogMsg("[PLANTS] Fast plant growth = %s (x%d)\n", enable ? "ON" : "OFF",
        ClampInt(g_plantGrowthMultiplier, 1, 10));
}

// ==============================================================================
// Count live class-2 (crate) entities. Used to see if a harvest call really
// creates crates.
// ==============================================================================
static int CountLiveCrateEntities(DWORD tableVA)
{
    if (tableVA == 0) return 0;
    DWORD* entitySlots = (DWORD*)tableVA;
    int count = 0;
    __try {
        for (int slot = 1; slot < MAX_ENTITY_SLOTS; slot++) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)slot * 2];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue;
            if ((*(BYTE*)(pEnt + 0x3E) & 0x18) != 0) continue; // destroyed / departing
            if (GetEntityClassId(pEnt) == 2) count++;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return count;
}

// ==============================================================================
// Harvest All Biodeck Plants, spread over many frames
// This is the same two calls the game makes when a plant is harvested. The
// player right-click path and the growth-overflow path in FUN_0044cd10 both call
// FUN_0041c900(plant) to spawn the drop crates for the plant species, then call
// vtable +0x80(0) to reset the plant (startopia_part_02.txt ~line 15097).
//
// A whole-deck harvest in one frame made far too many crates at once and the
// game crashed. So the button now only builds a list of plants. The list is
// worked off one plant per 0.1 s by the game timer. Each plant is wrapped in
// its own exception handler, so one bad plant cannot stop the rest.
// ==============================================================================
static std::vector<void*> g_harvestPlantQueue;
static bool g_harvestRunActive = false;
static int  g_harvestCratesBefore = 0;
static int  g_harvestDone = 0;
static int  g_harvestFailed = 0;
static int  g_harvestNotHarvestable = 0;
static int  g_harvestLogged = 0;

// 1 plant = up to 2 drop crates. 1 plant per 0.1 s is about 20 crates per
// second, which the engine can handle.
static const int HARVEST_PLANTS_PER_TICK = 1;

void HarvestAllBiodeckTrees(void* pPlayer)
{
    if (!IsPlausibleUserPtr(pPlayer)) return;

    if (g_offsets.plantHarvest == 0) {
        LogMsg("[HARVEST] No harvest address for this game version.\n");
        return;
    }

    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) {
        LogMsg("[HARVEST] Entity table not found, nothing harvested.\n");
        return;
    }

    g_harvestPlantQueue.clear();
    g_harvestRunActive = false;
    g_harvestDone = 0;
    g_harvestFailed = 0;
    g_harvestNotHarvestable = 0;
    g_harvestLogged = 0;
    g_harvestCratesBefore = CountLiveCrateEntities(tableVA);

    // Make sure the tree update hook runs, so every plant the game updates is
    // remembered in g_seenPlants (second find path, used below).
    InstallTreeGrowthHook();

    DWORD* entitySlots = (DWORD*)tableVA;
    int queued = 0;
    int skipped = 0;
    int subTypeCounts[64]{};

    __try {
        for (int slot = 1; slot < MAX_ENTITY_SLOTS; slot++) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)slot * 2];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue; // stale table slot

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x10) != 0) continue; // Destroyed / free slot
            if ((stateFlags & 0x08) != 0) continue; // Departing

            if (GetEntityClassId(pEnt) != 4) continue;       // 4 = biodeck plant / tree
            if (*(signed char*)(pEnt + 0x3F) != 2) continue; // Biodeck (deck 2) only

            float maxGrowth = *(float*)(pEnt + TreeMaxGrowthOffset());
            if (!(maxGrowth > 0.0f) || maxGrowth > 100000.0f) { skipped++; continue; }

            // Do NOT filter by plant type. FUN_0041c900 reads the drop table
            // itself with the same getter, so the game decides which rows exist.
            // A type we do not know can still be valid for this build.
            // A type we cannot read is still a plant. The engine picks the drop
            // row itself, so never drop a plant because of its type number.
            int sub = GetEntitySubTypeId(pEnt, 4);
            if (sub >= 0 && sub < 64) subTypeCounts[sub]++;
            else g_harvestNotHarvestable++;

            g_harvestPlantQueue.push_back(pEnt);
            queued++;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[HARVEST] Scan stopped early (exception). %d plant(s) queued.\n", queued);
    }

    int queuedFromTable = queued;

    // Second find path: plants that the game itself updates. This does not use
    // the entity handle table, so a plant is found even when the walk misses it.
    __try {
        for (int i = 0; i < g_seenPlantCount; i++) {
            BYTE* pEnt = (BYTE*)g_seenPlants[i];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue;

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x18) != 0) continue; // destroyed or departing
            // No class check here: the game passed this pointer to the tree update,
            // so it is a plant even if the class getter cannot be read.
            if (*(signed char*)(pEnt + 0x3F) != 2) continue;

            float maxGrowth = *(float*)(pEnt + TreeMaxGrowthOffset());
            if (!(maxGrowth > 0.0f) || maxGrowth > 100000.0f) continue;

            int sub = GetEntitySubTypeId(pEnt, 4);
            if (sub < 0) continue;

            bool dup = false;
            for (size_t q = 0; q < g_harvestPlantQueue.size(); q++) {
                if (g_harvestPlantQueue[q] == (void*)pEnt) { dup = true; break; }
            }
            if (dup) continue;

            if (sub >= 0 && sub < 64) subTypeCounts[sub]++;
            else g_harvestNotHarvestable++;
            g_harvestPlantQueue.push_back((void*)pEnt);
            queued++;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}

    LogMsg("[HARVEST] Found %d plant(s) in the entity table and %d more in the plant update list (%d remembered).\n",
        queuedFromTable, queued - queuedFromTable, g_seenPlantCount);

    // Show which plant types the scan found. The next log then tells us
    // exactly which types this map uses.
    for (int t = 0; t < 64; t++) {
        if (subTypeCounts[t] > 0) {
            LogMsg("[HARVEST] type %d: %d plant(s)\n", t, subTypeCounts[t]);
        }
    }

    if (queued == 0) {
        LogMsg("[HARVEST] No harvestable biodeck plants. Not harvestable %d, skipped %d.\n",
            g_harvestNotHarvestable, skipped);
        return;
    }

    g_harvestRunActive = true;
    LogMsg("[HARVEST] Queued %d plant(s). Not harvestable %d, skipped %d. Live crates %d. One plant every 0.1 s.\n",
        queued, g_harvestNotHarvestable, skipped, g_harvestCratesBefore);
}

// Called from the 0.1 s game timer. Harvests one plant per slot of the queue.
void ProcessHarvestQueue()
{
    if (!g_harvestRunActive) return;

    DWORD tableVA = ResolveLiveEntityTableVA();
    void* pPlayer = *(void**)(g_baseAddress + g_offsets.playerPtr);
    if (tableVA == 0 || pPlayer == nullptr) {
        g_harvestPlantQueue.clear();
        g_harvestRunActive = false;
        LogMsg("[HARVEST] Stopped: no active map. Harvested %d plant(s).\n", g_harvestDone);
        return;
    }

    typedef void(__fastcall* tHarvestPlant)(void* plant);
    tHarvestPlant harvestPlant = (tHarvestPlant)(g_baseAddress + g_offsets.plantHarvest);

    int batch = 0;
    while (!g_harvestPlantQueue.empty() && batch < HARVEST_PLANTS_PER_TICK) {
        BYTE* pEnt = (BYTE*)g_harvestPlantQueue.back();
        g_harvestPlantQueue.pop_back();
        batch++;

        __try {
            // The plant may be gone since the scan. Check it again before use.
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue;
            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x18) != 0) continue; // destroyed or departing
            if (*(signed char*)(pEnt + 0x3F) != 2) continue;

            int sub = GetEntitySubTypeId(pEnt, 4);

            float maxGrowth = *(float*)(pEnt + TreeMaxGrowthOffset());
            if (!(maxGrowth > 0.0f) || maxGrowth > 100000.0f) continue;

            if (g_harvestLogged < 12) {
                g_harvestLogged++;
                // Yield table: 16 bytes per plant type, per build (GameOffsets.yieldTable):
                // { idA, idB, countA, countB }. The plant harvest function spawns countA crates
                // of idA and countB crates of idB. The display read is capped to 64 rows.
                const int species76 = *(int*)(pEnt + (TreeGrowthOffset() - 8));
                if (sub >= 0 && sub < 64 && g_offsets.yieldTable != 0) {
                    const int* y = (const int*)(g_baseAddress + g_offsets.yieldTable + (size_t)sub * 16);
                    LogMsg("[HARVEST] plant sub=%d species76=%d growth=%.2f max=%.2f deck=%d -> drop id %d x%d, id %d x%d\n",
                        sub, species76, *(float*)(pEnt + TreeGrowthOffset()), maxGrowth, (int)*(signed char*)(pEnt + 0x3F),
                        y[0], y[2], y[1], y[3]);
                }
                else {
                    LogMsg("[HARVEST] plant sub=%d species76=%d growth=%.2f max=%.2f deck=%d\n",
                        sub, species76, *(float*)(pEnt + TreeGrowthOffset()), maxGrowth, (int)*(signed char*)(pEnt + 0x3F));
                }
            }

            // For the first few plants, check whether a crate really appears.
            int cratesBefore = (g_harvestLogged <= 12) ? CountLiveCrateEntities(tableVA) : -1;

            harvestPlant(pEnt);

            // Engine order: drop the resources first, then reset the plant.
            void** vtable = *(void***)pEnt;
            ((void(__thiscall*)(void*, int))vtable[0x80 / 4])(pEnt, 0);

            if (cratesBefore >= 0) {
                int cratesNow = CountLiveCrateEntities(tableVA);
                if (cratesNow <= cratesBefore) {
                    LogMsg("[HARVEST] no crate from sub=%d (live crates %d)\n", sub, cratesNow);
                }
            }

            g_harvestDone++;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            g_harvestFailed++;
        }
    }

    if (g_harvestPlantQueue.empty()) {
        g_harvestRunActive = false;
        int cratesAfter = CountLiveCrateEntities(tableVA);
        LogMsg("[HARVEST] Done. Harvested %d plant(s), failed %d, not harvestable %d. Live crates %d -> %d.\n",
            g_harvestDone, g_harvestFailed, g_harvestNotHarvestable,
            g_harvestCratesBefore, cratesAfter);
    }
}

// ==============================================================================
// Remove All Damaged Goods Crates
// Damaged Goods is cargo id 17: the cargo table row "Damaged Goods Crate" is
// built with id 0x11 (startopia_part_01.txt ~line 17878). The crate keeps that
// id at crate + 0x77 (FUN_004061b0 and FUN_004063e0 both read it there).
// FUN_004063b0 is the engine's own "this crate is gone" path: it makes the puff
// effect on the crate tile with FUN_0040e030(0x13, deck, position, 0), then calls
// FUN_004b2570. FUN_004b2570 is the generic entity destroy (it calls the entity
// destructor and frees it, startopia_part_03.txt ~line 27728). The engine uses
// FUN_004063b0 on crates at startopia_part_04.txt ~line 27778.
// The scan walks the whole entity table, so every deck and segment is covered,
// and the owner handle is never checked.
// ==============================================================================
static std::vector<void*> g_crateRemovalQueue;
static bool g_crateRemovalActive = false;
static int  g_crateRemovalDone = 0;
static int  g_crateRemovalFailed = 0;

static const int CRATES_REMOVED_PER_TICK = 1;

static int ReadCrateCargoId(BYTE* pEnt)
{
    DWORD idOff = (g_offsets.crateIdOffset != 0) ? g_offsets.crateIdOffset : 0x77;
    int cargoId = *(int*)(pEnt + idOff);
    if (cargoId >= 1 && cargoId <= 17) return cargoId;
    return GetEntitySubTypeId(pEnt, 2);
}

void RemoveAllDamagedGoodsCrates(void* pPlayer)
{
    (void)pPlayer;

    if (g_offsets.crateDestroy == 0) {
        LogMsg("[DAMAGED] No crate destroy address for this game version.\n");
        return;
    }

    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) {
        LogMsg("[DAMAGED] Entity table not found, nothing removed.\n");
        return;
    }

    g_crateRemovalQueue.clear();
    g_crateRemovalActive = false;
    g_crateRemovalDone = 0;
    g_crateRemovalFailed = 0;

    DWORD* entitySlots = (DWORD*)tableVA;
    int queued = 0;

    __try {
        for (int slot = 1; slot < MAX_ENTITY_SLOTS; slot++) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)slot * 2];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x100)) continue; // stale table slot

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x18) != 0) continue; // destroyed or departing

            if (GetEntityClassId(pEnt) != 2) continue; // 2 = crate / portable
            if (ReadCrateCargoId(pEnt) != 17) continue; // 17 = Damaged Goods

            g_crateRemovalQueue.push_back(pEnt);
            queued++;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[DAMAGED] Scan stopped early (exception). %d crate(s) queued.\n", queued);
    }

    if (queued == 0) {
        LogMsg("[DAMAGED] No damaged goods crates on the station.\n");
        return;
    }

    g_crateRemovalActive = true;
    LogMsg("[DAMAGED] Queued %d damaged goods crate(s). One crate every 0.1 s.\n", queued);
}

// Called from the 0.1 s game timer. Removes one crate per tick, so a big pile
// of damaged goods does not stun the game.
void ProcessCrateRemovalQueue()
{
    if (!g_crateRemovalActive) return;

    void* pPlayer = *(void**)(g_baseAddress + g_offsets.playerPtr);
    if (pPlayer == nullptr) {
        g_crateRemovalQueue.clear();
        g_crateRemovalActive = false;
        LogMsg("[DAMAGED] Stopped: no active map. Removed %d crate(s).\n", g_crateRemovalDone);
        return;
    }

    typedef void(__fastcall* tDestroyCrate)(void* crate);
    tDestroyCrate destroyCrate = (tDestroyCrate)(g_baseAddress + g_offsets.crateDestroy);

    int batch = 0;
    while (!g_crateRemovalQueue.empty() && batch < CRATES_REMOVED_PER_TICK) {
        BYTE* pEnt = (BYTE*)g_crateRemovalQueue.back();
        g_crateRemovalQueue.pop_back();
        batch++;

        __try {
            // The crate may be gone since the scan. Check it again before use.
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x100)) continue;

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x18) != 0) continue;

            if (GetEntityClassId(pEnt) != 2) continue;
            if (ReadCrateCargoId(pEnt) != 17) continue;

            destroyCrate(pEnt);
            g_crateRemovalDone++;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            g_crateRemovalFailed++;
        }
    }

    if (g_crateRemovalQueue.empty()) {
        g_crateRemovalActive = false;
        LogMsg("[DAMAGED] Done. Removed %d crate(s), failed %d.\n",
            g_crateRemovalDone, g_crateRemovalFailed);
    }
}

// ==============================================================================
// Peep Mood Writer (game main thread only)
// ==============================================================================
// The nine mood floats live at `peep + 0x186` (FUN_004bcfa0 / FUN_004bde10).
// The engine clamps every attribute to 0..10000.
static void WritePeepMoods(BYTE* pEnt, const int values[PEEP_MOOD_COUNT])
{
    float* moods = (float*)(pEnt + PEEP_MOOD_OFFSET);
    for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
        int v = values[i];
        if (v < 0) v = 0;
        if (v > PEEP_MOOD_MAX) v = PEEP_MOOD_MAX;
        moods[i] = (float)v;
    }
}

static bool MoodValuesMatch(BYTE* pEnt, const int clamped[PEEP_MOOD_COUNT])
{
    const float* cur = (const float*)(pEnt + PEEP_MOOD_OFFSET);
    for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
        float d = cur[i] - (float)clamped[i];
        if (d > 1.0f || d < -1.0f) return false;
    }
    return true;
}

// targetKind: 0 = all residents, 1 = all visitors, 2 = the single Peep at targetPeep.
// onlyIfChanged: skip Peeps whose nine values are already right. This cuts the
// number of writes a lot, so the game's own mood code is touched less often.
static int ExecuteSetMoods(int targetKind, DWORD targetPeep, const int values[PEEP_MOOD_COUNT], bool onlyIfChanged)
{
    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) return 0;

    DWORD* entitySlots = (DWORD*)tableVA;
    int applied = 0;

    __try {
        for (int slot = 1; slot < MAX_ENTITY_SLOTS; slot++) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)slot * 2];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue;

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x10) != 0) continue; // destroyed
            if ((stateFlags & 0x08) != 0) continue; // departing
            if (GetEntityClassId(pEnt) != 1) continue; // Peeps and droids
            if (IsScutterSpecies(GetEntitySubTypeId(pEnt, 1))) continue; // skip Scutters

            signed char deck = *(signed char*)(pEnt + 0x3F);
            if (deck < 0 || deck > 2) continue;

            if (targetKind == 2) {
                if ((DWORD)pEnt != targetPeep) continue;
            }
            else {
                bool hired = IsPeepHired(pEnt);
                if (targetKind == 0 && !hired) continue;
                if (targetKind == 1 && hired) continue;
            }

            int clamped[PEEP_MOOD_COUNT];
            for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
                int v = values[i];
                if (v < 0) v = 0;
                if (v > PEEP_MOOD_MAX) v = PEEP_MOOD_MAX;
                clamped[i] = v;
            }

            if (onlyIfChanged && MoodValuesMatch(pEnt, clamped)) {
                if (targetKind == 2) break;
                continue;
            }

            WritePeepMoods(pEnt, clamped);
            applied++;
            if (targetKind == 2) break;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[MOODS] Exception while writing moods after %d Peep(s).\n", applied);
    }

    return applied;
}

static int ExecuteReadMoods(int targetKind, DWORD targetPeep, int outValues[PEEP_MOOD_COUNT])
{
    DWORD tableVA = ResolveLiveEntityTableVA();
    if (tableVA == 0) return 0;

    DWORD* entitySlots = (DWORD*)tableVA;
    int found = 0;

    __try {
        for (int slot = 1; slot < MAX_ENTITY_SLOTS; slot++) {
            BYTE* pEnt = (BYTE*)entitySlots[(size_t)slot * 2];
            if (!IsPlausibleUserPtr(pEnt)) continue;
            if (!IsReadableMemory(pEnt, 0x200)) continue;

            BYTE stateFlags = *(BYTE*)(pEnt + 0x3E);
            if ((stateFlags & 0x10) != 0) continue;
            if ((stateFlags & 0x08) != 0) continue;
            if (GetEntityClassId(pEnt) != 1) continue;
            if (IsScutterSpecies(GetEntitySubTypeId(pEnt, 1))) continue; // skip Scutters

            signed char deck = *(signed char*)(pEnt + 0x3F);
            if (deck < 0 || deck > 2) continue;

            if (targetKind == 2) {
                if ((DWORD)pEnt != targetPeep) continue;
            }
            else {
                bool hired = IsPeepHired(pEnt);
                if (targetKind == 0 && !hired) continue;
                if (targetKind == 1 && hired) continue;
            }

            const float* moods = (const float*)(pEnt + PEEP_MOOD_OFFSET);
            for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
                int v = (int)(moods[i] + 0.5f);
                if (v < 0) v = 0;
                if (v > PEEP_MOOD_MAX) v = PEEP_MOOD_MAX;
                outValues[i] = v;
            }
            found = 1;
            break;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogMsg("[MOODS] Exception while reading moods.\n");
    }

    return found;
}

// ==============================================================================
// Command Queue Execution on Game Main Thread
// ==============================================================================
void ProcessCommandQueueOnMainThread()
{
    if (g_pendingMiscApply) {
        g_pendingMiscApply = false;
        // A saved plant growth setting needs the game code, so hook it here and not at load.
        if (g_fastPlantGrowth) SetFastPlantGrowth(true);
    }

    ApplyZeroSegmentCost();
    ApplyCrateRotFreeze();
    ApplyEnergyFreeze();

    void* pPlayer = *(void**)(g_baseAddress + g_offsets.playerPtr);
    if (pPlayer == nullptr) {
        std::lock_guard<std::mutex> lock(g_cmdMutex);
        if (!g_cmdQueue.empty()) {
            LogMsg("[WARN] Load into a mission or sandbox map before executing commands!\n");
            while (!g_cmdQueue.empty()) g_cmdQueue.pop();
        }
        return;
    }

    if (g_forceCensusRefresh || g_lastCensusTickMs == 0) {
        RefreshLiveEntityCounts(pPlayer);
    }

    // Harvest runs a few plants per timer tick, not the whole deck at once.
    ProcessHarvestQueue();

    // Damaged goods removal works off one crate per timer tick.
    ProcessCrateRemovalQueue();

    // "Keep applied": rewrite the chosen moods at a slow pace, because the
    // game's own mood simulation changes them all the time. The pass itself is
    // timed: if it blocks the game thread for too long, the keep stops itself.
    if (g_moodLockEnabled && GetTickCount() - g_moodLockTickMs >= g_moodLockIntervalMs) {
        DWORD lockStart = GetTickCount();
        g_moodLockTickMs = lockStart;
        int changed = ExecuteSetMoods(g_moodLockTarget, g_moodLockPeep, g_moodLockValues, true);
        DWORD lockMs = GetTickCount() - lockStart;

        static unsigned int s_moodLockPass = 0;
        s_moodLockPass++;
        if (s_moodLockPass <= 2 || (s_moodLockPass % 20) == 0 || lockMs > 100) {
            LogMsg("[MOODS] Keep pass %u: %d Peep(s) updated in %u ms (rate %u ms)\n",
                s_moodLockPass, changed, lockMs, g_moodLockIntervalMs);
        }

        if (lockMs > 250) {
            g_moodLockEnabled = false;
            LogMsg("[MOODS] Keep stopped: one pass took %u ms. That is too slow, so the keep turned itself off. Tick it again to restart.\n",
                lockMs);
        }
    }

    ModCommand cmd{};
    bool hasCmd = false;
    bool queueEmptied = false;
    {
        std::lock_guard<std::mutex> lock(g_cmdMutex);
        if (!g_cmdQueue.empty()) {
            cmd = g_cmdQueue.front();
            g_cmdQueue.pop();
            hasCmd = true;
            queueEmptied = g_cmdQueue.empty();
        }
    }

    if (hasCmd) {
        switch (cmd.type) {
        case CMD_ADD_ENERGY:
            ExecuteAddEnergy(pPlayer, cmd.amount);
            break;
        case CMD_UNLOCK_ALL_TECH:
            ExecuteUnlockAllTech(pPlayer);
            break;
        case CMD_SPAWN_PEEP:
            ExecuteSpawnPeep(cmd, pPlayer);
            if (queueEmptied) RefreshLiveEntityCounts(pPlayer);
            break;
        case CMD_SPAWN_CRATE:
            ExecuteSpawnCrate(pPlayer, cmd.id, cmd.extraData, cmd.localX, cmd.localZ, cmd.deck, cmd.batchSlotIndex);
            if (queueEmptied) RefreshLiveEntityCounts(pPlayer);
            break;
        case CMD_HARVEST_ALL_TREES:
            HarvestAllBiodeckTrees(pPlayer);
            break;
        case CMD_REMOVE_DAMAGED_CRATES:
            RemoveAllDamagedGoodsCrates(pPlayer);
            break;
        case CMD_SET_MOODS: {
            int applied = ExecuteSetMoods((int)cmd.id, (DWORD)cmd.extraData, cmd.moodValues, false);
            LogMsg("[MOODS] Applied to %d Peep(s) (target=%d mind=%d body=%d soul=%d love=%d nour=%d sleep=%d fun=%d toilet=%d drunk=%d)\n",
                applied, (int)cmd.id,
                cmd.moodValues[0], cmd.moodValues[1], cmd.moodValues[2], cmd.moodValues[3], cmd.moodValues[4],
                cmd.moodValues[5], cmd.moodValues[6], cmd.moodValues[7], cmd.moodValues[8]);
            break;
        }
        case CMD_READ_MOODS: {
            int vals[PEEP_MOOD_COUNT]{};
            if (ExecuteReadMoods((int)cmd.id, (DWORD)cmd.extraData, vals)) {
                for (int i = 0; i < PEEP_MOOD_COUNT; i++) g_moodReadValues[i] = vals[i];
                g_moodReadReady = true;
                LogMsg("[MOODS] Read mind=%d body=%d soul=%d love=%d nour=%d sleep=%d fun=%d toilet=%d drunk=%d\n",
                    vals[0], vals[1], vals[2], vals[3], vals[4], vals[5], vals[6], vals[7], vals[8]);
            }
            else {
                LogMsg("[MOODS] No Peep found to read. Load a map and click Refresh Peep list.\n");
            }
            break;
        }
        case CMD_REFRESH_CENSUS:
            RefreshLiveEntityCounts(pPlayer);
            {
                int resCountField = 0;
                memcpy(&resCountField, (BYTE*)pPlayer + 0x1B851, sizeof(int));
                LogMsg("[CENSUS-REFRESH] Res=%d Vis=%d | pPlayer+0x1B851=%d | EnginePeepCount=%d\n",
                    g_totalLiveResidents, g_totalLiveVisitors, resCountField,
                    *(int*)((BYTE*)pPlayer + 0x15CE));
            }
            break;
        }
    }
}

HWND FindStartopiaMainWindow()
{
    DWORD currentPid = GetCurrentProcessId();
    HWND hwnd = nullptr;
    // The game main window uses the class name "Startopia". Prefer it so a
    // helper/debug window of the same process is never subclassed by mistake.
    while ((hwnd = FindWindowExA(nullptr, hwnd, "Startopia", nullptr)) != nullptr) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == currentPid && hwnd != g_menuHwnd && IsWindowVisible(hwnd)) {
            return hwnd;
        }
    }
    hwnd = nullptr;
    while ((hwnd = FindWindowExA(nullptr, hwnd, nullptr, nullptr)) != nullptr) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == currentPid && hwnd != g_menuHwnd && IsWindowVisible(hwnd)) {
            char cls[128]{};
            GetClassNameA(hwnd, cls, sizeof(cls));
            if (strcmp(cls, "ConsoleWindowClass") != 0 &&
                strcmp(cls, "StartopiaStandaloneCheatMenu") != 0 &&
                strcmp(cls, "StartopiaImGuiCheeseburgerMenu") != 0) {
                return hwnd;
            }
        }
    }
    return nullptr;
}

int ClampInt(int val, int minVal, int maxVal)
{
    if (val < minVal) return minVal;
    if (val > maxVal) return maxVal;
    return val;
}

// ==============================================================================
// Classic Win32 GDI Menu Controls (Used when UseImGUI=false)
// ==============================================================================
enum MenuControlIDs {
    IDC_CHK_ALWAYS_ON_TOP = 99,
    IDC_MAIN_TAB = 100,

    IDC_BTN_NRG_ADD_50K = 1001,
    IDC_BTN_NRG_ADD_500K,
    IDC_BTN_NRG_SUB_50K,
    IDC_EDIT_NRG_CUSTOM,
    IDC_BTN_NRG_APPLY_CUSTOM,
    IDC_LBL_NRG_1,
    IDC_LBL_NRG_2,
    IDC_CHK_NRG_FREEZE,

    IDC_LBL_PEEP_TYPE = 2001,
    IDC_COMBO_PEEP_TYPE,
    IDC_LBL_PEEP_DECK,
    IDC_COMBO_PEEP_DECK,
    IDC_LBL_PEEP_X,
    IDC_EDIT_PEEP_X,
    IDC_LBL_PEEP_Y,
    IDC_EDIT_PEEP_Y,
    IDC_LBL_PEEP_QTY,
    IDC_EDIT_PEEP_QTY,
    IDC_CHK_PEEP_RESIDENT,
    IDC_LBL_PEEP_SKILL,
    IDC_EDIT_PEEP_SKILL,
    IDC_LBL_PEEP_DEDICATION,
    IDC_EDIT_PEEP_DEDICATION,
    IDC_LBL_PEEP_LOYALTY,
    IDC_EDIT_PEEP_LOYALTY,
    IDC_BTN_PEEP_SPAWN,
    IDC_LBL_PEEP_COUNTS,
    IDC_BTN_PEEP_REFRESH_COUNTS,
    IDC_CHK_PEEP_MAINTAIN,
    IDC_EDIT_PEEP_TARGET,
    IDC_BTN_PEEP_STEP_MINUS10,
    IDC_BTN_PEEP_STEP_MINUS1,
    IDC_BTN_PEEP_STEP_PLUS1,
    IDC_BTN_PEEP_STEP_PLUS10,
    IDC_BTN_PEEP_CLEAR_MAINTAIN,
    IDC_LBL_PEEP_MAINTAIN_DISCLAIMER,

    IDC_LBL_CRATE_TYPE = 3001,
    IDC_COMBO_CRATE_TYPE,
    IDC_LBL_CRATE_SUBTYPE,
    IDC_COMBO_CRATE_SUBTYPE,
    IDC_LBL_CRATE_DECK,
    IDC_COMBO_CRATE_DECK,
    IDC_LBL_CRATE_X,
    IDC_EDIT_CRATE_X,
    IDC_LBL_CRATE_Y,
    IDC_EDIT_CRATE_Y,
    IDC_LBL_CRATE_QTY,
    IDC_EDIT_CRATE_QTY,
    IDC_BTN_CRATE_SPAWN,
    IDC_BTN_CRATE_SPAWN_ALL_STD,
    IDC_LBL_CRATE_COUNTS,
    IDC_BTN_CRATE_REFRESH_COUNTS,
    IDC_CHK_CRATE_MAINTAIN,
    IDC_EDIT_CRATE_TARGET,
    IDC_BTN_CRATE_STEP_MINUS10,
    IDC_BTN_CRATE_STEP_MINUS1,
    IDC_BTN_CRATE_STEP_PLUS1,
    IDC_BTN_CRATE_STEP_PLUS10,
    IDC_BTN_CRATE_CLEAR_MAINTAIN,
    IDC_LBL_CRATE_MAINTAIN_DISCLAIMER,
    IDC_BTN_CRATE_REMOVE_DAMAGED,
    IDC_LBL_CRATE_REMOVE_DAMAGED_NOTE,

    IDC_COMBO_BUILD_CAT = 4001,
    IDC_EDIT_BUILD_SEARCH,
    IDC_COMBO_BUILD_VAR,
    IDC_SLIDER_BUILD_VAL,
    IDC_EDIT_BUILD_VAL,
    IDC_BTN_BUILD_APPLY,
    IDC_BTN_BUILD_RESET,
    IDC_LBL_BUILD_INFO,
    IDC_LBL_BUILD_WARNING,

    IDC_BTN_MISC_UNLOCK_ALL_TECH = 5001,
    IDC_LBL_MISC_TECH_NOTE,
    IDC_CHK_MISC_FREE_SEGMENTS,
    IDC_LBL_MISC_SEG_NOTE,
    IDC_CHK_MISC_FAST_PLANTS,
    IDC_LBL_MISC_PLANT_NOTE,
    IDC_BTN_MISC_HARVEST_ALL,
    IDC_LBL_MISC_HARVEST_NOTE,
    IDC_CHK_MISC_CRATE_ROT,
    IDC_LBL_MISC_ROT_NOTE,
    IDC_BTN_MISC_SAVE_INI,

    IDC_LBL_MOOD_INTRO = 7001,
    IDC_EDIT_MOOD_BASE = 7002,     // + 0..8 -> 7002..7010
    IDC_LBL_MOOD_BASE = 7020,      // + 0..8 -> 7020..7028
    IDC_BTN_MOOD_ALL_FULL = 7030,
    IDC_BTN_MOOD_ALL_EMPTY,
    IDC_BTN_MOOD_SOBER,
    IDC_LBL_MOOD_TARGET,
    IDC_COMBO_MOOD_TARGET,
    IDC_BTN_MOOD_REFRESH_PEEPS,
    IDC_COMBO_MOOD_PEEP,
    IDC_BTN_MOOD_APPLY,
    IDC_BTN_MOOD_READ,
    IDC_CHK_MOOD_KEEP,
    IDC_COMBO_MOOD_RATE,
    IDC_LBL_MOOD_NOTE,

    IDC_LBL_HELP_TEXT = 6001
};

// Classic menu timer: picks up the values that the game thread read for the Moods tab.
static const UINT_PTR CLASSIC_MOOD_TIMER_ID = 1;

static BOOL CALLBACK SetChildFontProc(HWND hChild, LPARAM lParam)
{
    SendMessageA(hChild, WM_SETFONT, static_cast<WPARAM>(lParam), TRUE);
    return TRUE;
}

void SetChildFont(HWND hParent)
{
    EnumChildWindows(hParent, SetChildFontProc, reinterpret_cast<LPARAM>(g_uiFont));
}

void UpdateClassicCountLabels()
{
    if (!g_menuHwnd) return;

    char buf[256]{};
    int pIdx = (int)SendMessageA(GetDlgItem(g_menuHwnd, IDC_COMBO_PEEP_TYPE), CB_GETCURSEL, 0, 0);
    unsigned int pId = (pIdx >= 0 && pIdx < PEEP_CATALOG_COUNT) ? g_peepCatalog[pIdx].id : 5;
    sprintf_s(buf,
        "Selected Species: %d Residents | %d Visitors\n"
        "Station-Wide Total: %d Residents | %d Visitors (Auto-refreshes every 15s)",
        g_livePeepResidentCounts[pId], g_livePeepVisitorCounts[pId],
        g_totalLiveResidents, g_totalLiveVisitors);
    SetWindowTextA(GetDlgItem(g_menuHwnd, IDC_LBL_PEEP_COUNTS), buf);

    int cIdx = (int)SendMessageA(GetDlgItem(g_menuHwnd, IDC_COMBO_CRATE_TYPE), CB_GETCURSEL, 0, 0);
    const auto& cEntry = (cIdx >= 0 && cIdx < CRATE_CATALOG_COUNT) ? g_crateCatalog[cIdx] : g_crateCatalog[5];
    HWND hComboSub = GetDlgItem(g_menuHwnd, IDC_COMBO_CRATE_SUBTYPE);
    int subIdx = (int)SendMessageA(hComboSub, CB_GETCURSEL, 0, 0);
    unsigned int subId = (subIdx >= 0) ? (unsigned int)SendMessageA(hComboSub, CB_GETITEMDATA, subIdx, 0) : 0;

    if (cEntry.id == 15 && subId >= 1 && subId < 45) {
        sprintf_s(buf,
            "Hardplan Crates: %d (Sub-Type: %d) | Total Crates: %d [%s]",
            g_liveCrateCounts[cEntry.id], g_liveHardplanSubCounts[subId], g_totalLiveCrates,
            "Deck Spawn");
    }
    else if (cEntry.id == 5 && subId >= 1 && subId < 165) {
        sprintf_s(buf,
            "Tech Crates: %d (Sub-Type: %d) | Total Crates: %d [%s]",
            g_liveCrateCounts[cEntry.id], g_liveTechSubCounts[subId], g_totalLiveCrates,
            "Deck Spawn");
    }
    else {
        sprintf_s(buf,
            "Selected Crate: %d | Station Total: %d [%s]\n"
            "(Auto-refreshes every 15s)",
            g_liveCrateCounts[cEntry.id], g_totalLiveCrates,
            "Deck Spawn");
    }
    SetWindowTextA(GetDlgItem(g_menuHwnd, IDC_LBL_CRATE_COUNTS), buf);
}

static std::vector<size_t> g_classicFilteredBuildIndices;

void SyncClassicBuildVarValueUI(HWND hwnd)
{
    int sel = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_BUILD_VAR), CB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= (int)g_classicFilteredBuildIndices.size()) {
        SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_BUILD_VAL), "");
        SetWindowTextA(GetDlgItem(hwnd, IDC_LBL_BUILD_INFO), "Load into a map to inspect Build Changers.");
        return;
    }

    const auto& v = g_buildVars[g_classicFilteredBuildIndices[sel]];
    HWND hSlider = GetDlgItem(hwnd, IDC_SLIDER_BUILD_VAL);
    char valBuf[64]{}, infoBuf[160]{};

    if (!v.isFloat) {
        int cur = *(int*)v.pValueAddr;
        sprintf_s(valBuf, "%d", cur);
        sprintf_s(infoBuf, "Type: SLONG (int) | Default: %d | Range: %d .. %d", v.defaultInt, v.minInt, v.maxInt);
        SendMessageA(hSlider, TBM_SETRANGEMIN, FALSE, 0);
        SendMessageA(hSlider, TBM_SETRANGEMAX, TRUE, 1000);
        int span = (v.maxInt > v.minInt) ? (v.maxInt - v.minInt) : 1;
        int pos = ClampInt((int)(((long long)(cur - v.minInt) * 1000LL) / span), 0, 1000);
        SendMessageA(hSlider, TBM_SETPOS, TRUE, pos);
    }
    else {
        float cur = *(float*)v.pValueAddr;
        sprintf_s(valBuf, "%.4f", cur);
        sprintf_s(infoBuf, "Type: FLOAT | Default: %.4f | Range: %.3f .. %.3f", v.defaultFloat, v.minFloat, v.maxFloat);
        SendMessageA(hSlider, TBM_SETRANGEMIN, FALSE, 0);
        SendMessageA(hSlider, TBM_SETRANGEMAX, TRUE, 1000);
        float span = (v.maxFloat > v.minFloat) ? (v.maxFloat - v.minFloat) : 1.0f;
        int pos = ClampInt((int)(((cur - v.minFloat) / span) * 1000.0f), 0, 1000);
        SendMessageA(hSlider, TBM_SETPOS, TRUE, pos);
    }

    SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_BUILD_VAL), valBuf);
    SetWindowTextA(GetDlgItem(hwnd, IDC_LBL_BUILD_INFO), infoBuf);
}

void RebuildClassicBuildVarList(HWND hwnd, bool forceRescan = false)
{
    EnsureBuildVarsLoaded(forceRescan);
    int catIdx = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_BUILD_CAT), CB_GETCURSEL, 0, 0);
    if (catIdx < 0) catIdx = 0;

    char searchBuf[64]{};
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_BUILD_SEARCH), searchBuf, sizeof(searchBuf));

    HWND hComboVar = GetDlgItem(hwnd, IDC_COMBO_BUILD_VAR);
    SendMessageA(hComboVar, CB_RESETCONTENT, 0, 0);
    g_classicFilteredBuildIndices.clear();

    for (size_t i = 0; i < g_buildVars.size(); i++) {
        if (MatchesBuildFilter(g_buildVars[i], catIdx, searchBuf)) {
            g_classicFilteredBuildIndices.push_back(i);
            SendMessageA(hComboVar, CB_ADDSTRING, 0, (LPARAM)g_buildVars[i].name.c_str());
        }
    }

    if (!g_classicFilteredBuildIndices.empty()) {
        SendMessageA(hComboVar, CB_SETCURSEL, 0, 0);
    }
    SyncClassicBuildVarValueUI(hwnd);
}

void UpdateClassicMoodPeepList(HWND hwnd);

void SwitchMenuTab(int tabIndex)
{
    auto ShowRange = [&](int firstId, int lastId, bool show) {
        for (int id = firstId; id <= lastId; id++) {
            HWND hCtrl = GetDlgItem(g_menuHwnd, id);
            if (hCtrl) {
                ShowWindow(hCtrl, show ? SW_SHOW : SW_HIDE);
                if (show) {
                    SetWindowPos(hCtrl, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
                }
            }
        }
        };

    // 0 Energy | 1 Peeps | 2 Crates | 3 Moods | 4 Build Changers | 5 Misc | 6 Help/About
    ShowRange(1001, 1020, tabIndex == 0);
    ShowRange(2001, 2040, tabIndex == 1);
    ShowRange(3001, 3040, tabIndex == 2);
    ShowRange(7001, 7050, tabIndex == 3);
    ShowRange(4001, 4020, tabIndex == 4);
    ShowRange(5001, 5020, tabIndex == 5);
    ShowRange(6001, 6020, tabIndex == 6);

    if ((tabIndex == 1 || tabIndex == 2) && g_menuHwnd != nullptr) {
        UpdateClassicCountLabels();
    }
    if (tabIndex == 3 && g_menuHwnd != nullptr) {
        UpdateClassicMoodPeepList(g_menuHwnd);
    }
    if (tabIndex == 4 && g_menuHwnd != nullptr) {
        RebuildClassicBuildVarList(g_menuHwnd, true);
    }
}

void SyncPeepControlsForSelection()
{
    int idx = (int)SendMessageA(GetDlgItem(g_menuHwnd, IDC_COMBO_PEEP_TYPE), CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= PEEP_CATALOG_COUNT) return;

    const auto& entry = g_peepCatalog[idx];
    HWND hChkResident = GetDlgItem(g_menuHwnd, IDC_CHK_PEEP_RESIDENT);

    if (entry.canBeResident) {
        EnableWindow(hChkResident, TRUE);
    }
    else {
        SendMessageA(hChkResident, BM_SETCHECK, BST_UNCHECKED, 0);
        EnableWindow(hChkResident, FALSE);
    }

    bool enabled = false;
    int target = 0;
    {
        std::lock_guard<std::mutex> lock(g_maintainMutex);
        enabled = g_peepMaintainRules[entry.id].enabled;
        target = g_peepMaintainRules[entry.id].targetCount;
    }
    SendMessageA(GetDlgItem(g_menuHwnd, IDC_CHK_PEEP_MAINTAIN), BM_SETCHECK, enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    char tBuf[16]{};
    sprintf_s(tBuf, "%d", target);
    SetWindowTextA(GetDlgItem(g_menuHwnd, IDC_EDIT_PEEP_TARGET), tBuf);

    UpdateClassicCountLabels();
}

void SyncCrateControlsForSelection()
{
    int idx = (int)SendMessageA(GetDlgItem(g_menuHwnd, IDC_COMBO_CRATE_TYPE), CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= CRATE_CATALOG_COUNT) return;

    const auto& entry = g_crateCatalog[idx];
    HWND hComboSub = GetDlgItem(g_menuHwnd, IDC_COMBO_CRATE_SUBTYPE);
    SendMessageA(hComboSub, CB_RESETCONTENT, 0, 0);

    if (entry.subTypeMode == 0) {
        SendMessageA(hComboSub, CB_ADDSTRING, 0, (LPARAM)"N/A - Standard Crate (Extra = 0)");
        SendMessageA(hComboSub, CB_SETITEMDATA, 0, 0);
        SendMessageA(hComboSub, CB_SETCURSEL, 0, 0);
        EnableWindow(hComboSub, FALSE);
    }
    else if (entry.subTypeMode == 1) {
        for (int i = 0; i < TECH_THEORY_COUNT; i++) {
            int itemIdx = (int)SendMessageA(hComboSub, CB_ADDSTRING, 0, (LPARAM)g_techTheoryCatalog[i].label);
            SendMessageA(hComboSub, CB_SETITEMDATA, itemIdx, (LPARAM)g_techTheoryCatalog[i].id);
        }
        SendMessageA(hComboSub, CB_SETCURSEL, 0, 0);
        EnableWindow(hComboSub, TRUE);
    }
    else if (entry.subTypeMode == 2) {
        for (int i = 0; i < PEEP_CATALOG_COUNT; i++) {
            int itemIdx = (int)SendMessageA(hComboSub, CB_ADDSTRING, 0, (LPARAM)g_peepCatalog[i].label);
            SendMessageA(hComboSub, CB_SETITEMDATA, itemIdx, (LPARAM)g_peepCatalog[i].id);
        }
        SendMessageA(hComboSub, CB_SETCURSEL, 0, 0);
        EnableWindow(hComboSub, TRUE);
    }
    else if (entry.subTypeMode == 3) {
        for (int i = 0; i < ROOM_PLAN_COUNT; i++) {
            int itemIdx = (int)SendMessageA(hComboSub, CB_ADDSTRING, 0, (LPARAM)g_roomPlanCatalog[i].label);
            SendMessageA(hComboSub, CB_SETITEMDATA, itemIdx, (LPARAM)g_roomPlanCatalog[i].id);
        }
        SendMessageA(hComboSub, CB_SETCURSEL, 0, 0);
        EnableWindow(hComboSub, TRUE);
    }
    else if (entry.subTypeMode == 4) {
        for (int i = 0; i < FURN_PLAN_COUNT; i++) {
            int itemIdx = (int)SendMessageA(hComboSub, CB_ADDSTRING, 0, (LPARAM)g_furniturePlanCatalog[i].label);
            SendMessageA(hComboSub, CB_SETITEMDATA, itemIdx, (LPARAM)g_furniturePlanCatalog[i].id);
        }
        SendMessageA(hComboSub, CB_SETCURSEL, 0, 0);
        EnableWindow(hComboSub, TRUE);
    }

    bool canMaintain = (entry.subTypeMode == 0);
    HWND hChkM = GetDlgItem(g_menuHwnd, IDC_CHK_CRATE_MAINTAIN);
    EnableWindow(hChkM, canMaintain);
    EnableWindow(GetDlgItem(g_menuHwnd, IDC_BTN_CRATE_STEP_MINUS10), canMaintain);
    EnableWindow(GetDlgItem(g_menuHwnd, IDC_BTN_CRATE_STEP_MINUS1), canMaintain);
    EnableWindow(GetDlgItem(g_menuHwnd, IDC_BTN_CRATE_STEP_PLUS1), canMaintain);
    EnableWindow(GetDlgItem(g_menuHwnd, IDC_BTN_CRATE_STEP_PLUS10), canMaintain);

    bool enabled = false;
    int target = 0;
    if (canMaintain) {
        std::lock_guard<std::mutex> lock(g_maintainMutex);
        enabled = g_crateMaintainRules[entry.id].enabled;
        target = g_crateMaintainRules[entry.id].targetCount;
    }
    SendMessageA(hChkM, BM_SETCHECK, enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    char tBuf[16]{};
    sprintf_s(tBuf, "%d", target);
    SetWindowTextA(GetDlgItem(g_menuHwnd, IDC_EDIT_CRATE_TARGET), tBuf);

    UpdateClassicCountLabels();
}

void ApplyClassicPeepMaintainStep(HWND hwnd, int delta, bool forceEnableState, bool explicitEnabled)
{
    int idx = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_PEEP_TYPE), CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= PEEP_CATALOG_COUNT) return;
    const auto& entry = g_peepCatalog[idx];

    int deck = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_PEEP_DECK), CB_GETCURSEL, 0, 0);
    char bufX[16]{}, bufY[16]{}, bufSkill[16]{}, bufDed[16]{}, bufLoy[16]{};
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_X), bufX, sizeof(bufX));
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_Y), bufY, sizeof(bufY));
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_SKILL), bufSkill, sizeof(bufSkill));
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_DEDICATION), bufDed, sizeof(bufDed));
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_LOYALTY), bufLoy, sizeof(bufLoy));

    int baseX = ClampInt(atoi(bufX), 0, 15);
    int baseY = ClampInt(atoi(bufY), 0, 31);
    unsigned char skill = (unsigned char)ClampInt(atoi(bufSkill), 0, 5);
    unsigned char ded = (unsigned char)ClampInt(atoi(bufDed), 0, 5);
    unsigned char loy = (unsigned char)ClampInt(atoi(bufLoy), 0, 5);

    std::lock_guard<std::mutex> lock(g_maintainMutex);
    auto& rule = g_peepMaintainRules[entry.id];
    rule.localX = baseX;
    rule.localZ = baseY;
    rule.deck = deck;
    rule.resident = entry.canBeResident;
    rule.skill = skill;
    rule.dedication = ded;
    rule.loyalty = loy;

    if (delta != 0) {
        rule.targetCount = ClampInt(rule.targetCount + delta, 0, 999);
        rule.enabled = (rule.targetCount > 0);
    }
    else if (forceEnableState) {
        rule.enabled = explicitEnabled;
        if (rule.enabled && rule.targetCount == 0) rule.targetCount = 1;
    }

    SendMessageA(GetDlgItem(hwnd, IDC_CHK_PEEP_MAINTAIN), BM_SETCHECK, rule.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    char tBuf[16]{};
    sprintf_s(tBuf, "%d", rule.targetCount);
    SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_TARGET), tBuf);
    g_forceCensusRefresh = true;
}

void ApplyClassicCrateMaintainStep(HWND hwnd, int delta, bool forceEnableState, bool explicitEnabled)
{
    int idx = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_CRATE_TYPE), CB_GETCURSEL, 0, 0);
    if (idx < 0 || idx >= CRATE_CATALOG_COUNT) return;
    const auto& entry = g_crateCatalog[idx];
    if (entry.subTypeMode != 0) return;

    int deck = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_CRATE_DECK), CB_GETCURSEL, 0, 0);
    char bufX[16]{}, bufY[16]{};
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_X), bufX, sizeof(bufX));
    GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_Y), bufY, sizeof(bufY));

    int baseX = ClampInt(atoi(bufX), 0, 15);
    int baseY = ClampInt(atoi(bufY), 0, 31);

    std::lock_guard<std::mutex> lock(g_maintainMutex);
    auto& rule = g_crateMaintainRules[entry.id];
    rule.localX = baseX;
    rule.localZ = baseY;
    rule.deck = deck;

    if (delta != 0) {
        rule.targetCount = ClampInt(rule.targetCount + delta, 0, 999);
        rule.enabled = (rule.targetCount > 0);
    }
    else if (forceEnableState) {
        rule.enabled = explicitEnabled;
        if (rule.enabled && rule.targetCount == 0) rule.targetCount = 1;
    }

    SendMessageA(GetDlgItem(hwnd, IDC_CHK_CRATE_MAINTAIN), BM_SETCHECK, rule.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    char tBuf[16]{};
    sprintf_s(tBuf, "%d", rule.targetCount);
    SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_TARGET), tBuf);
    g_forceCensusRefresh = true;
}

// ==============================================================================
// Classic Moods tab helpers
// ==============================================================================
void ReadClassicMoodEdits(HWND hwnd, int outValues[PEEP_MOOD_COUNT])
{
    for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
        char buf[16]{};
        GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_MOOD_BASE + i), buf, sizeof(buf));
        outValues[i] = ClampInt(atoi(buf), 0, PEEP_MOOD_MAX);
    }
}

void SetClassicMoodEdits(HWND hwnd, const int values[PEEP_MOOD_COUNT])
{
    for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
        char buf[16]{};
        sprintf_s(buf, "%d", ClampInt(values[i], 0, PEEP_MOOD_MAX));
        SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_MOOD_BASE + i), buf);
    }
}

DWORD GetClassicMoodSelectedPeep(HWND hwnd)
{
    HWND hCombo = GetDlgItem(hwnd, IDC_COMBO_MOOD_PEEP);
    int sel = (int)SendMessageA(hCombo, CB_GETCURSEL, 0, 0);
    if (sel < 0) return 0;
    return (DWORD)SendMessageA(hCombo, CB_GETITEMDATA, sel, 0);
}

int GetClassicMoodTarget(HWND hwnd)
{
    int sel = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_MOOD_TARGET), CB_GETCURSEL, 0, 0);
    if (sel < 0 || sel > 2) sel = 0;
    return sel;
}

void UpdateClassicMoodPeepList(HWND hwnd)
{
    HWND hCombo = GetDlgItem(hwnd, IDC_COMBO_MOOD_PEEP);
    if (!hCombo) return;

    int keepSel = (int)SendMessageA(hCombo, CB_GETCURSEL, 0, 0);
    SendMessageA(hCombo, CB_RESETCONTENT, 0, 0);

    for (int i = 0; i < g_moodPeepListCount; i++) {
        char item[96]{};
        sprintf_s(item, "%s (%s)",
            PeepSpeciesLabel(g_moodPeepList[i].species),
            g_moodPeepList[i].resident ? "Resident" : "Visitor");
        int idx = (int)SendMessageA(hCombo, CB_ADDSTRING, 0, (LPARAM)item);
        SendMessageA(hCombo, CB_SETITEMDATA, idx, (LPARAM)g_moodPeepList[i].ptr);
    }

    if (g_moodPeepListCount > 0) {
        if (keepSel < 0 || keepSel >= g_moodPeepListCount) keepSel = 0;
        SendMessageA(hCombo, CB_SETCURSEL, keepSel, 0);
    }

    EnableWindow(hCombo, GetClassicMoodTarget(hwnd) == 2 && g_moodPeepListCount > 0);
}

void ApplyClassicMoods(HWND hwnd)
{
    int values[PEEP_MOOD_COUNT]{};
    ReadClassicMoodEdits(hwnd, values);

    int target = GetClassicMoodTarget(hwnd);
    DWORD peepPtr = (target == 2) ? GetClassicMoodSelectedPeep(hwnd) : 0;

    ModCommand c{};
    c.type = CMD_SET_MOODS;
    c.id = (unsigned int)target;
    c.extraData = peepPtr;
    for (int i = 0; i < PEEP_MOOD_COUNT; i++) c.moodValues[i] = values[i];
    EnqueueCommand(c);

    if (g_moodLockEnabled) {
        g_moodLockTarget = target;
        g_moodLockPeep = peepPtr;
        for (int i = 0; i < PEEP_MOOD_COUNT; i++) g_moodLockValues[i] = values[i];
    }
}

LRESULT CALLBACK ClassicMenuWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        INITCOMMONCONTROLSEX icex{ sizeof(icex), ICC_TAB_CLASSES | ICC_BAR_CLASSES };
        InitCommonControlsEx(&icex);

        g_uiFont = CreateFontA(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");

        HWND hChkTop = CreateWindowA("BUTTON", "Always on top",
            WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE | BS_AUTOCHECKBOX,
            12, 6, 150, 22, hwnd, (HMENU)IDC_CHK_ALWAYS_ON_TOP, nullptr, nullptr);
        SendMessageA(hChkTop, BM_SETCHECK, g_alwaysOnTop ? BST_CHECKED : BST_UNCHECKED, 0);

        g_tabHwnd = CreateWindowExA(0, WC_TABCONTROLA, "",
            WS_CHILD | WS_CLIPSIBLINGS | WS_VISIBLE,
            8, 32, 512, 545, hwnd, (HMENU)IDC_MAIN_TAB, nullptr, nullptr);

        const char* tabNames[] = {
            "Energy",
            "Peeps",
            "Crates",
            "Moods",
            "Build Changers",
            "Misc",
            "Help/About"
        };
        for (int i = 0; i < 7; i++) {
            TCITEMA tie{};
            tie.mask = TCIF_TEXT;
            tie.pszText = (LPSTR)tabNames[i];
            TabCtrl_InsertItem(g_tabHwnd, i, &tie);
        }

        // --- TAB 0: Energy ---
        CreateWindowA("STATIC", "Direct Wallet Energy Controls (No Script Needed):", WS_CHILD | WS_CLIPSIBLINGS,
            22, 72, 420, 20, hwnd, (HMENU)IDC_LBL_NRG_1, nullptr, nullptr);
        CreateWindowA("BUTTON", "+50,000 Energy", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 100, 132, 32, hwnd, (HMENU)IDC_BTN_NRG_ADD_50K, nullptr, nullptr);
        CreateWindowA("BUTTON", "+500,000 Energy", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            164, 100, 140, 32, hwnd, (HMENU)IDC_BTN_NRG_ADD_500K, nullptr, nullptr);
        CreateWindowA("BUTTON", "-50,000 Energy", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            314, 100, 132, 32, hwnd, (HMENU)IDC_BTN_NRG_SUB_50K, nullptr, nullptr);

        HWND hChkFreeze = CreateWindowA("BUTTON", "Freeze current energy (income and expenses do not change it)",
            WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 138, 424, 22, hwnd, (HMENU)IDC_CHK_NRG_FREEZE, nullptr, nullptr);
        SendMessageA(hChkFreeze, BM_SETCHECK, g_freezeEnergy ? BST_CHECKED : BST_UNCHECKED, 0);

        CreateWindowA("STATIC", "Custom Energy Amount (Positive or Negative):", WS_CHILD | WS_CLIPSIBLINGS,
            22, 169, 420, 20, hwnd, (HMENU)IDC_LBL_NRG_2, nullptr, nullptr);
        CreateWindowA("EDIT", "100000", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_AUTOHSCROLL,
            22, 194, 215, 26, hwnd, (HMENU)IDC_EDIT_NRG_CUSTOM, nullptr, nullptr);
        CreateWindowA("BUTTON", "Apply Energy", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            247, 192, 199, 30, hwnd, (HMENU)IDC_BTN_NRG_APPLY_CUSTOM, nullptr, nullptr);

        // --- TAB 1: Peeps ---
        CreateWindowA("STATIC", "Peep / Droid Species:", WS_CHILD | WS_CLIPSIBLINGS,
            22, 70, 425, 18, hwnd, (HMENU)IDC_LBL_PEEP_TYPE, nullptr, nullptr);
        HWND hComboPeep = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL,
            22, 90, 425, 280, hwnd, (HMENU)IDC_COMBO_PEEP_TYPE, nullptr, nullptr);
        for (int i = 0; i < PEEP_CATALOG_COUNT; i++) {
            SendMessageA(hComboPeep, CB_ADDSTRING, 0, (LPARAM)g_peepCatalog[i].label);
        }
        SendMessageA(hComboPeep, CB_SETCURSEL, 9, 0);

        CreateWindowA("STATIC", "Target Deck:", WS_CHILD | WS_CLIPSIBLINGS,
            22, 122, 425, 18, hwnd, (HMENU)IDC_LBL_PEEP_DECK, nullptr, nullptr);
        HWND hComboPeepDeck = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST,
            22, 142, 425, 120, hwnd, (HMENU)IDC_COMBO_PEEP_DECK, nullptr, nullptr);
        SendMessageA(hComboPeepDeck, CB_ADDSTRING, 0, (LPARAM)"Deck 0 - Sub Deck (Engineering / Cargo)");
        SendMessageA(hComboPeepDeck, CB_ADDSTRING, 0, (LPARAM)"Deck 1 - Leisure Deck");
        SendMessageA(hComboPeepDeck, CB_ADDSTRING, 0, (LPARAM)"Deck 2 - Bio Deck");
        SendMessageA(hComboPeepDeck, CB_SETCURSEL, 0, 0);

        CreateWindowA("STATIC", "Tile X:", WS_CHILD | WS_CLIPSIBLINGS,
            22, 176, 48, 20, hwnd, (HMENU)IDC_LBL_PEEP_X, nullptr, nullptr);
        CreateWindowA("EDIT", "6", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            72, 173, 55, 24, hwnd, (HMENU)IDC_EDIT_PEEP_X, nullptr, nullptr);

        CreateWindowA("STATIC", "Tile Y:", WS_CHILD | WS_CLIPSIBLINGS,
            142, 176, 48, 20, hwnd, (HMENU)IDC_LBL_PEEP_Y, nullptr, nullptr);
        CreateWindowA("EDIT", "6", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            192, 173, 55, 24, hwnd, (HMENU)IDC_EDIT_PEEP_Y, nullptr, nullptr);

        CreateWindowA("STATIC", "Qty (1-50):", WS_CHILD | WS_CLIPSIBLINGS,
            262, 176, 72, 20, hwnd, (HMENU)IDC_LBL_PEEP_QTY, nullptr, nullptr);
        CreateWindowA("EDIT", "1", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            338, 173, 57, 24, hwnd, (HMENU)IDC_EDIT_PEEP_QTY, nullptr, nullptr);

        HWND hChkRes = CreateWindowA("BUTTON", "Resident (Hired Staff)", WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 206, 210, 22, hwnd, (HMENU)IDC_CHK_PEEP_RESIDENT, nullptr, nullptr);
        SendMessageA(hChkRes, BM_SETCHECK, BST_CHECKED, 0);

        CreateWindowA("STATIC", "Skill (0-5):", WS_CHILD | WS_CLIPSIBLINGS,
            22, 234, 72, 20, hwnd, (HMENU)IDC_LBL_PEEP_SKILL, nullptr, nullptr);
        CreateWindowA("EDIT", "5", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            96, 231, 42, 24, hwnd, (HMENU)IDC_EDIT_PEEP_SKILL, nullptr, nullptr);

        CreateWindowA("STATIC", "Dedication (0-5):", WS_CHILD | WS_CLIPSIBLINGS,
            150, 234, 108, 20, hwnd, (HMENU)IDC_LBL_PEEP_DEDICATION, nullptr, nullptr);
        CreateWindowA("EDIT", "5", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            260, 231, 42, 24, hwnd, (HMENU)IDC_EDIT_PEEP_DEDICATION, nullptr, nullptr);

        CreateWindowA("STATIC", "Loyalty (0-5):", WS_CHILD | WS_CLIPSIBLINGS,
            314, 234, 82, 20, hwnd, (HMENU)IDC_LBL_PEEP_LOYALTY, nullptr, nullptr);
        CreateWindowA("EDIT", "5", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            396, 231, 51, 24, hwnd, (HMENU)IDC_EDIT_PEEP_LOYALTY, nullptr, nullptr);

        CreateWindowA("BUTTON", "Spawn Peep(s) Now (Paced Grid)", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 266, 425, 32, hwnd, (HMENU)IDC_BTN_PEEP_SPAWN, nullptr, nullptr);

        // Station Population Census & Refresh
        CreateWindowA("STATIC", "Selected Species: 0 Residents | 0 Visitors\nStation-Wide Total: 0 Residents | 0 Visitors",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 308, 320, 36, hwnd, (HMENU)IDC_LBL_PEEP_COUNTS, nullptr, nullptr);
        CreateWindowA("BUTTON", "Refresh Counts", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            347, 308, 100, 32, hwnd, (HMENU)IDC_BTN_PEEP_REFRESH_COUNTS, nullptr, nullptr);

        // Stepped Auto-Maintain Controls (Peeps)
        CreateWindowA("BUTTON", "Auto-Maintain Target:", WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 354, 155, 22, hwnd, (HMENU)IDC_CHK_PEEP_MAINTAIN, nullptr, nullptr);
        CreateWindowA("EDIT", "0", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_READONLY | ES_CENTER,
            182, 352, 48, 24, hwnd, (HMENU)IDC_EDIT_PEEP_TARGET, nullptr, nullptr);
        CreateWindowA("BUTTON", "-10", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            238, 352, 48, 24, hwnd, (HMENU)IDC_BTN_PEEP_STEP_MINUS10, nullptr, nullptr);
        CreateWindowA("BUTTON", "-1", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            290, 352, 42, 24, hwnd, (HMENU)IDC_BTN_PEEP_STEP_MINUS1, nullptr, nullptr);
        CreateWindowA("BUTTON", "+1", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            336, 352, 42, 24, hwnd, (HMENU)IDC_BTN_PEEP_STEP_PLUS1, nullptr, nullptr);
        CreateWindowA("BUTTON", "+10", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            382, 352, 48, 24, hwnd, (HMENU)IDC_BTN_PEEP_STEP_PLUS10, nullptr, nullptr);
        CreateWindowA("BUTTON", "Clear All Peep Maintain Rules", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 384, 425, 26, hwnd, (HMENU)IDC_BTN_PEEP_CLEAR_MAINTAIN, nullptr, nullptr);
        CreateWindowA("STATIC",
            "Note: Peep auto-maintain is in active development and may yield undesirable results.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 414, 425, 32, hwnd, (HMENU)IDC_LBL_PEEP_MAINTAIN_DISCLAIMER, nullptr, nullptr);

        // --- TAB 2: Crates ---
        CreateWindowA("STATIC", "Crate / Portable Type (Alphabetical):", WS_CHILD | WS_CLIPSIBLINGS,
            22, 70, 425, 18, hwnd, (HMENU)IDC_LBL_CRATE_TYPE, nullptr, nullptr);
        HWND hComboCrate = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL,
            22, 90, 425, 280, hwnd, (HMENU)IDC_COMBO_CRATE_TYPE, nullptr, nullptr);
        for (int i = 0; i < CRATE_CATALOG_COUNT; i++) {
            SendMessageA(hComboCrate, CB_ADDSTRING, 0, (LPARAM)g_crateCatalog[i].label);
        }
        SendMessageA(hComboCrate, CB_SETCURSEL, 5, 0);

        CreateWindowA("STATIC", "Crate Sub-Type (Hardplan, Furniture, Droid, Tech):", WS_CHILD | WS_CLIPSIBLINGS,
            22, 122, 425, 18, hwnd, (HMENU)IDC_LBL_CRATE_SUBTYPE, nullptr, nullptr);
        CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL,
            22, 142, 425, 280, hwnd, (HMENU)IDC_COMBO_CRATE_SUBTYPE, nullptr, nullptr);

        CreateWindowA("STATIC", "Fallback Deck (Used if no Cargo Bay exists):", WS_CHILD | WS_CLIPSIBLINGS,
            22, 174, 425, 18, hwnd, (HMENU)IDC_LBL_CRATE_DECK, nullptr, nullptr);
        HWND hComboCrateDeck = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST,
            22, 194, 425, 120, hwnd, (HMENU)IDC_COMBO_CRATE_DECK, nullptr, nullptr);
        SendMessageA(hComboCrateDeck, CB_ADDSTRING, 0, (LPARAM)"Deck 0 - Sub Deck (Engineering / Cargo)");
        SendMessageA(hComboCrateDeck, CB_ADDSTRING, 0, (LPARAM)"Deck 1 - Leisure Deck");
        SendMessageA(hComboCrateDeck, CB_ADDSTRING, 0, (LPARAM)"Deck 2 - Bio Deck");
        SendMessageA(hComboCrateDeck, CB_SETCURSEL, 0, 0);

        CreateWindowA("STATIC", "Tile X:", WS_CHILD | WS_CLIPSIBLINGS,
            22, 230, 48, 20, hwnd, (HMENU)IDC_LBL_CRATE_X, nullptr, nullptr);
        CreateWindowA("EDIT", "8", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            72, 227, 55, 24, hwnd, (HMENU)IDC_EDIT_CRATE_X, nullptr, nullptr);

        CreateWindowA("STATIC", "Tile Y:", WS_CHILD | WS_CLIPSIBLINGS,
            142, 230, 48, 20, hwnd, (HMENU)IDC_LBL_CRATE_Y, nullptr, nullptr);
        CreateWindowA("EDIT", "6", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            192, 227, 55, 24, hwnd, (HMENU)IDC_EDIT_CRATE_Y, nullptr, nullptr);

        CreateWindowA("STATIC", "Qty (1-50):", WS_CHILD | WS_CLIPSIBLINGS,
            262, 230, 72, 20, hwnd, (HMENU)IDC_LBL_CRATE_QTY, nullptr, nullptr);
        CreateWindowA("EDIT", "1", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
            338, 227, 57, 24, hwnd, (HMENU)IDC_EDIT_CRATE_QTY, nullptr, nullptr);

        CreateWindowA("BUTTON", "Spawn Crate(s) Now", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 264, 205, 32, hwnd, (HMENU)IDC_BTN_CRATE_SPAWN, nullptr, nullptr);
        CreateWindowA("BUTTON", "Spawn All 17 Types", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            237, 264, 210, 32, hwnd, (HMENU)IDC_BTN_CRATE_SPAWN_ALL_STD, nullptr, nullptr);

        // Station Cargo Inventory & Refresh
        CreateWindowA("STATIC", "Selected Crate Type: 0 on station | Station Total Crates: 0",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 306, 320, 36, hwnd, (HMENU)IDC_LBL_CRATE_COUNTS, nullptr, nullptr);
        CreateWindowA("BUTTON", "Refresh Counts", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            347, 306, 100, 32, hwnd, (HMENU)IDC_BTN_CRATE_REFRESH_COUNTS, nullptr, nullptr);

        // Stepped Auto-Maintain Controls (Crates)
        CreateWindowA("BUTTON", "Auto-Maintain Target:", WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 352, 155, 22, hwnd, (HMENU)IDC_CHK_CRATE_MAINTAIN, nullptr, nullptr);
        CreateWindowA("EDIT", "0", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_READONLY | ES_CENTER,
            182, 350, 48, 24, hwnd, (HMENU)IDC_EDIT_CRATE_TARGET, nullptr, nullptr);
        CreateWindowA("BUTTON", "-10", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            238, 350, 48, 24, hwnd, (HMENU)IDC_BTN_CRATE_STEP_MINUS10, nullptr, nullptr);
        CreateWindowA("BUTTON", "-1", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            290, 350, 42, 24, hwnd, (HMENU)IDC_BTN_CRATE_STEP_MINUS1, nullptr, nullptr);
        CreateWindowA("BUTTON", "+1", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            336, 350, 42, 24, hwnd, (HMENU)IDC_BTN_CRATE_STEP_PLUS1, nullptr, nullptr);
        CreateWindowA("BUTTON", "+10", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            382, 350, 48, 24, hwnd, (HMENU)IDC_BTN_CRATE_STEP_PLUS10, nullptr, nullptr);
        CreateWindowA("BUTTON", "Clear All Crate Maintain Rules", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 382, 425, 26, hwnd, (HMENU)IDC_BTN_CRATE_CLEAR_MAINTAIN, nullptr, nullptr);
        CreateWindowA("STATIC",
            "Note: Crate auto-maintain is in active development and may yield undesirable results.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 412, 425, 32, hwnd, (HMENU)IDC_LBL_CRATE_MAINTAIN_DISCLAIMER, nullptr, nullptr);

        // Damaged goods cleanup
        CreateWindowA("BUTTON", "Remove all damaged goods crates", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 448, 425, 28, hwnd, (HMENU)IDC_BTN_CRATE_REMOVE_DAMAGED, nullptr, nullptr);
        CreateWindowA("STATIC",
            "Finds every damaged goods crate on all decks and segments and removes it.\n"
            "Ownership is ignored. One crate is removed every 0.1 s.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 482, 425, 36, hwnd, (HMENU)IDC_LBL_CRATE_REMOVE_DAMAGED_NOTE, nullptr, nullptr);

        // --- TAB 3: Moods ---
        CreateWindowA("STATIC",
            "Peep moods (0 = empty, 10000 = full). The game changes moods by itself,\n"
            "so tick Keep at the bottom to hold the values.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 70, 470, 34, hwnd, (HMENU)IDC_LBL_MOOD_INTRO, nullptr, nullptr);

        {
            static const char* const moodNames[PEEP_MOOD_COUNT] = {
                "Mind:", "Body:", "Soul:", "Love:", "Nourishment:", "Sleep:", "Fun:", "Toilet:", "Drunkness:"
            };
            static const char* const moodStart[PEEP_MOOD_COUNT] = {
                "10000", "10000", "10000", "10000", "10000", "10000", "10000", "10000", "0"
            };
            for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
                CreateWindowA("STATIC", moodNames[i], WS_CHILD | WS_CLIPSIBLINGS,
                    22, 108 + i * 26, 110, 20, hwnd, (HMENU)(IDC_LBL_MOOD_BASE + i), nullptr, nullptr);
                CreateWindowA("EDIT", moodStart[i], WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_NUMBER,
                    134, 105 + i * 26, 76, 23, hwnd, (HMENU)(IDC_EDIT_MOOD_BASE + i), nullptr, nullptr);
            }
        }

        CreateWindowA("BUTTON", "All full (happy)", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 344, 150, 28, hwnd, (HMENU)IDC_BTN_MOOD_ALL_FULL, nullptr, nullptr);
        CreateWindowA("BUTTON", "All empty", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            182, 344, 105, 28, hwnd, (HMENU)IDC_BTN_MOOD_ALL_EMPTY, nullptr, nullptr);
        CreateWindowA("BUTTON", "Sober", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            297, 344, 85, 28, hwnd, (HMENU)IDC_BTN_MOOD_SOBER, nullptr, nullptr);

        CreateWindowA("STATIC", "Apply to:", WS_CHILD | WS_CLIPSIBLINGS,
            22, 382, 64, 20, hwnd, (HMENU)IDC_LBL_MOOD_TARGET, nullptr, nullptr);
        HWND hComboMoodTarget = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST,
            90, 378, 180, 120, hwnd, (HMENU)IDC_COMBO_MOOD_TARGET, nullptr, nullptr);
        SendMessageA(hComboMoodTarget, CB_ADDSTRING, 0, (LPARAM)"All residents");
        SendMessageA(hComboMoodTarget, CB_ADDSTRING, 0, (LPARAM)"All visitors");
        SendMessageA(hComboMoodTarget, CB_ADDSTRING, 0, (LPARAM)"One Peep");
        SendMessageA(hComboMoodTarget, CB_SETCURSEL, 0, 0);

        CreateWindowA("BUTTON", "Refresh Peep list", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            280, 378, 165, 28, hwnd, (HMENU)IDC_BTN_MOOD_REFRESH_PEEPS, nullptr, nullptr);

        CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL,
            22, 410, 423, 220, hwnd, (HMENU)IDC_COMBO_MOOD_PEEP, nullptr, nullptr);

        CreateWindowA("BUTTON", "Apply moods now", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 442, 205, 30, hwnd, (HMENU)IDC_BTN_MOOD_APPLY, nullptr, nullptr);
        CreateWindowA("BUTTON", "Read values", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            237, 442, 208, 30, hwnd, (HMENU)IDC_BTN_MOOD_READ, nullptr, nullptr);

        CreateWindowA("BUTTON", "Keep these moods applied",
            WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 478, 200, 22, hwnd, (HMENU)IDC_CHK_MOOD_KEEP, nullptr, nullptr);

        HWND hComboMoodRate = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST,
            228, 474, 150, 160, hwnd, (HMENU)IDC_COMBO_MOOD_RATE, nullptr, nullptr);
        for (int i = 0; i < MOOD_RATE_COUNT; i++) {
            SendMessageA(hComboMoodRate, CB_ADDSTRING, 0, (LPARAM)kMoodRateLabels[i]);
        }
        SendMessageA(hComboMoodRate, CB_SETCURSEL, MoodRateIndex(g_moodLockIntervalMs), 0);

        CreateWindowA("STATIC",
            "Same nine attributes and the same order as moods.txt:\n"
            "mind, body, soul, love, nourishment, sleep, fun, toilet, drunkness.\n"
            "Drunkness 0 = sober. Scutters are skipped. Works on all detected game builds.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 504, 423, 48, hwnd, (HMENU)IDC_LBL_MOOD_NOTE, nullptr, nullptr);

        // --- TAB 4: Build Changers ---
        HWND hComboBuildCat = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST,
            22, 70, 200, 220, hwnd, (HMENU)IDC_COMBO_BUILD_CAT, nullptr, nullptr);
        for (int i = 0; i < BUILD_CATEGORY_COUNT; i++) {
            SendMessageA(hComboBuildCat, CB_ADDSTRING, 0, (LPARAM)g_buildCategoryNames[i]);
        }
        SendMessageA(hComboBuildCat, CB_SETCURSEL, 0, 0);

        CreateWindowA("EDIT", "", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_AUTOHSCROLL,
            230, 70, 217, 24, hwnd, (HMENU)IDC_EDIT_BUILD_SEARCH, nullptr, nullptr);

        CreateWindowA("COMBOBOX", "", WS_CHILD | WS_CLIPSIBLINGS | CBS_DROPDOWNLIST | WS_VSCROLL,
            22, 102, 425, 280, hwnd, (HMENU)IDC_COMBO_BUILD_VAR, nullptr, nullptr);

        CreateWindowExA(0, TRACKBAR_CLASSA, "", WS_CHILD | WS_CLIPSIBLINGS | TBS_HORZ | TBS_NOTICKS,
            22, 140, 280, 28, hwnd, (HMENU)IDC_SLIDER_BUILD_VAL, nullptr, nullptr);

        CreateWindowA("EDIT", "", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER | ES_AUTOHSCROLL,
            310, 140, 137, 26, hwnd, (HMENU)IDC_EDIT_BUILD_VAL, nullptr, nullptr);

        CreateWindowA("BUTTON", "Apply Value", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 178, 205, 30, hwnd, (HMENU)IDC_BTN_BUILD_APPLY, nullptr, nullptr);

        CreateWindowA("BUTTON", "Reset to Default", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            237, 178, 210, 30, hwnd, (HMENU)IDC_BTN_BUILD_RESET, nullptr, nullptr);

        CreateWindowA("STATIC", "Select a category or type in the search box to filter variables.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 220, 425, 45, hwnd, (HMENU)IDC_LBL_BUILD_INFO, nullptr, nullptr);

        CreateWindowA("STATIC",
            "Warning: Adjusting build changer settings may cause unwanted engine behavior.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 272, 425, 36, hwnd, (HMENU)IDC_LBL_BUILD_WARNING, nullptr, nullptr);

        // --- TAB 5: Misc ---
        CreateWindowA("BUTTON", "Unlock all tech", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 72, 424, 34, hwnd, (HMENU)IDC_BTN_MISC_UNLOCK_ALL_TECH, nullptr, nullptr);
        CreateWindowA("STATIC",
            "Discovers @alltech (all theories & blueprints). Note: Avoid using during\n"
            "the Turakken research mission unless you want an instant win.\n"
            "Warning: Modifying tech states may cause unwanted engine behavior.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 114, 424, 52, hwnd, (HMENU)IDC_LBL_MISC_TECH_NOTE, nullptr, nullptr);

        HWND hChkZeroSeg = CreateWindowA("BUTTON", "Zero-cost new segments (seg_from_scratch_cost = 0)",
            WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 180, 424, 22, hwnd, (HMENU)IDC_CHK_MISC_FREE_SEGMENTS, nullptr, nullptr);
        SendMessageA(hChkZeroSeg, BM_SETCHECK, g_zeroSegmentCost ? BST_CHECKED : BST_UNCHECKED, 0);
        if (g_offsets.segFromScratchCost == 0) {
            EnableWindow(hChkZeroSeg, FALSE);
        }
        CreateWindowA("STATIC",
            "Sets the build changer seg_from_scratch_cost to 0, so new and repaired\n"
            "segments cost no energy. Clear the box to put the old price back.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 208, 424, 44, hwnd, (HMENU)IDC_LBL_MISC_SEG_NOTE, nullptr, nullptr);

        HWND hChkPlants = CreateWindowA("BUTTON", "Plants grow 10x faster (biodeck trees)",
            WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 272, 424, 22, hwnd, (HMENU)IDC_CHK_MISC_FAST_PLANTS, nullptr, nullptr);
        SendMessageA(hChkPlants, BM_SETCHECK, g_fastPlantGrowth ? BST_CHECKED : BST_UNCHECKED, 0);
        CreateWindowA("STATIC",
            "Hooks the tree growth update (Tree.cpp) and makes each growth step\n"
            "10 times bigger, so growing trees on the biodeck reach full size\n"
            "faster. Clear the box to put the normal growth back. Works on all detected game builds.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 300, 424, 58, hwnd, (HMENU)IDC_LBL_MISC_PLANT_NOTE, nullptr, nullptr);

        CreateWindowA("BUTTON", "Harvest all trees on the biodeck", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 366, 424, 30, hwnd, (HMENU)IDC_BTN_MISC_HARVEST_ALL, nullptr, nullptr);
        CreateWindowA("STATIC",
            "Harvests every plant on the biodeck. The game drops each plant's\n"
            "resources as crates. It works through the plants one at a time, so\n"
            "the game does not get flooded with crates. Works on all detected game builds.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 402, 424, 40, hwnd, (HMENU)IDC_LBL_MISC_HARVEST_NOTE, nullptr, nullptr);

        HWND hChkCrateRot = CreateWindowA("BUTTON", "Disable crate rot",
            WS_CHILD | WS_CLIPSIBLINGS | BS_AUTOCHECKBOX,
            22, 448, 424, 22, hwnd, (HMENU)IDC_CHK_MISC_CRATE_ROT, nullptr, nullptr);
        SendMessageA(hChkCrateRot, BM_SETCHECK, g_disableCrateRot ? BST_CHECKED : BST_UNCHECKED, 0);
        CreateWindowA("STATIC",
            "Stops crate rot by hooking the game's rot function, so crates\n"
            "never go rotten. Works on all detected game builds.",
            WS_CHILD | WS_CLIPSIBLINGS, 22, 472, 424, 34, hwnd, (HMENU)IDC_LBL_MISC_ROT_NOTE, nullptr, nullptr);

        CreateWindowA("BUTTON", "Save Misc options to INI", WS_CHILD | WS_CLIPSIBLINGS | BS_PUSHBUTTON,
            22, 512, 424, 26, hwnd, (HMENU)IDC_BTN_MISC_SAVE_INI, nullptr, nullptr);

        // --- TAB 6: Help/About ---
        char helpBuf[768];
        sprintf_s(helpBuf,
            "Startopia Cheeseburger Menu v1.5.3 (Classic Win32 UI)\n"
            "Build Date: 12/09/2026 | Game: %s\n"
            "Powered by Dear ImGui & MinHook\n"
            "Dedicated to Chris Nelson.\n\n"
            "- [%s] : Show / Hide this Menu Overlay\n"
            "- Edit plugins\\StartopiaCheeseburger.ini to toggle ImGui, Console, or Hotkey\n"
            "- Deck 0 = Sub Deck | Deck 1 = Leisure | Deck 2 = Bio\n"
            "- Crates drop on your chosen Tile X / Tile Y / Deck.\n"
            "- Auto-Maintain: Still in active development; may yield undesirable results.\n",
            g_offsets.versionLabel,
            g_config.hotkeyName);
        CreateWindowA("STATIC", helpBuf, WS_CHILD | WS_CLIPSIBLINGS,
            22, 72, 425, 340, hwnd, (HMENU)IDC_LBL_HELP_TEXT, nullptr, nullptr);

        SetChildFont(hwnd);
        SyncPeepControlsForSelection();
        SyncCrateControlsForSelection();
        UpdateClassicMoodPeepList(hwnd);
        SetTimer(hwnd, CLASSIC_MOOD_TIMER_ID, 200, nullptr);
        SwitchMenuTab(0);
        break;
    }

    case WM_TIMER: {
        if (wParam == CLASSIC_MOOD_TIMER_ID && g_tabHwnd != nullptr) {
            if (TabCtrl_GetCurSel(g_tabHwnd) == 3) {
                if (g_moodReadReady) {
                    g_moodReadReady = false;
                    SetClassicMoodEdits(hwnd, g_moodReadValues);
                }

                static int s_lastMoodPeepCount = -1;
                if (s_lastMoodPeepCount != g_moodPeepListCount) {
                    s_lastMoodPeepCount = g_moodPeepListCount;
                    UpdateClassicMoodPeepList(hwnd);
                }

                // Follow a rate picked in the ImGui menu.
                HWND hRate = GetDlgItem(hwnd, IDC_COMBO_MOOD_RATE);
                int rateSel = MoodRateIndex(g_moodLockIntervalMs);
                if (hRate != nullptr && (int)SendMessageA(hRate, CB_GETCURSEL, 0, 0) != rateSel) {
                    SendMessageA(hRate, CB_SETCURSEL, rateSel, 0);
                }
            }
            else {
                // Reset the cache, so a later visit rebuilds the list.
                if (g_moodReadReady) g_moodReadReady = false;
            }
        }
        break;
    }

    case WM_NOTIFY: {
        LPNMHDR nm = (LPNMHDR)lParam;
        if (nm->idFrom == IDC_MAIN_TAB && nm->code == TCN_SELCHANGE) {
            int sel = TabCtrl_GetCurSel(g_tabHwnd);
            SwitchMenuTab(sel);
        }
        break;
    }

    case WM_HSCROLL: {
        if ((HWND)lParam == GetDlgItem(hwnd, IDC_SLIDER_BUILD_VAL)) {
            int sel = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_BUILD_VAR), CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_classicFilteredBuildIndices.size()) {
                auto& v = g_buildVars[g_classicFilteredBuildIndices[sel]];
                int pos = (int)SendMessageA((HWND)lParam, TBM_GETPOS, 0, 0);
                char valBuf[64]{};
                if (!v.isFloat) {
                    int newVal = v.minInt + (int)(((long long)(v.maxInt - v.minInt) * pos) / 1000LL);
                    *(int*)v.pValueAddr = newVal;
                    sprintf_s(valBuf, "%d", newVal);
                }
                else {
                    float newVal = v.minFloat + ((v.maxFloat - v.minFloat) * (pos / 1000.0f));
                    *(float*)v.pValueAddr = newVal;
                    sprintf_s(valBuf, "%.4f", newVal);
                }
                SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_BUILD_VAL), valBuf);
            }
        }
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == IDC_CHK_ALWAYS_ON_TOP && code == BN_CLICKED) {
            bool checked = (SendMessageA(GetDlgItem(hwnd, IDC_CHK_ALWAYS_ON_TOP), BM_GETCHECK, 0, 0) == BST_CHECKED);
            ApplyMenuAlwaysOnTop(checked);
        }
        else if (id == IDC_BTN_NRG_ADD_50K && code == BN_CLICKED) {
            EnqueueCommand({ CMD_ADD_ENERGY, 50000, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_NRG_ADD_500K && code == BN_CLICKED) {
            EnqueueCommand({ CMD_ADD_ENERGY, 500000, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_NRG_SUB_50K && code == BN_CLICKED) {
            EnqueueCommand({ CMD_ADD_ENERGY, -50000, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_NRG_APPLY_CUSTOM && code == BN_CLICKED) {
            char buf[64]{};
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_NRG_CUSTOM), buf, sizeof(buf));
            int val = atoi(buf);
            if (val != 0) {
                EnqueueCommand({ CMD_ADD_ENERGY, val, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
        }
        else if (id == IDC_CHK_NRG_FREEZE && code == BN_CLICKED) {
            SetEnergyFreeze(SendMessageA(GetDlgItem(hwnd, IDC_CHK_NRG_FREEZE), BM_GETCHECK, 0, 0) == BST_CHECKED);
        }
        else if (id == IDC_CHK_MISC_FREE_SEGMENTS && code == BN_CLICKED) {
            g_freeNewSegments = (SendMessageA(GetDlgItem(hwnd, IDC_CHK_MISC_FREE_SEGMENTS), BM_GETCHECK, 0, 0) == BST_CHECKED);
            g_zeroSegmentCost = g_freeNewSegments;
            LogMsg("[SEG-COST] Zero-cost new segments = %d\n", g_zeroSegmentCost ? 1 : 0);
            ApplyZeroSegmentCost();
        }
        else if (id == IDC_CHK_MISC_FAST_PLANTS && code == BN_CLICKED) {
            SetFastPlantGrowth(SendMessageA(GetDlgItem(hwnd, IDC_CHK_MISC_FAST_PLANTS), BM_GETCHECK, 0, 0) == BST_CHECKED);
        }
        else if (id == IDC_CHK_MISC_CRATE_ROT && code == BN_CLICKED) {
            g_disableCrateRot = (SendMessageA(GetDlgItem(hwnd, IDC_CHK_MISC_CRATE_ROT), BM_GETCHECK, 0, 0) == BST_CHECKED);
            LogMsg("[ROT] Disable crate rot = %d\n", g_disableCrateRot ? 1 : 0);
            ApplyCrateRotFreeze();
        }
        else if (id == IDC_BTN_MISC_SAVE_INI && code == BN_CLICKED) {
            SaveMiscOptionsToIni();
        }
        else if (id == IDC_BTN_MISC_HARVEST_ALL && code == BN_CLICKED) {
            EnqueueCommand({ CMD_HARVEST_ALL_TREES, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_MISC_UNLOCK_ALL_TECH && code == BN_CLICKED) {
            EnqueueCommand({ CMD_UNLOCK_ALL_TECH, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_MOOD_ALL_FULL && code == BN_CLICKED) {
            int vals[PEEP_MOOD_COUNT]{};
            for (int i = 0; i < PEEP_MOOD_COUNT; i++) vals[i] = PEEP_MOOD_MAX;
            vals[8] = 0; // Drunkness: 0 = sober
            SetClassicMoodEdits(hwnd, vals);
        }
        else if (id == IDC_BTN_MOOD_ALL_EMPTY && code == BN_CLICKED) {
            int vals[PEEP_MOOD_COUNT]{};
            SetClassicMoodEdits(hwnd, vals);
        }
        else if (id == IDC_BTN_MOOD_SOBER && code == BN_CLICKED) {
            int vals[PEEP_MOOD_COUNT]{};
            ReadClassicMoodEdits(hwnd, vals);
            vals[8] = 0;
            SetClassicMoodEdits(hwnd, vals);
        }
        else if (id == IDC_COMBO_MOOD_TARGET && code == CBN_SELCHANGE) {
            UpdateClassicMoodPeepList(hwnd);
        }
        else if (id == IDC_BTN_MOOD_REFRESH_PEEPS && code == BN_CLICKED) {
            EnqueueCommand({ CMD_REFRESH_CENSUS, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_MOOD_APPLY && code == BN_CLICKED) {
            ApplyClassicMoods(hwnd);
        }
        else if (id == IDC_BTN_MOOD_READ && code == BN_CLICKED) {
            ModCommand c{};
            c.type = CMD_READ_MOODS;
            c.id = (unsigned int)GetClassicMoodTarget(hwnd);
            c.extraData = (c.id == 2) ? GetClassicMoodSelectedPeep(hwnd) : 0;
            EnqueueCommand(c);
        }
        else if (id == IDC_COMBO_MOOD_RATE && code == CBN_SELCHANGE) {
            int sel = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_MOOD_RATE), CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < MOOD_RATE_COUNT) {
                g_moodLockIntervalMs = kMoodRates[sel];
                g_moodLockTickMs = 0;
                LogMsg("[MOODS] Keep rate set to %u ms\n", g_moodLockIntervalMs);
            }
        }
        else if (id == IDC_CHK_MOOD_KEEP && code == BN_CLICKED) {
            g_moodLockEnabled = (SendMessageA(GetDlgItem(hwnd, IDC_CHK_MOOD_KEEP), BM_GETCHECK, 0, 0) == BST_CHECKED);
            if (g_moodLockEnabled) {
                int vals[PEEP_MOOD_COUNT]{};
                ReadClassicMoodEdits(hwnd, vals);
                g_moodLockTarget = GetClassicMoodTarget(hwnd);
                g_moodLockPeep = (g_moodLockTarget == 2) ? GetClassicMoodSelectedPeep(hwnd) : 0;
                for (int i = 0; i < PEEP_MOOD_COUNT; i++) g_moodLockValues[i] = vals[i];
                g_moodLockTickMs = 0;
            }
        }
        else if (id == IDC_COMBO_PEEP_TYPE && code == CBN_SELCHANGE) {
            SyncPeepControlsForSelection();
        }
        else if (id == IDC_BTN_PEEP_REFRESH_COUNTS && code == BN_CLICKED) {
            EnqueueCommand({ CMD_REFRESH_CENSUS, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_CHK_PEEP_MAINTAIN && code == BN_CLICKED) {
            bool checked = (SendMessageA(GetDlgItem(hwnd, IDC_CHK_PEEP_MAINTAIN), BM_GETCHECK, 0, 0) == BST_CHECKED);
            ApplyClassicPeepMaintainStep(hwnd, 0, true, checked);
        }
        else if (id == IDC_BTN_PEEP_STEP_MINUS10 && code == BN_CLICKED) {
            ApplyClassicPeepMaintainStep(hwnd, -10, false, false);
        }
        else if (id == IDC_BTN_PEEP_STEP_MINUS1 && code == BN_CLICKED) {
            ApplyClassicPeepMaintainStep(hwnd, -1, false, false);
        }
        else if (id == IDC_BTN_PEEP_STEP_PLUS1 && code == BN_CLICKED) {
            ApplyClassicPeepMaintainStep(hwnd, 1, false, false);
        }
        else if (id == IDC_BTN_PEEP_STEP_PLUS10 && code == BN_CLICKED) {
            ApplyClassicPeepMaintainStep(hwnd, 10, false, false);
        }
        else if (id == IDC_BTN_PEEP_CLEAR_MAINTAIN && code == BN_CLICKED) {
            {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                for (int i = 0; i < 24; i++) {
                    g_peepMaintainRules[i].enabled = false;
                    g_peepMaintainRules[i].targetCount = 0;
                }
            }
            SyncPeepControlsForSelection();
        }
        else if (id == IDC_BTN_PEEP_SPAWN && code == BN_CLICKED) {
            int idx = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_PEEP_TYPE), CB_GETCURSEL, 0, 0);
            int deck = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_PEEP_DECK), CB_GETCURSEL, 0, 0);

            char bufX[16]{}, bufY[16]{}, bufQty[16]{}, bufSkill[16]{}, bufDed[16]{}, bufLoy[16]{};
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_X), bufX, sizeof(bufX));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_Y), bufY, sizeof(bufY));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_QTY), bufQty, sizeof(bufQty));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_SKILL), bufSkill, sizeof(bufSkill));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_DEDICATION), bufDed, sizeof(bufDed));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_LOYALTY), bufLoy, sizeof(bufLoy));

            int baseX = ClampInt(atoi(bufX), 0, 15);
            int baseY = ClampInt(atoi(bufY), 0, 31);
            int qty = ClampInt(atoi(bufQty), 1, 50);
            unsigned char skill = (unsigned char)ClampInt(atoi(bufSkill), 0, 5);
            unsigned char ded = (unsigned char)ClampInt(atoi(bufDed), 0, 5);
            unsigned char loy = (unsigned char)ClampInt(atoi(bufLoy), 0, 5);

            char clampedBuf[16];
            sprintf_s(clampedBuf, "%d", qty);
            SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_PEEP_QTY), clampedBuf);

            if (idx >= 0 && idx < PEEP_CATALOG_COUNT) {
                const auto& entry = g_peepCatalog[idx];
                bool isResident = entry.canBeResident &&
                    (SendMessageA(GetDlgItem(hwnd, IDC_CHK_PEEP_RESIDENT), BM_GETCHECK, 0, 0) == BST_CHECKED);

                for (int i = 0; i < qty; i++) {
                    int spawnX = (baseX + (i % 6)) & 0x0F;
                    int spawnY = (baseY + (i / 6)) & 0x1F;
                    EnqueueCommand({
                        CMD_SPAWN_PEEP, 0, entry.id, 0,
                        spawnX, spawnY, deck,
                        isResident, skill, ded, loy, i
                        });
                }
            }
        }
        else if (id == IDC_COMBO_CRATE_TYPE && code == CBN_SELCHANGE) {
            SyncCrateControlsForSelection();
        }
        else if (id == IDC_COMBO_CRATE_SUBTYPE && code == CBN_SELCHANGE) {
            UpdateClassicCountLabels();
        }
        else if (id == IDC_BTN_CRATE_REFRESH_COUNTS && code == BN_CLICKED) {
            EnqueueCommand({ CMD_REFRESH_CENSUS, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_CHK_CRATE_MAINTAIN && code == BN_CLICKED) {
            bool checked = (SendMessageA(GetDlgItem(hwnd, IDC_CHK_CRATE_MAINTAIN), BM_GETCHECK, 0, 0) == BST_CHECKED);
            ApplyClassicCrateMaintainStep(hwnd, 0, true, checked);
        }
        else if (id == IDC_BTN_CRATE_STEP_MINUS10 && code == BN_CLICKED) {
            ApplyClassicCrateMaintainStep(hwnd, -10, false, false);
        }
        else if (id == IDC_BTN_CRATE_STEP_MINUS1 && code == BN_CLICKED) {
            ApplyClassicCrateMaintainStep(hwnd, -1, false, false);
        }
        else if (id == IDC_BTN_CRATE_STEP_PLUS1 && code == BN_CLICKED) {
            ApplyClassicCrateMaintainStep(hwnd, 1, false, false);
        }
        else if (id == IDC_BTN_CRATE_STEP_PLUS10 && code == BN_CLICKED) {
            ApplyClassicCrateMaintainStep(hwnd, 10, false, false);
        }
        else if (id == IDC_BTN_CRATE_REMOVE_DAMAGED && code == BN_CLICKED) {
            EnqueueCommand({ CMD_REMOVE_DAMAGED_CRATES, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
        }
        else if (id == IDC_BTN_CRATE_CLEAR_MAINTAIN && code == BN_CLICKED) {
            {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                for (int i = 0; i < 18; i++) {
                    g_crateMaintainRules[i].enabled = false;
                    g_crateMaintainRules[i].targetCount = 0;
                }
            }
            SyncCrateControlsForSelection();
        }
        else if (id == IDC_BTN_CRATE_SPAWN && code == BN_CLICKED) {
            int idx = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_CRATE_TYPE), CB_GETCURSEL, 0, 0);
            int deck = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_CRATE_DECK), CB_GETCURSEL, 0, 0);

            HWND hComboSub = GetDlgItem(hwnd, IDC_COMBO_CRATE_SUBTYPE);
            int subIdx = (int)SendMessageA(hComboSub, CB_GETCURSEL, 0, 0);
            unsigned int extraVal = (subIdx >= 0) ? (unsigned int)SendMessageA(hComboSub, CB_GETITEMDATA, subIdx, 0) : 0;

            char bufX[16]{}, bufY[16]{}, bufQty[16]{};
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_X), bufX, sizeof(bufX));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_Y), bufY, sizeof(bufY));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_QTY), bufQty, sizeof(bufQty));

            int baseX = ClampInt(atoi(bufX), 0, 15);
            int baseY = ClampInt(atoi(bufY), 0, 31);
            int qty = ClampInt(atoi(bufQty), 1, 50);

            char clampedBuf[16];
            sprintf_s(clampedBuf, "%d", qty);
            SetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_QTY), clampedBuf);

            if (idx >= 0 && idx < CRATE_CATALOG_COUNT) {
                const auto& entry = g_crateCatalog[idx];
                for (int i = 0; i < qty; i++) {
                    int spawnX = (baseX + (i % 6)) & 0x0F;
                    int spawnY = (baseY + (i / 6)) & 0x1F;
                    EnqueueCommand({
                        CMD_SPAWN_CRATE, 0, entry.id, extraVal,
                        spawnX, spawnY, deck,
                        false, 0, 0, 0, i
                        });
                }
            }
        }
        else if (id == IDC_BTN_CRATE_SPAWN_ALL_STD && code == BN_CLICKED) {
            int deck = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_CRATE_DECK), CB_GETCURSEL, 0, 0);
            char bufX[16]{}, bufY[16]{};
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_X), bufX, sizeof(bufX));
            GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_CRATE_Y), bufY, sizeof(bufY));
            int baseX = ClampInt(atoi(bufX), 0, 15);
            int baseY = ClampInt(atoi(bufY), 0, 31);

            for (int i = 0; i < CRATE_CATALOG_COUNT; i++) {
                const auto& entry = g_crateCatalog[i];
                unsigned int defExtra = (entry.subTypeMode == 1) ? 117 : ((entry.subTypeMode != 0) ? 1 : 0);
                int gx = (baseX + (i % 6)) & 0x0F;
                int gz = (baseY + (i / 6)) & 0x1F;
                EnqueueCommand({ CMD_SPAWN_CRATE, 0, entry.id, defExtra, gx, gz, deck, false, 0, 0, 0, i });
            }
        }
        else if ((id == IDC_COMBO_BUILD_CAT && code == CBN_SELCHANGE) ||
            (id == IDC_EDIT_BUILD_SEARCH && code == EN_CHANGE)) {
            RebuildClassicBuildVarList(hwnd, false);
        }
        else if (id == IDC_COMBO_BUILD_VAR && code == CBN_SELCHANGE) {
            SyncClassicBuildVarValueUI(hwnd);
        }
        else if (id == IDC_BTN_BUILD_APPLY && code == BN_CLICKED) {
            int sel = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_BUILD_VAR), CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_classicFilteredBuildIndices.size()) {
                auto& v = g_buildVars[g_classicFilteredBuildIndices[sel]];
                char buf[64]{};
                GetWindowTextA(GetDlgItem(hwnd, IDC_EDIT_BUILD_VAL), buf, sizeof(buf));
                if (!v.isFloat) *(int*)v.pValueAddr = atoi(buf);
                else            *(float*)v.pValueAddr = (float)atof(buf);
                SyncClassicBuildVarValueUI(hwnd);
            }
        }
        else if (id == IDC_BTN_BUILD_RESET && code == BN_CLICKED) {
            int sel = (int)SendMessageA(GetDlgItem(hwnd, IDC_COMBO_BUILD_VAR), CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_classicFilteredBuildIndices.size()) {
                auto& v = g_buildVars[g_classicFilteredBuildIndices[sel]];
                if (!v.isFloat) *(int*)v.pValueAddr = v.defaultInt;
                else            *(float*)v.pValueAddr = v.defaultFloat;
                SyncClassicBuildVarValueUI(hwnd);
            }
        }
        break;
    }

    case WM_CLOSE:
        SetMenuVisibility(false);
        return 0;
    }

    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

void CreateClassicMenuWindow(HMODULE hModule)
{
    WNDCLASSA wc{};
    wc.lpfnWndProc = ClassicMenuWndProc;
    wc.hInstance = hModule;
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = "StartopiaStandaloneCheatMenu";
    RegisterClassA(&wc);

    char windowTitle[160]{};
    sprintf_s(windowTitle, "Startopia Cheeseburger Menu - %s", g_offsets.versionLabel);

    g_menuHwnd = CreateWindowExA(
        (g_alwaysOnTop ? WS_EX_TOPMOST : 0) | WS_EX_TOOLWINDOW,
        "StartopiaStandaloneCheatMenu",
        windowTitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        35, 35, 545, 620,
        nullptr, nullptr, hModule, nullptr
    );

    SetMenuVisibility(g_menuVisible);
    if (g_menuVisible) UpdateWindow(g_menuHwnd);
}

// ==============================================================================
// External DirectX 11 + Dear ImGui Overlay Window (Used when UseImGUI=true)
// ==============================================================================
static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

void CreateRenderTarget()
{
    ID3D11Texture2D* pBackBuffer = nullptr;
    if (SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
        pBackBuffer->Release();
    }
}

void CleanupRenderTarget()
{
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

bool CreateDeviceD3D(HWND hWnd)
{
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
        &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags,
            featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
            &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    }
    if (FAILED(res)) return false;

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

LRESULT CALLBACK ImGuiOverlayWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE:
        SetMenuVisibility(false);
        return 0;
    }
    return DefWindowProcA(hWnd, msg, wParam, lParam);
}

void RenderImGuiMenuContents()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("Startopia Cheeseburger Menu", nullptr, flags);
    ImGui::PushTextWrapPos(0.0f);

    if (ImGui::Checkbox("Always on top", &g_alwaysOnTop)) {
        ApplyMenuAlwaysOnTop(g_alwaysOnTop);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("  |  Game Build: %s", g_offsets.versionLabel);
    ImGui::Separator();

    if (ImGui::BeginTabBar("CheeseburgerTabs")) {
        // --- TAB 0: Energy ---
        if (ImGui::BeginTabItem("Energy")) {
            ImGui::Spacing();
            ImGui::TextUnformatted("Direct Wallet Energy Controls (No Script Needed):");
            ImGui::Spacing();

            if (ImGui::Button("+50,000 Energy", ImVec2(164, 32))) {
                EnqueueCommand({ CMD_ADD_ENERGY, 50000, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::SameLine();
            if (ImGui::Button("+500,000 Energy", ImVec2(170, 32))) {
                EnqueueCommand({ CMD_ADD_ENERGY, 500000, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::SameLine();
            if (ImGui::Button("-50,000 Energy", ImVec2(164, 32))) {
                EnqueueCommand({ CMD_ADD_ENERGY, -50000, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }

            ImGui::Spacing();
            if (ImGui::Checkbox("Freeze current energy (income and expenses do not change it)", &g_freezeEnergy)) {
                SetEnergyFreeze(g_freezeEnergy);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            static int customEnergy = 100000;
            ImGui::TextUnformatted("Custom Energy Amount (Positive or Negative):");
            ImGui::SetNextItemWidth(285.0f);
            ImGui::InputInt("##CustomEnergy", &customEnergy, 10000, 50000);
            ImGui::SameLine();
            if (ImGui::Button("Apply Energy", ImVec2(218, 26)) && customEnergy != 0) {
                EnqueueCommand({ CMD_ADD_ENERGY, customEnergy, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }

            ImGui::EndTabItem();
        }

        // --- TAB 1: Peeps ---
        if (ImGui::BeginTabItem("Peeps")) {
            static int peepIdx = 9;
            static int peepDeck = 0;
            static int peepX = 6;
            static int peepY = 6;
            static int peepQty = 1;
            static bool peepRes = true;
            static int peepSkill = 5;
            static int peepDed = 5;
            static int peepLoy = 5;

            const char* deckLabels[] = {
                "Deck 0 - Sub Deck (Engineering / Cargo)",
                "Deck 1 - Leisure Deck",
                "Deck 2 - Bio Deck"
            };

            ImGui::Spacing();
            ImGui::TextUnformatted("Peep / Droid Species:");
            ImGui::SetNextItemWidth(510.0f);
            if (ImGui::BeginCombo("##PeepSpecies", g_peepCatalog[peepIdx].label)) {
                for (int i = 0; i < PEEP_CATALOG_COUNT; i++) {
                    bool isSelected = (peepIdx == i);
                    if (ImGui::Selectable(g_peepCatalog[i].label, isSelected)) {
                        peepIdx = i;
                        if (!g_peepCatalog[peepIdx].canBeResident) {
                            peepRes = false;
                        }
                    }
                    if (isSelected) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            ImGui::TextUnformatted("Target Deck:");
            ImGui::SetNextItemWidth(510.0f);
            ImGui::Combo("##PeepDeck", &peepDeck, deckLabels, 3);

            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Tile X:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(98.0f);
            ImGui::InputInt("##PeepX", &peepX);
            peepX = ClampInt(peepX, 0, 15);

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Tile Y:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(98.0f);
            ImGui::InputInt("##PeepY", &peepY);
            peepY = ClampInt(peepY, 0, 31);

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Qty:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(98.0f);
            ImGui::InputInt("##PeepQty", &peepQty);
            peepQty = ClampInt(peepQty, 1, 50);

            const auto& entry = g_peepCatalog[peepIdx];
            if (!entry.canBeResident) {
                peepRes = false;
                ImGui::BeginDisabled();
                ImGui::Checkbox("Resident (Hired Staff)", &peepRes);
                ImGui::EndDisabled();
            }
            else {
                ImGui::Checkbox("Resident (Hired Staff)", &peepRes);
            }

            ImGui::SetNextItemWidth(100.0f);
            ImGui::InputInt("Skill", &peepSkill);
            peepSkill = ClampInt(peepSkill, 0, 5);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(100.0f);
            ImGui::InputInt("Dedication", &peepDed);
            peepDed = ClampInt(peepDed, 0, 5);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(100.0f);
            ImGui::InputInt("Loyalty", &peepLoy);
            peepLoy = ClampInt(peepLoy, 0, 5);

            ImGui::Spacing();
            if (ImGui::Button("Spawn Peep(s) Now (Paced Grid)", ImVec2(510, 34))) {
                bool isResident = entry.canBeResident && peepRes;
                for (int i = 0; i < peepQty; i++) {
                    int spawnX = (peepX + (i % 6)) & 0x0F;
                    int spawnY = (peepY + (i / 6)) & 0x1F;
                    EnqueueCommand({
                        CMD_SPAWN_PEEP, 0, entry.id, 0,
                        spawnX, spawnY, peepDeck,
                        isResident,
                        (unsigned char)peepSkill,
                        (unsigned char)peepDed,
                        (unsigned char)peepLoy,
                        i
                        });
                }
            }

            // --- Station Population Census (15s auto-refresh + manual Refresh button) ---
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f), "Station Population Census (Refreshes every 15s):");
            ImGui::SameLine(375.0f);
            if (ImGui::SmallButton("Refresh Counts##Peep")) {
                EnqueueCommand({ CMD_REFRESH_CENSUS, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::BulletText("Selected Species (%s): %d Residents | %d Visitors",
                entry.label,
                g_livePeepResidentCounts[entry.id],
                g_livePeepVisitorCounts[entry.id]);
            ImGui::BulletText("Station-Wide Total: %d Residents | %d Visitors",
                g_totalLiveResidents,
                g_totalLiveVisitors);

            // --- Auto-Maintain Target Controls (Peeps) ---
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.65f, 1.0f, 0.70f, 1.0f),
                entry.canBeResident
                ? "Auto-Maintain Residents (Automatically hires replacements):"
                : "Auto-Maintain Entities (Non-hireable species):");

            bool curMaintainEnabled = false;
            int curMaintainTarget = 0;
            {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                curMaintainEnabled = g_peepMaintainRules[entry.id].enabled;
                curMaintainTarget = g_peepMaintainRules[entry.id].targetCount;
            }

            auto ApplyImGuiPeepStep = [&](int delta, bool toggleMode, bool newState) {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                auto& rule = g_peepMaintainRules[entry.id];
                rule.localX = peepX;
                rule.localZ = peepY;
                rule.deck = peepDeck;
                rule.resident = entry.canBeResident;
                rule.skill = (unsigned char)peepSkill;
                rule.dedication = (unsigned char)peepDed;
                rule.loyalty = (unsigned char)peepLoy;

                if (delta != 0) {
                    rule.targetCount = ClampInt(rule.targetCount + delta, 0, 999);
                    rule.enabled = (rule.targetCount > 0);
                }
                else if (toggleMode) {
                    rule.enabled = newState;
                    if (rule.enabled && rule.targetCount == 0) rule.targetCount = 1;
                }
                g_forceCensusRefresh = true;
                };

            if (ImGui::Checkbox("Maintain Target##Peep", &curMaintainEnabled)) {
                ApplyImGuiPeepStep(0, true, curMaintainEnabled);
            }
            ImGui::SameLine();
            ImGui::Text("Target: %d (Max 999)", curMaintainTarget);
            ImGui::SameLine(325.0f);
            if (ImGui::Button("-10##P", ImVec2(42, 0))) ApplyImGuiPeepStep(-10, false, false);
            ImGui::SameLine();
            if (ImGui::Button("-1##P", ImVec2(38, 0))) ApplyImGuiPeepStep(-1, false, false);
            ImGui::SameLine();
            if (ImGui::Button("+1##P", ImVec2(38, 0))) ApplyImGuiPeepStep(1, false, false);
            ImGui::SameLine();
            if (ImGui::Button("+10##P", ImVec2(42, 0))) ApplyImGuiPeepStep(10, false, false);

            if (ImGui::Button("Clear All Peep Maintain Rules", ImVec2(510, 24))) {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                for (int i = 0; i < 24; i++) {
                    g_peepMaintainRules[i].enabled = false;
                    g_peepMaintainRules[i].targetCount = 0;
                }
            }
            if (ImGui::Button("Save Peep Maintain Rules to INI", ImVec2(510, 24))) {
                SaveAutoMaintainToIni();
            }
            ImGui::TextWrapped(
                "Writes the current peep and crate maintain rules to the plugin INI. "
                "The mod loads them at the next game start.");

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.30f, 1.0f),
                "Disclaimer: Peep counting & auto-maintain are in active development and may produce undesirable results.");

            ImGui::EndTabItem();
        }

        // --- TAB 2: Crates ---
        if (ImGui::BeginTabItem("Crates")) {
            static int crateIdx = 5;
            static int crateSubIdx = 0;
            static int crateDeck = 0;
            static int crateX = 8;
            static int crateY = 6;
            static int crateQty = 1;

            const char* deckLabels[] = {
                "Deck 0 - Sub Deck (Engineering / Cargo)",
                "Deck 1 - Leisure Deck",
                "Deck 2 - Bio Deck"
            };

            ImGui::Spacing();
            ImGui::TextUnformatted("Crate / Portable Type (Alphabetical):");
            ImGui::SetNextItemWidth(510.0f);
            if (ImGui::BeginCombo("##CrateType", g_crateCatalog[crateIdx].label)) {
                for (int i = 0; i < CRATE_CATALOG_COUNT; i++) {
                    bool isSelected = (crateIdx == i);
                    if (ImGui::Selectable(g_crateCatalog[i].label, isSelected)) {
                        crateIdx = i;
                        crateSubIdx = 0;
                    }
                    if (isSelected) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            const auto& entry = g_crateCatalog[crateIdx];
            unsigned int extraVal = 0;

            ImGui::TextUnformatted("Crate Sub-Type (Hardplan, Furniture, Droid, Tech):");
            ImGui::SetNextItemWidth(510.0f);
            if (entry.subTypeMode == 0) {
                ImGui::BeginDisabled();
                if (ImGui::BeginCombo("##CrateSub", "N/A - Standard Crate (Extra = 0)")) {
                    ImGui::EndCombo();
                }
                ImGui::EndDisabled();
            }
            else if (entry.subTypeMode == 1) {
                if (crateSubIdx >= TECH_THEORY_COUNT) crateSubIdx = 0;
                if (ImGui::BeginCombo("##CrateSub", g_techTheoryCatalog[crateSubIdx].label)) {
                    for (int i = 0; i < TECH_THEORY_COUNT; i++) {
                        if (ImGui::Selectable(g_techTheoryCatalog[i].label, crateSubIdx == i)) crateSubIdx = i;
                    }
                    ImGui::EndCombo();
                }
                extraVal = g_techTheoryCatalog[crateSubIdx].id;
            }
            else if (entry.subTypeMode == 2) {
                if (crateSubIdx >= PEEP_CATALOG_COUNT) crateSubIdx = 0;
                if (ImGui::BeginCombo("##CrateSub", g_peepCatalog[crateSubIdx].label)) {
                    for (int i = 0; i < PEEP_CATALOG_COUNT; i++) {
                        if (ImGui::Selectable(g_peepCatalog[i].label, crateSubIdx == i)) crateSubIdx = i;
                    }
                    ImGui::EndCombo();
                }
                extraVal = g_peepCatalog[crateSubIdx].id;
            }
            else if (entry.subTypeMode == 3) {
                if (crateSubIdx >= ROOM_PLAN_COUNT) crateSubIdx = 0;
                if (ImGui::BeginCombo("##CrateSub", g_roomPlanCatalog[crateSubIdx].label)) {
                    for (int i = 0; i < ROOM_PLAN_COUNT; i++) {
                        if (ImGui::Selectable(g_roomPlanCatalog[i].label, crateSubIdx == i)) crateSubIdx = i;
                    }
                    ImGui::EndCombo();
                }
                extraVal = g_roomPlanCatalog[crateSubIdx].id;
            }
            else if (entry.subTypeMode == 4) {
                if (crateSubIdx >= FURN_PLAN_COUNT) crateSubIdx = 0;
                if (ImGui::BeginCombo("##CrateSub", g_furniturePlanCatalog[crateSubIdx].label)) {
                    for (int i = 0; i < FURN_PLAN_COUNT; i++) {
                        if (ImGui::Selectable(g_furniturePlanCatalog[i].label, crateSubIdx == i)) crateSubIdx = i;
                    }
                    ImGui::EndCombo();
                }
                extraVal = g_furniturePlanCatalog[crateSubIdx].id;
            }

            ImGui::TextUnformatted("Fallback Deck (Routes directly to Cargo Bay if built):");
            ImGui::SetNextItemWidth(510.0f);
            ImGui::Combo("##CrateDeck", &crateDeck, deckLabels, 3);

            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Tile X:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(98.0f);
            ImGui::InputInt("##CrateX", &crateX);
            crateX = ClampInt(crateX, 0, 15);

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Tile Y:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(98.0f);
            ImGui::InputInt("##CrateY", &crateY);
            crateY = ClampInt(crateY, 0, 31);

            ImGui::SameLine(0.0f, 14.0f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Qty:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(98.0f);
            ImGui::InputInt("##CrateQty", &crateQty);
            crateQty = ClampInt(crateQty, 1, 50);

            ImGui::Spacing();
            if (ImGui::Button("Spawn Crate(s) Now", ImVec2(251, 34))) {
                for (int i = 0; i < crateQty; i++) {
                    int spawnX = (crateX + (i % 6)) & 0x0F;
                    int spawnY = (crateY + (i / 6)) & 0x1F;
                    EnqueueCommand({
                        CMD_SPAWN_CRATE, 0, entry.id, extraVal,
                        spawnX, spawnY, crateDeck,
                        false, 0, 0, 0, i
                        });
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Spawn All 17 Types", ImVec2(251, 34))) {
                for (int i = 0; i < CRATE_CATALOG_COUNT; i++) {
                    const auto& cEntry = g_crateCatalog[i];
                    unsigned int defExtra = (cEntry.subTypeMode == 1) ? 117 : ((cEntry.subTypeMode != 0) ? 1 : 0);
                    int gx = (crateX + (i % 6)) & 0x0F;
                    int gz = (crateY + (i / 6)) & 0x1F;
                    EnqueueCommand({ CMD_SPAWN_CRATE, 0, cEntry.id, defExtra, gx, gz, crateDeck, false, 0, 0, 0, i });
                }
            }

            // --- Station Cargo Inventory (15s auto-refresh + manual Refresh button) ---
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.45f, 0.88f, 1.0f, 1.0f),
                "Station Cargo Inventory (15s Refresh | Deck Spawn):");
            ImGui::SameLine(405.0f);
            if (ImGui::SmallButton("Refresh##Crate")) {
                EnqueueCommand({ CMD_REFRESH_CENSUS, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::BulletText("Selected Crate (%s): %d on station (Station Total Crates: %d)",
                entry.label,
                g_liveCrateCounts[entry.id],
                g_totalLiveCrates);

            if (entry.id == 15 && extraVal >= 1 && extraVal < 45) {
                ImGui::BulletText("Selected Hardplan Sub-Type: %d on station", g_liveHardplanSubCounts[extraVal]);
            }
            else if (entry.id == 5 && extraVal >= 1 && extraVal < 165) {
                ImGui::BulletText("Selected Tech Theory Sub-Type: %d on station", g_liveTechSubCounts[extraVal]);
            }

            // --- Auto-Maintain Target Controls (Standard Crates) ---
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            bool canMaintain = (entry.subTypeMode == 0);
            ImGui::TextColored(ImVec4(0.65f, 1.0f, 0.70f, 1.0f),
                canMaintain
                ? "Auto-Maintain Standard Crates (Routes to Cargo Bay if built):"
                : "Auto-Maintain Crates (Disabled for sub-type crates):");

            bool curCrateEnabled = false;
            int curCrateTarget = 0;
            if (canMaintain) {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                curCrateEnabled = g_crateMaintainRules[entry.id].enabled;
                curCrateTarget = g_crateMaintainRules[entry.id].targetCount;
            }

            auto ApplyImGuiCrateStep = [&](int delta, bool toggleMode, bool newState) {
                if (!canMaintain) return;
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                auto& rule = g_crateMaintainRules[entry.id];
                rule.localX = crateX;
                rule.localZ = crateY;
                rule.deck = crateDeck;

                if (delta != 0) {
                    rule.targetCount = ClampInt(rule.targetCount + delta, 0, 999);
                    rule.enabled = (rule.targetCount > 0);
                }
                else if (toggleMode) {
                    rule.enabled = newState;
                    if (rule.enabled && rule.targetCount == 0) rule.targetCount = 1;
                }
                g_forceCensusRefresh = true;
                };

            if (!canMaintain) ImGui::BeginDisabled();
            if (ImGui::Checkbox("Maintain Target##Crate", &curCrateEnabled)) {
                ApplyImGuiCrateStep(0, true, curCrateEnabled);
            }
            ImGui::SameLine();
            ImGui::Text("Target: %d (Max 999)", curCrateTarget);
            ImGui::SameLine(325.0f);
            if (ImGui::Button("-10##C", ImVec2(42, 0))) ApplyImGuiCrateStep(-10, false, false);
            ImGui::SameLine();
            if (ImGui::Button("-1##C", ImVec2(38, 0))) ApplyImGuiCrateStep(-1, false, false);
            ImGui::SameLine();
            if (ImGui::Button("+1##C", ImVec2(38, 0))) ApplyImGuiCrateStep(1, false, false);
            ImGui::SameLine();
            if (ImGui::Button("+10##C", ImVec2(42, 0))) ApplyImGuiCrateStep(10, false, false);
            if (!canMaintain) ImGui::EndDisabled();

            if (ImGui::Button("Clear All Crate Maintain Rules", ImVec2(510, 24))) {
                std::lock_guard<std::mutex> lock(g_maintainMutex);
                for (int i = 0; i < 18; i++) {
                    g_crateMaintainRules[i].enabled = false;
                    g_crateMaintainRules[i].targetCount = 0;
                }
            }
            if (ImGui::Button("Save Crate Maintain Rules to INI", ImVec2(510, 24))) {
                SaveAutoMaintainToIni();
            }

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.30f, 1.0f),
                "Disclaimer: Crate auto-maintain is in active development and may produce undesirable results.");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.65f, 1.0f, 0.70f, 1.0f),
                "Damaged Goods Cleanup:");
            if (ImGui::Button("Remove all damaged goods crates", ImVec2(510, 28))) {
                EnqueueCommand({ CMD_REMOVE_DAMAGED_CRATES, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::TextWrapped("Finds every damaged goods crate on all decks and segments and removes it. "
                "Ownership is ignored. One crate is removed every 0.1 s.");

            ImGui::EndTabItem();
        }

        // --- TAB 3: Build Changers ---
        if (ImGui::BeginTabItem("Build Changers")) {
            EnsureBuildVarsLoaded();

            static int selectedCat = 0;
            static char searchBuf[64] = "";

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.30f, 1.0f),
                "Warning: Adjusting build changer settings may cause unwanted engine behavior.");
            ImGui::Spacing();

            ImGui::SetNextItemWidth(220.0f);
            ImGui::Combo("##BuildCat", &selectedCat, g_buildCategoryNames, BUILD_CATEGORY_COUNT);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(282.0f);
            ImGui::InputTextWithHint("##BuildSearch", "Search variable name...", searchBuf, sizeof(searchBuf));

            ImGui::Spacing();
            if (ImGui::Button("Reset Visible to Defaults", ImVec2(372, 24))) {
                for (auto& v : g_buildVars) {
                    if (!MatchesBuildFilter(v, selectedCat, searchBuf)) continue;
                    if (v.isFloat) *(float*)v.pValueAddr = v.defaultFloat;
                    else           *(int*)v.pValueAddr = v.defaultInt;
                }
                LogMsg("[BUILD-VARS] Reset filtered build changers to defaults.\n");
            }
            ImGui::SameLine();
            if (ImGui::Button("Refresh List", ImVec2(130, 24))) {
                EnsureBuildVarsLoaded(true);
            }

            ImGui::Separator();
            ImGui::BeginChild("BuildVarsScroll", ImVec2(0, 380), false);

            int shownCount = 0;
            for (size_t i = 0; i < g_buildVars.size(); i++) {
                auto& v = g_buildVars[i];
                if (!MatchesBuildFilter(v, selectedCat, searchBuf)) continue;
                shownCount++;

                ImGui::PushID((int)i);
                ImGui::TextColored(
                    v.isFloat ? ImVec4(0.55f, 0.85f, 1.0f, 1.0f) : ImVec4(0.65f, 1.0f, 0.70f, 1.0f),
                    "%s", v.name.c_str());

                if (!v.isFloat) {
                    int curVal = *(int*)v.pValueAddr;
                    ImGui::SetNextItemWidth(300.0f);
                    if (ImGui::SliderInt("##Sld", &curVal, v.minInt, v.maxInt)) {
                        *(int*)v.pValueAddr = curVal;
                    }
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(122.0f);
                    if (ImGui::InputInt("##Box", &curVal, 0, 0)) {
                        *(int*)v.pValueAddr = curVal;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Reset", ImVec2(60, 0))) {
                        *(int*)v.pValueAddr = v.defaultInt;
                    }
                }
                else {
                    float curVal = *(float*)v.pValueAddr;
                    ImGui::SetNextItemWidth(300.0f);
                    if (ImGui::SliderFloat("##Sld", &curVal, v.minFloat, v.maxFloat, "%.4f")) {
                        *(float*)v.pValueAddr = curVal;
                    }
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(122.0f);
                    if (ImGui::InputFloat("##Box", &curVal, 0.0f, 0.0f, "%.4f")) {
                        *(float*)v.pValueAddr = curVal;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Reset", ImVec2(60, 0))) {
                        *(float*)v.pValueAddr = v.defaultFloat;
                    }
                }
                ImGui::Separator();
                ImGui::PopID();
            }

            if (shownCount == 0) {
                ImGui::TextDisabled(g_buildVars.empty()
                    ? "Load into a mission or sandbox map to index Build Changers."
                    : "No Build Changers match the current category/search filter.");
            }

            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- TAB: Moods ---
        if (ImGui::BeginTabItem("Moods")) {
            static int moodValues[PEEP_MOOD_COUNT] = { 10000, 10000, 10000, 10000, 10000, 10000, 10000, 10000, 0 };
            static int moodTarget = 0;      // 0 = residents, 1 = visitors, 2 = one Peep
            static int moodPeepSel = 0;

            ImGui::TextUnformatted("Set the nine Peep moods (0 = empty, 10000 = full):");
            ImGui::Spacing();

            for (int i = 0; i < PEEP_MOOD_COUNT; i++) {
                ImGui::SetNextItemWidth(330.0f);
                ImGui::SliderInt(g_moodLabels[i], &moodValues[i], 0, PEEP_MOOD_MAX);
            }

            ImGui::Spacing();
            if (ImGui::Button("All full (happy)", ImVec2(150, 26))) {
                for (int i = 0; i < PEEP_MOOD_COUNT; i++) moodValues[i] = PEEP_MOOD_MAX;
                moodValues[8] = 0; // Drunkness: 0 = sober
            }
            ImGui::SameLine();
            if (ImGui::Button("All empty", ImVec2(110, 26))) {
                for (int i = 0; i < PEEP_MOOD_COUNT; i++) moodValues[i] = 0;
            }
            ImGui::SameLine();
            if (ImGui::Button("Sober", ImVec2(80, 26))) {
                moodValues[8] = 0;
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::TextUnformatted("Who do the moods apply to?");
            ImGui::RadioButton("All residents", &moodTarget, 0);
            ImGui::SameLine();
            ImGui::RadioButton("All visitors", &moodTarget, 1);
            ImGui::SameLine();
            ImGui::RadioButton("One Peep", &moodTarget, 2);

            if (moodTarget == 2) {
                if (ImGui::Button("Refresh Peep list", ImVec2(160, 26))) {
                    EnqueueCommand({ CMD_REFRESH_CENSUS, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%d Peep(s) on the station", g_moodPeepListCount);

                if (g_moodPeepListCount <= 0) {
                    ImGui::TextDisabled("No Peeps found yet. Load a map, then click Refresh Peep list.");
                }
                else {
                    if (moodPeepSel < 0 || moodPeepSel >= g_moodPeepListCount) moodPeepSel = 0;

                    char preview[96]{};
                    sprintf_s(preview, "%s (%s)",
                        PeepSpeciesLabel(g_moodPeepList[moodPeepSel].species),
                        g_moodPeepList[moodPeepSel].resident ? "Resident" : "Visitor");

                    ImGui::SetNextItemWidth(330.0f);
                    if (ImGui::BeginCombo("##MoodPeepCombo", preview)) {
                        for (int i = 0; i < g_moodPeepListCount; i++) {
                            char item[96]{};
                            sprintf_s(item, "%s (%s)##MoodPeep%d",
                                PeepSpeciesLabel(g_moodPeepList[i].species),
                                g_moodPeepList[i].resident ? "Resident" : "Visitor", i);
                            if (ImGui::Selectable(item, i == moodPeepSel)) moodPeepSel = i;
                        }
                        ImGui::EndCombo();
                    }
                }
            }

            ImGui::Spacing();
            DWORD selPeep = (moodPeepSel >= 0 && moodPeepSel < g_moodPeepListCount)
                ? g_moodPeepList[moodPeepSel].ptr : 0;

            if (ImGui::Button("Apply moods now", ImVec2(170, 32))) {
                ModCommand c{};
                c.type = CMD_SET_MOODS;
                c.id = (unsigned int)moodTarget;
                c.extraData = (moodTarget == 2) ? selPeep : 0;
                for (int i = 0; i < PEEP_MOOD_COUNT; i++) c.moodValues[i] = moodValues[i];
                EnqueueCommand(c);

                if (g_moodLockEnabled) {
                    g_moodLockTarget = moodTarget;
                    g_moodLockPeep = (moodTarget == 2) ? selPeep : 0;
                    for (int i = 0; i < PEEP_MOOD_COUNT; i++) g_moodLockValues[i] = moodValues[i];
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Read values", ImVec2(140, 32))) {
                ModCommand c{};
                c.type = CMD_READ_MOODS;
                c.id = (unsigned int)moodTarget;
                c.extraData = (moodTarget == 2) ? selPeep : 0;
                EnqueueCommand(c);
            }

            if (g_moodReadReady) {
                g_moodReadReady = false;
                for (int i = 0; i < PEEP_MOOD_COUNT; i++) moodValues[i] = g_moodReadValues[i];
            }

            ImGui::Spacing();
            if (ImGui::Checkbox("Keep these moods applied", &g_moodLockEnabled)) {
                if (g_moodLockEnabled) {
                    g_moodLockTarget = moodTarget;
                    g_moodLockPeep = (moodTarget == 2) ? selPeep : 0;
                    for (int i = 0; i < PEEP_MOOD_COUNT; i++) g_moodLockValues[i] = moodValues[i];
                    g_moodLockTickMs = 0;
                }
            }

            ImGui::SameLine();
            ImGui::TextUnformatted("Rate:");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130.0f);
            int rateIdx = MoodRateIndex(g_moodLockIntervalMs);
            if (ImGui::BeginCombo("##MoodKeepRate", kMoodRateLabels[rateIdx])) {
                for (int i = 0; i < MOOD_RATE_COUNT; i++) {
                    if (ImGui::Selectable(kMoodRateLabels[i], i == rateIdx)) {
                        g_moodLockIntervalMs = kMoodRates[i];
                        g_moodLockTickMs = 0;
                        LogMsg("[MOODS] Keep rate set to %u ms\n", g_moodLockIntervalMs);
                    }
                }
                ImGui::EndCombo();
            }

            ImGui::Spacing();
            ImGui::TextWrapped(
                "The game changes Peep moods all the time, so one press may fade in seconds. "
                "Tick Keep these moods applied to hold the values. Set how often it rewrites "
                "them with the list next to the box. 3 s is the safe default; 1 s is faster but "
                "may make a large station slow. Drunkness at 0 is sober. "
                "The mood list uses the same nine attributes and the same order as moods.txt: "
                "mind, body, soul, love, nourishment, sleep, fun, toilet, drunkness. "
                "Scutters (droids) are skipped. Works on all detected game builds.");

            ImGui::EndTabItem();
        }

        // --- TAB 4: Misc ---
        if (ImGui::BeginTabItem("Misc")) {
            ImGui::Spacing();
            if (ImGui::Button("Unlock all tech", ImVec2(510, 36))) {
                EnqueueCommand({ CMD_UNLOCK_ALL_TECH, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::TextWrapped(
                "Discovers @alltech (all theories & blueprints). Note: Avoid using "
                "during the Turakken research mission unless you want an instant win.");
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.30f, 1.0f),
                "Warning: Modifying tech or simulation states may cause unwanted engine behavior.");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (g_offsets.segFromScratchCost == 0) {
                ImGui::TextDisabled("Zero-cost new segments: not supported on this game build (address unknown).");
            }
            else {
                ImGui::Checkbox("Zero-cost new segments", &g_zeroSegmentCost);
                ImGui::TextWrapped(
                    "Sets the build changer seg_from_scratch_cost to 0, so new and repaired "
                    "segments cost no energy. The game may reset the price on mission events; "
                    "the mod writes 0 again. Clear the box to put the old price back.");
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Checkbox("Faster plant growth (biodeck trees)", &g_fastPlantGrowth)) {
                SetFastPlantGrowth(g_fastPlantGrowth);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(120.0f);
            int growthMult = g_plantGrowthMultiplier;
            if (ImGui::InputInt("Speed (1-10x)##PlantGrowth", &growthMult, 1, 1)) {
                g_plantGrowthMultiplier = ClampInt(growthMult, 1, 10);
                if (g_fastPlantGrowth) SetFastPlantGrowth(true);
            }
            if (g_plantGrowthMultiplier < 1) g_plantGrowthMultiplier = 1;
            if (g_plantGrowthMultiplier > 10) g_plantGrowthMultiplier = 10;
            ImGui::TextWrapped(
                "Hooks the tree growth update (Tree.cpp) and makes each growth step faster, "
                "so growing trees on the biodeck reach full size sooner. Set the speed to 1 for "
                "normal growth, or up to 10 for the fastest. Clear the box to turn the hook off. "
                "Works on all detected game builds.");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button("Harvest all trees on the biodeck", ImVec2(510, 34))) {
                EnqueueCommand({ CMD_HARVEST_ALL_TREES, 0, 0, 0, 0, 0, 0, false, 0, 0, 0, 0 });
            }
            ImGui::TextWrapped(
                "Harvests every plant on the biodeck. The game drops each plant's resources as "
                "crates. It works through the plants one at a time, so the game does not get "
                "flooded with crates. Works on all detected game builds.");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Checkbox("Disable crate rot", &g_disableCrateRot)) {
                LogMsg("[ROT] Disable crate rot = %d\n", g_disableCrateRot ? 1 : 0);
                ApplyCrateRotFreeze();
            }
            ImGui::TextWrapped(
                "Stops crate rot by hooking the game's rot function, so crates never "
                "go rotten. Works on all detected game builds.");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button("Save Misc options to INI", ImVec2(510, 26))) {
                SaveMiscOptionsToIni();
            }
            ImGui::TextWrapped(
                "Writes the Misc tab boxes and the plant growth speed to the plugin INI. "
                "The mod loads them at the next game start.");

            ImGui::EndTabItem();
        }

        // --- TAB 5: Help/About ---
        if (ImGui::BeginTabItem("Help/About")) {
            ImGui::Spacing();
            ImGui::TextUnformatted("Startopia Cheeseburger Menu v1.5.3 (Plugin Edition)");
            ImGui::TextDisabled("Build Date: 12/09/2026  |  Game: %s", g_offsets.versionLabel);
            ImGui::TextDisabled("Powered by Dear ImGui & MinHook  |  Dedicated to Chris Nelson.");
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::BulletText("[%s] : Show / Hide this Menu Overlay", g_config.hotkeyName);
            ImGui::BulletText("INI File : plugins\\StartopiaCheeseburger.ini (auto-generated)");
            ImGui::BulletText("Decks : 0 = Sub Deck | 1 = Leisure | 2 = Bio");
            ImGui::BulletText("Station Census : Refreshes every 15s (or click Refresh)");
            ImGui::BulletText("Crate Spawn : Drops crates on your chosen Tile X / Tile Y / Deck");
            ImGui::Spacing();
            ImGui::TextWrapped(
                "Note: Peep and crate auto-maintain features are in active development "
                "and may yield undesirable results.");
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::PopTextWrapPos();
    ImGui::End();
}

void RunImGuiWindowLoop(HMODULE hModule)
{
    WNDCLASSEXA wc{
        sizeof(WNDCLASSEXA), CS_CLASSDC, ImGuiOverlayWndProc, 0L, 0L,
        hModule, nullptr, nullptr, nullptr, nullptr,
        "StartopiaImGuiCheeseburgerMenu", nullptr
    };
    RegisterClassExA(&wc);

    g_menuHwnd = CreateWindowExA(
        (g_alwaysOnTop ? WS_EX_TOPMOST : 0) | WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        "Startopia Cheeseburger Menu",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        35, 35, 545, 620,
        nullptr, nullptr, wc.hInstance, nullptr
    );

    if (!CreateDeviceD3D(g_menuHwnd)) {
        CleanupDeviceD3D();
        UnregisterClassA(wc.lpszClassName, wc.hInstance);
        LogMsg("[ERROR] DX11 Init failed for ImGui menu; falling back to Classic Win32 UI.\n");
        CreateClassicMenuWindow(hModule);

        MSG msg{};
        while (true) {
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
            if (GetAsyncKeyState(g_config.hotkeyVK) & 1) {
                SetMenuVisibility(!g_menuVisible);
            }
            Sleep(20);
        }
        return;
    }

    SetMenuVisibility(g_menuVisible);
    if (g_menuVisible) UpdateWindow(g_menuHwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    ImGui::StyleColorsDark();

    ImGui_ImplWin32_Init(g_menuHwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    const float clearColor[4] = { 0.10f, 0.10f, 0.12f, 1.00f };
    MSG msg{};

    while (true) {
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }

        if (GetAsyncKeyState(g_config.hotkeyVK) & 1) {
            SetMenuVisibility(!g_menuVisible);
        }

        if (g_menuVisible && g_pd3dDevice != nullptr) {
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            RenderImGuiMenuContents();

            ImGui::Render();
            g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
            g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clearColor);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

            g_pSwapChain->Present(1, 0);
        }
        else {
            Sleep(25);
        }
    }
}

// ==============================================================================
// Background Initialization & Menu Message Pump Thread
// ==============================================================================
DWORD WINAPI MainThread(LPVOID lpReserved)
{
    HMODULE hModule = (HMODULE)lpReserved;
    Sleep(1000);

    if (g_config.toggleConsole && !SP_IsConsoleEnabled()) {
        AllocConsole();
        FILE* f = nullptr;
        freopen_s(&f, "CONOUT$", "w", stdout);
    }

    if (g_config.outputCrashLog && !SP_LogAvailable()) {
        char logPath[MAX_PATH]{};
        ResolvePluginDirPath("mod_crash.log", logPath, sizeof(logPath));
        fopen_s(&g_logFile, logPath, "w");
    }

    AddVectoredExceptionHandler(1, GlobalVectoredCrashHandler);

    g_baseAddress = (DWORD)GetModuleHandle(NULL);
    LogMsg("Startopia Base Address: 0x%08X\n", g_baseAddress);
    DetectGameVersion();

    LogMsg("Loaded INI (%s): ToggleConsole=%d | UseImGUI=%d | Hotkey=%s (0x%02X) | OutputCrashLog=%d | ShowMenuOnStart=%d\n",
        g_iniPath,
        g_config.toggleConsole ? 1 : 0,
        g_config.useImGUI ? 1 : 0,
        g_config.hotkeyName, g_config.hotkeyVK,
        g_config.outputCrashLog ? 1 : 0,
        g_config.showMenuOnStart ? 1 : 0);

    if (g_offsets.deductEnergy != 0 &&
        (MH_Initialize() == MH_OK || MH_Initialize() == MH_ERROR_ALREADY_INITIALIZED)) {
        void* pTargetDeduct = (void*)(g_baseAddress + g_offsets.deductEnergy);
        if (MH_CreateHook(pTargetDeduct, reinterpret_cast<LPVOID>(&HookedDeductEnergy), reinterpret_cast<LPVOID*>(&pOriginalDeductEnergy)) == MH_OK &&
            MH_EnableHook(pTargetDeduct) == MH_OK) {
            LogMsg("Hooked DeductEnergy at 0x%p\n", pTargetDeduct);
        }
        else {
            LogMsg("[WARN] Failed to hook DeductEnergy.\n");
        }
    }

    InstallTreeGrowthHook();

    if (g_gameHwnd == nullptr) {
        for (int attempt = 0; attempt < 40 && g_gameHwnd == nullptr; attempt++) {
            g_gameHwnd = FindStartopiaMainWindow();
            if (g_gameHwnd == nullptr) Sleep(250);
        }
    }

    if (g_gameHwnd != nullptr) {
        if (pOriginalGameWndProc == nullptr) {
            pOriginalGameWndProc = (WNDPROC)SetWindowLongPtrA(g_gameHwnd, GWLP_WNDPROC, (LONG_PTR)SubclassGameWndProc);
            SetTimer(g_gameHwnd, GAME_QUEUE_TIMER_ID, 100, nullptr);
            SetTimer(g_gameHwnd, GAME_CENSUS_TIMER_ID, CENSUS_REFRESH_MS, nullptr);
            SetTimer(g_gameHwnd, GAME_FREEZE_TIMER_ID, 10, nullptr);
        }
        LogMsg("Attached paced command queue (100ms) & census timer (15s) to HWND: 0x%p\n", g_gameHwnd);
    }
    else {
        LogMsg("[ERROR] Could not locate Startopia main window handle!\n");
    }

    LogMsg("Startopia Cheeseburger Menu Plugin ready! Press [%s] to toggle visibility.\n", g_config.hotkeyName);
    SP_LogSetStatus("CheeseburgerMenu", "ready");

    if (g_config.useImGUI) {
        RunImGuiWindowLoop(hModule);
    }
    else {
        CreateClassicMenuWindow(hModule);
        MSG msg{};
        while (true) {
            while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }

            if (GetAsyncKeyState(g_config.hotkeyVK) & 1) {
                SetMenuVisibility(!g_menuVisible);
            }

            Sleep(20);
        }
    }

    return 0;
}

// ==============================================================================
// Guard Against Dual-Load on Stub Launchers (When a sibling .icd executable exists)
// ==============================================================================
bool IsStubLauncherProcess()
{
    char exePath[MAX_PATH]{};
    if (GetModuleFileNameA(nullptr, exePath, MAX_PATH) == 0) return false;

    size_t len = strlen(exePath);
    if (len > 4 && _stricmp(exePath + len - 4, ".exe") == 0) {
        char icdPath[MAX_PATH]{};
        strncpy_s(icdPath, exePath, len - 4);
        icdPath[len - 4] = '\0';
        strcat_s(icdPath, ".icd");
        if (GetFileAttributesA(icdPath) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }
    return false;
}

static HMODULE g_hSelfModule = nullptr;

static void InitCheeseburgerPlugin(HMODULE hModule)
{
    if (g_pluginInitialized) return;
    g_pluginInitialized = true;

    if (!IsStubLauncherProcess()) {
        LoadOrCreateIniConfig();
        CreateThread(nullptr, 0, MainThread, hModule, 0, nullptr);
    }
}

extern "C" __declspec(dllexport) void InitializeASI()
{
    InitCheeseburgerPlugin(g_hSelfModule);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        InitCheeseburgerPlugin(hModule);
    }
    return TRUE;
}

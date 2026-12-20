#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include "..\..\Shared\MinHook.h"

// ==============================================================================
// Per-Build Engine Addresses (Startopia 1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug, 1.02)
// ==============================================================================
// Every value below was read from the build's own Ghidra dump and then confirmed
// against the bytes of the build's exe (tools/verify_quicksandbox_addresses.py).
// The base behaviour is identical on every build: at the main menu (after the
// apology screen) load a profile, set the sandbox mission, clear the frontend
// flag and let the menu state machine switch into the station.
struct GameOffsets {
    const char* versionLabel;
    uint32_t timestamp;
    uint32_t sizeOfImage;

    uintptr_t menuEnterInit;    // void __fastcall (void* pMenu): main menu init after apology
    uintptr_t menuDispatch;     // void __fastcall (void* pMenu): menu state machine (case 0xb/0xc)
    uintptr_t initMission;      // void __thiscall (void* pStruct, short id, int flag); 0 = build has none
    uintptr_t missionIdGlobal;  // int mission id read by the mission start path (1.00); 0 = unused
    uintptr_t missionStruct;    // live mission descriptor; 0 = unused
    uintptr_t engineNew;        // void* __fastcall (uint size)
    uintptr_t engineFree;       // void __cdecl (void* ptr)
    uintptr_t profileCtor;      // void* __thiscall (void* pMem, const char* name)
    uintptr_t profileSave;      // void __fastcall (void* pProfile)
    uint32_t  profileSize;      // bytes to allocate for a profile (0x186 on 1.00, 0x18A elsewhere)
    uintptr_t startupFlags;     // global flag word; bit 1 (0x2) is the frontend/sandbox flag
    uintptr_t activeProfile;    // global profile pointer

    // Fallback for repacked exes whose PE TimeDateStamp differs from the stock
    // one: 16 bytes inside menuEnterInit, relative to the function start.
    uint32_t sigOffset;
    uint8_t  sig[16];
};

// Retail 1.00 (TimeDateStamp 0x3B1043EA, SizeOfImage 0x008C3A34)
// Menu: FUN_0057C0E0 / FUN_0057D070. Mission start uses DAT_007ff4ec (set by the
// menu case 0xb/0xc and consumed by FUN_004b98c0), so there is no init helper.
static const GameOffsets OFFSETS_RETAIL_1_00 = {
    "Retail 1.00",
    0x3B1043EA, 0x008C3A34,
    0x0057C0E0,     // menuEnterInit  FUN_0057c0e0
    0x0057D070,     // menuDispatch   FUN_0057d070
    0x00000000,     // initMission    none (1.00 uses the mission id global)
    0x007FF4EC,     // missionIdGlobal DAT_007ff4ec
    0x00000000,     // missionStruct  none
    0x006B5050,     // engineNew      FUN_006b5050
    0x006B53E0,     // engineFree     FUN_006b53e0
    0x0050B7A0,     // profileCtor    FUN_0050b7a0
    0x0050BCD0,     // profileSave    FUN_0050bcd0
    0x00000186,     // profileSize    (1.00 profile object is 0x186 bytes)
    0x0077EA20,     // startupFlags   _DAT_0077ea20
    0x009B11F0,     // activeProfile  DAT_009b11f0
    0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x70, 0xC2, 0x9F, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
};

// 1.01 / 1.01b (Retail/Steam/GOG) (TimeDateStamp 0x3B727110, SizeOfImage 0x008CD000)
static const GameOffsets OFFSETS_STEAM_1_01 = {
    "1.01 / 1.01b (Retail/Steam/GOG)",
    0x3B727110, 0x008CD000,
    0x00585300,     // menuEnterInit  FUN_00585300
    0x005862A0,     // menuDispatch   FUN_005862a0
    0x004BC160,     // initMission    FUN_004bc160
    0x00000000,     // missionIdGlobal unused
    0x008EF250,     // missionStruct  DAT_008ef250
    0x006C0C10,     // engineNew      FUN_006c0c10
    0x006C0FA0,     // engineFree     FUN_006c0fa0
    0x00513A60,     // profileCtor    FUN_00513a60
    0x00513FB0,     // profileSave    FUN_00513fb0
    0x0000018A,     // profileSize
    0x0078AD50,     // startupFlags   _DAT_0078ad50
    0x009BE2C0,     // activeProfile  DAT_009be2c0
    0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x80, 0x95, 0xA0, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
};

// 1.01.1-b3 (TimeDateStamp 0x60985B0A, SizeOfImage 0x00857000)
static const GameOffsets OFFSETS_1_01_1_B3 = {
    "1.01.1-b3",
    0x60985B0A, 0x00857000,
    0x005B5590,     // menuEnterInit  FUN_005b5590
    0x005B5720,     // menuDispatch   FUN_005b5720
    0x005EA5E0,     // initMission    FUN_005ea5e0
    0x00000000,     // missionIdGlobal unused
    0x00B7F5E8,     // missionStruct  DAT_00b7f5e8
    0x0055EEC0,     // engineNew      FUN_0055eec0
    0x006429F0,     // engineFree     FUN_006429f0
    0x006B45C0,     // profileCtor    FUN_006b45c0
    0x006B4E20,     // profileSave    FUN_006b4e20
    0x0000018A,     // profileSize
    0x0081487C,     // startupFlags   DAT_0081487c
    0x00C0457C,     // activeProfile  DAT_00c0457c
    0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x4C, 0x1F, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
};

// 1.01.1-b3_debug (TimeDateStamp 0x625AC486, SizeOfImage 0x00866000)
static const GameOffsets OFFSETS_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug",
    0x625AC486, 0x00866000,
    0x005B9070,     // menuEnterInit  FUN_005b9070
    0x005B9200,     // menuDispatch   FUN_005b9200
    0x005EEE30,     // initMission    FUN_005eee30
    0x00000000,     // missionIdGlobal unused
    0x00B8CB48,     // missionStruct  DAT_00b8cb48
    0x005612A0,     // engineNew      FUN_005612a0
    0x00647170,     // engineFree     FUN_00647170
    0x006B94E0,     // profileCtor    FUN_006b94e0
    0x006B9D40,     // profileSave    FUN_006b9d40
    0x0000018A,     // profileSize
    0x0082188C,     // startupFlags   DAT_0082188c
    0x00C11ADC,     // activeProfile  DAT_00c11adc
    0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x9C, 0xF4, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
};

// 1.02 Experimental (TimeDateStamp 0x4129209B, SizeOfImage 0x0098F000)
static const GameOffsets OFFSETS_1_02_EXP = {
    "1.02 Experimental",
    0x4129209B, 0x0098F000,
    0x005B5E10,     // menuEnterInit  FUN_005b5e10
    0x005B7140,     // menuDispatch   FUN_005b7140
    0x004D9700,     // initMission    FUN_004d9700
    0x00000000,     // missionIdGlobal unused
    0x00A48328,     // missionStruct  DAT_00a48328
    0x007A4F20,     // engineNew      FUN_007a4f20
    0x007A50E0,     // engineFree     FUN_007a50e0
    0x00542F40,     // profileCtor    FUN_00542f40
    0x00543560,     // profileSave    FUN_00543560
    0x0000018A,     // profileSize
    0x00906FE8,     // startupFlags   DAT_00906fe8
    0x00A8045C,     // activeProfile  DAT_00a8045c
    0xBF, { 0x52, 0x58, 0x83, 0x3D, 0xB4, 0xB4, 0xAC, 0x00, 0x00, 0x74, 0x1D, 0xA1, 0xB4, 0xB4, 0xAC, 0x00 },
};

static GameOffsets g_offsets = OFFSETS_STEAM_1_01;
static bool g_offsetsDetected = false;

using tMenuEnterInit = void(__fastcall*)(void* pMenu);
using tMenuDispatch = void(__fastcall*)(void* pMenu);
using tInitMission = void(__thiscall*)(void* pStruct, short missionId, int flag);
using tEngineNew = void* (__fastcall*)(size_t size);
using tEngineFree = void* (__fastcall*)(void* ptr);
using tProfileCtor = void* (__thiscall*)(void* pMem, const char* profileName);
using tProfileSave = void(__fastcall*)(void* pProfile);

static tMenuEnterInit oMenuEnterInit = nullptr;

// ==============================================================================
// Plugin State & Paths
// ==============================================================================
static bool    g_sandboxArgPresent = false;
static bool    g_hasLaunched = false;
static short   g_targetSandboxId = 98; // 0x62 = standard Sandbox (or /sandbox:90..93)
static HMODULE g_hSelfModule = nullptr;
static char    g_gameDir[MAX_PATH] = {};
static char    g_pluginDir[MAX_PATH] = {};

static void ResolvePluginDirectory(char* outDir, size_t outSize)
{
    outDir[0] = '\0';
    HMODULE hMod = g_hSelfModule;
    if (!hMod) {
        GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&ResolvePluginDirectory),
            &hMod);
    }
    if (hMod && GetModuleFileNameA(hMod, outDir, static_cast<DWORD>(outSize)) > 0) {
        char* lastSlash = strrchr(outDir, '\\');
        if (!lastSlash) lastSlash = strrchr(outDir, '/');
        if (lastSlash) {
            *lastSlash = '\0';
            return;
        }
    }
    strncpy(outDir, g_gameDir, outSize - 1);
    outDir[outSize - 1] = '\0';
}

static void LogQuickSandbox(const char* fmt, ...)
{
    char logPath[MAX_PATH];
    snprintf(logPath, sizeof(logPath), "%s\\QuickSandbox.log", g_pluginDir);

    FILE* f = fopen(logPath, "a");
    if (!f) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    va_list args;
    va_start(args, fmt);
    vfprintf(f, fmt, args);
    va_end(args);

    fprintf(f, "\n");
    fflush(f);
    fclose(f);
}

// ==============================================================================
// Runtime Version Detector
// ==============================================================================
static bool CheckBytesAt(uintptr_t va, const uint8_t* bytes, size_t count)
{
    __try {
        return memcmp(reinterpret_cast<const void*>(va), bytes, count) == 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool DetectGameVersion()
{
    if (g_offsetsDetected) return true;

    DWORD timeStamp = 0;
    uint32_t sizeOfImage = 0;
    __try {
        auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(GetModuleHandleA(nullptr));
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const BYTE*>(dos) + dos->e_lfanew);
        timeStamp = nt->FileHeader.TimeDateStamp;
        sizeOfImage = nt->OptionalHeader.SizeOfImage;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        timeStamp = 0;
        sizeOfImage = 0;
    }

    const GameOffsets* const table[] = {
        &OFFSETS_STEAM_1_01,
        &OFFSETS_RETAIL_1_00,
        &OFFSETS_1_01_1_B3,
        &OFFSETS_1_01_1_B3_DEBUG,
        &OFFSETS_1_02_EXP,
    };

    for (const GameOffsets* o : table) {
        if (timeStamp == o->timestamp) {
            g_offsets = *o;
            g_offsetsDetected = true;
            LogQuickSandbox("[VERSION] Detected Startopia %s (TimeStamp=0x%08X, SizeOfImage=0x%08X)",
                o->versionLabel, timeStamp, sizeOfImage);
            return true;
        }
    }

    // Repacked builds keep the code bytes but may change the PE TimeDateStamp.
    for (const GameOffsets* o : table) {
        if (o->menuEnterInit != 0 &&
            CheckBytesAt(o->menuEnterInit + o->sigOffset, o->sig, sizeof(o->sig))) {
            g_offsets = *o;
            g_offsetsDetected = true;
            LogQuickSandbox("[VERSION] Detected Startopia %s by code signature (TimeStamp=0x%08X)",
                o->versionLabel, timeStamp);
            return true;
        }
    }

    LogQuickSandbox("[WARN] Unknown Startopia build (TimeStamp=0x%08X, SizeOfImage=0x%08X); QuickSandbox hooks skipped.",
        timeStamp, sizeOfImage);
    return false;
}

// ==============================================================================
// Parse /sandbox or /sandbox:<id> from Process Command Line
// ==============================================================================
static bool ParseSandboxCommandLine(const char* cmd, short& outMissionId)
{
    if (!cmd) return false;

    const char* p = cmd;
    while (*p) {
        if ((p == cmd || isspace(static_cast<unsigned char>(*(p - 1))) || *(p - 1) == '"') &&
            (*p == '/' || *p == '-') &&
            _strnicmp(p + 1, "sandbox", 7) == 0)
        {
            const char* after = p + 8;
            if (*after == '\0' || isspace(static_cast<unsigned char>(*after)) || *after == '"') {
                outMissionId = 98;
                return true;
            }
            if (*after == ':' || *after == '=') {
                int parsed = atoi(after + 1);
                if (parsed > 0 && parsed <= 99) {
                    outMissionId = static_cast<short>(parsed);
                }
                return true;
            }
        }
        ++p;
    }
    return false;
}

// ==============================================================================
// Locate the first profile in Profiles\<Name>\<Name>.stq
// ==============================================================================
static bool FindFirstProfileName(char* outName, size_t outSize)
{
    char searchPath[MAX_PATH];
    snprintf(searchPath, sizeof(searchPath), "%s\\Profiles\\*.*", g_gameDir);

    WIN32_FIND_DATAA fd{};
    HANDLE hFind = FindFirstFileA(searchPath, &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        return false;
    }

    std::vector<std::string> profiles;
    do {
        if (fd.cFileName[0] == '.') continue;

        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            char stqCheck[MAX_PATH];
            snprintf(stqCheck, sizeof(stqCheck), "%s\\Profiles\\%s\\%s.stq",
                g_gameDir, fd.cFileName, fd.cFileName);
            if (GetFileAttributesA(stqCheck) != INVALID_FILE_ATTRIBUTES) {
                profiles.emplace_back(fd.cFileName);
            }
        }
        else {
            size_t len = strlen(fd.cFileName);
            if (len > 4 && _stricmp(fd.cFileName + len - 4, ".stq") == 0) {
                std::string stem(fd.cFileName, len - 4);
                profiles.push_back(stem);
            }
        }
    } while (FindNextFileA(hFind, &fd));

    FindClose(hFind);

    if (profiles.empty()) {
        return false;
    }

    std::sort(profiles.begin(), profiles.end(), [](const std::string& a, const std::string& b) {
        return _stricmp(a.c_str(), b.c_str()) < 0;
        });

    strncpy(outName, profiles[0].c_str(), outSize - 1);
    outName[outSize - 1] = '\0';
    return true;
}

// ==============================================================================
// Bind Profile #1 to the active-profile global using Startopia's native profile constructor
// ==============================================================================
static bool EnsureFirstProfileLoaded()
{
    auto** ppActiveProfile = reinterpret_cast<void**>(g_offsets.activeProfile);
    auto   EngineNew = reinterpret_cast<tEngineNew>(g_offsets.engineNew);
    auto   EngineFree = reinterpret_cast<tEngineFree>(g_offsets.engineFree);
    auto   ProfileCtor = reinterpret_cast<tProfileCtor>(g_offsets.profileCtor);
    auto   ProfileSave = reinterpret_cast<tProfileSave>(g_offsets.profileSave);

    char firstProfile[64] = {};
    if (!FindFirstProfileName(firstProfile, sizeof(firstProfile))) {
        LogQuickSandbox("[WARN] No profile found in Profiles\\; keeping existing active profile (0x%08X) = 0x%p.",
            (unsigned)g_offsets.activeProfile, *ppActiveProfile);
        return (*ppActiveProfile != nullptr);
    }

    LogQuickSandbox("[INFO] Selecting first profile in list: '%s'", firstProfile);

    if (*ppActiveProfile != nullptr) {
        ProfileSave(*ppActiveProfile);
        if (*ppActiveProfile != nullptr) {
            EngineFree(*ppActiveProfile);
        }
        *ppActiveProfile = nullptr;
    }

    void* pMem = EngineNew(g_offsets.profileSize);
    if (!pMem) {
        LogQuickSandbox("[ERROR] EngineNew(0x%X) returned NULL.", (unsigned)g_offsets.profileSize);
        return false;
    }

    *ppActiveProfile = ProfileCtor(pMem, firstProfile);
    LogQuickSandbox("[OK] Loaded profile '%s' at active profile (0x%08X) = 0x%p",
        firstProfile, (unsigned)g_offsets.activeProfile, *ppActiveProfile);
    return (*ppActiveProfile != nullptr);
}

// ==============================================================================
// Menu enter init hook (per-build address in g_offsets.menuEnterInit): runs when
// the main menu is entered after apology.tga clears
// ==============================================================================
static void __fastcall hkMenuEnterInit(void* pMenu)
{
    // Let Startopia finish initializing the Main Menu widget tree first
    oMenuEnterInit(pMenu);

    if (g_sandboxArgPresent && !g_hasLaunched && pMenu != nullptr) {
        g_hasLaunched = true;
        LogQuickSandbox("[INFO] Main Menu initialized after apology.tga (pMenu = 0x%p). Launching Sandbox ID %d on %s...",
            pMenu, g_targetSandboxId, g_offsets.versionLabel);

        EnsureFirstProfileLoaded();

        if (g_offsets.initMission != 0 && g_offsets.missionStruct != 0) {
            // Initialize the live mission descriptor with the target Sandbox ID
            // (98 / 0x62 by default), matching the menu's case 0xb/0xc.
            auto InitMission = reinterpret_cast<tInitMission>(g_offsets.initMission);
            InitMission(reinterpret_cast<void*>(g_offsets.missionStruct), g_targetSandboxId, 0);
        }
        else if (g_offsets.missionIdGlobal != 0) {
            // 1.00 has no mission descriptor helper at menu time: the menu stores
            // the id (case 0xb/0xc) and the mission start path reads it later.
            *reinterpret_cast<int*>(g_offsets.missionIdGlobal) = g_targetSandboxId;
        }

        // Clear bit 0x2 on the startup flags (matching case 0xb) so the frontend
        // closes cleanly into station gameplay.
        auto* pStartupFlags = reinterpret_cast<uint32_t*>(g_offsets.startupFlags);
        *pStartupFlags &= ~0x2u;

        // Queue action 1 on pMenu and invoke the menu state machine to tear down
        // the menu screens and start the station.
        *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(pMenu) + 0x18) = 1;
        *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(pMenu) + 0x19) = 1;

        auto MenuDispatch = reinterpret_cast<tMenuDispatch>(g_offsets.menuDispatch);
        MenuDispatch(pMenu);

        LogQuickSandbox("[OK] Native Sandbox transition complete on %s.", g_offsets.versionLabel);
    }
}

// ==============================================================================
// Optional Export Called by StartopiaPluginsLoader.dll
// ==============================================================================
extern "C" __declspec(dllexport) void InitializeASI()
{
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID /*lpReserved*/)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);

        GetModuleFileNameA(nullptr, g_gameDir, MAX_PATH);
        char* lastSlash = strrchr(g_gameDir, '\\');
        if (lastSlash) *lastSlash = '\0';

        ResolvePluginDirectory(g_pluginDir, sizeof(g_pluginDir));

        const char* cmdLine = GetCommandLineA();
        if (!ParseSandboxCommandLine(cmdLine, g_targetSandboxId)) {
            return TRUE;
        }

        g_sandboxArgPresent = true;

        char logPath[MAX_PATH];
        snprintf(logPath, sizeof(logPath), "%s\\QuickSandbox.log", g_pluginDir);
        FILE* f = fopen(logPath, "w");
        if (f) fclose(f);

        LogQuickSandbox("[INIT] /sandbox flag detected (target map ID: %d).", g_targetSandboxId);

        // Select the address set of the running build (1.00, 1.01, 1.01.1-b3,
        // 1.01.1-b3_debug or 1.02); unknown builds stay inert.
        if (!DetectGameVersion()) {
            g_sandboxArgPresent = false;
            return TRUE;
        }

        MH_STATUS mhInit = MH_Initialize();
        if (mhInit == MH_OK || mhInit == MH_ERROR_ALREADY_INITIALIZED) {
            if (MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.menuEnterInit),
                &hkMenuEnterInit,
                reinterpret_cast<LPVOID*>(&oMenuEnterInit)) == MH_OK)
            {
                MH_EnableHook(reinterpret_cast<LPVOID>(g_offsets.menuEnterInit));
                LogQuickSandbox("[OK] Hooked menu init at 0x%08X (%s).", (unsigned)g_offsets.menuEnterInit, g_offsets.versionLabel);
            }
            else {
                LogQuickSandbox("[ERROR] MH_CreateHook failed on 0x%08X (%s).", (unsigned)g_offsets.menuEnterInit, g_offsets.versionLabel);
            }
        }
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (g_sandboxArgPresent && g_offsetsDetected) {
            MH_DisableHook(reinterpret_cast<LPVOID>(g_offsets.menuEnterInit));
            MH_Uninitialize();
        }
    }
    return TRUE;
}
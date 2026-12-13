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
#include "MinHook.h"

// ==============================================================================
// Startopia v1.01 (0x3B727110) Engine Addresses
// ==============================================================================
static constexpr uintptr_t ADDR_MENU_ENTER_INIT = 0x00585300; // void __fastcall FUN_00585300(void* pMenu)
static constexpr uintptr_t ADDR_MENU_DISPATCH = 0x005862A0; // void __fastcall FUN_005862a0(void* pMenu)
static constexpr uintptr_t ADDR_INIT_MISSION = 0x004BC160; // void __thiscall FUN_004bc160(void* this, short id, int flag)
static constexpr uintptr_t ADDR_ENGINE_NEW = 0x006C0C10; // void* __fastcall FUN_006c0c10(size_t size)
static constexpr uintptr_t ADDR_ENGINE_FREE = 0x006C0FA0; // void* __fastcall FUN_006c0fa0(void* ptr)
static constexpr uintptr_t ADDR_PROFILE_CTOR = 0x00513A60; // void* __thiscall FUN_00513a60(void* this, const char* name)
static constexpr uintptr_t ADDR_PROFILE_SAVE = 0x00513FB0; // void __fastcall FUN_00513fb0(void* pProfile)

static constexpr uintptr_t ADDR_STARTUP_FLAGS = 0x0078AD50; // uint32_t DAT_0078ad50
static constexpr uintptr_t ADDR_ACTIVE_PROFILE = 0x009BE2C0; // void* DAT_009be2c0
static constexpr uintptr_t ADDR_MISSION_STRUCT = 0x008EF250; // DAT_008ef250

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
// Locate the First Profile in Profiles\<Name>\<Name>.stq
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
// Bind Profile #1 to DAT_009be2c0 Using Startopia's Native Profile Constructor
// ==============================================================================
static bool EnsureFirstProfileLoaded()
{
    auto** ppActiveProfile = reinterpret_cast<void**>(ADDR_ACTIVE_PROFILE);
    auto   EngineNew = reinterpret_cast<tEngineNew>(ADDR_ENGINE_NEW);
    auto   EngineFree = reinterpret_cast<tEngineFree>(ADDR_ENGINE_FREE);
    auto   ProfileCtor = reinterpret_cast<tProfileCtor>(ADDR_PROFILE_CTOR);
    auto   ProfileSave = reinterpret_cast<tProfileSave>(ADDR_PROFILE_SAVE);

    char firstProfile[64] = {};
    if (!FindFirstProfileName(firstProfile, sizeof(firstProfile))) {
        LogQuickSandbox("[WARN] No profile found in Profiles\\; keeping existing DAT_009be2c0 = 0x%p.", *ppActiveProfile);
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

    void* pMem = EngineNew(0x18A);
    if (!pMem) {
        LogQuickSandbox("[ERROR] FUN_006c0c10(0x18A) returned NULL.");
        return false;
    }

    *ppActiveProfile = ProfileCtor(pMem, firstProfile);
    LogQuickSandbox("[OK] Loaded profile '%s' at DAT_009be2c0 = 0x%p", firstProfile, *ppActiveProfile);
    return (*ppActiveProfile != nullptr);
}

// ==============================================================================
// Hook on FUN_00585300: Executes When Main Menu Enters After apology.tga Clears
// ==============================================================================
static void __fastcall hkMenuEnterInit(void* pMenu)
{
    // Let Startopia finish initializing the Main Menu widget tree first
    oMenuEnterInit(pMenu);

    if (g_sandboxArgPresent && !g_hasLaunched && pMenu != nullptr) {
        g_hasLaunched = true;
        LogQuickSandbox("[INFO] Main Menu initialized after apology.tga (pMenu = 0x%p). Launching Sandbox ID %d...",
            pMenu, g_targetSandboxId);

        EnsureFirstProfileLoaded();

        // Initialize DAT_008ef250 with target Sandbox ID (98 / 0x62 by default)
        auto InitMission = reinterpret_cast<tInitMission>(ADDR_INIT_MISSION);
        InitMission(reinterpret_cast<void*>(ADDR_MISSION_STRUCT), g_targetSandboxId, 0);

        // Clear bit 0x2 on DAT_0078ad50 (matching case 0xb) so frontend closes cleanly into station gameplay
        auto* pStartupFlags = reinterpret_cast<uint32_t*>(ADDR_STARTUP_FLAGS);
        *pStartupFlags &= ~0x2u;

        // Queue action 1 on pMenu and invoke FUN_005862a0(pMenu) to tear down menu screens and start station
        *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(pMenu) + 0x18) = 1;
        *reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(pMenu) + 0x19) = 1;

        auto MenuDispatch = reinterpret_cast<tMenuDispatch>(ADDR_MENU_DISPATCH);
        MenuDispatch(pMenu);

        LogQuickSandbox("[OK] Native Sandbox transition complete.");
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

        MH_STATUS mhInit = MH_Initialize();
        if (mhInit == MH_OK || mhInit == MH_ERROR_ALREADY_INITIALIZED) {
            if (MH_CreateHook(reinterpret_cast<LPVOID>(ADDR_MENU_ENTER_INIT),
                &hkMenuEnterInit,
                reinterpret_cast<LPVOID*>(&oMenuEnterInit)) == MH_OK)
            {
                MH_EnableHook(reinterpret_cast<LPVOID>(ADDR_MENU_ENTER_INIT));
                LogQuickSandbox("[OK] Hooked FUN_00585300 at 0x%08X.", ADDR_MENU_ENTER_INIT);
            }
            else {
                LogQuickSandbox("[ERROR] MH_CreateHook failed on 0x%08X.", ADDR_MENU_ENTER_INIT);
            }
        }
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (g_sandboxArgPresent) {
            MH_DisableHook(reinterpret_cast<LPVOID>(ADDR_MENU_ENTER_INIT));
            MH_Uninitialize();
        }
    }
    return TRUE;
}
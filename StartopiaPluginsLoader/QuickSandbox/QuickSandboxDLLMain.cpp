#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cstdint>
#include "MinHook.h"

#if !defined(_MSC_VER)
    #undef __try
    #undef __except
    #define __try           if (true)
    #define __except(expr)  else if (false)
    #ifndef EXCEPTION_EXECUTE_HANDLER
        #define EXCEPTION_EXECUTE_HANDLER 1
    #endif
    #define GetExceptionCode() 0
#endif

// ==============================================================================
// QuickSandbox
// ==============================================================================
// QuickSandbox only does something when it is started with /sandbox or
// /sandbox:<id> (also -sandbox or /sandbox=<id>). Without that argument the
// plugin does nothing and the game runs normally.
//
// With /sandbox (default mission 98) or /sandbox:<id>, Startopia boots normally
// (intro BINK FMVs and loading tiles), then skips the main menu and starts the
// sandbox mission directly on all five builds (1.00, 1.01, 1.01.1-b3,
// 1.01.1-b3_debug and 1.02).
//
// How it works (same on all five builds):
//   1. At the end of the boot sequence the game checks an internal "direct
//      start" flag. The native /l command line switch sets the same flag.
//      We hook the last boot step just before that flag check, set the flag
//      (and clear its helper argument byte), then let the game run its own
//      boot path: frontendInit(), profileLoad(0) and then startSandbox().
//   2. The native startSandbox() opens the sandbox setup screen (the old
//      pre-launch options panel), and that screen is not usable in retail.
//      So we hook startSandbox. On the first call we first run the whole
//      native startSandbox() (mission init, player mode, audio, frontend
//      screen setup). Every side effect of the game's own path then happens.
//      Right after it returns, we do the same work as the game's own Start
//      button on the setup screen: clear the sandbox screen mode bit, set the
//      frontend action code at +0x18 to 1 ("launch the selected mission") and
//      the after-launch clean-up byte at +0x19, then call the frontend action
//      dispatcher. The next frontend update closes the setup screen again
//      through the normal clean-up path.
//   3. The plugin adapts to the current sandbox settings. After the native
//      startSandbox() calls, the plugin reads the mission that the game itself
//      selected and keeps it, together with all settings the game loaded. It
//      only writes a mission id when the user gave /sandbox:<id>, or when the
//      game did not select a valid mission.
//   4. When the sandbox starts, we clear the direct-start flag again. The game
//      checks the same flag when it returns to the main menu after a restart
//      of the session; if the flag stays set, the game re-runs startSandbox()
//      instead of the main menu (black screen).
//   5. After the first launch both hooks only pass calls through and write a
//      log line. This shows in QuickSandbox.log what the game does after the
//      sandbox (menu, later mission starts) and helps to find a crash.
//
// Every address below was read from that build's Ghidra dump and then checked
// against the bytes of the build's exe.
struct GameOffsets {
    const char* versionLabel;
    uint32_t timestamp;
    uint32_t sizeOfImage;

    uintptr_t menuInit;       // signature anchor only (not hooked)
    uintptr_t bootStep;       // boot step called just before the direct-start check
    uintptr_t directFlag;     // byte: 1 = take the native direct-start branch
    uintptr_t directArg;      // byte: helper argument passed to startSandbox

    uintptr_t startSandbox;   // void __fastcall (uint8_t mode, uint8_t arg) ; hooked

    // Direct mission launch (replaces the sandbox setup screen):
    uintptr_t frontendMgr;      // pointer global: frontend manager object
    uintptr_t actionDispatch;   // __fastcall (int fm) ; runs action at fm+0x18
    uintptr_t modeFlags;        // flags int; bit 2 = sandbox setup screen

    // Mission selection:
    uintptr_t initMission;      // void __thiscall (void* pStruct, short id, int flag); 0 = none
    uintptr_t missionIdGlobal;  // int mission id global used by 1.00; 0 = unused
    uintptr_t missionStruct;    // live mission descriptor; 0 = unused

    // 16 bytes inside menuInit, relative to the function start. This is used to
    // identify the build by code, not by its PE header.
    uint32_t sigOffset;
    uint8_t  sig[16];
};

// Retail 1.00 (TimeDateStamp 0x3B1043EA, SizeOfImage 0x008C3A34)
// menuInit FUN_0057c0e0, bootStep FUN_00483eb0, startSandbox FUN_0057a0f0,
// actionDispatch FUN_0057cf80, frontendMgr DAT_007ff4e4, modeFlags _DAT_0077ea20.
static const GameOffsets OFFSETS_RETAIL_1_00 = {
    "Retail 1.00",
    0x3B1043EA, 0x008C3A34,
    0x0057C0E0,     // menuInit       FUN_0057c0e0
    0x00483EB0,     // bootStep       FUN_00483eb0
    0x0086AE3D,     // directFlag     DAT_0086ae3d
    0x0086AE3C,     // directArg      DAT_0086ae3c
    0x0057A0F0,     // startSandbox   FUN_0057a0f0
    0x007FF4E4,     // frontendMgr    DAT_007ff4e4
    0x0057CF80,     // actionDispatch FUN_0057cf80
    0x0077EA20,     // modeFlags      _DAT_0077ea20
    0x00000000,     // initMission    none (1.00 uses the mission id global)
    0x007FF4EC,     // missionIdGlobal DAT_007ff4ec
    0x00000000,     // missionStruct  none
    0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x70, 0xC2, 0x9F, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
};

// 1.01 / 1.01b (Retail/Steam/GOG) (TimeDateStamp 0x3B727110, SizeOfImage 0x008CD000)
// menuInit FUN_00585300, bootStep FUN_00485d20, startSandbox FUN_005832c0,
// actionDispatch FUN_005861b0, frontendMgr DAT_0080bfd4, modeFlags _DAT_0078ad50.
static const GameOffsets OFFSETS_STEAM_1_01 = {
    "1.01 / 1.01b (Retail/Steam/GOG)",
    0x3B727110, 0x008CD000,
    0x00585300,     // menuInit       FUN_00585300
    0x00485D20,     // bootStep       FUN_00485d20
    0x00877925,     // directFlag     DAT_00877925
    0x00877924,     // directArg      DAT_00877924
    0x005832C0,     // startSandbox   FUN_005832c0
    0x0080BFD4,     // frontendMgr    DAT_0080bfd4
    0x005861B0,     // actionDispatch FUN_005861b0
    0x0078AD50,     // modeFlags      _DAT_0078ad50
    0x004BC160,     // initMission    FUN_004bc160
    0x00000000,     // missionIdGlobal unused
    0x008EF250,     // missionStruct  DAT_008ef250
    0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x80, 0x95, 0xA0, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
};

// 1.01.1-b3 (TimeDateStamp 0x60985B0A, SizeOfImage 0x00857000)
// menuInit FUN_005b5590, bootStep FUN_004ea530, startSandbox FUN_0059baa0,
// actionDispatch FUN_005b63d0, frontendMgr DAT_00a95270, modeFlags DAT_0081487c.
static const GameOffsets OFFSETS_1_01_1_B3 = {
    "1.01.1-b3",
    0x60985B0A, 0x00857000,
    0x005B5590,     // menuInit       FUN_005b5590
    0x004EA530,     // bootStep       FUN_004ea530
    0x00A9527E,     // directFlag     DAT_00a9527e
    0x00A9526F,     // directArg      DAT_00a9526f
    0x0059BAA0,     // startSandbox   FUN_0059baa0
    0x00A95270,     // frontendMgr    DAT_00a95270
    0x005B63D0,     // actionDispatch FUN_005b63d0
    0x0081487C,     // modeFlags      DAT_0081487c
    0x005EA5E0,     // initMission    FUN_005ea5e0
    0x00000000,     // missionIdGlobal unused
    0x00B7F5E8,     // missionStruct  DAT_00b7f5e8
    0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x4C, 0x1F, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
};

// 1.01.1-b3_debug (TimeDateStamp 0x625AC486, SizeOfImage 0x00866000)
// menuInit FUN_005b9070, bootStep FUN_004eca00, startSandbox FUN_0059f600,
// actionDispatch FUN_005b9ed0, frontendMgr DAT_00aa27c8, modeFlags DAT_0082188c.
static const GameOffsets OFFSETS_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug",
    0x625AC486, 0x00866000,
    0x005B9070,     // menuInit       FUN_005b9070
    0x004ECA00,     // bootStep       FUN_004eca00
    0x00AA27C7,     // directFlag     DAT_00aa27c7
    0x00AA27C6,     // directArg      DAT_00aa27c6
    0x0059F600,     // startSandbox   FUN_0059f600
    0x00AA27C8,     // frontendMgr    DAT_00aa27c8
    0x005B9ED0,     // actionDispatch FUN_005b9ed0
    0x0082188C,     // modeFlags      DAT_0082188c
    0x005EEE30,     // initMission    FUN_005eee30
    0x00000000,     // missionIdGlobal unused
    0x00B8CB48,     // missionStruct  DAT_00b8cb48
    0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x9C, 0xF4, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
};

// 1.02 Experimental (TimeDateStamp 0x4129209B, SizeOfImage 0x0098F000)
// menuInit FUN_005b5e10, bootStep FUN_0049e250, startSandbox FUN_005b4580,
// actionDispatch FUN_005b7020, frontendMgr DAT_009643f8, modeFlags DAT_00906fe8.
static const GameOffsets OFFSETS_1_02_EXP = {
    "1.02 Experimental",
    0x4129209B, 0x0098F000,
    0x005B5E10,     // menuInit       FUN_005b5e10
    0x0049E250,     // bootStep       FUN_0049e250
    0x009645A1,     // directFlag     DAT_009645a1
    0x009645A0,     // directArg      DAT_009645a0
    0x005B4580,     // startSandbox   FUN_005b4580
    0x009643F8,     // frontendMgr    DAT_009643f8
    0x005B7020,     // actionDispatch FUN_005b7020
    0x00906FE8,     // modeFlags      DAT_00906fe8
    0x004D9700,     // initMission    FUN_004d9700
    0x00000000,     // missionIdGlobal unused
    0x00A48328,     // missionStruct  DAT_00a48328
    0xBF, { 0x52, 0x58, 0x83, 0x3D, 0xB4, 0xB4, 0xAC, 0x00, 0x00, 0x74, 0x1D, 0xA1, 0xB4, 0xB4, 0xAC, 0x00 },
};

static GameOffsets g_offsets = OFFSETS_STEAM_1_01;
static bool g_offsetsDetected = false;
static bool g_bootHookInstalled = false;
static bool g_startHookInstalled = false;
static bool g_sandboxArgPresent = false;
static bool g_flagSetLogged = false;
static bool g_hasLaunched = false;
static bool g_missionIdExplicit = false;
static short g_targetSandboxId = 98; // 0x62 = standard Sandbox
static HMODULE g_hSelfModule = nullptr;
static char g_gameDir[MAX_PATH] = {};
static char g_pluginDir[MAX_PATH] = {};

using tBootStep       = void(__fastcall*)(void* ctx);
using tStartSandbox   = void(__fastcall*)(unsigned char mode, unsigned char arg);
using tActionDispatch = void(__fastcall*)(uintptr_t frontendMgr);
using tInitMission    = void(__thiscall*)(void* pStruct, short missionId, int flag);

static tBootStep     oBootStep = nullptr;
static tStartSandbox oStartSandbox = nullptr;

// ==============================================================================
// Plugin State & Paths
// ==============================================================================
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
        &OFFSETS_RETAIL_1_00,
        &OFFSETS_STEAM_1_01,
        &OFFSETS_1_02_EXP,
        &OFFSETS_1_01_1_B3,
        &OFFSETS_1_01_1_B3_DEBUG,
    };

    // Check the code first. A patched or repacked exe can have a changed PE
    // header (TimeDateStamp or SizeOfImage), so the header alone is not safe.
    for (const GameOffsets* o : table) {
        if (o->menuInit != 0 &&
            CheckBytesAt(o->menuInit + o->sigOffset, o->sig, sizeof(o->sig))) {
            g_offsets = *o;
            g_offsetsDetected = true;
            LogQuickSandbox("[VERSION] Detected Startopia %s by code signature (TimeStamp=0x%08X, SizeOfImage=0x%08X).",
                o->versionLabel, static_cast<unsigned int>(timeStamp), static_cast<unsigned int>(sizeOfImage));
            return true;
        }
    }

    // Fallback: exact header match, only when the signature could not be read.
    for (const GameOffsets* o : table) {
        if (timeStamp == o->timestamp && sizeOfImage == o->sizeOfImage) {
            g_offsets = *o;
            g_offsetsDetected = true;
            LogQuickSandbox("[VERSION] Detected Startopia %s by PE header (TimeStamp=0x%08X, SizeOfImage=0x%08X).",
                o->versionLabel, static_cast<unsigned int>(timeStamp), static_cast<unsigned int>(sizeOfImage));
            return true;
        }
    }

    LogQuickSandbox("[WARN] Unknown Startopia build (TimeStamp=0x%08X, SizeOfImage=0x%08X); QuickSandbox hooks skipped.",
        static_cast<unsigned int>(timeStamp), static_cast<unsigned int>(sizeOfImage));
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
                    g_missionIdExplicit = true;
                }
                return true;
            }
        }
        ++p;
    }
    return false;
}

// ==============================================================================
// Boot step hook: set the game's own direct-start flag just before it is read
// ==============================================================================
static void __fastcall hkBootStep(void* ctx)
{
    if (g_sandboxArgPresent && !g_hasLaunched) {
        __try {
            *reinterpret_cast<volatile unsigned char*>(g_offsets.directFlag) = 1;
            *reinterpret_cast<volatile unsigned char*>(g_offsets.directArg) = 0;
            if (!g_flagSetLogged) {
                g_flagSetLogged = true;
                LogQuickSandbox("[INFO] Boot complete on %s; setting native direct-start flag for Sandbox %d.",
                    g_offsets.versionLabel, (int)g_targetSandboxId);
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            LogQuickSandbox("[ERROR] Exception 0x%08X while setting direct-start flag on %s.",
                static_cast<unsigned int>(GetExceptionCode()), g_offsets.versionLabel);
        }
    }

    if (oBootStep) {
        oBootStep(ctx);
    }
}

// ==============================================================================
// startSandbox hook: replace the sandbox setup screen with a direct launch
// ==============================================================================
static void __fastcall hkStartSandbox(unsigned char mode, unsigned char arg)
{
    // Normal pass-through when QuickSandbox is not active or already started.
    if (!g_sandboxArgPresent || g_hasLaunched) {
        LogQuickSandbox("[INFO] startSandbox(%u,%u) passed through on %s (already launched=%d).",
            (unsigned)mode, (unsigned)arg, g_offsets.versionLabel, g_hasLaunched ? 1 : 0);
        if (oStartSandbox) {
            oStartSandbox(mode, arg);
        }
        LogQuickSandbox("[INFO] startSandbox(%u,%u) pass-through returned on %s.",
            (unsigned)mode, (unsigned)arg, g_offsets.versionLabel);
        return;
    }

    __try {
        // 0. Clear the native direct-start flag. The boot path has already
        //    taken its direct branch by now. On 1.00 the game checks this same
        //    flag again when it rebuilds the session on quit to the main menu;
        //    if the flag is still 1, it calls startSandbox() again instead of
        //    showing the menu, which ends in a black screen.
        if (g_offsets.directFlag != 0) {
            *reinterpret_cast<volatile unsigned char*>(g_offsets.directFlag) = 0;
        }

        // 1. Run the whole native startSandbox() first. It sets the mission,
        //    player mode, audio state, the sandbox screen fields and opens the
        //    setup screen. Skipping this work leaves game state behind that
        //    breaks a later manual sandbox start from the main menu.
        if (oStartSandbox) {
            oStartSandbox(mode, arg);
        }
        LogQuickSandbox("[INFO] Native startSandbox(%u,%u) finished on %s.",
            (unsigned)mode, (unsigned)arg, g_offsets.versionLabel);

        // 2. Read the mission that the game selected in native startSandbox.
        //    With plain /sandbox, keep that selection so that changes in the
        //    sandbox settings (mission, options, rules) are always used. Write
        //    a mission id only for /sandbox:<id> or when the game did not
        //    select a valid mission.
        short liveMissionId = 0;
        __try {
            if (g_offsets.missionStruct != 0) {
                liveMissionId = *reinterpret_cast<short*>(g_offsets.missionStruct + 4);
            }
            else if (g_offsets.missionIdGlobal != 0) {
                liveMissionId = static_cast<short>(*reinterpret_cast<int*>(g_offsets.missionIdGlobal));
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            liveMissionId = 0;
        }
        LogQuickSandbox("[INFO] Mission selected by the game on %s: id=%d (requested id=%d, explicit=%d).",
            g_offsets.versionLabel, (int)liveMissionId, (int)g_targetSandboxId, g_missionIdExplicit ? 1 : 0);

        if (g_missionIdExplicit || liveMissionId <= 0) {
            if (g_offsets.initMission != 0 && g_offsets.missionStruct != 0) {
                auto InitMission = reinterpret_cast<tInitMission>(g_offsets.initMission);
                InitMission(reinterpret_cast<void*>(g_offsets.missionStruct), g_targetSandboxId, 0);
            }
            else if (g_offsets.missionIdGlobal != 0) {
                *reinterpret_cast<int*>(g_offsets.missionIdGlobal) = g_targetSandboxId;
            }
            LogQuickSandbox("[INFO] Mission id set to %d for the direct start on %s.",
                (int)g_targetSandboxId, g_offsets.versionLabel);
        }
        else {
            LogQuickSandbox("[INFO] Keeping the mission and sandbox settings selected by the game on %s.",
                g_offsets.versionLabel);
        }

        // 3. Clear the sandbox setup screen mode bit, as the menu does.
        if (g_offsets.modeFlags != 0) {
            *reinterpret_cast<uint32_t*>(g_offsets.modeFlags) &= ~2u;
        }

        // 4. Run the game's own "start mission now" action (action 1) on the
        //    frontend manager. This is the action that the menu uses to launch
        //    a selected mission. +0x19 makes the next frontend update run its
        //    normal clean-up (close the setup screen and reset the screen list).
        uintptr_t frontendMgr = 0;
        if (g_offsets.frontendMgr != 0) {
            frontendMgr = *reinterpret_cast<uintptr_t*>(g_offsets.frontendMgr);
        }

        if (frontendMgr != 0 && g_offsets.actionDispatch != 0) {
            g_hasLaunched = true;
            LogQuickSandbox("[OK] Starting Sandbox %d directly on %s (skipping the setup screen).",
                (int)g_targetSandboxId, g_offsets.versionLabel);
            LogQuickSandbox("[INFO] Frontend manager 0x%08X: +19 before = %u, +18 before = %u.",
                (unsigned)frontendMgr,
                (unsigned)*reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x19),
                (unsigned)*reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x18));

            // Same two bytes that the game's own "Start" button sets.
            *reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x18) = 1;
            *reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x19) = 1;
            auto Dispatch = reinterpret_cast<tActionDispatch>(g_offsets.actionDispatch);
            Dispatch(frontendMgr);
            LogQuickSandbox("[INFO] Frontend action 1 dispatch returned on %s.",
                g_offsets.versionLabel);
            return;
        }

        LogQuickSandbox("[WARN] Frontend manager not ready on %s; setup screen stays open.",
            g_offsets.versionLabel);
        g_hasLaunched = true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        LogQuickSandbox("[ERROR] Exception 0x%08X during direct Sandbox start on %s.",
            static_cast<unsigned int>(GetExceptionCode()), g_offsets.versionLabel);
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

        // Without /sandbox or /sandbox:<id>, do nothing at all.
        const char* cmdLine = GetCommandLineA();
        if (!ParseSandboxCommandLine(cmdLine, g_targetSandboxId)) {
            return TRUE;
        }

        g_sandboxArgPresent = true;

        char logPath[MAX_PATH];
        snprintf(logPath, sizeof(logPath), "%s\\QuickSandbox.log", g_pluginDir);
        FILE* f = fopen(logPath, "w");
        if (f) fclose(f);

        LogQuickSandbox("[INIT] /sandbox flag detected (target mission ID: %d).", (int)g_targetSandboxId);

        // Select the address set of the running build (1.00, 1.01, 1.01.1-b3,
        // 1.01.1-b3_debug or 1.02); unknown builds stay inert.
        if (!DetectGameVersion()) {
            g_sandboxArgPresent = false;
            return TRUE;
        }

        MH_STATUS mhInit = MH_Initialize();
        if (mhInit == MH_OK || mhInit == MH_ERROR_ALREADY_INITIALIZED) {
            if (MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.bootStep),
                reinterpret_cast<LPVOID>(&hkBootStep),
                reinterpret_cast<LPVOID*>(&oBootStep)) == MH_OK)
            {
                MH_EnableHook(reinterpret_cast<LPVOID>(g_offsets.bootStep));
                g_bootHookInstalled = true;
                LogQuickSandbox("[OK] Hooked boot step at 0x%08X (%s).",
                    (unsigned)g_offsets.bootStep, g_offsets.versionLabel);
            }
            else {
                LogQuickSandbox("[ERROR] MH_CreateHook failed on boot step 0x%08X (%s).",
                    (unsigned)g_offsets.bootStep, g_offsets.versionLabel);
            }

            if (MH_CreateHook(reinterpret_cast<LPVOID>(g_offsets.startSandbox),
                reinterpret_cast<LPVOID>(&hkStartSandbox),
                reinterpret_cast<LPVOID*>(&oStartSandbox)) == MH_OK)
            {
                MH_EnableHook(reinterpret_cast<LPVOID>(g_offsets.startSandbox));
                g_startHookInstalled = true;
                LogQuickSandbox("[OK] Hooked startSandbox at 0x%08X (%s).",
                    (unsigned)g_offsets.startSandbox, g_offsets.versionLabel);
            }
            else {
                LogQuickSandbox("[ERROR] MH_CreateHook failed on startSandbox 0x%08X (%s).",
                    (unsigned)g_offsets.startSandbox, g_offsets.versionLabel);
            }
        }
        else {
            LogQuickSandbox("[ERROR] MH_Initialize failed (status %d).", (int)mhInit);
        }
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        bool hadHook = g_bootHookInstalled || g_startHookInstalled;
        if (g_bootHookInstalled) {
            MH_DisableHook(reinterpret_cast<LPVOID>(g_offsets.bootStep));
            g_bootHookInstalled = false;
        }
        if (g_startHookInstalled) {
            MH_DisableHook(reinterpret_cast<LPVOID>(g_offsets.startSandbox));
            g_startHookInstalled = false;
        }
        if (hadHook) {
            MH_Uninitialize();
        }
    }
    return TRUE;
}
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <cstdint>
#include "MinHook.h"
#include "StartopiaPluginAPI.h"

// __try / __except come from Shared/mingw_compat.h, which CMake force-includes
// on all targets (same as StartopiaDisplay, StartopiaHUD and StartopiaMusic).
// Keep the compiler-private GetExceptionCode() stub local to this file.
#if !defined(_MSC_VER)
    #undef GetExceptionCode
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
//      So we hook startSandbox and do not run it. Instead we do the same work
//      as the game's own Start button on that screen: select the mission,
//      build the frontend screens (the direct-start branch skips the build;
//      without it the mission-start code draws text with a null font and
//      crashes), clear the sandbox screen mode bit, set the frontend action
//      byte +0x18 = 1 ("launch") and call the frontend action dispatcher at
//      once. This jumps straight into the station.
//      We do not call menuInit(): it also opens the main menu screens. A
//      menu that stays on the frontend stack shows briefly during loading,
//      and Escape then plays the menu close animation and crashes. Instead
//      we run only the frontend build step (mode 1). The screen stack stays
//      empty and the menu is never opened. The menu screens also set the
//      current-font pointer while they draw. Without the menu it is null, so
//      the plugin sets it to the default font before the launch action. The
//      loading screen text draw then has a valid font.
//   3. The plugin adapts to the current sandbox settings. It reads the mission
//      the game itself selected (setup screen selector, loaded mission, or
//      /sandbox:<id>) and keeps it. All other sandbox values (energy, economy,
//      war, happiness) stay in the game's own globals loaded from the user
//      profile and are never overwritten by the plugin.
//   4. The plugin does not clear the direct-start flag at launch. The game
//      reads the same flag on every frame of the loading screen (for the
//      loading progress and loading tiles) and clears it itself when loading
//      ends. Clearing it early skips that loading path and crashes in the text
//      renderer.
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
    uintptr_t frontendUpdate; // bool __thiscall (void* fm, char mode); builds
                              // the frontend screens on state 1 (mode 1 = no menu)
    uintptr_t bootStep;       // boot step called just before the direct-start check
    uintptr_t directFlag;     // byte: 1 = take the native direct-start branch
    uintptr_t directArg;      // byte: helper argument passed to startSandbox

    uintptr_t startSandbox;   // void __fastcall (uint8_t mode, uint8_t arg) ; hooked

    // Direct mission launch (replaces the sandbox setup screen):
    uintptr_t frontendMgr;      // pointer global: frontend manager object
    uintptr_t actionDispatch;   // __fastcall (int fm) ; runs action at fm+0x18
    uintptr_t modeFlags;        // flags int; bit 2 = sandbox setup screen
    uintptr_t currentFont;      // pointer: font the text renderer uses now
    uintptr_t defaultFont;      // pointer: default font, set at startup

    // Mission selection:
    uintptr_t initMission;       // void __thiscall (void* pStruct, short id, int flag); 0 = none
    uintptr_t initMissionCustom; // void __thiscall (void* pStruct, char* map, int flag); 0 = none
    uintptr_t missionIdGlobal;   // int mission id global used by 1.00; 0 = unused
    uintptr_t missionStruct;     // live mission descriptor; 0 = unused
    uintptr_t selectorGet;       // int __fastcall (void* widget) -> mission id (100 = custom)
    uintptr_t selectorGetCustom; // char* __fastcall (void* widget) -> custom map name; 0 = none
    uintptr_t selectorMap;       // byte table mapped by the game for ids outside 30..39; 0 = none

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
    0x0057C3A0,     // frontendUpdate FUN_0057c3a0
    0x00483EB0,     // bootStep       FUN_00483eb0
    0x0086AE3D,     // directFlag     DAT_0086ae3d
    0x0086AE3C,     // directArg      DAT_0086ae3c
    0x0057A0F0,     // startSandbox   FUN_0057a0f0
    0x007FF4E4,     // frontendMgr    DAT_007ff4e4
    0x0057CF80,     // actionDispatch FUN_0057cf80
    0x0077EA20,     // modeFlags      _DAT_0077ea20
    0x00AC3EB8,     // currentFont    DAT_00ac3eb8
    0x00AC3EE8,     // defaultFont    DAT_00ac3ee8
    0x00000000,     // initMission    none (1.00 uses the mission id global)
    0x00000000,     // initMissionCustom none
    0x007FF4EC,     // missionIdGlobal DAT_007ff4ec
    0x00000000,     // missionStruct  none
    0x0058A350,     // selectorGet    FUN_0058a350
    0x00000000,     // selectorGetCustom none
    0x007908A8,     // selectorMap    DAT_007908a8
    0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x70, 0xC2, 0x9F, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
};

// 1.01 / 1.01b (Retail/Steam/GOG) (TimeDateStamp 0x3B727110, SizeOfImage 0x008CD000)
// menuInit FUN_00585300, bootStep FUN_00485d20, startSandbox FUN_005832c0,
// actionDispatch FUN_005861b0, frontendMgr DAT_0080bfd4, modeFlags _DAT_0078ad50.
static const GameOffsets OFFSETS_STEAM_1_01 = {
    "1.01 / 1.01b (Retail/Steam/GOG)",
    0x3B727110, 0x008CD000,
    0x00585300,     // menuInit       FUN_00585300
    0x005855C0,     // frontendUpdate FUN_005855c0
    0x00485D20,     // bootStep       FUN_00485d20
    0x00877925,     // directFlag     DAT_00877925
    0x00877924,     // directArg      DAT_00877924
    0x005832C0,     // startSandbox   FUN_005832c0
    0x0080BFD4,     // frontendMgr    DAT_0080bfd4
    0x005861B0,     // actionDispatch FUN_005861b0
    0x0078AD50,     // modeFlags      _DAT_0078ad50
    0x00AD13D0,     // currentFont    DAT_00ad13d0
    0x00AD1400,     // defaultFont    DAT_00ad1400
    0x004BC160,     // initMission    FUN_004bc160
    0x004BC190,     // initMissionCustom FUN_004bc190
    0x00000000,     // missionIdGlobal unused
    0x008EF250,     // missionStruct  DAT_008ef250
    0x00594430,     // selectorGet    FUN_00594430
    0x00594480,     // selectorGetCustom FUN_00594480
    0x00000000,     // selectorMap    none
    0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x80, 0x95, 0xA0, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
};

// 1.01.1-b3 (TimeDateStamp 0x60985B0A, SizeOfImage 0x00857000)
// menuInit FUN_005b5590, bootStep FUN_004ea530, startSandbox FUN_0059baa0,
// actionDispatch FUN_005b63d0, frontendMgr DAT_00a95270, modeFlags DAT_0081487c.
static const GameOffsets OFFSETS_1_01_1_B3 = {
    "1.01.1-b3",
    0x60985B0A, 0x00857000,
    0x005B5590,     // menuInit       FUN_005b5590
    0x005B59A0,     // frontendUpdate FUN_005b59a0
    0x004EA530,     // bootStep       FUN_004ea530
    0x00A9527E,     // directFlag     DAT_00a9527e
    0x00A9526F,     // directArg      DAT_00a9526f
    0x0059BAA0,     // startSandbox   FUN_0059baa0
    0x00A95270,     // frontendMgr    DAT_00a95270
    0x005B63D0,     // actionDispatch FUN_005b63d0
    0x0081487C,     // modeFlags      DAT_0081487c
    0x008E2944,     // currentFont    DAT_008e2944
    0x008E291C,     // defaultFont    DAT_008e291c
    0x005EA5E0,     // initMission    FUN_005ea5e0
    0x005EA610,     // initMissionCustom FUN_005ea610
    0x00000000,     // missionIdGlobal unused
    0x00B7F5E8,     // missionStruct  DAT_00b7f5e8
    0x005EBD60,     // selectorGet    FUN_005ebd60
    0x005EBDB0,     // selectorGetCustom FUN_005ebdb0
    0x00000000,     // selectorMap    none
    0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x4C, 0x1F, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
};

// 1.01.1-b3_debug (TimeDateStamp 0x625AC486, SizeOfImage 0x00866000)
// menuInit FUN_005b9070, bootStep FUN_004eca00, startSandbox FUN_0059f600,
// actionDispatch FUN_005b9ed0, frontendMgr DAT_00aa27c8, modeFlags DAT_0082188c.
static const GameOffsets OFFSETS_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug",
    0x625AC486, 0x00866000,
    0x005B9070,     // menuInit       FUN_005b9070
    0x005B9490,     // frontendUpdate FUN_005b9490
    0x004ECA00,     // bootStep       FUN_004eca00
    0x00AA27C7,     // directFlag     DAT_00aa27c7
    0x00AA27C6,     // directArg      DAT_00aa27c6
    0x0059F600,     // startSandbox   FUN_0059f600
    0x00AA27C8,     // frontendMgr    DAT_00aa27c8
    0x005B9ED0,     // actionDispatch FUN_005b9ed0
    0x0082188C,     // modeFlags      DAT_0082188c
    0x008EFE7C,     // currentFont    DAT_008efe7c
    0x008EFE54,     // defaultFont    DAT_008efe54
    0x005EEE30,     // initMission    FUN_005eee30
    0x005EEE60,     // initMissionCustom FUN_005eee60
    0x00000000,     // missionIdGlobal unused
    0x00B8CB48,     // missionStruct  DAT_00b8cb48
    0x005F05C0,     // selectorGet    FUN_005f05c0
    0x005F0610,     // selectorGetCustom FUN_005f0610
    0x00000000,     // selectorMap    none
    0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x9C, 0xF4, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
};

// 1.02 Experimental (TimeDateStamp 0x4129209B, SizeOfImage 0x0098F000)
// menuInit FUN_005b5e10, bootStep FUN_0049e250, startSandbox FUN_005b4580,
// actionDispatch FUN_005b7020, frontendMgr DAT_009643f8, modeFlags DAT_00906fe8.
static const GameOffsets OFFSETS_1_02_EXP = {
    "1.02 Experimental",
    0x4129209B, 0x0098F000,
    0x005B5E10,     // menuInit       FUN_005b5e10
    0x005B5F50,     // frontendUpdate FUN_005b5f50
    0x0049E250,     // bootStep       FUN_0049e250
    0x009645A1,     // directFlag     DAT_009645a1
    0x009645A0,     // directArg      DAT_009645a0
    0x005B4580,     // startSandbox   FUN_005b4580
    0x009643F8,     // frontendMgr    DAT_009643f8
    0x005B7020,     // actionDispatch FUN_005b7020
    0x00906FE8,     // modeFlags      DAT_00906fe8
    0x00B59E4C,     // currentFont    DAT_00b59e4c
    0x00B59E30,     // defaultFont    DAT_00b59e30
    0x004D9700,     // initMission    FUN_004d9700
    0x004D9740,     // initMissionCustom FUN_004d9740
    0x00000000,     // missionIdGlobal unused
    0x00A48328,     // missionStruct  DAT_00a48328
    0x005C4790,     // selectorGet    FUN_005c4790
    0x005C4890,     // selectorGetCustom FUN_005c4890
    0x00000000,     // selectorMap    none
    0xBF, { 0x52, 0x58, 0x83, 0x3D, 0xB4, 0xB4, 0xAC, 0x00, 0x00, 0x74, 0x1D, 0xA1, 0xB4, 0xB4, 0xAC, 0x00 },
};

static GameOffsets g_offsets = OFFSETS_STEAM_1_01;
static bool g_offsetsDetected = false;
static bool g_bootHookInstalled = false;
static bool g_startHookInstalled = false;
static bool g_sandboxArgPresent = false;
static bool g_unknownBuild = false;
static bool g_flagSetLogged = false;
static bool g_hasLaunched = false;
static bool g_missionIdExplicit = false;
static short g_targetSandboxId = 98; // 0x62 = standard Sandbox
static HMODULE g_hSelfModule = nullptr;
static char g_gameDir[MAX_PATH] = {};
static char g_pluginDir[MAX_PATH] = {};
static uintptr_t g_gameBase = 0;
static PVOID g_vehHandle = nullptr;
static volatile LONG g_vehLock = 0;
static volatile LONG g_vehCount = 0;

using tBootStep       = void(__fastcall*)(void* ctx);
using tStartSandbox   = void(__fastcall*)(unsigned char mode, unsigned char arg);
using tActionDispatch = void(__fastcall*)(uintptr_t frontendMgr);
using tFrontendUpdate = bool(__thiscall*)(void* frontendMgr, char mode);
using tInitMission    = void(__thiscall*)(void* pStruct, short missionId, int flag);
using tInitMissionCustom = void(__thiscall*)(void* pStruct, const char* mapName, int flag);
using tSelectorGet    = int(__fastcall*)(void* widget);
using tSelectorGetCustom = char*(__fastcall*)(void* widget);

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
    char msg[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    if (SP_LogWrite("QuickSandbox", "INFO", msg)) return;

    char logPath[MAX_PATH];
    snprintf(logPath, sizeof(logPath), "%s\\QuickSandbox.log", g_pluginDir);
    FILE* f = fopen(logPath, "a");
    if (!f) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    fprintf(f, "[%02d:%02d:%02d.%03d] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
    fflush(f);
    fclose(f);
}

// ==============================================================================
// Crash Logger (vectored exception handler)
// ==============================================================================
// The plugin calls into game code. If the game crashes after the direct start,
// the faulting address and registers are written to QuickSandbox.log. This
// works without SEH so MinGW and Clang builds also get the crash details.
static void CrashLogRaw(const char* text)
{
    char logPath[MAX_PATH];
    snprintf(logPath, sizeof(logPath), "%s\\QuickSandbox.log", g_pluginDir);
    HANDLE h = CreateFileA(logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, text, static_cast<DWORD>(strlen(text)), &written, NULL);
    CloseHandle(h);
}

static LONG CALLBACK VectoredCrashLogger(PEXCEPTION_POINTERS info)
{
    if (info == nullptr || info->ExceptionRecord == nullptr) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (InterlockedIncrement(&g_vehLock) != 1) {
        InterlockedDecrement(&g_vehLock);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    LONG count = InterlockedIncrement(&g_vehCount);
    if (count <= 25) {
        const EXCEPTION_RECORD* er = info->ExceptionRecord;
        uintptr_t addr = reinterpret_cast<uintptr_t>(er->ExceptionAddress);
        char line[352];

        if (g_gameBase != 0 && addr >= g_gameBase) {
            snprintf(line, sizeof(line),
                "[CRASH] Exception 0x%08X at 0x%08X (game+0x%08X), flags=0x%08X.\r\n",
                static_cast<unsigned>(er->ExceptionCode), static_cast<unsigned>(addr),
                static_cast<unsigned>(addr - g_gameBase), static_cast<unsigned>(er->ExceptionFlags));
        }
        else {
            snprintf(line, sizeof(line),
                "[CRASH] Exception 0x%08X at 0x%08X, flags=0x%08X.\r\n",
                static_cast<unsigned>(er->ExceptionCode), static_cast<unsigned>(addr),
                static_cast<unsigned>(er->ExceptionFlags));
        }
        CrashLogRaw(line);

        if (er->ExceptionCode == 0xC0000005u && er->NumberParameters >= 2) {
            const char* op = "reading";
            if (er->ExceptionInformation[0] == 1) op = "writing";
            else if (er->ExceptionInformation[0] == 8) op = "executing";
            snprintf(line, sizeof(line),
                "[CRASH] Access violation (%s) at 0x%08X, thread %u.\r\n",
                op, static_cast<unsigned>(er->ExceptionInformation[1]),
                static_cast<unsigned>(GetCurrentThreadId()));
            CrashLogRaw(line);
        }

#if defined(_M_IX86) || defined(__i386__)
        const CONTEXT* ctx = info->ContextRecord;
        if (ctx != nullptr) {
            snprintf(line, sizeof(line),
                "[CRASH] EIP=0x%08X ESP=0x%08X EBP=0x%08X EAX=0x%08X EBX=0x%08X ECX=0x%08X EDX=0x%08X ESI=0x%08X EDI=0x%08X\r\n",
                static_cast<unsigned>(ctx->Eip), static_cast<unsigned>(ctx->Esp),
                static_cast<unsigned>(ctx->Ebp), static_cast<unsigned>(ctx->Eax),
                static_cast<unsigned>(ctx->Ebx), static_cast<unsigned>(ctx->Ecx),
                static_cast<unsigned>(ctx->Edx), static_cast<unsigned>(ctx->Esi),
                static_cast<unsigned>(ctx->Edi));
            CrashLogRaw(line);

            // Walk the EBP frame chain and log the return address of each
            // frame. This shows the game functions that called the crash.
            {
                unsigned frame = static_cast<unsigned>(ctx->Ebp);
                for (int depth = 0; depth < 8; ++depth) {
                    unsigned savedEbp = 0;
                    unsigned retAddr = 0;
                    bool ok = false;
                    __try {
                        if (frame >= 0x10000u && (frame & 3u) == 0u) {
                            savedEbp = *reinterpret_cast<const unsigned*>(frame);
                            retAddr = *reinterpret_cast<const unsigned*>(frame + 4);
                            ok = true;
                        }
                    }
                    __except (EXCEPTION_EXECUTE_HANDLER) {
                        ok = false;
                    }
                    if (!ok || retAddr == 0) break;
                    snprintf(line, sizeof(line),
                        "[CRASH] FRAME+%d EBP=0x%08X RET=0x%08X (game+0x%08X)\r\n",
                        depth, savedEbp, retAddr,
                        static_cast<unsigned>(g_gameBase != 0 && retAddr >= g_gameBase ? retAddr - g_gameBase : 0));
                    CrashLogRaw(line);
                    if (savedEbp <= frame || savedEbp - frame > 0x100000u) break;
                    frame = savedEbp;
                }
            }

            // Dump the first 48 stack words. They usually hold return
            // addresses and arguments that show where the crash came from.
            const unsigned* stack = reinterpret_cast<const unsigned*>(ctx->Esp);
            unsigned words[48];
            bool stackOk = false;
            __try {
                for (int i = 0; i < 48; ++i) {
                    words[i] = stack[i];
                }
                stackOk = true;
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                stackOk = false;
            }
            if (stackOk) {
                for (int i = 0; i < 48; i += 8) {
                    snprintf(line, sizeof(line),
                        "[CRASH] STACK+%02X: %08X %08X %08X %08X %08X %08X %08X %08X\r\n",
                        static_cast<unsigned>(i * 4), words[i], words[i + 1],
                        words[i + 2], words[i + 3], words[i + 4], words[i + 5],
                        words[i + 6], words[i + 7]);
                    CrashLogRaw(line);
                }
            }
        }
#endif
    }

    InterlockedDecrement(&g_vehLock);
    return EXCEPTION_CONTINUE_SEARCH;
}

static bool IsValidMissionId(int id)
{
    return id >= 1 && id <= 100;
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

    LogQuickSandbox("[INFO] hkStartSandbox(%u,%u) entered on %s.",
        (unsigned)mode, (unsigned)arg, g_offsets.versionLabel);

    __try {
        // 0. Do NOT clear the native direct-start flag here. The game reads
        //    the same flag on every frame of the loading screen and clears it
        //    itself when loading ends. Clearing it early skips the loading
        //    path and crashes in the text renderer (null font).
        LogQuickSandbox("[INFO] Direct-start flag on %s is %u (kept for the loading path).",
            g_offsets.versionLabel,
            (unsigned)*reinterpret_cast<volatile unsigned char*>(g_offsets.directFlag));

        // 1. Read the frontend manager and the mission that the sandbox setup
        //    screen selected. This is the same widget and getter that the
        //    game's own "Start" action (screen action 0x0B) uses. It returns
        //    100 for a custom map, where the custom map name comes from the
        //    second getter. On a direct start the menu was skipped, so the
        //    widget can be null; then the game's own mission is used.
        uintptr_t frontendMgr = 0;
        if (g_offsets.frontendMgr != 0) {
            frontendMgr = *reinterpret_cast<uintptr_t*>(g_offsets.frontendMgr);
        }
        uint32_t modeFlagsBefore = 0;
        if (g_offsets.modeFlags != 0) {
            modeFlagsBefore = *reinterpret_cast<volatile uint32_t*>(g_offsets.modeFlags);
        }
        LogQuickSandbox("[INFO] Frontend manager on %s: 0x%08X, modeFlags before = 0x%08X.",
            g_offsets.versionLabel, (unsigned)frontendMgr, (unsigned)modeFlagsBefore);

        int selectorId = -1;
        char customMapName[260];
        customMapName[0] = '\0';
        bool customMapIsString = false;

        if (frontendMgr != 0 && g_offsets.selectorGet != 0) {
            uintptr_t widget = 0;
            __try {
                widget = *reinterpret_cast<uintptr_t*>(frontendMgr + 0xa3);
                if (widget != 0) {
                    auto GetSelection = reinterpret_cast<tSelectorGet>(g_offsets.selectorGet);
                    selectorId = GetSelection(reinterpret_cast<void*>(widget));
                    LogQuickSandbox("[INFO] Mission selector widget 0x%08X returned id %d on %s.",
                        (unsigned)widget, selectorId, g_offsets.versionLabel);

                    if (selectorId == 100 && g_offsets.selectorGetCustom != 0) {
                        auto GetCustom = reinterpret_cast<tSelectorGetCustom>(g_offsets.selectorGetCustom);
                        const char* name = GetCustom(reinterpret_cast<void*>(widget));
                        LogQuickSandbox("[INFO] Custom map string pointer on %s: 0x%08X.",
                            g_offsets.versionLabel, (unsigned)(uintptr_t)name);
                        if (name != nullptr) {
                            strncpy(customMapName, name, sizeof(customMapName) - 1);
                            customMapName[sizeof(customMapName) - 1] = '\0';
                            customMapIsString = true;
                        }
                    }

                    // 1.00 maps some list ids through a byte table, exactly as
                    // its own action 0x0B does.
                    if (g_offsets.selectorMap != 0 && selectorId >= 0 && selectorId < 256 &&
                        (selectorId < 0x1e || selectorId > 0x27)) {
                        int mapped = (int)*reinterpret_cast<const unsigned char*>(
                            g_offsets.selectorMap + (uintptr_t)selectorId);
                        LogQuickSandbox("[INFO] Selector map on %s: id %d -> %d.",
                            g_offsets.versionLabel, selectorId, mapped);
                        selectorId = mapped;
                    }
                }
                else {
                    LogQuickSandbox("[WARN] Selector widget at frontend manager +0xA3 is null on %s.",
                        g_offsets.versionLabel);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                LogQuickSandbox("[ERROR] Exception 0x%08X while reading the mission selector on %s.",
                    static_cast<unsigned int>(GetExceptionCode()), g_offsets.versionLabel);
                selectorId = -1;
                customMapIsString = false;
            }
        }
        else {
            LogQuickSandbox("[WARN] No selector getter for %s; using the game mission.",
                g_offsets.versionLabel);
        }

        // 2. Read the mission that the game already has loaded (if any).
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
        LogQuickSandbox("[INFO] Mission loaded by the game on %s: id=%d.",
            g_offsets.versionLabel, (int)liveMissionId);

        // 3. Pick the mission: /sandbox:<id> wins, then the setup screen
        //    selector, then the mission the game already loaded, then the
        //    default. Other sandbox rule values (energy, economy, war,
        //    happiness) are stored in the game's own globals loaded from the
        //    user profile; the plugin never writes them, so the user's
        //    sandbox settings stay in effect.
        short chosenId = 0;
        const char* chosenSource = "none";
        bool chosenIsCustom = false;

        if (g_missionIdExplicit) {
            chosenId = g_targetSandboxId;
            chosenSource = "command line";
        }
        else if (IsValidMissionId(selectorId) &&
                 (selectorId != 100 || (customMapIsString && g_offsets.initMissionCustom != 0 &&
                                         g_offsets.missionStruct != 0))) {
            chosenId = static_cast<short>(selectorId);
            chosenSource = "setup screen selector";
            chosenIsCustom = (selectorId == 100);
        }
        else if (IsValidMissionId(liveMissionId)) {
            chosenId = liveMissionId;
            chosenSource = "game mission";
        }
        else {
            chosenId = g_targetSandboxId;
            chosenSource = "default";
        }
        LogQuickSandbox("[INFO] Chosen mission %d from %s on %s (selector=%d, loaded=%d, custom=%d).",
            (int)chosenId, chosenSource, g_offsets.versionLabel,
            selectorId, (int)liveMissionId, chosenIsCustom ? 1 : 0);

        if (chosenIsCustom) {
            auto InitCustom = reinterpret_cast<tInitMissionCustom>(g_offsets.initMissionCustom);
            InitCustom(reinterpret_cast<void*>(g_offsets.missionStruct), customMapName, 0);
            LogQuickSandbox("[INFO] Applied custom map \"%s\" on %s.",
                customMapName, g_offsets.versionLabel);
        }
        else if (chosenId != liveMissionId) {
            if (g_offsets.initMission != 0 && g_offsets.missionStruct != 0) {
                auto InitMission = reinterpret_cast<tInitMission>(g_offsets.initMission);
                InitMission(reinterpret_cast<void*>(g_offsets.missionStruct), chosenId, 0);
                LogQuickSandbox("[INFO] initMission(%d) called on %s.",
                    (int)chosenId, g_offsets.versionLabel);
            }
            else if (g_offsets.missionIdGlobal != 0) {
                *reinterpret_cast<int*>(g_offsets.missionIdGlobal) = chosenId;
                LogQuickSandbox("[INFO] Mission id global set to %d on %s.",
                    (int)chosenId, g_offsets.versionLabel);
            }
            else {
                LogQuickSandbox("[WARN] No mission writer for id %d on %s.",
                    (int)chosenId, g_offsets.versionLabel);
            }
        }
        else {
            LogQuickSandbox("[INFO] Keeping the mission and sandbox settings selected by the game on %s.",
                g_offsets.versionLabel);
        }

        short missionAfter = 0;
        __try {
            if (g_offsets.missionStruct != 0) {
                missionAfter = *reinterpret_cast<short*>(g_offsets.missionStruct + 4);
            }
            else if (g_offsets.missionIdGlobal != 0) {
                missionAfter = static_cast<short>(*reinterpret_cast<int*>(g_offsets.missionIdGlobal));
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            missionAfter = 0;
        }
        LogQuickSandbox("[INFO] Mission after adaptation on %s: id=%d.",
            g_offsets.versionLabel, (int)missionAfter);

        // 4. Build the frontend screens WITHOUT opening the main menu. The
        //    native direct-start branch skips the frontend build, so the
        //    screens and their fonts stay unbuilt and the mission-start code
        //    draws text with a null font and crashes. menuInit would also push
        //    the main menu screens; those stay on the frontend stack, show
        //    briefly during loading, and make Escape close the menu and crash.
        //    So run only the build step of the frontend update (frontend +0x1f
        //    state 1 -> 2) with mode 1. No screen is pushed.
        if (frontendMgr != 0 && g_offsets.frontendUpdate != 0) {
            __try {
                int frontendState = *reinterpret_cast<volatile int*>(frontendMgr + 0x1f);
                auto Update = reinterpret_cast<tFrontendUpdate>(g_offsets.frontendUpdate);
                Update(reinterpret_cast<void*>(frontendMgr), 1);
                LogQuickSandbox("[INFO] Frontend build (screenUpdate mode 1) called on %s (state before=%d, stack index=%d).",
                    g_offsets.versionLabel, frontendState,
                    (int)*reinterpret_cast<volatile int*>(frontendMgr + 0x33));
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                LogQuickSandbox("[WARN] Exception 0x%08X in frontend build on %s.",
                    static_cast<unsigned int>(GetExceptionCode()), g_offsets.versionLabel);
            }

            if (chosenIsCustom) {
                auto InitCustom = reinterpret_cast<tInitMissionCustom>(g_offsets.initMissionCustom);
                InitCustom(reinterpret_cast<void*>(g_offsets.missionStruct), customMapName, 0);
            }
            else if (g_offsets.initMission != 0 && g_offsets.missionStruct != 0) {
                auto InitMission = reinterpret_cast<tInitMission>(g_offsets.initMission);
                InitMission(reinterpret_cast<void*>(g_offsets.missionStruct), chosenId, 0);
            }
            else if (g_offsets.missionIdGlobal != 0) {
                *reinterpret_cast<int*>(g_offsets.missionIdGlobal) = chosenId;
            }
        }

        // 4b. Select the default font for the loading screen text. The menu
        //    screens set the current-font pointer while they draw. Without
        //    the menu it is still null, and the loading screen text draw
        //    (screen text with the current font) crashes on a null font.
        //    1.02 sets it at startup; the other builds need this.
        if (g_offsets.currentFont != 0 && g_offsets.defaultFont != 0) {
            __try {
                uintptr_t* current = reinterpret_cast<uintptr_t*>(g_offsets.currentFont);
                uintptr_t def = *reinterpret_cast<uintptr_t*>(g_offsets.defaultFont);
                if (*current == 0 && def != 0) {
                    *current = def;
                    LogQuickSandbox("[INFO] Current font was null on %s; set it to the default font 0x%08X.",
                        g_offsets.versionLabel, (unsigned)def);
                }
                else {
                    LogQuickSandbox("[INFO] Current font on %s: 0x%08X (default 0x%08X).",
                        g_offsets.versionLabel, (unsigned)*current, (unsigned)def);
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
                LogQuickSandbox("[WARN] Exception 0x%08X while setting the current font on %s.",
                    static_cast<unsigned int>(GetExceptionCode()), g_offsets.versionLabel);
            }
        }

        // 5. Clear the sandbox setup screen mode bit, as the menu does.
        if (g_offsets.modeFlags != 0) {
            uint32_t before = *reinterpret_cast<volatile uint32_t*>(g_offsets.modeFlags);
            uint32_t after = before & ~2u;
            *reinterpret_cast<volatile uint32_t*>(g_offsets.modeFlags) = after;
            LogQuickSandbox("[INFO] modeFlags on %s: before=0x%08X after=0x%08X.",
                g_offsets.versionLabel, (unsigned)before, (unsigned)after);
        }

        // 5. Jump straight into the station: set the frontend action byte at
        //    +0x18 to 1 ("launch the mission now") and call the frontend
        //    action dispatcher. Do NOT call the native startSandbox first: it
        //    opens the old sandbox setup screen state. Do NOT set +0x19: that
        //    byte closes the active screen with the menu close animation, and
        //    no screen is open here. Clear +0x18 after the dispatch so the
        //    frontend does not run the launch action a second time.
        if (frontendMgr != 0 && g_offsets.actionDispatch != 0) {
            g_hasLaunched = true;
            LogQuickSandbox("[OK] Starting Sandbox %d directly on %s (skipping the setup screen).",
                (int)chosenId, g_offsets.versionLabel);
            LogQuickSandbox("[INFO] Frontend manager 0x%08X: +19 before = %u, +18 before = %u.",
                (unsigned)frontendMgr,
                (unsigned)*reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x19),
                (unsigned)*reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x18));

            *reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x18) = 1;
            auto Dispatch = reinterpret_cast<tActionDispatch>(g_offsets.actionDispatch);
            Dispatch(frontendMgr);
            *reinterpret_cast<volatile unsigned char*>(frontendMgr + 0x18) = 0;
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
    if (g_unknownBuild) {
        SP_LogSetStatus("QuickSandbox", "disabled (unknown build)");
    } else if (g_bootHookInstalled) {
        SP_LogSetStatus("QuickSandbox", "active");
    } else if (g_sandboxArgPresent) {
        SP_LogSetStatus("QuickSandbox", "waiting for boot hook");
    } else {
        SP_LogSetStatus("QuickSandbox", "idle (no /sandbox)");
    }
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
            SP_LogSetStatus("QuickSandbox", "idle (no /sandbox)");
            return TRUE;
        }

        g_sandboxArgPresent = true;

        if (!SP_LogAvailable()) {
            char logPath[MAX_PATH];
            snprintf(logPath, sizeof(logPath), "%s\\QuickSandbox.log", g_pluginDir);
            FILE* f = fopen(logPath, "w");
            if (f) fclose(f);
        }

        g_gameBase = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
        LogQuickSandbox("[INIT] /sandbox flag detected (target mission ID: %d).", (int)g_targetSandboxId);
        LogQuickSandbox("[INIT] Game base 0x%08X, command line: %s",
            (unsigned)g_gameBase, cmdLine ? cmdLine : "");

        // Select the address set of the running build (1.00, 1.01, 1.01.1-b3,
        // 1.01.1-b3_debug or 1.02); unknown builds stay inert.
        if (!DetectGameVersion()) {
            g_sandboxArgPresent = false;
            g_unknownBuild = true;
            SP_LogSetStatus("QuickSandbox", "disabled (unknown build)");
            return TRUE;
        }

        g_vehHandle = AddVectoredExceptionHandler(1, &VectoredCrashLogger);
        if (g_vehHandle != nullptr) {
            LogQuickSandbox("[OK] Crash logger (VEH) installed.");
        }
        else {
            LogQuickSandbox("[WARN] AddVectoredExceptionHandler failed (error %lu).",
                (unsigned long)GetLastError());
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
        SP_LogSetStatus("QuickSandbox", "stopped");
        if (g_vehHandle != nullptr) {
            RemoveVectoredExceptionHandler(g_vehHandle);
            g_vehHandle = nullptr;
        }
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
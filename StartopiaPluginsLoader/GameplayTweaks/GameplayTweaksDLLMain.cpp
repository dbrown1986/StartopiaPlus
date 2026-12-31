// GameplayTweaks plugin for StartopiaPluginsLoader.dll.
// Loads from the plugins folder and works across all supported Startopia versions.
//
// Menu: press F11 to show or hide the menu.
// Tweaks:
//   - Memau targetable  (peep type 20 / 0x14) - target as a hostile opponent
//   - Vermin targetable (peep type 19 / 0x13) - target as a hostile opponent

#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include "../../Shared/MinHook.h"
#include "StartopiaPluginAPI.h"

// Dear ImGui Headers (External DX11 + Win32 Overlay)
#include "../../Shared/imgui.h"
#include "../../Shared/imgui_impl_win32.h"
#include "../../Shared/imgui_impl_dx11.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ==============================================================================
// Global Configuration & Runtime State
// ==============================================================================

static const int   TOGGLE_VK   = VK_F11;
static const int   PEEP_VERMIN = 19;
static const int   PEEP_MEMAU  = 20;

static bool  g_memauTargetable  = false;
static bool  g_verminTargetable = false;

static HMODULE g_hSelfModule = nullptr;
static bool    g_pluginInitialized = false;

static char g_iniPath[MAX_PATH * 2]{};
static char g_logPath[MAX_PATH * 2]{};
static FILE* g_logFile = nullptr;

static HWND  g_menuHwnd = nullptr;
static bool  g_menuVisible = false;

static uintptr_t g_baseAddress = 0;
static DWORD     g_gameTimeStamp = 0;

// ==============================================================================
// Logging & Paths
// ==============================================================================

static void StripToDirectory(char* path)
{
    char* lastSlash = nullptr;
    for (char* p = path; *p; ++p) {
        if (*p == '\\' || *p == '/') lastSlash = p;
    }
    if (lastSlash) *(lastSlash + 1) = '\0';
}

static void ResolvePluginPath(const char* fileName, char* out, size_t outSize)
{
    char dir[MAX_PATH * 2]{};
    DWORD len = g_hSelfModule ? GetModuleFileNameA(g_hSelfModule, dir, static_cast<DWORD>(sizeof(dir))) : 0;
    if (len == 0) {
        GetCurrentDirectoryA(static_cast<DWORD>(sizeof(dir)), dir);
    }
    StripToDirectory(dir);
    snprintf(out, outSize, "%s%s%s", dir, dir[0] ? "\\" : "", fileName);
}

static void LogMsg(const char* fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    if (SP_LogWrite("GameplayTweaks", "INFO", msg)) return;
    if (!g_logFile) return;
    fputs(msg, g_logFile);
    fflush(g_logFile);
}

// ==============================================================================
// INI Configuration (StartopiaGameplayTweaks.ini beside the DLL in plugins\)
// ==============================================================================

static void LoadOrCreateIniConfig()
{
    if (GetFileAttributesA(g_iniPath) == INVALID_FILE_ATTRIBUTES) {
        WritePrivateProfileStringA("GameplayTweaks", "MemauTargetable", "false", g_iniPath);
        WritePrivateProfileStringA("GameplayTweaks", "VerminTargetable", "false", g_iniPath);
    }

    g_memauTargetable  = GetPrivateProfileIntA("GameplayTweaks", "MemauTargetable", 0, g_iniPath) != 0;
    g_verminTargetable = GetPrivateProfileIntA("GameplayTweaks", "VerminTargetable", 0, g_iniPath) != 0;
}

static void SaveIniConfig()
{
    WritePrivateProfileStringA("GameplayTweaks", "MemauTargetable",
        g_memauTargetable ? "true" : "false", g_iniPath);
    WritePrivateProfileStringA("GameplayTweaks", "VerminTargetable",
        g_verminTargetable ? "true" : "false", g_iniPath);
}

// ==============================================================================
// Game Build Offsets
// ==============================================================================
//
// The hooked function is the engine's "can the cursor attack the peep under it"
// check. The game calls it every frame to pick the cursor image, and again on
// click to accept or refuse the order. It returns:
//   1 = attack allowed (the game shows the attack cursor)
//   2 = attack not allowed (the game shows the no-go cursor and plays no-go)
//   0 = something else
// For peep objects (kind 1) the stock code allows type 0x15 (spawn) directly,
// but returns 2 for types 0x13 (vermin) and 0x14 (memau).
//
//   1.00               FUN_00519060   0x00519060
//   1.01 / 1.01b       FUN_00521390   0x00521390
//   1.01.1-b3          FUN_005d70c0   0x005D70C0
//   1.01.1-b3_debug    FUN_005db970   0x005DB970
//   1.02               FUN_00553200   0x00553200
//
// The detour reads the peep under the cursor from the game's own data:
//   cursorTargetId = ushort object id under the cursor
//   objectTable    = table of object pointers, entry = table + id * 8
//
// SizeOfImage is NOT used for detection. StartopiaPlusPatcher and other tools
// add sections and change SizeOfImage, so a patched exe has the same code as
// the stock build but a different image size. We match the PE TimeDateStamp
// and verify the first 40 bytes of the attack check function instead.
//

static const DWORD GAME_PREFERRED_BASE = 0x00400000;

struct GameOffsets {
    const char* versionLabel;
    DWORD       timestamp;
    DWORD       attackCheck;       // virtual address (preferred base 0x00400000)
    BYTE        sig[40];           // first 40 bytes of attackCheck
    DWORD       cursorTargetId;    // virtual address of ushort object id under cursor
    DWORD       objectTable;       // virtual address of object pointer table
};

static const GameOffsets OFFSETS_1_00 = {
    "Retail 1.00", 0x3B1043EA, 0x00519060,
    { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x24, 0xB9, 0x10, 0x13, 0x9B,
      0x00, 0xE8, 0x10, 0x43, 0x01, 0x00, 0x25, 0xFF, 0x00, 0x00,
      0x00, 0x85, 0xC0, 0x74, 0x0A, 0xB8, 0x02, 0x00, 0x00, 0x00,
      0xE9, 0xB1, 0x02, 0x00, 0x00, 0x83, 0x3D, 0xB8, 0x39, 0x9B },
    0x009FB200, 0x007FF544
};
static const GameOffsets OFFSETS_1_01 = {
    "1.01 / 1.01b", 0x3B727110, 0x00521390,
    { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x24, 0xB9, 0xE0, 0xE3, 0x9B,
      0x00, 0xE8, 0xA0, 0x47, 0x01, 0x00, 0x25, 0xFF, 0x00, 0x00,
      0x00, 0x85, 0xC0, 0x74, 0x0A, 0xB8, 0x02, 0x00, 0x00, 0x00,
      0xE9, 0xB1, 0x02, 0x00, 0x00, 0x83, 0x3D, 0x40, 0x0B, 0x9C },
    0x00A08540, 0x0080C02C
};
static const GameOffsets OFFSETS_1_01_1_B3 = {
    "1.01.1-b3", 0x60985B0A, 0x005D70C0,
    { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C, 0xB9, 0x90, 0x62, 0xA7,
      0x00, 0xE8, 0x60, 0x8C, 0x03, 0x00, 0x0F, 0xB6, 0xC0, 0x85,
      0xC0, 0x74, 0x0A, 0xB8, 0x02, 0x00, 0x00, 0x00, 0xE9, 0x83,
      0x02, 0x00, 0x00, 0x83, 0x3D, 0xE0, 0xE2, 0xBA, 0x00, 0x00 },
    0x0083E2A0, 0x00A95B14
};
static const GameOffsets OFFSETS_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug", 0x625AC486, 0x005DB970,
    { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C, 0xB9, 0xE0, 0x37, 0xA8,
      0x00, 0xE8, 0xA0, 0x8C, 0x03, 0x00, 0x0F, 0xB6, 0xC0, 0x85,
      0xC0, 0x74, 0x0A, 0xB8, 0x02, 0x00, 0x00, 0x00, 0xE9, 0x83,
      0x02, 0x00, 0x00, 0x83, 0x3D, 0x40, 0xB8, 0xBB, 0x00, 0x00 },
    0x0084B460, 0x00AA306C
};
static const GameOffsets OFFSETS_1_02 = {
    "1.02 Experimental", 0x4129209B, 0x00553200,
    { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x24, 0xB9, 0x40, 0x07, 0xA8,
      0x00, 0xE8, 0x00, 0x3E, 0x01, 0x00, 0x0F, 0xB6, 0xC0, 0x85,
      0xC0, 0x74, 0x0A, 0xB8, 0x02, 0x00, 0x00, 0x00, 0xE9, 0xA5,
      0x02, 0x00, 0x00, 0x83, 0x3D, 0x54, 0x2A, 0xA8, 0x00, 0x00 },
    0x00ACA56C, 0x0096478C
};

static const GameOffsets* g_offsets = nullptr;
static DWORD g_gameSizeOfImage = 0;

static uintptr_t ToRuntimeAddress(DWORD va)
{
    return g_baseAddress + static_cast<uintptr_t>(va - GAME_PREFERRED_BASE);
}

static bool CheckBytesAtVA(DWORD va, const BYTE* expected, size_t len)
{
    __try {
        const BYTE* ptr = reinterpret_cast<const BYTE*>(ToRuntimeAddress(va));
        return memcmp(ptr, expected, len) == 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static const GameOffsets* DetectGameBuild()
{
    g_baseAddress = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    g_gameTimeStamp = 0;
    g_gameSizeOfImage = 0;

    if (g_baseAddress == 0) return nullptr;

    __try {
        const IMAGE_DOS_HEADER* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_baseAddress);
        const IMAGE_NT_HEADERS* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(g_baseAddress + dos->e_lfanew);
        g_gameTimeStamp = nt->FileHeader.TimeDateStamp;
        g_gameSizeOfImage = nt->OptionalHeader.SizeOfImage;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }

    const GameOffsets* const table[] = {
        &OFFSETS_1_00, &OFFSETS_1_01, &OFFSETS_1_01_1_B3,
        &OFFSETS_1_01_1_B3_DEBUG, &OFFSETS_1_02
    };

    // Exact TimeDateStamp match first, confirmed by the code signature.
    for (const GameOffsets* entry : table) {
        if (entry->timestamp == g_gameTimeStamp) {
            if (CheckBytesAtVA(entry->attackCheck, entry->sig, sizeof(entry->sig))) {
                LogMsg("[VERSION] Detected Startopia %s (TimeStamp=0x%08X, SizeOfImage=0x%08X).\n",
                    entry->versionLabel, g_gameTimeStamp, g_gameSizeOfImage);
                return entry;
            }
            LogMsg("[WARN] TimeStamp matches %s but code signature does not; trying other builds.\n",
                entry->versionLabel);
        }
    }

    // Repacked builds keep the code bytes but may change the PE TimeDateStamp.
    for (const GameOffsets* entry : table) {
        if (CheckBytesAtVA(entry->attackCheck, entry->sig, sizeof(entry->sig))) {
            LogMsg("[VERSION] Detected Startopia %s by code signature (TimeStamp=0x%08X, SizeOfImage=0x%08X).\n",
                entry->versionLabel, g_gameTimeStamp, g_gameSizeOfImage);
            return entry;
        }
    }

    LogMsg("[WARN] Unknown Startopia build (TimeStamp=0x%08X, SizeOfImage=0x%08X); hooks skipped.\n",
        g_gameTimeStamp, g_gameSizeOfImage);
    return nullptr;
}

// ==============================================================================
// Attack Target Check Hook
// ==============================================================================
//
// The engine function takes no arguments and returns 0, 1 or 2.
// The game calls it with the cursor-targeted peep in its global table.

typedef int(__cdecl* tAttackCheck)(void);
typedef int(__fastcall* tPeepType)(void* self, void* edx);
typedef unsigned int(__fastcall* tObjectKind)(void* self, void* edx);

static tAttackCheck pOriginalAttackCheck = nullptr;

static int GetPeepType(int* peep)
{
    if (!peep) return -1;
    int** vtable = *reinterpret_cast<int***>(peep);
    if (!vtable) return -1;
    tPeepType getType = reinterpret_cast<tPeepType>(vtable[0x1c / sizeof(int)]);
    if (!getType) return -1;
    return getType(peep, nullptr);
}

static bool IsTargetableType(int* peep)
{
    if (!peep) return false;
    int** vtable = *reinterpret_cast<int***>(peep);
    if (!vtable) return false;
    tObjectKind getKind = reinterpret_cast<tObjectKind>(vtable[0x18 / sizeof(int)]);
    if (!getKind || getKind(peep, nullptr) != 1) return false;

    // Flag at +0xbc (the engine reads "(int*)peep + 0x2f"): set when the peep is
    // gone; the engine refuses to target such peeps.
    if ((*reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(peep) + 0xbc) & 0x80) != 0)
        return false;

    int type = GetPeepType(peep);
    if (type == PEEP_MEMAU && g_memauTargetable) return true;
    if (type == PEEP_VERMIN && g_verminTargetable) return true;
    return false;
}

// ==============================================================================
// Target Priority Keep-Alive
// ==============================================================================
// A peep stores its attack target priority as one byte per player at +0x5c
// (index = player index, from the peep's own vtable getter/setter, slots
// 0x58 / 0x54). Clicking a valid target sets the local player's byte to 1.
//
// The peep's own update (vtable slot 0xA8) runs the check that assigns
// attackers, and clears the byte when the target is dead or outside the
// player's sector bounds (player object +0x1785 / +0x1791 per deck). Stock
// type 0x15 (spawn) is re-marked every update by the player code; types
// 0x13 (vermin) and 0x14 (memau) are not, so their marker disappears.
//
// While a memau/vermin target is active the detours below:
//   - temporarily widen the local player's sector bounds for the call so the
//     engine's assignment check passes;
//   - restore the priority byte if the engine still clears it;
//   - keep the priority byte when the peep's own AI sets its target object to
//     the player object (slot 0x0C calls the priority setter with 0).
//
// All game functions are reached through the peep's vtable, so these hooks
// work on every supported build without extra hard-coded addresses.

typedef unsigned char (__fastcall *tPrioGet)(void* self, void* edx, void* playerObj);
typedef void          (__fastcall *tPrioSet)(void* self, void* edx, void* playerObj, unsigned char value);
typedef unsigned char (__fastcall *tPeepAlive)(void* self, void* edx);
typedef void          (__fastcall *tSetTarget)(void* self, void* edx, void* target);
typedef void          (__fastcall *tPeepTick)(void* self, void* edx);

static bool         g_peepHooksReady    = false;
static void*        g_hookedPeepVtable  = nullptr;
static tPeepTick    pOriginalPeepTick   = nullptr;
static tSetTarget   pOriginalSetTarget  = nullptr;

struct ActiveTarget {
    volatile int   inUse;
    int*           peep;
    int            type;
    unsigned short id;
    int            playerIndex;
    int*           playerObj;
    unsigned int   ticks;
};
static ActiveTarget g_activeTarget{};
static int* g_pendingPeep = nullptr;
static unsigned short g_pendingId = 0;
static bool g_loggedHover = false;

static void* GetPeepSlot(int* peep, size_t slot)
{
    if (!peep) return nullptr;
    int** vtable = *reinterpret_cast<int***>(peep);
    if (!vtable) return nullptr;
    return reinterpret_cast<void*>(vtable[slot / sizeof(int)]);
}

static int ObjectKind(void* obj)
{
    if (!obj) return -1;
    void* fn = GetPeepSlot(reinterpret_cast<int*>(obj), 0x18);
    if (!fn) return -1;
    __try {
        return reinterpret_cast<tObjectKind>(fn)(obj, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

static bool PeepIsAlive(int* peep)
{
    void* fn = GetPeepSlot(peep, 0x60);
    if (!fn) return false;
    __try {
        return reinterpret_cast<tPeepAlive>(fn)(peep, nullptr) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static unsigned char PeepPrioGet(int* peep, void* playerObj)
{
    void* fn = GetPeepSlot(peep, 0x58);
    if (!fn) return 0;
    __try {
        return reinterpret_cast<tPrioGet>(fn)(peep, nullptr, playerObj);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static void PeepPrioSet(int* peep, void* playerObj, unsigned char value)
{
    void* fn = GetPeepSlot(peep, 0x54);
    if (!fn) return;
    __try {
        reinterpret_cast<tPrioSet>(fn)(peep, nullptr, playerObj, value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static int* FindPlayerObject(int* peep, int playerIndex)
{
    int* result = nullptr;
    __try {
        for (unsigned int id = 1; id < 0x4000; ++id) {
            int* obj = *reinterpret_cast<int**>(
                ToRuntimeAddress(g_offsets->objectTable) + static_cast<size_t>(id) * 8);
            if (!obj) continue;
            if (ObjectKind(obj) != 7) continue;
            if (PeepPrioGet(peep, obj) != 0) {
                result = obj;
                break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    LogMsg("[KEEP] player object for index %d = %p (found=%d).\n", playerIndex, result, result ? 1 : 0);
    return result;
}

static void __fastcall hkPeepTick(void* self, void* edx)
{
    int* peep = reinterpret_cast<int*>(self);
    bool keep = g_activeTarget.inUse && g_activeTarget.peep == peep &&
                (g_memauTargetable || g_verminTargetable);

    if (!keep) {
        pOriginalPeepTick(self, edx);
        return;
    }

    unsigned char beforePrio[8]{};
    unsigned char beforeCount[8]{};
    int oldLeft[4]{};
    int oldRight[4]{};
    bool widened = false;
    int* playerObj = g_activeTarget.playerObj;
    int idx = g_activeTarget.playerIndex;

    __try {
        memcpy(beforePrio, reinterpret_cast<char*>(peep) + 0x5c, sizeof(beforePrio));
        memcpy(beforeCount, reinterpret_cast<char*>(peep) + 0x60, sizeof(beforeCount));
        if (playerObj) {
            for (int d = 0; d < 4; ++d) {
                int* pl = reinterpret_cast<int*>(reinterpret_cast<char*>(playerObj) + 0x1785 + d * 4);
                int* pr = reinterpret_cast<int*>(reinterpret_cast<char*>(playerObj) + 0x1791 + d * 4);
                oldLeft[d] = *pl;
                oldRight[d] = *pr;
                *pl = 0;
                *pr = 0xff;
            }
            widened = true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        widened = false;
    }

    pOriginalPeepTick(self, edx);

    if (widened) {
        __try {
            for (int d = 0; d < 4; ++d) {
                *reinterpret_cast<int*>(reinterpret_cast<char*>(playerObj) + 0x1785 + d * 4) = oldLeft[d];
                *reinterpret_cast<int*>(reinterpret_cast<char*>(playerObj) + 0x1791 + d * 4) = oldRight[d];
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }

    __try {
        unsigned char afterPrio[8]{};
        memcpy(afterPrio, reinterpret_cast<char*>(peep) + 0x5c, sizeof(afterPrio));
        bool alive = PeepIsAlive(peep);
        if (idx >= 0 && idx < 4 && beforePrio[idx] != 0 && afterPrio[idx] == 0) {
            if (alive) {
                memcpy(reinterpret_cast<char*>(peep) + 0x5c, beforePrio, sizeof(beforePrio));
                memcpy(reinterpret_cast<char*>(peep) + 0x60, beforeCount, sizeof(beforeCount));
                LogMsg("[KEEP] id=%u tick cleared priority (widened=%d flags=0x%02X); restored.\n",
                    static_cast<unsigned>(g_activeTarget.id), widened ? 1 : 0,
                    static_cast<unsigned>(*reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(peep) + 0x3e)));
            } else {
                LogMsg("[KEEP] id=%u tick cleared priority because peep is not alive; not restored.\n",
                    static_cast<unsigned>(g_activeTarget.id));
            }
        }
        if ((g_activeTarget.ticks % 600) == 0) {
            LogMsg("[KEEP] tick id=%u type=%d flags=0x%02X prio=%02X %02X %02X %02X alive=%d widened=%d.\n",
                static_cast<unsigned>(g_activeTarget.id), g_activeTarget.type,
                static_cast<unsigned>(*reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(peep) + 0x3e)),
                afterPrio[0], afterPrio[1], afterPrio[2], afterPrio[3], alive ? 1 : 0, widened ? 1 : 0);
        }
        g_activeTarget.ticks++;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static void __fastcall hkSetTarget(void* self, void* edx, void* target)
{
    int* peep = reinterpret_cast<int*>(self);
    int* tgt = reinterpret_cast<int*>(target);
    unsigned char saved = 0;
    bool protect = false;

    if (tgt && g_activeTarget.inUse && g_activeTarget.peep == peep) {
        __try {
            if (ObjectKind(tgt) == 7) {
                saved = PeepPrioGet(peep, tgt);
                protect = saved != 0;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            protect = false;
        }
    }

    pOriginalSetTarget(self, edx, target);

    if (protect) {
        __try {
            if (PeepPrioGet(peep, tgt) == 0) {
                PeepPrioSet(peep, tgt, saved);
                LogMsg("[KEEP] id=%u setTarget(kind 7) cleared priority; restored to %u.\n",
                    static_cast<unsigned>(g_activeTarget.id), static_cast<unsigned>(saved));
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

static void EnsurePeepHooks(int* peep)
{
    if (g_peepHooksReady || !peep) return;
    __try {
        int** vtable = *reinterpret_cast<int***>(peep);
        if (!vtable) return;
        void* tick = reinterpret_cast<void*>(vtable[0xa8 / sizeof(int)]);
        void* setTarget = reinterpret_cast<void*>(vtable[0x0c / sizeof(int)]);
        if (!tick || !setTarget) return;

        g_peepHooksReady = true;
        g_hookedPeepVtable = vtable;

        MH_STATUS s1 = MH_CreateHook(tick, reinterpret_cast<LPVOID>(&hkPeepTick),
            reinterpret_cast<LPVOID*>(&pOriginalPeepTick));
        MH_STATUS s2 = MH_CreateHook(setTarget, reinterpret_cast<LPVOID>(&hkSetTarget),
            reinterpret_cast<LPVOID*>(&pOriginalSetTarget));
        if (s1 != MH_OK || s2 != MH_OK) {
            LogMsg("[WARN] Peep hooks not installed (tick status=%d, setTarget status=%d).\n",
                static_cast<int>(s1), static_cast<int>(s2));
            return;
        }
        MH_EnableHook(tick);
        MH_EnableHook(setTarget);
        LogMsg("[OK] Hooked peep priority tick at %p and target setter at %p.\n", tick, setTarget);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static void UpdateHoverTarget(int* peep, unsigned short id)
{
    __try {
        if (!g_peepHooksReady) { g_pendingPeep = peep; g_pendingId = id; }
        unsigned char* prio = reinterpret_cast<unsigned char*>(peep) + 0x5c;
        if (!g_activeTarget.inUse) {
            g_pendingPeep = peep;
            g_pendingId = id;
            if (!g_loggedHover) {
                g_loggedHover = true;
                LogMsg("[HOVER] First targetable peep id=%u type=%d prio=%02X %02X %02X %02X.\n",
                    static_cast<unsigned>(id), GetPeepType(peep),
                    prio[0], prio[1], prio[2], prio[3]);
            }
        }
        int found = -1;
        for (int i = 0; i < 4; ++i) {
            if (prio[i] != 0) { found = i; break; }
        }
        if (found >= 0 && (g_activeTarget.peep != peep || g_activeTarget.playerIndex != found)) {
            g_pendingPeep = peep;
            g_pendingId = id;
            g_activeTarget.peep = peep;
            g_activeTarget.type = GetPeepType(peep);
            g_activeTarget.id = id;
            g_activeTarget.playerIndex = found;
            g_activeTarget.playerObj = nullptr;
            g_activeTarget.ticks = 0;
            g_activeTarget.inUse = 1;
            LogMsg("[TARGET] Active id=%u type=%d index=%d prio=%02X %02X %02X %02X.\n",
                static_cast<unsigned>(id), g_activeTarget.type, found,
                prio[0], prio[1], prio[2], prio[3]);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

static void MaintainActiveTarget()
{
    if (g_pendingPeep && !g_peepHooksReady) {
        __try {
            int* cur = *reinterpret_cast<int**>(
                ToRuntimeAddress(g_offsets->objectTable) + static_cast<size_t>(g_pendingId) * 8);
            if (cur == g_pendingPeep) {
                EnsurePeepHooks(g_pendingPeep);
            } else {
                g_pendingPeep = nullptr;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            g_pendingPeep = nullptr;
        }
    }

    if (!g_activeTarget.inUse) return;
    if (!g_memauTargetable && !g_verminTargetable) {
        LogMsg("[TARGET] Toggle off; releasing id=%u.\n", static_cast<unsigned>(g_activeTarget.id));
        g_activeTarget.inUse = 0;
        g_activeTarget.peep = nullptr;
        return;
    }

    int* peep = g_activeTarget.peep;
    bool valid = false;
    unsigned int prio = 0;
    int alive = 0;
    __try {
        int* cur = *reinterpret_cast<int**>(
            ToRuntimeAddress(g_offsets->objectTable) + static_cast<size_t>(g_activeTarget.id) * 8);
        valid = (cur == peep) && IsTargetableType(peep);
        if (valid) {
            prio = *reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(peep) + 0x5c + g_activeTarget.playerIndex);
            alive = PeepIsAlive(peep) ? 1 : 0;
            if (prio == 0 || !alive) valid = false;
        }
        if (valid && !g_activeTarget.playerObj) {
            g_activeTarget.playerObj = FindPlayerObject(peep, g_activeTarget.playerIndex);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        valid = false;
    }

    if (!valid) {
        LogMsg("[TARGET] Released id=%u (prio=%u alive=%d).\n",
            static_cast<unsigned>(g_activeTarget.id), prio, alive);
        g_activeTarget.inUse = 0;
        g_activeTarget.peep = nullptr;
    }
}

static int __cdecl hkAttackCheck()
{
    int result = pOriginalAttackCheck();
    if (result == 1) return 1;
    if (!g_memauTargetable && !g_verminTargetable) return result;

    __try {
        unsigned short id = *reinterpret_cast<const unsigned short*>(
            ToRuntimeAddress(g_offsets->cursorTargetId));
        if (id == 0) return result;

        int* peep = *reinterpret_cast<int**>(
            ToRuntimeAddress(g_offsets->objectTable) + static_cast<size_t>(id) * 8);
        if (IsTargetableType(peep)) {
            UpdateHoverTarget(peep, id);
            return 1;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return result;
    }
    return result;
}

static void InstallAttackTargetHook()
{
    g_offsets = DetectGameBuild();
    if (!g_offsets) return;

    MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        LogMsg("[ERROR] MH_Initialize failed (status %d).\n", static_cast<int>(status));
        return;
    }

    void* target = reinterpret_cast<void*>(ToRuntimeAddress(g_offsets->attackCheck));
    if (MH_CreateHook(target, reinterpret_cast<LPVOID>(&hkAttackCheck),
            reinterpret_cast<LPVOID*>(&pOriginalAttackCheck)) != MH_OK) {
        LogMsg("[ERROR] MH_CreateHook(attackCheck at 0x%08X) failed.\n",
            static_cast<unsigned>(g_offsets->attackCheck));
        return;
    }
    if (MH_EnableHook(target) != MH_OK) {
        LogMsg("[ERROR] MH_EnableHook(attackCheck) failed.\n");
        return;
    }

    LogMsg("[OK] Hooked attackCheck at 0x%08X (VA 0x%08X).\n",
        static_cast<unsigned>(reinterpret_cast<uintptr_t>(target)),
        static_cast<unsigned>(g_offsets->attackCheck));
}

// ==============================================================================
// External DirectX 11 + Dear ImGui Overlay Window
// ==============================================================================

static ID3D11Device*           g_pd3dDevice = nullptr;
static ID3D11DeviceContext*    g_pd3dDeviceContext = nullptr;
static IDXGISwapChain*         g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

static void CreateRenderTarget()
{
    ID3D11Texture2D* pBackBuffer = nullptr;
    if (SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
        pBackBuffer->Release();
    }
}

static void CleanupRenderTarget()
{
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

static bool CreateDeviceD3D(HWND hWnd)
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

    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
        &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
            &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    }
    if (FAILED(res)) return false;

    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

static void SetMenuVisibility(bool visible)
{
    g_menuVisible = visible;
    if (!g_menuHwnd) return;
    ShowWindow(g_menuHwnd, visible ? SW_SHOW : SW_HIDE);
    if (visible) {
        SetWindowPos(g_menuHwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        UpdateWindow(g_menuHwnd);
    }
}

static LRESULT CALLBACK OverlayWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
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

static void RenderMenuContents()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::Begin("Startopia Gameplay Tweaks", nullptr, flags);

    ImGui::Text("Gameplay Tweaks");
    if (g_offsets) {
        ImGui::SameLine();
        ImGui::TextDisabled("| Game Build: %s", g_offsets->versionLabel);
    }
    ImGui::Separator();

    bool changed = false;
    if (ImGui::Checkbox("Memau targetable", &g_memauTargetable)) changed = true;
    if (ImGui::Checkbox("Vermin targetable", &g_verminTargetable)) changed = true;
    if (changed) SaveIniConfig();

    ImGui::Separator();
    ImGui::TextDisabled("Press F11 to show or hide this menu.");

    ImGui::End();
}

static void RunOverlayLoop()
{
    const char* className = "StartopiaGameplayTweaksOverlay";
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = className;
    RegisterClassExA(&wc);

    g_menuHwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        className,
        "Startopia Gameplay Tweaks",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        40, 40, 380, 190,
        nullptr, nullptr, wc.hInstance, nullptr);

    if (!g_menuHwnd || !CreateDeviceD3D(g_menuHwnd)) {
        LogMsg("[ERROR] DX11 init failed for ImGui menu.\n");
        CleanupDeviceD3D();
        if (g_menuHwnd) DestroyWindow(g_menuHwnd);
        g_menuHwnd = nullptr;
        UnregisterClassA(className, wc.hInstance);
        return;
    }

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

        if (GetAsyncKeyState(TOGGLE_VK) & 1) {
            SetMenuVisibility(!g_menuVisible);
        }

        MaintainActiveTarget();

        if (g_menuVisible && g_pd3dDevice != nullptr) {
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            RenderMenuContents();

            ImGui::Render();
            g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
            g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clearColor);
            ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

            g_pSwapChain->Present(1, 0);
        }
        else {
            Sleep(20);
        }
    }
}

// ==============================================================================
// Background Initialization Thread
// ==============================================================================

static DWORD WINAPI MainThread(LPVOID)
{
    Sleep(1000);

    ResolvePluginPath("StartopiaGameplayTweaks.ini", g_iniPath, sizeof(g_iniPath));
    ResolvePluginPath("GameplayTweaks.log", g_logPath, sizeof(g_logPath));
    if (!SP_LogAvailable()) {
        g_logFile = fopen(g_logPath, "w");
    }

    LoadOrCreateIniConfig();
    LogMsg("[INIT] Startopia Gameplay Tweaks loaded. MemauTargetable=%d VerminTargetable=%d\n",
        g_memauTargetable ? 1 : 0, g_verminTargetable ? 1 : 0);

    InstallAttackTargetHook();

    SetMenuVisibility(false);
    SP_LogSetStatus("GameplayTweaks", "ready");
    RunOverlayLoop();

    LogMsg("[EXIT] Overlay loop ended.\n");
    SP_LogSetStatus("GameplayTweaks", "stopped");
    if (g_logFile) {
        fclose(g_logFile);
        g_logFile = nullptr;
    }
    return 0;
}

// ==============================================================================
// DLL Entry Points
// ==============================================================================

static void InitGameplayTweaksPlugin(HMODULE hModule)
{
    if (g_pluginInitialized) return;
    g_pluginInitialized = true;
    g_hSelfModule = hModule;
    CreateThread(nullptr, 0, MainThread, nullptr, 0, nullptr);
}

extern "C" __declspec(dllexport) void InitializeASI()
{
    InitGameplayTweaksPlugin(g_hSelfModule);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        InitGameplayTweaksPlugin(hModule);
    }
    return TRUE;
}

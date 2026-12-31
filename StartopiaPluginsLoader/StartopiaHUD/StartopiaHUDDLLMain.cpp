#include "../../Shared/MinHook.h"
#include "StartopiaPluginAPI.h"

#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>

#if !defined(_MSC_VER)
    #undef __try
    #undef __except
    #define __try           if (true)
    #define __except(expr)  else if (false)
    #ifndef EXCEPTION_EXECUTE_HANDLER
        #define EXCEPTION_EXECUTE_HANDLER 1
    #endif
    #undef GetExceptionCode
    #define GetExceptionCode() 0
#endif

// ==============================================================================
// StartopiaHUD — UI scale plugin (v4.7, draw-time transform + overlay/hit fixes)
//
// How the Startopia UI draws (verified in the Ghidra dumps):
//   - The UI is a tree of window objects whose layout stays in fixed 640x480
//     pixel units and becomes normalised quads/text in the draw pipeline:
//       1. submitQuad (normalised quad submitter; pixel blit and 9-slice panels
//          end here, and text glyphs in b3 / b3_debug / 1.02)
//       2. glyphDraw (per-glyph draw for 1.00 / 1.01 text)
//   - Some HUD elements are NOT windows in the root list:
//       * top-left station helper + minimap (raw-pixel blits, OSD children,
//         radar blips written straight into 3D vertex batches)
//       * top-left status icons, top banner, cursor tooltip, autosave toast
//       * Overview dial fan and income graph curve (raw clip-space vertices)
//   - Hit testing:
//       * normal path: FUN_0052ea70 (walks root+0x10, calls window virtuals)
//       * modal/captured path: click dispatcher uses the global active-window
//         pointer directly and passes RAW pixel coords to virtual +0x28
//       * hover/drag updates read the global mouse pixel globals directly
//
// v4 therefore:
//   - keeps the v3 normalised draw transform (p' = anchor + (p - anchor)*s)
//     per top-level window;
//   - wraps the overlay draw functions with a forced anchor context;
//   - transforms clip-space vertices of 3D batches that are locked and flushed
//     while a vertex context is active (radar blips, dial fan, graph curve);
//   - inverse-maps the mouse for the UI update pass, the click dispatcher and
//     the hit test (window anchor, active/modal window anchor, top-left fallback).
// ==============================================================================

struct HudOffsets {
    const char* versionLabel;
    uintptr_t gameModeState;    // byte, 3 = Main Menu
    uintptr_t gameActiveFlag;   // uint32, non-zero in-game
    uintptr_t localPlayerPtr;   // global holding the active player pointer
    uintptr_t activeDeckPtr;    // global holding the active deck pointer
    uintptr_t screenWidthF;     // float screen width
    uintptr_t screenHeightF;    // float screen height
    uintptr_t rootNode;         // UI root node (top-level windows at +0x10)
    uintptr_t submitQuad;       // FUN: submit one normalised quad
    uintptr_t glyphDraw;        // FUN: per-glyph quad draw (0 = text uses submitQuad)
    uintptr_t pixelBlit;        // FUN: pixel-space sprite blitter
    uintptr_t cursorDraw;       // FUN: software cursor draw (start)
    uintptr_t cursorDrawEnd;    // end of the cursor draw function
    uintptr_t cursorGhostRet;   // return address of the drag-ghost blit inside the cursor draw (0 = use the mouse position)
    uintptr_t uiHitTest;        // FUN: pixel -> normalised UI hit test
    // --- v4 ---
    uintptr_t uiUpdate;         // FUN: per-frame UI update pass (cdecl, no args)
    uintptr_t clickDispatch;    // FUN: UI click dispatcher (px, py, clickType, rootSel)
    uintptr_t activeWin;        // global: active / modal window pointer
    uintptr_t mouseX;           // int mouse x (pixels)
    uintptr_t mouseY;           // int mouse y (pixels)
    uintptr_t mouseNormX;       // float mouse x / screenW
    uintptr_t mouseNormY;       // float mouse y / screenH
    uintptr_t downLeftX;        // left button down x (pixels)
    uintptr_t downLeftY;
    uintptr_t downRightX;
    uintptr_t downRightY;
    uintptr_t downMidX;
    uintptr_t downMidY;
    uintptr_t helperDraw;       // FUN: top-left station helper + minimap draw
    uintptr_t iconsDraw;        // FUN: top-left status icons draw (0 = inlined)
    uintptr_t iconRow;          // FUN: bottom-right icon row draw
    uintptr_t bannerDraw;       // FUN: top banner / notification draw
    uintptr_t tooltipDraw;      // FUN: cursor tooltip draw
    uintptr_t toastDraw;        // FUN: autosave toast draw (0 = not separate)
    uintptr_t dialDraw;         // FUN: Overview dial fan draw
    uintptr_t graphDraw;        // FUN: Overview income graph curve draw
    uintptr_t batchLock;        // FUN: 3D immediate vertex buffer lock
    uintptr_t batchFlush;       // FUN: 3D vertex batch flush
    uintptr_t clipK1;           // float: K base 1 (product with clipK2)
    uintptr_t clipK2;           // float: K base 2 (0 = unused)
    uintptr_t clipKx;           // float: x clip factor
    uintptr_t clipKy;           // float: y clip factor
    float     clipMul;          // float multiplier (1.01f where the code multiplies by 1.01)
    uintptr_t techTreeDraw;     // FUN: research-tree window draw (hover test uses mouse globals)
    uintptr_t stripHitTest;     // FUN: message strip button hit test (this, px, py)
    uintptr_t messageHitTest;   // FUN: bottom-left message stack hit test (this, x, y, type)
};

// Startopia 1.00 (TimeDateStamp 0x3B1043EA)
static const HudOffsets HUDOFF_1_00 = {
    "1.00",
    0x0086ACAC, 0x0086ACB0, 0x009A7C9C, 0x008905FC,
    0x00A01F28, 0x00A01F88, 0x009B38B8,
    0x00625CE0, // submit normalised quad
    0x006253E0, // glyph draw
    0x00624D70, // pixel blitter
    0x005EEEB0, 0x005EEF90, 0x005EEF50,
    0x0052EA70, // UI hit test
    0x0052D3E0, // UI update pass
    0x00516570, // click dispatcher
    0x009B39B8, // active/modal window
    0x00A06CFC, 0x00A06CF8, 0x00A06CF4, 0x00A06CF0,
    0x00A06D0C, 0x00A06D10, 0x00A06D3C, 0x00A06D40, 0x00A06D24, 0x00A06D28,
    0x005E9440, // helper + minimap
    0x005EE7F0, // status icons
    0x005EEF90, // icon row
    0x005EF260, // top banner
    0x005ECF80, // tooltip
    0x006223F0, // toast
    0x005F99B0, // dial fan
    0x005FA3D0, // graph curve
    0x005AAA00, // vertex lock
    0x006A6240, // vertex flush
    0x00793F24, 0x0073772C, 0x00A3FD40, 0x00A3FD3C, 1.0f,
    0x0051FF50, // research tree draw
    0x005654D0, // message strip hit test
    0x00566E30, // message stack hit test
};

// Startopia 1.01 (TimeDateStamp 0x3B727110)
static const HudOffsets HUDOFF_1_01 = {
    "1.01",
    0x00877794, 0x00877798, 0x009B4CD4, 0x0089D0E4,
    0x00A0F338, 0x00A0F398, 0x009C0A40,
    0x00630AA0, 0x006301A0, 0x0062FB30, 0x005F9CA0, 0x005F9D80, 0x005F9D40, 0x00537240,
    0x00535BA0, // UI update pass
    0x0051E850, // click dispatcher
    0x009C0B40, // active/modal window
    0x00A1412C, 0x00A14128, 0x00A14124, 0x00A14120,
    0x00A1413C, 0x00A14140, 0x00A1416C, 0x00A14170, 0x00A14154, 0x00A14158,
    0x005F4230, // helper + minimap
    0x005F95C0, // status icons
    0x005F9D80, // icon row
    0x005FA050, // top banner
    0x005F7D20, // tooltip
    0x0062D1B0, // toast
    0x00604750, // dial fan
    0x00605170, // graph curve
    0x005B53D0, // vertex lock
    0x006B1C90, // vertex flush
    0x007A060C, 0x00000000, 0x00A4D170, 0x00A4D16C, 1.01f,
    0x005284C0, // research tree draw
    0x0056E4F0, // message strip hit test
    0x0056FE50, // message stack hit test
};

// Startopia 1.01.1-b3 (TimeDateStamp 0x60985B0A)
static const HudOffsets HUDOFF_1_01_1_B3 = {
    "1.01.1-b3",
    0x00A9527F, 0x00A95518, 0x00BE7C2C, 0x008159A0,
    0x00C06A8C, 0x00C06A90, 0x00815EC0,
    0x004D62A0, 0x00000000, 0x004D6590, 0x0049DED0, 0x0049DFE0, 0x00000000, 0x00610E80,
    0x00610F00, // UI update pass
    0x005D75E0, // click dispatcher
    0x00BAE2E0, // active/modal window
    0x00846948, 0x0084694C, 0x00846950, 0x00846954,
    0x0084695C, 0x00846960, 0x00846984, 0x00846988, 0x00846970, 0x00846974,
    0x0049BE90, // helper + minimap
    0x00000000, // status icons (inlined in master draw)
    0x0049DBE0, // icon row
    0x004A0F90, // top banner
    0x004A09E0, // tooltip
    0x00000000, // toast (not a separate function in this build)
    0x004AABF0, // dial fan
    0x004AA420, // graph curve
    0x004645B0, // vertex lock
    0x0054F860, // vertex flush
    0x0080584C, 0x00000000, 0x00864B5C, 0x00864B60, 1.01f,
    0x005DB630, // research tree draw
    0x006B6790, // message strip hit test
    0x006B7F00, // message stack hit test
};

// Startopia 1.01.1-b3 debug build (TimeDateStamp 0x625AC486)
static const HudOffsets HUDOFF_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug",
    0x00AA27D7, 0x00AA2A70, 0x00BF5170, 0x00822B60,
    0x00C13FEC, 0x00C13FF0, 0x00823080,
    0x004D8740, 0x00000000, 0x004D8A30, 0x004A0310, 0x004A0420, 0x00000000, 0x00615740,
    0x006157C0, // UI update pass
    0x005DBE90, // click dispatcher
    0x00BBB840, // active/modal window
    0x00853E78, 0x00853E7C, 0x00853E80, 0x00853E84,
    0x00853E8C, 0x00853E90, 0x00853EB4, 0x00853EB8, 0x00853EA0, 0x00853EA4,
    0x0049E2E0, // helper + minimap
    0x00000000, // status icons (inlined in master draw)
    0x004A0020, // icon row
    0x004A33D0, // top banner
    0x004A2E80, // tooltip
    0x004A0020, // toast
    0x004AD040, // dial fan
    0x004AC870, // graph curve
    0x00466A00, // vertex lock
    0x005513F0, // vertex flush
    0x00812840, 0x00000000, 0x0087208C, 0x00872090, 1.01f,
    0x005DFF20, // research tree draw
    0x006BB8D0, // message strip hit test
    0x006BD010, // message stack hit test
};

// Startopia 1.02 (TimeDateStamp 0x4129209B)
static const HudOffsets HUDOFF_1_02 = {
    "1.02",
    0x00964410, 0x00964414, 0x00A76100, 0x009DB998,
    0x00AD11C0, 0x00AD121C, 0x00A82B48,
    0x0066EC40, 0x00000000, 0x0066D9A0, 0x006393D0, 0x006395D0, 0x0063958C, 0x005686E0,
    0x00567080, // UI update pass
    0x0054FD60, // click dispatcher
    0x00A82A54, // active/modal window
    0x00AD5FC8, 0x00AD5FC4, 0x00AD5FC0, 0x00AD5FBC,
    0x00AD5FD8, 0x00AD5FDC, 0x00AD6000, 0x00AD6004, 0x00AD5FEC, 0x00AD5FF0,
    0x00628C80, // helper + minimap
    0x00638AC0, // status icons
    0x006395D0, // icon row
    0x00639A10, // top banner
    0x00637C50, // tooltip
    0x0066A2D0, // toast
    0x006447B0, // dial fan
    0x006452E0, // graph curve
    0x004B9830, // vertex lock
    0x0076C2B0, // vertex flush
    0x0090934C, 0x00000000, 0x00D266D8, 0x00D266D4, 1.01f,
    0x0055ACF0, // research tree draw
    0x0059A8D0, // message strip hit test
    0x0059C830, // message stack hit test
};

static const HudOffsets* g_hud = nullptr;
static uintptr_t g_gameBaseAddress = 0;

static bool CheckHudBytesAtRVA(DWORD rva, const BYTE* expected, size_t len)
{
    __try {
        const BYTE* ptr = reinterpret_cast<const BYTE*>(g_gameBaseAddress + rva);
        return memcmp(ptr, expected, len) == 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static const HudOffsets* DetectHudOffsets(DWORD& outTimeStamp)
{
    DWORD timeStamp = 0;
    __try {
        auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(g_gameBaseAddress);
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(g_gameBaseAddress + dos->e_lfanew);
        timeStamp = nt->FileHeader.TimeDateStamp;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        timeStamp = 0;
    }
    outTimeStamp = timeStamp;

    if (timeStamp == 0x3B1043EA) return &HUDOFF_1_00;
    if (timeStamp == 0x3B727110) return &HUDOFF_1_01;
    if (timeStamp == 0x60985B0A) return &HUDOFF_1_01_1_B3;
    if (timeStamp == 0x625AC486) return &HUDOFF_1_01_1_B3_DEBUG;
    if (timeStamp == 0x4129209B) return &HUDOFF_1_02;

    // Repacked builds keep the code bytes but may change the PE TimeDateStamp.
    // First 16 bytes of the UI hit test function of each build.
    const BYTE sigOld[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x89, 0x4D, 0xFC, 0x89, 0x55, 0xF8, 0xDB, 0x45, 0xFC, 0x8B }; // 1.00 / 1.01
    const BYTE sigB3[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x66, 0x0F, 0x6E, 0xC1, 0x0F, 0x5B, 0xC0, 0x8B, 0x45, 0x0C }; // b3 / b3_debug
    const BYTE sig102[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x18, 0x89, 0x55, 0xE8, 0x89, 0x4D, 0xEC, 0xDB, 0x45, 0xEC, 0xD8 }; // 1.02

    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_00.uiHitTest - 0x00400000), sigOld, sizeof(sigOld))) return &HUDOFF_1_00;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_01.uiHitTest - 0x00400000), sigOld, sizeof(sigOld))) return &HUDOFF_1_01;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_01_1_B3.uiHitTest - 0x00400000), sigB3, sizeof(sigB3))) return &HUDOFF_1_01_1_B3;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_01_1_B3_DEBUG.uiHitTest - 0x00400000), sigB3, sizeof(sigB3))) return &HUDOFF_1_01_1_B3_DEBUG;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_02.uiHitTest - 0x00400000), sig102, sizeof(sig102))) return &HUDOFF_1_02;

    return nullptr;
}

// ==============================================================================
// Configuration (StartopiaHUD.ini)
// ==============================================================================
struct HudConfig {
    bool  enableHudScale = true;
    float hudScale = 0.0f;     // 0 = auto (screenH / 720.0f, capped)
    bool  enableLog = false;
};

static HudConfig g_config;
static char      g_iniPath[MAX_PATH]{};
static char      g_logPath[MAX_PATH]{};
static FILE* g_logFile = nullptr;
static bool      g_pluginInitialized = false;
static HMODULE   g_hSelfModule = nullptr;
static const char* g_status = "loaded";

static void LogHud(const char* fmt, ...)
{
    char msgBuf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
    va_end(args);

    if (SP_LogWrite("StartopiaHUD", "INFO", msgBuf)) return;
    if (!g_config.enableLog) return;
    if (!g_logFile && g_logPath[0] != '\0') {
        fopen_s(&g_logFile, g_logPath, "a");
    }
    if (!g_logFile) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    fprintf(g_logFile, "[%04d-%02d-%02d %02d:%02d:%02d.%03d] %s",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        msgBuf);
    fflush(g_logFile);
}

static void SetHudStatus(const char* status)
{
    g_status = status;
    SP_LogSetStatus("StartopiaHUD", g_status);
}

static bool ParseIniBool(const char* val, bool defaultVal)
{
    if (!val || !val[0]) return defaultVal;
    if (_stricmp(val, "true") == 0 || strcmp(val, "1") == 0 || _stricmp(val, "yes") == 0) return true;
    if (_stricmp(val, "false") == 0 || strcmp(val, "0") == 0 || _stricmp(val, "no") == 0) return false;
    return defaultVal;
}

static void ResolvePluginDirectory(char* outDir, size_t outDirSize)
{
    outDir[0] = '\0';
    HMODULE hMod = g_hSelfModule;
    if (!hMod) {
        GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&ResolvePluginDirectory),
            &hMod);
    }
    if (hMod && GetModuleFileNameA(hMod, outDir, static_cast<DWORD>(outDirSize)) > 0) {
        char* lastSlash = strrchr(outDir, '\\');
        if (!lastSlash) lastSlash = strrchr(outDir, '/');
        if (lastSlash) {
            *(lastSlash + 1) = '\0';
            return;
        }
    }
    GetCurrentDirectoryA(static_cast<DWORD>(outDirSize), outDir);
    size_t len = strlen(outDir);
    if (len > 0 && outDir[len - 1] != '\\' && outDir[len - 1] != '/') {
        strcat_s(outDir, outDirSize, "\\");
    }
}

static void LoadOrCreateHudIni()
{
    char baseDir[MAX_PATH]{};
    ResolvePluginDirectory(baseDir, sizeof(baseDir));

    sprintf_s(g_iniPath, "%sStartopiaHUD.ini", baseDir);
    sprintf_s(g_logPath, "%sStartopiaHUD.log", baseDir);

    DWORD attrs = GetFileAttributesA(g_iniPath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        FILE* f = nullptr;
        if (fopen_s(&f, g_iniPath, "w") == 0 && f != nullptr) {
            fprintf(f,
                "; Startopia In-Game Station/Deck HUD Scaling Plugin\n"
                "[HUD]\n"
                "EnableHudScale=true\n"
                "; HUDScale: 0 = Auto (screenH / 720), or explicit multiplier e.g. 1.5, 2.0\n"
                "HUDScale=0\n"
                "EnableLog=false\n");
            fclose(f);
        }
    }

    char buf[64]{};
    GetPrivateProfileStringA("HUD", "EnableHudScale", "true", buf, sizeof(buf), g_iniPath);
    g_config.enableHudScale = ParseIniBool(buf, true);

    GetPrivateProfileStringA("HUD", "HUDScale", "0", buf, sizeof(buf), g_iniPath);
    g_config.hudScale = static_cast<float>(atof(buf));
    if (g_config.hudScale < 0.0f) g_config.hudScale = 0.0f;
    if (g_config.hudScale > 4.0f) g_config.hudScale = 4.0f;

    GetPrivateProfileStringA("HUD", "EnableLog", "false", buf, sizeof(buf), g_iniPath);
    g_config.enableLog = ParseIniBool(buf, false);
}

// ==============================================================================
// Engine function typedefs
// The hook MUST use the same calling convention as the engine function.
// __thiscall targets are hooked with a __fastcall signature that carries the
// "this" in ECX and a dummy EDX argument: the callee ignores EDX and still
// cleans the stack arguments.
// ==============================================================================
typedef void(__fastcall* tSubmitQuad)(void* batch, float* dstNorm, float* uv, float* clipNorm, uint32_t color);
typedef void(__fastcall* tGlyphDraw)(void* batch, float* dstNorm, void* glyph, uint32_t a4, void* a5, uint32_t a6, int a7, float a8);
typedef void(__fastcall* tPixelBlit)(void* sprite, int x, int y, int sx, int sy, int w, int h, uint32_t color);
typedef int(__fastcall* tUiHitTest)(int mouseX, int mouseY, uint32_t param3, int rootNode);

typedef void(__cdecl* tUiUpdate)(void);
typedef int(__fastcall* tClickDispatch)(int px, int py, uint32_t clickType, int rootSel);
typedef void(__fastcall* tFastIntVoid)(int arg);
typedef void(__cdecl* tCdeclVoid)(void);
// NOTE: the dial / graph draw functions return with `ret 8`: besides `this`
// in ECX they take TWO stack arguments (both unused by the engine body).
// The hook must clean 8 bytes too, or the caller's stack shifts by 4 bytes.
typedef void(__fastcall* tDialDraw)(void* self, int dummy, int a2, int a3);
typedef void(__fastcall* tGraphDraw)(int self, int dummy, int a2, int a3);
typedef uint32_t(__fastcall* tBatchLock)(void* self, int dummy, int nTris, int nVerts);
typedef uint32_t(__fastcall* tBatchFlush)(int batch);

static tSubmitQuad   pOriginalSubmitQuad = nullptr;
static tGlyphDraw    pOriginalGlyphDraw = nullptr;
static tPixelBlit    pOriginalPixelBlit = nullptr;
static tUiHitTest    pOriginalUiHitTest = nullptr;
static tUiUpdate     pOriginalUiUpdate = nullptr;
static tClickDispatch pOriginalClickDispatch = nullptr;
static tFastIntVoid  pOriginalHelperDraw = nullptr;
static tFastIntVoid  pOriginalIconsDraw = nullptr;
static tFastIntVoid  pOriginalIconRow = nullptr;
static tCdeclVoid    pOriginalBannerDraw = nullptr;
static tCdeclVoid    pOriginalTooltipDraw = nullptr;
static tFastIntVoid  pOriginalToastDraw = nullptr;
static tDialDraw     pOriginalDialDraw = nullptr;
static tGraphDraw    pOriginalGraphDraw = nullptr;
static tBatchLock    pOriginalBatchLock = nullptr;
static tBatchFlush   pOriginalBatchFlush = nullptr;

// ==============================================================================
// Shared scale helpers
// ==============================================================================
static inline float GetActiveHudScale(float screenH)
{
    if (g_config.hudScale >= 1.0f) return g_config.hudScale;
    if (screenH <= 600.0f) return 1.0f;
    float autoScale = screenH / 720.0f;
    if (autoScale < 1.0f) autoScale = 1.0f;
    if (autoScale > 3.5f) autoScale = 3.5f;
    return autoScale;
}

// Scaling is active only while a game is running. Front-end / menu screens
// (main menu, profile select, new game options) have no player or deck and are
// never touched.
static inline bool IsUiScaleActive()
{
    if (!g_hud || !g_config.enableHudScale) return false;
    if (*reinterpret_cast<const uint8_t*>(g_hud->gameModeState) == 3) return false;
    if (*reinterpret_cast<const uint32_t*>(g_hud->gameActiveFlag) == 0) return false;
    if (*reinterpret_cast<void* const*>(g_hud->localPlayerPtr) == nullptr) return false;
    if (*reinterpret_cast<void* const*>(g_hud->activeDeckPtr) == nullptr) return false;
    float sh = *reinterpret_cast<const float*>(g_hud->screenHeightF);
    if (!(sh > 0.0f)) return false;
    return GetActiveHudScale(sh) > 1.01f;
}

static inline bool RectUsable(const float* r)
{
    if (!std::isfinite(r[0]) || !std::isfinite(r[1]) || !std::isfinite(r[2]) || !std::isfinite(r[3])) return false;
    return (r[2] - r[0]) > 0.0f && (r[3] - r[1]) > 0.0f;
}

static inline bool IsFullScreenRect(const float* r)
{
    return (r[2] - r[0]) >= 0.90f && (r[3] - r[1]) >= 0.90f;
}

// One anchor per top-level window, picked from the window centre: edge
// windows stay on their edge, centred windows stay centred.
static inline void PickAnchor(const float* r, float& ax, float& ay)
{
    float cx = (r[0] + r[2]) * 0.5f;
    float cy = (r[1] + r[3]) * 0.5f;
    ax = (cx < 0.35f) ? 0.0f : (cx > 0.65f ? 1.0f : 0.5f);
    ay = (cy < 0.35f) ? 0.0f : (cy > 0.65f ? 1.0f : 0.5f);
}

static bool RectTouches(const float* a, const float* b)
{
    const float eps = 0.012f;
    return a[0] <= b[2] + eps && a[2] >= b[0] - eps &&
        a[1] <= b[3] + eps && a[3] >= b[1] - eps;
}

// A window often has an attached panel (popup, progress box, sub-strip) laid
// out edge to edge next to it or over it. Each window's own centre can land in
// a different anchor band (e.g. the factory queue list is centred, the
// progress box just below it is bottom-anchored), which makes the parts scale
// apart and overlap. Use one anchor per cluster: the anchor of the largest
// window the seed window touches or overlaps (transitively). Attached panels
// then follow their main window and stay aligned.
static void PickClusterAnchor(const float* seed, float& ax, float& ay)
{
    float cl[4] = { seed[0], seed[1], seed[2], seed[3] };
    float best[4] = { seed[0], seed[1], seed[2], seed[3] };
    float bestArea = (seed[2] - seed[0]) * (seed[3] - seed[1]);
    void* root = reinterpret_cast<void*>(g_hud->rootNode);
    if (!IsBadReadPtr(root, 0x30)) {
        for (int pass = 0; pass < 4; ++pass) {
            bool grew = false;
            int merged = 0;
            void* node = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(root) + 0x10);
            for (int guard = 0; node != nullptr && guard < 128; ++guard) {
                if (IsBadReadPtr(node, 0x40)) break;
                const int alpha = *reinterpret_cast<const int*>(reinterpret_cast<uintptr_t>(node) + 0x24);
                const float* r = reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(node) + 0x28);
                if (alpha > 0 && !IsBadReadPtr(r, 16) && RectUsable(r) && !IsFullScreenRect(r) && RectTouches(cl, r)) {
                    if (r[0] < cl[0]) { cl[0] = r[0]; grew = true; }
                    if (r[1] < cl[1]) { cl[1] = r[1]; grew = true; }
                    if (r[2] > cl[2]) { cl[2] = r[2]; grew = true; }
                    if (r[3] > cl[3]) { cl[3] = r[3]; grew = true; }
                    const float area = (r[2] - r[0]) * (r[3] - r[1]);
                    if (merged < 32 && area > bestArea) {
                        bestArea = area;
                        memcpy(best, r, 16);
                    }
                    ++merged;
                }
                node = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(node) + 0x04);
            }
            if (!grew) break;
        }
    }
    PickAnchor(best, ax, ay);
}

// Find the top-level window that owns a normalised point. The root node's
// child list (+0x10, next at +0x04) holds the top-level windows, topmost
// first (the hit test function walks the same list in the same order).
struct WindowAnchor {
    bool  valid;
    float ax, ay;
    float rect[4];
};

static bool FindWindowAnchorAt(float u, float v, WindowAnchor& out)
{
    void* root = reinterpret_cast<void*>(g_hud->rootNode);
    if (IsBadReadPtr(root, 0x30)) return false;

    void* node = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(root) + 0x10);
    for (int guard = 0; node != nullptr && guard < 128; ++guard) {
        if (IsBadReadPtr(node, 0x40)) break;
        const int alpha = *reinterpret_cast<const int*>(reinterpret_cast<uintptr_t>(node) + 0x24);
        const float* r = reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(node) + 0x28);
        if (alpha > 0 && !IsBadReadPtr(r, 16) && RectUsable(r) && !IsFullScreenRect(r)) {
            const float pad = 0.004f;
            if (u >= r[0] - pad && u <= r[2] + pad && v >= r[1] - pad && v <= r[3] + pad) {
                memcpy(out.rect, r, 16);
                PickClusterAnchor(r, out.ax, out.ay);
                out.valid = true;
                return true;
            }
        }
        node = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(node) + 0x04);
    }
    out.valid = false;
    return false;
}

// Small cache: consecutive quads of one window usually lie close together.
static WindowAnchor g_lastWindow{};
static bool g_lastWindowSet = false;

static bool FindWindowAnchor(float u, float v, WindowAnchor& out)
{
    if (g_lastWindowSet && g_lastWindow.valid) {
        const float* r = g_lastWindow.rect;
        const float pad = 0.004f;
        if (u >= r[0] - pad && u <= r[2] + pad && v >= r[1] - pad && v <= r[3] + pad) {
            out = g_lastWindow;
            return true;
        }
    }
    if (!FindWindowAnchorAt(u, v, out)) return false;
    g_lastWindow = out;
    g_lastWindowSet = true;
    return true;
}

static inline void TransformRect(float* r, float ax, float ay, float s)
{
    r[0] = ax + (r[0] - ax) * s;
    r[1] = ay + (r[1] - ay) * s;
    r[2] = ax + (r[2] - ax) * s;
    r[3] = ay + (r[3] - ay) * s;
}

static inline void ClampRect01(float* r)
{
    if (r[0] < 0.0f) r[0] = 0.0f;
    if (r[1] < 0.0f) r[1] = 0.0f;
    if (r[2] > 1.0f) r[2] = 1.0f;
    if (r[3] > 1.0f) r[3] = 1.0f;
}

// Walk the display-parent chain (+0x0c) up to the top-level window (the node
// whose parent is the root node) and pick the anchor from its rect.
static bool ResolveTopLevelAnchor(void* node, float& ax, float& ay)
{
    if (!g_hud) return false;
    void* root = reinterpret_cast<void*>(g_hud->rootNode);
    if (IsBadReadPtr(root, 0x30)) return false;

    void* cur = node;
    for (int guard = 0; cur != nullptr && guard < 16 && !IsBadReadPtr(cur, 0x40); ++guard) {
        void* parent = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(cur) + 0x0c);
        if (parent == root) {
            const float* r = reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(cur) + 0x28);
            if (!IsBadReadPtr(r, 16) && RectUsable(r) && !IsFullScreenRect(r)) {
                PickClusterAnchor(r, ax, ay);
                return true;
            }
            return false;
        }
        if (parent == nullptr) break;
        cur = parent;
    }
    return false;
}

// ==============================================================================
// Overlay anchor context + clip-space vertex transform context
// ==============================================================================
#define HUD_CTX_MAX 8

static float g_ovAx[HUD_CTX_MAX]{};
static float g_ovAy[HUD_CTX_MAX]{};
static int   g_ovDepth = 0;

static bool  g_vtxActive = false;
static float g_vtxAx = 0.0f;
static float g_vtxAy = 0.0f;
static float g_vtxScale = 1.0f;

static bool  g_vtxSavedActive[HUD_CTX_MAX]{};
static float g_vtxSavedAx[HUD_CTX_MAX]{};
static float g_vtxSavedAy[HUD_CTX_MAX]{};
static float g_vtxSavedScale[HUD_CTX_MAX]{};

static void ComputeClipFactors(float& outAx, float& outAy)
{
    outAx = 0.0f;
    outAy = 0.0f;
    if (!g_hud) return;
    __try {
        float k = *reinterpret_cast<const float*>(g_hud->clipK1);
        if (g_hud->clipK2 != 0) k *= *reinterpret_cast<const float*>(g_hud->clipK2);
        k *= g_hud->clipMul;
        outAx = 2.0f * k * (*reinterpret_cast<const float*>(g_hud->clipKx));
        outAy = 2.0f * k * (*reinterpret_cast<const float*>(g_hud->clipKy));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        outAx = 0.0f;
        outAy = 0.0f;
    }
}

static bool EnterAnchor(float ax, float ay, bool withVertices)
{
    if (g_ovDepth >= HUD_CTX_MAX) {
        // Overflow: do not push, keep the outermost context.
        return false;
    }
    const int idx = g_ovDepth;
    g_vtxSavedActive[idx] = g_vtxActive;
    g_vtxSavedAx[idx] = g_vtxAx;
    g_vtxSavedAy[idx] = g_vtxAy;
    g_vtxSavedScale[idx] = g_vtxScale;

    g_ovAx[idx] = ax;
    g_ovAy[idx] = ay;
    g_ovDepth++;

    g_vtxActive = false;
    if (withVertices && IsUiScaleActive()) {
        float Ax = 0.0f, Ay = 0.0f;
        ComputeClipFactors(Ax, Ay);
        const float sh = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        const float s = GetActiveHudScale(sh);
        if (Ax != 0.0f && Ay != 0.0f && s > 1.01f) {
            g_vtxActive = true;
            g_vtxAx = Ax * (ax - 0.5f);
            g_vtxAy = Ay * (ay - 0.5f);
            g_vtxScale = s;
        }
    }
    return true;
}

static void ExitAnchor()
{
    if (g_ovDepth <= 0) return;
    g_ovDepth--;
    const int idx = g_ovDepth;
    g_vtxActive = g_vtxSavedActive[idx];
    g_vtxAx = g_vtxSavedAx[idx];
    g_vtxAy = g_vtxSavedAy[idx];
    g_vtxScale = g_vtxSavedScale[idx];
}

// Overlay quads that are drawn outside any top-level window (no window anchor
// found). Two fixed HUD areas live there:
//   - the message strip (VAL / status / trader icons) at the bottom-left;
//     its 32x32 icon buttons are drawn straight at pixel (x, H + off - 21),
//     so it scales around the bottom-left corner (0,1);
//   - the banner ticker text strip across the top 20% of the screen, which
//     scales around the top centre (0.5,0) so the centred text stays centred.
static inline bool PickOverlayFallback(const float* dst, float& ax, float& ay)
{
    if (dst[0] < 0.08f && dst[3] > 0.55f) {
        ax = 0.0f;
        ay = 1.0f;
        return true;
    }
    if (dst[1] < 0.28f && dst[3] < 0.32f) {
        ax = 0.5f;
        ay = 0.0f;
        return true;
    }
    return false;
}

// ==============================================================================
// Hook 1: normalised quad submit (all UI textures, 9-slice panels, sprites,
// plus text glyphs in b3 / b3_debug / 1.02)
// ==============================================================================
static bool g_skipQuadTransform = false;
static bool g_cursorBlitPending = false;
static int  g_cursorDrawDepth = 0;
static int  g_inSubmitQuad = 0;
// Anchor context opened after the banner for the inlined b3 / b3_debug icons.
static bool g_inlineIconsPushed = false;

void __fastcall hkSubmitQuad(void* batch, float* dstNorm, float* uv, float* clipNorm, uint32_t color)
{
    // Drag-ghost blit (the pattern-buffer item copy that follows the mouse):
    // the pixel blitter derives BOTH the texture UVs and the destination size
    // from w/h, so the ghost is submitted with the original 32x32 cell (correct
    // UVs) and only its destination is scaled. Top-left hotspot stays on the
    // mouse position. Flagged per blit in hkPixelBlit; the pattern-buffer slot
    // icons inside the same draw keep the normal anchored transform.
    if (g_cursorBlitPending && dstNorm != nullptr && IsUiScaleActive()) {
        float dst[4] = { dstNorm[0], dstNorm[1], dstNorm[2], dstNorm[3] };
        if (RectUsable(dst)) {
            const float s = GetActiveHudScale(*reinterpret_cast<const float*>(g_hud->screenHeightF));
            if (s > 1.01f) {
                const float ax = dst[0];
                const float ay = dst[1];
                TransformRect(dst, ax, ay, s);
                static int s_cursorQuadLog = 0;
                if (s_cursorQuadLog < 4) {
                    ++s_cursorQuadLog;
                    LogHud("[HUD] cursorQuad scale=%.2f dst %.4f,%.4f..%.4f,%.4f -> %.4f,%.4f..%.4f,%.4f\n",
                        s, dstNorm[0], dstNorm[1], dstNorm[2], dstNorm[3], dst[0], dst[1], dst[2], dst[3]);
                }
                g_inSubmitQuad++;
                pOriginalSubmitQuad(batch, dst, uv, clipNorm, color);
                g_inSubmitQuad--;
                return;
            }
        }
    }
    if (!g_skipQuadTransform && dstNorm != nullptr && IsUiScaleActive()) {
        float dst[4] = { dstNorm[0], dstNorm[1], dstNorm[2], dstNorm[3] };
        if (RectUsable(dst) && !IsFullScreenRect(dst)) {
            float ax = 0.0f, ay = 0.0f;
            bool have = false;
            if (g_ovDepth > 0) {
                ax = g_ovAx[g_ovDepth - 1];
                ay = g_ovAy[g_ovDepth - 1];
                have = true;
            }
            else {
                const float cx = (dst[0] + dst[2]) * 0.5f;
                const float cy = (dst[1] + dst[3]) * 0.5f;
                WindowAnchor win;
                if (FindWindowAnchor(cx, cy, win)) {
                    ax = win.ax;
                    ay = win.ay;
                    have = true;
                }
                else {
                    have = PickOverlayFallback(dst, ax, ay);
                }
            }
            if (have) {
                const float s = GetActiveHudScale(*reinterpret_cast<const float*>(g_hud->screenHeightF));
                TransformRect(dst, ax, ay, s);

                float clip[4];
                float* clipPtr = nullptr;
                if (clipNorm != nullptr && !IsBadReadPtr(clipNorm, 16)) {
                    memcpy(clip, clipNorm, 16);
                    if (RectUsable(clip)) {
                        TransformRect(clip, ax, ay, s);
                        ClampRect01(clip);
                        clipPtr = clip;
                    }
                }
                g_inSubmitQuad++;
                pOriginalSubmitQuad(batch, dst, uv, clipPtr, color);
                g_inSubmitQuad--;
                return;
            }
        }
    }
    g_inSubmitQuad++;
    pOriginalSubmitQuad(batch, dstNorm, uv, clipNorm, color);
    g_inSubmitQuad--;
}

// ==============================================================================
// Hook 2: glyph quad draw (1.00 / 1.01 text renderer path, dest rect is
// normalised)
// ==============================================================================
void __fastcall hkGlyphDraw(void* batch, float* dstNorm, void* glyph, uint32_t a4, void* a5, uint32_t a6, int a7, float a8)
{
    float dst[4];
    float* dstPtr = dstNorm;
    if (dstNorm != nullptr && !IsBadReadPtr(dstNorm, 16) && !g_skipQuadTransform && IsUiScaleActive()) {
        memcpy(dst, dstNorm, 16);
        if (RectUsable(dst) && !IsFullScreenRect(dst)) {
            float ax = 0.0f, ay = 0.0f;
            bool have = false;
            if (g_ovDepth > 0) {
                ax = g_ovAx[g_ovDepth - 1];
                ay = g_ovAy[g_ovDepth - 1];
                have = true;
            }
            else {
                const float cx = (dst[0] + dst[2]) * 0.5f;
                const float cy = (dst[1] + dst[3]) * 0.5f;
                WindowAnchor win;
                if (FindWindowAnchor(cx, cy, win)) {
                    ax = win.ax;
                    ay = win.ay;
                    have = true;
                }
                else {
                    have = PickOverlayFallback(dst, ax, ay);
                }
            }
            if (have) {
                const float s = GetActiveHudScale(*reinterpret_cast<const float*>(g_hud->screenHeightF));
                TransformRect(dst, ax, ay, s);
                dstPtr = dst;
            }
        }
    }
    g_inSubmitQuad++;
    pOriginalGlyphDraw(batch, dstPtr, glyph, a4, a5, a6, a7, a8);
    g_inSubmitQuad--;
}

// ==============================================================================
// Hook 3: pixel blitter — scale the software cursor
// ==============================================================================
void __fastcall hkPixelBlit(void* sprite, int x, int y, int sx, int sy, int w, int h, uint32_t color)
{
    if (g_skipQuadTransform) {
        // Caller (banner, already-scaled blit) asked for no transform.
        pOriginalPixelBlit(sprite, x, y, sx, sy, w, h, color);
        return;
    }
    if (g_hud && g_config.enableHudScale) {
        const uintptr_t ra = reinterpret_cast<uintptr_t>(_ReturnAddress());
        const bool inCursorDraw = (g_cursorDrawDepth > 0) ||
            (ra >= g_hud->cursorDraw && ra < g_hud->cursorDrawEnd);
        if (inCursorDraw) {
            // The cursor-draw function (FUN_005f9ca0 1.01) is the pattern-buffer
            // icon draw: it blits the item icon at its slot position and, when
            // the item is dragged (object +0x29), a second copy at the mouse
            // position. The slot icon must scale with the HUD (anchor (1,1) from
            // the icon-row draw, the same transform as the panel and slots);
            // only the dragged copy follows the mouse and scales about its own
            // top-left corner so the hotspot stays under the cursor.
            bool ghost = false;
            if (g_hud->cursorGhostRet != 0 && ra >= g_hud->cursorDraw && ra < g_hud->cursorDrawEnd) {
                ghost = (ra == g_hud->cursorGhostRet);
            }
            else if (!IsBadReadPtr(reinterpret_cast<void*>(g_hud->mouseX), 8)) {
                const int mx = *reinterpret_cast<const int*>(g_hud->mouseX);
                const int my = *reinterpret_cast<const int*>(g_hud->mouseY);
                ghost = (x == mx && y == my);
            }
            static int s_iconBlitLog = 0;
            if (s_iconBlitLog < 8) {
                ++s_iconBlitLog;
                LogHud("[HUD] iconBlit ghost=%d x=%d y=%d w=%d h=%d depth=%d ra=0x%08X\n",
                    ghost ? 1 : 0, x, y, w, h, g_cursorDrawDepth, static_cast<unsigned>(ra));
            }
            if (ghost && w > 0 && h > 0 && w < 1024 && h < 1024) {
                // Keep the sprite cell (w, h) so the UVs stay correct; hkSubmitQuad
                // scales the destination rect only.
                const float sh = *reinterpret_cast<const float*>(g_hud->screenHeightF);
                const float s = GetActiveHudScale(sh);
                if (s > 1.01f) {
                    const bool prev = g_cursorBlitPending;
                    g_cursorBlitPending = true;
                    pOriginalPixelBlit(sprite, x, y, sx, sy, w, h, color);
                    g_cursorBlitPending = prev;
                    return;
                }
            }
        }
    }
    pOriginalPixelBlit(sprite, x, y, sx, sy, w, h, color);
}

// ==============================================================================
// Hook 3b: pattern-buffer icon draw (FUN_005f9ca0 1.01). Tracks the call depth
// so hkPixelBlit can tell blits of this draw apart from other overlays; only
// the dragged copy at the mouse is flagged for top-left (hotspot) scaling.
// ==============================================================================
typedef void(__fastcall* tCursorDraw)(void* self, void* dummy);
static tCursorDraw pOriginalCursorDraw = nullptr;

void __fastcall hkCursorDraw(void* self, void* dummy)
{
    static int s_cursorDrawLog = 0;
    if (s_cursorDrawLog < 2) {
        ++s_cursorDrawLog;
        const float sh = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        LogHud("[HUD] cursorDraw fired: h=%.1f scale=%.2f active=%d\n",
            sh, GetActiveHudScale(sh), IsUiScaleActive() ? 1 : 0);
    }
    // Track the depth only: the ghost blit is flagged per blit in hkPixelBlit.
    // The slot-icon blits of the same draw keep the normal anchored transform.
    const int prevDepth = g_cursorDrawDepth;
    g_cursorDrawDepth++;
    pOriginalCursorDraw(self, dummy);
    g_cursorDrawDepth = prevDepth;
}

// ==============================================================================
// Mouse -> vanilla mapping (inverse of the draw transform)
// ==============================================================================
static bool MapWithAnchor(int px, int py, float ax, float ay, int& outX, int& outY)
{
    const float W = *reinterpret_cast<const float*>(g_hud->screenWidthF);
    const float H = *reinterpret_cast<const float*>(g_hud->screenHeightF);
    const float s = GetActiveHudScale(H);
    if (s <= 1.01f || W <= 0.0f || H <= 0.0f) return false;
    const float u = static_cast<float>(px) / W;
    const float v = static_cast<float>(py) / H;
    const float nu = ax + (u - ax) / s;
    const float nv = ay + (v - ay) / s;
    outX = static_cast<int>(std::round(nu * W));
    outY = static_cast<int>(std::round(nv * H));
    return true;
}

static bool MapPoint(int px, int py, int& outX, int& outY)
{
    if (!IsUiScaleActive()) return false;
    const float W = *reinterpret_cast<const float*>(g_hud->screenWidthF);
    const float H = *reinterpret_cast<const float*>(g_hud->screenHeightF);
    const float s = GetActiveHudScale(H);
    if (s <= 1.01f || W <= 0.0f || H <= 0.0f) return false;
    const float u = static_cast<float>(px) / W;
    const float v = static_cast<float>(py) / H;

    // 0. Bottom-left message strip: drawn outside the window tree with anchor
    //    (0,1) and hit-tested with raw mouse coordinates, so it always uses
    //    the bottom-left anchor even while another window is active.
    if (u < 0.12f && v > 0.50f) {
        return MapWithAnchor(px, py, 0.0f, 1.0f, outX, outY);
    }

    // 1. Active / modal / captured window: use its top-level anchor.
    void* act = nullptr;
    __try {
        act = *reinterpret_cast<void* const*>(g_hud->activeWin);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        act = nullptr;
    }
    if (act != nullptr && !IsBadReadPtr(act, 0x40)) {
        float ax = 0.0f, ay = 0.0f;
        if (ResolveTopLevelAnchor(act, ax, ay)) {
            return MapWithAnchor(px, py, ax, ay, outX, outY);
        }
    }

    // 2. Topmost visible top-level window whose SCALED rect contains the point.
    void* root = reinterpret_cast<void*>(g_hud->rootNode);
    if (!IsBadReadPtr(root, 0x30)) {
        void* node = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(root) + 0x10);
        for (int guard = 0; node != nullptr && guard < 128; ++guard) {
            if (IsBadReadPtr(node, 0x40)) break;
            const int alpha = *reinterpret_cast<const int*>(reinterpret_cast<uintptr_t>(node) + 0x24);
            const float* r = reinterpret_cast<const float*>(reinterpret_cast<uintptr_t>(node) + 0x28);
            if (alpha > 0 && !IsBadReadPtr(r, 16) && RectUsable(r) && !IsFullScreenRect(r)) {
                float ax = 0.0f, ay = 0.0f;
                PickClusterAnchor(r, ax, ay);
                float sc[4] = { r[0], r[1], r[2], r[3] };
                TransformRect(sc, ax, ay, s);
                const float pad = 0.004f;
                if (u >= sc[0] - pad && u <= sc[2] + pad && v >= sc[1] - pad && v <= sc[3] + pad) {
                    return MapWithAnchor(px, py, ax, ay, outX, outY);
                }
            }
            node = *reinterpret_cast<void**>(reinterpret_cast<uintptr_t>(node) + 0x04);
        }
    }

    // 3. Top-left overlay cluster (station helper / minimap / status icons):
    //    drawn with anchor (0,0), so vanilla pixel = screen pixel / scale.
    if (u < 0.35f && v < 0.30f) {
        return MapWithAnchor(px, py, 0.0f, 0.0f, outX, outY);
    }
    // 4. Bottom-left message strip (VAL / status / trader icons), drawn outside
    //    any window with anchor (0,1).
    if (u < 0.12f && v > 0.50f) {
        return MapWithAnchor(px, py, 0.0f, 1.0f, outX, outY);
    }
    return false;
}

// ==============================================================================
// Hook 4: hit test — invert the draw transform for the mouse position
// ==============================================================================
static bool g_inMappedUiCall = false;
static int  g_swapDepth = 0;
static int  g_swapRealX = 0;
static int  g_swapRealY = 0;

int __fastcall hkUiHitTest(int mouseX, int mouseY, uint32_t param3, int rootNode)
{
    if (!g_inMappedUiCall && IsUiScaleActive()) {
        int mappedX = mouseX, mappedY = mouseY;
        if (MapPoint(mouseX, mouseY, mappedX, mappedY)) {
            g_inMappedUiCall = true;
            const int r = pOriginalUiHitTest(mappedX, mappedY, param3, rootNode);
            g_inMappedUiCall = false;
            return r;
        }
    }
    return pOriginalUiHitTest(mouseX, mouseY, param3, rootNode);
}

// ==============================================================================
// Mouse global swap (for the UI update pass and the click dispatcher, whose
// handlers read the mouse globals directly)
// ==============================================================================
struct SavedMouse {
    int   x, y;
    float nx, ny;
    int   down[6];
    bool  valid;
};

static void BeginMouseSwap(int mx, int my, SavedMouse& sv)
{
    sv.valid = true;
    const float W = *reinterpret_cast<const float*>(g_hud->screenWidthF);
    const float H = *reinterpret_cast<const float*>(g_hud->screenHeightF);

    sv.x = *reinterpret_cast<const int*>(g_hud->mouseX);
    sv.y = *reinterpret_cast<const int*>(g_hud->mouseY);
    if (g_swapDepth == 0) {
        // Remember the real cursor position (before the first swap) so the
        // tooltip draw, which runs inside the swapped UI update, can place its
        // box next to the real cursor.
        g_swapRealX = sv.x;
        g_swapRealY = sv.y;
    }
    ++g_swapDepth;
    sv.nx = *reinterpret_cast<const float*>(g_hud->mouseNormX);
    sv.ny = *reinterpret_cast<const float*>(g_hud->mouseNormY);

    *reinterpret_cast<int*>(g_hud->mouseX) = mx;
    *reinterpret_cast<int*>(g_hud->mouseY) = my;
    *reinterpret_cast<float*>(g_hud->mouseNormX) = (W > 0.0f) ? (static_cast<float>(mx) / W) : 0.0f;
    *reinterpret_cast<float*>(g_hud->mouseNormY) = (H > 0.0f) ? (static_cast<float>(my) / H) : 0.0f;

    const uintptr_t pairs[6] = {
        g_hud->downLeftX, g_hud->downLeftY,
        g_hud->downRightX, g_hud->downRightY,
        g_hud->downMidX, g_hud->downMidY
    };
    for (int i = 0; i < 6; ++i) {
        sv.down[i] = *reinterpret_cast<const int*>(pairs[i]);
    }
    for (int p = 0; p < 3; ++p) {
        const int dx = sv.down[p * 2];
        const int dy = sv.down[p * 2 + 1];
        if (dx == 0 && dy == 0) continue;
        int ox = dx, oy = dy;
        if (MapPoint(dx, dy, ox, oy)) {
            *reinterpret_cast<int*>(pairs[p * 2]) = ox;
            *reinterpret_cast<int*>(pairs[p * 2 + 1]) = oy;
        }
    }
}

static void EndMouseSwap(const SavedMouse& sv)
{
    if (!sv.valid) return;
    if (g_swapDepth > 0) --g_swapDepth;
    const uintptr_t pairs[6] = {
        g_hud->downLeftX, g_hud->downLeftY,
        g_hud->downRightX, g_hud->downRightY,
        g_hud->downMidX, g_hud->downMidY
    };
    for (int i = 0; i < 6; ++i) {
        *reinterpret_cast<int*>(pairs[i]) = sv.down[i];
    }
    *reinterpret_cast<int*>(g_hud->mouseX) = sv.x;
    *reinterpret_cast<int*>(g_hud->mouseY) = sv.y;
    *reinterpret_cast<float*>(g_hud->mouseNormX) = sv.nx;
    *reinterpret_cast<float*>(g_hud->mouseNormY) = sv.ny;
}

// Hook 5b: research-tree window draw. When it draws the tech nodes it records
// the hovered node (this+0x11a, which the tooltip text getter reads) by
// comparing the RAW mouse globals against the window's UNSCALED item rects.
// With HUD scaling the icons are drawn elsewhere on screen, so the hover never
// matched and no tooltip text was produced. Map the mouse to the vanilla
// position for the duration of the draw.
typedef void(__fastcall* tTechTreeDraw)(void* self, void* dummy, void* rect, void* extra);
static tTechTreeDraw pOriginalTechTreeDraw = nullptr;

void __fastcall hkTechTreeDraw(void* self, void* dummy, void* rect, void* extra)
{
    if (!g_inMappedUiCall && IsUiScaleActive()) {
        const int mx = *reinterpret_cast<const int*>(g_hud->mouseX);
        const int my = *reinterpret_cast<const int*>(g_hud->mouseY);
        int ox = mx, oy = my;
        if (MapPoint(mx, my, ox, oy)) {
            SavedMouse sv{};
            sv.valid = false;
            BeginMouseSwap(ox, oy, sv);
            g_inMappedUiCall = true;
            pOriginalTechTreeDraw(self, dummy, rect, extra);
            g_inMappedUiCall = false;
            EndMouseSwap(sv);
            return;
        }
    }
    pOriginalTechTreeDraw(self, dummy, rect, extra);
}

// Hook 5c: message strip button hit test (bottom-left VAL / status / trader
// icon buttons). It receives pixel coordinates; when they arrive unmapped
// (outside our mapped update / click calls) map them back through the
// bottom-left corner anchor so the clickable area follows the scaled icons.
typedef int(__fastcall* tStripHitTest)(void* self, void* dummy, int x, int y);
static tStripHitTest pOriginalStripHitTest = nullptr;

// Hook 5d: bottom-left message stack (sliding notification icons) hit test.
// The message manager (the owner of the icons that FUN_0056fa90 draws at the
// bottom-left) hit-tests clicks with RAW pixel coordinates BEFORE the UI
// click dispatcher runs: x < 32, y inside the 32 px item slot. With HUD
// scaling the icons are drawn 32*s px tall at 32*s px from the left, so map
// the incoming pixel position through the bottom-left (0,1) anchor first.
typedef uint32_t(__fastcall* tMessageHitTest)(void* self, void* dummy, int x, int y, uint32_t type);
static tMessageHitTest pOriginalMessageHitTest = nullptr;

uint32_t __fastcall hkMessageHitTest(void* self, void* dummy, int x, int y, uint32_t type)
{
    const int rawX = x, rawY = y;
    bool mapped = false;
    if (!g_inMappedUiCall && IsUiScaleActive()) {
        int ox = x, oy = y;
        if (MapPoint(x, y, ox, oy)) {
            x = ox;
            y = oy;
            mapped = true;
        }
    }
    const uint32_t result = pOriginalMessageHitTest(self, dummy, x, y, type);
    static int s_msgLog = 0;
    if (s_msgLog < 24 && rawX < 96 && rawY > 850) {
        ++s_msgLog;
        LogHud("[HUD] messageHitTest raw=%d,%d mapped=%d -> %d,%d type=%u result=%u\n",
            rawX, rawY, mapped ? 1 : 0, x, y, type, result);
    }
    return result;
}

int __fastcall hkStripHitTest(void* self, void* dummy, int x, int y)
{
    if (!g_inMappedUiCall && IsUiScaleActive()) {
        const float W = *reinterpret_cast<const float*>(g_hud->screenWidthF);
        const float H = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        const float s = GetActiveHudScale(H);
        if (s > 1.01f && W > 0.0f && H > 0.0f) {
            const float u = static_cast<float>(x) / W;
            const float v = static_cast<float>(y) / H;
            if (u < 0.12f && v > 0.50f) {
                const float nu = u / s;
                const float nv = 1.0f + (v - 1.0f) / s;
                x = static_cast<int>(std::round(nu * W));
                y = static_cast<int>(std::round(nv * H));
            }
        }
    }
    return pOriginalStripHitTest(self, dummy, x, y);
}

// Hook 5: per-frame UI update pass (hover flags, helper drag, window updates)
static void __cdecl hkUiUpdate(void)
{
    g_lastWindowSet = false; // window layout / visibility may have changed this frame
    if (g_inlineIconsPushed) {
        ExitAnchor();
        g_inlineIconsPushed = false;
    }
    if (!g_inMappedUiCall && IsUiScaleActive()) {
        SavedMouse sv{};
        sv.valid = false;
        const int mx = *reinterpret_cast<const int*>(g_hud->mouseX);
        const int my = *reinterpret_cast<const int*>(g_hud->mouseY);
        int ox = mx, oy = my;
        if (MapPoint(mx, my, ox, oy)) {
            BeginMouseSwap(ox, oy, sv);
            g_inMappedUiCall = true;
            pOriginalUiUpdate();
            g_inMappedUiCall = false;
            EndMouseSwap(sv);
            return;
        }
    }
    pOriginalUiUpdate();
}

// Hook 6: click dispatcher (normal AND modal / active-window clicks)
static int __fastcall hkClickDispatch(int px, int py, uint32_t clickType, int rootSel)
{
    if (!g_inMappedUiCall && IsUiScaleActive()) {
        int ox = px, oy = py;
        if (MapPoint(px, py, ox, oy)) {
            SavedMouse sv{};
            sv.valid = false;
            BeginMouseSwap(ox, oy, sv);
            g_inMappedUiCall = true;
            const int r = pOriginalClickDispatch(ox, oy, clickType, rootSel);
            g_inMappedUiCall = false;
            EndMouseSwap(sv);
            return r;
        }
    }
    return pOriginalClickDispatch(px, py, clickType, rootSel);
}

// ==============================================================================
// Hook 7: overlay draw functions (forced anchor for quads + text + batches)
// ==============================================================================
static void RunOverlayFast(tFastIntVoid orig, int arg, float ax, float ay)
{
    const bool pushed = IsUiScaleActive() && EnterAnchor(ax, ay, true);
    orig(arg);
    if (pushed) ExitAnchor();
}

void __fastcall hkHelperDraw(int arg)
{
    // Station helper + minimap, top-left anchored.
    RunOverlayFast(pOriginalHelperDraw, arg, 0.0f, 0.0f);
}

void __fastcall hkIconsDraw(int arg)
{
    RunOverlayFast(pOriginalIconsDraw, arg, 0.0f, 0.0f);
}

void __fastcall hkIconRow(int arg)
{
    // Icon row at the bottom-right corner: the pattern-buffer slot frames, item
    // quads and slot icons all scale about (1,1), like the panel around them.
    static int s_iconRowLog = 0;
    if (s_iconRowLog < 2) {
        ++s_iconRowLog;
        const float sh = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        LogHud("[HUD] iconRow fired: h=%.1f scale=%.2f active=%d\n",
            sh, GetActiveHudScale(sh), IsUiScaleActive() ? 1 : 0);
    }
    RunOverlayFast(pOriginalIconRow, arg, 1.0f, 1.0f);
}

void __fastcall hkToastDraw(int arg)
{
    // Autosave toast bar: bottom centre.
    RunOverlayFast(pOriginalToastDraw, arg, 0.5f, 1.0f);
}

// In b3 / b3_debug the status icons are inlined in the master draw right
// after the banner call. Keep an anchor context open from the end of the
// banner until the tooltip draw (which follows the icons) closes it.
void __cdecl hkBannerDraw(void)
{
    if (g_inlineIconsPushed) {
        ExitAnchor();
        g_inlineIconsPushed = false;
    }
    // The banner draws a full-width ticker strip at the top and the 32x21
    // backing bar of the message strip at the bottom-left. No single anchor
    // fits both, so the quads are left to the per-quad overlay fallback in
    // hkSubmitQuad / hkGlyphDraw (top strip -> (0.5,0), bottom-left -> (0,1)).
    pOriginalBannerDraw();
    if (g_hud && g_hud->iconsDraw == 0 && IsUiScaleActive()) {
        g_inlineIconsPushed = EnterAnchor(1.0f, 0.0f, true);
    }
}

void __cdecl hkTooltipDraw(void)
{
    if (g_inlineIconsPushed) {
        ExitAnchor();
        g_inlineIconsPushed = false;
    }
    const bool active = IsUiScaleActive();
    float ax = 1.0f, ay = 0.5f;
    bool pushed = false;
    if (active) {
        // The engine centres the tooltip on the mouse global (x = mouseX -
        // width/2, y = mouseY + 32) and the draw runs inside the swapped UI
        // update, so the mouse global holds the MAPPED (vanilla) cursor
        // position. Scale the box around the anchor that maps that mapped
        // position back onto the real cursor, so the box lands centred on the
        // cursor (vanilla offset * scale).
        const float W = *reinterpret_cast<const float*>(g_hud->screenWidthF);
        const float H = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        const float s = GetActiveHudScale(H);
        const float mx = static_cast<float>(*reinterpret_cast<const int*>(g_hud->mouseX));
        const float my = static_cast<float>(*reinterpret_cast<const int*>(g_hud->mouseY));
        const float rx = static_cast<float>(g_swapDepth > 0 ? g_swapRealX : *reinterpret_cast<const int*>(g_hud->mouseX));
        const float ry = static_cast<float>(g_swapDepth > 0 ? g_swapRealY : *reinterpret_cast<const int*>(g_hud->mouseY));
        if (W > 0.0f && H > 0.0f && s > 1.01f) {
            const float d = 1.0f - s;
            if (d < -0.0001f) {
                ax = (rx - mx * s) / d / W;
                ay = (ry - my * s) / d / H;
                if (!std::isfinite(ax)) ax = rx / W;
                if (!std::isfinite(ay)) ay = ry / H;
                if (ax < 0.0f) ax = 0.0f; else if (ax > 1.0f) ax = 1.0f;
                if (ay < 0.0f) ay = 0.0f; else if (ay > 1.0f) ay = 1.0f;
            }
        }
        pushed = EnterAnchor(ax, ay, true);
    }
    pOriginalTooltipDraw();
    if (pushed) ExitAnchor();
}

// Hook 8: Overview dial fan and income graph curve (raw clip-space vertices)
void __fastcall hkDialDraw(void* self, int dummy, int a2, int a3)
{
    bool wrapped = false;
    if (IsUiScaleActive() && self != nullptr && !IsBadReadPtr(self, 0x90) &&
        *reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(self) + 0x60) != 0) {
        float ax = 0.0f, ay = 0.0f;
        if (ResolveTopLevelAnchor(self, ax, ay)) {
            wrapped = EnterAnchor(ax, ay, true);
        }
    }
    pOriginalDialDraw(self, dummy, a2, a3);
    if (wrapped) ExitAnchor();
}

void __fastcall hkGraphDraw(int self, int dummy, int a2, int a3)
{
    bool wrapped = false;
    if (IsUiScaleActive() && self != 0 && !IsBadReadPtr(reinterpret_cast<void*>(self), 0x90) &&
        *reinterpret_cast<const char*>(static_cast<uintptr_t>(self) + 0x60) != 0) {
        float ax = 0.0f, ay = 0.0f;
        if (ResolveTopLevelAnchor(reinterpret_cast<void*>(self), ax, ay)) {
            wrapped = EnterAnchor(ax, ay, true);
        }
    }
    pOriginalGraphDraw(self, dummy, a2, a3);
    if (wrapped) ExitAnchor();
}

// ==============================================================================
// Hook 9: 3D vertex batch lock / flush — scale vertices written while a vertex
// context is active (radar blips, dial fan, graph curve).
// ==============================================================================
struct VtxRec {
    void* batch;
    float* start;
    bool   xform;
    float  ax, ay, s;
};

#define VTX_REC_MAX 64
static VtxRec g_vtxRec[VTX_REC_MAX]{};
static int    g_vtxRecCount = 0;

uint32_t __fastcall hkBatchLock(void* self, int dummy, int nTris, int nVerts)
{
    const uint32_t res = pOriginalBatchLock(self, dummy, nTris, nVerts);
    if ((res & 0xff) != 0 && self != nullptr && !IsBadReadPtr(self, 0x40)) {
        float* start = *reinterpret_cast<float**>(reinterpret_cast<uintptr_t>(self) + 0x0c);
        if (start != nullptr) {
            const bool xform = (g_vtxActive && g_inSubmitQuad == 0);
            // Consecutive locks of the same batch with the same context write
            // contiguous vertices (the dial locks one triangle per lock and
            // flushes once at the end): keep the first start pointer and let
            // the segment grow to the write pointer at flush time.
            if (g_vtxRecCount > 0) {
                const VtxRec& last = g_vtxRec[g_vtxRecCount - 1];
                if (last.batch == self && last.xform == xform &&
                    (!xform || (last.ax == g_vtxAx && last.ay == g_vtxAy && last.s == g_vtxScale))) {
                    return res;
                }
            }
            if (g_vtxRecCount >= VTX_REC_MAX) {
                // Drop the oldest record.
                for (int i = 1; i < VTX_REC_MAX; ++i) g_vtxRec[i - 1] = g_vtxRec[i];
                g_vtxRecCount = VTX_REC_MAX - 1;
            }
            VtxRec& r = g_vtxRec[g_vtxRecCount++];
            r.batch = self;
            r.start = start;
            r.xform = xform;
            r.ax = g_vtxAx;
            r.ay = g_vtxAy;
            r.s = g_vtxScale;
        }
    }
    return res;
}

uint32_t __fastcall hkBatchFlush(int batch)
{
    void* const b = reinterpret_cast<void*>(batch);
    bool any = false;
    for (int i = 0; i < g_vtxRecCount; ++i) {
        if (g_vtxRec[i].batch == b) { any = true; break; }
    }
    if (any) {
        float* writeEnd = nullptr;
        if (!IsBadReadPtr(b, 0x40)) {
            writeEnd = *reinterpret_cast<float**>(static_cast<uintptr_t>(batch) + 0x0c);
        }
        // Each record covers [start, next record start of the same batch) or
        // up to the current write pointer for the last record of the batch.
        for (int i = 0; i < g_vtxRecCount; ++i) {
            if (g_vtxRec[i].batch != b) continue;
            const VtxRec r = g_vtxRec[i];
            if (!r.xform || r.start == nullptr || !(r.s > 1.01f)) continue;
            float* segEnd = nullptr;
            for (int j = i + 1; j < g_vtxRecCount; ++j) {
                if (g_vtxRec[j].batch == b) { segEnd = g_vtxRec[j].start; break; }
            }
            if (segEnd == nullptr) segEnd = writeEnd;
            if (segEnd == nullptr || segEnd <= r.start) continue;
            uintptr_t bytes = reinterpret_cast<uintptr_t>(segEnd) - reinterpret_cast<uintptr_t>(r.start);
            if (bytes > 0x200000u) bytes = 0x200000u; // sanity cap
            __try {
                for (uintptr_t off = 0; off + 0x20u <= bytes; off += 0x20u) {
                    float* v = reinterpret_cast<float*>(reinterpret_cast<char*>(r.start) + off);
                    v[0] = r.ax + (v[0] - r.ax) * r.s;
                    v[1] = r.ay + (v[1] - r.ay) * r.s;
                }
            }
            __except (EXCEPTION_EXECUTE_HANDLER) {
            }
        }
        // Remove all records of this batch.
        int w = 0;
        for (int i = 0; i < g_vtxRecCount; ++i) {
            if (g_vtxRec[i].batch != b) g_vtxRec[w++] = g_vtxRec[i];
        }
        g_vtxRecCount = w;
    }
    return pOriginalBatchFlush(batch);
}

// ==============================================================================
// Plugin Initialization
// ==============================================================================
static bool HookFastInt(uintptr_t target, void* detour, LPVOID* original, const char* name)
{
    if (target == 0) return false;
    if (MH_CreateHook(reinterpret_cast<void*>(target), detour, original) != MH_OK) {
        LogHud("[HUD] FAILED to create hook %s at 0x%08X.\n", name, static_cast<unsigned>(target));
        return false;
    }
    MH_EnableHook(reinterpret_cast<void*>(target));
    LogHud("[HUD] Hooked %s at 0x%08X.\n", name, static_cast<unsigned>(target));
    return true;
}

static void InstallHudHooks()
{
    g_gameBaseAddress = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    DWORD timeStamp = 0;
    g_hud = DetectHudOffsets(timeStamp);
    if (!g_hud) {
        LogHud("[HUD] Game build TimeStamp=0x%08X is not a supported Startopia build; HUD hooks skipped.\n", timeStamp);
        SetHudStatus("disabled (unknown build)");
        return;
    }

    LogHud("[HUD] Detected Startopia %s (TimeStamp=0x%08X).\n", g_hud->versionLabel, timeStamp);

    MH_Initialize();

    HookFastInt(g_hud->submitQuad, reinterpret_cast<void*>(&hkSubmitQuad),
        reinterpret_cast<LPVOID*>(&pOriginalSubmitQuad), "submitQuad");

    if (g_hud->glyphDraw != 0) {
        HookFastInt(g_hud->glyphDraw, reinterpret_cast<void*>(&hkGlyphDraw),
            reinterpret_cast<LPVOID*>(&pOriginalGlyphDraw), "glyphDraw");
    }

    HookFastInt(g_hud->pixelBlit, reinterpret_cast<void*>(&hkPixelBlit),
        reinterpret_cast<LPVOID*>(&pOriginalPixelBlit), "pixelBlit");

    HookFastInt(g_hud->uiHitTest, reinterpret_cast<void*>(&hkUiHitTest),
        reinterpret_cast<LPVOID*>(&pOriginalUiHitTest), "uiHitTest");

    // --- v4 hooks ---
    if (g_hud->uiUpdate != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->uiUpdate), reinterpret_cast<void*>(&hkUiUpdate),
            reinterpret_cast<LPVOID*>(&pOriginalUiUpdate)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->uiUpdate));
        LogHud("[HUD] Hooked uiUpdate at 0x%08X.\n", static_cast<unsigned>(g_hud->uiUpdate));
    }
    else {
        LogHud("[HUD] FAILED to hook uiUpdate.\n");
    }

    if (g_hud->clickDispatch != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->clickDispatch), reinterpret_cast<void*>(&hkClickDispatch),
            reinterpret_cast<LPVOID*>(&pOriginalClickDispatch)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->clickDispatch));
        LogHud("[HUD] Hooked clickDispatch at 0x%08X.\n", static_cast<unsigned>(g_hud->clickDispatch));
    }
    else {
        LogHud("[HUD] FAILED to hook clickDispatch.\n");
    }

    if (g_hud->helperDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->helperDraw), reinterpret_cast<void*>(&hkHelperDraw),
            reinterpret_cast<LPVOID*>(&pOriginalHelperDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->helperDraw));
        LogHud("[HUD] Hooked helperDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->helperDraw));
    }
    else {
        LogHud("[HUD] FAILED to hook helperDraw.\n");
    }

    if (g_hud->iconsDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->iconsDraw), reinterpret_cast<void*>(&hkIconsDraw),
            reinterpret_cast<LPVOID*>(&pOriginalIconsDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->iconsDraw));
        LogHud("[HUD] Hooked iconsDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->iconsDraw));
    }

    if (g_hud->iconRow != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->iconRow), reinterpret_cast<void*>(&hkIconRow),
            reinterpret_cast<LPVOID*>(&pOriginalIconRow)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->iconRow));
        LogHud("[HUD] Hooked iconRow at 0x%08X.\n", static_cast<unsigned>(g_hud->iconRow));
    }

    if (g_hud->bannerDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->bannerDraw), reinterpret_cast<void*>(&hkBannerDraw),
            reinterpret_cast<LPVOID*>(&pOriginalBannerDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->bannerDraw));
        LogHud("[HUD] Hooked bannerDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->bannerDraw));
    }

    if (g_hud->tooltipDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->tooltipDraw), reinterpret_cast<void*>(&hkTooltipDraw),
            reinterpret_cast<LPVOID*>(&pOriginalTooltipDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->tooltipDraw));
        LogHud("[HUD] Hooked tooltipDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->tooltipDraw));
    }

    if (g_hud->toastDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->toastDraw), reinterpret_cast<void*>(&hkToastDraw),
            reinterpret_cast<LPVOID*>(&pOriginalToastDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->toastDraw));
        LogHud("[HUD] Hooked toastDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->toastDraw));
    }

    if (g_hud->dialDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->dialDraw), reinterpret_cast<void*>(&hkDialDraw),
            reinterpret_cast<LPVOID*>(&pOriginalDialDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->dialDraw));
        LogHud("[HUD] Hooked dialDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->dialDraw));
    }

    if (g_hud->graphDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->graphDraw), reinterpret_cast<void*>(&hkGraphDraw),
            reinterpret_cast<LPVOID*>(&pOriginalGraphDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->graphDraw));
        LogHud("[HUD] Hooked graphDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->graphDraw));
    }

    if (g_hud->batchLock != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->batchLock), reinterpret_cast<void*>(&hkBatchLock),
            reinterpret_cast<LPVOID*>(&pOriginalBatchLock)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->batchLock));
        LogHud("[HUD] Hooked batchLock at 0x%08X.\n", static_cast<unsigned>(g_hud->batchLock));
    }

    if (g_hud->batchFlush != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->batchFlush), reinterpret_cast<void*>(&hkBatchFlush),
            reinterpret_cast<LPVOID*>(&pOriginalBatchFlush)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->batchFlush));
        LogHud("[HUD] Hooked batchFlush at 0x%08X.\n", static_cast<unsigned>(g_hud->batchFlush));
    }

    if (g_hud->techTreeDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->techTreeDraw), reinterpret_cast<void*>(&hkTechTreeDraw),
            reinterpret_cast<LPVOID*>(&pOriginalTechTreeDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->techTreeDraw));
        LogHud("[HUD] Hooked techTreeDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->techTreeDraw));
    }

    if (g_hud->stripHitTest != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->stripHitTest), reinterpret_cast<void*>(&hkStripHitTest),
            reinterpret_cast<LPVOID*>(&pOriginalStripHitTest)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->stripHitTest));
        LogHud("[HUD] Hooked stripHitTest at 0x%08X.\n", static_cast<unsigned>(g_hud->stripHitTest));
    }

    if (g_hud->messageHitTest != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->messageHitTest), reinterpret_cast<void*>(&hkMessageHitTest),
            reinterpret_cast<LPVOID*>(&pOriginalMessageHitTest)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->messageHitTest));
        LogHud("[HUD] Hooked messageHitTest at 0x%08X.\n", static_cast<unsigned>(g_hud->messageHitTest));
    }

    if (g_hud->cursorDraw != 0 &&
        MH_CreateHook(reinterpret_cast<void*>(g_hud->cursorDraw), reinterpret_cast<void*>(&hkCursorDraw),
            reinterpret_cast<LPVOID*>(&pOriginalCursorDraw)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->cursorDraw));
        LogHud("[HUD] Hooked cursorDraw at 0x%08X.\n", static_cast<unsigned>(g_hud->cursorDraw));
    }

    LogHud("[INIT] StartopiaHUD active (%s, EnableHudScale=%d, HUDScale=%.2f).\n",
        g_hud->versionLabel, g_config.enableHudScale ? 1 : 0, g_config.hudScale);
    SetHudStatus("active");
}

static bool IsStubLauncherProcess()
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

static void InitHudPlugin()
{
    if (g_pluginInitialized) return;
    g_pluginInitialized = true;

    if (!IsStubLauncherProcess()) {
        LoadOrCreateHudIni();
        InstallHudHooks();
    }
    else {
        SetHudStatus("inactive (stub launcher)");
    }
}

extern "C" __declspec(dllexport) void InitializeASI()
{
    InitHudPlugin();
    SP_LogSetStatus("StartopiaHUD", g_status);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        InitHudPlugin();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        SetHudStatus("stopped");
        if (g_logFile) {
            fclose(g_logFile);
            g_logFile = nullptr;
        }
    }
    return TRUE;
}

#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include "..\..\Shared\MinHook.h"

// ==============================================================================
// Multi-Version Engine Address Table
// (1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug, 1.02)
// Every value was read from the matching Ghidra dump and checked against the
// exe bytes with tools/verify_hud_addresses.py.
// ==============================================================================
struct HudOffsets {
    const char* versionLabel;
    uintptr_t gameModeState;    // byte, 3 = Main Menu
    uintptr_t gameActiveFlag;   // uint32, non-zero in-game
    uintptr_t localPlayerPtr;   // active player object
    uintptr_t activeDeckPtr;    // active deck pointer
    uintptr_t pauseMenuPtr;     // non-null while the Esc Pause Menu is open
    uintptr_t screenWidthF;     // float screen width
    uintptr_t screenHeightF;    // float screen height
    uintptr_t quadOffsetXF;     // float X offset added to quad screen coords
    uintptr_t quadOffsetYF;     // float Y offset added to quad screen coords
    uintptr_t cursorXI;         // int cursor X
    uintptr_t cursorYI;         // int cursor Y
    uintptr_t fadeSpritePtr;    // fullscreen fade overlay sprite
    uintptr_t submitNormQuad;   // FUN: submit one normalised quad
    uintptr_t uiMasterUpdate;   // FUN: UI master update
    uintptr_t uiHitTest;        // FUN: UI hit test
    uintptr_t deckBarHitTest;   // FUN: deck bar hit test
};

// Startopia 1.00 (TimeDateStamp 0x3B1043EA)
static const HudOffsets HUDOFF_1_00 = {
    "1.00",
    0x0086ACAC, // DAT_0086acac  mode state
    0x0086ACB0, // DAT_0086acb0  active flag
    0x009A7C9C, // DAT_009a7c9c  local player
    0x008905FC, // DAT_008905fc  active deck pointer
    0x009F8D40, // DAT_009f8d40  pause menu pointer
    0x00A01F28, // DAT_00a01f28  screen width (float)
    0x00A01F88, // DAT_00a01f88  screen height (float)
    0x00AC3E68, // _DAT_00ac3e68 quad X offset (float)
    0x00AC3E38, // _DAT_00ac3e38 quad Y offset (float)
    0x00A06CFC, // DAT_00a06cfc  cursor X (int)
    0x00A06CF8, // DAT_00a06cf8  cursor Y (int)
    0x00C8D138, // DAT_00c8d138  fade overlay sprite
    0x00625CE0, // FUN_00625ce0  submit normalised quad
    0x0052DBC0, // FUN_0052dbc0  UI master update
    0x0052EA70, // FUN_0052ea70  UI hit test
    0x0052ACC0  // FUN_0052acc0  deck bar hit test (returns hit node)
};

// Startopia 1.01 (TimeDateStamp 0x3B727110)
static const HudOffsets HUDOFF_1_01 = {
    "1.01",
    0x00877794, // DAT_00877794  mode state
    0x00877798, // DAT_00877798  active flag
    0x009B4CD4, // DAT_009b4cd4  local player
    0x0089D0E4, // DAT_0089d0e4  active deck pointer
    0x00A06040, // DAT_00a06040  pause menu pointer
    0x00A0F338, // DAT_00a0f338  screen width (float)
    0x00A0F398, // DAT_00a0f398  screen height (float)
    0x00AD1380, // _DAT_00ad1380 quad X offset (float)
    0x00AD1350, // _DAT_00ad1350 quad Y offset (float)
    0x00A1412C, // DAT_00a1412c  cursor X (int)
    0x00A14128, // DAT_00a14128  cursor Y (int)
    0x00C9BB00, // DAT_00c9bb00  fade overlay sprite
    0x00630AA0, // FUN_00630aa0  submit normalised quad
    0x00536380, // FUN_00536380  UI master update
    0x00537240, // FUN_00537240  UI hit test
    0x005334A0  // FUN_005334a0  deck bar hit test (returns hit node)
};

// Startopia 1.01.1-b3 (TimeDateStamp 0x60985B0A)
static const HudOffsets HUDOFF_1_01_1_B3 = {
    "1.01.1-b3",
    0x00A9527F, // DAT_00a9527f  mode state
    0x00A95518, // DAT_00a95518  active flag
    0x00BE7C2C, // DAT_00be7c2c  local player
    0x008159A0, // PTR_DAT_008159a0 active deck pointer variable
    0x00BEE258, // DAT_00bee258  pause menu pointer
    0x00C06A8C, // DAT_00c06a8c  screen width (float)
    0x00C06A90, // DAT_00c06a90  screen height (float)
    0x008E29C0, // _DAT_008e29c0 quad X offset (float)
    0x008E29EC, // _DAT_008e29ec quad Y offset (float)
    0x00846948, // DAT_00846948  cursor X (int)
    0x0084694C, // DAT_0084694c  cursor Y (int)
    0x0080766C, // DAT_0080766c  fade overlay sprite
    0x004D62A0, // FUN_004d62a0  submit normalised quad
    0x00611780, // FUN_00611780  UI master update
    0x00610E80, // FUN_00610e80  UI hit test
    0x005FC740  // FUN_005fc740  deck bar hit test (bool)
};

// Startopia 1.01.1-b3 debug build (TimeDateStamp 0x625AC486)
static const HudOffsets HUDOFF_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug",
    0x00AA27D7, // DAT_00aa27d7  mode state
    0x00AA2A70, // DAT_00aa2a70  active flag
    0x00BF5170, // DAT_00bf5170  local player
    0x00822B60, // PTR_DAT_00822b60 active deck pointer variable
    0x00BFB7B8, // DAT_00bfb7b8  pause menu pointer
    0x00C13FEC, // DAT_00c13fec  screen width (float)
    0x00C13FF0, // DAT_00c13ff0  screen height (float)
    0x008EFEF8, // _DAT_008efef8 quad X offset (float)
    0x008EFF24, // _DAT_008eff24 quad Y offset (float)
    0x00853E78, // DAT_00853e78  cursor X (int)
    0x00853E7C, // DAT_00853e7c  cursor Y (int)
    0x0081466C, // DAT_0081466c  fade overlay sprite
    0x004D8740, // FUN_004d8740  submit normalised quad
    0x00616040, // FUN_00616040  UI master update
    0x00615740, // FUN_00615740  UI hit test
    0x00600FC0  // FUN_00600fc0  deck bar hit test (bool)
};

// Startopia 1.02 (TimeDateStamp 0x4129209B)
static const HudOffsets HUDOFF_1_02 = {
    "1.02",
    0x00964410, // DAT_00964410  mode state
    0x00964414, // DAT_00964414  active flag
    0x00A76100, // DAT_00a76100  local player
    0x009DB998, // DAT_009db998  active deck pointer variable
    0x00AC80B0, // DAT_00ac80b0  pause menu pointer
    0x00AD11C0, // DAT_00ad11c0  screen width (float)
    0x00AD121C, // DAT_00ad121c  screen height (float)
    0x00B59EC8, // DAT_00b59ec8  quad X offset (float)
    0x00B59EF4, // DAT_00b59ef4  quad Y offset (float)
    0x00AD5FC8, // DAT_00ad5fc8  cursor X (int)
    0x00AD5FC4, // DAT_00ad5fc4  cursor Y (int)
    0x00D25378, // DAT_00d25378  fade overlay sprite
    0x0066EC40, // FUN_0066ec40  submit normalised quad
    0x00567710, // FUN_00567710  UI master update
    0x005686E0, // FUN_005686e0  UI hit test
    0x00564B50  // FUN_00564b50  deck bar hit test (bool)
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
    // These are the first 16 bytes of the UI master update function of each build.
    const BYTE sig100[] = { 0x53, 0x56, 0x8B, 0xF1, 0x33, 0xDB, 0x89, 0x1D, 0x38, 0x6D, 0xA0, 0x00, 0x88, 0x1D, 0x07, 0x6D };
    const BYTE sig101[] = { 0x53, 0x56, 0x8B, 0xF1, 0x33, 0xDB, 0x89, 0x1D, 0x68, 0x41, 0xA1, 0x00, 0x88, 0x1D, 0x37, 0x41 };
    const BYTE sigB3[]  = { 0x57, 0x8B, 0xF9, 0xC7, 0x05, 0x80, 0x69, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC6, 0x05, 0x47 };
    const BYTE sigB3D[] = { 0x57, 0x8B, 0xF9, 0xC7, 0x05, 0xB0, 0x3E, 0x85, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC6, 0x05, 0x77 };
    const BYTE sig102[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20, 0x89, 0x4D, 0xEC, 0xC7, 0x05, 0xFC, 0x5F, 0xAD, 0x00, 0x00 };

    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_00.uiMasterUpdate - 0x00400000), sig100, sizeof(sig100))) return &HUDOFF_1_00;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_01.uiMasterUpdate - 0x00400000), sig101, sizeof(sig101))) return &HUDOFF_1_01;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_01_1_B3.uiMasterUpdate - 0x00400000), sigB3, sizeof(sigB3))) return &HUDOFF_1_01_1_B3;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_01_1_B3_DEBUG.uiMasterUpdate - 0x00400000), sigB3D, sizeof(sigB3D))) return &HUDOFF_1_01_1_B3_DEBUG;
    if (CheckHudBytesAtRVA(static_cast<DWORD>(HUDOFF_1_02.uiMasterUpdate - 0x00400000), sig102, sizeof(sig102))) return &HUDOFF_1_02;

    return nullptr;
}

// ==============================================================================
// Configuration (StartopiaHUD.ini)
// ==============================================================================
struct HudConfig {
    bool  enableHudScale = true;
    float hudScale = 0.0f; // 0.0 = Auto (screenH / 720.0f, e.g. 1.5x at 1080p, 2.0x at 1440p, 3.0x at 4K)
    bool  enableLog = false;
};

static HudConfig g_config;
static char      g_iniPath[MAX_PATH]{};
static char      g_logPath[MAX_PATH]{};
static FILE* g_logFile = nullptr;
static bool      g_pluginInitialized = false;
static HMODULE   g_hSelfModule = nullptr;
static DWORD     g_bootTick = 0;

static HWND      g_subclassedHwnd = nullptr;
static WNDPROC   pOriginalWndProc = nullptr;

static void LogHud(const char* fmt, ...)
{
    if (!g_config.enableLog) return;
    if (!g_logFile && g_logPath[0] != '\0') {
        fopen_s(&g_logFile, g_logPath, "a");
    }
    if (!g_logFile) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char msgBuf[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
    va_end(args);

    fprintf(g_logFile, "[%04d-%02d-%02d %02d:%02d:%02d.%03d] %s",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        msgBuf);
    fflush(g_logFile);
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
                "; HUDScale: 0 = Auto (1.5x at 1080p, 2.0x at 1440p, 3.0x at 4K), or explicit multiplier e.g. 1.5, 2.0\n"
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
// Exact x86 Engine Function Typedefs (Verified Crash-Free Signatures)
// ==============================================================================
typedef void(__fastcall* tSubmitNormQuad)(void* pSprite, float* pNormDest4, float* pUvRect, float* pClipRect4, uint32_t color);
typedef void(__fastcall* tUiMasterUpdate)(int* rootNode);
typedef int(__fastcall* tUiHitTest)(int mouseX, int mouseY, uint32_t param3, int rootNode);
typedef int* (__thiscall* tDeckBarHitTest)(void* pDeckBar, int mouseX, int mouseY);

static tSubmitNormQuad pOriginalSubmitNormQuad = nullptr;
static tUiMasterUpdate pOriginalUiMasterUpdate = nullptr;
static tUiHitTest      pOriginalUiHitTest = nullptr;
static tDeckBarHitTest pOriginalDeckBarHitTest = nullptr;

static inline bool IsInGameStationActive()
{
    if (!g_hud) return false;
    if (!g_config.enableHudScale) return false;
    if ((GetTickCount() - g_bootTick) < 5000) return false;

    uint8_t   gameMode = *reinterpret_cast<const uint8_t*>(g_hud->gameModeState);
    uint32_t  gameState = *reinterpret_cast<const uint32_t*>(g_hud->gameActiveFlag);
    uintptr_t player = *reinterpret_cast<const uintptr_t*>(g_hud->localPlayerPtr);
    uintptr_t activeDeck = *reinterpret_cast<const uintptr_t*>(g_hud->activeDeckPtr);
    uintptr_t pauseMenu = *reinterpret_cast<const uintptr_t*>(g_hud->pauseMenuPtr);

    // Stay completely dormant on Main Menu (gameMode == 3) or when Esc Pause Menu is active (pauseMenu != 0)
    if (gameMode == 3 || pauseMenu != 0 || gameState == 0 || player == 0 || activeDeck == 0) {
        return false;
    }

    if (IsBadReadPtr(reinterpret_cast<const void*>(player), 0x20)) return false;
    if (IsBadReadPtr(reinterpret_cast<const void*>(activeDeck), 4)) return false;

    return true;
}

static inline float GetActiveHudScale(float screenH)
{
    if (g_config.hudScale >= 1.0f) {
        return g_config.hudScale;
    }
    if (screenH <= 600.0f) return 1.0f;
    float autoScale = screenH / 720.0f;
    if (autoScale < 1.0f) autoScale = 1.0f;
    if (autoScale > 3.5f) autoScale = 3.5f;
    return autoScale;
}

// ==============================================================================
// Cohesive Anchor Mapping
// ==============================================================================
// - Top-Left Radar/Status (u < 0.14 && v < 0.28): kept at 1.0x so the 3D radar viewport matches its frame 1:1
// - Bottom-Left VAL Message Queue (u < 0.06 && v > 0.70): scaled around (0.0, 1.0)
// - Bottom Status Strip (v > 0.94 && u >= 0.06): scaled around (0.5, 1.0)
// - Floating Windows (Station Overview, Build Menu, VAL Messagebox, Crate Panel): scaled around (0.5, 0.22)
static inline bool GetHudTransformForNormPoint(float u, float v, float scale, float& outAx, float& outAy, float& outScale)
{
    if (u < 0.14f && v < 0.28f) {
        outAx = 0.0f;
        outAy = 0.0f;
        outScale = 1.0f;
        return false;
    }
    if (u < 0.06f && v > 0.70f) {
        outAx = 0.0f;
        outAy = 1.0f;
        outScale = scale;
        return true;
    }
    if (v > 0.94f && u >= 0.06f) {
        outAx = 0.5f;
        outAy = 1.0f;
        outScale = scale;
        return true;
    }
    outAx = 0.5f;
    outAy = 0.22f;
    outScale = scale;
    return true;
}

static inline void ScaleNormRectWithAnchor(const float* inRect, float* outRect, float ax, float ay, float scale)
{
    outRect[0] = ax + (inRect[0] - ax) * scale;
    outRect[1] = ay + (inRect[1] - ay) * scale;
    outRect[2] = ax + (inRect[2] - ax) * scale;
    outRect[3] = ay + (inRect[3] - ay) * scale;
}

static inline void MapCursorScreenToUnscaled(int mouseX, int mouseY, float screenW, float screenH, float scale, int& outX, int& outY)
{
    float su = static_cast<float>(mouseX) / screenW;
    float sv = static_cast<float>(mouseY) / screenH;

    // Top-left radar/status HUD is at 1.0x -> pass cursor coordinates through unchanged
    if (su <= 0.14f && sv <= 0.28f) {
        outX = mouseX;
        outY = mouseY;
        return;
    }

    float ax = 0.5f;
    float ay = 0.22f;

    if (su <= 0.06f * scale && sv >= 1.0f - (0.30f * scale)) {
        ax = 0.0f;
        ay = 1.0f;
    }
    else if (sv >= 1.0f - (0.06f * scale) && su > 0.06f * scale) {
        ax = 0.5f;
        ay = 1.0f;
    }

    float uu = ax + (su - ax) / scale;
    float uv = ay + (sv - ay) / scale;

    outX = static_cast<int>(std::round(uu * screenW));
    outY = static_cast<int>(std::round(uv * screenH));
}

// ==============================================================================
// WndProc Subclass: Remaps Mouse Button Clicks Safely Without Mid-Code Hooks
// ==============================================================================
LRESULT CALLBACK HudMouseWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (IsInGameStationActive() &&
        (uMsg == WM_LBUTTONDOWN || uMsg == WM_LBUTTONUP || uMsg == WM_LBUTTONDBLCLK ||
            uMsg == WM_RBUTTONDOWN || uMsg == WM_RBUTTONUP || uMsg == WM_RBUTTONDBLCLK))
    {
        float screenW = *reinterpret_cast<const float*>(g_hud->screenWidthF);
        float screenH = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        float scale = GetActiveHudScale(screenH);
        if (scale > 1.01f && screenW > 0.0f && screenH > 0.0f) {
            int rawX = static_cast<int>(static_cast<short>(LOWORD(lParam)));
            int rawY = static_cast<int>(static_cast<short>(HIWORD(lParam)));

            int unscaledX = rawX;
            int unscaledY = rawY;
            MapCursorScreenToUnscaled(rawX, rawY, screenW, screenH, scale, unscaledX, unscaledY);

            int* pCurX = reinterpret_cast<int*>(g_hud->cursorXI);
            int* pCurY = reinterpret_cast<int*>(g_hud->cursorYI);
            int origX = *pCurX;
            int origY = *pCurY;

            *pCurX = unscaledX;
            *pCurY = unscaledY;
            LPARAM mappedLParam = MAKELPARAM(static_cast<WORD>(unscaledX), static_cast<WORD>(unscaledY));

            LRESULT res = CallWindowProcA(pOriginalWndProc, hwnd, uMsg, wParam, mappedLParam);

            *pCurX = origX;
            *pCurY = origY;
            return res;
        }
    }
    return CallWindowProcA(pOriginalWndProc, hwnd, uMsg, wParam, lParam);
}

static void EnsureGameWndProcSubclassed()
{
    if (g_subclassedHwnd != nullptr && IsWindow(g_subclassedHwnd)) {
        return;
    }
    HWND hwnd = FindWindowA("Startopia", nullptr);
    if (hwnd && IsWindow(hwnd)) {
        WNDPROC prev = reinterpret_cast<WNDPROC>(
            SetWindowLongA(hwnd, GWL_WNDPROC, reinterpret_cast<LONG>(HudMouseWndProc)));
        if (prev && prev != HudMouseWndProc) {
            pOriginalWndProc = prev;
            g_subclassedHwnd = hwnd;
            LogHud("[HUD] Subclassed Startopia WndProc (HWND=0x%p).\n", hwnd);
        }
    }
}

// ==============================================================================
// Hook 1: FUN_00630aa0 (Scales Floating HUD Windows & VAL Queue Cohesively)
// ==============================================================================
void __fastcall hkSubmitNormQuad(
    void* pSprite, float* pNormDest4, float* pUvRect, float* pClipRect4, uint32_t color)
{
    if (!IsInGameStationActive() || pSprite == nullptr || pNormDest4 == nullptr) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    EnsureGameWndProcSubclassed();

    float screenW = *reinterpret_cast<const float*>(g_hud->screenWidthF);
    float screenH = *reinterpret_cast<const float*>(g_hud->screenHeightF);
    float scale = GetActiveHudScale(screenH);

    if (scale <= 1.01f || screenW <= 0.0f || screenH <= 0.0f) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    // Do not scale fullscreen fade overlays (fadeSpritePtr) or full-viewport quads
    void* pFadeSprite = *reinterpret_cast<void* const*>(g_hud->fadeSpritePtr);
    float normW = pNormDest4[2] - pNormDest4[0];
    float normH = pNormDest4[3] - pNormDest4[1];
    if (pSprite == pFadeSprite || (normW >= 0.90f && normH >= 0.90f)) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    // Do not scale the 32x32 software cursor sprite
    float offX = *reinterpret_cast<const float*>(g_hud->quadOffsetXF);
    float offY = *reinterpret_cast<const float*>(g_hud->quadOffsetYF);
    int pixX = static_cast<int>(std::round(pNormDest4[0] * screenW - offX));
    int pixY = static_cast<int>(std::round(pNormDest4[1] * screenH - offY));
    int pixW = static_cast<int>(std::round(normW * screenW));
    int pixH = static_cast<int>(std::round(normH * screenH));
    int curX = *reinterpret_cast<const int*>(g_hud->cursorXI);
    int curY = *reinterpret_cast<const int*>(g_hud->cursorYI);
    if (pixW == 32 && pixH == 32 && std::abs(pixX - curX) <= 32 && std::abs(pixY - curY) <= 32) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    float cx = (pNormDest4[0] + pNormDest4[2]) * 0.5f;
    float cy = (pNormDest4[1] + pNormDest4[3]) * 0.5f;
    float ax = 0.5f;
    float ay = 0.22f;
    float effScale = scale;
    if (!GetHudTransformForNormPoint(cx, cy, scale, ax, ay, effScale)) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    float scaledDest[4];
    ScaleNormRectWithAnchor(pNormDest4, scaledDest, ax, ay, effScale);

    float scaledClip[4];
    float* pOutClip = nullptr;
    if (pClipRect4 != nullptr) {
        ScaleNormRectWithAnchor(pClipRect4, scaledClip, ax, ay, effScale);
        pOutClip = scaledClip;
    }

    pOriginalSubmitNormQuad(pSprite, scaledDest, pUvRect, pOutClip, color);
}

// ==============================================================================
// Hook 2: Master UI Update & Hit-Test Hooks (Crash-Free Signatures)
// ==============================================================================
void __fastcall hkUiMasterUpdate(int* rootNode)
{
    if (IsInGameStationActive()) {
        float screenW = *reinterpret_cast<const float*>(g_hud->screenWidthF);
        float screenH = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        float scale = GetActiveHudScale(screenH);
        if (scale > 1.01f && screenW > 0.0f && screenH > 0.0f) {
            int* pCurX = reinterpret_cast<int*>(g_hud->cursorXI);
            int* pCurY = reinterpret_cast<int*>(g_hud->cursorYI);
            int origX = *pCurX;
            int origY = *pCurY;

            int unscaledX = origX;
            int unscaledY = origY;
            MapCursorScreenToUnscaled(origX, origY, screenW, screenH, scale, unscaledX, unscaledY);

            *pCurX = unscaledX;
            *pCurY = unscaledY;
            pOriginalUiMasterUpdate(rootNode);
            *pCurX = origX;
            *pCurY = origY;
            return;
        }
    }
    pOriginalUiMasterUpdate(rootNode);
}

int __fastcall hkUiHitTest(int mouseX, int mouseY, uint32_t param3, int rootNode)
{
    if (IsInGameStationActive()) {
        float screenW = *reinterpret_cast<const float*>(g_hud->screenWidthF);
        float screenH = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        float scale = GetActiveHudScale(screenH);
        if (scale > 1.01f && screenW > 0.0f && screenH > 0.0f) {
            int unscaledX = mouseX;
            int unscaledY = mouseY;
            MapCursorScreenToUnscaled(mouseX, mouseY, screenW, screenH, scale, unscaledX, unscaledY);
            return pOriginalUiHitTest(unscaledX, unscaledY, param3, rootNode);
        }
    }
    return pOriginalUiHitTest(mouseX, mouseY, param3, rootNode);
}

int* __fastcall hkDeckBarHitTest(void* pDeckBar, void* /*edx*/, int mouseX, int mouseY)
{
    if (IsInGameStationActive()) {
        float screenW = *reinterpret_cast<const float*>(g_hud->screenWidthF);
        float screenH = *reinterpret_cast<const float*>(g_hud->screenHeightF);
        float scale = GetActiveHudScale(screenH);
        if (scale > 1.01f && screenW > 0.0f && screenH > 0.0f) {
            int unscaledX = mouseX;
            int unscaledY = mouseY;
            MapCursorScreenToUnscaled(mouseX, mouseY, screenW, screenH, scale, unscaledX, unscaledY);
            return pOriginalDeckBarHitTest(pDeckBar, unscaledX, unscaledY);
        }
    }
    return pOriginalDeckBarHitTest(pDeckBar, mouseX, mouseY);
}

// ==============================================================================
// Plugin Initialization & Stub Launcher Guard
// ==============================================================================
static void InstallHudHooks()
{
    // Select the address table of the running build (1.00, 1.01, 1.01.1-b3,
    // 1.01.1-b3_debug or 1.02). On an unknown build stay inert.
    g_gameBaseAddress = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    DWORD timeStamp = 0;
    g_hud = DetectHudOffsets(timeStamp);
    if (!g_hud) {
        LogHud("[HUD] Game build TimeStamp=0x%08X is not a supported Startopia build; HUD hooks skipped.\n", timeStamp);
        return;
    }

    LogHud("[HUD] Detected Startopia %s (TimeStamp=0x%08X).\n", g_hud->versionLabel, timeStamp);

    MH_Initialize();

    if (MH_CreateHook(reinterpret_cast<void*>(g_hud->submitNormQuad), reinterpret_cast<void*>(&hkSubmitNormQuad),
        reinterpret_cast<LPVOID*>(&pOriginalSubmitNormQuad)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->submitNormQuad));
        LogHud("[HUD] Hooked submitNormQuad at 0x%08X.\n", static_cast<unsigned>(g_hud->submitNormQuad));
    }

    if (MH_CreateHook(reinterpret_cast<void*>(g_hud->uiMasterUpdate), reinterpret_cast<void*>(&hkUiMasterUpdate),
        reinterpret_cast<LPVOID*>(&pOriginalUiMasterUpdate)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->uiMasterUpdate));
        LogHud("[HUD] Hooked uiMasterUpdate at 0x%08X.\n", static_cast<unsigned>(g_hud->uiMasterUpdate));
    }

    if (MH_CreateHook(reinterpret_cast<void*>(g_hud->uiHitTest), reinterpret_cast<void*>(&hkUiHitTest),
        reinterpret_cast<LPVOID*>(&pOriginalUiHitTest)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->uiHitTest));
        LogHud("[HUD] Hooked uiHitTest at 0x%08X.\n", static_cast<unsigned>(g_hud->uiHitTest));
    }

    if (MH_CreateHook(reinterpret_cast<void*>(g_hud->deckBarHitTest), reinterpret_cast<void*>(&hkDeckBarHitTest),
        reinterpret_cast<LPVOID*>(&pOriginalDeckBarHitTest)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(g_hud->deckBarHitTest));
        LogHud("[HUD] Hooked deckBarHitTest at 0x%08X.\n", static_cast<unsigned>(g_hud->deckBarHitTest));
    }

    LogHud("[INIT] StartopiaHUD active (%s, EnableHudScale=%d, HUDScale=%.2f).\n",
        g_hud->versionLabel, g_config.enableHudScale ? 1 : 0, g_config.hudScale);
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
    g_bootTick = GetTickCount();

    if (!IsStubLauncherProcess()) {
        LoadOrCreateHudIni();
        InstallHudHooks();
    }
}

extern "C" __declspec(dllexport) void InitializeASI()
{
    InitHudPlugin();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        InitHudPlugin();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (g_logFile) {
            fclose(g_logFile);
            g_logFile = nullptr;
        }
    }
    return TRUE;
}
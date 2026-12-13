#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include "MinHook.h"

// ==============================================================================
// Startopia v1.01 Engine Addresses (Verified from startopia.exe.c & raw bytes)
// ==============================================================================
static constexpr uintptr_t VA_GAME_MODE_STATE = 0x00877794; // DAT_00877794 (3 = Main Menu)
static constexpr uintptr_t VA_GAME_ACTIVE_FLAG = 0x00877798; // DAT_00877798 (non-zero in-game)
static constexpr uintptr_t VA_LOCAL_PLAYER_PTR = 0x009B4CD4; // DAT_009b4cd4 (active player object)
static constexpr uintptr_t VA_ACTIVE_DECK_PTR = 0x0089D0E4; // DAT_0089d0e4 (active deck pointer)
static constexpr uintptr_t VA_PAUSE_MENU_PTR = 0x00A06040; // DAT_00a06040 (non-null when Esc Pause Menu is open)
static constexpr uintptr_t VA_SCREEN_WIDTH_F = 0x00A0F338; // DAT_00a0f338 (float screen width)
static constexpr uintptr_t VA_SCREEN_HEIGHT_F = 0x00A0F398; // DAT_00a0f398 (float screen height)
static constexpr uintptr_t VA_QUAD_OFFSET_X_F = 0x00AD1380; // _DAT_00ad1380
static constexpr uintptr_t VA_QUAD_OFFSET_Y_F = 0x00AD1350; // _DAT_00ad1350
static constexpr uintptr_t VA_CURSOR_X_I = 0x00A1412C; // DAT_00a1412c
static constexpr uintptr_t VA_CURSOR_Y_I = 0x00A14128; // DAT_00a14128
static constexpr uintptr_t VA_FADE_SPRITE_PTR = 0x00C9BB00; // DAT_00c9bb00 (fullscreen fade overlay)

static constexpr uintptr_t VA_SUBMIT_NORM_QUAD = 0x00630AA0; // FUN_00630aa0(__fastcall: ECX=pSprite, EDX=pNormDest, stack=pUvRect,pClipRect,color -> RET 0x0C)
static constexpr uintptr_t VA_UI_MASTER_UPDATE = 0x00536380; // FUN_00536380(__fastcall: ECX=rootNode -> RET 0)
static constexpr uintptr_t VA_UI_HIT_TEST = 0x00537240; // FUN_00537240(__fastcall: ECX=mouseX, EDX=mouseY, stack=param3,rootNode -> RET 0x08)
static constexpr uintptr_t VA_DECK_BAR_HIT_TEST = 0x005334A0; // FUN_005334a0(__thiscall: ECX=pDeckBar, stack=mouseX,mouseY -> RET 0x08)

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
    if (!g_config.enableHudScale) return false;
    if ((GetTickCount() - g_bootTick) < 5000) return false;

    uint8_t   gameMode = *reinterpret_cast<const uint8_t*>(VA_GAME_MODE_STATE);
    uint32_t  gameState = *reinterpret_cast<const uint32_t*>(VA_GAME_ACTIVE_FLAG);
    uintptr_t player = *reinterpret_cast<const uintptr_t*>(VA_LOCAL_PLAYER_PTR);
    uintptr_t activeDeck = *reinterpret_cast<const uintptr_t*>(VA_ACTIVE_DECK_PTR);
    uintptr_t pauseMenu = *reinterpret_cast<const uintptr_t*>(VA_PAUSE_MENU_PTR);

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
        float screenW = *reinterpret_cast<const float*>(VA_SCREEN_WIDTH_F);
        float screenH = *reinterpret_cast<const float*>(VA_SCREEN_HEIGHT_F);
        float scale = GetActiveHudScale(screenH);
        if (scale > 1.01f && screenW > 0.0f && screenH > 0.0f) {
            int rawX = static_cast<int>(static_cast<short>(LOWORD(lParam)));
            int rawY = static_cast<int>(static_cast<short>(HIWORD(lParam)));

            int unscaledX = rawX;
            int unscaledY = rawY;
            MapCursorScreenToUnscaled(rawX, rawY, screenW, screenH, scale, unscaledX, unscaledY);

            int* pCurX = reinterpret_cast<int*>(VA_CURSOR_X_I);
            int* pCurY = reinterpret_cast<int*>(VA_CURSOR_Y_I);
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

    float screenW = *reinterpret_cast<const float*>(VA_SCREEN_WIDTH_F);
    float screenH = *reinterpret_cast<const float*>(VA_SCREEN_HEIGHT_F);
    float scale = GetActiveHudScale(screenH);

    if (scale <= 1.01f || screenW <= 0.0f || screenH <= 0.0f) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    // Do not scale fullscreen fade overlays (DAT_00c9bb00) or full-viewport quads
    void* pFadeSprite = *reinterpret_cast<void* const*>(VA_FADE_SPRITE_PTR);
    float normW = pNormDest4[2] - pNormDest4[0];
    float normH = pNormDest4[3] - pNormDest4[1];
    if (pSprite == pFadeSprite || (normW >= 0.90f && normH >= 0.90f)) {
        pOriginalSubmitNormQuad(pSprite, pNormDest4, pUvRect, pClipRect4, color);
        return;
    }

    // Do not scale the 32x32 software cursor sprite
    float offX = *reinterpret_cast<const float*>(VA_QUAD_OFFSET_X_F);
    float offY = *reinterpret_cast<const float*>(VA_QUAD_OFFSET_Y_F);
    int pixX = static_cast<int>(std::round(pNormDest4[0] * screenW - offX));
    int pixY = static_cast<int>(std::round(pNormDest4[1] * screenH - offY));
    int pixW = static_cast<int>(std::round(normW * screenW));
    int pixH = static_cast<int>(std::round(normH * screenH));
    int curX = *reinterpret_cast<const int*>(VA_CURSOR_X_I);
    int curY = *reinterpret_cast<const int*>(VA_CURSOR_Y_I);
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
        float screenW = *reinterpret_cast<const float*>(VA_SCREEN_WIDTH_F);
        float screenH = *reinterpret_cast<const float*>(VA_SCREEN_HEIGHT_F);
        float scale = GetActiveHudScale(screenH);
        if (scale > 1.01f && screenW > 0.0f && screenH > 0.0f) {
            int* pCurX = reinterpret_cast<int*>(VA_CURSOR_X_I);
            int* pCurY = reinterpret_cast<int*>(VA_CURSOR_Y_I);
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
        float screenW = *reinterpret_cast<const float*>(VA_SCREEN_WIDTH_F);
        float screenH = *reinterpret_cast<const float*>(VA_SCREEN_HEIGHT_F);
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
        float screenW = *reinterpret_cast<const float*>(VA_SCREEN_WIDTH_F);
        float screenH = *reinterpret_cast<const float*>(VA_SCREEN_HEIGHT_F);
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
    MH_Initialize();

    if (MH_CreateHook(reinterpret_cast<void*>(VA_SUBMIT_NORM_QUAD), reinterpret_cast<void*>(&hkSubmitNormQuad),
        reinterpret_cast<LPVOID*>(&pOriginalSubmitNormQuad)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(VA_SUBMIT_NORM_QUAD));
        LogHud("[HUD] Hooked FUN_00630aa0 at 0x%08X.\n", VA_SUBMIT_NORM_QUAD);
    }

    if (MH_CreateHook(reinterpret_cast<void*>(VA_UI_MASTER_UPDATE), reinterpret_cast<void*>(&hkUiMasterUpdate),
        reinterpret_cast<LPVOID*>(&pOriginalUiMasterUpdate)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(VA_UI_MASTER_UPDATE));
        LogHud("[HUD] Hooked FUN_00536380 at 0x%08X.\n", VA_UI_MASTER_UPDATE);
    }

    if (MH_CreateHook(reinterpret_cast<void*>(VA_UI_HIT_TEST), reinterpret_cast<void*>(&hkUiHitTest),
        reinterpret_cast<LPVOID*>(&pOriginalUiHitTest)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(VA_UI_HIT_TEST));
        LogHud("[HUD] Hooked FUN_00537240 at 0x%08X.\n", VA_UI_HIT_TEST);
    }

    if (MH_CreateHook(reinterpret_cast<void*>(VA_DECK_BAR_HIT_TEST), reinterpret_cast<void*>(&hkDeckBarHitTest),
        reinterpret_cast<LPVOID*>(&pOriginalDeckBarHitTest)) == MH_OK) {
        MH_EnableHook(reinterpret_cast<void*>(VA_DECK_BAR_HIT_TEST));
        LogHud("[HUD] Hooked FUN_005334a0 at 0x%08X.\n", VA_DECK_BAR_HIT_TEST);
    }

    LogHud("[INIT] StartopiaHUD active (EnableHudScale=%d, HUDScale=%.2f).\n",
        g_config.enableHudScale ? 1 : 0, g_config.hudScale);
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
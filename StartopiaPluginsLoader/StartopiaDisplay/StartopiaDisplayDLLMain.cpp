#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ddraw.h>
#include <Psapi.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include "..\..\Shared\MinHook.h"

#pragma comment(lib, "Psapi.lib")

struct DisplayConfig {
    bool forceWindowed = true;
    int  windowWidth = 1920;
    int  windowHeight = 1080;
    bool stretchIntroVideos = true;
    bool preserveAspect4x3 = false;
    bool enableLog = false;
};

static DisplayConfig g_config;
static char          g_iniPath[MAX_PATH]{};
static char          g_logPath[MAX_PATH]{};
static FILE* g_logFile = nullptr;
static bool          g_pluginInitialized = false;
static HMODULE       g_hSelfModule = nullptr;

static HWND    g_gameHwnd = nullptr;
static HWND    g_ddHwnd = nullptr;
static WNDPROC pOriginalGameWndProc = nullptr;

static DWORD  g_reqWidth = 1920;
static DWORD  g_reqHeight = 1080;
static DWORD  g_bootTick = 0;

static IDirectDraw7* g_pDD7 = nullptr;
static IDirectDrawSurface7* g_pFakePrimary = nullptr;
static IDirectDrawSurface7* g_pFakeBackBuffer = nullptr;
static IDirectDrawSurface7* g_pBinkStagingSurf = nullptr;
static IDirectDrawSurface7* g_binkTargetSurf = nullptr;
static int                  g_binkStagingW = 0;
static int                  g_binkStagingH = 0;
static volatile LONG        g_activeBinkCount = 0;
static int                  g_lastBinkWidth = 640;
static int                  g_lastBinkHeight = 480;
static bool                 g_lockedToStaging = false;

#define BORDERLESS_STYLE (WS_POPUP | WS_CLIPCHILDREN | WS_VISIBLE)

static void LogDisplay(const char* fmt, ...)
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

static void LoadOrCreateDisplayIni()
{
    char baseDir[MAX_PATH]{};
    ResolvePluginDirectory(baseDir, sizeof(baseDir));

    sprintf_s(g_iniPath, "%sStartopiaDisplay.ini", baseDir);
    sprintf_s(g_logPath, "%sStartopiaDisplay.log", baseDir);

    DWORD attrs = GetFileAttributesA(g_iniPath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        FILE* f = nullptr;
        if (fopen_s(&f, g_iniPath, "w") == 0 && f != nullptr) {
            fprintf(f,
                "; Startopia Borderless & Media Display Plugin Configuration\n"
                "[Display]\n"
                "ForceWindowed=true\n"
                "WindowWidth=1920\n"
                "WindowHeight=1080\n"
                "StretchIntroVideos=true\n"
                "AspectMode=stretch\n"
                "EnableLog=false\n");
            fclose(f);
        }
    }

    char buf[64]{};
    GetPrivateProfileStringA("Display", "ForceWindowed", "true", buf, sizeof(buf), g_iniPath);
    g_config.forceWindowed = ParseIniBool(buf, true);

    GetPrivateProfileStringA("Display", "StretchIntroVideos", "true", buf, sizeof(buf), g_iniPath);
    g_config.stretchIntroVideos = ParseIniBool(buf, true);

    GetPrivateProfileStringA("Display", "AspectMode", "stretch", buf, sizeof(buf), g_iniPath);
    g_config.preserveAspect4x3 = (_stricmp(buf, "4:3") == 0 || _stricmp(buf, "4x3") == 0);

    GetPrivateProfileStringA("Display", "EnableLog", "false", buf, sizeof(buf), g_iniPath);
    g_config.enableLog = ParseIniBool(buf, false);

    g_config.windowWidth = GetPrivateProfileIntA("Display", "WindowWidth", 1920, g_iniPath);
    g_config.windowHeight = GetPrivateProfileIntA("Display", "WindowHeight", 1080, g_iniPath);
    if (g_config.windowWidth < 640)  g_config.windowWidth = 640;
    if (g_config.windowHeight < 480) g_config.windowHeight = 480;

    g_reqWidth = static_cast<DWORD>(g_config.windowWidth);
    g_reqHeight = static_cast<DWORD>(g_config.windowHeight);
}

static RECT ComputeScaledTargetRect(int targetW, int targetH)
{
    if (g_config.preserveAspect4x3 && targetW > 0 && targetH > 0) {
        int scaledW = (targetH * 4) / 3;
        if (scaledW < targetW) {
            int offsetX = (targetW - scaledW) / 2;
            return { offsetX, 0, offsetX + scaledW, targetH };
        }
    }
    return { 0, 0, targetW, targetH };
}

// ==============================================================================
// Bink Video Tracking (_BinkOpen@8 / _BinkClose@4 in binkw32.dll)
// ==============================================================================
#pragma pack(push, 1)
struct BinkHandleHeader {
    uint32_t width;
    uint32_t height;
};
#pragma pack(pop)

typedef void* (__stdcall* tBinkOpen)(const char* fileName, uint32_t flags);
typedef void(__stdcall* tBinkClose)(void* binkHandle);

static tBinkOpen  pOriginalBinkOpen = nullptr;
static tBinkClose pOriginalBinkClose = nullptr;

void* __stdcall hkBinkOpen(const char* fileName, uint32_t flags)
{
    void* hBink = pOriginalBinkOpen(fileName, flags);
    if (hBink != nullptr) {
        InterlockedIncrement(&g_activeBinkCount);
        auto* hdr = reinterpret_cast<const BinkHandleHeader*>(hBink);
        if (!IsBadReadPtr(hdr, sizeof(BinkHandleHeader)) && hdr->width >= 320 && hdr->height >= 200) {
            g_lastBinkWidth = static_cast<int>(hdr->width);
            g_lastBinkHeight = static_cast<int>(hdr->height);
        }
        LogDisplay("[BINK] Opened '%s' (%dx%d, active=%ld)\n",
            fileName ? fileName : "null", g_lastBinkWidth, g_lastBinkHeight, g_activeBinkCount);
    }
    return hBink;
}

void __stdcall hkBinkClose(void* binkHandle)
{
    if (binkHandle != nullptr) {
        LONG count = InterlockedDecrement(&g_activeBinkCount);
        if (count < 0) {
            InterlockedExchange(&g_activeBinkCount, 0);
        }
        LogDisplay("[BINK] Closed handle 0x%p (active=%ld)\n", binkHandle, g_activeBinkCount);
    }
    pOriginalBinkClose(binkHandle);
}

// ==============================================================================
// Window Style & WndProc Subclassing (Borderless Frame + Cursor Suppression)
// ==============================================================================
typedef LONG(WINAPI* tSetWindowLongA)(HWND hWnd, int nIndex, LONG dwNewLong);
static tSetWindowLongA pOriginalSetWindowLongA = nullptr;

static bool IsGameWindow(HWND hWnd)
{
    if (!hWnd) return false;
    char cls[64]{};
    if (GetClassNameA(hWnd, cls, sizeof(cls)) <= 0) return false;
    return _stricmp(cls, "Startopia") == 0;
}

LONG WINAPI hkSetWindowLongA(HWND hWnd, int nIndex, LONG dwNewLong)
{
    if (g_config.forceWindowed && nIndex == GWL_STYLE && hWnd != nullptr) {
        if (g_gameHwnd == nullptr && IsGameWindow(hWnd)) {
            g_gameHwnd = hWnd;
        }
        if (hWnd == g_gameHwnd) {
            dwNewLong = static_cast<LONG>(BORDERLESS_STYLE);
        }
    }
    return pOriginalSetWindowLongA(hWnd, nIndex, dwNewLong);
}

LRESULT CALLBACK BorderlessGameWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (g_config.forceWindowed) {
        if (uMsg == WM_ERASEBKGND) {
            return 1;
        }
        if (uMsg == WM_STYLECHANGING && wParam == GWL_STYLE) {
            auto* ss = reinterpret_cast<STYLESTRUCT*>(lParam);
            if (ss) {
                ss->styleNew = static_cast<DWORD>(BORDERLESS_STYLE);
            }
            return 0;
        }
        if (uMsg == WM_WINDOWPOSCHANGING && g_gameHwnd != nullptr && g_reqWidth > 0 && g_reqHeight > 0 &&
            !IsIconic(hwnd)) {
            auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
            if (wp != nullptr && (wp->flags & SWP_HIDEWINDOW) == 0) {
                int posX = (GetSystemMetrics(SM_CXSCREEN) - static_cast<int>(g_reqWidth)) / 2;
                int posY = (GetSystemMetrics(SM_CYSCREEN) - static_cast<int>(g_reqHeight)) / 2;
                if (posX < 0) posX = 0;
                if (posY < 0) posY = 0;
                wp->x = posX;
                wp->y = posY;
                wp->cx = static_cast<int>(g_reqWidth);
                wp->cy = static_cast<int>(g_reqHeight);
                wp->flags &= ~(SWP_NOSIZE | SWP_NOMOVE);
            }
        }
        if (uMsg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT) {
            SetCursor(nullptr);
            return TRUE;
        }
        if (uMsg == WM_CLOSE) {
            PostQuitMessage(0);
            ExitProcess(0);
        }
    }
    return CallWindowProcA(pOriginalGameWndProc, hwnd, uMsg, wParam, lParam);
}

// ==============================================================================
// DirectDraw7 Windowed Mode + Bink Lock/Unlock Staging + Upscaled Title Cards
// ==============================================================================
typedef HRESULT(WINAPI* tDirectDrawCreateEx)(GUID* lpGuid, LPVOID* lplpDD, REFIID iid, IUnknown* pUnkOuter);
static tDirectDrawCreateEx pOriginalDirectDrawCreateEx = nullptr;

typedef HRESULT(STDMETHODCALLTYPE* tDD7_CreateSurface)(IDirectDraw7* pDD, LPDDSURFACEDESC2 lpDesc, LPDIRECTDRAWSURFACE7* lplpSurf, IUnknown* pUnk);
typedef HRESULT(STDMETHODCALLTYPE* tDD7_GetDisplayMode)(IDirectDraw7* pDD, LPDDSURFACEDESC2 lpDesc);
typedef HRESULT(STDMETHODCALLTYPE* tDD7_SetCooperativeLevel)(IDirectDraw7* pDD, HWND hWnd, DWORD dwFlags);
typedef HRESULT(STDMETHODCALLTYPE* tDD7_SetDisplayMode)(IDirectDraw7* pDD, DWORD dwWidth, DWORD dwHeight, DWORD dwBPP, DWORD dwRefreshRate, DWORD dwFlags);

typedef HRESULT(STDMETHODCALLTYPE* tDDS7_Blt)(IDirectDrawSurface7* pSurf, LPRECT lpDestRect, LPDIRECTDRAWSURFACE7 lpDDSrcSurface, LPRECT lpSrcRect, DWORD dwFlags, LPDDBLTFX lpDDBltFx);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_BltFast)(IDirectDrawSurface7* pSurf, DWORD dwX, DWORD dwY, LPDIRECTDRAWSURFACE7 lpDDSrcSurface, LPRECT lpSrcRect, DWORD dwTrans);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_Flip)(IDirectDrawSurface7* pSurf, LPDIRECTDRAWSURFACE7 lpTargetOverride, DWORD dwFlags);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_GetAttachedSurface)(IDirectDrawSurface7* pSurf, LPDDSCAPS2 lpCaps, LPDIRECTDRAWSURFACE7* lplpAttached);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_GetDC)(IDirectDrawSurface7* pSurf, HDC* lphDC);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_Lock)(IDirectDrawSurface7* pSurf, LPRECT lpDestRect, LPDDSURFACEDESC2 lpDDSurfaceDesc, DWORD dwFlags, HANDLE hEvent);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_ReleaseDC)(IDirectDrawSurface7* pSurf, HDC hDC);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_Restore)(IDirectDrawSurface7* pSurf);
typedef HRESULT(STDMETHODCALLTYPE* tDDS7_Unlock)(IDirectDrawSurface7* pSurf, LPRECT lpRect);

static tDD7_CreateSurface       pOriginalDD7CreateSurface = nullptr;
static tDD7_GetDisplayMode      pOriginalDD7GetDisplayMode = nullptr;
static tDD7_SetCooperativeLevel pOriginalDD7SetCooperativeLevel = nullptr;
static tDD7_SetDisplayMode      pOriginalDD7SetDisplayMode = nullptr;

static tDDS7_Blt                pOriginalDDS7Blt = nullptr;
static tDDS7_BltFast            pOriginalDDS7BltFast = nullptr;
static tDDS7_Flip               pOriginalDDS7Flip = nullptr;
static tDDS7_GetAttachedSurface pOriginalDDS7GetAttachedSurface = nullptr;
static tDDS7_GetDC              pOriginalDDS7GetDC = nullptr;
static tDDS7_Lock               pOriginalDDS7Lock = nullptr;
static tDDS7_ReleaseDC          pOriginalDDS7ReleaseDC = nullptr;
static tDDS7_Restore            pOriginalDDS7Restore = nullptr;
static tDDS7_Unlock             pOriginalDDS7Unlock = nullptr;

static bool g_dd7VtableHooked = false;
static bool g_dds7VtableHooked = false;

// ==============================================================================
// Per-Build Windowed / "Retail" Flags
// ==============================================================================
// Every shipped build creates its window with the same rule:
//   windowed = (requestedBpp == -1) && (retailByte == 0)
// The retail byte sits in .data and is 1 in a stock exe. The windowed dword is
// BSS/0 and gets 1 (windowed) or 0 (fullscreen) from the window-creation code.
// The old single byte pattern matched no shipped exe, so the addresses are now
// listed per build and checked against the exe's code signature.
struct DisplayBuildProfile {
    const char* label;
    DWORD       timestamp;
    uintptr_t   retailFlagVA;     // byte, initialised to 1 in .data
    uintptr_t   windowedFlagVA;   // dword, 1 = windowed, 0 = fullscreen
    uintptr_t   signatureVA;      // code that reads/writes both flags
    const BYTE* signature;
    size_t      signatureLen;
};

static const BYTE kDisplaySig_1_00[] = {
    0x85, 0xC0, 0x7D, 0x13, 0xA0, 0x18, 0xEA, 0x77, 0x00,
    0xC7, 0x05, 0x2C, 0x20, 0xA0, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x84, 0xC0, 0x74
};
static const BYTE kDisplaySig_1_01[] = {
    0x85, 0xC0, 0x7D, 0x13, 0xA0, 0x48, 0xAD, 0x78, 0x00,
    0xC7, 0x05, 0x3C, 0xF4, 0xA0, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x84, 0xC0, 0x74
};
static const BYTE kDisplaySig_1_01_1_b3[] = {
    0x83, 0x7D, 0x08, 0xFF, 0xC7, 0x05, 0xA8, 0x1A, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x75, 0x10, 0x80, 0x3D, 0x6C, 0x48, 0x81, 0x00, 0x00, 0x75, 0x07, 0xB8
};
static const BYTE kDisplaySig_1_01_1_b3_debug[] = {
    0x83, 0x7D, 0x08, 0xFF, 0xC7, 0x05, 0xDC, 0xEF, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x75, 0x10, 0x80, 0x3D, 0x88, 0x18, 0x82, 0x00, 0x00, 0x75, 0x07, 0xB8
};
static const BYTE kDisplaySig_1_02[] = {
    0x83, 0x7D, 0x08, 0xFF, 0x74, 0x0C, 0xC7, 0x05, 0x34, 0x12, 0xAD, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xEB, 0x21, 0x0F, 0xB6, 0x05, 0xE0, 0x6F, 0x90, 0x00, 0x85, 0xC0, 0x74, 0x0C,
    0xC7, 0x05, 0x34, 0x12, 0xAD, 0x00, 0x00, 0x00, 0x00, 0x00, 0xEB
};

static const DisplayBuildProfile kDisplayBuildProfiles[] = {
    { "1.00",             0x3B1043EA, 0x0077EA18, 0x00A0202C, 0x004AA96C, kDisplaySig_1_00,            sizeof(kDisplaySig_1_00) },
    { "1.01",             0x3B727110, 0x0078AD48, 0x00A0F43C, 0x004AC600, kDisplaySig_1_01,            sizeof(kDisplaySig_1_01) },
    { "1.01.1-b3",        0x60985B0A, 0x0081486C, 0x00841AB0, 0x004586A1, kDisplaySig_1_01_1_b3,       sizeof(kDisplaySig_1_01_1_b3) },
    { "1.01.1-b3_debug",  0x625AC486, 0x00821888, 0x0084EFE4, 0x0045A3F1, kDisplaySig_1_01_1_b3_debug, sizeof(kDisplaySig_1_01_1_b3_debug) },
    { "1.02",             0x4129209B, 0x00906FE0, 0x00AD1234, 0x005D621F, kDisplaySig_1_02,            sizeof(kDisplaySig_1_02) },
};

static bool ModuleBytesMatch(HMODULE hMod, uintptr_t va, const BYTE* sig, size_t len)
{
    MODULEINFO modInfo{};
    if (!hMod || !GetModuleInformation(GetCurrentProcess(), hMod, &modInfo, sizeof(modInfo)))
        return false;
    uintptr_t base = reinterpret_cast<uintptr_t>(modInfo.lpBaseOfDll);
    uintptr_t end = base + modInfo.SizeOfImage;
    if (va < base || va > end || len > static_cast<size_t>(end - va))
        return false;
    __try {
        return memcmp(reinterpret_cast<const void*>(va), sig, len) == 0;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static DWORD ReadModuleTimeStamp(HMODULE hMod)
{
    DWORD timeStamp = 0;
    __try {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hMod);
        if (dos->e_magic == IMAGE_DOS_SIGNATURE) {
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
                reinterpret_cast<const BYTE*>(hMod) + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE)
                timeStamp = nt->FileHeader.TimeDateStamp;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        timeStamp = 0;
    }
    return timeStamp;
}

// Exact TimeDateStamp match first; a code-signature fallback covers repacked
// exes whose PE timestamp was changed but the code is still one of the five.
static const DisplayBuildProfile* DetectDisplayBuild(HMODULE hExe, DWORD& outTimeStamp)
{
    outTimeStamp = ReadModuleTimeStamp(hExe);
    for (const DisplayBuildProfile& profile : kDisplayBuildProfiles) {
        if (profile.timestamp == outTimeStamp &&
            ModuleBytesMatch(hExe, profile.signatureVA, profile.signature, profile.signatureLen)) {
            return &profile;
        }
    }
    for (const DisplayBuildProfile& profile : kDisplayBuildProfiles) {
        if (ModuleBytesMatch(hExe, profile.signatureVA, profile.signature, profile.signatureLen)) {
            return &profile;
        }
    }
    return nullptr;
}

static BYTE* FindPatternInModule(HMODULE hMod, const BYTE* pattern, const char* mask)
{
    MODULEINFO modInfo{};
    if (!GetModuleInformation(GetCurrentProcess(), hMod, &modInfo, sizeof(modInfo)))
        return nullptr;

    BYTE* base = static_cast<BYTE*>(modInfo.lpBaseOfDll);
    size_t size = modInfo.SizeOfImage;
    size_t patLen = strlen(mask);

    for (size_t i = 0; i + patLen < size; i++) {
        bool match = true;
        for (size_t j = 0; j < patLen; j++) {
            if (mask[j] == 'x' && base[i + j] != pattern[j]) {
                match = false;
                break;
            }
        }
        if (match) return base + i;
    }
    return nullptr;
}

static bool HookModuleIAT(HMODULE hMod, const char* targetDll, const char* funcName, void* detour, void** originalOut)
{
    if (!hMod) return false;
    BYTE* base = reinterpret_cast<BYTE*>(hMod);
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;

    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    DWORD importRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!importRva) return false;

    auto* impDesc = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + importRva);
    for (; impDesc->Name; impDesc++) {
        const char* dllName = reinterpret_cast<const char*>(base + impDesc->Name);
        if (_stricmp(dllName, targetDll) != 0) continue;

        auto* origThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + impDesc->OriginalFirstThunk);
        auto* iatThunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + impDesc->FirstThunk);

        for (; origThunk->u1.AddressOfData; origThunk++, iatThunk++) {
            if (IMAGE_SNAP_BY_ORDINAL(origThunk->u1.Ordinal)) continue;
            auto* impByName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (strcmp(reinterpret_cast<const char*>(impByName->Name), funcName) == 0) {
                DWORD oldProtect;
                VirtualProtect(&iatThunk->u1.Function, sizeof(ULONG_PTR), PAGE_READWRITE, &oldProtect);
                if (originalOut) *originalOut = reinterpret_cast<void*>(iatThunk->u1.Function);
                iatThunk->u1.Function = reinterpret_cast<ULONG_PTR>(detour);
                VirtualProtect(&iatThunk->u1.Function, sizeof(ULONG_PTR), oldProtect, &oldProtect);
                return true;
            }
        }
    }
    return false;
}

static bool EnsureBinkStagingSurface(int width, int height)
{
    if (!g_pDD7 || !pOriginalDD7CreateSurface || width <= 0 || height <= 0) return false;
    if (g_pBinkStagingSurf != nullptr && g_binkStagingW == width && g_binkStagingH == height) {
        return true;
    }

    if (g_pBinkStagingSurf != nullptr) {
        g_pBinkStagingSurf->Release();
        g_pBinkStagingSurf = nullptr;
    }

    DDSURFACEDESC2 desc{};
    desc.dwSize = sizeof(DDSURFACEDESC2);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = static_cast<DWORD>(width);
    desc.dwHeight = static_cast<DWORD>(height);
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;

    HRESULT hr = pOriginalDD7CreateSurface(g_pDD7, &desc, &g_pBinkStagingSurf, nullptr);
    if (SUCCEEDED(hr) && g_pBinkStagingSurf != nullptr) {
        g_binkStagingW = width;
        g_binkStagingH = height;
        return true;
    }
    return false;
}

static RECT NormalizeDestRectForBackBuffer(const RECT& rawRect)
{
    RECT out = rawRect;
    HWND targetHwnd = g_ddHwnd ? g_ddHwnd : g_gameHwnd;
    if (targetHwnd && IsWindow(targetHwnd)) {
        POINT ptTopLeft = { 0, 0 };
        ClientToScreen(targetHwnd, &ptTopLeft);
        if ((ptTopLeft.x > 0 || ptTopLeft.y > 0) &&
            out.left >= ptTopLeft.x && out.top >= ptTopLeft.y &&
            (out.right > static_cast<LONG>(g_reqWidth) || out.bottom > static_cast<LONG>(g_reqHeight))) {
            out.left -= ptTopLeft.x;
            out.top -= ptTopLeft.y;
            out.right -= ptTopLeft.x;
            out.bottom -= ptTopLeft.y;
        }
    }
    return out;
}

static void PresentBackBufferToWindow()
{
    HWND targetHwnd = g_ddHwnd ? g_ddHwnd : (g_gameHwnd ? g_gameHwnd : FindWindowA("Startopia", nullptr));
    if (targetHwnd && IsWindow(targetHwnd) && g_pFakePrimary && g_pFakeBackBuffer) {
        RECT rcClient{};
        GetClientRect(targetHwnd, &rcClient);
        POINT ptTopLeft = { rcClient.left, rcClient.top };
        POINT ptBotRight = { rcClient.right, rcClient.bottom };
        ClientToScreen(targetHwnd, &ptTopLeft);
        ClientToScreen(targetHwnd, &ptBotRight);
        RECT rcDest = { ptTopLeft.x, ptTopLeft.y, ptBotRight.x, ptBotRight.y };

        if (rcDest.right > rcDest.left && rcDest.bottom > rcDest.top) {
            pOriginalDDS7Blt(g_pFakePrimary, &rcDest, g_pFakeBackBuffer, nullptr, DDBLT_WAIT, nullptr);
        }
    }
}

HRESULT STDMETHODCALLTYPE hkDDS7_Blt(
    IDirectDrawSurface7* pSurf, LPRECT lpDestRect, LPDIRECTDRAWSURFACE7 lpDDSrcSurface,
    LPRECT lpSrcRect, DWORD dwFlags, LPDDBLTFX lpDDBltFx)
{
    if (g_config.forceWindowed && (pSurf == g_pFakePrimary || pSurf == g_pFakeBackBuffer) &&
        g_pFakeBackBuffer != nullptr && lpDDSrcSurface != g_pFakeBackBuffer &&
        lpDDSrcSurface != g_pBinkStagingSurf)
    {
        IDirectDrawSurface7* targetSurf = g_pFakeBackBuffer;

        if (lpDestRect != nullptr) {
            RECT localDest = (pSurf == g_pFakePrimary) ? NormalizeDestRectForBackBuffer(*lpDestRect) : *lpDestRect;
            RECT localSrc{};
            LPRECT pEffectiveSrc = lpSrcRect;
            if (lpSrcRect != nullptr) {
                localSrc = *lpSrcRect;
                pEffectiveSrc = &localSrc;
            }

            int dstW = localDest.right - localDest.left;
            int dstH = localDest.bottom - localDest.top;

            // Expand upscaled (>640x480) apology.tga / apology2.tga cards when blitted to g_pFakeBackBuffer or g_pFakePrimary,
            // while leaving 640x480 loading_screen.tga unstretched!
            if (lpDDSrcSurface != nullptr && (g_reqWidth > 640 || g_reqHeight > 480) &&
                ((dstW == 640 && dstH == 480) || (dstW == static_cast<int>(g_reqWidth) && dstH == static_cast<int>(g_reqHeight))))
            {
                DDSURFACEDESC2 srcDesc{};
                srcDesc.dwSize = sizeof(DDSURFACEDESC2);
                if (SUCCEEDED(lpDDSrcSurface->GetSurfaceDesc(&srcDesc))) {
                    if (srcDesc.dwWidth > 640 || srcDesc.dwHeight > 480) {
                        if (pEffectiveSrc != nullptr) {
                            localSrc = { 0, 0, static_cast<LONG>(srcDesc.dwWidth), static_cast<LONG>(srcDesc.dwHeight) };
                        }
                        localDest = ComputeScaledTargetRect(static_cast<int>(g_reqWidth), static_cast<int>(g_reqHeight));
                    }
                }
            }

            return pOriginalDDS7Blt(targetSurf, &localDest, lpDDSrcSurface, pEffectiveSrc, dwFlags, lpDDBltFx);
        }

        if (pSurf == g_pFakePrimary) {
            return pOriginalDDS7Blt(targetSurf, nullptr, lpDDSrcSurface, lpSrcRect, dwFlags, lpDDBltFx);
        }
    }
    return pOriginalDDS7Blt(pSurf, lpDestRect, lpDDSrcSurface, lpSrcRect, dwFlags, lpDDBltFx);
}

HRESULT STDMETHODCALLTYPE hkDDS7_BltFast(
    IDirectDrawSurface7* pSurf, DWORD dwX, DWORD dwY, LPDIRECTDRAWSURFACE7 lpDDSrcSurface,
    LPRECT lpSrcRect, DWORD dwTrans)
{
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr) {
        return pOriginalDDS7BltFast(g_pFakeBackBuffer, dwX, dwY, lpDDSrcSurface, lpSrcRect, dwTrans);
    }
    return pOriginalDDS7BltFast(pSurf, dwX, dwY, lpDDSrcSurface, lpSrcRect, dwTrans);
}

HRESULT STDMETHODCALLTYPE hkDDS7_Lock(
    IDirectDrawSurface7* pSurf, LPRECT lpDestRect, LPDDSURFACEDESC2 lpDDSurfaceDesc, DWORD dwFlags, HANDLE hEvent)
{
    if (g_config.forceWindowed && pSurf != nullptr && pSurf != g_pBinkStagingSurf && g_pFakeBackBuffer != nullptr) {
        bool isFake = (pSurf == g_pFakePrimary || pSurf == g_pFakeBackBuffer);
        // Startopia copies Bink frames into a locked off-screen surface (the
        // game's own render target). Lock a Bink-sized staging surface instead
        // so the copy fills it edge to edge, then stretch it back on Unlock.
        if (g_config.stretchIntroVideos && g_activeBinkCount > 0 &&
            lpDestRect == nullptr && (dwFlags == 0x801 || dwFlags == (DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT)) &&
            (g_reqWidth > 640 || g_reqHeight > 480))
        {
            int bw = g_lastBinkWidth > 0 ? g_lastBinkWidth : 640;
            int bh = g_lastBinkHeight > 0 ? g_lastBinkHeight : 480;
            if (EnsureBinkStagingSurface(bw, bh)) {
                HRESULT hr = pOriginalDDS7Lock(g_pBinkStagingSurf, nullptr, lpDDSurfaceDesc, dwFlags, hEvent);
                if (SUCCEEDED(hr)) {
                    g_binkTargetSurf = isFake ? g_pFakeBackBuffer : pSurf;
                    g_lockedToStaging = true;
                    return hr;
                }
            }
        }

        if (isFake) {
            if (pSurf == g_pFakePrimary && lpDestRect != nullptr) {
                RECT localDest = NormalizeDestRectForBackBuffer(*lpDestRect);
                return pOriginalDDS7Lock(g_pFakeBackBuffer, &localDest, lpDDSurfaceDesc, dwFlags, hEvent);
            }
            return pOriginalDDS7Lock(g_pFakeBackBuffer, lpDestRect, lpDDSurfaceDesc, dwFlags, hEvent);
        }
    }
    return pOriginalDDS7Lock(pSurf, lpDestRect, lpDDSurfaceDesc, dwFlags, hEvent);
}

HRESULT STDMETHODCALLTYPE hkDDS7_Unlock(IDirectDrawSurface7* pSurf, LPRECT lpRect)
{
    if (g_config.forceWindowed && g_lockedToStaging && g_pBinkStagingSurf != nullptr) {
        g_lockedToStaging = false;
        HRESULT hr = pOriginalDDS7Unlock(g_pBinkStagingSurf, nullptr);

        IDirectDrawSurface7* target = g_binkTargetSurf ? g_binkTargetSurf : g_pFakeBackBuffer;
        g_binkTargetSurf = nullptr;
        if (target != nullptr) {
            RECT fullDst = ComputeScaledTargetRect(static_cast<int>(g_reqWidth), static_cast<int>(g_reqHeight));
            DDSURFACEDESC2 td{};
            td.dwSize = sizeof(DDSURFACEDESC2);
            if (SUCCEEDED(target->GetSurfaceDesc(&td)) && td.dwWidth > 0 && td.dwHeight > 0) {
                fullDst = ComputeScaledTargetRect(static_cast<int>(td.dwWidth), static_cast<int>(td.dwHeight));
            }
            pOriginalDDS7Blt(target, &fullDst, g_pBinkStagingSurf, nullptr, DDBLT_WAIT, nullptr);
        }
        return hr;
    }
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr) {
        return pOriginalDDS7Unlock(g_pFakeBackBuffer, nullptr);
    }
    return pOriginalDDS7Unlock(pSurf, lpRect);
}

HRESULT STDMETHODCALLTYPE hkDDS7_GetDC(IDirectDrawSurface7* pSurf, HDC* lphDC)
{
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr) {
        return pOriginalDDS7GetDC(g_pFakeBackBuffer, lphDC);
    }
    return pOriginalDDS7GetDC(pSurf, lphDC);
}

HRESULT STDMETHODCALLTYPE hkDDS7_ReleaseDC(IDirectDrawSurface7* pSurf, HDC hDC)
{
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr) {
        return pOriginalDDS7ReleaseDC(g_pFakeBackBuffer, hDC);
    }
    return pOriginalDDS7ReleaseDC(pSurf, hDC);
}

HRESULT STDMETHODCALLTYPE hkDDS7_Flip(IDirectDrawSurface7* pSurf, LPDIRECTDRAWSURFACE7 lpTargetOverride, DWORD dwFlags)
{
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr) {
        if (g_pDD7 && (dwFlags & DDFLIP_NOVSYNC) == 0) {
            g_pDD7->WaitForVerticalBlank(DDWAITVB_BLOCKBEGIN, nullptr);
        }
        PresentBackBufferToWindow();
        return DD_OK;
    }
    return pOriginalDDS7Flip(pSurf, lpTargetOverride, dwFlags);
}

HRESULT STDMETHODCALLTYPE hkDDS7_GetAttachedSurface(
    IDirectDrawSurface7* pSurf, LPDDSCAPS2 lpCaps, LPDIRECTDRAWSURFACE7* lplpAttached)
{
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr && lplpAttached != nullptr) {
        if (lpCaps && (lpCaps->dwCaps & DDSCAPS_BACKBUFFER)) {
            g_pFakeBackBuffer->AddRef();
            *lplpAttached = g_pFakeBackBuffer;
            return DD_OK;
        }
    }
    return pOriginalDDS7GetAttachedSurface(pSurf, lpCaps, lplpAttached);
}

HRESULT STDMETHODCALLTYPE hkDDS7_Restore(IDirectDrawSurface7* pSurf)
{
    HRESULT hr = pOriginalDDS7Restore(pSurf);
    if (g_config.forceWindowed && pSurf == g_pFakePrimary && g_pFakeBackBuffer != nullptr) {
        pOriginalDDS7Restore(g_pFakeBackBuffer);
    }
    if (g_pBinkStagingSurf != nullptr) {
        pOriginalDDS7Restore(g_pBinkStagingSurf);
    }
    return hr;
}

static void CreateOrResizeFakeBackBuffer(IDirectDraw7* pDD, DWORD width, DWORD height)
{
    if (!pDD || !pOriginalDD7CreateSurface) return;

    if (g_pFakeBackBuffer) {
        g_pFakeBackBuffer->Release();
        g_pFakeBackBuffer = nullptr;
    }

    DDSURFACEDESC2 bbDesc{};
    bbDesc.dwSize = sizeof(DDSURFACEDESC2);
    bbDesc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    bbDesc.dwWidth = (width > 0) ? width : 1920;
    bbDesc.dwHeight = (height > 0) ? height : 1080;
    bbDesc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;

    HRESULT bbHr = pOriginalDD7CreateSurface(pDD, &bbDesc, &g_pFakeBackBuffer, nullptr);
    if (FAILED(bbHr)) {
        bbDesc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
        bbHr = pOriginalDD7CreateSurface(pDD, &bbDesc, &g_pFakeBackBuffer, nullptr);
    }
    LogDisplay("[DX7-HOOK] Offscreen 3D BackBuffer (%ux%u, hr=0x%08X)\n",
        bbDesc.dwWidth, bbDesc.dwHeight, bbHr);
}

HRESULT STDMETHODCALLTYPE hkDD7_CreateSurface(
    IDirectDraw7* pDD, LPDDSURFACEDESC2 lpDesc, LPDIRECTDRAWSURFACE7* lplpSurf, IUnknown* pUnk)
{
    if (g_config.forceWindowed && lpDesc && (lpDesc->ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE)) {
        DDSURFACEDESC2 primDesc = *lpDesc;
        bool wantedBackBuffer = (primDesc.ddsCaps.dwCaps & (DDSCAPS_FLIP | DDSCAPS_COMPLEX)) != 0 ||
            ((primDesc.dwFlags & DDSD_BACKBUFFERCOUNT) && primDesc.dwBackBufferCount > 0);

        primDesc.dwFlags &= ~DDSD_BACKBUFFERCOUNT;
        primDesc.dwBackBufferCount = 0;
        primDesc.ddsCaps.dwCaps &= ~(DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE);

        HRESULT hr = pOriginalDD7CreateSurface(pDD, &primDesc, lplpSurf, pUnk);
        if (FAILED(hr) || !lplpSurf || !*lplpSurf) {
            LogDisplay("[DX7-HOOK] Windowed Primary CreateSurface failed: 0x%08X\n", hr);
            return hr;
        }

        g_pFakePrimary = *lplpSurf;

        HWND targetHwnd = g_ddHwnd ? g_ddHwnd : (g_gameHwnd ? g_gameHwnd : FindWindowA("Startopia", nullptr));
        if (targetHwnd) {
            LPDIRECTDRAWCLIPPER pClipper = nullptr;
            if (SUCCEEDED(pDD->CreateClipper(0, &pClipper, nullptr)) && pClipper) {
                pClipper->SetHWnd(0, targetHwnd);
                g_pFakePrimary->SetClipper(pClipper);
                pClipper->Release();
            }
        }

        if (wantedBackBuffer || g_pFakeBackBuffer == nullptr) {
            CreateOrResizeFakeBackBuffer(pDD, g_reqWidth, g_reqHeight);
        }

        if (!g_dds7VtableHooked && g_pFakePrimary) {
            void** surfVtable = *reinterpret_cast<void***>(g_pFakePrimary);
            if (surfVtable && surfVtable[5] && surfVtable[7] && surfVtable[11] && surfVtable[12] &&
                surfVtable[17] && surfVtable[25] && surfVtable[26] && surfVtable[27] && surfVtable[32]) {
                if (MH_CreateHook(surfVtable[5], reinterpret_cast<void*>(&hkDDS7_Blt), reinterpret_cast<LPVOID*>(&pOriginalDDS7Blt)) == MH_OK &&
                    MH_CreateHook(surfVtable[7], reinterpret_cast<void*>(&hkDDS7_BltFast), reinterpret_cast<LPVOID*>(&pOriginalDDS7BltFast)) == MH_OK &&
                    MH_CreateHook(surfVtable[11], reinterpret_cast<void*>(&hkDDS7_Flip), reinterpret_cast<LPVOID*>(&pOriginalDDS7Flip)) == MH_OK &&
                    MH_CreateHook(surfVtable[12], reinterpret_cast<void*>(&hkDDS7_GetAttachedSurface), reinterpret_cast<LPVOID*>(&pOriginalDDS7GetAttachedSurface)) == MH_OK &&
                    MH_CreateHook(surfVtable[17], reinterpret_cast<void*>(&hkDDS7_GetDC), reinterpret_cast<LPVOID*>(&pOriginalDDS7GetDC)) == MH_OK &&
                    MH_CreateHook(surfVtable[25], reinterpret_cast<void*>(&hkDDS7_Lock), reinterpret_cast<LPVOID*>(&pOriginalDDS7Lock)) == MH_OK &&
                    MH_CreateHook(surfVtable[26], reinterpret_cast<void*>(&hkDDS7_ReleaseDC), reinterpret_cast<LPVOID*>(&pOriginalDDS7ReleaseDC)) == MH_OK &&
                    MH_CreateHook(surfVtable[27], reinterpret_cast<void*>(&hkDDS7_Restore), reinterpret_cast<LPVOID*>(&pOriginalDDS7Restore)) == MH_OK &&
                    MH_CreateHook(surfVtable[32], reinterpret_cast<void*>(&hkDDS7_Unlock), reinterpret_cast<LPVOID*>(&pOriginalDDS7Unlock)) == MH_OK) {
                    MH_EnableHook(surfVtable[5]);
                    MH_EnableHook(surfVtable[7]);
                    MH_EnableHook(surfVtable[11]);
                    MH_EnableHook(surfVtable[12]);
                    MH_EnableHook(surfVtable[17]);
                    MH_EnableHook(surfVtable[25]);
                    MH_EnableHook(surfVtable[26]);
                    MH_EnableHook(surfVtable[27]);
                    MH_EnableHook(surfVtable[32]);
                    g_dds7VtableHooked = true;
                }
            }
        }
        return DD_OK;
    }

    return pOriginalDD7CreateSurface(pDD, lpDesc, lplpSurf, pUnk);
}

HRESULT STDMETHODCALLTYPE hkDD7_GetDisplayMode(IDirectDraw7* pDD, LPDDSURFACEDESC2 lpDesc)
{
    HRESULT hr = pOriginalDD7GetDisplayMode(pDD, lpDesc);
    if (g_config.forceWindowed && SUCCEEDED(hr) && lpDesc) {
        lpDesc->dwFlags |= DDSD_PIXELFORMAT;
        lpDesc->ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
        lpDesc->ddpfPixelFormat.dwFlags = DDPF_RGB;
        lpDesc->ddpfPixelFormat.dwRGBBitCount = 16;
        lpDesc->ddpfPixelFormat.dwRBitMask = 0x0000F800;
        lpDesc->ddpfPixelFormat.dwGBitMask = 0x000007E0;
        lpDesc->ddpfPixelFormat.dwBBitMask = 0x0000001F;
        lpDesc->ddpfPixelFormat.dwRGBAlphaBitMask = 0x00000000;
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkDD7_SetCooperativeLevel(IDirectDraw7* pDD, HWND hWnd, DWORD dwFlags)
{
    if (hWnd != nullptr && IsWindow(hWnd)) {
        g_ddHwnd = hWnd;
    }

    if (g_config.forceWindowed) {
        dwFlags &= ~(DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE | DDSCL_ALLOWREBOOT);
        dwFlags |= DDSCL_NORMAL;

        if (hWnd != nullptr && IsWindow(hWnd)) {
            if (g_gameHwnd == nullptr) {
                g_gameHwnd = hWnd;
            }
            if (pOriginalGameWndProc == nullptr) {
                pOriginalGameWndProc = reinterpret_cast<WNDPROC>(
                    SetWindowLongA(g_gameHwnd, GWL_WNDPROC, reinterpret_cast<LONG>(BorderlessGameWndProc)));
            }

            int clientW = g_config.windowWidth;
            int clientH = g_config.windowHeight;

            DWORD newStyle = BORDERLESS_STYLE;
            if (pOriginalSetWindowLongA) {
                pOriginalSetWindowLongA(hWnd, GWL_STYLE, static_cast<LONG>(newStyle));
            }
            else {
                SetWindowLongA(hWnd, GWL_STYLE, static_cast<LONG>(newStyle));
            }

            int posX = (GetSystemMetrics(SM_CXSCREEN) - clientW) / 2;
            int posY = (GetSystemMetrics(SM_CYSCREEN) - clientH) / 2;
            if (posX < 0) posX = 0;
            if (posY < 0) posY = 0;

            SetWindowPos(hWnd, HWND_NOTOPMOST, posX, posY, clientW, clientH, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            ClipCursor(nullptr);
        }
        LogDisplay("[DX7-HOOK] SetCooperativeLevel -> DDSCL_NORMAL (Borderless HWND=0x%p, %dx%d)\n",
            hWnd, g_config.windowWidth, g_config.windowHeight);
    }

    return pOriginalDD7SetCooperativeLevel(pDD, hWnd, dwFlags);
}

HRESULT STDMETHODCALLTYPE hkDD7_SetDisplayMode(
    IDirectDraw7* pDD, DWORD dwWidth, DWORD dwHeight, DWORD dwBPP, DWORD dwRefreshRate, DWORD dwFlags)
{
    if (g_config.forceWindowed) {
        // The window size comes from StartopiaDisplay.ini only. The game also
        // asks for 640x480 at FMV/title screens; ignore that instead of
        // resizing the window and rewriting the ini.
        LogDisplay("[DX7-HOOK] Ignored SetDisplayMode(%ux%ux%u @ %uHz); keeping %ux%u\n",
            dwWidth, dwHeight, dwBPP, dwRefreshRate, g_reqWidth, g_reqHeight);

        HWND targetHwnd = g_ddHwnd ? g_ddHwnd : (g_gameHwnd ? g_gameHwnd : FindWindowA("Startopia", nullptr));
        if (targetHwnd && IsWindow(targetHwnd) && g_reqWidth > 0 && g_reqHeight > 0) {
            DWORD style = BORDERLESS_STYLE;
            if (pOriginalSetWindowLongA) {
                pOriginalSetWindowLongA(targetHwnd, GWL_STYLE, static_cast<LONG>(style));
            }
            int posX = (GetSystemMetrics(SM_CXSCREEN) - static_cast<int>(g_reqWidth)) / 2;
            int posY = (GetSystemMetrics(SM_CYSCREEN) - static_cast<int>(g_reqHeight)) / 2;
            if (posX < 0) posX = 0;
            if (posY < 0) posY = 0;
            SetWindowPos(targetHwnd, nullptr, posX, posY, static_cast<int>(g_reqWidth), static_cast<int>(g_reqHeight),
                SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
            if (pDD && g_pFakeBackBuffer && (g_pFakeBackBuffer != nullptr)) {
                DDSURFACEDESC2 bd{};
                bd.dwSize = sizeof(DDSURFACEDESC2);
                if (SUCCEEDED(g_pFakeBackBuffer->GetSurfaceDesc(&bd)) &&
                    (bd.dwWidth != g_reqWidth || bd.dwHeight != g_reqHeight)) {
                    CreateOrResizeFakeBackBuffer(pDD, g_reqWidth, g_reqHeight);
                }
            }
        }
        return DD_OK;
    }

    return pOriginalDD7SetDisplayMode(pDD, dwWidth, dwHeight, dwBPP, dwRefreshRate, dwFlags);
}

HRESULT WINAPI hkDirectDrawCreateEx(GUID* lpGuid, LPVOID* lplpDD, REFIID iid, IUnknown* pUnkOuter)
{
    HRESULT hr = pOriginalDirectDrawCreateEx(lpGuid, lplpDD, iid, pUnkOuter);
    if (SUCCEEDED(hr) && lplpDD && *lplpDD) {
        g_pDD7 = static_cast<IDirectDraw7*>(*lplpDD);
        if (!g_dd7VtableHooked) {
            void** vtable = *reinterpret_cast<void***>(*lplpDD);
            if (vtable && vtable[6] && vtable[12] && vtable[20] && vtable[21]) {
                if (MH_CreateHook(vtable[6], reinterpret_cast<void*>(&hkDD7_CreateSurface), reinterpret_cast<LPVOID*>(&pOriginalDD7CreateSurface)) == MH_OK &&
                    MH_CreateHook(vtable[12], reinterpret_cast<void*>(&hkDD7_GetDisplayMode), reinterpret_cast<LPVOID*>(&pOriginalDD7GetDisplayMode)) == MH_OK &&
                    MH_CreateHook(vtable[20], reinterpret_cast<void*>(&hkDD7_SetCooperativeLevel), reinterpret_cast<LPVOID*>(&pOriginalDD7SetCooperativeLevel)) == MH_OK &&
                    MH_CreateHook(vtable[21], reinterpret_cast<void*>(&hkDD7_SetDisplayMode), reinterpret_cast<LPVOID*>(&pOriginalDD7SetDisplayMode)) == MH_OK) {
                    MH_EnableHook(vtable[6]);
                    MH_EnableHook(vtable[12]);
                    MH_EnableHook(vtable[20]);
                    MH_EnableHook(vtable[21]);
                    g_dd7VtableHooked = true;
                    LogDisplay("[DX7-HOOK] Hooked IDirectDraw7 vtable.\n");
                }
            }
        }
    }
    return hr;
}

static void InstallHooks()
{
    HMODULE hExe = GetModuleHandleA(nullptr);
    if (!hExe) return;

    MH_Initialize();

    // Ensure binkw32.dll is loaded before hooking _BinkOpen@8 and _BinkClose@4
    if (g_config.stretchIntroVideos) {
        HMODULE hBink = GetModuleHandleA("binkw32.dll");
        if (!hBink) hBink = LoadLibraryA("binkw32.dll");
        if (hBink) {
            void* pOpen = GetProcAddress(hBink, "_BinkOpen@8");
            void* pClose = GetProcAddress(hBink, "_BinkClose@4");
            if (pOpen)  MH_CreateHook(pOpen, reinterpret_cast<void*>(&hkBinkOpen), reinterpret_cast<LPVOID*>(&pOriginalBinkOpen));
            if (pClose) MH_CreateHook(pClose, reinterpret_cast<void*>(&hkBinkClose), reinterpret_cast<LPVOID*>(&pOriginalBinkClose));
            LogDisplay("[BINK] Hooked binkw32.dll (_BinkOpen@8=0x%p, _BinkClose@4=0x%p)\n", pOpen, pClose);
        }
    }

    if (g_config.forceWindowed) {
        // Do not touch the game's retail / windowed flags and do not change the
        // command line. The game must start as stock retail and read its own
        // arguments. The DirectDraw hooks below make the fullscreen mode work
        // inside a borderless window of the configured size.
        DWORD gameTimeStamp = 0;
        const DisplayBuildProfile* build = DetectDisplayBuild(hExe, gameTimeStamp);
        if (build != nullptr) {
            LogDisplay("[INIT] Detected game build %s (TimeStamp=0x%08X).\n", build->label, gameTimeStamp);
        }
        else {
            LogDisplay("[WARN] Unknown game build (TimeStamp=0x%08X); DirectDraw windowed hooks stay active.\n",
                gameTimeStamp);
        }

        HookModuleIAT(hExe, "USER32.dll", "SetWindowLongA", reinterpret_cast<void*>(&hkSetWindowLongA), reinterpret_cast<void**>(&pOriginalSetWindowLongA));
        HookModuleIAT(hExe, "DDRAW.dll", "DirectDrawCreateEx", reinterpret_cast<void*>(&hkDirectDrawCreateEx), reinterpret_cast<void**>(&pOriginalDirectDrawCreateEx));

        if (pOriginalDirectDrawCreateEx == nullptr) {
            MH_CreateHookApi(L"ddraw.dll", "DirectDrawCreateEx", reinterpret_cast<void*>(&hkDirectDrawCreateEx), reinterpret_cast<LPVOID*>(&pOriginalDirectDrawCreateEx));
        }
    }

    MH_EnableHook(MH_ALL_HOOKS);
    LogDisplay("[INIT] StartopiaDisplay plugin active (ForceWindowed=%d, %dx%d, StretchBink=%d).\n",
        g_config.forceWindowed ? 1 : 0, g_config.windowWidth, g_config.windowHeight, g_config.stretchIntroVideos ? 1 : 0);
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

static void InitBorderlessPlugin()
{
    if (g_pluginInitialized) return;
    g_pluginInitialized = true;
    g_bootTick = GetTickCount();

    if (!IsStubLauncherProcess()) {
        LoadOrCreateDisplayIni();
        InstallHooks();
    }
}

extern "C" __declspec(dllexport) void InitializeASI()
{
    InitBorderlessPlugin();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        InitBorderlessPlugin();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        if (g_logFile) {
            fclose(g_logFile);
            g_logFile = nullptr;
        }
    }
    return TRUE;
}
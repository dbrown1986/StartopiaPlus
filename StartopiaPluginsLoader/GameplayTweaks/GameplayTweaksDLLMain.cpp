// GameplayTweaks plugin for StartopiaPluginsLoader.dll.
// Loads from the plugins folder and works across all supported Startopia versions.
//
// Menu: press F11 to show or hide the menu.
// Tweaks:
//   - Memau targetable  (peep type 20 / 0x14)
//   - Vermin targetable (peep type 19 / 0x13)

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
    if (!g_logFile) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_logFile, fmt, ap);
    va_end(ap);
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
// The hooked function is the engine's "can the player target this peep" check
// used by the cursor pick loop. It receives the peep pointer, reads its type
// through vtable +0x1c, and returns 1 when the peep can be targeted.
//
//   1.00               FUN_004597c0   0x004597C0
//   1.01 / 1.01b       FUN_0045b4d0   0x0045B4D0
//   1.01.1-b3          FUN_005ce2d0   0x005CE2D0
//   1.01.1-b3_debug    FUN_005d2b40   0x005D2B40
//   1.02               FUN_004902b0   0x004902B0
//
// SizeOfImage is NOT used for detection. StartopiaPlusPatcher and other tools
// add sections and change SizeOfImage, so a patched exe has the same code as
// the stock build but a different image size. We match the PE TimeDateStamp
// and verify the first 40 bytes of the targetable check function instead.
//

static const DWORD GAME_PREFERRED_BASE = 0x00400000;

struct GameOffsets {
    const char* versionLabel;
    DWORD       timestamp;
    DWORD       targetableCheck;   // virtual address (preferred base 0x00400000)
    BYTE        sig[40];           // first 40 bytes of targetableCheck
};

static const GameOffsets OFFSETS_1_00 = {
    "Retail 1.00", 0x3B1043EA, 0x004597C0,
    { 0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x08, 0x57, 0x8B, 0xF9,
      0x8B, 0x06, 0x8B, 0xCE, 0xFF, 0x50, 0x18, 0x83, 0xF8, 0x01,
      0x0F, 0x85, 0xDB, 0x00, 0x00, 0x00, 0xD9, 0x86, 0x8A, 0x01,
      0x00, 0x00, 0xD8, 0x1D, 0x24, 0x05, 0x73, 0x00, 0xDF, 0xE0 }
};
static const GameOffsets OFFSETS_1_01 = {
    "1.01 / 1.01b", 0x3B727110, 0x0045B4D0,
    { 0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x08, 0x57, 0x8B, 0xF9,
      0x8B, 0x06, 0x8B, 0xCE, 0xFF, 0x50, 0x18, 0x83, 0xF8, 0x01,
      0x0F, 0x85, 0xDB, 0x00, 0x00, 0x00, 0xD9, 0x86, 0x8A, 0x01,
      0x00, 0x00, 0xD8, 0x1D, 0x24, 0xC5, 0x73, 0x00, 0xDF, 0xE0 }
};
static const GameOffsets OFFSETS_1_01_1_B3 = {
    "1.01.1-b3", 0x60985B0A, 0x005CE2D0,
    { 0x55, 0x8B, 0xEC, 0x53, 0x56, 0x57, 0x8B, 0x7D, 0x08, 0x8B,
      0xD9, 0x8B, 0xCF, 0x8B, 0x07, 0xFF, 0x50, 0x18, 0x83, 0xF8,
      0x01, 0x0F, 0x85, 0xC1, 0x00, 0x00, 0x00, 0xF3, 0x0F, 0x10,
      0x05, 0x04, 0x8F, 0x78, 0x00, 0x0F, 0x2F, 0x87, 0x8A, 0x01 }
};
static const GameOffsets OFFSETS_1_01_1_B3_DEBUG = {
    "1.01.1-b3_debug", 0x625AC486, 0x005D2B40,
    { 0x55, 0x8B, 0xEC, 0x53, 0x56, 0x57, 0x8B, 0x7D, 0x08, 0x8B,
      0xD9, 0x8B, 0xCF, 0x8B, 0x07, 0xFF, 0x50, 0x18, 0x83, 0xF8,
      0x01, 0x0F, 0x85, 0xC1, 0x00, 0x00, 0x00, 0xF3, 0x0F, 0x10,
      0x05, 0x40, 0x30, 0x79, 0x00, 0x0F, 0x2F, 0x87, 0x8A, 0x01 }
};
static const GameOffsets OFFSETS_1_02 = {
    "1.02 Experimental", 0x4129209B, 0x004902B0,
    { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C, 0x56, 0x89, 0x4D, 0xEC,
      0x8B, 0x45, 0x08, 0x8B, 0x10, 0x8B, 0x4D, 0x08, 0xFF, 0x52,
      0x18, 0x83, 0xF8, 0x01, 0x0F, 0x85, 0x40, 0x01, 0x00, 0x00,
      0x8B, 0x45, 0x08, 0x89, 0x45, 0xFC, 0x8B, 0x4D, 0xFC, 0xD9 }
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
            if (CheckBytesAtVA(entry->targetableCheck, entry->sig, sizeof(entry->sig))) {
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
        if (CheckBytesAtVA(entry->targetableCheck, entry->sig, sizeof(entry->sig))) {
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
// Targetable Check Hook
// ==============================================================================
//
// __thiscall (void* this, int* peep) is hooked as __fastcall:
// this in ECX, dummy edx, peep on the stack.

typedef unsigned int(__fastcall* tTargetableCheck)(void* self, void* edx, int* peep);
typedef int(__fastcall* tGetPeepType)(void* self, void* edx);

static tTargetableCheck pOriginalTargetableCheck = nullptr;

static int GetPeepType(int* peep)
{
    if (!peep) return -1;
    int* vtable = *reinterpret_cast<int**>(peep);
    if (!vtable) return -1;
    tGetPeepType getType = reinterpret_cast<tGetPeepType>(vtable[0x1c / sizeof(int)]);
    if (!getType) return -1;
    return getType(peep, nullptr);
}

static unsigned int __fastcall hkTargetableCheck(void* self, void* edx, int* peep)
{
    unsigned int result = pOriginalTargetableCheck(self, edx, peep);
    if (result != 0) return result;
    if (!g_memauTargetable && !g_verminTargetable) return result;

    int type = GetPeepType(peep);
    if (type == PEEP_MEMAU && g_memauTargetable) return 1;
    if (type == PEEP_VERMIN && g_verminTargetable) return 1;
    return result;
}

static void InstallTargetableHook()
{
    g_offsets = DetectGameBuild();
    if (!g_offsets) return;

    MH_STATUS status = MH_Initialize();
    if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) {
        LogMsg("[ERROR] MH_Initialize failed (status %d).\n", static_cast<int>(status));
        return;
    }

    void* target = reinterpret_cast<void*>(ToRuntimeAddress(g_offsets->targetableCheck));
    if (MH_CreateHook(target, reinterpret_cast<LPVOID>(&hkTargetableCheck),
            reinterpret_cast<LPVOID*>(&pOriginalTargetableCheck)) != MH_OK) {
        LogMsg("[ERROR] MH_CreateHook(targetableCheck at 0x%08X) failed.\n",
            static_cast<unsigned>(g_offsets->targetableCheck));
        return;
    }
    if (MH_EnableHook(target) != MH_OK) {
        LogMsg("[ERROR] MH_EnableHook(targetableCheck) failed.\n");
        return;
    }

    LogMsg("[OK] Hooked targetableCheck at 0x%08X (VA 0x%08X).\n",
        static_cast<unsigned>(reinterpret_cast<uintptr_t>(target)),
        static_cast<unsigned>(g_offsets->targetableCheck));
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
    g_logFile = fopen(g_logPath, "w");

    LoadOrCreateIniConfig();
    LogMsg("[INIT] Startopia Gameplay Tweaks loaded. MemauTargetable=%d VerminTargetable=%d\n",
        g_memauTargetable ? 1 : 0, g_verminTargetable ? 1 : 0);

    InstallTargetableHook();

    SetMenuVisibility(false);
    RunOverlayLoop();

    LogMsg("[EXIT] Overlay loop ended.\n");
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

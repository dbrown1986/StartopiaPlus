#define _CRT_SECURE_NO_WARNINGS
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
// =============================================================================
// Startopia+ Patcher - window front end
//
// The window does three things:
//   1. pick a startopia.exe (File field + Browse) and detect its build
//   2. prepare a clean base (with or without a backup, as the user chooses)
//   3. hand the image to that build's patch in versions/ and report progress
//
// The patch work runs on a worker thread so the progress bar keeps moving.
// The PE work itself is unchanged and lives in PatcherCore.cpp.
// =============================================================================
#include "./Shared/PatcherTypes.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

// -----------------------------------------------------------------------------
// Control IDs and window messages
// -----------------------------------------------------------------------------
enum : int {
    IDC_PATH_EDIT = 1001,
    IDC_BROWSE,
    IDC_VERSION,
    IDC_BACKUP,
    IDC_PROGRESS,
    IDC_STATUS,
    IDC_PATCH,
    IDC_EXIT,
    IDC_ABOUT
};

#define WM_APP_PROGRESS (WM_APP + 1)
#define WM_APP_DONE     (WM_APP + 2)
#define TIMER_RECHECK   1

static HINSTANCE g_instance = nullptr;
static HWND  g_mainWnd = nullptr;
static HWND  g_pathEdit = nullptr;
static HWND  g_browseBtn = nullptr;
static HWND  g_versionText = nullptr;
static HWND  g_backupCheck = nullptr;
static HWND  g_progress = nullptr;
static HWND  g_statusText = nullptr;
static HWND  g_patchBtn = nullptr;
static HFONT g_font = nullptr;
static HFONT g_titleFont = nullptr;

// Build detected for the file in the edit field. nullptr = none/unsupported.
static const VersionPatch* g_detected = nullptr;
static bool g_workerRunning = false;
static std::string g_stageText;
static COLORREF g_versionColour = RGB(90, 90, 90);

// -----------------------------------------------------------------------------
// Small text helpers (ANSI core API, wide window)
// -----------------------------------------------------------------------------
static std::string Narrow(const std::wstring& text)
{
    if (text.empty()) return std::string();
    int need = WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (need <= 1) return std::string();
    std::string out(static_cast<size_t>(need - 1), '\0');
    WideCharToMultiByte(CP_ACP, 0, text.c_str(), -1, &out[0], need, nullptr, nullptr);
    return out;
}

static std::wstring Widen(const std::string& text)
{
    if (text.empty()) return std::wstring();
    int need = MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, nullptr, 0);
    if (need <= 1) return std::wstring();
    std::wstring out(static_cast<size_t>(need - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text.c_str(), -1, &out[0], need);
    return out;
}

static std::wstring GetEditText(HWND edit)
{
    int len = GetWindowTextLengthW(edit);
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(edit, &text[0], len + 1);
    text.resize(static_cast<size_t>(len));
    return text;
}

// -----------------------------------------------------------------------------
// Build detection
//
// Only the PE header is read here. Nothing is written when a file is selected.
// -----------------------------------------------------------------------------
struct DetectResult {
    bool isPe = false;
    bool alreadyPatched = false;
    const VersionPatch* version = nullptr;
    std::string fingerprint;
};

static DetectResult DetectBuild(const std::wstring& widePath)
{
    DetectResult result;
    std::string path = Narrow(widePath);
    std::vector<uint8_t> image;
    std::string err;
    if (path.empty() || !patcher::LoadBinary(path.c_str(), image, err)) {
        return result;
    }

    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
    if (image.size() < sizeof(IMAGE_DOS_HEADER) || dos->e_magic != IMAGE_DOS_SIGNATURE ||
        static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > image.size()) {
        return result;
    }
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(image.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return result;
    }
    result.isPe = true;
    char buf[128];
    std::snprintf(buf, sizeof(buf), "TimeDateStamp 0x%08X, SizeOfImage 0x%08X",
        static_cast<unsigned>(nt->FileHeader.TimeDateStamp),
        static_cast<unsigned>(nt->OptionalHeader.SizeOfImage));
    result.fingerprint = buf;

    result.version = patcher::FindVersion(image);
    if (!result.version) {
        result.alreadyPatched = patcher::IsAlreadyPatched(image);
    }
    return result;
}

static void RefreshVersion()
{
    std::wstring path = GetEditText(g_pathEdit);
    g_detected = nullptr;
    g_versionColour = RGB(90, 90, 90);

    std::wstring line;
    bool canPatch = false;

    if (path.empty()) {
        line = L"Version: no game file selected.";
    }
    else {
        DetectResult d = DetectBuild(path);
        if (!d.isPe) {
            line = L"Version: not a Windows game file (no valid PE header).";
            g_versionColour = RGB(160, 0, 0);
        }
        else if (d.alreadyPatched) {
            line = L"Version: this file is already patched (it has .mod sections). Restore the original startopia.exe.";
            g_versionColour = RGB(160, 90, 0);
        }
        else if (!d.version) {
            line = L"Version: unsupported game build. The PE header does not match a known Startopia build (";
            line += Widen(d.fingerprint);
            line += L").";
            g_versionColour = RGB(160, 0, 0);
        }
        else if (d.version->status != VersionStatus::Supported) {
            line = L"Version: Startopia ";
            line += Widen(d.version->name);
            line += L" is recognized, but it is not patchable yet";
            if (d.version->note) {
                line += L" (";
                line += Widen(d.version->note);
                line += L")";
            }
            line += L".";
            g_versionColour = RGB(160, 90, 0);
        }
        else {
            g_detected = d.version;
            canPatch = true;
            line = L"Version: Startopia ";
            line += Widen(d.version->name);
            line += L" - PE header matches. Ready to patch.";
            g_versionColour = RGB(0, 110, 0);
        }
    }

    SetWindowTextW(g_versionText, line.c_str());
    InvalidateRect(g_versionText, nullptr, TRUE);
    EnableWindow(g_patchBtn, canPatch && !g_workerRunning);
}

// -----------------------------------------------------------------------------
// Browse
// -----------------------------------------------------------------------------
static void BrowseForExe()
{
    wchar_t fileBuf[MAX_PATH] = L"";
    std::wstring current = GetEditText(g_pathEdit);
    if (current.size() < MAX_PATH) {
        std::wmemcpy(fileBuf, current.c_str(), current.size() + 1);
    }

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_mainWnd;
    ofn.hInstance = g_instance;
    ofn.lpstrFilter =
        L"Startopia game (startopia.exe)\0*.exe\0All files\0*.*\0\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Select startopia.exe";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (!GetOpenFileNameW(&ofn)) return;

    SetWindowTextW(g_pathEdit, fileBuf);
    RefreshVersion();
    SetWindowTextW(g_statusText, L"");
}

// -----------------------------------------------------------------------------
// Patch worker
// -----------------------------------------------------------------------------
struct PatchJob {
    HWND hwnd;
    std::string path;
    bool backup;
};

static void ProgressSink(int percent, const char* stage)
{
    if (stage) g_stageText = stage;
    if (g_mainWnd) PostMessageW(g_mainWnd, WM_APP_PROGRESS, static_cast<WPARAM>(percent), 0);
}

static DWORD WINAPI PatchThread(LPVOID param)
{
    PatchJob* job = static_cast<PatchJob*>(param);
    std::string err;
    std::string bakPath = job->path + ".bak";
    std::vector<uint8_t> image;
    const VersionPatch* version = nullptr;
    bool ok = true;

    if (job->backup) {
        if (!patcher::PrepareBase(job->path.c_str(), bakPath.c_str(), err)) {
            ok = false;
        }
        if (ok && !patcher::LoadBinary(bakPath.c_str(), image, err)) {
            ok = false;
        }
    }
    else {
        if (!patcher::LoadBinary(job->path.c_str(), image, err)) {
            ok = false;
        }
    }

    if (ok && patcher::IsAlreadyPatched(image)) {
        err = "[ERROR] This game file is already patched. Restore the original startopia.exe first.\n";
        ok = false;
    }

    if (ok) {
        version = patcher::FindVersion(image);
        if (!version) {
            err = "[ERROR] Unsupported game build. The PE header does not match a known Startopia build.\n";
            ok = false;
        }
        else if (version->status != VersionStatus::Supported) {
            err = std::string("[ERROR] Startopia ") + version->name +
                " is recognized but not patchable yet.\n";
            ok = false;
        }
    }

    if (ok) {
        ok = patcher::ApplyVersionPatch(*version, image, job->path.c_str(), err);
    }

    std::wstring* message = new std::wstring();
    if (ok) {
        *message = L"Startopia+ is installed in this game file.\n\n"
                   L"Start startopia.exe to play. Custom missions come from missions\\levels.txt.";
    }
    else {
        std::string detail = err;
        while (!detail.empty() && (detail.back() == '\n' || detail.back() == '\r')) detail.pop_back();
        if (detail.empty()) detail = "[ERROR] The patch failed and nothing was written.";
        *message = Widen(detail) +
            L"\n\nThe game file was not patched.";
    }

    PostMessageW(job->hwnd, WM_APP_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(message));
    delete job;
    return 0;
}

static void StartPatch()
{
    if (g_workerRunning) return;

    std::wstring path = GetEditText(g_pathEdit);
    if (path.empty()) {
        MessageBoxW(g_mainWnd, L"Select your startopia.exe first.", L"Startopia+ Patcher",
            MB_OK | MB_ICONINFORMATION);
        RefreshVersion();
        return;
    }
    // Check the file again: the field may have been typed or pasted into.
    RefreshVersion();
    if (!g_detected) {
        MessageBoxW(g_mainWnd,
            L"This game file cannot be patched. Select a clean, supported startopia.exe.",
            L"Startopia+ Patcher", MB_OK | MB_ICONEXCLAMATION);
        return;
    }

    // The game must not be running while its exe is written.
    g_workerRunning = true;
    EnableWindow(g_pathEdit, FALSE);
    EnableWindow(g_browseBtn, FALSE);
    EnableWindow(g_backupCheck, FALSE);
    EnableWindow(g_patchBtn, FALSE);
    SendMessageW(g_progress, PBM_SETPOS, 0, 0);
    SetWindowTextW(g_statusText, L"Starting...");

    PatchJob* job = new PatchJob();
    job->hwnd = g_mainWnd;
    job->path = Narrow(path);
    job->backup = (SendMessageW(g_backupCheck, BM_GETCHECK, 0, 0) == BST_CHECKED);

    g_stageText.clear();
    patcher::SetProgressCallback(ProgressSink);
    HANDLE thread = CreateThread(nullptr, 0, PatchThread, job, 0, nullptr);
    if (!thread) {
        patcher::SetProgressCallback(nullptr);
        delete job;
        g_workerRunning = false;
        EnableWindow(g_pathEdit, TRUE);
        EnableWindow(g_browseBtn, TRUE);
        EnableWindow(g_backupCheck, TRUE);
        EnableWindow(g_patchBtn, TRUE);
        SetWindowTextW(g_statusText, L"Could not start the patch.");
        MessageBoxW(g_mainWnd, L"Could not start the patch thread.", L"Startopia+ Patcher",
            MB_OK | MB_ICONERROR);
        return;
    }
    CloseHandle(thread);
}

// -----------------------------------------------------------------------------
// About box
// -----------------------------------------------------------------------------
static void ShowAbout()
{
    MessageBoxW(
        g_mainWnd,
        L"Startopia+ Patcher\n\n"
        L"Version: 1.6.0\n"
        L"Released: December 19th, 2026\n"
        L"Website: https://startopia.archeonindustries.com\n\n"
        L"Patches a supported Startopia game executable to add custom missions, "
        L"the plugin loader, and the Startopia+ version label.\n\n"
        L"Supports: 1.00, 1.01, 1.01.1-b3, 1.01.1-b3_debug, 1.02.",
        L"About Startopia+ Patcher",
        MB_OK | MB_ICONINFORMATION
    );
}

// -----------------------------------------------------------------------------
// Window procedure
// -----------------------------------------------------------------------------
static void CreateControls(HWND hwnd)
{
    const DWORD staticStyle = WS_CHILD | WS_VISIBLE;
    const DWORD editStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL;
    const DWORD buttonStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON;

    HWND title = CreateWindowExW(0, L"STATIC", L"Startopia+ Patcher",
        staticStyle, 16, 14, 588, 26, hwnd, nullptr, g_instance, nullptr);
    HWND subtitle = CreateWindowExW(0, L"STATIC",
        L"Adds custom missions, the plugin loader and the Startopia+ version label to the game.",
        staticStyle | SS_ENDELLIPSIS, 16, 42, 588, 18, hwnd, nullptr, g_instance, nullptr);

    HWND fileLabel = CreateWindowExW(0, L"STATIC", L"Game file (startopia.exe):",
        staticStyle, 16, 72, 300, 18, hwnd, nullptr, g_instance, nullptr);
    g_pathEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        editStyle, 16, 92, 500, 26, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PATH_EDIT)), g_instance, nullptr);
    g_browseBtn = CreateWindowExW(0, L"BUTTON", L"Browse...",
        buttonStyle, 526, 92, 78, 26, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BROWSE)), g_instance, nullptr);

    g_versionText = CreateWindowExW(0, L"STATIC", L"Version: no game file selected.",
        staticStyle | SS_ENDELLIPSIS, 16, 128, 588, 20, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_VERSION)), g_instance, nullptr);

    g_backupCheck = CreateWindowExW(0, L"BUTTON",
        L"Create a backup of the original game file (recommended)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE,
        16, 154, 588, 22, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BACKUP)), g_instance, nullptr);
    SendMessageW(g_backupCheck, BM_SETCHECK, BST_CHECKED, 0);

    g_progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH, 16, 182, 588, 20, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PROGRESS)), g_instance, nullptr);
    SendMessageW(g_progress, PBM_SETRANGE32, 0, 100);
    SendMessageW(g_progress, PBM_SETPOS, 0, 0);

    g_statusText = CreateWindowExW(0, L"STATIC", L"",
        staticStyle | SS_ENDELLIPSIS, 16, 210, 588, 20, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)), g_instance, nullptr);

    HWND aboutBtn = CreateWindowExW(0, L"BUTTON", L"About",
        buttonStyle, 312, 246, 92, 32, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_ABOUT)), g_instance, nullptr);
    g_patchBtn = CreateWindowExW(0, L"BUTTON", L"Patch",
        buttonStyle, 416, 246, 92, 32, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_PATCH)), g_instance, nullptr);
    HWND exitBtn = CreateWindowExW(0, L"BUTTON", L"Exit",
        buttonStyle, 520, 246, 84, 32, hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EXIT)), g_instance, nullptr);
    EnableWindow(g_patchBtn, FALSE);

    g_font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_titleFont = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    HWND all[] = { title, subtitle, fileLabel, g_pathEdit, g_browseBtn, g_versionText,
                   g_backupCheck, g_progress, g_statusText, aboutBtn, g_patchBtn, exitBtn };
    for (HWND control : all) {
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
    }
    SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(g_titleFont), TRUE);
}

static void EnableIdleControls(bool enabled)
{
    EnableWindow(g_pathEdit, enabled);
    EnableWindow(g_browseBtn, enabled);
    EnableWindow(g_backupCheck, enabled);
    EnableWindow(g_patchBtn, enabled && g_detected != nullptr);
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE:
        CreateControls(hwnd);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BROWSE:
            BrowseForExe();
            return 0;
        case IDC_PATCH:
            StartPatch();
            return 0;
        case IDC_EXIT:
            DestroyWindow(hwnd);
            return 0;
        case IDC_PATH_EDIT:
            if (HIWORD(wParam) == EN_CHANGE && !g_workerRunning) {
                // Check the path once the user stops typing, not on every key.
                KillTimer(hwnd, TIMER_RECHECK);
                SetTimer(hwnd, TIMER_RECHECK, 400, nullptr);
            }
            return 0;
        case IDC_ABOUT:
            ShowAbout();
            return 0;
        }
        break;

    case WM_TIMER:
        if (wParam == TIMER_RECHECK) {
            KillTimer(hwnd, TIMER_RECHECK);
            if (!g_workerRunning) RefreshVersion();
            return 0;
        }
        break;

    case WM_CTLCOLORSTATIC:
        if (reinterpret_cast<HWND>(lParam) == g_versionText) {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, g_versionColour);
            SetBkMode(dc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
        }
        break;

    case WM_APP_PROGRESS:
        SendMessageW(g_progress, PBM_SETPOS, wParam, 0);
        if (!g_stageText.empty()) {
            SetWindowTextW(g_statusText, Widen(g_stageText).c_str());
        }
        return 0;

    case WM_APP_DONE: {
        std::wstring* message = reinterpret_cast<std::wstring*>(lParam);
        bool ok = (wParam == 1);
        patcher::SetProgressCallback(nullptr);
        g_workerRunning = false;
        EnableIdleControls(true);
        SendMessageW(g_progress, PBM_SETPOS, ok ? 100 : 0, 0);
        SetWindowTextW(g_statusText, ok ? L"Patch complete." : L"Patch failed.");
        if (message) {
            MessageBoxW(hwnd, message->c_str(), L"Startopia+ Patcher",
                MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
            delete message;
        }
        if (ok) {
            // The file is patched now; say so and keep Patch disabled.
            g_detected = nullptr;
            g_versionColour = RGB(0, 110, 0);
            SetWindowTextW(g_versionText, L"Version: this game file is patched with Startopia+. Ready to play.");
            InvalidateRect(g_versionText, nullptr, TRUE);
            EnableWindow(g_patchBtn, FALSE);
        }
        return 0;
    }

    case WM_CLOSE:
        if (g_workerRunning) {
            MessageBoxW(hwnd, L"The patch is still running. Wait for it to finish.",
                L"Startopia+ Patcher", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (g_titleFont) DeleteObject(g_titleFont);
        if (g_font) DeleteObject(g_font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// -----------------------------------------------------------------------------
// Entry point
// -----------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    g_instance = instance;

    INITCOMMONCONTROLSEX commonControls{};
    commonControls.dwSize = sizeof(commonControls);
    commonControls.dwICC = ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&commonControls);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"StartopiaPlusPatcherWindow";
    if (!RegisterClassExW(&wc)) {
        MessageBoxW(nullptr, L"Could not register the patcher window.",
            L"Startopia+ Patcher", MB_OK | MB_ICONERROR);
        return 1;
    }

    // Fixed-size window: the layout does not depend on a resize.
    const int clientW = 620;
    const int clientH = 296;
    RECT rect{ 0, 0, clientW, clientH };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&rect, style, FALSE, WS_EX_DLGMODALFRAME);

    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    int wndW = rect.right - rect.left;
    int wndH = rect.bottom - rect.top;

    g_mainWnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"StartopiaPlusPatcherWindow",
        L"Startopia+ Patcher", style,
        (screenW - wndW) / 2, (screenH - wndH) / 2, wndW, wndH,
        nullptr, nullptr, instance, nullptr);
    if (!g_mainWnd) {
        MessageBoxW(nullptr, L"Could not create the patcher window.",
            L"Startopia+ Patcher", MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(g_mainWnd, showCommand);
    UpdateWindow(g_mainWnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(g_mainWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}

// DDSConvGui.cpp - Win32 desktop app for Startopia DDT texture conversion.
// Converts TGA, PNG, JPG/JPEG and BMP images to DDT, DDT back to TGA or other
// image formats, and repairs images that break the DXT/Startopia rules.

#undef UNICODE
#undef _UNICODE
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "DDSConvCore.h"

#if defined(_MSC_VER)
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#endif

namespace {

enum ControlID {
    IDC_EDIT_INPUT = 201,
    IDC_BTN_IN_FILES = 202,
    IDC_BTN_IN_FOLDER = 203,
    IDC_EDIT_OUTPUT = 204,
    IDC_BTN_OUT = 205,
    IDC_LBL_OUTPUT = 206,
    IDC_COMBO_FORMAT = 207,
    IDC_EDIT_LOG = 208,
    IDC_LBL_STATUS = 209,
    IDC_BTN_CONVERT = 210,
    IDC_BTN_ABOUT = 211,
    IDC_BTN_EXIT = 212,
    IDC_BTN_PREVIEW = 213
};

HWND g_hEditInput = nullptr;
HWND g_hEditOutput = nullptr;
HWND g_hLblOutput = nullptr;
HWND g_hComboFormat = nullptr;
HWND g_hEditLog = nullptr;
HWND g_hLblStatus = nullptr;
HFONT g_hFont = nullptr;

std::vector<std::string> g_inputs;
bool g_batchMode = false;

const char* kPreviewClassName = "StartopiaDdsPreviewClass";

struct PreviewState {
    std::vector<unsigned char> bgra;   // Top-down, 32 bits per pixel
    int width = 0;
    int height = 0;
};

HWND g_hPreviewWnd = nullptr;

std::string ToLowerStr(std::string text)
{
    for (size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(text[i])));
    }
    return text;
}

bool EndsWithNoCase(const std::string& text, const char* suffix)
{
    size_t suffixLen = strlen(suffix);
    if (text.size() < suffixLen) return false;
    return ToLowerStr(text.substr(text.size() - suffixLen)) == ToLowerStr(suffix);
}

bool IsDirectoryPath(const std::string& path)
{
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesA(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool IsSupportedInput(const std::string& path)
{
    return EndsWithNoCase(path, ".tga") || EndsWithNoCase(path, ".png")
        || EndsWithNoCase(path, ".jpg") || EndsWithNoCase(path, ".jpeg")
        || EndsWithNoCase(path, ".bmp") || EndsWithNoCase(path, ".ddt")
        || EndsWithNoCase(path, ".dds");
}

std::string GetWindowTextStr(HWND hWnd)
{
    int len = GetWindowTextLengthA(hWnd);
    if (len <= 0) return "";
    std::string text(static_cast<size_t>(len) + 1, '\0');
    GetWindowTextA(hWnd, &text[0], len + 1);
    text.resize(static_cast<size_t>(len));
    return text;
}

std::string GetFileNameOnly(const std::string& path)
{
    size_t pos = path.find_last_of("\\/");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

std::string GetParentDir(const std::string& path)
{
    size_t pos = path.find_last_of("\\/");
    if (pos == std::string::npos) return "";
    if (pos == 0) return path.substr(0, 1);
    return path.substr(0, pos);
}

std::string GetFileStem(const std::string& path)
{
    std::string name = GetFileNameOnly(path);
    size_t dot = name.find_last_of('.');
    if (dot == std::string::npos || dot == 0) return name;
    return name.substr(0, dot);
}

std::string JoinPath(const std::string& dir, const std::string& name)
{
    if (dir.empty()) return name;
    char last = dir[dir.size() - 1];
    if (last == '\\' || last == '/') return dir + name;
    return dir + "\\" + name;
}

bool EnsureDirectoryTree(const std::string& dir)
{
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesA(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    size_t slash = dir.find_last_of("\\/");
    if (slash != std::string::npos && slash > 2) {
        if (!EnsureDirectoryTree(dir.substr(0, slash))) return false;
    }
    if (CreateDirectoryA(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

DdsOutputFormat CurrentOutputFormat()
{
    LRESULT sel = SendMessageA(g_hComboFormat, CB_GETCURSEL, 0, 0);
    if (sel == CB_ERR || sel < 0 || sel > static_cast<LRESULT>(DdsOutputFormat::JPEG)) {
        return DdsOutputFormat::Auto;
    }
    return static_cast<DdsOutputFormat>(sel);
}

// DDT files are often named "texture.tga.ddt". When converting one back to an
// image, drop the old ".tga" part so the result is "texture.tga", not
// "texture.tga.tga".
std::string OutputStemFor(const std::string& input, DdsOutputFormat effectiveFormat)
{
    std::string stem = GetFileStem(input);
    if (effectiveFormat != DdsOutputFormat::DDT && IsDdtFile(input.c_str())
        && EndsWithNoCase(stem, ".tga")) {
        stem.resize(stem.size() - 4);
    }
    return stem;
}

std::string SuggestedOutputPath(const std::string& input, DdsOutputFormat requested)
{
    DdsOutputFormat effective = ResolveDdsOutputFormat(input.c_str(), requested);
    std::string name = OutputStemFor(input, effective) + DdsOutputExtension(effective);
    return JoinPath(GetParentDir(input), name);
}

void ScanFolder(const std::string& dir, std::vector<std::string>& files)
{
    WIN32_FIND_DATAA fd{};
    std::string pattern = JoinPath(dir, "*");
    HANDLE hFind = FindFirstFileA(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string full = JoinPath(dir, fd.cFileName);
        if (IsSupportedInput(full)) files.push_back(full);
    } while (FindNextFileA(hFind, &fd));
    FindClose(hFind);
}

void SortAndUnique(std::vector<std::string>& files)
{
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
}

std::string ReplaceNewlines(const std::string& text, const char* replacement)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') continue;
        if (text[i] == '\n') out += replacement;
        else out += text[i];
    }
    return out;
}

std::string IntToStr(int value)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%d", value);
    return buf;
}

std::string BuildLogLine(const std::string& input, const std::string& output,
                         const DdsConversionReport& report)
{
    if (!report.success) {
        return "FAIL " + GetFileNameOnly(input) + ": " + report.error + "\r\n";
    }

    std::string line = "OK   " + GetFileNameOnly(input) + " -> " + GetFileNameOnly(output)
        + "  [" + report.outputFormat + " " + IntToStr(report.width) + "x" + IntToStr(report.height);
    if (report.mipCount > 0) {
        line += ", " + IntToStr(report.mipCount) + (report.mipCount == 1 ? " mip" : " mips");
    }
    line += "]\r\n";
    if (!report.repairs.empty()) {
        line += "       auto-repaired: " + ReplaceNewlines(report.repairs, "; ") + "\r\n";
    }
    return line;
}

std::string BuildSingleSummary(const std::string& input, const std::string& output,
                               const DdsConversionReport& report)
{
    if (!report.success) {
        return "Could not convert:\n" + input + "\n\nReason: " + report.error;
    }
    std::string text = "Converted:\n" + input + "\n->\n" + output + "\n\n";
    text += "Output: " + report.outputFormat + ", " + IntToStr(report.width) + "x" + IntToStr(report.height);
    if (report.mipCount > 0) text += ", " + IntToStr(report.mipCount) + " mip levels";
    if (report.alpha) text += ", alpha channel";
    if (!report.repairs.empty()) {
        text += "\n\nAutomatic repairs:\n- " + ReplaceNewlines(report.repairs, "\n- ");
    }
    return text;
}

void ApplyInputSelection(const std::vector<std::string>& files, bool batchFolder,
                         const std::string& folderLabel)
{
    g_inputs = files;
    SortAndUnique(g_inputs);
    if (g_inputs.empty()) return;

    g_batchMode = batchFolder || g_inputs.size() > 1;
    if (g_batchMode) {
        char summary[512];
        if (!folderLabel.empty()) {
            snprintf(summary, sizeof(summary), "[Folder: %zu files in %s]",
                     g_inputs.size(), folderLabel.c_str());
        }
        else {
            snprintf(summary, sizeof(summary), "[Batch: %zu files selected]", g_inputs.size());
        }
        SetWindowTextA(g_hEditInput, summary);
        SetWindowTextA(g_hLblOutput, "Output Folder (for batch conversion):");
        std::string outDir = folderLabel.empty() ? GetParentDir(g_inputs[0]) : folderLabel;
        SetWindowTextA(g_hEditOutput, outDir.c_str());

        char status[160];
        snprintf(status, sizeof(status), "Batch ready: %zu files queued. Choose a format and press Convert.",
                 g_inputs.size());
        SetWindowTextA(g_hLblStatus, status);
    }
    else {
        SetWindowTextA(g_hEditInput, g_inputs[0].c_str());
        SetWindowTextA(g_hLblOutput, "Output File:");
        std::string suggested = SuggestedOutputPath(g_inputs[0], CurrentOutputFormat());
        SetWindowTextA(g_hEditOutput, suggested.c_str());
        SetWindowTextA(g_hLblStatus, "1 file selected. Ready to convert.");
    }
}

void UpdateOutputForFormat()
{
    if (g_inputs.empty()) return;
    if (g_batchMode) {
        if (GetWindowTextStr(g_hEditOutput).empty()) {
            SetWindowTextA(g_hEditOutput, GetParentDir(g_inputs[0]).c_str());
        }
        return;
    }
    std::string suggested = SuggestedOutputPath(g_inputs[0], CurrentOutputFormat());
    SetWindowTextA(g_hEditOutput, suggested.c_str());
}

void OnBrowseInputFiles(HWND hParent)
{
    std::vector<char> fileBuf(65536, '\0');
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hParent;
    ofn.lpstrFilter =
        "Supported Textures (*.tga;*.png;*.jpg;*.jpeg;*.bmp;*.ddt;*.dds)\0*.tga;*.png;*.jpg;*.jpeg;*.bmp;*.ddt;*.dds\0"
        "TGA Images (*.tga)\0*.tga\0"
        "PNG Images (*.png)\0*.png\0"
        "JPEG Images (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0"
        "BMP Images (*.bmp)\0*.bmp\0"
        "Startopia DDT/DDS Textures (*.ddt;*.dds)\0*.ddt;*.dds\0"
        "All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf.data();
    ofn.nMaxFile = static_cast<DWORD>(fileBuf.size());
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY
        | OFN_ALLOWMULTISELECT | OFN_EXPLORER;

    if (!GetOpenFileNameA(&ofn)) return;

    std::vector<std::string> files;
    const char* p = fileBuf.data();
    std::string firstEntry = p;
    p += firstEntry.size() + 1;
    if (*p == '\0') {
        files.push_back(firstEntry);
    }
    else {
        while (*p != '\0') {
            std::string name = p;
            files.push_back(JoinPath(firstEntry, name));
            p += name.size() + 1;
        }
    }
    if (files.empty()) return;
    ApplyInputSelection(files, false, "");
}

void OnBrowseInputFolder(HWND hParent)
{
    char folderPath[MAX_PATH] = { 0 };
    BROWSEINFOA bi{};
    bi.hwndOwner = hParent;
    bi.lpszTitle = "Select a folder containing textures or images to convert:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
    if (!pidl) return;
    bool gotPath = (SHGetPathFromIDListA(pidl, folderPath) != FALSE);
    CoTaskMemFree(pidl);
    if (!gotPath || folderPath[0] == '\0') return;

    std::string dir(folderPath);
    std::vector<std::string> files;
    ScanFolder(dir, files);
    if (files.empty()) {
        MessageBoxA(hParent,
            "No .tga, .png, .jpg, .jpeg, .bmp, .ddt or .dds files were found in the selected folder.",
            "No Supported Files", MB_ICONWARNING | MB_OK);
        return;
    }
    ApplyInputSelection(files, true, dir);
}

void OnBrowseOutput(HWND hParent)
{
    if (g_batchMode || g_inputs.size() > 1) {
        char folderPath[MAX_PATH] = { 0 };
        BROWSEINFOA bi{};
        bi.hwndOwner = hParent;
        bi.lpszTitle = "Select the destination folder for the converted files:";
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
        if (!pidl) return;
        if (SHGetPathFromIDListA(pidl, folderPath)) {
            SetWindowTextA(g_hEditOutput, folderPath);
        }
        CoTaskMemFree(pidl);
        return;
    }

    DdsOutputFormat effective = g_inputs.empty()
        ? CurrentOutputFormat()
        : ResolveDdsOutputFormat(g_inputs[0].c_str(), CurrentOutputFormat());

    char fileBuf[MAX_PATH * 2] = { 0 };
    std::string current = GetWindowTextStr(g_hEditOutput);
    if (!current.empty() && current.size() < sizeof(fileBuf)) {
        memcpy(fileBuf, current.c_str(), current.size() + 1);
    }

    const char* filter = "Startopia DDT Texture (*.ddt)\0*.ddt\0All Files (*.*)\0*.*\0";
    const char* defExt = "ddt";
    if (effective == DdsOutputFormat::TGA) {
        filter = "TGA Image (*.tga)\0*.tga\0All Files (*.*)\0*.*\0";
        defExt = "tga";
    }
    else if (effective == DdsOutputFormat::PNG) {
        filter = "PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
        defExt = "png";
    }
    else if (effective == DdsOutputFormat::BMP) {
        filter = "BMP Image (*.bmp)\0*.bmp\0All Files (*.*)\0*.*\0";
        defExt = "bmp";
    }
    else if (effective == DdsOutputFormat::JPEG) {
        filter = "JPEG Image (*.jpg)\0*.jpg;*.jpeg\0All Files (*.*)\0*.*\0";
        defExt = "jpg";
    }

    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hParent;
    ofn.lpstrFilter = filter;
    ofn.lpstrDefExt = defExt;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(sizeof(fileBuf));
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;

    if (GetSaveFileNameA(&ofn)) {
        SetWindowTextA(g_hEditOutput, fileBuf);
    }
}

void OnFormatChanged()
{
    UpdateOutputForFormat();
    DdsOutputFormat fmt = CurrentOutputFormat();
    if (fmt == DdsOutputFormat::Auto) {
        SetWindowTextA(g_hLblStatus,
            "Auto: images become DDT; DDT files become TGA. Non-compliant images are repaired automatically.");
    }
    else if (fmt == DdsOutputFormat::DDT) {
        SetWindowTextA(g_hLblStatus,
            "DDT output: images that break the DXT or Startopia rules are resized and re-encoded automatically.");
    }
    else {
        std::string text = std::string("Output format: ") + DdsOutputFormatName(fmt)
            + (fmt == DdsOutputFormat::JPEG ? " (quality 95, alpha flattened onto black)." : ".");
        SetWindowTextA(g_hLblStatus, text.c_str());
    }
}

void OnConvert(HWND hParent)
{
    DdsOutputFormat requested = CurrentOutputFormat();
    if (g_inputs.empty()) {
        MessageBoxA(hParent,
            "Select one or more input files or a folder first.\n\n"
            "You can also drag and drop files or a folder onto this window.",
            "No Input Selected", MB_ICONWARNING | MB_OK);
        return;
    }
    std::string outField = GetWindowTextStr(g_hEditOutput);
    if (outField.empty()) {
        MessageBoxA(hParent, "Please specify an output file or folder.", "Missing Output",
                    MB_ICONWARNING | MB_OK);
        return;
    }

    if (!g_batchMode && g_inputs.size() == 1) {
        const std::string& input = g_inputs[0];
        std::string output = outField;
        SetWindowTextA(g_hLblStatus, ("Converting " + GetFileNameOnly(input) + "...").c_str());
        UpdateWindow(hParent);

        DdsConversionReport report;
        ConvertDdsTexture(input.c_str(), output.c_str(), requested, &report);

        SetWindowTextA(g_hEditLog, BuildLogLine(input, output, report).c_str());
        if (report.success) {
            SetWindowTextA(g_hLblStatus, "Conversion complete.");
        }
        else {
            SetWindowTextA(g_hLblStatus, "Conversion failed. See the log and error dialog.");
        }
        std::string summary = BuildSingleSummary(input, output, report);
        MessageBoxA(hParent, summary.c_str(),
                    report.success ? "Conversion Complete" : "Conversion Failed",
                    MB_ICONINFORMATION | MB_OK);
        return;
    }

    if (!EnsureDirectoryTree(outField)) {
        std::string text = "The output folder does not exist and could not be created:\n" + outField;
        MessageBoxA(hParent, text.c_str(), "Invalid Output Folder", MB_ICONERROR | MB_OK);
        return;
    }

    size_t succeeded = 0;
    size_t failed = 0;
    size_t repaired = 0;
    std::vector<std::string> failures;
    std::string log;

    for (size_t i = 0; i < g_inputs.size(); ++i) {
        const std::string& input = g_inputs[i];
        DdsOutputFormat effective = ResolveDdsOutputFormat(input.c_str(), requested);
        std::string output = JoinPath(outField,
            OutputStemFor(input, effective) + DdsOutputExtension(effective));

        char progress[320];
        snprintf(progress, sizeof(progress), "Converting %zu / %zu: %s...",
                 i + 1, g_inputs.size(), GetFileNameOnly(input).c_str());
        SetWindowTextA(g_hLblStatus, progress);
        UpdateWindow(hParent);

        DdsConversionReport report;
        ConvertDdsTexture(input.c_str(), output.c_str(), effective, &report);
        log += BuildLogLine(input, output, report);
        if (report.success) {
            ++succeeded;
            if (report.repaired) ++repaired;
        }
        else {
            ++failed;
            if (failures.size() < 12) {
                failures.push_back("- " + GetFileNameOnly(input) + ": " + report.error);
            }
        }
    }

    SetWindowTextA(g_hEditLog, log.c_str());
    char summaryStatus[256];
    snprintf(summaryStatus, sizeof(summaryStatus),
             "Batch complete: %zu succeeded, %zu failed, %zu auto-repaired.",
             succeeded, failed, repaired);
    SetWindowTextA(g_hLblStatus, summaryStatus);

    std::string reportBox = summaryStatus;
    if (repaired > 0) {
        reportBox += "\nSome images were changed to meet the DXT/Startopia rules. See the log for details.";
    }
    if (!failures.empty()) {
        reportBox += "\n\nFailed files:\n";
        for (size_t i = 0; i < failures.size(); ++i) reportBox += failures[i] + "\n";
        if (failed > failures.size()) {
            reportBox += "...and " + IntToStr(static_cast<int>(failed - failures.size())) + " more.";
        }
        MessageBoxA(hParent, reportBox.c_str(), "Batch Conversion Finished with Warnings",
                    MB_ICONWARNING | MB_OK);
    }
    else {
        MessageBoxA(hParent, reportBox.c_str(), "Batch Conversion Complete",
                    MB_ICONINFORMATION | MB_OK);
    }
}

void OnDropFiles(HWND hWnd, HDROP drop)
{
    UINT count = DragQueryFileA(drop, 0xFFFFFFFFu, nullptr, 0);
    std::vector<std::string> files;
    bool droppedFolder = false;

    for (UINT i = 0; i < count; ++i) {
        UINT len = DragQueryFileA(drop, i, nullptr, 0);
        if (len == 0) continue;
        std::string path(static_cast<size_t>(len) + 1, '\0');
        DragQueryFileA(drop, i, &path[0], len + 1);
        path.resize(static_cast<size_t>(len));

        if (IsDirectoryPath(path)) {
            size_t before = files.size();
            ScanFolder(path, files);
            if (files.size() > before) droppedFolder = true;
        }
        else if (IsSupportedInput(path)) {
            files.push_back(path);
        }
    }
    DragFinish(drop);

    if (files.empty()) {
        MessageBoxA(hWnd,
            "No supported files were dropped.\n\n"
            "Supported inputs: .tga, .png, .jpg, .jpeg, .bmp, .ddt and .dds.",
            "Unsupported Drop", MB_ICONWARNING | MB_OK);
        return;
    }
    ApplyInputSelection(files, droppedFolder || files.size() > 1, "");
}

void OnAbout(HWND hParent)
{
    MessageBoxA(hParent,
        "DDSConv GUI v1.2 (Startopia+ Suite)\n"
        "Originally developed by Richard Smith\n"
        "Original Release : 2001\n"
        "Revamped version released Dec. 2026\n"
        "https://startopia.archeonindustries.com\n\n"
        "Note : No part of this tool uses Richard Smith's original code. "
        "It was built from the ground up.\n\n"
        "Converts images to Startopia DDT textures and DDT textures back to images.\n\n"
        "Inputs:  TGA, PNG, JPG/JPEG, BMP, DDT/DDS\n"
        "Outputs: DDT (DXT1 when opaque, DXT5 with alpha), TGA, PNG, BMP, JPEG\n"
        "Preview: click Preview to view the selected image or DDT texture. "
        "Transparency is shown on a checkerboard.\n\n"
        "Automatic repair for DDT output:\n"
        "- Resizes images that are not a power of two to the nearest power of two.\n"
        "- Reduces images above 4096 pixels to 4096 pixels.\n"
        "- Rounds images below 4x4 up to 4x4, the size of one DXT block.\n"
        "- Picks DXT1 for opaque images and DXT5 when transparency is present.\n"
        "- Rebuilds the full mip chain that the Startopia engine expects.\n"
        "- Re-encodes non-DXT1/5 DDS pixels into DXT1 or DXT5.\n"
        "- Drops an empty or solid alpha channel so the image stays visible.\n"
        "- If an editor exported a solid white color with the real texture in alpha,\n"
        "  rebuilds the color from the alpha channel.\n\n"
        "The conversion log lists every change the app made to each file.\n\n"
        "License: Freeware. No warranty, use at your own risk.",
        "About DDSConv", MB_ICONINFORMATION | MB_OK);
}

void SetCtrlFont(HWND ctrl)
{
    if (ctrl && g_hFont) SendMessageA(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFont), TRUE);
}

PreviewState* PreviewStateOf(HWND hWnd)
{
    return reinterpret_cast<PreviewState*>(GetWindowLongPtrA(hWnd, GWLP_USERDATA));
}

LRESULT CALLBACK PreviewWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE:
        InvalidateRect(hWnd, nullptr, TRUE);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lParam);
        info->ptMinTrackSize.x = 240;
        info->ptMinTrackSize.y = 200;
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);

        HBRUSH back = CreateSolidBrush(RGB(48, 48, 48));
        FillRect(hdc, &rc, back);
        DeleteObject(back);

        PreviewState* state = PreviewStateOf(hWnd);
        if (state && state->width > 0 && state->height > 0 && !state->bgra.empty()) {
            const int margin = 10;
            int availW = rc.right - rc.left - margin * 2;
            int availH = rc.bottom - rc.top - margin * 2;
            if (availW > 0 && availH > 0) {
                double scaleX = static_cast<double>(availW) / state->width;
                double scaleY = static_cast<double>(availH) / state->height;
                double scale = (scaleX < scaleY) ? scaleX : scaleY;
                int drawW = static_cast<int>(state->width * scale + 0.5);
                int drawH = static_cast<int>(state->height * scale + 0.5);
                if (drawW < 1) drawW = 1;
                if (drawH < 1) drawH = 1;
                int drawX = (rc.right - rc.left - drawW) / 2;
                int drawY = (rc.bottom - rc.top - drawH) / 2;

                BITMAPINFO bmi{};
                bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bmi.bmiHeader.biWidth = state->width;
                bmi.bmiHeader.biHeight = -state->height;
                bmi.bmiHeader.biPlanes = 1;
                bmi.bmiHeader.biBitCount = 32;
                bmi.bmiHeader.biCompression = BI_RGB;

                SetStretchBltMode(hdc, HALFTONE);
                SetBrushOrgEx(hdc, 0, 0, nullptr);
                StretchDIBits(hdc, drawX, drawY, drawW, drawH, 0, 0, state->width, state->height,
                              state->bgra.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
            }
        }
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_DESTROY: {
        PreviewState* state = PreviewStateOf(hWnd);
        if (state) {
            delete state;
            SetWindowLongPtrA(hWnd, GWLP_USERDATA, 0);
        }
        if (g_hPreviewWnd == hWnd) g_hPreviewWnd = nullptr;
        return 0;
    }

    default:
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }
}

void OnPreview(HWND hParent)
{
    if (g_inputs.empty()) {
        MessageBoxA(hParent,
            "Select one or more input files or a folder first.\n\n"
            "You can also drag and drop files or a folder onto this window.",
            "No Input Selected", MB_ICONWARNING | MB_OK);
        return;
    }

    const std::string& input = g_inputs[0];
    SetWindowTextA(g_hLblStatus, ("Loading preview of " + GetFileNameOnly(input) + "...").c_str());
    UpdateWindow(hParent);

    DdsPreviewImage image;
    if (!DecodeDdsPreview(input.c_str(), &image)) {
        SetWindowTextA(g_hLblStatus, "Preview failed.");
        std::string text = "Could not make a preview of:\n" + input
            + "\n\nThe file is not a readable image or DXT/DDT texture.";
        MessageBoxA(hParent, text.c_str(), "Preview Failed", MB_ICONWARNING | MB_OK);
        return;
    }

    PreviewState* state = new PreviewState();
    state->width = image.width;
    state->height = image.height;
    state->bgra.resize(static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 4);

    int tile = 8;
    int longest = (image.width > image.height) ? image.width : image.height;
    if (longest / 64 > tile) tile = longest / 64;

    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            size_t src = (static_cast<size_t>(y) * image.width + x) * 4;
            unsigned char r = image.rgba[src + 0];
            unsigned char g = image.rgba[src + 1];
            unsigned char b = image.rgba[src + 2];
            unsigned char a = image.rgba[src + 3];
            if (image.alpha && a < 255) {
                bool light = (((x / tile) + (y / tile)) & 1) != 0;
                int backV = light ? 190 : 115;
                r = static_cast<unsigned char>((r * a + backV * (255 - a) + 127) / 255);
                g = static_cast<unsigned char>((g * a + backV * (255 - a) + 127) / 255);
                b = static_cast<unsigned char>((b * a + backV * (255 - a) + 127) / 255);
            }
            state->bgra[src + 0] = b;
            state->bgra[src + 1] = g;
            state->bgra[src + 2] = r;
            state->bgra[src + 3] = 255;
        }
    }

    HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrA(hParent, GWLP_HINSTANCE));
    HWND previewHwnd = (g_hPreviewWnd && IsWindow(g_hPreviewWnd)) ? g_hPreviewWnd : nullptr;
    if (previewHwnd) {
        PreviewState* old = PreviewStateOf(previewHwnd);
        if (old) delete old;
        SetWindowLongPtrA(previewHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        InvalidateRect(previewHwnd, nullptr, TRUE);
    }
    else {
        previewHwnd = CreateWindowExA(
            WS_EX_CLIENTEDGE, kPreviewClassName, "Preview",
            WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            CW_USEDEFAULT, CW_USEDEFAULT, 720, 560,
            hParent, nullptr, instance, nullptr);
        if (!previewHwnd) {
            delete state;
            SetWindowTextA(g_hLblStatus, "Preview failed.");
            MessageBoxA(hParent, "The preview window could not be created.", "Preview Failed",
                        MB_ICONERROR | MB_OK);
            return;
        }
        g_hPreviewWnd = previewHwnd;
        SetWindowLongPtrA(previewHwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    std::string caption = "Preview - " + GetFileNameOnly(input) + " ("
        + IntToStr(image.width) + "x" + IntToStr(image.height) + ", " + image.sourceFormat;
    if (image.alpha) caption += ", transparency on checkerboard";
    if (g_batchMode && g_inputs.size() > 1) caption += "; first of " + IntToStr(static_cast<int>(g_inputs.size())) + " files";
    caption += ")";
    SetWindowTextA(previewHwnd, caption.c_str());
    ShowWindow(previewHwnd, SW_SHOW);
    SetForegroundWindow(previewHwnd);

    std::string status = "Preview: " + GetFileNameOnly(input) + " (" + IntToStr(image.width) + "x"
        + IntToStr(image.height) + ", " + image.sourceFormat + ")";
    if (!image.repairs.empty()) status += " - " + ReplaceNewlines(image.repairs, "; ");
    SetWindowTextA(g_hLblStatus, status.c_str());
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        g_hFont = CreateFontA(
            -14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Segoe UI");

        HWND hLblIn = CreateWindowA("STATIC", "Input File(s) or Folder (TGA, PNG, JPG, JPEG, BMP, DDT):",
            WS_CHILD | WS_VISIBLE, 16, 16, 480, 20, hWnd, nullptr, nullptr, nullptr);
        g_hEditInput = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_READONLY,
            16, 38, 460, 24, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_INPUT)), nullptr, nullptr);
        HWND hBtnInFiles = CreateWindowA("BUTTON", "Files...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            484, 37, 80, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_IN_FILES)), nullptr, nullptr);
        HWND hBtnInFolder = CreateWindowA("BUTTON", "Folder...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            572, 37, 92, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_IN_FOLDER)), nullptr, nullptr);

        g_hLblOutput = CreateWindowA("STATIC", "Output File:", WS_CHILD | WS_VISIBLE,
            16, 72, 400, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LBL_OUTPUT)), nullptr, nullptr);
        g_hEditOutput = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            16, 94, 556, 24, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_OUTPUT)), nullptr, nullptr);
        HWND hBtnOut = CreateWindowA("BUTTON", "Browse...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            580, 93, 84, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_OUT)), nullptr, nullptr);

        HWND hGroup = CreateWindowA("BUTTON", "Output Format", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            16, 132, 648, 66, hWnd, nullptr, nullptr, nullptr);
        HWND hLblFormat = CreateWindowA("STATIC", "Convert to:", WS_CHILD | WS_VISIBLE,
            30, 154, 80, 20, hWnd, nullptr, nullptr, nullptr);
        g_hComboFormat = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            112, 150, 280, 200, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_COMBO_FORMAT)), nullptr, nullptr);
        for (int i = 0; i <= static_cast<int>(DdsOutputFormat::JPEG); ++i) {
            std::string item = DdsOutputFormatName(static_cast<DdsOutputFormat>(i));
            if (i == static_cast<int>(DdsOutputFormat::Auto)) item += " (images -> DDT, DDT -> TGA)";
            SendMessageA(g_hComboFormat, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
        }
        SendMessageA(g_hComboFormat, CB_SETCURSEL, 0, 0);
        HWND hHint = CreateWindowA("STATIC",
            "Images that break the DXT or Startopia rules are resized and fixed automatically, not rejected.",
            WS_CHILD | WS_VISIBLE, 30, 175, 620, 18, hWnd, nullptr, nullptr, nullptr);

        HWND hLblLog = CreateWindowA("STATIC", "Conversion log:", WS_CHILD | WS_VISIBLE,
            16, 206, 300, 20, hWnd, nullptr, nullptr, nullptr);
        g_hEditLog = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | ES_NOHIDESEL,
            16, 226, 648, 188, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_LOG)), nullptr, nullptr);
        g_hLblStatus = CreateWindowA("STATIC",
            "Ready. Select files or a folder, or drop them onto this window.",
            WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS,
            16, 422, 648, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LBL_STATUS)), nullptr, nullptr);

        HWND hBtnPreview = CreateWindowA("BUTTON", "Preview", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            16, 450, 96, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_PREVIEW)), nullptr, nullptr);
        HWND hBtnConvert = CreateWindowA("BUTTON", "Convert", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            432, 450, 96, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CONVERT)), nullptr, nullptr);
        HWND hBtnAbout = CreateWindowA("BUTTON", "About", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            536, 450, 68, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_ABOUT)), nullptr, nullptr);
        HWND hBtnExit = CreateWindowA("BUTTON", "Exit", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            612, 450, 52, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_EXIT)), nullptr, nullptr);

        SetCtrlFont(hLblIn);
        SetCtrlFont(g_hEditInput);
        SetCtrlFont(hBtnInFiles);
        SetCtrlFont(hBtnInFolder);
        SetCtrlFont(g_hLblOutput);
        SetCtrlFont(g_hEditOutput);
        SetCtrlFont(hBtnOut);
        SetCtrlFont(hGroup);
        SetCtrlFont(hLblFormat);
        SetCtrlFont(g_hComboFormat);
        SetCtrlFont(hHint);
        SetCtrlFont(hLblLog);
        SetCtrlFont(g_hEditLog);
        SetCtrlFont(g_hLblStatus);
        SetCtrlFont(hBtnPreview);
        SetCtrlFont(hBtnConvert);
        SetCtrlFont(hBtnAbout);
        SetCtrlFont(hBtnExit);

        DragAcceptFiles(hWnd, TRUE);
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_BTN_IN_FILES) {
            OnBrowseInputFiles(hWnd);
        }
        else if (id == IDC_BTN_IN_FOLDER) {
            OnBrowseInputFolder(hWnd);
        }
        else if (id == IDC_BTN_OUT) {
            OnBrowseOutput(hWnd);
        }
        else if (id == IDC_BTN_PREVIEW) {
            OnPreview(hWnd);
        }
        else if (id == IDC_BTN_CONVERT) {
            OnConvert(hWnd);
        }
        else if (id == IDC_BTN_ABOUT) {
            OnAbout(hWnd);
        }
        else if (id == IDC_BTN_EXIT) {
            DestroyWindow(hWnd);
        }
        else if (id == IDC_COMBO_FORMAT && HIWORD(wParam) == CBN_SELCHANGE) {
            OnFormatChanged();
        }
        break;
    }

    case WM_DROPFILES: {
        OnDropFiles(hWnd, reinterpret_cast<HDROP>(wParam));
        break;
    }

    case WM_DESTROY: {
        DragAcceptFiles(hWnd, FALSE);
        if (g_hFont) {
            DeleteObject(g_hFont);
            g_hFont = nullptr;
        }
        PostQuitMessage(0);
        break;
    }

    default:
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }
    return 0;
}

} // namespace

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    const char* kClassName = "StartopiaDdsConvClass";
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kClassName;
    wc.hIcon = LoadIconA(hInstance, MAKEINTRESOURCEA(101));
    wc.hIconSm = static_cast<HICON>(LoadImageA(
        hInstance, MAKEINTRESOURCEA(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    WNDCLASSEXA previewClass{};
    previewClass.cbSize = sizeof(previewClass);
    previewClass.lpfnWndProc = PreviewWndProc;
    previewClass.hInstance = hInstance;
    previewClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    previewClass.hbrBackground = nullptr;
    previewClass.lpszClassName = kPreviewClassName;
    previewClass.hIcon = wc.hIcon;
    previewClass.hIconSm = wc.hIconSm;

    if (!RegisterClassExA(&wc) || !RegisterClassExA(&previewClass)) {
        CoUninitialize();
        return 1;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, 680, 496 };
    AdjustWindowRect(&rc, style, FALSE);

    HWND hWnd = CreateWindowExA(
        0, kClassName, "DDSConv GUI v1.2 (Startopia+ Suite)",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInstance, nullptr);

    if (!hWnd) {
        CoUninitialize();
        return 1;
    }

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    MSG msg{};
    while (GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}

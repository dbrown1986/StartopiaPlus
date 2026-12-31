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
#include <memory>
#include <string>
#include <vector>

#include "DDSConvCore.h"
#include "GeminiUpscale.h"
#include "UpscaylUpscale.h"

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
    IDC_BTN_PREVIEW = 213,
    IDC_EDIT_ALPHA = 214,
    IDC_BTN_ALPHA_FILE = 215,
    IDC_BTN_ALPHA_FOLDER = 216,
    IDC_CHK_ALPHA = 217,
    IDC_CHK_UPSCALE = 218,
    IDC_EDIT_KEY = 219,
    IDC_BTN_GETKEY = 220,
    IDC_BTN_KEYHELP = 221,
    IDC_CHK_UPSCAYL = 222,
    IDC_COMBO_UPSCAYL = 223,
    IDC_CHK_TGAEXT = 224
};

HWND g_hEditInput = nullptr;
HWND g_hEditAlpha = nullptr;
HWND g_hChkAlpha = nullptr;
HWND g_hChkTgaExt = nullptr;
HWND g_hMainWnd = nullptr;
HWND g_hChkUpscale = nullptr;
HWND g_hChkUpscayl = nullptr;
HWND g_hComboUpscayl = nullptr;
HWND g_hEditKey = nullptr;
HWND g_hEditOutput = nullptr;
HWND g_hLblOutput = nullptr;
HWND g_hComboFormat = nullptr;
HWND g_hEditLog = nullptr;
HWND g_hLblStatus = nullptr;
HFONT g_hFont = nullptr;

std::vector<std::string> g_inputs;
std::vector<UpscaylModel> g_upscaylModels;
bool g_batchMode = false;
std::string g_lastSuggestedOutput; // Last output path DDSConv filled in by itself

const char* kPreviewClassName = "StartopiaDdsPreviewClass";
const char* kFullSizeClassName = "StartopiaDdsFullSizeClass";

struct PreviewState {
    std::shared_ptr<std::vector<unsigned char>> bgra; // Top-down, 32 bits per pixel
    int width = 0;
    int height = 0;
    std::string title;                 // File name shown in the full-size window title
    std::string warning;               // Shown as a banner above the image when set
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

// File name for one input. When addTgaExt is true and the output is DDT, the
// name gets ".tga" before ".ddt" (internals.tga -> internals.tga.ddt).
std::string OutputFileNameFor(const std::string& input, DdsOutputFormat effective, bool addTgaExt)
{
    std::string stem = OutputStemFor(input, effective);
    if (addTgaExt && effective == DdsOutputFormat::DDT && !EndsWithNoCase(stem, ".tga")) {
        stem += ".tga";
    }
    return stem + DdsOutputExtension(effective);
}

std::string SuggestedOutputPath(const std::string& input, DdsOutputFormat requested,
                                bool addTgaExt = false)
{
    DdsOutputFormat effective = ResolveDdsOutputFormat(input.c_str(), requested);
    std::string name = OutputFileNameFor(input, effective, addTgaExt);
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

std::string TrimStr(const std::string& text)
{
    size_t start = 0;
    size_t end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t')) ++start;
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
    return text.substr(start, end - start);
}

// Base name without folder, extension, or the old ".tga" part of "name.tga.ddt".
std::string FileStemKey(const std::string& path)
{
    std::string stem = GetFileStem(path);
    if (EndsWithNoCase(stem, ".tga")) stem.resize(stem.size() - 4);
    return ToLowerStr(stem);
}

bool SamePathNoCase(const std::string& a, const std::string& b)
{
    return ToLowerStr(a) == ToLowerStr(b);
}

// Works out which alpha mask file to use for one input. alphaSource can be
// empty (no mask), a mask file, or a folder with a file that has the same base
// name as the input.
bool ResolveAlphaMaskFor(const std::string& input, const std::string& alphaSource,
                         std::string& maskFile, std::string& error)
{
    maskFile.clear();
    if (alphaSource.empty()) return true;

    DWORD attr = GetFileAttributesA(alphaSource.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) {
        error = "the alpha mask path does not exist: " + alphaSource;
        return false;
    }
    if ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        maskFile = alphaSource;
        return true;
    }

    const std::string key = FileStemKey(input);
    static const char* kExts[] = { ".ddt", ".dds", ".tga", ".png", ".bmp", ".jpg", ".jpeg" };
    std::vector<std::string> entries;
    ScanFolder(alphaSource, entries);
    for (size_t e = 0; e < sizeof(kExts) / sizeof(kExts[0]); ++e) {
        for (size_t i = 0; i < entries.size(); ++i) {
            if (!EndsWithNoCase(entries[i], kExts[e])) continue;
            if (SamePathNoCase(entries[i], input)) continue;
            if (FileStemKey(entries[i]) != key) continue;
            maskFile = entries[i];
            return true;
        }
    }
    error = "no alpha mask file with the same name as " + GetFileNameOnly(input)
        + " was found in " + alphaSource;
    return false;
}

// Folder that contains DDSConv.exe.
std::string GetExeDir()
{
    char path[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    return GetParentDir(std::string(path, len));
}

bool GetCheck(HWND hWnd, int id)
{
    HWND ctrl = GetDlgItem(hWnd, id);
    return ctrl && SendMessageA(ctrl, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

// Looks for a default alpha mask with the same base name as the input in an
// "AlphaMasks" folder next to the input file or next to DDSConv.exe.
bool ResolveDefaultAlphaMaskFor(const std::string& input, std::string& maskFile)
{
    maskFile.clear();
    std::vector<std::string> dirs;
    std::string inputDir = GetParentDir(input);
    if (!inputDir.empty()) dirs.push_back(JoinPath(inputDir, "AlphaMasks"));
    std::string exeDir = GetExeDir();
    if (!exeDir.empty()) dirs.push_back(JoinPath(exeDir, "AlphaMasks"));
    for (size_t i = 0; i < dirs.size(); ++i) {
        if (!IsDirectoryPath(dirs[i])) continue;
        std::string error;
        if (ResolveAlphaMaskFor(input, dirs[i], maskFile, error)) return true;
    }
    maskFile.clear();
    return false;
}

// Chooses the alpha mask for one input. useMask comes from the checkbox,
// alphaSource from the mask field (file or folder, may be empty), and
// inputHasAlpha says if the picture being converted already has transparent
// pixels. Returns false only when a mask chosen by the user cannot be used.
bool ChooseAlphaMaskFor(const std::string& input, bool useMask, const std::string& alphaSource,
                        bool inputHasAlpha, std::string& maskFile, std::string& note,
                        std::string& error)
{
    maskFile.clear();
    note.clear();
    if (!useMask) return true;
    if (inputHasAlpha) {
        note = "Alpha mask not needed: the image already has transparency";
        return true;
    }
    if (!alphaSource.empty()) {
        if (!ResolveAlphaMaskFor(input, alphaSource, maskFile, error)) return false;
        return true;
    }
    if (ResolveDefaultAlphaMaskFor(input, maskFile)) {
        note = "Default alpha mask applied from AlphaMasks folder";
        return true;
    }
    note = "No alpha mask found (looked in AlphaMasks next to the input and next to DDSConv.exe)";
    return true;
}

struct UpscaleOutcome {
    bool success = false;
    std::string tempPath;
    std::string note;
    std::string error;
};

enum class UpscaleChoice {
    None,
    Gemini,
    Upscayl
};

UpscaleChoice GetUpscaleChoice(HWND hParent)
{
    if (GetCheck(hParent, IDC_CHK_UPSCAYL)) return UpscaleChoice::Upscayl;
    if (GetCheck(hParent, IDC_CHK_UPSCALE)) return UpscaleChoice::Gemini;
    return UpscaleChoice::None;
}

std::string SelectedUpscaylModel()
{
    if (g_upscaylModels.empty()) return "";
    int sel = static_cast<int>(SendMessageA(g_hComboUpscayl, CB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(g_upscaylModels.size())) sel = 0;
    return g_upscaylModels[static_cast<size_t>(sel)].id;
}

bool UpscaylUpscaleAvailableCheck(HWND hParent)
{
    std::string error;
    if (UpscaylAvailable(&error)) return true;
    MessageBoxA(hParent, error.c_str(), "Built-in AI Upscale Not Available",
                MB_ICONWARNING | MB_OK);
    return false;
}

std::string TempFilePath(const char* prefix, const char* ext)
{
    char tempDir[MAX_PATH] = { 0 };
    DWORD tempLen = GetTempPathA(MAX_PATH, tempDir);
    static int counter = 0;
    ++counter;
    char name[128];
    snprintf(name, sizeof(name), "%s_%lu_%d%s", prefix,
             static_cast<unsigned long>(GetCurrentProcessId()), counter, ext);
    return JoinPath(tempLen > 0 ? std::string(tempDir) : std::string("."), name);
}

// Upscales the decoded input image with the bundled Upscayl engine and writes
// the result to a temporary PNG file.
bool UpscaleWithLocalAi(HWND hParent, const std::string& input, const DdsPreviewImage& source,
                        const std::string& modelId, UpscaleOutcome& out)
{
    out = UpscaleOutcome();
    if (modelId.empty()) {
        out.error = "no Upscayl model is selected";
        return false;
    }
    std::vector<unsigned char> png;
    if (!EncodePngRgba(source.rgba.data(), source.width, source.height, png)) {
        out.error = "could not prepare the image for the built-in upscaler";
        return false;
    }

    std::string tempIn = TempFilePath("ddsconv_upscayl_in", ".png");
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, tempIn.c_str(), "wb") != 0) file = nullptr;
#else
    file = fopen(tempIn.c_str(), "wb");
#endif
    if (!file) {
        out.error = "could not write a temporary input image";
        return false;
    }
    size_t written = fwrite(png.data(), 1, png.size(), file);
    fclose(file);
    if (written != png.size()) {
        DeleteFileA(tempIn.c_str());
        out.error = "could not write a temporary input image";
        return false;
    }

    out.tempPath = TempFilePath("ddsconv_upscayl_out", ".png");
    SetWindowTextA(g_hLblStatus, ("Upscaling " + GetFileNameOnly(input)
        + " with the built-in AI upscaler...").c_str());
    UpdateWindow(hParent);
    HCURSOR oldCursor = SetCursor(LoadCursorA(nullptr, IDC_WAIT));

    std::string log;
    std::string error;
    bool ok = RunUpscayl(tempIn, out.tempPath, modelId, log, error);
    SetCursor(oldCursor);
    DeleteFileA(tempIn.c_str());
    if (!ok) {
        DeleteFileA(out.tempPath.c_str());
        out.tempPath.clear();
        out.error = error.empty() ? "Upscayl upscale failed" : error;
        return false;
    }

    out.note = "Upscaled with Upscayl (" + modelId + ", 4x)";
    out.success = true;
    return true;
}

bool GeminiUpscaleAvailableCheck(HWND hParent, std::string& apiKey)
{
    apiKey = TrimStr(GetWindowTextStr(g_hEditKey));
    if (apiKey.empty()) {
        MessageBoxA(hParent,
            "Upscale with Gemini is checked, but no Gemini API key is entered.\n\n"
            "1. Click Get API Key (opens Google AI Studio in your browser).\n"
            "2. Sign in and click Create API key.\n"
            "3. Copy the key (it starts with AIza) and paste it into the Gemini API key box.",
            "Gemini API Key Needed", MB_ICONWARNING | MB_OK);
        return false;
    }
    SaveGeminiApiKey(apiKey);
    return true;
}

// Sends the decoded input image to Gemini and writes the returned image to a
// temporary PNG file. On success outcome holds the temp file path and a note.
bool UpscaleWithGemini(HWND hParent, const std::string& input, const DdsPreviewImage& source,
                       const std::string& apiKey, UpscaleOutcome& out)
{
    out = UpscaleOutcome();
    std::vector<unsigned char> png;
    if (!EncodePngRgba(source.rgba.data(), source.width, source.height, png)) {
        out.error = "could not prepare the image for Gemini";
        return false;
    }

    SetWindowTextA(g_hLblStatus, ("Upscaling " + GetFileNameOnly(input)
        + " with Gemini. This can take up to a minute...").c_str());
    UpdateWindow(hParent);
    HCURSOR oldCursor = SetCursor(LoadCursorA(nullptr, IDC_WAIT));

    GeminiUpscaleResult result;
    bool ok = UpscaleImageWithGemini(png.data(), png.size(), source.width, source.height,
                                     apiKey, LoadUpscaleInstructions(), &result);
    SetCursor(oldCursor);
    if (!ok) {
        out.error = result.error.empty() ? "Gemini upscale failed" : result.error;
        return false;
    }

    char tempDir[MAX_PATH] = { 0 };
    DWORD tempLen = GetTempPathA(MAX_PATH, tempDir);
    static int counter = 0;
    ++counter;
    char name[96];
    snprintf(name, sizeof(name), "ddsconv_upscale_%lu_%d.png",
             static_cast<unsigned long>(GetCurrentProcessId()), counter);
    out.tempPath = JoinPath(tempLen > 0 ? std::string(tempDir) : std::string("."), name);

    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, out.tempPath.c_str(), "wb") != 0) file = nullptr;
#else
    file = fopen(out.tempPath.c_str(), "wb");
#endif
    if (!file) {
        out.error = "could not write a temporary upscaled image file";
        out.tempPath.clear();
        return false;
    }
    size_t written = fwrite(result.imageBytes.data(), 1, result.imageBytes.size(), file);
    fclose(file);
    if (written != result.imageBytes.size()) {
        DeleteFileA(out.tempPath.c_str());
        out.tempPath.clear();
        out.error = "could not write the upscaled image file";
        return false;
    }

    out.note = "Upscaled with Gemini (" + result.model + ")";
    out.success = true;
    return true;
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
                         const DdsConversionReport& report, const std::string& note = "")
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
    if (!report.alphaMask.empty()) {
        line += "       " + report.alphaMask + "\r\n";
    }
    if (!note.empty()) {
        line += "       " + note + "\r\n";
    }
    if (!report.repairs.empty()) {
        line += "       auto-repaired: " + ReplaceNewlines(report.repairs, "; ") + "\r\n";
    }
    return line;
}

std::string BuildSingleSummary(const std::string& input, const std::string& output,
                               const DdsConversionReport& report, const std::string& note = "")
{
    if (!report.success) {
        return "Could not convert:\n" + input + "\n\nReason: " + report.error;
    }
    std::string text = "Converted:\n" + input + "\n->\n" + output + "\n\n";
    text += "Output: " + report.outputFormat + ", " + IntToStr(report.width) + "x" + IntToStr(report.height);
    if (report.mipCount > 0) text += ", " + IntToStr(report.mipCount) + " mip levels";
    if (report.alpha) text += ", alpha channel";
    if (!report.alphaMask.empty()) text += "\n\n" + report.alphaMask;
    if (!note.empty()) text += "\n\n" + note;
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
        std::string suggested = SuggestedOutputPath(g_inputs[0], CurrentOutputFormat(),
                                                    GetCheck(g_hMainWnd, IDC_CHK_TGAEXT));
        g_lastSuggestedOutput = suggested;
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
    std::string suggested = SuggestedOutputPath(g_inputs[0], CurrentOutputFormat(),
                                                GetCheck(g_hMainWnd, IDC_CHK_TGAEXT));
    g_lastSuggestedOutput = suggested;
    SetWindowTextA(g_hEditOutput, suggested.c_str());
}

// Refreshes the suggested output file after the .tga name checkbox changes.
// A path typed by the user is left alone.
void OnTgaExtChanged()
{
    if (g_inputs.empty() || g_batchMode || g_inputs.size() > 1) return;
    std::string current = GetWindowTextStr(g_hEditOutput);
    if (!current.empty() && current != g_lastSuggestedOutput) return;
    std::string suggested = SuggestedOutputPath(g_inputs[0], CurrentOutputFormat(),
                                                GetCheck(g_hMainWnd, IDC_CHK_TGAEXT));
    g_lastSuggestedOutput = suggested;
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

void OnBrowseAlphaFile(HWND hParent)
{
    char fileBuf[MAX_PATH] = { 0 };
    std::string current = GetWindowTextStr(g_hEditAlpha);
    if (!current.empty() && current.size() < sizeof(fileBuf)) {
        memcpy(fileBuf, current.c_str(), current.size() + 1);
    }
    OPENFILENAMEA ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hParent;
    ofn.lpstrFilter =
        "Alpha Mask (*.ddt;*.dds;*.tga;*.png;*.bmp;*.jpg;*.jpeg)\0*.ddt;*.dds;*.tga;*.png;*.bmp;*.jpg;*.jpeg\0"
        "All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(sizeof(fileBuf));
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameA(&ofn)) {
        SetWindowTextA(g_hEditAlpha, fileBuf);
    }
}

void OnBrowseAlphaFolder(HWND hParent)
{
    char folderPath[MAX_PATH] = { 0 };
    BROWSEINFOA bi{};
    bi.hwndOwner = hParent;
    bi.lpszTitle = "Select a folder with the original textures or alpha masks (same file names):";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderA(&bi);
    if (!pidl) return;
    bool gotPath = (SHGetPathFromIDListA(pidl, folderPath) != FALSE);
    CoTaskMemFree(pidl);
    if (gotPath && folderPath[0] != '\0') {
        SetWindowTextA(g_hEditAlpha, folderPath);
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

// Converts one input with the current checkbox settings. Extra messages for
// the log go to note.
void ConvertOne(HWND hParent, const std::string& input, const std::string& output,
                DdsOutputFormat requested, bool useMask, UpscaleChoice upscale,
                const std::string& alphaSource, const std::string& apiKey,
                const std::string& upscaylModel,
                DdsConversionReport& report, std::string& note)
{
    report = DdsConversionReport();
    note.clear();

    DdsPreviewImage probe;
    if (!DecodeDdsPreview(input.c_str(), &probe, nullptr)) {
        // Let the converter report the exact reason.
        ConvertDdsTexture(input.c_str(), output.c_str(), requested, &report, nullptr);
        return;
    }

    // Decide the output format from the original input, not from the temporary
    // upscaled PNG. A DDT input must still become TGA (not DDT) with Auto.
    const DdsOutputFormat effective = ResolveDdsOutputFormat(input.c_str(), requested);
    const bool upscaleThis = upscale != UpscaleChoice::None;
    if (upscaleThis && upscale == UpscaleChoice::Gemini && apiKey.empty()) {
        report.success = false;
        report.error = "Upscale with Gemini is checked but no Gemini API key is entered";
        return;
    }
    if (upscaleThis && upscale == UpscaleChoice::Upscayl && upscaylModel.empty()) {
        std::string uerr;
        report.success = false;
        report.error = UpscaylAvailable(&uerr) ? "no Upscayl model is selected" : uerr;
        return;
    }

    std::string maskFile;
    std::string maskNote;
    std::string maskError;
    // An upscaled image comes back opaque, so it needs a mask even when the
    // input image had transparency.
    const bool inputHasAlpha = upscaleThis ? false : probe.alpha;
    if (!ChooseAlphaMaskFor(input, useMask, alphaSource, inputHasAlpha, maskFile, maskNote, maskError)) {
        report.success = false;
        report.error = maskError;
        return;
    }

    if (upscaleThis) {
        UpscaleOutcome out;
        bool upscaled = (upscale == UpscaleChoice::Gemini)
            ? UpscaleWithGemini(hParent, input, probe, apiKey, out)
            : UpscaleWithLocalAi(hParent, input, probe, upscaylModel, out);
        if (!upscaled) {
            report.success = false;
            report.error = out.error;
            return;
        }
        ConvertDdsTexture(out.tempPath.c_str(), output.c_str(), effective, &report,
                          maskFile.empty() ? nullptr : maskFile.c_str());
        DeleteFileA(out.tempPath.c_str());
        note = out.note;
        if (!maskNote.empty()) note += "; " + maskNote;
        return;
    }

    ConvertDdsTexture(input.c_str(), output.c_str(), requested, &report,
                      maskFile.empty() ? nullptr : maskFile.c_str());
    note = maskNote;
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

    const bool useMask = GetCheck(hParent, IDC_CHK_ALPHA);
    const bool addTgaExt = GetCheck(hParent, IDC_CHK_TGAEXT);
    const UpscaleChoice upscale = GetUpscaleChoice(hParent);
    std::string alphaSource = TrimStr(GetWindowTextStr(g_hEditAlpha));
    std::string apiKey = TrimStr(GetWindowTextStr(g_hEditKey));
    std::string upscaylModel;
    if (upscale == UpscaleChoice::Gemini) {
        if (!GeminiUpscaleAvailableCheck(hParent, apiKey)) return;
    }
    else {
        if (!apiKey.empty()) SaveGeminiApiKey(apiKey);
        if (upscale == UpscaleChoice::Upscayl) {
            if (!UpscaylUpscaleAvailableCheck(hParent)) return;
            upscaylModel = SelectedUpscaylModel();
        }
    }

    if (!g_batchMode && g_inputs.size() == 1) {
        const std::string& input = g_inputs[0];
        std::string output = outField;
        SetWindowTextA(g_hLblStatus, ("Converting " + GetFileNameOnly(input) + "...").c_str());
        UpdateWindow(hParent);

        DdsConversionReport report;
        std::string note;
        ConvertOne(hParent, input, output, requested, useMask, upscale, alphaSource, apiKey,
                   upscaylModel, report, note);

        SetWindowTextA(g_hEditLog, BuildLogLine(input, output, report, note).c_str());
        if (report.success) {
            SetWindowTextA(g_hLblStatus, "Conversion complete.");
        }
        else {
            SetWindowTextA(g_hLblStatus, "Conversion failed. See the log and error dialog.");
        }
        std::string summary = BuildSingleSummary(input, output, report, note);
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
            OutputFileNameFor(input, effective, addTgaExt));

        char progress[320];
        snprintf(progress, sizeof(progress), "Converting %zu / %zu: %s...",
                 i + 1, g_inputs.size(), GetFileNameOnly(input).c_str());
        SetWindowTextA(g_hLblStatus, progress);
        UpdateWindow(hParent);

        DdsConversionReport report;
        std::string note;
        ConvertOne(hParent, input, output, effective, useMask, upscale, alphaSource, apiKey,
                   upscaylModel, report, note);
        log += BuildLogLine(input, output, report, note);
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

void OnGetApiKey(HWND hParent)
{
    ShellExecuteA(nullptr, "open", "https://aistudio.google.com/apikey", nullptr, nullptr,
                  SW_SHOWNORMAL);
    MessageBoxA(hParent,
        "Google AI Studio is open in your browser.\n\n"
        "1. Sign in with your Google account.\n"
        "2. Click Create API key (or Get API key).\n"
        "3. Copy the key. It starts with AIza.\n"
        "4. Paste it into the Gemini API key box.\n\n"
        "DDSConv saves the key in gemini_key.txt next to DDSConv.exe.",
        "Get a Gemini API Key", MB_ICONINFORMATION | MB_OK);
}

void OnGeminiHelp(HWND hParent)
{
    MessageBoxA(hParent,
        "Gemini upscale setup:\n\n"
        "1. Open https://aistudio.google.com/apikey (the Get API Key button opens it).\n"
        "2. Sign in with a Google account and accept the terms.\n"
        "3. Click Create API key. Google creates or picks a Google Cloud project for you.\n"
        "   You do not need to make an app or enable extra permissions by hand.\n"
        "4. Copy the key (it starts with AIza) and paste it into the Gemini API key box.\n"
        "5. Tick Upscale images with Gemini and press Preview or Convert.\n\n"
        "The key is stored in gemini_key.txt next to DDSConv.exe. Keep it private.\n"
        "Gemini image output needs quota from a free or paid AI Studio project. If you get\n"
        "a 429 or 403 error, check quota and billing in Google AI Studio.\n\n"
        "Model: DDSConv tries gemini-2.5-flash-image, gemini-2.5-flash-image-preview,\n"
        "gemini-3-pro-image and gemini-3-pro-image-preview. If one model is out of\n"
        "quota, the next model is tried. The error message says which model failed.\n"
        "Free API keys often have no quota for the Pro models. To use another model,\n"
        "put its name in gemini_model.txt next to DDSConv.exe.\n\n"
        "Prompt: DDSConv reads AGENTS.md next to DDSConv.exe. Edit or replace it to change\n"
        "the upscale instructions. If the file is missing, the built-in prompt is used.\n\n"
        "No Gemini quota? Tick the built-in AI (Upscayl) box instead. It upscales 4x\n"
        "on your PC with no internet and no key.",
        "Gemini Upscale Help", MB_ICONINFORMATION | MB_OK);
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
        "Transparency is shown on a checkerboard.\n"
        "File names: tick 'Add .tga to DDT names' to save internals.tga as\n"
        "internals.tga.ddt instead of internals.ddt.\n"
        "Alpha Mask: tick the alpha mask checkbox to let DDSConv decide when a mask\n"
        "is needed. If an editor or upscaler drops the alpha channel, set Mask File or\n"
        "Mask Folder to the original DDT or image. Leave the field empty to use an\n"
        "AlphaMasks folder next to the input or next to DDSConv.exe.\n"
        "DDSConv applies its alpha to the upscaled image and resizes it to match.\n"
        "Gemini Upscale: tick the box to upscale images before converting.\n"
        "The prompt comes from AGENTS.md next to DDSConv.exe. A Gemini API key from\n"
        "https://aistudio.google.com/apikey is required.\n"
        "Built-in AI Upscale: tick the Upscayl box to upscale images 4x on your own PC.\n"
        "It needs no internet and no key. The engine and models are built into\n"
        "DDSConv.exe. The first use unpacks them to your local app data folder.\n"
        "Credits: Upscayl (AGPL-3.0) and Real-ESRGAN (BSD-3).\n"
        "Preview: click the image in the preview window to open it at full size.\n\n"
        "Automatic repair for DDT output:\n"
        "- Resizes images that are not a power of two to the nearest power of two.\n"
        "- Reduces images above 4096 pixels to 4096 pixels.\n"
        "- Rounds images below 4x4 up to 4x4, the size of one DXT block.\n"
        "- Picks DXT1 for opaque images and DXT5 when transparency is present.\n"
        "- Rebuilds the full mip chain that the Startopia engine expects.\n"
        "- Re-encodes non-DXT1/5 DDS pixels into DXT1 or DXT5.\n"
        "- Drops an empty or solid alpha channel so the image stays visible.\n"
        "- If an editor exported a solid white color with the real texture in alpha,\n"
        "  rebuilds the color from the alpha channel.\n"
        "- The preview window shows an orange warning banner when the image has\n"
        "  no transparency, so lost alpha is easy to spot before converting.\n\n"
        "The conversion log lists every change the app made to each file.\n\n"
        "License: Freeware. No warranty, use at your own risk.",
        "About DDSConv", MB_ICONINFORMATION | MB_OK);
}

void SetCtrlFont(HWND ctrl)
{
    if (ctrl && g_hFont) SendMessageA(ctrl, WM_SETFONT, reinterpret_cast<WPARAM>(g_hFont), TRUE);
}

struct FullSizeState {
    std::shared_ptr<std::vector<unsigned char>> bgra;
    int width = 0;
    int height = 0;
    int scrollX = 0;
    int scrollY = 0;
};

FullSizeState* FullSizeStateOf(HWND hWnd)
{
    return reinterpret_cast<FullSizeState*>(GetWindowLongPtrA(hWnd, GWLP_USERDATA));
}

void UpdateFullSizeScrollBars(HWND hWnd, FullSizeState* state)
{
    RECT rc;
    GetClientRect(hWnd, &rc);
    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = state->width > 0 ? state->width - 1 : 0;
    si.nPage = static_cast<UINT>(rc.right > 0 ? rc.right : 1);
    si.nPos = state->scrollX;
    SetScrollInfo(hWnd, SB_HORZ, &si, TRUE);
    si.nMax = state->height > 0 ? state->height - 1 : 0;
    si.nPage = static_cast<UINT>(rc.bottom > 0 ? rc.bottom : 1);
    si.nPos = state->scrollY;
    SetScrollInfo(hWnd, SB_VERT, &si, TRUE);
}

LRESULT CALLBACK FullSizeWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);
        HBRUSH back = CreateSolidBrush(RGB(48, 48, 48));
        FillRect(hdc, &rc, back);
        DeleteObject(back);

        FullSizeState* state = FullSizeStateOf(hWnd);
        if (state && state->bgra && !state->bgra->empty()
            && state->width > 0 && state->height > 0) {
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = state->width;
            bmi.bmiHeader.biHeight = -state->height;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            SetDIBitsToDevice(hdc, -state->scrollX, -state->scrollY,
                              static_cast<DWORD>(state->width), static_cast<DWORD>(state->height),
                              0, 0, 0, static_cast<UINT>(state->height),
                              state->bgra->data(), &bmi, DIB_RGB_COLORS);
        }
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_HSCROLL:
    case WM_VSCROLL: {
        FullSizeState* state = FullSizeStateOf(hWnd);
        if (!state) return 0;
        RECT rc;
        GetClientRect(hWnd, &rc);
        int* pos = (msg == WM_HSCROLL) ? &state->scrollX : &state->scrollY;
        const int page = (msg == WM_HSCROLL) ? rc.right : rc.bottom;
        const int total = (msg == WM_HSCROLL) ? state->width : state->height;
        const int old = *pos;
        switch (LOWORD(wParam)) {
        case SB_LINELEFT: *pos -= 32; break;
        case SB_LINERIGHT: *pos += 32; break;
        case SB_PAGELEFT: *pos -= page; break;
        case SB_PAGERIGHT: *pos += page; break;
        case SB_LEFT: *pos = 0; break;
        case SB_RIGHT: *pos = total; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: {
            SCROLLINFO si{};
            si.cbSize = sizeof(si);
            si.fMask = SIF_TRACKPOS;
            if (GetScrollInfo(hWnd, msg == WM_HSCROLL ? SB_HORZ : SB_VERT, &si)) {
                *pos = si.nTrackPos;
            }
            break;
        }
        default:
            break;
        }
        if (*pos > total - page) *pos = total - page;
        if (*pos < 0) *pos = 0;
        if (*pos != old) {
            UpdateFullSizeScrollBars(hWnd, state);
            InvalidateRect(hWnd, nullptr, TRUE);
        }
        return 0;
    }

    case WM_DESTROY: {
        FullSizeState* state = FullSizeStateOf(hWnd);
        if (state) {
            delete state;
            SetWindowLongPtrA(hWnd, GWLP_USERDATA, 0);
        }
        return 0;
    }

    default:
        return DefWindowProcA(hWnd, msg, wParam, lParam);
    }
}

void OpenFullSizeWindow(HWND owner, const std::shared_ptr<std::vector<unsigned char>>& bgra,
                        int width, int height, const std::string& title)
{
    if (!bgra || bgra->empty() || width <= 0 || height <= 0) return;

    RECT work = { 0, 0, 1024, 768 };
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    if (mon && GetMonitorInfoA(mon, &mi)) work = mi.rcWork;
    const int workW = work.right - work.left;
    const int workH = work.bottom - work.top;
    int maxW = workW - 40;
    if (maxW < 200) maxW = 200;
    int maxH = workH - 80;
    if (maxH < 200) maxH = 200;

    const int clientW = (width < maxW) ? width : maxW;
    const int clientH = (height < maxH) ? height : maxH;
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    if (width > clientW) style |= WS_HSCROLL;
    if (height > clientH) style |= WS_VSCROLL;
    RECT rc = { 0, 0, clientW, clientH };
    AdjustWindowRect(&rc, style, FALSE);
    const int wndW = rc.right - rc.left;
    const int wndH = rc.bottom - rc.top;
    int x = work.left + (workW - wndW) / 2;
    int y = work.top + (workH - wndH) / 2;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;

    HINSTANCE instance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrA(owner, GWLP_HINSTANCE));
    HWND hWnd = CreateWindowExA(WS_EX_CLIENTEDGE, kFullSizeClassName, title.c_str(), style,
                                x, y, wndW, wndH, owner, nullptr, instance, nullptr);
    if (!hWnd) return;
    FullSizeState* state = new FullSizeState();
    state->bgra = bgra;
    state->width = width;
    state->height = height;
    SetWindowLongPtrA(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    UpdateFullSizeScrollBars(hWnd, state);
    ShowWindow(hWnd, SW_SHOW);
    SetForegroundWindow(hWnd);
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

        int topOffset = 0;
        if (state && !state->warning.empty()) {
            RECT textRc = rc;
            textRc.left += 12;
            textRc.right -= 12;
            textRc.top = 8;
            textRc.bottom = rc.bottom;
            HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, g_hFont));
            DrawTextA(hdc, state->warning.c_str(), -1, &textRc,
                      DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
            int bannerH = (textRc.bottom - textRc.top) + 16;
            if (bannerH < 34) bannerH = 34;
            RECT banner = { 0, 0, rc.right, bannerH };
            HBRUSH warnBrush = CreateSolidBrush(RGB(178, 88, 0));
            FillRect(hdc, &banner, warnBrush);
            DeleteObject(warnBrush);
            textRc.left = 12;
            textRc.right = rc.right - 12;
            textRc.top = 8;
            textRc.bottom = bannerH - 8;
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));
            DrawTextA(hdc, state->warning.c_str(), -1, &textRc,
                      DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(hdc, oldFont);
            topOffset = bannerH;
        }

        if (state && state->width > 0 && state->height > 0 && state->bgra && !state->bgra->empty()) {
            const int margin = 10;
            int availW = rc.right - rc.left - margin * 2;
            int availH = rc.bottom - rc.top - topOffset - margin * 2;
            if (availW > 0 && availH > 0) {
                double scaleX = static_cast<double>(availW) / state->width;
                double scaleY = static_cast<double>(availH) / state->height;
                double scale = (scaleX < scaleY) ? scaleX : scaleY;
                int drawW = static_cast<int>(state->width * scale + 0.5);
                int drawH = static_cast<int>(state->height * scale + 0.5);
                if (drawW < 1) drawW = 1;
                if (drawH < 1) drawH = 1;
                int drawX = (rc.right - rc.left - drawW) / 2;
                int drawY = topOffset + (rc.bottom - rc.top - topOffset - drawH) / 2;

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
                              state->bgra->data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
            }
        }
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_LBUTTONUP: {
        PreviewState* state = PreviewStateOf(hWnd);
        if (state && state->bgra && !state->bgra->empty() && state->width > 0 && state->height > 0) {
            std::string title = "Full Size - " + state->title + " (" + IntToStr(state->width)
                + "x" + IntToStr(state->height) + ")";
            OpenFullSizeWindow(hWnd, state->bgra, state->width, state->height, title);
        }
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

    const bool useMask = GetCheck(hParent, IDC_CHK_ALPHA);
    const UpscaleChoice upscale = GetUpscaleChoice(hParent);
    const bool useUpscale = upscale != UpscaleChoice::None;
    std::string alphaSource = TrimStr(GetWindowTextStr(g_hEditAlpha));
    std::string apiKey;
    std::string upscaylModel;
    if (upscale == UpscaleChoice::Gemini) {
        if (!GeminiUpscaleAvailableCheck(hParent, apiKey)) {
            SetWindowTextA(g_hLblStatus, "Preview cancelled: no Gemini API key.");
            return;
        }
    }
    else if (upscale == UpscaleChoice::Upscayl) {
        if (!UpscaylUpscaleAvailableCheck(hParent)) {
            SetWindowTextA(g_hLblStatus, "Preview cancelled: built-in AI upscaler not available.");
            return;
        }
        upscaylModel = SelectedUpscaylModel();
    }

    DdsPreviewImage probe;
    if (!DecodeDdsPreview(input.c_str(), &probe, nullptr)) {
        SetWindowTextA(g_hLblStatus, "Preview failed.");
        std::string text = "Could not make a preview of:\n" + input
            + "\n\nThe file is not a readable image or DXT/DDT texture.";
        MessageBoxA(hParent, text.c_str(), "Preview Failed", MB_ICONWARNING | MB_OK);
        return;
    }

    std::string maskFile;
    std::string maskNote;
    std::string maskError;
    // An upscaled image comes back opaque, so it needs a mask even when the
    // input image had transparency.
    const bool inputHasAlpha = useUpscale ? false : probe.alpha;
    if (!ChooseAlphaMaskFor(input, useMask, alphaSource, inputHasAlpha, maskFile, maskNote, maskError)) {
        SetWindowTextA(g_hLblStatus, "Preview failed.");
        MessageBoxA(hParent, ("Could not find the alpha mask:\n" + maskError).c_str(),
                    "Alpha Mask", MB_ICONWARNING | MB_OK);
        return;
    }

    DdsPreviewImage image;
    if (useUpscale) {
        UpscaleOutcome out;
        bool ok = (upscale == UpscaleChoice::Gemini)
            ? UpscaleWithGemini(hParent, input, probe, apiKey, out)
            : UpscaleWithLocalAi(hParent, input, probe, upscaylModel, out);
        const char* tool = (upscale == UpscaleChoice::Gemini) ? "Gemini" : "built-in AI";
        if (!ok) {
            SetWindowTextA(g_hLblStatus, (std::string("Preview failed: ") + tool + " upscale failed.").c_str());
            MessageBoxA(hParent, (std::string(tool) + " upscale failed:\n\n" + out.error).c_str(),
                        "Upscale Failed", MB_ICONWARNING | MB_OK);
            return;
        }
        bool decoded = DecodeDdsPreview(out.tempPath.c_str(), &image,
                                        maskFile.empty() ? nullptr : maskFile.c_str());
        DeleteFileA(out.tempPath.c_str());
        if (!decoded) {
            SetWindowTextA(g_hLblStatus, "Preview failed.");
            MessageBoxA(hParent, (std::string(tool) + " returned an image that could not be read.").c_str(),
                        "Preview Failed", MB_ICONWARNING | MB_OK);
            return;
        }
        image.sourceFormat = (upscale == UpscaleChoice::Gemini) ? "Gemini upscale" : "Upscayl upscale";
    }
    else if (!maskFile.empty()) {
        if (!DecodeDdsPreview(input.c_str(), &image, maskFile.c_str())) {
            SetWindowTextA(g_hLblStatus, "Preview failed.");
            MessageBoxA(hParent, "The preview could not be decoded with the alpha mask.",
                        "Preview Failed", MB_ICONWARNING | MB_OK);
            return;
        }
    }
    else {
        image = probe;
    }

    PreviewState* state = new PreviewState();
    state->width = image.width;
    state->height = image.height;
    state->title = GetFileNameOnly(input);
    if (!image.alpha) {
        if (image.alphaMask.empty()) {
            state->warning = "WARNING: No transparency in this image. The output DDT will be DXT1 (opaque). "
                "If alpha was lost (for example after upscaling), set an Alpha Mask from the original texture.";
        }
        else {
            state->warning = "WARNING: No transparency after applying the alpha mask. "
                "Check that the mask texture has transparent pixels. The output DDT will be DXT1 (opaque).";
        }
    }
    state->bgra = std::make_shared<std::vector<unsigned char>>(
        static_cast<size_t>(image.width) * static_cast<size_t>(image.height) * 4);
    std::vector<unsigned char>& bgra = *state->bgra;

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
            bgra[src + 0] = b;
            bgra[src + 1] = g;
            bgra[src + 2] = r;
            bgra[src + 3] = 255;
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
    else caption += ", WARNING: no transparency";
    if (!image.alphaMask.empty()) caption += ", " + image.alphaMask;
    if (g_batchMode && g_inputs.size() > 1) caption += "; first of " + IntToStr(static_cast<int>(g_inputs.size())) + " files";
    caption += ")";
    SetWindowTextA(previewHwnd, caption.c_str());
    ShowWindow(previewHwnd, SW_SHOW);
    SetForegroundWindow(previewHwnd);

    std::string status = "Preview: " + GetFileNameOnly(input) + " (" + IntToStr(image.width) + "x"
        + IntToStr(image.height) + ", " + image.sourceFormat + ")";
    if (!image.alphaMask.empty()) status += " - " + image.alphaMask;
    if (!image.alpha) status += " - WARNING: no transparency";
    if (!maskNote.empty()) status += " - " + maskNote;
    if (!image.repairs.empty()) status += " - " + ReplaceNewlines(image.repairs, "; ");
    SetWindowTextA(g_hLblStatus, status.c_str());
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE: {
        g_hMainWnd = hWnd;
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
            16, 132, 648, 90, hWnd, nullptr, nullptr, nullptr);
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
        g_hChkTgaExt = CreateWindowA("BUTTON", "Add .tga to DDT names (internals.tga becomes internals.tga.ddt)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            30, 196, 620, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_TGAEXT)), nullptr, nullptr);

        HWND hAlphaGroup = CreateWindowA("BUTTON", "Alpha Mask", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            16, 228, 648, 90, hWnd, nullptr, nullptr, nullptr);
        g_hChkAlpha = CreateWindowA("BUTTON", "Auto-apply an alpha mask when the image has no transparency",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            30, 246, 620, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_ALPHA)), nullptr, nullptr);
        SendMessageA(g_hChkAlpha, BM_SETCHECK, BST_CHECKED, 0);
        g_hEditAlpha = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            30, 268, 420, 24, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_ALPHA)), nullptr, nullptr);
        HWND hBtnAlphaFile = CreateWindowA("BUTTON", "Mask File...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            456, 267, 88, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_ALPHA_FILE)), nullptr, nullptr);
        HWND hBtnAlphaFolder = CreateWindowA("BUTTON", "Mask Folder...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            550, 267, 100, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_ALPHA_FOLDER)), nullptr, nullptr);
        HWND hAlphaHint = CreateWindowA("STATIC",
            "Mask file or folder. Leave empty to look in an AlphaMasks folder next to the input or DDSConv.exe.",
            WS_CHILD | WS_VISIBLE, 30, 296, 620, 16, hWnd, nullptr, nullptr, nullptr);

        HWND hUpscaleGroup = CreateWindowA("BUTTON", "AI Upscale", WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
            16, 324, 648, 112, hWnd, nullptr, nullptr, nullptr);
        g_hChkUpscayl = CreateWindowA("BUTTON", "Upscale images with the built-in AI (Upscayl, 4x, works offline)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            30, 342, 415, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_UPSCAYL)), nullptr, nullptr);
        HWND hLblModel = CreateWindowA("STATIC", "Model:", WS_CHILD | WS_VISIBLE,
            452, 346, 46, 18, hWnd, nullptr, nullptr, nullptr);
        g_hComboUpscayl = CreateWindowA("COMBOBOX", "", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
            500, 340, 150, 150, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_COMBO_UPSCAYL)), nullptr, nullptr);
        g_hChkUpscale = CreateWindowA("BUTTON", "Upscale images with Gemini (cloud AI, needs an API key)",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            30, 364, 620, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CHK_UPSCALE)), nullptr, nullptr);
        HWND hLblKey = CreateWindowA("STATIC", "Gemini API key:", WS_CHILD | WS_VISIBLE,
            30, 390, 90, 18, hWnd, nullptr, nullptr, nullptr);
        g_hEditKey = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_PASSWORD,
            122, 386, 318, 24, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_KEY)), nullptr, nullptr);
        HWND hBtnGetKey = CreateWindowA("BUTTON", "Get API Key...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            448, 385, 100, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_GETKEY)), nullptr, nullptr);
        HWND hBtnKeyHelp = CreateWindowA("BUTTON", "Help...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            554, 385, 96, 26, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_KEYHELP)), nullptr, nullptr);
        HWND hUpscaleHint = CreateWindowA("STATIC",
            "Built-in AI is part of DDSConv.exe (unpacks on first use). Gemini reads AGENTS.md and needs an API key.",
            WS_CHILD | WS_VISIBLE, 30, 412, 620, 16, hWnd, nullptr, nullptr, nullptr);

        HWND hLblLog = CreateWindowA("STATIC", "Conversion log:", WS_CHILD | WS_VISIBLE,
            16, 442, 300, 20, hWnd, nullptr, nullptr, nullptr);
        g_hEditLog = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | ES_NOHIDESEL,
            16, 460, 648, 122, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_EDIT_LOG)), nullptr, nullptr);
        g_hLblStatus = CreateWindowA("STATIC",
            "Ready. Select files or a folder, or drop them onto this window.",
            WS_CHILD | WS_VISIBLE | SS_ENDELLIPSIS,
            16, 588, 648, 20, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LBL_STATUS)), nullptr, nullptr);

        HWND hBtnPreview = CreateWindowA("BUTTON", "Preview", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            16, 612, 96, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_PREVIEW)), nullptr, nullptr);
        HWND hBtnConvert = CreateWindowA("BUTTON", "Convert", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            432, 612, 96, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_CONVERT)), nullptr, nullptr);
        HWND hBtnAbout = CreateWindowA("BUTTON", "About", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            536, 612, 68, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_ABOUT)), nullptr, nullptr);
        HWND hBtnExit = CreateWindowA("BUTTON", "Exit", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            612, 612, 52, 30, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_BTN_EXIT)), nullptr, nullptr);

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
        SetCtrlFont(g_hChkTgaExt);
        SetCtrlFont(hAlphaGroup);
        SetCtrlFont(g_hChkAlpha);
        SetCtrlFont(g_hEditAlpha);
        SetCtrlFont(hBtnAlphaFile);
        SetCtrlFont(hBtnAlphaFolder);
        SetCtrlFont(hAlphaHint);
        SetCtrlFont(hUpscaleGroup);
        SetCtrlFont(g_hChkUpscayl);
        SetCtrlFont(hLblModel);
        SetCtrlFont(g_hComboUpscayl);
        SetCtrlFont(g_hChkUpscale);
        SetCtrlFont(hLblKey);
        SetCtrlFont(g_hEditKey);
        SetCtrlFont(hBtnGetKey);
        SetCtrlFont(hBtnKeyHelp);
        SetCtrlFont(hUpscaleHint);
        SetCtrlFont(hLblLog);
        SetCtrlFont(g_hEditLog);
        SetCtrlFont(g_hLblStatus);
        SetCtrlFont(hBtnPreview);
        SetCtrlFont(hBtnConvert);
        SetCtrlFont(hBtnAbout);
        SetCtrlFont(hBtnExit);

        g_upscaylModels = ListUpscaylModels();
        for (size_t i = 0; i < g_upscaylModels.size(); ++i) {
            SendMessageA(g_hComboUpscayl, CB_ADDSTRING, 0,
                        reinterpret_cast<LPARAM>(g_upscaylModels[i].label.c_str()));
        }
        if (!g_upscaylModels.empty()) {
            SendMessageA(g_hComboUpscayl, CB_SETCURSEL, 0, 0);
        }

        std::string savedKey = LoadGeminiApiKey();
        if (!savedKey.empty()) {
            SetWindowTextA(g_hEditKey, savedKey.c_str());
        }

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
        else if (id == IDC_BTN_ALPHA_FILE) {
            OnBrowseAlphaFile(hWnd);
        }
        else if (id == IDC_BTN_ALPHA_FOLDER) {
            OnBrowseAlphaFolder(hWnd);
        }
        else if (id == IDC_BTN_PREVIEW) {
            OnPreview(hWnd);
        }
        else if (id == IDC_BTN_CONVERT) {
            OnConvert(hWnd);
        }
        else if (id == IDC_BTN_GETKEY) {
            OnGetApiKey(hWnd);
        }
        else if (id == IDC_BTN_KEYHELP) {
            OnGeminiHelp(hWnd);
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
        else if (id == IDC_CHK_TGAEXT && HIWORD(wParam) == BN_CLICKED) {
            OnTgaExtChanged();
        }
        else if (id == IDC_CHK_UPSCAYL && HIWORD(wParam) == BN_CLICKED) {
            if (GetCheck(hWnd, IDC_CHK_UPSCAYL)) {
                CheckDlgButton(hWnd, IDC_CHK_UPSCALE, BST_UNCHECKED);
            }
        }
        else if (id == IDC_CHK_UPSCALE && HIWORD(wParam) == BN_CLICKED) {
            if (GetCheck(hWnd, IDC_CHK_UPSCALE)) {
                CheckDlgButton(hWnd, IDC_CHK_UPSCAYL, BST_UNCHECKED);
            }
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

    WNDCLASSEXA fullSizeClass{};
    fullSizeClass.cbSize = sizeof(fullSizeClass);
    fullSizeClass.lpfnWndProc = FullSizeWndProc;
    fullSizeClass.hInstance = hInstance;
    fullSizeClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    fullSizeClass.hbrBackground = nullptr;
    fullSizeClass.lpszClassName = kFullSizeClassName;
    fullSizeClass.hIcon = wc.hIcon;
    fullSizeClass.hIconSm = wc.hIconSm;

    if (!RegisterClassExA(&wc) || !RegisterClassExA(&previewClass) || !RegisterClassExA(&fullSizeClass)) {
        CoUninitialize();
        return 1;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, 680, 670 };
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

// UpscaylUpscale.cpp - runs the bundled Upscayl upscaler (upscayl-bin.exe).
// The engine is a separate program started with CreateProcess; it writes a PNG
// that DDSConv then reads back. See https://github.com/upscayl/upscayl and
// https://github.com/upscayl/upscayl-ncnn.

#undef UNICODE
#undef _UNICODE
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

#include "UpscaylUpscale.h"

namespace {

std::string ExeFolder()
{
    char path[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    std::string full(path, len);
    size_t pos = full.find_last_of("\\/");
    return (pos == std::string::npos) ? "" : full.substr(0, pos);
}

bool FileExists(const std::string& path)
{
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesA(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool DirExists(const std::string& path)
{
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesA(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::string EnginePath() { return UpscaylFolder() + "\\upscayl-bin.exe"; }
std::string ModelsFolder() { return UpscaylFolder() + "\\models"; }

std::string ModelLabel(const std::string& id)
{
    std::string out;
    bool startWord = true;
    for (size_t i = 0; i < id.size(); ++i) {
        char c = id[i];
        if (c == '-' || c == '_') {
            out += ' ';
            startWord = true;
            continue;
        }
        if (startWord && c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        startWord = false;
        out += c;
    }
    return out;
}

int ModelRank(const std::string& id)
{
    if (id == "upscayl-standard-4x") return 0;
    if (id == "high-fidelity-4x") return 1;
    if (id == "digital-art-4x") return 2;
    if (id == "upscayl-lite-4x") return 3;
    return 4;
}

std::string QuoteArg(const std::string& text)
{
    std::string out = "\"";
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '"') out += '\\';
        out += text[i];
    }
    out += '"';
    return out;
}

bool ReadTail(const std::string& path, std::string& out, size_t maxBytes)
{
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path.c_str(), "rb") != 0) file = nullptr;
#else
    file = fopen(path.c_str(), "rb");
#endif
    if (!file) return false;
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    if (size < 0) {
        fclose(file);
        return false;
    }
    long start = (static_cast<unsigned long>(size) > maxBytes) ? size - static_cast<long>(maxBytes) : 0;
    fseek(file, start, SEEK_SET);
    out.resize(static_cast<size_t>(size - start));
    size_t got = fread(&out[0], 1, out.size(), file);
    out.resize(got);
    fclose(file);
    return true;
}

std::string TrimText(const std::string& text)
{
    size_t start = 0;
    size_t end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t'
            || text[start] == '\r' || text[start] == '\n')) {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t'
            || text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    return text.substr(start, end - start);
}

} // namespace

std::string UpscaylFolder()
{
    std::string dir = ExeFolder();
    return dir.empty() ? std::string() : dir + "\\Upscayl";
}

std::vector<UpscaylModel> ListUpscaylModels()
{
    std::vector<UpscaylModel> models;
    std::string folder = ModelsFolder();
    if (!DirExists(folder)) return models;

    std::string pattern = folder + "\\*.param";
    WIN32_FIND_DATAA data{};
    HANDLE find = FindFirstFileA(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return models;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string file = data.cFileName;
        size_t dot = file.find_last_of('.');
        if (dot == std::string::npos) continue;
        std::string id = file.substr(0, dot);
        if (id.empty()) continue;
        if (!FileExists(folder + "\\" + id + ".bin")) continue;
        UpscaylModel model;
        model.id = id;
        model.label = ModelLabel(id);
        models.push_back(model);
    } while (FindNextFileA(find, &data));
    FindClose(find);

    std::sort(models.begin(), models.end(), [](const UpscaylModel& a, const UpscaylModel& b) {
        int ra = ModelRank(a.id);
        int rb = ModelRank(b.id);
        if (ra != rb) return ra < rb;
        return a.id < b.id;
    });
    return models;
}

bool UpscaylAvailable(std::string* error)
{
    std::string folder = UpscaylFolder();
    if (folder.empty() || !DirExists(folder)) {
        if (error) {
            *error = "The Upscayl folder was not found next to DDSConv.exe. "
                "Keep the Upscayl folder from the zip next to DDSConv.exe.";
        }
        return false;
    }
    if (!FileExists(EnginePath())) {
        if (error) {
            *error = "The Upscayl engine (upscayl-bin.exe) is missing from:\n" + folder
                + "\n\nCopy the Upscayl folder from the zip next to DDSConv.exe.";
        }
        return false;
    }
    if (ListUpscaylModels().empty()) {
        if (error) {
            *error = "No Upscayl models (.param and .bin files) were found in:\n"
                + ModelsFolder()
                + "\n\nCopy the Upscayl folder from the zip next to DDSConv.exe.";
        }
        return false;
    }
    return true;
}

bool RunUpscayl(const std::string& inputPng, const std::string& outputPng,
                const std::string& modelId, std::string& log, std::string& error)
{
    log.clear();
    error.clear();
    if (!UpscaylAvailable(&error)) return false;

    std::string logPath = outputPng + ".log";
    DeleteFileA(logPath.c_str());
    DeleteFileA(outputPng.c_str());

    std::string command = QuoteArg(EnginePath())
        + " -i " + QuoteArg(inputPng)
        + " -o " + QuoteArg(outputPng)
        + " -m " + QuoteArg(ModelsFolder())
        + " -n " + QuoteArg(modelId)
        + " -s 4 -f png";
    std::vector<char> cmd(command.begin(), command.end());
    cmd.push_back('\0');

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE logHandle = CreateFileA(logPath.c_str(), GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
        FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (logHandle == INVALID_HANDLE_VALUE) {
        error = "could not create a temporary file for the Upscayl log";
        return false;
    }

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = logHandle;
    si.hStdError = logHandle;
    si.hStdInput = nullptr;

    PROCESS_INFORMATION pi{};
    std::string workDir = UpscaylFolder();
    BOOL started = CreateProcessA(EnginePath().c_str(), &cmd[0], nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, workDir.c_str(), &si, &pi);
    DWORD startError = GetLastError();
    CloseHandle(logHandle);
    if (!started) {
        DeleteFileA(logPath.c_str());
        error = "could not start the Upscayl engine (error " + std::to_string(startError) + ")";
        return false;
    }

    DWORD wait = WaitForSingleObject(pi.hProcess, 10u * 60u * 1000u);
    DWORD exitCode = 0;
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        error = "the Upscayl engine took too long and was stopped";
    }
    else {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::string tail;
    ReadTail(logPath, tail, 2000);
    DeleteFileA(logPath.c_str());
    tail = TrimText(tail);
    log = tail;

    if (!error.empty()) return false;

    if (!FileExists(outputPng)) {
        error = "Upscayl did not write an image";
        if (exitCode != 0) error += " (exit code " + std::to_string(exitCode) + ")";
        if (!tail.empty()) error += ":\n" + tail;
        else {
            error += ".\nThe graphics card driver may not support Vulkan, or the model "
                "files could not be loaded.";
        }
        return false;
    }
    if (exitCode != 0) {
        // Some drivers return a non-zero code after writing the image; keep the
        // image when it exists, but report the log as a note.
        return true;
    }
    return true;
}

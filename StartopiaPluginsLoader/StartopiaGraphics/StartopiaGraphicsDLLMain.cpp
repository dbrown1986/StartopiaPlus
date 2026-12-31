#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include "MinHook.h"
#include "LooseImageConverter.h"
#include "StartopiaPluginAPI.h"

// ==============================================================================
// StartopiaGraphics
// ==============================================================================
// Asset overlay for Startopia models and textures.
//
// The game opens its models (.ssm) and compressed textures (.tga.ddt) through
// CreateFileA. This plugin checks for a replacement with the same relative path
// under the overlay folder before it lets the original open run:
//
//   Game asks for:  <Startopia>\data\lab\bench.ssm
//   Overlay checked: <Startopia>\plugins\StartopiaGraphics\assets\Data\lab\bench.ssm
//
// If the replacement exists it is opened instead. If it does not exist, the
// original file is opened and the game runs normally. No engine offsets are
// needed, so the plugin is independent of the game build.
//
// Loose images: when the game asks for <name>.tga.ddt and the overlay has no
// .ddt for it, the plugin looks for <name>.tga, <name>.png or <name>.jpg in
// the overlay. A loose image is converted to the DDT format the game reads
// (a DDS file with DXT1 or DXT5 pixels and a full mip chain) and stored under
// <plugin folder>\StartopiaGraphics\cache\. The engine's own DDT loader then
// loads that file, so this works on every game version.
//
// Models must still be .ssm. See README.md.
// ==============================================================================

struct GraphicsConfig {
    bool enabled = true;
    bool replaceTextures = true;
    bool replaceModels = true;
    bool looseImages = true;
    bool enableLog = true;
};

static GraphicsConfig g_config;
static char      g_iniPath[MAX_PATH * 2]{};
static char      g_logPath[MAX_PATH * 2]{};
static char      g_pluginDir[MAX_PATH * 2]{};
static char      g_gameDir[MAX_PATH * 2]{};
static char      g_assetsDir[MAX_PATH * 2]{};
static char      g_cacheDir[MAX_PATH * 2]{};
static FILE*     g_logFile = nullptr;
static HMODULE   g_hSelfModule = nullptr;
static char      g_status[128] = "loaded";

static bool g_hookInstalled = false;
static bool g_mhInitializedHere = false;
static bool g_convertLockReady = false;
static CRITICAL_SECTION g_convertLock{};
static thread_local bool t_inHook = false;

typedef HANDLE(WINAPI* tCreateFileA)(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes, HANDLE hTemplateFile);

static tCreateFileA g_createFileA = nullptr;

// ------------------------------------------------------------------------------
// Small path and file helpers
// ------------------------------------------------------------------------------

static bool IsSeparator(char c)
{
    return c == '\\' || c == '/';
}

static void NormalizeSlashes(char* path)
{
    for (; *path; ++path) {
        if (*path == '/') *path = '\\';
    }
}

static void EnsureTrailingSlash(char* path, size_t pathSize)
{
    size_t len = strlen(path);
    if (len == 0) return;
    if (!IsSeparator(path[len - 1]) && len + 1 < pathSize) {
        path[len] = '\\';
        path[len + 1] = '\0';
    }
}

static void StripToDirectory(char* path)
{
    char* lastSlash = nullptr;
    for (char* p = path; *p; ++p) {
        if (IsSeparator(*p)) lastSlash = p;
    }
    if (lastSlash) *(lastSlash + 1) = '\0';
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
        StripToDirectory(outDir);
        if (outDir[0]) return;
    }
    GetCurrentDirectoryA(static_cast<DWORD>(outDirSize), outDir);
    EnsureTrailingSlash(outDir, outDirSize);
}

static bool FileExists(const char* path)
{
    DWORD attrs = GetFileAttributesA(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static bool GetFileWriteTime(const char* path, FILETIME* out)
{
    WIN32_FIND_DATAA data{};
    HANDLE hFind = FindFirstFileA(path, &data);
    if (hFind == INVALID_HANDLE_VALUE) return false;
    FindClose(hFind);
    *out = data.ftLastWriteTime;
    return true;
}

static void EnsureDirectoryTree(const char* path)
{
    char tmp[MAX_PATH * 2];
    if (!path || !path[0] || strlen(path) >= sizeof(tmp)) return;
    strcpy(tmp, path);
    NormalizeSlashes(tmp);

    // Remove a trailing slash for the final CreateDirectory call, but keep the
    // slash after a drive root (for example "C:\").
    size_t len = strlen(tmp);
    while (len > 3 && IsSeparator(tmp[len - 1])) tmp[--len] = '\0';

    for (char* p = tmp + 1; *p; ++p) {
        if (IsSeparator(*p)) {
            char saved = *p;
            *p = '\0';
            size_t partLen = strlen(tmp);
            if (partLen > 0 && !(partLen == 2 && tmp[1] == ':') && partLen != 3) {
                CreateDirectoryA(tmp, nullptr);
            }
            *p = saved;
        }
    }
    CreateDirectoryA(tmp, nullptr);
}

// ------------------------------------------------------------------------------
// Configuration and logging
// ------------------------------------------------------------------------------

static bool ParseIniBool(const char* value, bool defaultValue)
{
    if (!value || !value[0]) return defaultValue;
    if (_stricmp(value, "true") == 0 || strcmp(value, "1") == 0 || _stricmp(value, "yes") == 0) return true;
    if (_stricmp(value, "false") == 0 || strcmp(value, "0") == 0 || _stricmp(value, "no") == 0) return false;
    return defaultValue;
}

static void LogGraphics(const char* fmt, ...)
{
    char message[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    if (SP_LogWrite("StartopiaGraphics", "INFO", message)) return;
    if (!g_config.enableLog) return;
    if (!g_logFile && g_logPath[0]) {
        fopen_s(&g_logFile, g_logPath, "a");
    }
    if (!g_logFile) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    fprintf(g_logFile, "[%04d-%02d-%02d %02d:%02d:%02d.%03d] %s",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, message);
    fflush(g_logFile);

    // Keep the log bounded during long sessions with many assets.
    if (ftell(g_logFile) > 1024 * 1024) {
        fclose(g_logFile);
        g_logFile = nullptr;
        remove(g_logPath);
    }
}

static void SetGraphicsStatus(const char* status)
{
    size_t i = 0;
    if (status) {
        for (; status[i] != '\0' && i + 1 < sizeof(g_status); ++i) {
            g_status[i] = status[i];
        }
    }
    g_status[i] = '\0';
    SP_LogSetStatus("StartopiaGraphics", g_status);
}

static bool IsAbsolutePath(const char* path)
{
    if (!path || !path[0]) return false;
    if (isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':') return true;
    return IsSeparator(path[0]) && IsSeparator(path[1]);
}

static bool PluginDirIsGraphicsFolder()
{
    char trimmed[MAX_PATH * 2];
    strcpy(trimmed, g_pluginDir);
    size_t len = strlen(trimmed);
    while (len > 0 && IsSeparator(trimmed[len - 1])) trimmed[--len] = '\0';

    const char* baseName = trimmed;
    for (const char* p = trimmed; *p; ++p) {
        if (IsSeparator(*p)) baseName = p + 1;
    }
    return _stricmp(baseName, "StartopiaGraphics") == 0;
}

static void BuildDefaultAssetRoot(char* outDir, size_t outDirSize)
{
    // Normal case: the DLL is in <Startopia>\plugins. Assets then live in
    // <Startopia>\plugins\StartopiaGraphics\assets.
    // If someone loads the DLL from inside StartopiaGraphics, use its assets
    // folder directly instead of nesting another StartopiaGraphics folder.
    if (PluginDirIsGraphicsFolder()) {
        char trimmed[MAX_PATH * 2];
        strcpy(trimmed, g_pluginDir);
        size_t len = strlen(trimmed);
        while (len > 0 && IsSeparator(trimmed[len - 1])) trimmed[--len] = '\0';
        snprintf(outDir, outDirSize, "%s\\assets\\", trimmed);
    }
    else {
        snprintf(outDir, outDirSize, "%sStartopiaGraphics\\assets\\", g_pluginDir);
    }
}

static void BuildDefaultCacheRoot(char* outDir, size_t outDirSize)
{
    // Converted textures live next to the assets folder so they stay out of
    // the installed game Data folder.
    if (PluginDirIsGraphicsFolder()) {
        char trimmed[MAX_PATH * 2];
        strcpy(trimmed, g_pluginDir);
        size_t len = strlen(trimmed);
        while (len > 0 && IsSeparator(trimmed[len - 1])) trimmed[--len] = '\0';
        snprintf(outDir, outDirSize, "%s\\cache\\", trimmed);
    }
    else {
        snprintf(outDir, outDirSize, "%sStartopiaGraphics\\cache\\", g_pluginDir);
    }
}

static void LoadOrCreateConfig()
{
    snprintf(g_iniPath, sizeof(g_iniPath), "%sStartopiaGraphics.ini", g_pluginDir);
    snprintf(g_logPath, sizeof(g_logPath), "%sStartopiaGraphics.log", g_pluginDir);

    DWORD attrs = GetFileAttributesA(g_iniPath);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        FILE* f = nullptr;
        if (fopen_s(&f, g_iniPath, "w") == 0 && f != nullptr) {
            fprintf(f,
                "; StartopiaGraphics - HD model and texture overlay\r\n"
                "[Graphics]\r\n"
                "Enabled=true\r\n"
                "ReplaceTextures=true\r\n"
                "ReplaceModels=true\r\n"
                "LooseImages=true\r\n"
                "EnableLog=true\r\n"
                "; LooseImages=true lets Data\\name.tga, .png or .jpg replace Data\\name.tga.ddt.\r\n"
                "; Converted textures are cached in <plugin folder>\\StartopiaGraphics\\cache\\.\r\n"
                "; Optional. Empty = <plugin folder>\\StartopiaGraphics\\assets\\\r\n"
                "; A relative path is resolved from the plugin folder.\r\n"
                "AssetRoot=\r\n");
            fclose(f);
        }
    }

    char value[64]{};
    GetPrivateProfileStringA("Graphics", "Enabled", "true", value, sizeof(value), g_iniPath);
    g_config.enabled = ParseIniBool(value, true);

    GetPrivateProfileStringA("Graphics", "ReplaceTextures", "true", value, sizeof(value), g_iniPath);
    g_config.replaceTextures = ParseIniBool(value, true);

    GetPrivateProfileStringA("Graphics", "ReplaceModels", "true", value, sizeof(value), g_iniPath);
    g_config.replaceModels = ParseIniBool(value, true);

    GetPrivateProfileStringA("Graphics", "LooseImages", "true", value, sizeof(value), g_iniPath);
    g_config.looseImages = ParseIniBool(value, true);

    GetPrivateProfileStringA("Graphics", "EnableLog", "true", value, sizeof(value), g_iniPath);
    g_config.enableLog = ParseIniBool(value, true);

    char assetRoot[MAX_PATH * 2]{};
    GetPrivateProfileStringA("Graphics", "AssetRoot", "", assetRoot, sizeof(assetRoot), g_iniPath);
    if (assetRoot[0]) {
        if (IsAbsolutePath(assetRoot)) {
            snprintf(g_assetsDir, sizeof(g_assetsDir), "%s", assetRoot);
        }
        else {
            snprintf(g_assetsDir, sizeof(g_assetsDir), "%s%s", g_pluginDir, assetRoot);
        }
    }
    else {
        BuildDefaultAssetRoot(g_assetsDir, sizeof(g_assetsDir));
    }
    NormalizeSlashes(g_assetsDir);
    EnsureTrailingSlash(g_assetsDir, sizeof(g_assetsDir));

    BuildDefaultCacheRoot(g_cacheDir, sizeof(g_cacheDir));
    NormalizeSlashes(g_cacheDir);
    EnsureTrailingSlash(g_cacheDir, sizeof(g_cacheDir));
}

// ------------------------------------------------------------------------------
// Overlay lookup
// ------------------------------------------------------------------------------

static const char* FindNoCase(const char* haystack, const char* needle)
{
    size_t needleLen = strlen(needle);
    if (needleLen == 0) return haystack;
    for (; *haystack; ++haystack) {
        if (_strnicmp(haystack, needle, needleLen) == 0) return haystack;
    }
    return nullptr;
}

// Returns 0 = not an asset we replace, 1 = texture, 2 = model.
static int ClassifyAsset(const char* relativePath)
{
    const char* dot = strrchr(relativePath, '.');
    if (!dot) return 0;
    if (_stricmp(dot, ".ssm") == 0) return 2;
    if (_stricmp(dot, ".tga.ddt") == 0 || _stricmp(dot, ".tga") == 0 || _stricmp(dot, ".ddt") == 0) return 1;
    return 0;
}

static bool HasParentSegment(const char* relativePath)
{
    const char* p = relativePath;
    while (*p) {
        const char* start = p;
        while (*p && !IsSeparator(*p)) ++p;
        size_t len = static_cast<size_t>(p - start);
        if (len == 2 && start[0] == '.' && start[1] == '.') return true;
        if (IsSeparator(*p)) ++p;
    }
    return false;
}

// Converts a loose image to the cached DDT file. Returns true on success.
static bool ConvertCachedImage(const char* sourcePath, const char* sourceLabel, const char* cachePath)
{
    char dir[MAX_PATH * 2];
    if (snprintf(dir, sizeof(dir), "%s", cachePath) >= static_cast<int>(sizeof(dir))) return false;
    StripToDirectory(dir);
    EnsureDirectoryTree(dir);

    char tempPath[MAX_PATH * 2];
    if (snprintf(tempPath, sizeof(tempPath), "%s.tmp", cachePath) >= static_cast<int>(sizeof(tempPath))) return false;

    if (g_convertLockReady) EnterCriticalSection(&g_convertLock);
    LooseImageResult info{};
    bool ok = ConvertLooseImageToDdt(sourcePath, tempPath, &info);
    if (ok) {
        if (!MoveFileExA(tempPath, cachePath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileA(tempPath);
            ok = false;
            snprintf(info.message, sizeof(info.message), "the cached file could not be replaced");
        }
    }
    else {
        DeleteFileA(tempPath);
    }
    if (g_convertLockReady) LeaveCriticalSection(&g_convertLock);

    if (ok) {
        LogGraphics("[CONVERT] %s -> DDT (%dx%d, %s, %d mips) -> %s\n",
            sourceLabel, info.width, info.height, info.format, info.mips, cachePath);
    }
    else {
        LogGraphics("[WARN] Loose image %s was skipped: %s\n", sourceLabel, info.message);
    }
    return ok;
}

// Looks for a loose image (.tga, .png, .jpg) in the overlay that can stand in
// for the requested texture. On success outCachePath holds the DDT cache file
// to open and outSourcePath holds the loose image that feeds it.
static bool TryLooseImage(const char* relativePath, char* outCachePath, size_t outCachePathSize,
    char* outSourcePath, size_t outSourcePathSize)
{
    if (!g_cacheDir[0] || outSourcePathSize == 0) return false;
    if (outSourcePath) outSourcePath[0] = '\0';

    size_t len = strlen(relativePath);
    if (len <= 4 || _stricmp(relativePath + len - 4, ".ddt") != 0) return false;

    // Strip ".ddt" ("Data\\siren.tga.ddt" -> "Data\\siren.tga"), then strip
    // the image extension so the same picture can be .tga, .png or .jpg.
    char stem[MAX_PATH * 2]{};
    snprintf(stem, sizeof(stem), "%.*s", static_cast<int>(len - 4), relativePath);
    char* lastDot = strrchr(stem, '.');
    char* lastSlash = strrchr(stem, '\\');
    if (lastDot && (!lastSlash || lastDot > lastSlash)) *lastDot = '\0';
    if (!stem[0]) return false;

    static const char* const extensions[] = { ".tga", ".png", ".jpg", ".jpeg" };
    char sourcePath[MAX_PATH * 2]{};
    bool found = false;
    for (const char* ext : extensions) {
        char relative[MAX_PATH * 2];
        if (snprintf(relative, sizeof(relative), "%s%s", stem, ext) >= static_cast<int>(sizeof(relative))) continue;
        if (snprintf(sourcePath, sizeof(sourcePath), "%s%s", g_assetsDir, relative) >= static_cast<int>(sizeof(sourcePath))) continue;
        if (FileExists(sourcePath)) {
            found = true;
            break;
        }
    }
    // No loose image with this name: this is the normal case for most textures,
    // so do not log anything and let the game open its own file.
    if (!found) return false;

    // A ready DDT that sits in the assets folder is used as it is. The loose
    // image is not converted and no cache file is written, because the user
    // already placed the final texture next to it.
    static const char* const ddtSuffixes[] = { ".tga.ddt", ".ddt" };
    for (const char* suffix : ddtSuffixes) {
        char ddtRelative[MAX_PATH * 2];
        char ddtPath[MAX_PATH * 2];
        if (snprintf(ddtRelative, sizeof(ddtRelative), "%s%s", stem, suffix) >= static_cast<int>(sizeof(ddtRelative))) continue;
        if (snprintf(ddtPath, sizeof(ddtPath), "%s%s", g_assetsDir, ddtRelative) >= static_cast<int>(sizeof(ddtPath))) continue;
        if (!FileExists(ddtPath)) continue;
        if (snprintf(outCachePath, outCachePathSize, "%s", ddtPath) >= static_cast<int>(outCachePathSize)) return false;
        LogGraphics("[KEEP] %s uses the packed DDT %s (not converted)\n", relativePath, ddtPath);
        return true;
    }

    if (snprintf(outCachePath, outCachePathSize, "%s%s", g_cacheDir, relativePath) >= static_cast<int>(outCachePathSize)) return false;

    // Reuse the cached DDT while it is at least as new as the loose image.
    bool needConvert = true;
    FILETIME sourceTime{};
    FILETIME cacheTime{};
    if (FileExists(outCachePath) && GetFileWriteTime(sourcePath, &sourceTime) && GetFileWriteTime(outCachePath, &cacheTime)) {
        needConvert = CompareFileTime(&cacheTime, &sourceTime) < 0;
    }
    if (needConvert) {
        char label[MAX_PATH * 2];
        snprintf(label, sizeof(label), "%s (for %s)", sourcePath, relativePath);
        if (!ConvertCachedImage(sourcePath, label, outCachePath)) return false;
    }

    if (outSourcePath) snprintf(outSourcePath, outSourcePathSize, "%s", sourcePath);
    return true;
}

// Builds the name the game asked for, relative to the game folder, for example
// "Data\\flooring\\deck09.tga.ddt". Only names inside the game folder pass.
static bool GetRelativeRequestPath(const char* requestedPath, char* out, size_t outSize)
{
    if (!requestedPath || !requestedPath[0] || !g_gameDir[0]) return false;

    // Turn the requested name into a full path. Relative names are resolved
    // from the game folder, because that is where the game's file system uses
    // its data root.
    char candidate[MAX_PATH * 2]{};
    if ((isalpha(static_cast<unsigned char>(requestedPath[0])) && requestedPath[1] == ':') ||
        (IsSeparator(requestedPath[0]) && IsSeparator(requestedPath[1]))) {
        snprintf(candidate, sizeof(candidate), "%s", requestedPath);
    }
    else if (IsSeparator(requestedPath[0])) {
        if (g_gameDir[0] && g_gameDir[1] == ':') {
            snprintf(candidate, sizeof(candidate), "%c:%s", g_gameDir[0], requestedPath);
        }
        else {
            snprintf(candidate, sizeof(candidate), "%s%s", g_gameDir, requestedPath + 1);
        }
    }
    else {
        snprintf(candidate, sizeof(candidate), "%s%s", g_gameDir, requestedPath);
    }
    NormalizeSlashes(candidate);

    char fullPath[MAX_PATH * 2]{};
    DWORD fullLen = GetFullPathNameA(candidate, static_cast<DWORD>(sizeof(fullPath)), fullPath, nullptr);
    if (fullLen == 0 || fullLen >= sizeof(fullPath)) return false;
    NormalizeSlashes(fullPath);

    // Prefer the path relative to the game folder. This keeps the whole
    // Data\... tree (including Interface and blueprint folders) mirrored.
    size_t gameDirLen = strlen(g_gameDir);
    if (gameDirLen > 0 && _strnicmp(fullPath, g_gameDir, gameDirLen) == 0 && fullPath[gameDirLen]) {
        snprintf(out, outSize, "%s", fullPath + gameDirLen);
    }
    else {
        // Fallback for unusual working folders: keep the path starting at the
        // game's data folder.
        static const char* const markers[] = { "\\data\\", "\\interface\\", "\\blueprint\\" };
        bool matched = false;
        for (const char* marker : markers) {
            const char* found = FindNoCase(fullPath, marker);
            if (found) {
                snprintf(out, outSize, "%s", found + 1);
                matched = true;
                break;
            }
        }
        if (!matched) return false;
    }
    return out[0] != '\0' && !HasParentSegment(out) && out[0] != '\\' && !strchr(out, ':');
}

static bool IsLooseImageName(const char* name);

// Cuts "Data\\flooring\\deck09.tga.ddt" down to the file name without its
// extensions: "deck09".
static void LooseImageStem(const char* name, char* out, size_t outSize)
{
    size_t len = strlen(name);
    if (len > 4 && _stricmp(name + len - 4, ".ddt") == 0) len -= 4;
    snprintf(out, outSize, "%.*s", static_cast<int>(len), name);

    char* dot = strrchr(out, '.');
    char* slash = strrchr(out, '\\');
    if (dot && (!slash || dot > slash)) *dot = '\0';
    slash = strrchr(out, '\\');
    if (slash) memmove(out, slash + 1, strlen(slash + 1) + 1);
}

// Finds a loose image with this file name anywhere in the overlay. It is used
// only to tell the user where a wrongly placed picture is; it never replaces it.
static void FindLooseImageByName(const char* dir, const char* relative, int depth,
    const char* stem, char* out, size_t outSize)
{
    if (out[0] || depth > 6) return;

    char pattern[MAX_PATH * 2];
    if (snprintf(pattern, sizeof(pattern), "%s*", dir) >= static_cast<int>(sizeof(pattern))) return;

    WIN32_FIND_DATAA data{};
    HANDLE hFind = FindFirstFileA(pattern, &data);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0) continue;

        char childDir[MAX_PATH * 2];
        char childRel[MAX_PATH * 2];
        if (snprintf(childDir, sizeof(childDir), "%s%s", dir, data.cFileName) >= static_cast<int>(sizeof(childDir))) continue;
        if (snprintf(childRel, sizeof(childRel), "%s%s", relative, data.cFileName) >= static_cast<int>(sizeof(childRel))) continue;

        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            char childDirSlash[MAX_PATH * 2];
            char childRelSlash[MAX_PATH * 2];
            if (snprintf(childDirSlash, sizeof(childDirSlash), "%s\\", childDir) >= static_cast<int>(sizeof(childDirSlash))) continue;
            if (snprintf(childRelSlash, sizeof(childRelSlash), "%s\\", childRel) >= static_cast<int>(sizeof(childRelSlash))) continue;
            FindLooseImageByName(childDirSlash, childRelSlash, depth + 1, stem, out, outSize);
            if (out[0]) break;
        }
        else if (IsLooseImageName(data.cFileName)) {
            char nameStem[MAX_PATH * 2];
            LooseImageStem(data.cFileName, nameStem, sizeof(nameStem));
            if (_stricmp(nameStem, stem) == 0) {
                snprintf(out, outSize, "%s", childRel);
                break;
            }
        }
    } while (FindNextFileA(hFind, &data));
    FindClose(hFind);
}

// Logs the texture names the game asks for that have no replacement, and says
// where a picture with the same name sits in the overlay.
static void LogMissingOverlay(const char* requestedPath)
{
    static int logged = 0;
    static int hinted = 0;
    if (logged >= 120) return;

    char relativePath[MAX_PATH * 2]{};
    if (!GetRelativeRequestPath(requestedPath, relativePath, sizeof(relativePath))) return;
    if (ClassifyAsset(relativePath) != 1) return;

    ++logged;
    LogGraphics("[MISS] the game asks for %s and there is no replacement for it\n", relativePath);
    if (hinted >= 20 || !g_assetsDir[0]) return;

    char stem[MAX_PATH * 2]{};
    LooseImageStem(relativePath, stem, sizeof(stem));
    if (!stem[0]) return;

    char found[MAX_PATH * 2]{};
    FindLooseImageByName(g_assetsDir, "", 0, stem, found, sizeof(found));
    if (!found[0]) return;

    const char* fileName = strrchr(found, '\\');
    fileName = fileName ? fileName + 1 : found;
    char folder[MAX_PATH * 2]{};
    snprintf(folder, sizeof(folder), "%s", relativePath);
    char* slash = strrchr(folder, '\\');
    if (slash) *slash = '\0';
    else folder[0] = '\0';

    char target[MAX_PATH * 2]{};
    if (snprintf(target, sizeof(target), "%s%s%s%s", g_assetsDir, folder, folder[0] ? "\\" : "", fileName) >=
        static_cast<int>(sizeof(target))) return;
    if (_stricmp(found, target) == 0) return;

    ++hinted;
    LogGraphics("[HINT] a picture with the same name is at %s. Move or copy it to %s\n", found, target);
}

static bool TryMapToOverlay(const char* requestedPath, char* outPath, size_t outPathSize, int* outCategory,
    char* outLooseSource, size_t outLooseSourceSize)
{
    if (outCategory) *outCategory = 0;
    if (outLooseSource && outLooseSourceSize > 0) outLooseSource[0] = '\0';
    if (!requestedPath || !requestedPath[0] || !g_assetsDir[0]) return false;

    char relativePath[MAX_PATH * 2]{};
    if (!GetRelativeRequestPath(requestedPath, relativePath, sizeof(relativePath))) return false;

    int category = ClassifyAsset(relativePath);
    if (category == 0) return false;
    if (category == 1 && !g_config.replaceTextures) return false;
    if (category == 2 && !g_config.replaceModels) return false;

    if (snprintf(outPath, outPathSize, "%s%s", g_assetsDir, relativePath) >= static_cast<int>(outPathSize)) return false;
    if (FileExists(outPath)) {
        if (outCategory) *outCategory = category;
        return true;
    }

    // No packed .ddt in the overlay. For a texture request (for example
    // Data\siren.tga.ddt), accept a loose .tga, .png or .jpg with the same
    // name and turn it into a DDT texture in the cache folder.
    if (category == 1 && g_config.looseImages &&
        TryLooseImage(relativePath, outPath, outPathSize, outLooseSource, outLooseSourceSize)) {
        if (outCategory) *outCategory = 1;
        return true;
    }
    return false;
}

// ------------------------------------------------------------------------------
// CreateFileA hook
// ------------------------------------------------------------------------------

static HANDLE WINAPI hkCreateFileA(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode,
    LPSECURITY_ATTRIBUTES lpSecurityAttributes, DWORD dwCreationDisposition,
    DWORD dwFlagsAndAttributes, HANDLE hTemplateFile)
{
    if (!g_createFileA) return INVALID_HANDLE_VALUE;

    if (!g_config.enabled || !lpFileName || t_inHook) {
        return g_createFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
            dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }

    char overlayPath[MAX_PATH * 2]{};
    char looseSource[MAX_PATH * 2]{};
    int category = 0;
    t_inHook = true;
    if (!TryMapToOverlay(lpFileName, overlayPath, sizeof(overlayPath), &category, looseSource, sizeof(looseSource))) {
        LogMissingOverlay(lpFileName);
        t_inHook = false;
        return g_createFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
            dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }

    HANDLE hFile = g_createFileA(overlayPath, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
        dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    t_inHook = false;
    if (hFile != INVALID_HANDLE_VALUE) {
        if (looseSource[0]) {
            LogGraphics("[LOAD] texture %s -> %s (from loose image %s)\n",
                lpFileName, overlayPath, looseSource);
        }
        else {
            LogGraphics("[LOAD] %s %s -> %s\n",
                category == 2 ? "model" : "texture", lpFileName, overlayPath);
        }
        return hFile;
    }

    // The replacement exists but could not be opened (for example, another
    // program holds it open with an incompatible share mode). Keep the game
    // running with the original asset.
    DWORD savedError = GetLastError();
    LogGraphics("[WARN] Could not open overlay asset (error %lu): %s\n", savedError, overlayPath);
    SetLastError(savedError);
    return g_createFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
        dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

// ------------------------------------------------------------------------------
// Setup and teardown
// ------------------------------------------------------------------------------

static bool IsLooseImageName(const char* name)
{
    const char* dot = strrchr(name, '.');
    if (!dot) return false;
    return _stricmp(dot, ".tga") == 0 || _stricmp(dot, ".png") == 0 ||
           _stricmp(dot, ".jpg") == 0 || _stricmp(dot, ".jpeg") == 0;
}

// Lists the loose images under the assets folder at startup. This makes a
// misplaced or wrongly named picture easy to see in the log, because a picture
// that is not in this list is not found by the game.
static void LogLooseImages(const char* dir, const char* relative, int depth, int* count)
{
    if (depth > 6 || *count >= 200) return;

    char pattern[MAX_PATH * 2];
    if (snprintf(pattern, sizeof(pattern), "%s*", dir) >= static_cast<int>(sizeof(pattern))) return;

    WIN32_FIND_DATAA data{};
    HANDLE hFind = FindFirstFileA(pattern, &data);
    if (hFind == INVALID_HANDLE_VALUE) return;
    do {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0) continue;
        if (*count >= 200) break;

        char childDir[MAX_PATH * 2];
        char childRel[MAX_PATH * 2];
        if (snprintf(childDir, sizeof(childDir), "%s%s", dir, data.cFileName) >= static_cast<int>(sizeof(childDir))) continue;
        if (snprintf(childRel, sizeof(childRel), "%s%s", relative, data.cFileName) >= static_cast<int>(sizeof(childRel))) continue;

        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            char childDirSlash[MAX_PATH * 2];
            char childRelSlash[MAX_PATH * 2];
            if (snprintf(childDirSlash, sizeof(childDirSlash), "%s\\", childDir) >= static_cast<int>(sizeof(childDirSlash))) continue;
            if (snprintf(childRelSlash, sizeof(childRelSlash), "%s\\", childRel) >= static_cast<int>(sizeof(childRelSlash))) continue;
            LogLooseImages(childDirSlash, childRelSlash, depth + 1, count);
        }
        else if (IsLooseImageName(data.cFileName)) {
            LogGraphics("[IMAGE] %s\n", childRel);
            ++*count;
        }
    } while (FindNextFileA(hFind, &data));
    FindClose(hFind);
}

static void InstallOverlayHook()
{
    GetModuleFileNameA(nullptr, g_gameDir, MAX_PATH * 2);
    StripToDirectory(g_gameDir);
    if (!g_gameDir[0]) GetCurrentDirectoryA(MAX_PATH * 2, g_gameDir);
    NormalizeSlashes(g_gameDir);
    EnsureTrailingSlash(g_gameDir, sizeof(g_gameDir));

    ResolvePluginDirectory(g_pluginDir, sizeof(g_pluginDir));
    NormalizeSlashes(g_pluginDir);
    EnsureTrailingSlash(g_pluginDir, sizeof(g_pluginDir));

    LoadOrCreateConfig();

    if (!g_config.enabled) {
        SetGraphicsStatus("disabled (config)");
        return;
    }

    EnsureDirectoryTree(g_assetsDir);
    if (g_config.looseImages) EnsureDirectoryTree(g_cacheDir);
    if (!g_convertLockReady) {
        InitializeCriticalSection(&g_convertLock);
        g_convertLockReady = true;
    }
    LogGraphics("[INIT] StartopiaGraphics overlay starting.\n");
    LogGraphics("[INIT] game=%s\n", g_gameDir);
    LogGraphics("[INIT] assets=%s\n", g_assetsDir);
    LogGraphics("[INIT] cache=%s\n", g_cacheDir);
    LogGraphics("[INIT] textures=%d models=%d looseImages=%d\n",
        g_config.replaceTextures ? 1 : 0, g_config.replaceModels ? 1 : 0, g_config.looseImages ? 1 : 0);
    if (g_config.looseImages) {
        int imageCount = 0;
        LogGraphics("[INIT] loose images under assets (%s):\n", g_assetsDir);
        LogLooseImages(g_assetsDir, "", 0, &imageCount);
        LogGraphics("[INIT] loose image count=%d\n", imageCount);
    }

    HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
    LPVOID createFileAddress = kernel32
        ? reinterpret_cast<LPVOID>(GetProcAddress(kernel32, "CreateFileA"))
        : nullptr;
    if (!createFileAddress) {
        LogGraphics("[ERROR] Could not find CreateFileA.\n");
        SetGraphicsStatus("error (CreateFileA not found)");
        return;
    }

    MH_STATUS status = MH_Initialize();
    if (status == MH_OK) {
        g_mhInitializedHere = true;
    }
    else if (status != MH_ERROR_ALREADY_INITIALIZED) {
        LogGraphics("[ERROR] MH_Initialize failed (status %d).\n", static_cast<int>(status));
        snprintf(g_status, sizeof(g_status), "error (MinHook init %d)", static_cast<int>(status));
        SP_LogSetStatus("StartopiaGraphics", g_status);
        return;
    }

    status = MH_CreateHook(createFileAddress, reinterpret_cast<LPVOID>(&hkCreateFileA), reinterpret_cast<LPVOID*>(&g_createFileA));
    if (status != MH_OK) {
        LogGraphics("[ERROR] MH_CreateHook(CreateFileA) failed (status %d).\n", static_cast<int>(status));
        snprintf(g_status, sizeof(g_status), "error (MinHook create %d)", static_cast<int>(status));
        SP_LogSetStatus("StartopiaGraphics", g_status);
        return;
    }

    status = MH_EnableHook(createFileAddress);
    if (status != MH_OK) {
        LogGraphics("[ERROR] MH_EnableHook(CreateFileA) failed (status %d).\n", static_cast<int>(status));
        snprintf(g_status, sizeof(g_status), "error (MinHook enable %d)", static_cast<int>(status));
        SP_LogSetStatus("StartopiaGraphics", g_status);
        return;
    }

    g_hookInstalled = true;
    LogGraphics("[OK] Texture and model overlay hook active.\n");
    SetGraphicsStatus("active");
}

static void RemoveOverlayHook()
{
    if (g_hookInstalled) {
        HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
        LPVOID createFileAddress = kernel32
            ? reinterpret_cast<LPVOID>(GetProcAddress(kernel32, "CreateFileA"))
            : nullptr;
        if (createFileAddress) MH_DisableHook(createFileAddress);
        g_hookInstalled = false;
    }
    if (g_mhInitializedHere) {
        MH_Uninitialize();
        g_mhInitializedHere = false;
    }
    if (g_convertLockReady) {
        DeleteCriticalSection(&g_convertLock);
        g_convertLockReady = false;
    }
    if (g_logFile) {
        fclose(g_logFile);
        g_logFile = nullptr;
    }
    SetGraphicsStatus("stopped");
}

// Optional export called by StartopiaPluginsLoader.dll.
extern "C" __declspec(dllexport) void InitializeASI()
{
    SP_LogSetStatus("StartopiaGraphics", g_status);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID /*lpReserved*/)
{
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hSelfModule = hModule;
        DisableThreadLibraryCalls(hModule);
        InstallOverlayHook();
    }
    else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        RemoveOverlayHook();
    }
    return TRUE;
}

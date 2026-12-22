#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include "../../Shared/MinHook.h"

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
// This plugin does not convert files. Texture replacements must be .tga.ddt
// (made with DDSConv), and model replacements must be .ssm. See README.md.
// ==============================================================================

struct GraphicsConfig {
    bool enabled = true;
    bool replaceTextures = true;
    bool replaceModels = true;
    bool enableLog = true;
};

static GraphicsConfig g_config;
static char      g_iniPath[MAX_PATH * 2]{};
static char      g_logPath[MAX_PATH * 2]{};
static char      g_pluginDir[MAX_PATH * 2]{};
static char      g_gameDir[MAX_PATH * 2]{};
static char      g_assetsDir[MAX_PATH * 2]{};
static FILE* g_logFile = nullptr;
static HMODULE   g_hSelfModule = nullptr;

static bool g_hookInstalled = false;
static bool g_mhInitializedHere = false;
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
    if (!g_config.enableLog) return;
    if (!g_logFile && g_logPath[0]) {
        fopen_s(&g_logFile, g_logPath, "a");
    }
    if (!g_logFile) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char message[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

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

static bool IsAbsolutePath(const char* path)
{
    if (!path || !path[0]) return false;
    if (isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':') return true;
    return IsSeparator(path[0]) && IsSeparator(path[1]);
}

static void BuildDefaultAssetRoot(char* outDir, size_t outDirSize)
{
    // Normal case: the DLL is in <Startopia>\plugins. Assets then live in
    // <Startopia>\plugins\StartopiaGraphics\assets.
    // If someone loads the DLL from inside StartopiaGraphics, use its assets
    // folder directly instead of nesting another StartopiaGraphics folder.
    char trimmed[MAX_PATH * 2];
    strcpy(trimmed, g_pluginDir);
    size_t len = strlen(trimmed);
    while (len > 0 && IsSeparator(trimmed[len - 1])) trimmed[--len] = '\0';

    const char* baseName = trimmed;
    for (const char* p = trimmed; *p; ++p) {
        if (IsSeparator(*p)) baseName = p + 1;
    }

    if (_stricmp(baseName, "StartopiaGraphics") == 0) {
        snprintf(outDir, outDirSize, "%s\\assets\\", trimmed);
    }
    else {
        snprintf(outDir, outDirSize, "%sStartopiaGraphics\\assets\\", g_pluginDir);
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
                "EnableLog=true\r\n"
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

static bool TryMapToOverlay(const char* requestedPath, char* outPath, size_t outPathSize, int* outCategory)
{
    if (outCategory) *outCategory = 0;
    if (!requestedPath || !requestedPath[0] || !g_assetsDir[0]) return false;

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
    char relativePath[MAX_PATH * 2]{};
    size_t gameDirLen = strlen(g_gameDir);
    if (gameDirLen > 0 && _strnicmp(fullPath, g_gameDir, gameDirLen) == 0 && fullPath[gameDirLen]) {
        snprintf(relativePath, sizeof(relativePath), "%s", fullPath + gameDirLen);
    }
    else {
        // Fallback for unusual working folders: keep the path starting at the
        // game's data folder.
        static const char* const markers[] = { "\\data\\", "\\interface\\", "\\blueprint\\" };
        for (const char* marker : markers) {
            const char* found = FindNoCase(fullPath, marker);
            if (found) {
                snprintf(relativePath, sizeof(relativePath), "%s", found + 1);
                break;
            }
        }
    }
    if (!relativePath[0]) return false;
    if (HasParentSegment(relativePath) || relativePath[0] == '\\' || strchr(relativePath, ':')) return false;

    int category = ClassifyAsset(relativePath);
    if (category == 0) return false;
    if (category == 1 && !g_config.replaceTextures) return false;
    if (category == 2 && !g_config.replaceModels) return false;

    if (snprintf(outPath, outPathSize, "%s%s", g_assetsDir, relativePath) >= static_cast<int>(outPathSize)) return false;
    if (!FileExists(outPath)) return false;

    if (outCategory) *outCategory = category;
    return true;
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
    int category = 0;
    if (!TryMapToOverlay(lpFileName, overlayPath, sizeof(overlayPath), &category)) {
        return g_createFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
            dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    }

    t_inHook = true;
    HANDLE hFile = g_createFileA(overlayPath, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
        dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
    if (hFile != INVALID_HANDLE_VALUE) {
        t_inHook = false;
        LogGraphics("[LOAD] %s %s -> %s\n",
            category == 2 ? "model" : "texture", lpFileName, overlayPath);
        return hFile;
    }

    // The replacement exists but could not be opened (for example, another
    // program holds it open with an incompatible share mode). Keep the game
    // running with the original asset.
    DWORD savedError = GetLastError();
    t_inHook = false;
    LogGraphics("[WARN] Could not open overlay asset (error %lu): %s\n", savedError, overlayPath);
    SetLastError(savedError);
    return g_createFileA(lpFileName, dwDesiredAccess, dwShareMode, lpSecurityAttributes,
        dwCreationDisposition, dwFlagsAndAttributes, hTemplateFile);
}

// ------------------------------------------------------------------------------
// Setup and teardown
// ------------------------------------------------------------------------------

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

    if (!g_config.enabled) return;

    EnsureDirectoryTree(g_assetsDir);
    LogGraphics("[INIT] StartopiaGraphics overlay starting.\n");
    LogGraphics("[INIT] game=%s\n", g_gameDir);
    LogGraphics("[INIT] assets=%s\n", g_assetsDir);
    LogGraphics("[INIT] textures=%d models=%d\n",
        g_config.replaceTextures ? 1 : 0, g_config.replaceModels ? 1 : 0);

    HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
    LPVOID createFileAddress = kernel32
        ? reinterpret_cast<LPVOID>(GetProcAddress(kernel32, "CreateFileA"))
        : nullptr;
    if (!createFileAddress) {
        LogGraphics("[ERROR] Could not find CreateFileA.\n");
        return;
    }

    MH_STATUS status = MH_Initialize();
    if (status == MH_OK) {
        g_mhInitializedHere = true;
    }
    else if (status != MH_ERROR_ALREADY_INITIALIZED) {
        LogGraphics("[ERROR] MH_Initialize failed (status %d).\n", static_cast<int>(status));
        return;
    }

    status = MH_CreateHook(createFileAddress, reinterpret_cast<LPVOID>(&hkCreateFileA), reinterpret_cast<LPVOID*>(&g_createFileA));
    if (status != MH_OK) {
        LogGraphics("[ERROR] MH_CreateHook(CreateFileA) failed (status %d).\n", static_cast<int>(status));
        return;
    }

    status = MH_EnableHook(createFileAddress);
    if (status != MH_OK) {
        LogGraphics("[ERROR] MH_EnableHook(CreateFileA) failed (status %d).\n", static_cast<int>(status));
        return;
    }

    g_hookInstalled = true;
    LogGraphics("[OK] Texture and model overlay hook active.\n");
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
    if (g_logFile) {
        fclose(g_logFile);
        g_logFile = nullptr;
    }
}

// Optional export called by StartopiaPluginsLoader.dll.
extern "C" __declspec(dllexport) void InitializeASI()
{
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

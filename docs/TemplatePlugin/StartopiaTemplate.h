// ============================================================================
// Startopia+ Plugin Template - Shared Header
// ============================================================================
// Header-only helpers for would-be Startopia modders. Copy this file,
// TemplateDLLMain.cpp (or TemplateASI.cpp), and Shared/StartopiaPluginAPI.h
// into your plugin folder.
//
// What this header gives you:
//   - Version detection for all five supported game builds, with a full
//     address table (code addresses and data addresses).
//   - Runtime address translation (preferred base 0x00400000 -> real base).
//   - Logging through the StartopiaPluginsLoader.dll API, with a file
//     fallback so the plugin still works when the loader is absent.
//   - Plugin-relative path helpers (log, INI file beside the DLL/ASI).
//   - Safe memory read/write helpers.
//   - INI read/write helpers.
//   - Optional crash logger (Vectored Exception Handler).
//
// Rules:
//   - Strictly 32-bit (x86), C++17, static runtime (/MT or -static-libgcc
//     -static-libstdc++).
//   - Compiles with MSVC 2022 x86, MSYS2 MinGW32 GCC and llvm-mingw Clang.
//   - No Microsoft-only SEH is used here, so every compiler gets the same
//     behaviour.
// ============================================================================

#pragma once

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include "StartopiaPluginAPI.h"

namespace StartopiaTemplate {

// ----------------------------------------------------------------------------
// Constants
// ----------------------------------------------------------------------------
// All addresses in the tables below are written as "preferred" virtual
// addresses, the same numbers Ghidra shows for the unmodified exe. The game
// normally loads at 0x00400000. At runtime use At<T>(va) to translate.
inline constexpr uintptr_t kPreferredBase = 0x00400000;
inline constexpr size_t    kLogBufferSize = 1024;

// ----------------------------------------------------------------------------
// Per-build address table (all five supported game versions)
// ----------------------------------------------------------------------------
// Fields marked "code" are function entry points. Fields marked "data" are
// globals. A value of 0 means the build has no such symbol / it is unknown.
//
// The frontend, boot and mission addresses were taken from the verified
// QuickSandbox table. The gameplay addresses came from the verified
// GameplayTweaks table. Both were checked against each build's PE header and
// code bytes.
//
// To add your own address:
//   1. Find the function / global in the build's Ghidra dump.
//   2. Add its preferred virtual address (0x004xxxxx) to the struct and to
//      every entry in kBuilds. Use 0 where the build has no match.
//   3. Keep the address comments short and factual.
struct BuildInfo {
    const char* label;          // human-readable build name
    DWORD       timestamp;      // PE FileHeader.TimeDateStamp
    DWORD       sizeOfImage;    // PE OptionalHeader.SizeOfImage (stock exe only)
    const char* exeName;        // typical exe file name for this build

    // --- Frontend / boot / mission code -------------------------------------
    DWORD menuInit;             // code: void __thiscall menuInit(void* fm)
    DWORD frontendUpdate;       // code: bool __thiscall (void* fm, char mode)
    DWORD bootStep;             // code: boot step called before direct-start check
    DWORD startSandbox;         // code: void __fastcall startSandbox(uint8_t mode, uint8_t arg)
    DWORD actionDispatch;       // code: __fastcall (int fm), runs action byte at fm+0x18

    // --- Frontend / boot / mission data -------------------------------------
    DWORD frontendMgr;          // data: pointer to frontend manager object
    DWORD modeFlags;            // data: int flags; bit 2 = sandbox setup screen
    DWORD currentFont;          // data: pointer to font the text renderer uses now
    DWORD defaultFont;          // data: pointer to default font set at startup

    // --- Gameplay code / data -----------------------------------------------
    DWORD attackCheck;          // code: int __cdecl (void) cursor can-attack check
    DWORD cursorTargetId;       // data: ushort object id under the cursor
    DWORD objectTable;          // data: object pointer table, entry = table + id * 8

    // --- Code signature used to spot repacked exes --------------------------
    // Bytes inside menuInit at sigOffset. A repack can change the PE
    // TimeDateStamp without changing code, so we also match these bytes.
    DWORD sigOffset;
    BYTE  sig[16];
};

inline const BuildInfo kBuilds[5] = {
    // --- Retail 1.00 ---
    {
        "Retail 1.00",
        0x3B1043EA, 0x008C3A34, "startopia_1.00.exe",
        0x0057C0E0,   // menuInit
        0x0057C3A0,   // frontendUpdate
        0x00483EB0,   // bootStep
        0x0057A0F0,   // startSandbox
        0x0057CF80,   // actionDispatch
        0x007FF4E4,   // frontendMgr
        0x0077EA20,   // modeFlags
        0x00AC3EB8,   // currentFont
        0x00AC3EE8,   // defaultFont
        0x00519060,   // attackCheck
        0x009FB200,   // cursorTargetId
        0x007FF544,   // objectTable
        0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x70, 0xC2, 0x9F, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
    },
    // --- 1.01 / 1.01b (Retail / Steam / GOG) ---
    {
        "1.01 / 1.01b",
        0x3B727110, 0x008CD000, "startopia_1.01.exe",
        0x00585300,   // menuInit
        0x005855C0,   // frontendUpdate
        0x00485D20,   // bootStep
        0x005832C0,   // startSandbox
        0x005861B0,   // actionDispatch
        0x0080BFD4,   // frontendMgr
        0x0078AD50,   // modeFlags
        0x00AD13D0,   // currentFont
        0x00AD1400,   // defaultFont
        0x00521390,   // attackCheck
        0x00A08540,   // cursorTargetId
        0x0080C02C,   // objectTable
        0x68, { 0xFF, 0x50, 0x58, 0xA1, 0x80, 0x95, 0xA0, 0x00, 0x3B, 0xC3, 0x74, 0x0E, 0x89, 0x58, 0x24, 0x8B },
    },
    // --- 1.01.1-b3 ---
    {
        "1.01.1-b3",
        0x60985B0A, 0x00857000, "startopia_1.01.1-b3.exe",
        0x005B5590,   // menuInit
        0x005B59A0,   // frontendUpdate
        0x004EA530,   // bootStep
        0x0059BAA0,   // startSandbox
        0x005B63D0,   // actionDispatch
        0x00A95270,   // frontendMgr
        0x0081487C,   // modeFlags
        0x008E2944,   // currentFont
        0x008E291C,   // defaultFont
        0x005D70C0,   // attackCheck
        0x0083E2A0,   // cursorTargetId
        0x00A95B14,   // objectTable
        0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x4C, 0x1F, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
    },
    // --- 1.01.1-b3_debug ---
    {
        "1.01.1-b3_debug",
        0x625AC486, 0x00866000, "startopia_1.01.1-b3_debug.exe",
        0x005B9070,   // menuInit
        0x005B9490,   // frontendUpdate
        0x004ECA00,   // bootStep
        0x0059F600,   // startSandbox
        0x005B9ED0,   // actionDispatch
        0x00AA27C8,   // frontendMgr
        0x0082188C,   // modeFlags
        0x008EFE7C,   // currentFont
        0x008EFE54,   // defaultFont
        0x005DB970,   // attackCheck
        0x0084B460,   // cursorTargetId
        0x00AA306C,   // objectTable
        0x6C, { 0xFF, 0x50, 0x58, 0xA1, 0x9C, 0xF4, 0xA8, 0x00, 0x85, 0xC0, 0x74, 0x12, 0xC7, 0x40, 0x24, 0x00 },
    },
    // --- 1.02 Experimental ---
    {
        "1.02 Experimental",
        0x4129209B, 0x0098F000, "startopia_1.02.exe",
        0x005B5E10,   // menuInit
        0x005B5F50,   // frontendUpdate
        0x0049E250,   // bootStep
        0x005B4580,   // startSandbox
        0x005B7020,   // actionDispatch
        0x009643F8,   // frontendMgr
        0x00906FE8,   // modeFlags
        0x00B59E4C,   // currentFont
        0x00B59E30,   // defaultFont
        0x00553200,   // attackCheck
        0x00ACA56C,   // cursorTargetId
        0x0096478C,   // objectTable
        0xBF, { 0x52, 0x58, 0x83, 0x3D, 0xB4, 0xB4, 0xAC, 0x00, 0x00, 0x74, 0x1D, 0xA1, 0xB4, 0xB4, 0xAC, 0x00 },
    },
};

// ----------------------------------------------------------------------------
// Plugin state
// ----------------------------------------------------------------------------
// Set g_source to your plugin name. For SP_LogSetStatus to work, it must match
// the file name of your .dll / .asi without the extension (case-insensitive).
inline const char* g_source = "TemplatePlugin";

inline HMODULE   g_selfModule = nullptr;
inline char      g_pluginDir[MAX_PATH * 2] = {};
inline char      g_logPath[MAX_PATH * 2] = {};
inline char      g_iniPath[MAX_PATH * 2] = {};

inline uintptr_t g_gameBase = 0;
inline DWORD     g_gameTimeStamp = 0;
inline DWORD     g_gameSizeOfImage = 0;
inline BuildInfo g_build = {};
inline bool      g_buildDetected = false;

// ----------------------------------------------------------------------------
// Path helpers
// ----------------------------------------------------------------------------
inline void StripToDirectory(char* path) {
    char* lastSlash = nullptr;
    for (char* p = path; *p; ++p) {
        if (*p == '\\' || *p == '/') lastSlash = p;
    }
    if (lastSlash) *(lastSlash + 1) = '\0';
}

inline void ResolvePluginDirectory(char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    out[0] = '\0';

    char buffer[MAX_PATH * 2] = {};
    DWORD len = 0;
    if (g_selfModule) {
        len = GetModuleFileNameA(g_selfModule, buffer, static_cast<DWORD>(sizeof(buffer)));
    }
    if (len == 0) {
        len = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
        StripToDirectory(buffer);
        // The game exe lives in the game folder, so append plugins\.
        if (buffer[0]) {
            std::snprintf(out, outSize, "%splugins\\", buffer);
            return;
        }
        GetCurrentDirectoryA(static_cast<DWORD>(outSize), out);
        if (out[0] && out[std::strlen(out) - 1] != '\\' && out[std::strlen(out) - 1] != '/') {
            std::snprintf(out + std::strlen(out), outSize - std::strlen(out), "\\");
        }
        return;
    }

    StripToDirectory(buffer);
    std::snprintf(out, outSize, "%s", buffer);
}

inline const char* GetPluginDirectory() {
    return g_pluginDir;
}

inline void GetGameDirectory(char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    out[0] = '\0';
    char buffer[MAX_PATH * 2] = {};
    if (GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer))) > 0) {
        StripToDirectory(buffer);
    }
    std::snprintf(out, outSize, "%s", buffer);
}

inline bool ResolvePluginPath(const char* fileName, char* out, size_t outSize) {
    if (!fileName || !out || outSize == 0) return false;
    if (!g_pluginDir[0]) ResolvePluginDirectory(g_pluginDir, sizeof(g_pluginDir));
    std::snprintf(out, outSize, "%s%s%s", g_pluginDir,
        (g_pluginDir[0] && g_pluginDir[std::strlen(g_pluginDir) - 1] != '\\' &&
         g_pluginDir[std::strlen(g_pluginDir) - 1] != '/') ? "\\" : "",
        fileName);
    return out[0] != '\0';
}

// Call once before using log / INI helpers. Uses g_source for file names:
//   <pluginDir>\<g_source>.log and <pluginDir>\<g_source>.ini
inline void InitPaths(HMODULE selfModule) {
    g_selfModule = selfModule;
    ResolvePluginDirectory(g_pluginDir, sizeof(g_pluginDir));

    char fileName[MAX_PATH] = {};
    std::snprintf(fileName, sizeof(fileName), "%s.log", g_source);
    ResolvePluginPath(fileName, g_logPath, sizeof(g_logPath));

    std::snprintf(fileName, sizeof(fileName), "%s.ini", g_source);
    ResolvePluginPath(fileName, g_iniPath, sizeof(g_iniPath));
}

// ----------------------------------------------------------------------------
// Logging (Startopia+ plugin logger API with file fallback)
// ----------------------------------------------------------------------------
// SP_LogWrite(source, level, message) sends the line to StartopiaPlugins.log
// and the optional loader console. It returns 1 on success, 0 if the loader is
// absent. On 0 we append to our own log file next to the plugin.
inline void LogV(const char* level, const char* fmt, va_list args) {
    char message[kLogBufferSize];
    std::vsnprintf(message, sizeof(message), fmt, args);

    if (!level || !level[0]) level = "INFO";

    if (SP_LogWrite(g_source, level, message)) {
        return;
    }

    if (!g_logPath[0]) return;

    FILE* f = std::fopen(g_logPath, "a");
    if (!f) return;

    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(f, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%s][%s] %s\n",
        static_cast<unsigned>(st.wYear), static_cast<unsigned>(st.wMonth),
        static_cast<unsigned>(st.wDay), static_cast<unsigned>(st.wHour),
        static_cast<unsigned>(st.wMinute), static_cast<unsigned>(st.wSecond),
        static_cast<unsigned>(st.wMilliseconds), g_source ? g_source : "plugin",
        level, message);
    std::fflush(f);
    std::fclose(f);
}

inline void Log(const char* level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    LogV(level, fmt, args);
    va_end(args);
}

inline void LogInfo(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    LogV("INFO", fmt, args);
    va_end(args);
}

inline void LogWarn(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    LogV("WARN", fmt, args);
    va_end(args);
}

inline void LogError(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    LogV("ERROR", fmt, args);
    va_end(args);
}

// Show a short status in the loader (plugins command). source must match the
// plugin file base name (see g_source). Safe when the loader is absent.
inline void SetStatus(const char* status) {
    SP_LogSetStatus(g_source, status ? status : "");
}

inline bool IsLoaderConsoleEnabled() {
    return SP_IsConsoleEnabled() != 0;
}

// ----------------------------------------------------------------------------
// Version detection
// ----------------------------------------------------------------------------
inline bool IsMemoryReadable(const void* ptr, size_t len) {
    if (!ptr || len == 0) return false;
    const BYTE* p = static_cast<const BYTE*>(ptr);
    const BYTE* end = p + len;
    while (p < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(p, &mbi, sizeof(mbi)) == 0) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & PAGE_NOACCESS) return false;
        if (mbi.Protect & PAGE_GUARD) return false;
        const BYTE* next = static_cast<const BYTE*>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= p) return false;
        p = next;
    }
    return true;
}

// Translate a preferred virtual address (0x004xxxxx) to the real address in
// the running process. Works even if the exe loaded at another base.
inline uintptr_t ToRuntimeAddress(DWORD va) {
    if (g_gameBase == 0 || va == 0) return 0;
    return g_gameBase + static_cast<uintptr_t>(va - kPreferredBase);
}

template <typename T>
inline T At(DWORD va) {
    return reinterpret_cast<T>(ToRuntimeAddress(va));
}

inline bool MatchesSignature(const BuildInfo& build) {
    const DWORD va = (DWORD)(build.menuInit + build.sigOffset);
    const void* ptr = reinterpret_cast<const void*>(ToRuntimeAddress(va));
    if (!IsMemoryReadable(ptr, sizeof(build.sig))) return false;
    return std::memcmp(ptr, build.sig, sizeof(build.sig)) == 0;
}

inline bool MatchesSignature(const BuildInfo& build, DWORD va, const BYTE* sig, size_t sigLen) {
    const void* ptr = reinterpret_cast<const void*>(ToRuntimeAddress(va));
    if (!ptr || !IsMemoryReadable(ptr, sigLen)) return false;
    return std::memcmp(ptr, sig, sigLen) == 0;
}

// Detect the running game build.
//   1. Match the PE TimeDateStamp and confirm the menuInit code bytes.
//   2. If the timestamp was changed by a repack, try the code bytes alone.
// Returns true when a supported build was found. Fills g_build and friends.
inline bool DetectBuild() {
    g_gameBase = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    g_gameTimeStamp = 0;
    g_gameSizeOfImage = 0;
    g_buildDetected = false;

    if (g_gameBase == 0) {
        LogError("Could not get the game module base address.");
        return false;
    }

    // Read the PE header. Check each step so a bad header cannot crash us.
    const BYTE* base = reinterpret_cast<const BYTE*>(g_gameBase);
    if (!IsMemoryReadable(base, sizeof(IMAGE_DOS_HEADER))) {
        LogError("Game PE header is not readable (base=0x%08X).", (unsigned)g_gameBase);
        return false;
    }
    const IMAGE_DOS_HEADER* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x10000) {
        LogError("Invalid DOS header in game module.");
        return false;
    }
    const BYTE* ntBytes = base + dos->e_lfanew;
    if (!IsMemoryReadable(ntBytes, sizeof(IMAGE_NT_HEADERS))) {
        LogError("Game NT header is not readable.");
        return false;
    }
    const IMAGE_NT_HEADERS* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(ntBytes);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        LogError("Invalid NT header in game module.");
        return false;
    }

    g_gameTimeStamp = nt->FileHeader.TimeDateStamp;
    g_gameSizeOfImage = nt->OptionalHeader.SizeOfImage;

    // Match by TimeDateStamp + code signature first.
    for (const BuildInfo& build : kBuilds) {
        if (build.timestamp == g_gameTimeStamp) {
            if (MatchesSignature(build)) {
                g_build = build;
                g_buildDetected = true;
                LogInfo("Detected Startopia %s (timestamp=0x%08X, SizeOfImage=0x%08X, base=0x%08X).",
                    build.label, (unsigned)g_gameTimeStamp, (unsigned)g_gameSizeOfImage,
                    (unsigned)g_gameBase);
                return true;
            }
            LogWarn("Timestamp matches %s but the code signature does not; trying other builds.",
                build.label);
        }
    }

    // Repacked builds keep the code bytes but can change the timestamp.
    for (const BuildInfo& build : kBuilds) {
        if (MatchesSignature(build)) {
            g_build = build;
            g_buildDetected = true;
            LogInfo("Detected Startopia %s by code signature (timestamp=0x%08X, SizeOfImage=0x%08X).",
                build.label, (unsigned)g_gameTimeStamp, (unsigned)g_gameSizeOfImage);
            return true;
        }
    }

    LogWarn("Unknown Startopia build (timestamp=0x%08X, SizeOfImage=0x%08X). Plugin stays idle.",
        (unsigned)g_gameTimeStamp, (unsigned)g_gameSizeOfImage);
    return false;
}

// ----------------------------------------------------------------------------
// Safe memory helpers
// ----------------------------------------------------------------------------
inline bool ReadBytes(const void* src, void* dst, size_t len) {
    if (!IsMemoryReadable(src, len) || !dst) return false;
    std::memcpy(dst, src, len);
    return true;
}

inline bool WriteBytes(void* dst, const void* src, size_t len) {
    if (!dst || !src || len == 0) return false;
    if (!IsMemoryReadable(dst, len)) return false;

    DWORD oldProtect = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldProtect)) return false;
    std::memcpy(dst, src, len);
    VirtualProtect(dst, len, oldProtect, &oldProtect);
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    return true;
}

inline bool ReadU8(const void* ptr, uint8_t& out) {
    return ReadBytes(ptr, &out, sizeof(out));
}

inline bool ReadU16(const void* ptr, uint16_t& out) {
    return ReadBytes(ptr, &out, sizeof(out));
}

inline bool ReadU32(const void* ptr, uint32_t& out) {
    return ReadBytes(ptr, &out, sizeof(out));
}

inline bool ReadFloat(const void* ptr, float& out) {
    return ReadBytes(ptr, &out, sizeof(out));
}

inline bool ReadPointer(const void* ptr, void*& out) {
    return ReadBytes(ptr, &out, sizeof(out));
}

inline bool WriteU8(void* ptr, uint8_t value) {
    return WriteBytes(ptr, &value, sizeof(value));
}

inline bool WriteU32(void* ptr, uint32_t value) {
    return WriteBytes(ptr, &value, sizeof(value));
}

inline bool WriteFloat(void* ptr, float value) {
    return WriteBytes(ptr, &value, sizeof(value));
}

// ----------------------------------------------------------------------------
// INI helpers (file beside the DLL/ASI, see g_iniPath)
// ----------------------------------------------------------------------------
inline int IniReadInt(const char* section, const char* key, int defaultValue) {
    if (!g_iniPath[0]) return defaultValue;
    return (int)GetPrivateProfileIntA(section, key, defaultValue, g_iniPath);
}

inline bool IniReadBool(const char* section, const char* key, bool defaultValue) {
    return IniReadInt(section, key, defaultValue ? 1 : 0) != 0;
}

inline void IniReadString(const char* section, const char* key, const char* defaultValue,
                          char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    out[0] = '\0';
    if (!g_iniPath[0]) {
        if (defaultValue) std::snprintf(out, outSize, "%s", defaultValue);
        return;
    }
    GetPrivateProfileStringA(section, key, defaultValue ? defaultValue : "",
        out, static_cast<DWORD>(outSize), g_iniPath);
}

inline bool IniWriteString(const char* section, const char* key, const char* value) {
    if (!g_iniPath[0]) return false;
    return WritePrivateProfileStringA(section, key, value ? value : "", g_iniPath) != 0;
}

inline bool IniWriteInt(const char* section, const char* key, int value) {
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%d", value);
    return IniWriteString(section, key, text);
}

inline bool IniWriteBool(const char* section, const char* key, bool value) {
    return IniWriteString(section, key, value ? "true" : "false");
}

// Creates the INI file with default values if it does not exist yet.
inline void IniCreateIfMissing(const char* section, const char* key, const char* defaultValue) {
    if (!g_iniPath[0]) return;
    if (GetFileAttributesA(g_iniPath) == INVALID_FILE_ATTRIBUTES) {
        WritePrivateProfileStringA(section, key, defaultValue ? defaultValue : "", g_iniPath);
    }
}

// ----------------------------------------------------------------------------
// Crash logger (Vectored Exception Handler)
// ----------------------------------------------------------------------------
// Writes exception code, faulting address (as game+offset), registers and an
// EBP backtrace to the plugin log file. Uses Win32 file calls only, so it is
// safe to call from a crashed process and works with every compiler.
inline void CrashLogWriteRaw(const char* text) {
    if (!text || !g_logPath[0]) return;
    HANDLE h = CreateFileA(g_logPath, FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
    CloseHandle(h);
}

inline const char* ExceptionCodeName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:      return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_BREAKPOINT:            return "EXCEPTION_BREAKPOINT";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:    return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_ILLEGAL_INSTRUCTION:   return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case EXCEPTION_PRIV_INSTRUCTION:      return "EXCEPTION_PRIV_INSTRUCTION";
    case EXCEPTION_STACK_OVERFLOW:        return "EXCEPTION_STACK_OVERFLOW";
    default:                              return "EXCEPTION";
    }
}

inline LONG CALLBACK CrashLogger(PEXCEPTION_POINTERS info) {
    if (!info || !info->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;

    const EXCEPTION_RECORD* rec = info->ExceptionRecord;
    const CONTEXT* ctx = info->ContextRecord;

    char line[1024];
    const char* name = ExceptionCodeName(rec->ExceptionCode);
    const uintptr_t addr = reinterpret_cast<uintptr_t>(rec->ExceptionAddress);
    const uintptr_t rel = (g_gameBase != 0 && addr >= g_gameBase) ? (addr - g_gameBase) : 0;

    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2) {
        std::snprintf(line, sizeof(line),
            "[CRASH] %s (0x%08X) at 0x%08X (game+0x%08X): %s address 0x%08X\n",
            name, static_cast<unsigned>(rec->ExceptionCode),
            static_cast<unsigned>(addr), static_cast<unsigned>(rel),
            rec->ExceptionInformation[0] == 0 ? "read" : "write",
            static_cast<unsigned>(rec->ExceptionInformation[1]));
    } else {
        std::snprintf(line, sizeof(line),
            "[CRASH] %s (0x%08X) at 0x%08X (game+0x%08X)\n",
            name, static_cast<unsigned>(rec->ExceptionCode),
            static_cast<unsigned>(addr), static_cast<unsigned>(rel));
    }
    CrashLogWriteRaw(line);

#if defined(_M_IX86) || defined(__i386__)
    if (ctx) {
        std::snprintf(line, sizeof(line),
            "[CRASH] EAX=%08X EBX=%08X ECX=%08X EDX=%08X ESI=%08X EDI=%08X EBP=%08X ESP=%08X EIP=%08X\n",
            static_cast<unsigned>(ctx->Eax), static_cast<unsigned>(ctx->Ebx),
            static_cast<unsigned>(ctx->Ecx), static_cast<unsigned>(ctx->Edx),
            static_cast<unsigned>(ctx->Esi), static_cast<unsigned>(ctx->Edi),
            static_cast<unsigned>(ctx->Ebp), static_cast<unsigned>(ctx->Esp),
            static_cast<unsigned>(ctx->Eip));
        CrashLogWriteRaw(line);

        // Walk the EBP chain (max 8 frames).
        uintptr_t ebp = ctx->Ebp;
        for (int i = 0; i < 8; ++i) {
            if (!IsMemoryReadable(reinterpret_cast<const void*>(ebp), 8)) break;
            uintptr_t next = 0;
            uintptr_t ret = 0;
            std::memcpy(&next, reinterpret_cast<const void*>(ebp), 4);
            std::memcpy(&ret, reinterpret_cast<const void*>(ebp + 4), 4);
            if (ret == 0) break;
            const uintptr_t retRel = (g_gameBase != 0 && ret >= g_gameBase) ? (ret - g_gameBase) : 0;
            std::snprintf(line, sizeof(line), "[CRASH] FRAME+%d: 0x%08X (game+0x%08X)\n",
                i, static_cast<unsigned>(ret), static_cast<unsigned>(retRel));
            CrashLogWriteRaw(line);
            if (next <= ebp || next - ebp > 0x100000) break;
            ebp = next;
        }
    }
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}

inline PVOID InstallCrashLogger() {
    return AddVectoredExceptionHandler(1, &CrashLogger);
}

inline void RemoveCrashLogger(PVOID handle) {
    if (handle) RemoveVectoredExceptionHandler(handle);
}

} // namespace StartopiaTemplate

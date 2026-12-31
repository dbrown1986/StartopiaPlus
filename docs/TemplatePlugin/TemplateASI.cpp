// ============================================================================
// Startopia+ Plugin Template - ASI entry point
// ============================================================================
// The Startopia+ loader treats .asi files exactly like .dll files: it scans
// <Startopia>\plugins\ for *.dll and *.asi, calls DllMain through LoadLibrary,
// and then calls the optional InitializeASI export.
//
// This template shows the ASI style: DllMain does almost nothing, and all
// startup work happens in InitializeASI(). Build it as a 32-bit DLL and rename
// the output file from TemplatePlugin.dll to TemplatePlugin.asi.
//
// Rename TemplatePlugin / TEMPLATE_PLUGIN_SOURCE to your plugin name. For the
// loader "status" command, the source name must match the file name without
// its .dll / .asi extension.
// ============================================================================

#define TEMPLATE_PLUGIN_SOURCE "TemplatePlugin"

// Set to 1 to compile the MinHook pass-through example below.
// Requires linking Shared/MinHook (see README.md).
#define TEMPLATE_ENABLE_EXAMPLE_HOOK 0

// Some tools load an .asi without calling InitializeASI (for example a plain
// DllMain-only ASI loader). Set this to 1 to start from DllMain as well.
// StartopiaPluginsLoader.dll calls DllMain and then InitializeASI, so the
// default of 0 avoids starting twice.
#define TEMPLATE_START_IN_DLLMAIN 0

#include "StartopiaTemplate.h"

#if TEMPLATE_ENABLE_EXAMPLE_HOOK
#include "MinHook.h"
#endif

namespace ST = StartopiaTemplate;

static bool  g_initialized = false;
static PVOID g_crashLogger = nullptr;

#if TEMPLATE_ENABLE_EXAMPLE_HOOK
// ----------------------------------------------------------------------------
// Example MinHook detour
// ----------------------------------------------------------------------------
// Hooks frontendUpdate on the running build, logs the first call, then passes
// the call through unchanged. Replace the target and arguments with your own.
//   bool __thiscall frontendUpdate(void* frontendMgr, char mode);
typedef bool(__thiscall* tFrontendUpdate)(void* frontendMgr, char mode);

static tFrontendUpdate oFrontendUpdate = nullptr;
static void*           g_frontendUpdateTarget = nullptr;

static bool __thiscall hkFrontendUpdate(void* frontendMgr, char mode) {
    static bool firstCallLogged = false;
    if (!firstCallLogged) {
        firstCallLogged = true;
        ST::LogInfo("hkFrontendUpdate first call: fm=0x%08X mode=%d",
            static_cast<unsigned>(reinterpret_cast<uintptr_t>(frontendMgr)),
            static_cast<int>(mode));
    }

    if (oFrontendUpdate) {
        return oFrontendUpdate(frontendMgr, mode);
    }
    return false;
}

static bool InstallExampleHook() {
    if (!ST::g_buildDetected) {
        ST::LogWarn("Unknown game build; example hook skipped.");
        return false;
    }

    const DWORD va = ST::g_build.frontendUpdate;
    g_frontendUpdateTarget = reinterpret_cast<void*>(ST::ToRuntimeAddress(va));
    if (!g_frontendUpdateTarget) {
        ST::LogError("frontendUpdate address is not available on %s.", ST::g_build.label);
        return false;
    }

    MH_STATUS initStatus = MH_Initialize();
    if (initStatus != MH_OK && initStatus != MH_ERROR_ALREADY_INITIALIZED) {
        ST::LogError("MH_Initialize failed (status=%d).", static_cast<int>(initStatus));
        return false;
    }

    MH_STATUS status = MH_CreateHook(g_frontendUpdateTarget,
        reinterpret_cast<LPVOID>(&hkFrontendUpdate),
        reinterpret_cast<LPVOID*>(&oFrontendUpdate));
    if (status != MH_OK) {
        ST::LogError("MH_CreateHook failed on frontendUpdate 0x%08X (status=%d).",
            static_cast<unsigned>(va), static_cast<int>(status));
        return false;
    }

    status = MH_EnableHook(g_frontendUpdateTarget);
    if (status != MH_OK) {
        ST::LogError("MH_EnableHook failed on frontendUpdate (status=%d).",
            static_cast<int>(status));
        MH_RemoveHook(g_frontendUpdateTarget);
        g_frontendUpdateTarget = nullptr;
        return false;
    }

    ST::LogInfo("Hooked frontendUpdate at 0x%08X (%s).",
        static_cast<unsigned>(va), ST::g_build.label);
    return true;
}

static void RemoveExampleHook() {
    if (g_frontendUpdateTarget) {
        MH_DisableHook(g_frontendUpdateTarget);
        MH_RemoveHook(g_frontendUpdateTarget);
        g_frontendUpdateTarget = nullptr;
    }
    oFrontendUpdate = nullptr;
}
#endif // TEMPLATE_ENABLE_EXAMPLE_HOOK

// ----------------------------------------------------------------------------
// Worker thread: all startup work happens here, not in DllMain
// ----------------------------------------------------------------------------
static DWORD WINAPI PluginWorker(LPVOID /*parameter*/) {
    // Small delay lets the game finish very early startup before we touch it.
    Sleep(1000);

    ST::InitPaths(ST::g_selfModule);

    g_crashLogger = ST::InstallCrashLogger();
    if (g_crashLogger) {
        ST::LogInfo("Crash logger installed.");
    }

    ST::LogInfo("Plugin starting (console=%s).",
        ST::IsLoaderConsoleEnabled() ? "on" : "off");

    if (!ST::DetectBuild()) {
        ST::SetStatus("idle (unknown game build)");
        return 0;
    }

    // ------------------------------------------------------------------------
    // Your setup goes here. Examples:
    //   - Read settings with ST::IniReadBool / ST::IniReadInt / ST::IniReadString.
    //   - Read game state with ST::ReadU32 / ST::ReadFloat / ST::ReadPointer.
    //   - Install hooks with MinHook, or patch bytes with ST::WriteBytes.
    // ------------------------------------------------------------------------
#if TEMPLATE_ENABLE_EXAMPLE_HOOK
    InstallExampleHook();
#endif

    ST::LogInfo("Plugin ready.");
    ST::SetStatus("ready");
    return 0;
}

// ----------------------------------------------------------------------------
// Entry points
// ----------------------------------------------------------------------------
extern "C" void StartTemplatePlugin(HMODULE hModule) {
    if (g_initialized) return;
    g_initialized = true;

    ST::g_selfModule = hModule;
    ST::g_source = TEMPLATE_PLUGIN_SOURCE;

    HANDLE thread = CreateThread(nullptr, 0, PluginWorker, nullptr, 0, nullptr);
    if (thread) {
        CloseHandle(thread);
    }
    else {
        ST::LogError("CreateThread failed (error=%lu).", static_cast<unsigned long>(GetLastError()));
    }
}

// StartopiaPluginsLoader.dll looks up this export after LoadLibrary.
extern "C" __declspec(dllexport) void InitializeASI() {
    StartTemplatePlugin(ST::g_selfModule);
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        ST::g_selfModule = hModule;
        ST::g_source = TEMPLATE_PLUGIN_SOURCE;
#if TEMPLATE_START_IN_DLLMAIN
        StartTemplatePlugin(hModule);
#endif
    }
    else if (reason == DLL_PROCESS_DETACH) {
#if TEMPLATE_ENABLE_EXAMPLE_HOOK
        RemoveExampleHook();
#endif
        ST::RemoveCrashLogger(g_crashLogger);
        g_crashLogger = nullptr;
        ST::SetStatus("stopped");
    }
    return TRUE;
}

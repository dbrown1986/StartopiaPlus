#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstring>
#include <tlhelp32.h>
#include "StartopiaPluginAPI.h"

#if defined(_MSC_VER)
#pragma comment(lib, "user32.lib")
#endif

#if defined(_MSC_VER)
#pragma comment(linker, "/export:CloseDriver=C:\\Windows\\SysWOW64\\winmm.CloseDriver")
#pragma comment(linker, "/export:DefDriverProc=C:\\Windows\\SysWOW64\\winmm.DefDriverProc")
#pragma comment(linker, "/export:DriverCallback=C:\\Windows\\SysWOW64\\winmm.DriverCallback")
#pragma comment(linker, "/export:DrvGetModuleHandle=C:\\Windows\\SysWOW64\\winmm.DrvGetModuleHandle")
#pragma comment(linker, "/export:GetDriverModuleHandle=C:\\Windows\\SysWOW64\\winmm.GetDriverModuleHandle")
#pragma comment(linker, "/export:OpenDriver=C:\\Windows\\SysWOW64\\winmm.OpenDriver")
#pragma comment(linker, "/export:PlaySound=C:\\Windows\\SysWOW64\\winmm.PlaySound")
#pragma comment(linker, "/export:PlaySoundA=C:\\Windows\\SysWOW64\\winmm.PlaySoundA")
#pragma comment(linker, "/export:PlaySoundW=C:\\Windows\\SysWOW64\\winmm.PlaySoundW")
#pragma comment(linker, "/export:SendDriverMessage=C:\\Windows\\SysWOW64\\winmm.SendDriverMessage")
#pragma comment(linker, "/export:auxGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.auxGetDevCapsA")
#pragma comment(linker, "/export:auxGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.auxGetDevCapsW")
#pragma comment(linker, "/export:auxGetNumDevs=C:\\Windows\\SysWOW64\\winmm.auxGetNumDevs")
#pragma comment(linker, "/export:auxGetVolume=C:\\Windows\\SysWOW64\\winmm.auxGetVolume")
#pragma comment(linker, "/export:auxOutMessage=C:\\Windows\\SysWOW64\\winmm.auxOutMessage")
#pragma comment(linker, "/export:auxSetVolume=C:\\Windows\\SysWOW64\\winmm.auxSetVolume")
#pragma comment(linker, "/export:joyConfigChanged=C:\\Windows\\SysWOW64\\winmm.joyConfigChanged")
#pragma comment(linker, "/export:joyGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.joyGetDevCapsA")
#pragma comment(linker, "/export:joyGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.joyGetDevCapsW")
#pragma comment(linker, "/export:joyGetNumDevs=C:\\Windows\\SysWOW64\\winmm.joyGetNumDevs")
#pragma comment(linker, "/export:joyGetPos=C:\\Windows\\SysWOW64\\winmm.joyGetPos")
#pragma comment(linker, "/export:joyGetPosEx=C:\\Windows\\SysWOW64\\winmm.joyGetPosEx")
#pragma comment(linker, "/export:joyGetThreshold=C:\\Windows\\SysWOW64\\winmm.joyGetThreshold")
#pragma comment(linker, "/export:joyReleaseCapture=C:\\Windows\\SysWOW64\\winmm.joyReleaseCapture")
#pragma comment(linker, "/export:joySetCapture=C:\\Windows\\SysWOW64\\winmm.joySetCapture")
#pragma comment(linker, "/export:joySetThreshold=C:\\Windows\\SysWOW64\\winmm.joySetThreshold")
#pragma comment(linker, "/export:mciDriverNotify=C:\\Windows\\SysWOW64\\winmm.mciDriverNotify")
#pragma comment(linker, "/export:mciDriverYield=C:\\Windows\\SysWOW64\\winmm.mciDriverYield")
#pragma comment(linker, "/export:mciExecute=C:\\Windows\\SysWOW64\\winmm.mciExecute")
#pragma comment(linker, "/export:mciFreeCommandResource=C:\\Windows\\SysWOW64\\winmm.mciFreeCommandResource")
#pragma comment(linker, "/export:mciGetCreatorTask=C:\\Windows\\SysWOW64\\winmm.mciGetCreatorTask")
#pragma comment(linker, "/export:mciGetDeviceIDA=C:\\Windows\\SysWOW64\\winmm.mciGetDeviceIDA")
#pragma comment(linker, "/export:mciGetDeviceIDFromElementIDA=C:\\Windows\\SysWOW64\\winmm.mciGetDeviceIDFromElementIDA")
#pragma comment(linker, "/export:mciGetDeviceIDFromElementIDW=C:\\Windows\\SysWOW64\\winmm.mciGetDeviceIDFromElementIDW")
#pragma comment(linker, "/export:mciGetDeviceIDW=C:\\Windows\\SysWOW64\\winmm.mciGetDeviceIDW")
#pragma comment(linker, "/export:mciGetDriverData=C:\\Windows\\SysWOW64\\winmm.mciGetDriverData")
#pragma comment(linker, "/export:mciGetErrorStringA=C:\\Windows\\SysWOW64\\winmm.mciGetErrorStringA")
#pragma comment(linker, "/export:mciGetErrorStringW=C:\\Windows\\SysWOW64\\winmm.mciGetErrorStringW")
#pragma comment(linker, "/export:mciGetYieldProc=C:\\Windows\\SysWOW64\\winmm.mciGetYieldProc")
#pragma comment(linker, "/export:mciLoadCommandResource=C:\\Windows\\SysWOW64\\winmm.mciLoadCommandResource")
#pragma comment(linker, "/export:mciSendCommandA=C:\\Windows\\SysWOW64\\winmm.mciSendCommandA")
#pragma comment(linker, "/export:mciSendCommandW=C:\\Windows\\SysWOW64\\winmm.mciSendCommandW")
#pragma comment(linker, "/export:mciSendStringA=C:\\Windows\\SysWOW64\\winmm.mciSendStringA")
#pragma comment(linker, "/export:mciSendStringW=C:\\Windows\\SysWOW64\\winmm.mciSendStringW")
#pragma comment(linker, "/export:mciSetDriverData=C:\\Windows\\SysWOW64\\winmm.mciSetDriverData")
#pragma comment(linker, "/export:mciSetYieldProc=C:\\Windows\\SysWOW64\\winmm.mciSetYieldProc")
#pragma comment(linker, "/export:midiConnect=C:\\Windows\\SysWOW64\\winmm.midiConnect")
#pragma comment(linker, "/export:midiDisconnect=C:\\Windows\\SysWOW64\\winmm.midiDisconnect")
#pragma comment(linker, "/export:midiInAddBuffer=C:\\Windows\\SysWOW64\\winmm.midiInAddBuffer")
#pragma comment(linker, "/export:midiInClose=C:\\Windows\\SysWOW64\\winmm.midiInClose")
#pragma comment(linker, "/export:midiInGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.midiInGetDevCapsA")
#pragma comment(linker, "/export:midiInGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.midiInGetDevCapsW")
#pragma comment(linker, "/export:midiInGetErrorTextA=C:\\Windows\\SysWOW64\\winmm.midiInGetErrorTextA")
#pragma comment(linker, "/export:midiInGetErrorTextW=C:\\Windows\\SysWOW64\\winmm.midiInGetErrorTextW")
#pragma comment(linker, "/export:midiInGetID=C:\\Windows\\SysWOW64\\winmm.midiInGetID")
#pragma comment(linker, "/export:midiInGetNumDevs=C:\\Windows\\SysWOW64\\winmm.midiInGetNumDevs")
#pragma comment(linker, "/export:midiInMessage=C:\\Windows\\SysWOW64\\winmm.midiInMessage")
#pragma comment(linker, "/export:midiInOpen=C:\\Windows\\SysWOW64\\winmm.midiInOpen")
#pragma comment(linker, "/export:midiInPrepareHeader=C:\\Windows\\SysWOW64\\winmm.midiInPrepareHeader")
#pragma comment(linker, "/export:midiInReset=C:\\Windows\\SysWOW64\\winmm.midiInReset")
#pragma comment(linker, "/export:midiInStart=C:\\Windows\\SysWOW64\\winmm.midiInStart")
#pragma comment(linker, "/export:midiInStop=C:\\Windows\\SysWOW64\\winmm.midiInStop")
#pragma comment(linker, "/export:midiInUnprepareHeader=C:\\Windows\\SysWOW64\\winmm.midiInUnprepareHeader")
#pragma comment(linker, "/export:midiOutCacheDrumPatches=C:\\Windows\\SysWOW64\\winmm.midiOutCacheDrumPatches")
#pragma comment(linker, "/export:midiOutCachePatches=C:\\Windows\\SysWOW64\\winmm.midiOutCachePatches")
#pragma comment(linker, "/export:midiOutClose=C:\\Windows\\SysWOW64\\winmm.midiOutClose")
#pragma comment(linker, "/export:midiOutGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.midiOutGetDevCapsA")
#pragma comment(linker, "/export:midiOutGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.midiOutGetDevCapsW")
#pragma comment(linker, "/export:midiOutGetErrorTextA=C:\\Windows\\SysWOW64\\winmm.midiOutGetErrorTextA")
#pragma comment(linker, "/export:midiOutGetErrorTextW=C:\\Windows\\SysWOW64\\winmm.midiOutGetErrorTextW")
#pragma comment(linker, "/export:midiOutGetID=C:\\Windows\\SysWOW64\\winmm.midiOutGetID")
#pragma comment(linker, "/export:midiOutGetNumDevs=C:\\Windows\\SysWOW64\\winmm.midiOutGetNumDevs")
#pragma comment(linker, "/export:midiOutGetVolume=C:\\Windows\\SysWOW64\\winmm.midiOutGetVolume")
#pragma comment(linker, "/export:midiOutLongMsg=C:\\Windows\\SysWOW64\\winmm.midiOutLongMsg")
#pragma comment(linker, "/export:midiOutMessage=C:\\Windows\\SysWOW64\\winmm.midiOutMessage")
#pragma comment(linker, "/export:midiOutOpen=C:\\Windows\\SysWOW64\\winmm.midiOutOpen")
#pragma comment(linker, "/export:midiOutPrepareHeader=C:\\Windows\\SysWOW64\\winmm.midiOutPrepareHeader")
#pragma comment(linker, "/export:midiOutReset=C:\\Windows\\SysWOW64\\winmm.midiOutReset")
#pragma comment(linker, "/export:midiOutSetVolume=C:\\Windows\\SysWOW64\\winmm.midiOutSetVolume")
#pragma comment(linker, "/export:midiOutShortMsg=C:\\Windows\\SysWOW64\\winmm.midiOutShortMsg")
#pragma comment(linker, "/export:midiOutUnprepareHeader=C:\\Windows\\SysWOW64\\winmm.midiOutUnprepareHeader")
#pragma comment(linker, "/export:midiStreamClose=C:\\Windows\\SysWOW64\\winmm.midiStreamClose")
#pragma comment(linker, "/export:midiStreamOpen=C:\\Windows\\SysWOW64\\winmm.midiStreamOpen")
#pragma comment(linker, "/export:midiStreamOut=C:\\Windows\\SysWOW64\\winmm.midiStreamOut")
#pragma comment(linker, "/export:midiStreamPause=C:\\Windows\\SysWOW64\\winmm.midiStreamPause")
#pragma comment(linker, "/export:midiStreamPosition=C:\\Windows\\SysWOW64\\winmm.midiStreamPosition")
#pragma comment(linker, "/export:midiStreamProperty=C:\\Windows\\SysWOW64\\winmm.midiStreamProperty")
#pragma comment(linker, "/export:midiStreamRestart=C:\\Windows\\SysWOW64\\winmm.midiStreamRestart")
#pragma comment(linker, "/export:midiStreamStop=C:\\Windows\\SysWOW64\\winmm.midiStreamStop")
#pragma comment(linker, "/export:mixerClose=C:\\Windows\\SysWOW64\\winmm.mixerClose")
#pragma comment(linker, "/export:mixerGetControlDetailsA=C:\\Windows\\SysWOW64\\winmm.mixerGetControlDetailsA")
#pragma comment(linker, "/export:mixerGetControlDetailsW=C:\\Windows\\SysWOW64\\winmm.mixerGetControlDetailsW")
#pragma comment(linker, "/export:mixerGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.mixerGetDevCapsA")
#pragma comment(linker, "/export:mixerGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.mixerGetDevCapsW")
#pragma comment(linker, "/export:mixerGetID=C:\\Windows\\SysWOW64\\winmm.mixerGetID")
#pragma comment(linker, "/export:mixerGetLineControlsA=C:\\Windows\\SysWOW64\\winmm.mixerGetLineControlsA")
#pragma comment(linker, "/export:mixerGetLineControlsW=C:\\Windows\\SysWOW64\\winmm.mixerGetLineControlsW")
#pragma comment(linker, "/export:mixerGetLineInfoA=C:\\Windows\\SysWOW64\\winmm.mixerGetLineInfoA")
#pragma comment(linker, "/export:mixerGetLineInfoW=C:\\Windows\\SysWOW64\\winmm.mixerGetLineInfoW")
#pragma comment(linker, "/export:mixerGetNumDevs=C:\\Windows\\SysWOW64\\winmm.mixerGetNumDevs")
#pragma comment(linker, "/export:mixerMessage=C:\\Windows\\SysWOW64\\winmm.mixerMessage")
#pragma comment(linker, "/export:mixerOpen=C:\\Windows\\SysWOW64\\winmm.mixerOpen")
#pragma comment(linker, "/export:mixerSetControlDetails=C:\\Windows\\SysWOW64\\winmm.mixerSetControlDetails")
#pragma comment(linker, "/export:mmDrvInstall=C:\\Windows\\SysWOW64\\winmm.mmDrvInstall")
#pragma comment(linker, "/export:mmGetCurrentTask=C:\\Windows\\SysWOW64\\winmm.mmGetCurrentTask")
#pragma comment(linker, "/export:mmTaskBlock=C:\\Windows\\SysWOW64\\winmm.mmTaskBlock")
#pragma comment(linker, "/export:mmTaskCreate=C:\\Windows\\SysWOW64\\winmm.mmTaskCreate")
#pragma comment(linker, "/export:mmTaskSignal=C:\\Windows\\SysWOW64\\winmm.mmTaskSignal")
#pragma comment(linker, "/export:mmTaskYield=C:\\Windows\\SysWOW64\\winmm.mmTaskYield")
#pragma comment(linker, "/export:mmioAdvance=C:\\Windows\\SysWOW64\\winmm.mmioAdvance")
#pragma comment(linker, "/export:mmioAscend=C:\\Windows\\SysWOW64\\winmm.mmioAscend")
#pragma comment(linker, "/export:mmioClose=C:\\Windows\\SysWOW64\\winmm.mmioClose")
#pragma comment(linker, "/export:mmioCreateChunk=C:\\Windows\\SysWOW64\\winmm.mmioCreateChunk")
#pragma comment(linker, "/export:mmioDescend=C:\\Windows\\SysWOW64\\winmm.mmioDescend")
#pragma comment(linker, "/export:mmioFlush=C:\\Windows\\SysWOW64\\winmm.mmioFlush")
#pragma comment(linker, "/export:mmioGetInfo=C:\\Windows\\SysWOW64\\winmm.mmioGetInfo")
#pragma comment(linker, "/export:mmioInstallIOProcA=C:\\Windows\\SysWOW64\\winmm.mmioInstallIOProcA")
#pragma comment(linker, "/export:mmioInstallIOProcW=C:\\Windows\\SysWOW64\\winmm.mmioInstallIOProcW")
#pragma comment(linker, "/export:mmioOpenA=C:\\Windows\\SysWOW64\\winmm.mmioOpenA")
#pragma comment(linker, "/export:mmioOpenW=C:\\Windows\\SysWOW64\\winmm.mmioOpenW")
#pragma comment(linker, "/export:mmioRead=C:\\Windows\\SysWOW64\\winmm.mmioRead")
#pragma comment(linker, "/export:mmioRenameA=C:\\Windows\\SysWOW64\\winmm.mmioRenameA")
#pragma comment(linker, "/export:mmioRenameW=C:\\Windows\\SysWOW64\\winmm.mmioRenameW")
#pragma comment(linker, "/export:mmioSeek=C:\\Windows\\SysWOW64\\winmm.mmioSeek")
#pragma comment(linker, "/export:mmioSendMessage=C:\\Windows\\SysWOW64\\winmm.mmioSendMessage")
#pragma comment(linker, "/export:mmioSetBuffer=C:\\Windows\\SysWOW64\\winmm.mmioSetBuffer")
#pragma comment(linker, "/export:mmioSetInfo=C:\\Windows\\SysWOW64\\winmm.mmioSetInfo")
#pragma comment(linker, "/export:mmioStringToFOURCCA=C:\\Windows\\SysWOW64\\winmm.mmioStringToFOURCCA")
#pragma comment(linker, "/export:mmioStringToFOURCCW=C:\\Windows\\SysWOW64\\winmm.mmioStringToFOURCCW")
#pragma comment(linker, "/export:mmioWrite=C:\\Windows\\SysWOW64\\winmm.mmioWrite")
#pragma comment(linker, "/export:mmsystemGetVersion=C:\\Windows\\SysWOW64\\winmm.mmsystemGetVersion")
#pragma comment(linker, "/export:sndPlaySoundA=C:\\Windows\\SysWOW64\\winmm.sndPlaySoundA")
#pragma comment(linker, "/export:sndPlaySoundW=C:\\Windows\\SysWOW64\\winmm.sndPlaySoundW")
#pragma comment(linker, "/export:timeBeginPeriod=C:\\Windows\\SysWOW64\\winmm.timeBeginPeriod")
#pragma comment(linker, "/export:timeEndPeriod=C:\\Windows\\SysWOW64\\winmm.timeEndPeriod")
#pragma comment(linker, "/export:timeGetDevCaps=C:\\Windows\\SysWOW64\\winmm.timeGetDevCaps")
#pragma comment(linker, "/export:timeGetSystemTime=C:\\Windows\\SysWOW64\\winmm.timeGetSystemTime")
#pragma comment(linker, "/export:timeGetTime=C:\\Windows\\SysWOW64\\winmm.timeGetTime")
#pragma comment(linker, "/export:timeKillEvent=C:\\Windows\\SysWOW64\\winmm.timeKillEvent")
#pragma comment(linker, "/export:timeSetEvent=C:\\Windows\\SysWOW64\\winmm.timeSetEvent")
#pragma comment(linker, "/export:waveInAddBuffer=C:\\Windows\\SysWOW64\\winmm.waveInAddBuffer")
#pragma comment(linker, "/export:waveInClose=C:\\Windows\\SysWOW64\\winmm.waveInClose")
#pragma comment(linker, "/export:waveInGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.waveInGetDevCapsA")
#pragma comment(linker, "/export:waveInGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.waveInGetDevCapsW")
#pragma comment(linker, "/export:waveInGetErrorTextA=C:\\Windows\\SysWOW64\\winmm.waveInGetErrorTextA")
#pragma comment(linker, "/export:waveInGetErrorTextW=C:\\Windows\\SysWOW64\\winmm.waveInGetErrorTextW")
#pragma comment(linker, "/export:waveInGetID=C:\\Windows\\SysWOW64\\winmm.waveInGetID")
#pragma comment(linker, "/export:waveInGetNumDevs=C:\\Windows\\SysWOW64\\winmm.waveInGetNumDevs")
#pragma comment(linker, "/export:waveInGetPosition=C:\\Windows\\SysWOW64\\winmm.waveInGetPosition")
#pragma comment(linker, "/export:waveInMessage=C:\\Windows\\SysWOW64\\winmm.waveInMessage")
#pragma comment(linker, "/export:waveInOpen=C:\\Windows\\SysWOW64\\winmm.waveInOpen")
#pragma comment(linker, "/export:waveInPrepareHeader=C:\\Windows\\SysWOW64\\winmm.waveInPrepareHeader")
#pragma comment(linker, "/export:waveInReset=C:\\Windows\\SysWOW64\\winmm.waveInReset")
#pragma comment(linker, "/export:waveInStart=C:\\Windows\\SysWOW64\\winmm.waveInStart")
#pragma comment(linker, "/export:waveInStop=C:\\Windows\\SysWOW64\\winmm.waveInStop")
#pragma comment(linker, "/export:waveInUnprepareHeader=C:\\Windows\\SysWOW64\\winmm.waveInUnprepareHeader")
#pragma comment(linker, "/export:waveOutBreakLoop=C:\\Windows\\SysWOW64\\winmm.waveOutBreakLoop")
#pragma comment(linker, "/export:waveOutClose=C:\\Windows\\SysWOW64\\winmm.waveOutClose")
#pragma comment(linker, "/export:waveOutGetDevCapsA=C:\\Windows\\SysWOW64\\winmm.waveOutGetDevCapsA")
#pragma comment(linker, "/export:waveOutGetDevCapsW=C:\\Windows\\SysWOW64\\winmm.waveOutGetDevCapsW")
#pragma comment(linker, "/export:waveOutGetErrorTextA=C:\\Windows\\SysWOW64\\winmm.waveOutGetErrorTextA")
#pragma comment(linker, "/export:waveOutGetErrorTextW=C:\\Windows\\SysWOW64\\winmm.waveOutGetErrorTextW")
#pragma comment(linker, "/export:waveOutGetID=C:\\Windows\\SysWOW64\\winmm.waveOutGetID")
#pragma comment(linker, "/export:waveOutGetNumDevs=C:\\Windows\\SysWOW64\\winmm.waveOutGetNumDevs")
#pragma comment(linker, "/export:waveOutGetPitch=C:\\Windows\\SysWOW64\\winmm.waveOutGetPitch")
#pragma comment(linker, "/export:waveOutGetPlaybackRate=C:\\Windows\\SysWOW64\\winmm.waveOutGetPlaybackRate")
#pragma comment(linker, "/export:waveOutGetPosition=C:\\Windows\\SysWOW64\\winmm.waveOutGetPosition")
#pragma comment(linker, "/export:waveOutGetVolume=C:\\Windows\\SysWOW64\\winmm.waveOutGetVolume")
#pragma comment(linker, "/export:waveOutMessage=C:\\Windows\\SysWOW64\\winmm.waveOutMessage")
#pragma comment(linker, "/export:waveOutOpen=C:\\Windows\\SysWOW64\\winmm.waveOutOpen")
#pragma comment(linker, "/export:waveOutPause=C:\\Windows\\SysWOW64\\winmm.waveOutPause")
#pragma comment(linker, "/export:waveOutPrepareHeader=C:\\Windows\\SysWOW64\\winmm.waveOutPrepareHeader")
#pragma comment(linker, "/export:waveOutReset=C:\\Windows\\SysWOW64\\winmm.waveOutReset")
#pragma comment(linker, "/export:waveOutRestart=C:\\Windows\\SysWOW64\\winmm.waveOutRestart")
#pragma comment(linker, "/export:waveOutSetPitch=C:\\Windows\\SysWOW64\\winmm.waveOutSetPitch")
#pragma comment(linker, "/export:waveOutSetPlaybackRate=C:\\Windows\\SysWOW64\\winmm.waveOutSetPlaybackRate")
#pragma comment(linker, "/export:waveOutSetVolume=C:\\Windows\\SysWOW64\\winmm.waveOutSetVolume")
#pragma comment(linker, "/export:waveOutUnprepareHeader=C:\\Windows\\SysWOW64\\winmm.waveOutUnprepareHeader")
#pragma comment(linker, "/export:waveOutWrite=C:\\Windows\\SysWOW64\\winmm.waveOutWrite")
#endif

struct LoadedPluginInfo {
    std::string fileName;
    HMODULE module;
    unsigned long loadMs;
    unsigned long initMs;
    bool hasInitializeASI;
    char status[256];
};
static std::vector<LoadedPluginInfo> g_loadedPlugins;
static CRITICAL_SECTION g_pluginLock;
static bool g_pluginLockReady = false;

// =============================================================================
// Diagnostics: persistent log, optional CLI console, crash logger, watchdog
//
// The loader stays in the game process for the whole session. The watchdog
// checks the game's main message thread every second. If that thread stops
// answering, or the process crashes, it writes the thread states, module
// names and stack frames to StartopiaPlugins.log. The module names show if a
// plugin or the engine itself is the cause. Settings live in
// StartopiaPlugins.ini under [Diagnostics]. The optional CLI and third-party
// log mirror live under [Console].
// =============================================================================
static FILE* g_log = nullptr;
static CRITICAL_SECTION g_logLock;
static bool g_logLockReady = false;
static DWORD g_startTick = 0;
static DWORD g_mainThreadId = 0;
static char g_gameDir[MAX_PATH] = {};
static char g_pluginDir[MAX_PATH] = {};
static volatile LONG g_crashLogBusy = 0;
static volatile LONG g_crashCount = 0;
static volatile LONG g_watchdogRunning = 0;
static HWND g_gameHwnd = nullptr;

struct ConsoleConfig {
    int enabled;
    int mirrorLogs;
    int captureDebugOutput;
    int mirrorPollMs;
};
static ConsoleConfig g_consoleCfg = { 0, 1, 1, 500 };

static CRITICAL_SECTION g_consoleLock;
static bool g_consoleLockReady = false;
static CRITICAL_SECTION g_mirrorLock;
static bool g_mirrorLockReady = false;
static HANDLE g_consoleOut = nullptr;
static HANDLE g_consoleIn = nullptr;
static std::vector<std::string> g_consoleBacklog;
static bool g_consoleReady = false;
static char g_consoleFilter[128] = {};
static volatile LONG g_consoleRunning = 0;
static volatile LONG g_consolePaused = 0;
static volatile LONG g_mirrorRunning = 0;
static const size_t kConsoleBacklogLimit = 2000;

static void ConsolePrint(const char* text, bool applyFilter);

struct DiagConfig {
    int watchdog;
    int intervalMs;
    int stallMs;
    int heartbeatMs;
    int threadDumpMs;
    int dumpThreads;
    int maxLogKB;
};
static DiagConfig g_cfg = { 1, 1000, 3000, 3000, 5000, 1, 4096 };

struct ModuleEntry {
    uintptr_t base;
    uint32_t size;
    char name[128];
    char path[MAX_PATH];
};

struct ModuleList {
    ModuleEntry items[256];
    int count;
};

static void Log(const char* fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    SYSTEMTIME st;
    GetLocalTime(&st);
    char line[1280];
    std::snprintf(line, sizeof(line), "[%02u:%02u:%02u.%03u +%lums] %s\r\n",
        st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
        static_cast<unsigned long>(GetTickCount() - g_startTick), msg);

    if (!g_log) return;
    bool locked = false;
    if (g_logLockReady) {
        for (int i = 0; i < 2000; ++i) {
            if (TryEnterCriticalSection(&g_logLock)) {
                locked = true;
                break;
            }
            Sleep(0);
        }
    }
    std::fputs(line, g_log);
    std::fflush(g_log);

    // The log file always gets the line. The console is an optional second
    // sink. Lines written before the console is ready wait in a bounded queue.
    bool toConsole = false;
    if (g_consoleCfg.enabled) {
        if (!g_consoleReady) {
            if (g_consoleBacklog.size() < kConsoleBacklogLimit) {
                g_consoleBacklog.push_back(line);
            }
        } else {
            toConsole = true;
        }
    }
    if (locked) LeaveCriticalSection(&g_logLock);
    if (toConsole && InterlockedCompareExchange(&g_consolePaused, 0, 0) == 0) {
        ConsolePrint(line, true);
    }
}

static bool EqualsNoCase(const char* a, const char* b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (std::tolower(static_cast<unsigned char>(*a)) !=
            std::tolower(static_cast<unsigned char>(*b))) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static bool ContainsNoCase(const char* text, const char* needle)
{
    if (!text || !needle || needle[0] == '\0') return true;
    size_t needleLen = std::strlen(needle);
    for (const char* p = text; *p; ++p) {
        size_t i = 0;
        while (i < needleLen && p[i] &&
               std::tolower(static_cast<unsigned char>(p[i])) ==
               std::tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == needleLen) return true;
    }
    return false;
}

static std::string TrimCopy(const std::string& text)
{
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) ++start;
    size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(start, end - start);
}

static void ConsoleWriteRaw(const char* text)
{
    if (!g_consoleOut || !text) return;
    DWORD written = 0;
    DWORD len = static_cast<DWORD>(std::strlen(text));
    if (len == 0) return;
    if (!WriteConsoleA(g_consoleOut, text, len, &written, nullptr)) {
        WriteFile(g_consoleOut, text, len, &written, nullptr);
    }
}

static void ConsolePrint(const char* text, bool applyFilter)
{
    if (!g_consoleOut || !text) return;
    if (applyFilter && g_consoleFilter[0] != '\0' && !ContainsNoCase(text, g_consoleFilter)) return;

    std::string out(text);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    out += "\r\n";

    if (g_consoleLockReady) EnterCriticalSection(&g_consoleLock);
    ConsoleWriteRaw(out.c_str());
    if (g_consoleLockReady) LeaveCriticalSection(&g_consoleLock);
}

static void ConsolePrintf(const char* fmt, ...)
{
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    ConsolePrint(text, false);
}

static void ConsoleClear(void)
{
    if (!g_consoleOut) return;
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(g_consoleOut, &info)) return;
    DWORD cells = static_cast<DWORD>(info.dwSize.X) * static_cast<DWORD>(info.dwSize.Y);
    COORD home = { 0, 0 };
    DWORD written = 0;
    if (g_consoleLockReady) EnterCriticalSection(&g_consoleLock);
    FillConsoleOutputCharacterA(g_consoleOut, ' ', cells, home, &written);
    FillConsoleOutputAttribute(g_consoleOut, info.wAttributes, cells, home, &written);
    SetConsoleCursorPosition(g_consoleOut, home);
    if (g_consoleLockReady) LeaveCriticalSection(&g_consoleLock);
}

static void LogTaggedLines(const char* tag, const char* text, const char* level)
{
    if (!text) return;
    char buffer[2048];
    std::snprintf(buffer, sizeof(buffer), "%s", text);
    char* line = buffer;
    while (line && *line) {
        char* end = line;
        while (*end && *end != '\r' && *end != '\n') ++end;
        char saved = *end;
        *end = '\0';
        if (*line) {
            if (level && level[0] && !EqualsNoCase(level, "INFO")) {
                Log("[%s][%s] %s", tag, level, line);
            } else {
                Log("[%s] %s", tag, line);
            }
        }
        if (!saved) break;
        line = end + 1;
        while (*line == '\r' || *line == '\n') ++line;
    }
}

// Public loader API. Plugin DLLs find these exports with GetProcAddress.
extern "C" __declspec(dllexport) int __cdecl StartopiaPlusLogWrite(
    const char* source, const char* level, const char* message)
{
    if (!g_log || !message) return 0;
    if (!source || !source[0]) source = "plugin";
    LogTaggedLines(source, message, level);
    return 1;
}

static bool PluginSourceMatches(const std::string& fileName, const char* source)
{
    if (!source || !source[0]) return false;
    std::string base = fileName;
    size_t dot = base.find_last_of('.');
    if (dot != std::string::npos) base.resize(dot);
    return EqualsNoCase(base.c_str(), source);
}

extern "C" __declspec(dllexport) int __cdecl StartopiaPlusLogSetStatus(
    const char* source, const char* status)
{
    if (!source || !status || !g_pluginLockReady) return 0;
    EnterCriticalSection(&g_pluginLock);
    int found = 0;
    for (LoadedPluginInfo& plugin : g_loadedPlugins) {
        if (PluginSourceMatches(plugin.fileName, source)) {
            std::snprintf(plugin.status, sizeof(plugin.status), "%s", status);
            found = 1;
            break;
        }
    }
    LeaveCriticalSection(&g_pluginLock);
    return found;
}

extern "C" __declspec(dllexport) int __cdecl StartopiaPlusIsConsoleEnabled(void)
{
    return g_consoleCfg.enabled ? 1 : 0;
}

static std::vector<LoadedPluginInfo> PluginSnapshot(void)
{
    std::vector<LoadedPluginInfo> copy;
    if (!g_pluginLockReady) return copy;
    EnterCriticalSection(&g_pluginLock);
    copy = g_loadedPlugins;
    LeaveCriticalSection(&g_pluginLock);
    return copy;
}

// -----------------------------------------------------------------------------
// Optional third-party log mirror
// -----------------------------------------------------------------------------
struct MirrorFile {
    std::string name;
    unsigned long long offset;
    std::string pending;
    std::string signature;
};
static std::vector<MirrorFile> g_mirrorFiles;

static bool IsOwnLoaderLog(const std::string& name)
{
    return EqualsNoCase(name.c_str(), "StartopiaPlugins.log") ||
           EqualsNoCase(name.c_str(), "StartopiaPlugins.old.log");
}

static unsigned long long FileSizeA(const std::string& path)
{
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &fad)) return 0;
    return (static_cast<unsigned long long>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

static std::string ReadTailSignature(const std::string& path, unsigned long long endOffset)
{
    if (endOffset == 0) return std::string();
    HANDLE hFile = CreateFileA(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return std::string();
    unsigned long long len = endOffset < 64 ? endOffset : 64;
    LARGE_INTEGER pos;
    pos.QuadPart = static_cast<LONGLONG>(endOffset - len);
    char buf[64];
    DWORD got = 0;
    std::string sig;
    if (SetFilePointerEx(hFile, pos, nullptr, FILE_BEGIN) &&
        ReadFile(hFile, buf, static_cast<DWORD>(len), &got, nullptr) && got > 0) {
        sig.assign(buf, got);
    }
    CloseHandle(hFile);
    return sig;
}

static void InitMirrorBaselines(void)
{
    if (!g_consoleCfg.mirrorLogs || !g_mirrorLockReady) return;
    std::string dir(g_pluginDir);
    WIN32_FIND_DATAA fd{};
    HANDLE hFind = FindFirstFileA((dir + "*.log").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;
    EnterCriticalSection(&g_mirrorLock);
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::string name = fd.cFileName;
        if (IsOwnLoaderLog(name)) continue;
        MirrorFile mf;
        mf.name = name;
        mf.offset = FileSizeA(dir + name);
        mf.signature = ReadTailSignature(dir + name, mf.offset);
        g_mirrorFiles.push_back(mf);
    } while (FindNextFileA(hFind, &fd));
    LeaveCriticalSection(&g_mirrorLock);
    FindClose(hFind);
}

static std::string MirrorSourceName(const std::string& fileName)
{
    std::string name = fileName;
    size_t dot = name.find_last_of('.');
    if (dot != std::string::npos) name.resize(dot);
    return name;
}

static void PollMirrorLogs(void)
{
    if (!g_consoleCfg.mirrorLogs || !g_mirrorLockReady) return;
    std::vector<std::string> lines;
    std::string dir(g_pluginDir);

    EnterCriticalSection(&g_mirrorLock);
    WIN32_FIND_DATAA fd{};
    HANDLE hFind = FindFirstFileA((dir + "*.log").c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string name = fd.cFileName;
            if (IsOwnLoaderLog(name)) continue;

            MirrorFile* entry = nullptr;
            for (MirrorFile& mf : g_mirrorFiles) {
                if (EqualsNoCase(mf.name.c_str(), name.c_str())) { entry = &mf; break; }
            }
            if (!entry) {
                MirrorFile mf;
                mf.name = name;
                mf.offset = 0;
                g_mirrorFiles.push_back(mf);
                entry = &g_mirrorFiles.back();
            }

            std::string fullPath = dir + name;
            unsigned long long size = FileSizeA(fullPath);
            if (size < entry->offset) {
                // The plugin reopened its log in write mode. Start again at 0.
                entry->offset = 0;
                entry->pending.clear();
                entry->signature.clear();
            }
            if (size <= entry->offset) continue;

            HANDLE hFile = CreateFileA(fullPath.c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (hFile == INVALID_HANDLE_VALUE) continue;

            // If the bytes before the old offset changed, the file was
            // truncated and refilled before this poll. Start again at 0.
            if (entry->offset > 0 && !entry->signature.empty() &&
                entry->offset >= entry->signature.size()) {
                LARGE_INTEGER sigPos;
                sigPos.QuadPart = static_cast<LONGLONG>(entry->offset - entry->signature.size());
                char sigBuf[64];
                DWORD sigGot = 0;
                if (SetFilePointerEx(hFile, sigPos, nullptr, FILE_BEGIN) &&
                    ReadFile(hFile, sigBuf, static_cast<DWORD>(entry->signature.size()), &sigGot, nullptr) &&
                    (sigGot != entry->signature.size() ||
                     std::memcmp(sigBuf, entry->signature.data(), sigGot) != 0)) {
                    entry->offset = 0;
                    entry->pending.clear();
                    entry->signature.clear();
                }
            }

            LARGE_INTEGER pos;
            pos.QuadPart = static_cast<LONGLONG>(entry->offset);
            if (SetFilePointerEx(hFile, pos, nullptr, FILE_BEGIN)) {
                std::string source = MirrorSourceName(name);
                std::string tail = entry->signature;
                for (int pass = 0; pass < 4 && entry->offset < size; ++pass) {
                    char chunk[16384];
                    DWORD want = static_cast<DWORD>(size - entry->offset);
                    if (want > sizeof(chunk)) want = sizeof(chunk);
                    DWORD got = 0;
                    if (!ReadFile(hFile, chunk, want, &got, nullptr) || got == 0) break;
                    for (DWORD i = 0; i < got; ++i) {
                        if (chunk[i] == '\0') chunk[i] = ' ';
                    }
                    entry->offset += got;
                    entry->pending.append(chunk, got);
                    tail.append(chunk, got);
                    if (tail.size() > 64) tail.erase(0, tail.size() - 64);

                    size_t start = 0;
                    for (;;) {
                        size_t nl = entry->pending.find('\n', start);
                        if (nl == std::string::npos) break;
                        std::string line = entry->pending.substr(start, nl - start);
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (!line.empty()) {
                            lines.push_back("[MIRROR:" + source + "] " + line);
                        }
                        start = nl + 1;
                    }
                    if (start > 0) entry->pending.erase(0, start);
                    if (entry->pending.size() > 8192) {
                        lines.push_back("[MIRROR:" + source + "] " + entry->pending);
                        entry->pending.clear();
                    }
                }
                entry->signature = tail;
            }
            CloseHandle(hFile);
        } while (FindNextFileA(hFind, &fd));
        FindClose(hFind);
    }
    LeaveCriticalSection(&g_mirrorLock);

    for (const std::string& line : lines) {
        Log("%s", line.c_str());
    }
}

static void LogDebugText(const char* text)
{
    if (!text || !text[0]) return;
    LogTaggedLines("DEBUG", text, "INFO");
}

static void HandleConsoleCommand(const std::string& rawLine);

static DWORD WINAPI ConsoleThread(LPVOID)
{
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        AllocConsole();
    }
    SetConsoleTitleA("Startopia+ Plugins Loader CLI");

    g_consoleOut = CreateFileA("CONOUT$", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (g_consoleOut == nullptr || g_consoleOut == INVALID_HANDLE_VALUE) {
        g_consoleOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (g_consoleOut == INVALID_HANDLE_VALUE) g_consoleOut = nullptr;
    }
    g_consoleIn = CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (g_consoleIn == nullptr || g_consoleIn == INVALID_HANDLE_VALUE) {
        g_consoleIn = GetStdHandle(STD_INPUT_HANDLE);
        if (g_consoleIn == INVALID_HANDLE_VALUE) g_consoleIn = nullptr;
    }

    // Flush startup lines. New lines keep entering the queue until this pass
    // finds it empty, so no line is lost between startup and console ready.
    for (;;) {
        std::vector<std::string> batch;
        EnterCriticalSection(&g_logLock);
        batch.swap(g_consoleBacklog);
        if (batch.empty()) {
            g_consoleReady = true;
            LeaveCriticalSection(&g_logLock);
            break;
        }
        LeaveCriticalSection(&g_logLock);
        for (const std::string& line : batch) ConsolePrint(line.c_str(), false);
    }

    if (!g_consoleOut) {
        InterlockedExchange(&g_consoleRunning, 0);
        return 0;
    }
    if (!g_consoleIn) {
        ConsolePrint("CLI input is not available. Logs still go to StartopiaPlugins.log.", false);
        while (InterlockedCompareExchange(&g_consoleRunning, 1, 1) != 0) Sleep(500);
        return 0;
    }

    ConsolePrint("Startopia+ Plugins Loader CLI. Type 'help' for commands.", false);
    while (InterlockedCompareExchange(&g_consoleRunning, 1, 1) != 0) {
        ConsolePrint("> ", false);
        char buffer[1024]{};
        DWORD read = 0;
        if (!ReadConsoleA(g_consoleIn, buffer, sizeof(buffer) - 1, &read, nullptr)) {
            Sleep(250);
            continue;
        }
        if (read == 0) {
            Sleep(100);
            continue;
        }
        buffer[read] = '\0';
        std::string line(buffer, read);
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        line = TrimCopy(line);
        if (!line.empty()) HandleConsoleCommand(line);
    }
    return 0;
}

static DWORD WINAPI MirrorThread(LPVOID)
{
    HANDLE hMap = nullptr;
    HANDLE hBufferReady = nullptr;
    HANDLE hDataReady = nullptr;
    void* view = nullptr;

    if (g_consoleCfg.captureDebugOutput) {
        hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
            0, 4096, "DBWIN_BUFFER");
        if (!hMap) {
            hMap = OpenFileMappingA(FILE_MAP_READ, FALSE, "DBWIN_BUFFER");
        }
        hBufferReady = CreateEventA(nullptr, FALSE, FALSE, "DBWIN_BUFFER_READY");
        hDataReady = CreateEventA(nullptr, FALSE, FALSE, "DBWIN_DATA_READY");
        if (hMap && hBufferReady && hDataReady) {
            view = MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, 4096);
        }
        if (view) SetEvent(hBufferReady);
    }

    DWORD pollMs = static_cast<DWORD>(g_consoleCfg.mirrorPollMs);
    if (pollMs < 100) pollMs = 100;
    if (pollMs > 5000) pollMs = 5000;

    while (InterlockedCompareExchange(&g_mirrorRunning, 1, 1) != 0) {
        if (view && hDataReady) {
            DWORD wait = WaitForSingleObject(hDataReady, pollMs);
            if (wait == WAIT_OBJECT_0) {
                DWORD pid = *reinterpret_cast<const DWORD*>(view);
                const char* text = reinterpret_cast<const char*>(view) + sizeof(DWORD);
                char copy[4080];
                size_t len = 0;
                while (len < sizeof(copy) - 1 && text[len] != '\0') ++len;
                std::memcpy(copy, text, len);
                copy[len] = '\0';
                SetEvent(hBufferReady);
                if (pid == GetCurrentProcessId() && len > 0) {
                    LogDebugText(copy);
                }
            }
        } else {
            Sleep(pollMs);
        }
        PollMirrorLogs();
    }

    if (view) UnmapViewOfFile(view);
    if (hMap) CloseHandle(hMap);
    if (hBufferReady) CloseHandle(hBufferReady);
    if (hDataReady) CloseHandle(hDataReady);
    return 0;
}

static bool SafeRead(uintptr_t addr, void* out, size_t size)
{
    if (addr < 0x10000) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    uintptr_t regionEnd = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    if (addr + size < addr || addr + size > regionEnd) return false;
    std::memcpy(out, reinterpret_cast<const void*>(addr), size);
    return true;
}

static void WideToUtf8(const wchar_t* src, char* dst, size_t dstSize)
{
    if (!dst || dstSize == 0) return;
    dst[0] = '\0';
    if (!src) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, static_cast<int>(dstSize), nullptr, nullptr);
    if (n <= 0) dst[0] = '\0';
    else dst[dstSize - 1] = '\0';
}

static void TakeModuleList(ModuleList* list)
{
    list->count = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32W me;
    std::memset(&me, 0, sizeof(me));
    me.dwSize = sizeof(me);
    if (Module32FirstW(snap, &me)) {
        do {
            if (list->count >= 256) break;
            ModuleEntry& e = list->items[list->count++];
            e.base = reinterpret_cast<uintptr_t>(me.modBaseAddr);
            e.size = me.modBaseSize;
            WideToUtf8(me.szModule, e.name, sizeof(e.name));
            WideToUtf8(me.szExePath, e.path, sizeof(e.path));
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
}

static const ModuleEntry* FindModuleEntry(const ModuleList* list, uintptr_t addr, uintptr_t* outOffset)
{
    for (int i = 0; i < list->count; ++i) {
        const ModuleEntry& e = list->items[i];
        if (addr >= e.base && addr < e.base + e.size) {
            if (outOffset) *outOffset = addr - e.base;
            return &e;
        }
    }
    if (outOffset) *outOffset = 0;
    return nullptr;
}

static void FormatAddress(const ModuleList* list, uintptr_t addr, char* out, size_t outSize)
{
    uintptr_t off = 0;
    const ModuleEntry* m = FindModuleEntry(list, addr, &off);
    if (m) {
        std::snprintf(out, outSize, "%s+0x%X", m->name, static_cast<unsigned int>(off));
    } else {
        std::snprintf(out, outSize, "0x%08X", static_cast<unsigned int>(addr));
    }
}

static void LogStackFromFrames(const ModuleList* modules, const char* tag, uintptr_t ebp, int maxFrames)
{
    uintptr_t frame = ebp;
    for (int i = 0; i < maxFrames; ++i) {
        uintptr_t next = 0;
        uintptr_t ret = 0;
        if (!SafeRead(frame, &next, sizeof(next)) || !SafeRead(frame + 4, &ret, sizeof(ret))) break;
        if (ret < 0x10000) break;
        char loc[192];
        FormatAddress(modules, ret, loc, sizeof(loc));
        Log("    [FRAME:%s] #%d ebp=0x%08X ret=%s", tag, i,
            static_cast<unsigned int>(frame), loc);
        if (next <= frame || next - frame > 0x10000) break;
        frame = next;
    }
}

static void LogStackWords(const ModuleList* modules, const char* tag, uintptr_t esp, int count)
{
    for (int row = 0; row < count; row += 4) {
        char line[1024];
        int used = std::snprintf(line, sizeof(line), "    [STACK:%s] 0x%08X:", tag,
            static_cast<unsigned int>(esp + static_cast<uintptr_t>(row) * 4));
        if (used < 0) return;
        for (int i = 0; row + i < count; ++i) {
            uintptr_t val = 0;
            if (!SafeRead(esp + static_cast<uintptr_t>(row + i) * 4, &val, sizeof(val))) break;
            char extra[160];
            extra[0] = '\0';
            uintptr_t off = 0;
            if (FindModuleEntry(modules, val, &off) != nullptr) {
                std::snprintf(extra, sizeof(extra), "(%s+0x%X)",
                    FindModuleEntry(modules, val, &off)->name, static_cast<unsigned int>(off));
            }
            int added = std::snprintf(line + used, sizeof(line) - static_cast<size_t>(used),
                    " %08X%s", static_cast<unsigned int>(val), extra);
            if (added < 0 || used + added >= static_cast<int>(sizeof(line))) break;
            used += added;
        }
        Log("%s", line);
    }
}

static bool DumpOneThread(const ModuleList* modules, const char* tag, DWORD tid)
{
    HANDLE h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, tid);
    if (!h) {
        Log("[THR:%s] tid=%lu OpenThread failed (err=%lu)", tag, tid, GetLastError());
        return false;
    }

    FILETIME creation, exitTime, kernelTime, userTime;
    double userSec = 0.0;
    double kernelSec = 0.0;
    if (GetThreadTimes(h, &creation, &exitTime, &kernelTime, &userTime)) {
        ULONGLONG k = (static_cast<ULONGLONG>(kernelTime.dwHighDateTime) << 32) | kernelTime.dwLowDateTime;
        ULONGLONG u = (static_cast<ULONGLONG>(userTime.dwHighDateTime) << 32) | userTime.dwLowDateTime;
        userSec = static_cast<double>(u) / 1.0e7;
        kernelSec = static_cast<double>(k) / 1.0e7;
    }

    bool haveCtx = false;
    DWORD eip = 0, esp = 0, ebp = 0;
    if (tid != GetCurrentThreadId() && SuspendThread(h) != static_cast<DWORD>(-1)) {
        CONTEXT ctx;
        std::memset(&ctx, 0, sizeof(ctx));
        ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(h, &ctx)) {
            eip = static_cast<DWORD>(ctx.Eip);
            esp = static_cast<DWORD>(ctx.Esp);
            ebp = static_cast<DWORD>(ctx.Ebp);
            haveCtx = true;
        }
        ResumeThread(h);
    }

    if (haveCtx) {
        char loc[192];
        FormatAddress(modules, eip, loc, sizeof(loc));
        Log("[THR:%s] tid=%lu eip=%s esp=0x%08X ebp=0x%08X cpuUser=%.2fs cpuKernel=%.2fs",
            tag, tid, loc, static_cast<unsigned int>(esp), static_cast<unsigned int>(ebp),
            userSec, kernelSec);
        LogStackFromFrames(modules, tag, ebp, 10);
        LogStackWords(modules, tag, esp, 16);
    } else {
        Log("[THR:%s] tid=%lu (current thread) cpuUser=%.2fs cpuKernel=%.2fs",
            tag, tid, userSec, kernelSec);
    }
    CloseHandle(h);
    return true;
}

static void DumpAllThreads(const ModuleList* modules, const char* tag)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        Log("[THR:%s] thread snapshot failed (err=%lu)", tag, GetLastError());
        return;
    }
    DWORD pid = GetCurrentProcessId();
    THREADENTRY32 te;
    std::memset(&te, 0, sizeof(te));
    te.dwSize = sizeof(te);
    int count = 0;
    if (Thread32First(snap, &te)) {
        do {
            if (te.th32OwnerProcessID != pid) continue;
            ++count;
            DumpOneThread(modules, tag, te.th32ThreadID);
        } while (Thread32Next(snap, &te));
    }
    CloseHandle(snap);
    Log("[THR:%s] total process threads: %d", tag, count);
}

static void HandleConsoleCommand(const std::string& rawLine)
{
    std::string line = TrimCopy(rawLine);
    if (line.empty()) return;
    std::string lower = line;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    size_t split = lower.find(' ');
    std::string cmd = (split == std::string::npos) ? lower : lower.substr(0, split);
    std::string rest = (split == std::string::npos) ? std::string() : TrimCopy(line.substr(split + 1));
    std::string restLower = rest;
    for (char& c : restLower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (cmd == "help" || cmd == "?") {
        ConsolePrint("Commands:", false);
        ConsolePrint("  help                     Show this command list", false);
        ConsolePrint("  plugins                  Show loaded plugins and their status", false);
        ConsolePrint("  status                   Show loader, console, watchdog and plugin state", false);
        ConsolePrint("  watchdog                 Show main-thread watchdog state", false);
        ConsolePrint("  mirror                   Show mirrored plugin log files", false);
        ConsolePrint("  log status               Show console pause and filter state", false);
        ConsolePrint("  log pause | resume       Pause or resume console output (the log file keeps writing)", false);
        ConsolePrint("  log filter <text>        Show only console lines that contain <text>", false);
        ConsolePrint("  log filter clear         Remove the console filter", false);
        ConsolePrint("  log clear | cls          Clear the console window", false);
        return;
    }

    if (cmd == "plugins") {
        std::vector<LoadedPluginInfo> plugins = PluginSnapshot();
        ConsolePrintf("Loaded plugins (%u):", static_cast<unsigned>(plugins.size()));
        if (plugins.empty()) {
            ConsolePrint("  (none)", false);
            return;
        }
        for (const LoadedPluginInfo& p : plugins) {
            std::string initText = p.hasInitializeASI ? (std::to_string(p.initMs) + "ms") : std::string("none");
            ConsolePrintf("  %-28s base=0x%08X load=%lums init=%s status=%s",
                p.fileName.c_str(),
                static_cast<unsigned int>(reinterpret_cast<uintptr_t>(p.module)),
                p.loadMs, initText.c_str(),
                p.status[0] ? p.status : "(no status)");
        }
        return;
    }

    if (cmd == "status") {
        std::vector<LoadedPluginInfo> plugins = PluginSnapshot();
        int ready = 0;
        for (const LoadedPluginInfo& p : plugins) {
            if (EqualsNoCase(p.status, "ready") || EqualsNoCase(p.status, "active") ||
                EqualsNoCase(p.status, "running")) ++ready;
        }
        ConsolePrintf("Startopia+ Plugins Loader | uptime=%lums | plugins=%u reported-ready=%d",
            static_cast<unsigned long>(GetTickCount() - g_startTick),
            static_cast<unsigned>(plugins.size()), ready);
        ConsolePrintf("Console: enabled=%d ready=%d paused=%d filter=\"%s\"",
            g_consoleCfg.enabled ? 1 : 0, g_consoleReady ? 1 : 0,
            InterlockedCompareExchange(&g_consolePaused, 0, 0) ? 1 : 0, g_consoleFilter);
        ConsolePrintf("Mirror: plugin-logs=%d debug-output=%d interval=%dms",
            g_consoleCfg.mirrorLogs ? 1 : 0, g_consoleCfg.captureDebugOutput ? 1 : 0,
            g_consoleCfg.mirrorPollMs);
        ConsolePrintf("Watchdog: enabled=%d running=%d interval=%dms stall=%dms heartbeat=%dms",
            g_cfg.watchdog, g_watchdogRunning ? 1 : 0, g_cfg.intervalMs, g_cfg.stallMs, g_cfg.heartbeatMs);
        for (const LoadedPluginInfo& p : plugins) {
            ConsolePrintf("  %-28s %s", p.fileName.c_str(), p.status[0] ? p.status : "(no status)");
        }
        return;
    }

    if (cmd == "watchdog") {
        ConsolePrintf("Watchdog: enabled=%d running=%d interval=%dms stall=%dms heartbeat=%dms threadDump=%dms",
            g_cfg.watchdog, g_watchdogRunning ? 1 : 0, g_cfg.intervalMs, g_cfg.stallMs,
            g_cfg.heartbeatMs, g_cfg.threadDumpMs);
        ConsolePrintf("DumpThreads=%d MaxLogKB=%d", g_cfg.dumpThreads, g_cfg.maxLogKB);
        return;
    }

    if (cmd == "mirror") {
        ConsolePrintf("Mirror: plugin-logs=%d debug-output=%d interval=%dms",
            g_consoleCfg.mirrorLogs ? 1 : 0, g_consoleCfg.captureDebugOutput ? 1 : 0,
            g_consoleCfg.mirrorPollMs);
        if (g_mirrorLockReady) {
            EnterCriticalSection(&g_mirrorLock);
            if (g_mirrorFiles.empty()) {
                ConsolePrint("  No plugin log files are tracked yet.", false);
            } else {
                for (const MirrorFile& mf : g_mirrorFiles) {
                    ConsolePrintf("  %-32s read=%llu bytes pending=%u bytes",
                        mf.name.c_str(), mf.offset,
                        static_cast<unsigned>(mf.pending.size()));
                }
            }
            LeaveCriticalSection(&g_mirrorLock);
        }
        return;
    }

    if (cmd == "cls" || cmd == "clear") {
        ConsoleClear();
        return;
    }

    if (cmd == "log") {
        if (restLower == "pause") {
            InterlockedExchange(&g_consolePaused, 1);
            ConsolePrint("Console output paused. The log file still receives all lines.", false);
        } else if (restLower == "resume") {
            InterlockedExchange(&g_consolePaused, 0);
            ConsolePrint("Console output resumed.", false);
        } else if (restLower == "status") {
            ConsolePrintf("Console: enabled=%d ready=%d paused=%d filter=\"%s\"",
                g_consoleCfg.enabled ? 1 : 0, g_consoleReady ? 1 : 0,
                InterlockedCompareExchange(&g_consolePaused, 0, 0) ? 1 : 0, g_consoleFilter);
        } else if (restLower == "clear") {
            ConsoleClear();
        } else if (restLower == "filter") {
            if (g_consoleFilter[0]) ConsolePrintf("Console filter: \"%s\"", g_consoleFilter);
            else ConsolePrint("Console filter: (none)", false);
        } else if (restLower.rfind("filter ", 0) == 0) {
            std::string arg = TrimCopy(rest.substr(7));
            if (EqualsNoCase(arg.c_str(), "clear")) {
                g_consoleFilter[0] = '\0';
                ConsolePrint("Console filter cleared.", false);
            } else if (!arg.empty()) {
                std::snprintf(g_consoleFilter, sizeof(g_consoleFilter), "%s", arg.c_str());
                ConsolePrintf("Console filter set to \"%s\". The log file is not filtered.", g_consoleFilter);
            } else {
                ConsolePrint("Usage: log filter <text> | log filter clear", false);
            }
        } else {
            ConsolePrint("Usage: log status | pause | resume | clear | filter <text> | filter clear", false);
        }
        return;
    }

    ConsolePrintf("Unknown command: %s. Type 'help' for commands.", cmd.c_str());
}

static bool StartsWithNoCase(const char* text, const char* prefix)
{
    if (prefix[0] == '\0') return false;
    for (size_t i = 0; prefix[i] != '\0'; ++i) {
        if (text[i] == '\0') return false;
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) return false;
    }
    return true;
}

static bool IsGameModulePath(const char* path)
{
    if (g_gameDir[0] == '\0') return false;
    return StartsWithNoCase(path, g_gameDir);
}

static bool IsIgnoredException(DWORD code)
{
    switch (code) {
    case 0x40010005: // DBG_CONTROL_C
    case 0x40010006: // DBG_PRINTEXCEPTION_C
    case 0x4001000A: // DBG_PRINTEXCEPTION_WIDE_C
    case 0x406D1388: // MS_VC_EXCEPTION (thread name)
    case 0x80000003: // breakpoint
    case 0x80000004: // single step
    case 0xE06D7363: // C++ exception
        return true;
    default:
        return false;
    }
}

static LONG CALLBACK CrashVehHandler(PEXCEPTION_POINTERS ep)
{
    if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (IsIgnoredException(code)) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_crashCount) > 64) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedExchange(&g_crashLogBusy, 1) != 0) return EXCEPTION_CONTINUE_SEARCH;

    static ModuleList mods;
    TakeModuleList(&mods);
    PCONTEXT ctx = ep->ContextRecord;
    char loc[192];
    FormatAddress(&mods, ctx->Eip, loc, sizeof(loc));

    Log("======================================================================");
    Log("[CRASH] Exception 0x%08X at %s (EIP=0x%08X) thread=%lu",
        code, loc, static_cast<unsigned int>(ctx->Eip), GetCurrentThreadId());
    Log("[CRASH] ExceptionAddress=0x%08X Flags=0x%08X Params=%lu",
        static_cast<unsigned int>(reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress)),
        static_cast<unsigned int>(ep->ExceptionRecord->ExceptionFlags),
        static_cast<unsigned long>(ep->ExceptionRecord->NumberParameters));
    if (ep->ExceptionRecord->NumberParameters >= 2) {
        Log("[CRASH] Access type=%lu Fault address=0x%08X",
            static_cast<unsigned long>(ep->ExceptionRecord->ExceptionInformation[0]),
            static_cast<unsigned int>(ep->ExceptionRecord->ExceptionInformation[1]));
    }
    Log("[CRASH] EAX=0x%08X EBX=0x%08X ECX=0x%08X EDX=0x%08X",
        static_cast<unsigned int>(ctx->Eax), static_cast<unsigned int>(ctx->Ebx),
        static_cast<unsigned int>(ctx->Ecx), static_cast<unsigned int>(ctx->Edx));
    Log("[CRASH] ESI=0x%08X EDI=0x%08X EBP=0x%08X ESP=0x%08X",
        static_cast<unsigned int>(ctx->Esi), static_cast<unsigned int>(ctx->Edi),
        static_cast<unsigned int>(ctx->Ebp), static_cast<unsigned int>(ctx->Esp));

    uintptr_t ebp = static_cast<uintptr_t>(ctx->Ebp);
    uintptr_t esp = static_cast<uintptr_t>(ctx->Esp);
    LogStackFromFrames(&mods, "CRASH", ebp, 16);
    LogStackWords(&mods, "CRASH", esp, 32);

    Log("[CRASH] Modules loaded from the game folder:");
    for (int i = 0; i < mods.count; ++i) {
        const ModuleEntry& e = mods.items[i];
        if (IsGameModulePath(e.path)) {
            Log("    [MODULE] 0x%08X-0x%08X %s (%s)",
                static_cast<unsigned int>(e.base),
                static_cast<unsigned int>(e.base + e.size), e.name, e.path);
        }
    }
    Log("[CRASH] End of crash record. The game may continue if this was handled.");

    InterlockedExchange(&g_crashLogBusy, 0);
    return EXCEPTION_CONTINUE_SEARCH;
}

static LONG WINAPI UnhandledCrashFilter(PEXCEPTION_POINTERS ep)
{
    if (ep && ep->ExceptionRecord) {
        Log("[FATAL] Unhandled exception 0x%08X at 0x%08X thread=%lu. The process is ending.",
            ep->ExceptionRecord->ExceptionCode,
            static_cast<unsigned int>(reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress)),
            GetCurrentThreadId());
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void InstallCrashHandlers()
{
    static bool installed = false;
    if (installed) return;
    installed = true;
    AddVectoredExceptionHandler(1, CrashVehHandler);
    SetUnhandledExceptionFilter(UnhandledCrashFilter);
}

static void EnsureDefaultIni(const std::string& iniPath)
{
    if (GetFileAttributesA(iniPath.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    const char* content =
        "; Startopia+ loader diagnostics\r\n"
        "[Diagnostics]\r\n"
        "; 1 = watchdog and diagnostic log, 0 = off\r\n"
        "Watchdog=1\r\n"
        "; Main-thread check period in milliseconds\r\n"
        "IntervalMs=1000\r\n"
        "; Time without an answer before a STALL dump is written (ms)\r\n"
        "StallMs=3000\r\n"
        "; Heartbeat log line period while the game answers (ms)\r\n"
        "HeartbeatMs=3000\r\n"
        "; All-thread dump period (ms). 0 = only on stalls and crashes\r\n"
        "ThreadDumpMs=5000\r\n"
        "; 1 = dump all threads on a stall, 0 = main thread only\r\n"
        "DumpThreads=1\r\n"
        "; Log file is rotated above this size (KB)\r\n"
        "MaxLogKB=4096\r\n"
        "\r\n"
        "[Console]\r\n"
        "; 1 = open the CLI console window, 0 = log file only\r\n"
        "Enabled=0\r\n"
        "; 1 = mirror new lines from plugins\\*.log into the loader log\r\n"
        "MirrorPluginLogs=1\r\n"
        "; 1 = capture OutputDebugString text from this game process\r\n"
        "CaptureDebugOutput=1\r\n"
        "; Log mirror check period in milliseconds (100-5000)\r\n"
        "MirrorPollMs=500\r\n";
    HANDLE h = CreateFileA(iniPath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(h, content, static_cast<DWORD>(std::strlen(content)), &written, nullptr);
        CloseHandle(h);
    }
}

static void LoadDiagConfig(const std::string& iniPath)
{
    g_cfg.watchdog = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "Watchdog", 1, iniPath.c_str()));
    g_cfg.intervalMs = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "IntervalMs", 1000, iniPath.c_str()));
    g_cfg.stallMs = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "StallMs", 3000, iniPath.c_str()));
    g_cfg.heartbeatMs = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "HeartbeatMs", 3000, iniPath.c_str()));
    g_cfg.threadDumpMs = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "ThreadDumpMs", 5000, iniPath.c_str()));
    g_cfg.dumpThreads = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "DumpThreads", 1, iniPath.c_str()));
    g_cfg.maxLogKB = static_cast<int>(GetPrivateProfileIntA("Diagnostics", "MaxLogKB", 4096, iniPath.c_str()));
    if (g_cfg.intervalMs < 200) g_cfg.intervalMs = 200;
    if (g_cfg.stallMs < 500) g_cfg.stallMs = 500;
    if (g_cfg.heartbeatMs < 0) g_cfg.heartbeatMs = 0;
    if (g_cfg.threadDumpMs < 0) g_cfg.threadDumpMs = 0;
    if (g_cfg.maxLogKB < 64) g_cfg.maxLogKB = 64;
}

static void LoadConsoleConfig(const std::string& iniPath)
{
    g_consoleCfg.enabled = static_cast<int>(GetPrivateProfileIntA("Console", "Enabled", 0, iniPath.c_str()));
    g_consoleCfg.mirrorLogs = static_cast<int>(GetPrivateProfileIntA("Console", "MirrorPluginLogs", 1, iniPath.c_str()));
    g_consoleCfg.captureDebugOutput = static_cast<int>(GetPrivateProfileIntA("Console", "CaptureDebugOutput", 1, iniPath.c_str()));
    g_consoleCfg.mirrorPollMs = static_cast<int>(GetPrivateProfileIntA("Console", "MirrorPollMs", 500, iniPath.c_str()));
    if (g_consoleCfg.mirrorPollMs < 100) g_consoleCfg.mirrorPollMs = 100;
    if (g_consoleCfg.mirrorPollMs > 5000) g_consoleCfg.mirrorPollMs = 5000;
}

struct WindowSearch {
    DWORD tid;
    HWND hwnd;
};

static BOOL CALLBACK EnumGameWindows(HWND hwnd, LPARAM lp)
{
    WindowSearch* s = reinterpret_cast<WindowSearch*>(lp);
    DWORD pid = 0;
    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);
    if (tid == s->tid && pid == GetCurrentProcessId() && IsWindowVisible(hwnd)) {
        s->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

static const char* FindMainThreadPlugin(const ModuleList* modules, DWORD tid)
{
    // Read the live registers of the main thread and return the first frame
    // that is not in the game exe. That names the DLL the thread is stuck in.
    HANDLE h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, tid);
    if (!h) return nullptr;
    const char* result = nullptr;
    if (SuspendThread(h) != static_cast<DWORD>(-1)) {
        CONTEXT ctx;
        std::memset(&ctx, 0, sizeof(ctx));
        ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        if (GetThreadContext(h, &ctx)) {
            uintptr_t ebp = static_cast<uintptr_t>(ctx.Ebp);
            for (int i = 0; i < 24; ++i) {
                uintptr_t next = 0;
                uintptr_t ret = 0;
                if (!SafeRead(ebp, &next, sizeof(next)) || !SafeRead(ebp + 4, &ret, sizeof(ret))) break;
                uintptr_t off = 0;
                const ModuleEntry* m = FindModuleEntry(modules, ret, &off);
                if (m && m->base != reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr)) &&
                    StartsWithNoCase(m->path, g_gameDir)) {
                    result = m->name;
                    break;
                }
                if (next <= ebp || next - ebp > 0x10000) break;
                ebp = next;
            }
        }
        ResumeThread(h);
    }
    CloseHandle(h);
    return result;
}

static DWORD WINAPI WatchdogThread(LPVOID)
{
    // Wait until DllMain of the loader and the plugins has returned.
    Sleep(700);

    static ModuleList mods;
    TakeModuleList(&mods);
    Log("[MODULES] %d modules loaded before game init:", mods.count);
    for (int i = 0; i < mods.count; ++i) {
        const ModuleEntry& e = mods.items[i];
        Log("    [MODULE] 0x%08X-0x%08X %s (%s)",
            static_cast<unsigned int>(e.base),
            static_cast<unsigned int>(e.base + e.size),
            IsGameModulePath(e.path) ? e.name : "system", e.path);
    }

    bool inStall = false;
    bool pingFailed = false;
    bool everResponsive = false;
    DWORD firstFailTick = 0;
    DWORD stallStartTick = 0;
    DWORD lastHeartbeat = 0;
    DWORD lastThreadDump = 0;

    while (g_watchdogRunning) {
        DWORD tickStart = GetTickCount();

        if (!IsWindow(g_gameHwnd)) {
            g_gameHwnd = nullptr;
            WindowSearch search = { g_mainThreadId, nullptr };
            EnumWindows(EnumGameWindows, reinterpret_cast<LPARAM>(&search));
            if (search.hwnd) {
                g_gameHwnd = search.hwnd;
                char title[128] = {};
                GetWindowTextA(g_gameHwnd, title, sizeof(title));
                Log("[WATCHDOG] Main game window found: hwnd=0x%08X title=\"%s\"",
                    static_cast<unsigned int>(reinterpret_cast<uintptr_t>(g_gameHwnd)), title);
            }
        }

        bool responsive = true;
        DWORD pingMs = 0;
        if (g_gameHwnd) {
            DWORD_PTR result = 0;
            DWORD t0 = GetTickCount();
            BOOL ok = SendMessageTimeoutA(g_gameHwnd, WM_NULL, 0, 0, SMTO_NORMAL, 400, &result);
            pingMs = GetTickCount() - t0;
            responsive = ok != FALSE;
        }

        DWORD now = GetTickCount();
        if (!responsive) {
            if (!pingFailed) {
                pingFailed = true;
                firstFailTick = now;
            }
            if (everResponsive && !inStall && (now - firstFailTick) >= static_cast<DWORD>(g_cfg.stallMs)) {
                inStall = true;
                stallStartTick = firstFailTick;
                TakeModuleList(&mods);
                Log("!!! [STALL] Main thread %lu did not answer for %lu ms at uptime %lu ms",
                    g_mainThreadId, static_cast<unsigned long>(now - firstFailTick),
                    static_cast<unsigned long>(now - g_startTick));
                DumpOneThread(&mods, "STALL-MAIN", g_mainThreadId);
                const char* stuckIn = FindMainThreadPlugin(&mods, g_mainThreadId);
                if (stuckIn) {
                    Log("!!! [STALL-HINT] Main thread is inside plugin/module: %s", stuckIn);
                } else {
                    Log("!!! [STALL-HINT] Main thread stack has no plugin module. See frames above.");
                }
                if (g_cfg.dumpThreads) DumpAllThreads(&mods, "STALL");
                lastThreadDump = now;
            } else if (inStall && g_cfg.threadDumpMs > 0 &&
                       (now - lastThreadDump) >= static_cast<DWORD>(g_cfg.threadDumpMs)) {
                TakeModuleList(&mods);
                Log("!!! [STALL] Still stalled after %lu ms",
                    static_cast<unsigned long>(now - stallStartTick));
                DumpOneThread(&mods, "STALL-MAIN", g_mainThreadId);
                if (g_cfg.dumpThreads) DumpAllThreads(&mods, "STALL");
                lastThreadDump = now;
            }
            Log("[WATCHDOG] ping timeout (%lu ms) at uptime %lu ms%s",
                static_cast<unsigned long>(pingMs),
                static_cast<unsigned long>(now - g_startTick),
                inStall ? " [STALLED]" : "");
        } else {
            everResponsive = true;
            if (pingFailed) {
                pingFailed = false;
                if (inStall) {
                    inStall = false;
                    Log("!!! [STALL-END] Main thread answered again after %lu ms",
                        static_cast<unsigned long>(now - stallStartTick));
                }
            }
            if (g_cfg.heartbeatMs > 0 && (now - lastHeartbeat) >= static_cast<DWORD>(g_cfg.heartbeatMs)) {
                lastHeartbeat = now;
                FILETIME creation, exitTime, kernelTime, userTime;
                double userSec = 0.0;
                double kernelSec = 0.0;
                if (GetProcessTimes(GetCurrentProcess(), &creation, &exitTime, &kernelTime, &userTime)) {
                    ULONGLONG k = (static_cast<ULONGLONG>(kernelTime.dwHighDateTime) << 32) | kernelTime.dwLowDateTime;
                    ULONGLONG u = (static_cast<ULONGLONG>(userTime.dwHighDateTime) << 32) | userTime.dwLowDateTime;
                    userSec = static_cast<double>(u) / 1.0e7;
                    kernelSec = static_cast<double>(k) / 1.0e7;
                }
                Log("[WATCHDOG] alive uptime=%lu ms ping=%lu ms cpuUser=%.2fs cpuKernel=%.2fs",
                    static_cast<unsigned long>(now - g_startTick),
                    static_cast<unsigned long>(pingMs), userSec, kernelSec);
            }
            if (g_cfg.dumpThreads && g_cfg.threadDumpMs > 0 &&
                (now - lastThreadDump) >= static_cast<DWORD>(g_cfg.threadDumpMs)) {
                lastThreadDump = now;
                TakeModuleList(&mods);
                DumpAllThreads(&mods, "TICK");
            }
        }

        DWORD spent = GetTickCount() - tickStart;
        DWORD sleepMs = static_cast<DWORD>(g_cfg.intervalMs);
        Sleep(spent < sleepMs ? sleepMs - spent : 50);
    }
    return 0;
}

static std::string GetGameDirectory()
{
    char exePath[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return ".\\";

    std::string dir(exePath, len);
    size_t slash = dir.find_last_of("\\/");
    return (slash != std::string::npos) ? dir.substr(0, slash + 1) : ".\\";
}

// -----------------------------------------------------------------------------
// Supported game builds. The loader itself is version independent: it only
// needs the game folder and loads every plugin from plugins\. The build table
// is used to report which game build is running and to keep the SafeDisc
// launcher guard working on every build.
// -----------------------------------------------------------------------------
struct GameBuild { const char* name; DWORD timeDateStamp; };
static const GameBuild kGameBuilds[] = {
    { "1.01",               0x3B727110 },
    { "1.00",               0x3B1043EA },
    { "1.01.1-b3",          0x60985B0A },
    { "1.01.1-b3_debug",    0x625AC486 },
    { "1.02",               0x4129209B },
};

static const char* DetectGameBuild(DWORD* outTimeStamp)
{
    DWORD timeStamp = 0;
#if defined(_MSC_VER) || defined(__clang__)
    __try {
        auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(GetModuleHandleA(nullptr));
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const BYTE*>(dos) + dos->e_lfanew);
        timeStamp = nt->FileHeader.TimeDateStamp;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        timeStamp = 0;
    }
#else
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(GetModuleHandleA(nullptr));
    if (dos && dos->e_magic == IMAGE_DOS_SIGNATURE) {
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const BYTE*>(dos) + dos->e_lfanew);
        if (nt && nt->Signature == IMAGE_NT_SIGNATURE) {
            timeStamp = nt->FileHeader.TimeDateStamp;
        }
    }
#endif
    if (outTimeStamp) *outTimeStamp = timeStamp;
    for (const GameBuild& b : kGameBuilds) {
        if (b.timeDateStamp == timeStamp) return b.name;
    }
    return nullptr;
}

static bool IsSafeDiscStubProcess()
{
    char exePath[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    if (len < 4) return false;

    std::string path(exePath, len);
    std::string lower = path;
    for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".exe") {
        std::string icdPath = path.substr(0, path.size() - 4) + ".icd";
        DWORD attr = GetFileAttributesA(icdPath.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            return true;
        }
    }
    return false;
}

static bool IsValid32BitDll(const std::string& dllPath)
{
    HANDLE hFile = CreateFileA(
        dllPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
    );
    if (hFile == INVALID_HANDLE_VALUE) return false;

    IMAGE_DOS_HEADER dos{};
    DWORD bytesRead = 0;
    bool valid = false;

    if (ReadFile(hFile, &dos, sizeof(dos), &bytesRead, nullptr) &&
        bytesRead == sizeof(dos) &&
        dos.e_magic == IMAGE_DOS_SIGNATURE)
    {
        if (SetFilePointer(hFile, dos.e_lfanew, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER) {
            IMAGE_NT_HEADERS32 nt{};
            if (ReadFile(hFile, &nt, sizeof(nt), &bytesRead, nullptr) &&
                bytesRead == sizeof(nt) &&
                nt.Signature == IMAGE_NT_SIGNATURE &&
                nt.FileHeader.Machine == IMAGE_FILE_MACHINE_I386 &&
                (nt.FileHeader.Characteristics & IMAGE_FILE_DLL) != 0)
            {
                valid = true;
            }
        }
    }

    CloseHandle(hFile);
    return valid;
}

static bool g_pluginsLoaded = false;

static void LoadAllPlugins()
{
    g_startTick = GetTickCount();
    g_mainThreadId = GetCurrentThreadId();

    std::string gameDir = GetGameDirectory();
    std::snprintf(g_gameDir, sizeof(g_gameDir), "%s", gameDir.c_str());
    std::string pluginDir = gameDir + "plugins\\";
    std::snprintf(g_pluginDir, sizeof(g_pluginDir), "%s", pluginDir.c_str());
    CreateDirectoryA(pluginDir.c_str(), nullptr);

    std::string iniPath = gameDir + "StartopiaPlugins.ini";
    EnsureDefaultIni(iniPath);
    LoadDiagConfig(iniPath);
    LoadConsoleConfig(iniPath);

    std::string logPath = gameDir + "StartopiaPlugins.log";
    {
        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (GetFileAttributesExA(logPath.c_str(), GetFileExInfoStandard, &fad)) {
            ULONGLONG size = (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            if (size > static_cast<ULONGLONG>(g_cfg.maxLogKB) * 1024ULL) {
                std::string oldPath = gameDir + "StartopiaPlugins.old.log";
                DeleteFileA(oldPath.c_str());
                MoveFileA(logPath.c_str(), oldPath.c_str());
            }
        }
    }
    InitializeCriticalSection(&g_logLock);
    g_logLockReady = true;
    InitializeCriticalSection(&g_pluginLock);
    g_pluginLockReady = true;
    InitializeCriticalSection(&g_consoleLock);
    g_consoleLockReady = true;
    InitializeCriticalSection(&g_mirrorLock);
    g_mirrorLockReady = true;
    g_log = std::fopen(logPath.c_str(), "w");

    char exePath[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    SYSTEMTIME localTime;
    GetLocalTime(&localTime);

    Log("==================== Startopia+ Plugins Loader ====================");
    Log("[SESSION] %04u-%02u-%02u %02u:%02u:%02u local",
        localTime.wYear, localTime.wMonth, localTime.wDay,
        localTime.wHour, localTime.wMinute, localTime.wSecond);
    Log("[SESSION] exe=%s", exePath);
    Log("[SESSION] loader base=0x%08X game main thread=%lu",
        static_cast<unsigned int>(reinterpret_cast<uintptr_t>(GetModuleHandleA("StartopiaPluginsLoader.dll"))),
        g_mainThreadId);

    Log("[INFO] CLI console %s (Enabled=%d).",
        g_consoleCfg.enabled ? "enabled" : "disabled", g_consoleCfg.enabled);
    Log("[INFO] Third-party mirror: plugin-logs=%d debug-output=%d interval=%dms.",
        g_consoleCfg.mirrorLogs, g_consoleCfg.captureDebugOutput, g_consoleCfg.mirrorPollMs);
    if (g_consoleCfg.enabled) {
        InterlockedExchange(&g_consoleRunning, 1);
        HANDLE hConsole = CreateThread(nullptr, 0, ConsoleThread, nullptr, 0, nullptr);
        if (hConsole) {
            CloseHandle(hConsole);
        } else {
            InterlockedExchange(&g_consoleRunning, 0);
            if (g_logLockReady) {
                EnterCriticalSection(&g_logLock);
                g_consoleReady = true;
                g_consoleBacklog.clear();
                LeaveCriticalSection(&g_logLock);
            }
            Log("[WARN] Could not start CLI console thread (err=%lu).", GetLastError());
        }
    }
    if (g_consoleCfg.mirrorLogs || g_consoleCfg.captureDebugOutput) {
        InitMirrorBaselines();
        InterlockedExchange(&g_mirrorRunning, 1);
        HANDLE hMirror = CreateThread(nullptr, 0, MirrorThread, nullptr, 0, nullptr);
        if (hMirror) {
            CloseHandle(hMirror);
        } else {
            InterlockedExchange(&g_mirrorRunning, 0);
            Log("[WARN] Could not start plugin mirror thread (err=%lu).", GetLastError());
        }
    }

    InstallCrashHandlers();
    Log("[OK] Crash handlers installed (first-chance VEH and unhandled filter).");

    DWORD gameTimeStamp = 0;
    const char* gameBuild = DetectGameBuild(&gameTimeStamp);
    if (gameBuild) {
        Log("[INFO] Startopia %s (TimeDateStamp=0x%08X)", gameBuild, static_cast<unsigned int>(gameTimeStamp));
    } else {
        Log("[WARN] Unknown Startopia build (TimeDateStamp=0x%08X); loading plugins anyway",
            static_cast<unsigned int>(gameTimeStamp));
    }

    const char* patterns[2] = { "*.dll", "*.asi" };
    std::vector<std::string> candidateFiles;

    for (const char* pat : patterns) {
        std::string searchPattern = pluginDir + pat;
        WIN32_FIND_DATAA fd{};
        HANDLE hFind = FindFirstFileA(searchPattern.c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    std::string fileName = fd.cFileName;
                    std::string lowerName = fileName;
                    for (char& c : lowerName) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (lowerName != "winmm.dll") {
                        candidateFiles.push_back(fileName);
                    }
                }
            } while (FindNextFileA(hFind, &fd));
            FindClose(hFind);
        }
    }

    std::sort(candidateFiles.begin(), candidateFiles.end());
    candidateFiles.erase(std::unique(candidateFiles.begin(), candidateFiles.end()), candidateFiles.end());

    Log("[INFO] Plugin folder: %s (%u candidate file(s))", pluginDir.c_str(),
        static_cast<unsigned>(candidateFiles.size()));

    for (const std::string& fileName : candidateFiles) {
        std::string fullPath = pluginDir + fileName;

        if (!IsValid32BitDll(fullPath)) {
            Log("[SKIP] %s (not a valid 32-bit x86 DLL)", fileName.c_str());
            continue;
        }

        Log("[PLUGIN] Loading %s ...", fileName.c_str());
        SetDllDirectoryA(pluginDir.c_str());
        DWORD loadStart = GetTickCount();
        HMODULE hPlugin = LoadLibraryA(fullPath.c_str());
        DWORD loadMs = GetTickCount() - loadStart;
        DWORD loadErr = GetLastError();
        SetDllDirectoryA(nullptr);

        if (hPlugin != nullptr) {
            LoadedPluginInfo info{};
            info.fileName = fileName;
            info.module = hPlugin;
            info.loadMs = static_cast<unsigned long>(loadMs);
            info.initMs = 0;
            info.hasInitializeASI = false;
            std::snprintf(info.status, sizeof(info.status), "loaded");
            if (g_pluginLockReady) EnterCriticalSection(&g_pluginLock);
            g_loadedPlugins.push_back(info);
            if (g_pluginLockReady) LeaveCriticalSection(&g_pluginLock);
            Log("[OK] Loaded %s at 0x%08X (LoadLibrary took %lu ms)",
                fileName.c_str(), static_cast<unsigned int>(reinterpret_cast<uintptr_t>(hPlugin)),
                static_cast<unsigned long>(loadMs));

            using InitFn = void (*)();
            InitFn pInitAsi = reinterpret_cast<InitFn>(GetProcAddress(hPlugin, "InitializeASI"));
            if (pInitAsi) {
                Log("[PLUGIN] Calling InitializeASI in %s at 0x%08X ...",
                    fileName.c_str(), static_cast<unsigned int>(reinterpret_cast<uintptr_t>(pInitAsi)));
                DWORD initStart = GetTickCount();
                pInitAsi();
                unsigned long initMs = static_cast<unsigned long>(GetTickCount() - initStart);
                if (g_pluginLockReady) EnterCriticalSection(&g_pluginLock);
                for (LoadedPluginInfo& plugin : g_loadedPlugins) {
                    if (plugin.module == hPlugin) {
                        plugin.hasInitializeASI = true;
                        plugin.initMs = initMs;
                        break;
                    }
                }
                if (g_pluginLockReady) LeaveCriticalSection(&g_pluginLock);
                Log("[OK] InitializeASI in %s returned after %lu ms",
                    fileName.c_str(), initMs);
            } else {
                Log("[PLUGIN] %s has no InitializeASI export (DllMain only)", fileName.c_str());
            }
        }
        else {
            Log("[ERROR] Failed to load %s (Win32 Error %lu, %lu ms)",
                fileName.c_str(), static_cast<unsigned long>(loadErr),
                static_cast<unsigned long>(loadMs));
        }
    }

    size_t loadedCount = 0;
    if (g_pluginLockReady) EnterCriticalSection(&g_pluginLock);
    loadedCount = g_loadedPlugins.size();
    if (g_pluginLockReady) LeaveCriticalSection(&g_pluginLock);
    Log("[INFO] Plugin load pass complete: %u plugin(s) loaded.",
        static_cast<unsigned>(loadedCount));

    g_pluginsLoaded = true;
    if (g_cfg.watchdog) {
        g_watchdogRunning = 1;
        HANDLE hWatch = CreateThread(nullptr, 0, WatchdogThread, nullptr, 0, nullptr);
        if (hWatch) {
            CloseHandle(hWatch);
            Log("[OK] Watchdog thread started (interval=%d ms, stall=%d ms, heartbeat=%d ms, threadDump=%d ms).",
                g_cfg.intervalMs, g_cfg.stallMs, g_cfg.heartbeatMs, g_cfg.threadDumpMs);
        } else {
            g_watchdogRunning = 0;
            Log("[WARN] Could not start watchdog thread (err=%lu).", GetLastError());
        }
    } else {
        Log("[INFO] Watchdog disabled in StartopiaPlugins.ini.");
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        if (!IsSafeDiscStubProcess()) {
            LoadAllPlugins();
        }
    }
    else if (reason == DLL_PROCESS_DETACH) {
        g_watchdogRunning = 0;
        InterlockedExchange(&g_consoleRunning, 0);
        InterlockedExchange(&g_mirrorRunning, 0);
        if (g_pluginsLoaded) {
            Log("[EXIT] Process detach: game is closing (uptime %lu ms).",
                static_cast<unsigned long>(GetTickCount() - g_startTick));
        }
        // Do not hold the plugin lock while FreeLibrary runs: plugin detach
        // code can call StartopiaPlusLogSetStatus and take the same lock.
        std::vector<HMODULE> modules;
        if (g_pluginLockReady) EnterCriticalSection(&g_pluginLock);
        for (const LoadedPluginInfo& plugin : g_loadedPlugins) {
            modules.push_back(plugin.module);
        }
        g_loadedPlugins.clear();
        if (g_pluginLockReady) LeaveCriticalSection(&g_pluginLock);
        for (auto it = modules.rbegin(); it != modules.rend(); ++it) {
            FreeLibrary(*it);
        }
    }
    return TRUE;
}
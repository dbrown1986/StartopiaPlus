#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>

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

static std::vector<HMODULE> g_loadedPlugins;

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

static void LoadAllPlugins()
{
    std::string gameDir = GetGameDirectory();
    std::string pluginDir = gameDir + "plugins\\";
    CreateDirectoryA(pluginDir.c_str(), nullptr);

    std::string logPath = gameDir + "StartopiaPlugins.log";
    FILE* logFile = std::fopen(logPath.c_str(), "w");

    DWORD gameTimeStamp = 0;
    const char* gameBuild = DetectGameBuild(&gameTimeStamp);
    if (logFile) {
        if (gameBuild) {
            std::fprintf(logFile, "[INFO] Startopia %s (TimeDateStamp=0x%08X)\n", gameBuild, static_cast<unsigned int>(gameTimeStamp));
        } else {
            std::fprintf(logFile, "[WARN] Unknown Startopia build (TimeDateStamp=0x%08X); loading plugins anyway\n",
                static_cast<unsigned int>(gameTimeStamp));
        }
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

    for (const std::string& fileName : candidateFiles) {
        std::string fullPath = pluginDir + fileName;

        if (!IsValid32BitDll(fullPath)) {
            if (logFile) std::fprintf(logFile, "[SKIP] %s (not a valid 32-bit x86 DLL)\n", fileName.c_str());
            continue;
        }

        SetDllDirectoryA(pluginDir.c_str());
        HMODULE hPlugin = LoadLibraryA(fullPath.c_str());
        SetDllDirectoryA(nullptr);

        if (hPlugin != nullptr) {
            g_loadedPlugins.push_back(hPlugin);

            using InitFn = void (*)();
            auto pInitAsi = reinterpret_cast<InitFn>(GetProcAddress(hPlugin, "InitializeASI"));
            if (pInitAsi) {
                pInitAsi();
            }

            if (logFile) {
                std::fprintf(logFile, "[OK] Loaded %s at 0x%08X\n",
                    fileName.c_str(), static_cast<unsigned int>(reinterpret_cast<uintptr_t>(hPlugin)));
            }
        }
        else {
            if (logFile) {
                std::fprintf(logFile, "[ERROR] Failed to load %s (Win32 Error %lu)\n",
                    fileName.c_str(), GetLastError());
            }
        }
    }

    if (logFile) std::fclose(logFile);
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
        for (auto it = g_loadedPlugins.rbegin(); it != g_loadedPlugins.rend(); ++it) {
            FreeLibrary(*it);
        }
        g_loadedPlugins.clear();
    }
    return TRUE;
}
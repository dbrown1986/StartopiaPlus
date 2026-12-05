#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <fstream>
#include <iostream>
#include <cstring>

// ==============================================================================
// Startopia v1.01 Verified Section Map (TimeDateStamp: 0x3B727110)
//   .text   VA=0x00401000 VSize=0x0033AF86 RawPtr=0x00001000 RawSize=0x0033B000
//   .rdata  VA=0x0073C000 VSize=0x00034D46 RawPtr=0x0033C000 RawSize=0x00035000
//   .data   VA=0x00771000 VSize=0x00559EC8 RawPtr=0x00371000 RawSize=0x00049000
//   .rsrc   VA=0x00CCB000 VSize=0x00001C18 RawPtr=0x003BA000 RawSize=0x00002000
//   -> Appended .mod    (RX, 0x60000020): VA=0x00CCD000, Size=0x1000
//   -> Appended .moddat (RW, 0xC0000040): VA=0x00CCE000, Size=0x3000
// ==============================================================================
static constexpr uint32_t EXPECTED_TIMESTAMP = 0x3B727110;
static constexpr uint32_t EXPECTED_SIZE_OF_IMAGE = 0x008CD000;
static constexpr uint32_t IMAGE_BASE = 0x00400000;

static constexpr uint32_t MOD_SEC_VA = 0x00CCD000;
static constexpr uint32_t MOD_SEC_SIZE = 0x00001000;
static constexpr uint32_t MOD_DATA_VA = 0x00CCD000;
static constexpr uint32_t MOD_CODE_VA = 0x00CCD0C0;

static constexpr uint32_t MODDAT_SEC_VA = 0x00CCE000;
static constexpr uint32_t MODDAT_SEC_SIZE = 0x00003000;

// ==============================================================================
// Structures
// ==============================================================================
struct ExtraMissionEntry {
    uint8_t missionId;
    char    title[64];
};

struct PatchRuntimeState {
    int               extraCount;
    int               bPluginsLoaded;
    ExtraMissionEntry entries[85];
    char              fileBuf[4096];
    char              levBuf[2048];
};

#pragma pack(push, 1)
struct PatchConstants {
    // 0x00..0x13: Function pointers inside .mod
    void(__stdcall* pBuildExtraList)();
    const char* (__stdcall* pGetExtraTitle)(int index);
    uint8_t(__stdcall* pGetExtraId)(int index);
    int(__stdcall* pGetTotalCount)();
    void(__stdcall* pEnsurePluginsLoaded)();

    // 0x14..0x2B: Double-pointers to startopia.exe's verified IAT slots
    HANDLE(WINAPI** ppCreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
    BOOL(WINAPI** ppReadFile)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
    BOOL(WINAPI** ppCloseHandle)(HANDLE);
    HMODULE(WINAPI** ppLoadLibraryA)(LPCSTR);
    HWND(WINAPI** ppCreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
    void(__thiscall* pInitMission)(void* pStruct, short missionId, int flag);

    // 0x2C..0xB7: Constants & Relative Paths
    uint32_t addrProfilePtr;      // 0x009BE2C0
    uint32_t addrMissionStruct1;  // 0x008EF250
    uint32_t addrMissionStruct2;  // 0x008EF360
    char     szLevelsTxt[24];     // "missions\\levels.txt"
    char     szLevTxtFmt[28];     // "Text\\English\\Lev00.txt"
    char     szTitleTag[12];      // "title01"
    char     szPrefixMission[12]; // "Mission "
    char     szPluginLoader[32];  // "StartopiaPluginsLoader-1.01.dll"
    char     szVersionFmt[24];    // "%d.%02d-StartopiaPlus" (offset 0xA0 -> VA 0x00CCD0A0)
};
#pragma pack(pop)

static_assert(sizeof(PatchConstants) <= (MOD_CODE_VA - MOD_DATA_VA), "PatchConstants exceeds 192-byte header!");

// ==============================================================================
// Alphabetical .payload$ Sub-Segments
// ==============================================================================
#pragma section(".payload$01", read, execute)
#pragma section(".payload$02", read, execute)
#pragma section(".payload$03", read, execute)
#pragma section(".payload$04", read, execute)
#pragma section(".payload$05", read, execute)
#pragma section(".payload$06", read, execute)
#pragma section(".payload$07", read, execute)
#pragma section(".payload$08", read, execute)
#pragma section(".payload$09", read, execute)
#pragma section(".payload$10", read, execute)
#pragma section(".payload$11", read, execute)
#pragma section(".payload$12", read, execute)
#pragma section(".payload$13", read, execute)
#pragma section(".payload$14", read, execute)
#pragma section(".payload$15", read, execute)
#pragma section(".payload$16", read, execute)
#pragma section(".payload$17", read, execute)
#pragma section(".payload$18", read, execute)
#pragma section(".payload$19", read, execute)
#pragma section(".payload$20", read, execute)
#pragma section(".payload$21", read, execute)
#pragma section(".payload$22", read, execute)

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)

#pragma code_seg(".payload$01")
static void __stdcall Payload_EnsurePluginsLoaded()
{
    const auto* cfg = reinterpret_cast<const PatchConstants*>(MOD_DATA_VA);
    auto* state = reinterpret_cast<PatchRuntimeState*>(MODDAT_SEC_VA);

    if (!state->bPluginsLoaded) {
        state->bPluginsLoaded = 1;
        (*cfg->ppLoadLibraryA)(cfg->szPluginLoader);
    }
}
#pragma code_seg(".payload$02")
__declspec(naked) static void End_EnsurePluginsLoaded() { __asm { mov eax, 0x01 } }

#pragma code_seg(".payload$03")
static void __stdcall Payload_BuildExtraList()
{
    const auto* cfg = reinterpret_cast<const PatchConstants*>(MOD_DATA_VA);
    auto* state = reinterpret_cast<PatchRuntimeState*>(MODDAT_SEC_VA);

    if (!state->bPluginsLoaded) {
        state->bPluginsLoaded = 1;
        (*cfg->ppLoadLibraryA)(cfg->szPluginLoader);
    }

    state->extraCount = 0;

    constexpr DWORD kShare = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE hFile = (*cfg->ppCreateFileA)(
        cfg->szLevelsTxt, GENERIC_READ, kShare,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
        );

    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD len = 0;
        if ((*cfg->ppReadFile)(hFile, state->fileBuf, sizeof(state->fileBuf) - 2, &len, nullptr) && len > 0) {
            uint8_t* raw = reinterpret_cast<uint8_t*>(state->fileBuf);
            if (len >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
                DWORD outIdx = 0;
                for (DWORD j = 2; j + 1 < len; j += 2) {
                    state->fileBuf[outIdx++] = static_cast<char>(raw[j]);
                }
                len = outIdx;
            }
            else if (len >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
                for (DWORD j = 3; j < len; ++j) {
                    state->fileBuf[j - 3] = state->fileBuf[j];
                }
                len -= 3;
            }
            state->fileBuf[len] = '\0';

            uint32_t addedMask[4] = { 0, 0, 0, 0 };
            DWORD i = 0;
            while (i < len && state->extraCount < 85) {
                while (i < len && state->fileBuf[i] <= ' ') ++i;
                if (i >= len) break;

                if (state->fileBuf[i] != ';' && state->fileBuf[i] != '#' &&
                    i + 1 < len &&
                    state->fileBuf[i] >= '0' && state->fileBuf[i] <= '9' &&
                    state->fileBuf[i + 1] >= '0' && state->fileBuf[i + 1] <= '9')
                {
                    int id = (state->fileBuf[i] - '0') * 10 + (state->fileBuf[i + 1] - '0');
                    i += 2;
                    uint32_t bit = 1u << (id & 31);

                    if (id >= 13 && id <= 97 && !(addedMask[id >> 5] & bit)) {
                        while (i < len && (state->fileBuf[i] == ' ' || state->fileBuf[i] == '\t' || state->fileBuf[i] == '|')) {
                            ++i;
                        }
                        DWORD tStart = i;
                        while (i < len && state->fileBuf[i] != '\r' && state->fileBuf[i] != '\n') ++i;
                        DWORD tLen = i - tStart;
                        while (tLen > 0 && state->fileBuf[tStart + tLen - 1] <= ' ') --tLen;

                        ExtraMissionEntry& dst = state->entries[state->extraCount];
                        dst.missionId = static_cast<uint8_t>(id);
                        bool hasTitle = false;

                        if (tLen > 0) {
                            if (tLen > 63) tLen = 63;
                            for (DWORD k = 0; k < tLen; ++k) dst.title[k] = state->fileBuf[tStart + k];
                            dst.title[tLen] = '\0';
                            hasTitle = true;
                        }

                        if (!hasTitle) {
                            char levPath[32];
                            for (int k = 0; k < 24; ++k) levPath[k] = cfg->szLevTxtFmt[k];
                            levPath[16] = static_cast<char>('0' + (id / 10));
                            levPath[17] = static_cast<char>('0' + (id % 10));

                            HANDLE hLev = (*cfg->ppCreateFileA)(
                                levPath, GENERIC_READ, kShare,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
                                );
                            if (hLev != INVALID_HANDLE_VALUE) {
                                DWORD levLen = 0;
                                if ((*cfg->ppReadFile)(hLev, state->levBuf, sizeof(state->levBuf) - 1, &levLen, nullptr) && levLen > 0) {
                                    state->levBuf[levLen] = '\0';
                                    for (DWORD p = 0; p + 9 < levLen; ++p) {
                                        bool match = true;
                                        for (int m = 0; m < 7; ++m) {
                                            if (state->levBuf[p + m] != cfg->szTitleTag[m]) {
                                                match = false;
                                                break;
                                            }
                                        }
                                        if (match) {
                                            DWORD q = p + 7;
                                            while (q < levLen && state->levBuf[q] != '"' && state->levBuf[q] != '\n') ++q;
                                            if (q < levLen && state->levBuf[q] == '"') {
                                                ++q;
                                                DWORD qEnd = q;
                                                while (qEnd < levLen && state->levBuf[qEnd] != '"' && state->levBuf[qEnd] != '\r' && state->levBuf[qEnd] != '\n') {
                                                    ++qEnd;
                                                }
                                                DWORD copyLen = qEnd - q;
                                                if (copyLen > 0) {
                                                    if (copyLen > 63) copyLen = 63;
                                                    for (DWORD k = 0; k < copyLen; ++k) dst.title[k] = state->levBuf[q + k];
                                                    dst.title[copyLen] = '\0';
                                                    hasTitle = true;
                                                }
                                            }
                                            break;
                                        }
                                    }
                                }
                                (*cfg->ppCloseHandle)(hLev);
                            }
                        }

                        if (!hasTitle) {
                            for (int k = 0; k < 8; ++k) dst.title[k] = cfg->szPrefixMission[k];
                            dst.title[8] = static_cast<char>('0' + (id / 10));
                            dst.title[9] = static_cast<char>('0' + (id % 10));
                            dst.title[10] = '\0';
                        }

                        state->extraCount++;
                        addedMask[id >> 5] |= bit;
                    }
                }
                while (i < len && state->fileBuf[i] != '\n') ++i;
            }
        }
        (*cfg->ppCloseHandle)(hFile);
    }

    uint8_t* pProfile = *reinterpret_cast<uint8_t**>(cfg->addrProfilePtr);
    if (pProfile) {
        uint8_t newCap = static_cast<uint8_t>(9 + state->extraCount);
        if (pProfile[9] < newCap) {
            pProfile[9] = newCap;
        }
    }
}
#pragma code_seg(".payload$04")
__declspec(naked) static void End_BuildExtraList() { __asm { mov eax, 0x02 } }

#pragma code_seg(".payload$05")
static const char* __stdcall Payload_GetExtraTitle(int index)
{
    auto* state = reinterpret_cast<PatchRuntimeState*>(MODDAT_SEC_VA);
    int extraIdx = index - 10;
    if (extraIdx >= 0 && extraIdx < state->extraCount) {
        return state->entries[extraIdx].title;
    }
    return "";
}
#pragma code_seg(".payload$06")
__declspec(naked) static void End_GetExtraTitle() { __asm { mov eax, 0x03 } }

#pragma code_seg(".payload$07")
static uint8_t __stdcall Payload_GetExtraId(int index)
{
    auto* state = reinterpret_cast<PatchRuntimeState*>(MODDAT_SEC_VA);
    int extraIdx = index - 10;
    if (extraIdx >= 0 && extraIdx < state->extraCount) {
        return state->entries[extraIdx].missionId;
    }
    return 13;
}
#pragma code_seg(".payload$08")
__declspec(naked) static void End_GetExtraId() { __asm { mov eax, 0x04 } }

#pragma code_seg(".payload$09")
static int __stdcall Payload_GetTotalCount()
{
    auto* state = reinterpret_cast<PatchRuntimeState*>(MODDAT_SEC_VA);
    return 10 + state->extraCount;
}
#pragma code_seg(".payload$10")
__declspec(naked) static void End_GetTotalCount() { __asm { mov eax, 0x05 } }

#pragma code_seg(".payload$11")
static void __fastcall Payload_SyncMissionStart(void* pStruct, void* /*edx*/, short missionId, int flag)
{
    const auto* cfg = reinterpret_cast<const PatchConstants*>(MOD_DATA_VA);
    auto* state = reinterpret_cast<PatchRuntimeState*>(MODDAT_SEC_VA);

    if (!state->bPluginsLoaded) {
        state->bPluginsLoaded = 1;
        (*cfg->ppLoadLibraryA)(cfg->szPluginLoader);
    }

    cfg->pInitMission(pStruct, missionId, flag);

    if (reinterpret_cast<uintptr_t>(pStruct) == cfg->addrMissionStruct1 &&
        missionId >= 13 && missionId <= 97)
    {
        auto* src = reinterpret_cast<uint8_t*>(cfg->addrMissionStruct1);
        auto* dst = reinterpret_cast<uint8_t*>(cfg->addrMissionStruct2);
        for (int i = 0; i < 0x10A; ++i) dst[i] = src[i];
    }
}
#pragma code_seg(".payload$12")
__declspec(naked) static void End_SyncMissionStart() { __asm { mov eax, 0x06 } }

// ==============================================================================
// Byte-Exact Naked Trampolines
// ==============================================================================

#pragma code_seg(".payload$13")
__declspec(naked) static void Trampoline_MenuEntry()
{
    __asm {
        pushad
        mov eax, ds: [0x00CCD000]
        call eax
        popad
        mov esi, eax
        mov eax, ds : [0x009BE2C0]
        push 0x00594154
        ret
    }
}
#pragma code_seg(".payload$14")
__declspec(naked) static void End_MenuEntry() { __asm { mov eax, 0x07 } }

#pragma code_seg(".payload$15")
__declspec(naked) static void Trampoline_GetTitle()
{
    __asm {
        cmp esi, 0x0A
        jge extra_title
        mov eax, 0x00504F10
        call eax
        push 0x00594295
        ret
        extra_title :
        push ecx
            push edx
            push esi
            mov eax, ds : [0x00CCD004]
            call eax
            pop edx
            pop ecx
            push 0x00594295
            ret
    }
}
#pragma code_seg(".payload$16")
__declspec(naked) static void End_GetTitle() { __asm { mov eax, 0x08 } }

#pragma code_seg(".payload$17")
__declspec(naked) static void Trampoline_GetFolderId()
{
    __asm {
        cmp esi, 0x0A
        jge extra_id
        mov cl, byte ptr[esi + 0x0079CEA0]
        push 0x0059430A
        ret
        extra_id :
        push eax
            push edx
            push esi
            mov eax, ds : [0x00CCD008]
            call eax
            mov cl, al
            pop edx
            pop eax
            push 0x0059430A
            ret
    }
}
#pragma code_seg(".payload$18")
__declspec(naked) static void End_GetFolderId() { __asm { mov eax, 0x09 } }

#pragma code_seg(".payload$19")
__declspec(naked) static void Trampoline_LoopBound()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00CCD00C]
        call eax
        pop edx
        pop ecx
        cmp esi, eax
        mov[ebp - 0x10], esi
        mov[ebp - 0x14], ecx
        push 0x00594341
        ret
    }
}
#pragma code_seg(".payload$20")
__declspec(naked) static void End_LoopBound() { __asm { mov eax, 0x0A } }

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader-1.01.dll immediately before CreateWindowExA creates the game window,
// then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA (offset 0x24 in PatchConstants).
#pragma code_seg(".payload$21")
__declspec(naked) static void Trampoline_CreateWindowExA()
{
    __asm {
        pushad
        mov eax, ds: [0x00CCD010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds : [0x00CCD024]    // cfg->ppCreateWindowExA (points to startopia.exe IAT slot)
        jmp dword ptr[eax]         // tail-call user32!CreateWindowExA with caller's exact stack & return addr
    }
}
#pragma code_seg(".payload$22")
__declspec(naked) static void End_CreateWindowExA() { __asm { mov eax, 0x0B } }

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

// ==============================================================================
// PE Helper Functions
// ==============================================================================
static int RvaToRawOffset(const std::vector<uint8_t>& pe, uint32_t rva)
{
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(pe.data() + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);

    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        uint32_t span = (sec[i].Misc.VirtualSize > sec[i].SizeOfRawData)
            ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        if (rva >= sec[i].VirtualAddress && rva < sec[i].VirtualAddress + span) {
            return static_cast<int>(rva - sec[i].VirtualAddress + sec[i].PointerToRawData);
        }
    }
    return -1;
}

static uint32_t ResolveImportIAT(const std::vector<uint8_t>& pe, const char* targetFunc)
{
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(pe.data());
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(pe.data() + dos->e_lfanew);
    uint32_t impRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;

    int impRaw = RvaToRawOffset(pe, impRva);
    if (impRaw < 0) return 0;

    const auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(pe.data() + impRaw);
    while (desc->Name != 0 || desc->FirstThunk != 0) {
        uint32_t lookupRva = desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk;
        int lookupRaw = RvaToRawOffset(pe, lookupRva);
        if (lookupRaw >= 0) {
            const auto* thunk = reinterpret_cast<const uint32_t*>(pe.data() + lookupRaw);
            for (uint32_t idx = 0; thunk[idx] != 0; ++idx) {
                if ((thunk[idx] & 0x80000000) == 0) {
                    int hintRaw = RvaToRawOffset(pe, thunk[idx]);
                    if (hintRaw >= 0) {
                        const char* fnName = reinterpret_cast<const char*>(pe.data() + hintRaw + 2);
                        if (std::strcmp(fnName, targetFunc) == 0) {
                            return nt->OptionalHeader.ImageBase + desc->FirstThunk + (idx * 4);
                        }
                    }
                }
            }
        }
        ++desc;
    }
    return 0;
}

static uintptr_t UnwrapJumpThunk(const void* fnPtr)
{
    const auto* p = reinterpret_cast<const uint8_t*>(fnPtr);
    if (p[0] == 0xE9) {
        int32_t rel = *reinterpret_cast<const int32_t*>(p + 1);
        return reinterpret_cast<uintptr_t>(p + 5 + rel);
    }
    return reinterpret_cast<uintptr_t>(p);
}

static void WriteJmpHook(std::vector<uint8_t>& pe, uint32_t siteVA, uint32_t targetVA, size_t patchLen)
{
    int raw = RvaToRawOffset(pe, siteVA - IMAGE_BASE);
    std::memset(pe.data() + raw, 0x90, patchLen);
    pe[raw] = 0xE9;
    *reinterpret_cast<int32_t*>(pe.data() + raw + 1) = static_cast<int32_t>(targetVA - (siteVA + 5));
}

static int RedirectStartupVersionFormat(std::vector<uint8_t>& pe, uint32_t newFmtVA)
{
    // In startopia.exe v1.01, the startup loading & apology.tga renderer (around 0x00645320)
    // formats the lower-left version label via FUN_006ac8b0(..., s__d__02d_007aa254, (uint)DAT_00a0f32a).
    static constexpr uint32_t STOCK_VERSION_FMT_VA = 0x007AA254;

    int textRaw = RvaToRawOffset(pe, 0x00001000);
    size_t textSize = 0x0033AF86;
    int patchedCount = 0;

    // Restrict scan to the startup/apology screen renderer function range (0x00644000..0x00646000)
    // so other "%d.%02d" uses (e.g. timers/scores) are untouched.
    size_t scanStart = 0x00644000 - (IMAGE_BASE + 0x00001000);
    size_t scanEnd = 0x00646000 - (IMAGE_BASE + 0x00001000);
    if (scanEnd > textSize) scanEnd = textSize;

    for (size_t off = scanStart; off + 5 <= scanEnd; ++off) {
        uint8_t* p = pe.data() + textRaw + off;
        if (p[0] == 0x68 && *reinterpret_cast<uint32_t*>(p + 1) == STOCK_VERSION_FMT_VA) {
            uint32_t siteVA = IMAGE_BASE + 0x00001000 + static_cast<uint32_t>(off);
            *reinterpret_cast<uint32_t*>(p + 1) = newFmtVA;
            patchedCount++;
            std::printf("[OK] Redirected startup version format PUSH 0x%08X at 0x%08X -> 0x%08X\n",
                STOCK_VERSION_FMT_VA, siteVA, newFmtVA);
        }
    }

    return patchedCount;
}

// ==============================================================================
// Main Patcher Entry Point
// ==============================================================================
int main(int argc, char* argv[])
{
    std::string exePath = (argc > 1) ? argv[1] : "startopia.exe";
    std::string bakPath = exePath + ".bak";

    std::ifstream testBak(bakPath, std::ios::binary);
    if (!testBak.good()) {
        testBak.close();
        if (!CopyFileA(exePath.c_str(), bakPath.c_str(), FALSE)) {
            std::cerr << "[ERROR] Could not open " << exePath << " to create backup.\n";
            return 1;
        }
        std::cout << "[OK] Created clean backup: " << bakPath << "\n";
    }
    else {
        testBak.close();
        std::cout << "[INFO] Restoring clean base from: " << bakPath << "\n";
    }

    std::ifstream inFile(bakPath, std::ios::binary | std::ios::ate);
    if (!inFile) {
        std::cerr << "[ERROR] Failed to read " << bakPath << "\n";
        return 1;
    }
    size_t fileSize = static_cast<size_t>(inFile.tellg());
    inFile.seekg(0, std::ios::beg);
    std::vector<uint8_t> pe(fileSize);
    inFile.read(reinterpret_cast<char*>(pe.data()), fileSize);
    inFile.close();

    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(pe.data());
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(pe.data() + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != EXPECTED_TIMESTAMP ||
        nt->OptionalHeader.SizeOfImage != EXPECTED_SIZE_OF_IMAGE)
    {
        std::cerr << "[ERROR] PE fingerprint mismatch! Expected Startopia v1.01 (0x3B727110).\n";
        return 1;
    }

    struct FnSpan { uintptr_t start; uintptr_t end; size_t size; };
    auto getSpan = [](const void* fnStart, const void* fnEnd) -> FnSpan {
        uintptr_t s = UnwrapJumpThunk(fnStart);
        uintptr_t e = UnwrapJumpThunk(fnEnd);
        return { s, e, (e > s) ? static_cast<size_t>(e - s) : 0 };
        };

    FnSpan spInit = getSpan(&Payload_EnsurePluginsLoaded, &End_EnsurePluginsLoaded);
    FnSpan spBuild = getSpan(&Payload_BuildExtraList, &End_BuildExtraList);
    FnSpan spTitle = getSpan(&Payload_GetExtraTitle, &End_GetExtraTitle);
    FnSpan spId = getSpan(&Payload_GetExtraId, &End_GetExtraId);
    FnSpan spCount = getSpan(&Payload_GetTotalCount, &End_GetTotalCount);
    FnSpan spSync = getSpan(&Payload_SyncMissionStart, &End_SyncMissionStart);
    FnSpan spTrEntry = getSpan(&Trampoline_MenuEntry, &End_MenuEntry);
    FnSpan spTrTitle = getSpan(&Trampoline_GetTitle, &End_GetTitle);
    FnSpan spTrId = getSpan(&Trampoline_GetFolderId, &End_GetFolderId);
    FnSpan spTrBound = getSpan(&Trampoline_LoopBound, &End_LoopBound);
    FnSpan spTrWin = getSpan(&Trampoline_CreateWindowExA, &End_CreateWindowExA);

    bool strictlyOrdered =
        (spInit.end <= spBuild.start) &&
        (spBuild.end <= spTitle.start) &&
        (spTitle.end <= spId.start) &&
        (spId.end <= spCount.start) &&
        (spCount.end <= spSync.start) &&
        (spSync.end <= spTrEntry.start) &&
        (spTrEntry.end <= spTrTitle.start) &&
        (spTrTitle.end <= spTrId.start) &&
        (spTrId.end <= spTrBound.start) &&
        (spTrBound.end <= spTrWin.start);

    size_t totalSize = spInit.size + spBuild.size + spTitle.size + spId.size + spCount.size + spSync.size +
        spTrEntry.size + spTrTitle.size + spTrId.size + spTrBound.size + spTrWin.size;

    if (!strictlyOrdered || !spInit.size || !spBuild.size || !spTitle.size || !spId.size || !spCount.size ||
        !spSync.size || !spTrEntry.size || !spTrTitle.size || !spTrId.size || !spTrBound.size || !spTrWin.size ||
        totalSize > (MOD_SEC_SIZE - 0xC0))
    {
        std::cerr << "[ERROR] Sub-segment ordering/ICF check failed!\n";
        return 1;
    }

    WORD numSections = nt->FileHeader.NumberOfSections;
    IMAGE_SECTION_HEADER* secTable = IMAGE_FIRST_SECTION(nt);
    const IMAGE_SECTION_HEADER& lastSec = secTable[numSections - 1];

    uint32_t modRawOffset = lastSec.PointerToRawData + lastSec.SizeOfRawData;
    uint32_t moddatRawOffset = modRawOffset + MOD_SEC_SIZE;

    uintptr_t headerEndOffset = reinterpret_cast<uint8_t*>(&secTable[numSections + 2]) - pe.data();
    if (headerEndOffset > secTable[0].PointerToRawData) {
        std::cerr << "[ERROR] Not enough PE header slack for 2 new section headers.\n";
        return 1;
    }

    IMAGE_SECTION_HEADER secMod{};
    std::memcpy(secMod.Name, ".mod\0\0\0\0", 8);
    secMod.Misc.VirtualSize = MOD_SEC_SIZE;
    secMod.VirtualAddress = MOD_SEC_VA - IMAGE_BASE;
    secMod.SizeOfRawData = MOD_SEC_SIZE;
    secMod.PointerToRawData = modRawOffset;
    secMod.Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;

    IMAGE_SECTION_HEADER secModDat{};
    std::memcpy(secModDat.Name, ".moddat\0", 8);
    secModDat.Misc.VirtualSize = MODDAT_SEC_SIZE;
    secModDat.VirtualAddress = MODDAT_SEC_VA - IMAGE_BASE;
    secModDat.SizeOfRawData = MODDAT_SEC_SIZE;
    secModDat.PointerToRawData = moddatRawOffset;
    secModDat.Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

    secTable[numSections] = secMod;
    secTable[numSections + 1] = secModDat;
    nt->FileHeader.NumberOfSections = numSections + 2;
    nt->OptionalHeader.SizeOfImage += (MOD_SEC_SIZE + MODDAT_SEC_SIZE);

    if (pe.size() < moddatRawOffset + MODDAT_SEC_SIZE) {
        pe.resize(moddatRawOffset + MODDAT_SEC_SIZE, 0x00);
    }

    uint8_t* dst = pe.data() + modRawOffset + (MOD_CODE_VA - MOD_DATA_VA);
    uint32_t curVA = MOD_CODE_VA;

    auto emit = [&](const FnSpan& sp) -> uint32_t {
        uint32_t va = curVA;
        std::memcpy(dst, reinterpret_cast<const void*>(sp.start), sp.size);
        dst += sp.size;
        curVA += static_cast<uint32_t>(sp.size);
        return va;
        };

    uint32_t vaInit = emit(spInit);
    uint32_t vaBuild = emit(spBuild);
    uint32_t vaTitle = emit(spTitle);
    uint32_t vaId = emit(spId);
    uint32_t vaCount = emit(spCount);
    uint32_t vaSync = emit(spSync);
    uint32_t vaTrEntry = emit(spTrEntry);
    uint32_t vaTrTitle = emit(spTrTitle);
    uint32_t vaTrId = emit(spTrId);
    uint32_t vaTrBound = emit(spTrBound);
    uint32_t vaTrWin = emit(spTrWin);

    auto* cfg = reinterpret_cast<PatchConstants*>(pe.data() + modRawOffset);
    uintptr_t iatCreateFileA = ResolveImportIAT(pe, "CreateFileA");
    uintptr_t iatReadFile = ResolveImportIAT(pe, "ReadFile");
    uintptr_t iatCloseHandle = ResolveImportIAT(pe, "CloseHandle");
    uintptr_t iatLoadLibraryA = ResolveImportIAT(pe, "LoadLibraryA");
    uintptr_t iatCreateWindowExA = ResolveImportIAT(pe, "CreateWindowExA");

    if (!iatCreateFileA || !iatReadFile || !iatCloseHandle || !iatLoadLibraryA || !iatCreateWindowExA) {
        std::cerr << "[ERROR] Failed to resolve Win32 imports in IAT.\n";
        return 1;
    }

    *reinterpret_cast<uint32_t*>(&cfg->pBuildExtraList) = vaBuild;
    *reinterpret_cast<uint32_t*>(&cfg->pGetExtraTitle) = vaTitle;
    *reinterpret_cast<uint32_t*>(&cfg->pGetExtraId) = vaId;
    *reinterpret_cast<uint32_t*>(&cfg->pGetTotalCount) = vaCount;
    *reinterpret_cast<uint32_t*>(&cfg->pEnsurePluginsLoaded) = vaInit;

    *reinterpret_cast<uintptr_t*>(&cfg->ppCreateFileA) = iatCreateFileA;
    *reinterpret_cast<uintptr_t*>(&cfg->ppReadFile) = iatReadFile;
    *reinterpret_cast<uintptr_t*>(&cfg->ppCloseHandle) = iatCloseHandle;
    *reinterpret_cast<uintptr_t*>(&cfg->ppLoadLibraryA) = iatLoadLibraryA;
    *reinterpret_cast<uintptr_t*>(&cfg->ppCreateWindowExA) = iatCreateWindowExA;
    *reinterpret_cast<uintptr_t*>(&cfg->pInitMission) = 0x004BC160;

    cfg->addrProfilePtr = 0x009BE2C0;
    cfg->addrMissionStruct1 = 0x008EF250;
    cfg->addrMissionStruct2 = 0x008EF360;
    std::strcpy(cfg->szLevelsTxt, "missions\\levels.txt");
    std::strcpy(cfg->szLevTxtFmt, "Text\\English\\Lev00.txt");
    std::strcpy(cfg->szTitleTag, "title01");
    std::strcpy(cfg->szPrefixMission, "Mission ");
    std::strcpy(cfg->szPluginLoader, "StartopiaPluginsLoader-1.01.dll");
    std::strcpy(cfg->szVersionFmt, "%d.%02d-StartopiaPlus");

    // Redirect "%d.%02d" format string on startup loading & apology.tga screens
    uint32_t vaVersionFmt = MOD_DATA_VA + static_cast<uint32_t>(offsetof(PatchConstants, szVersionFmt));
    if (RedirectStartupVersionFormat(pe, vaVersionFmt) == 0) {
        std::cerr << "[WARN] Could not locate startup version format PUSH 0x007AA254 in 0x00644000..0x00646000.\n";
    }

    // Scan .text section for every 6-byte indirect call: FF 15 <iatCreateWindowExA>
    // and redirect it to CALL vaTrWin (E8 <rel32> 90) so StartopiaPluginsLoader-1.01.dll loads
    // right before CreateWindowExA opens the game window!
    int textRaw = RvaToRawOffset(pe, 0x00001000);
    size_t textSize = 0x0033AF86;
    int patchedWindowCalls = 0;

    for (size_t off = 0; off + 6 <= textSize; ++off) {
        uint8_t* p = pe.data() + textRaw + off;
        if (p[0] == 0xFF && p[1] == 0x15) {
            uint32_t targetSlot = *reinterpret_cast<uint32_t*>(p + 2);
            if (targetSlot == static_cast<uint32_t>(iatCreateWindowExA)) {
                uint32_t callSiteVA = IMAGE_BASE + 0x00001000 + static_cast<uint32_t>(off);
                p[0] = 0xE8; // CALL rel32
                *reinterpret_cast<int32_t*>(p + 1) = static_cast<int32_t>(vaTrWin - (callSiteVA + 5));
                p[5] = 0x90; // NOP
                patchedWindowCalls++;
            }
        }
    }

    if (patchedWindowCalls == 0) {
        std::cerr << "[ERROR] Could not locate any CreateWindowExA call sites in .text!\n";
        return 1;
    }
    std::printf("[OK] Redirected %d CreateWindowExA call site(s) -> StartopiaPluginsLoader-1.01.dll\n", patchedWindowCalls);

    // Campaign menu hooks
    WriteJmpHook(pe, 0x0059414D, vaTrEntry, 7);
    WriteJmpHook(pe, 0x00594290, vaTrTitle, 5);
    WriteJmpHook(pe, 0x00594304, vaTrId, 6);
    WriteJmpHook(pe, 0x00594338, vaTrBound, 9);

    // Mission startup sync + backup plugin loader trigger (0x005863AA)
    int hookStartRaw = RvaToRawOffset(pe, 0x005863AA - IMAGE_BASE);
    uint8_t callSync[5] = { 0xE8, 0, 0, 0, 0 };
    *reinterpret_cast<int32_t*>(callSync + 1) = static_cast<int32_t>(vaSync - (0x005863AA + 5));
    std::memcpy(pe.data() + hookStartRaw, callSync, sizeof(callSync));

    std::ofstream outFile(exePath, std::ios::binary);
    outFile.write(reinterpret_cast<const char*>(pe.data()), pe.size());
    outFile.close();

    std::printf("[SUCCESS] Patched %s cleanly (CreateWindowExA Plugin Loader + Expanded Campaign + Version Label)!\n", exePath.c_str());
    return 0;
}
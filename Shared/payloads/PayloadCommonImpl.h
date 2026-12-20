// =============================================================================
// Shared payload - source template compiled once per game version.
//
// The including file defines:
//   PATCH_MOD_VA        VA of this version's .mod section (constants block)
//   PATCH_STATE_VA      VA of this version's .moddat section (runtime state)
//   PAYLOAD_NS          unique namespace so the versions do not mix symbols
//   PAYLOAD_SPANS       name of the exported span table
//   PAYLOAD_SEG_01..12  section names for the 6 functions + 6 end markers
//
// Every version gets its own compiled copy with its own addresses baked in.
// That way each patched exe only uses sections placed next to its own image
// and never depends on another version's address layout.
// =============================================================================
#include "../PatcherTypes.h"

#include <cstring>

__pragma(section(PAYLOAD_SEG_01, read, execute))
__pragma(section(PAYLOAD_SEG_02, read, execute))
__pragma(section(PAYLOAD_SEG_03, read, execute))
__pragma(section(PAYLOAD_SEG_04, read, execute))
__pragma(section(PAYLOAD_SEG_05, read, execute))
__pragma(section(PAYLOAD_SEG_06, read, execute))
__pragma(section(PAYLOAD_SEG_07, read, execute))
__pragma(section(PAYLOAD_SEG_08, read, execute))
__pragma(section(PAYLOAD_SEG_09, read, execute))
__pragma(section(PAYLOAD_SEG_10, read, execute))
__pragma(section(PAYLOAD_SEG_11, read, execute))
__pragma(section(PAYLOAD_SEG_12, read, execute))

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)

namespace PAYLOAD_NS {

__pragma(code_seg(PAYLOAD_SEG_01))
void __stdcall Payload_EnsurePluginsLoaded()
{
    const auto* cfg = reinterpret_cast<const PatchConstants*>(PATCH_MOD_VA);
    auto* state = reinterpret_cast<PatchRuntimeState*>(PATCH_STATE_VA);

    if (!state->bPluginsLoaded) {
        state->bPluginsLoaded = 1;
        (*cfg->ppLoadLibraryA)(cfg->szPluginLoader);
    }
}
__pragma(code_seg(PAYLOAD_SEG_02))
__declspec(naked) void End_EnsurePluginsLoaded() { __asm { mov eax, 0x01 } }

__pragma(code_seg(PAYLOAD_SEG_03))
void __stdcall Payload_BuildExtraList()
{
    const auto* cfg = reinterpret_cast<const PatchConstants*>(PATCH_MOD_VA);
    auto* state = reinterpret_cast<PatchRuntimeState*>(PATCH_STATE_VA);

    if (!state->bPluginsLoaded) {
        state->bPluginsLoaded = 1;
        (*cfg->ppLoadLibraryA)(cfg->szPluginLoader);
    }

    state->extraCount = 0;
    state->extraFirstIndex = 0x7FFFFFFF; // no extras until a menu lists them
    state->emptyTitle = '\0';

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

    // The menu guard of each build reads one mission-count byte inside the
    // loaded profile: profile+9 on 1.01, profile+8 on the b3 builds. The
    // version table gives that byte's address; its offset from the profile
    // pointer variable is the byte index to grow. 1.00 has no such counter
    // (its list is grown by the append trampoline), so it sets the address to
    // 0 and this block does nothing.
    if (cfg->addrProfileCapacity) {
        uint32_t capOff = cfg->addrProfileCapacity - cfg->addrProfilePtr;
        if (capOff >= 8 && capOff < 0x200) {
            auto* pProfile = *reinterpret_cast<uint8_t**>(cfg->addrProfilePtr);
            if (pProfile) {
                uint8_t newCap = static_cast<uint8_t>(9 + state->extraCount);
                if (pProfile[capOff] < newCap) {
                    pProfile[capOff] = newCap;
                }
            }
        }
    }
}
__pragma(code_seg(PAYLOAD_SEG_04))
__declspec(naked) void End_BuildExtraList() { __asm { mov eax, 0x02 } }

__pragma(code_seg(PAYLOAD_SEG_05))
const char* __stdcall Payload_GetExtraTitle(int index)
{
    auto* state = reinterpret_cast<PatchRuntimeState*>(PATCH_STATE_VA);
    int extraIdx = index - 10;
    if (extraIdx >= 0 && extraIdx < state->extraCount) {
        return state->entries[extraIdx].title;
    }
    // No string literal here: the payload is copied out of the patcher, so a
    // literal pointer would point into the patcher's .rdata, not the game.
    return &state->emptyTitle;
}
__pragma(code_seg(PAYLOAD_SEG_06))
__declspec(naked) void End_GetExtraTitle() { __asm { mov eax, 0x03 } }

__pragma(code_seg(PAYLOAD_SEG_07))
uint8_t __stdcall Payload_GetExtraId(int index)
{
    auto* state = reinterpret_cast<PatchRuntimeState*>(PATCH_STATE_VA);
    int extraIdx = index - 10;
    if (extraIdx >= 0 && extraIdx < state->extraCount) {
        return state->entries[extraIdx].missionId;
    }
    return 13;
}
__pragma(code_seg(PAYLOAD_SEG_08))
__declspec(naked) void End_GetExtraId() { __asm { mov eax, 0x04 } }

__pragma(code_seg(PAYLOAD_SEG_09))
int __stdcall Payload_GetTotalCount()
{
    auto* state = reinterpret_cast<PatchRuntimeState*>(PATCH_STATE_VA);
    return 10 + state->extraCount;
}
__pragma(code_seg(PAYLOAD_SEG_10))
__declspec(naked) void End_GetTotalCount() { __asm { mov eax, 0x05 } }

__pragma(code_seg(PAYLOAD_SEG_11))
void __fastcall Payload_SyncMissionStart(void* pStruct, void* /*edx*/, short missionId, int flag)
{
    const auto* cfg = reinterpret_cast<const PatchConstants*>(PATCH_MOD_VA);
    auto* state = reinterpret_cast<PatchRuntimeState*>(PATCH_STATE_VA);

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
__pragma(code_seg(PAYLOAD_SEG_12))
__declspec(naked) void End_SyncMissionStart() { __asm { mov eax, 0x06 } }

} // namespace PAYLOAD_NS

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

extern const PayloadSpan PAYLOAD_SPANS[kCommonSlotCount] = {
    { reinterpret_cast<const void*>(&PAYLOAD_NS::Payload_EnsurePluginsLoaded), reinterpret_cast<const void*>(&PAYLOAD_NS::End_EnsurePluginsLoaded) },
    { reinterpret_cast<const void*>(&PAYLOAD_NS::Payload_BuildExtraList), reinterpret_cast<const void*>(&PAYLOAD_NS::End_BuildExtraList) },
    { reinterpret_cast<const void*>(&PAYLOAD_NS::Payload_GetExtraTitle), reinterpret_cast<const void*>(&PAYLOAD_NS::End_GetExtraTitle) },
    { reinterpret_cast<const void*>(&PAYLOAD_NS::Payload_GetExtraId), reinterpret_cast<const void*>(&PAYLOAD_NS::End_GetExtraId) },
    { reinterpret_cast<const void*>(&PAYLOAD_NS::Payload_GetTotalCount), reinterpret_cast<const void*>(&PAYLOAD_NS::End_GetTotalCount) },
    { reinterpret_cast<const void*>(&PAYLOAD_NS::Payload_SyncMissionStart), reinterpret_cast<const void*>(&PAYLOAD_NS::End_SyncMissionStart) },
};

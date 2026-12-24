// =============================================================================
// Startopia 1.01  (PE TimeDateStamp 0x3B727110)
//
// Verified section map:
//   .text   VA=0x00401000 VSize=0x0033AF86 RawPtr=0x00001000 RawSize=0x0033B000
//   .rdata  VA=0x0073C000 VSize=0x00034D46 RawPtr=0x0033C000 RawSize=0x00035000
//   .data   VA=0x00771000 VSize=0x00559EC8 RawPtr=0x00371000 RawSize=0x00049000
//   .rsrc   VA=0x00CCB000 VSize=0x00001C18 RawPtr=0x003BA000 RawSize=0x00002000
//
// The trampolines below contain absolute addresses of this build, so every
// version needs its own copies. The payload slot order is:
//   MenuEntry, GetTitle, GetFolderId, LoopBound, CreateWindowExA
// (.payload$60 .. .payload$69)
// =============================================================================
#include "../PatcherTypes.h"

#if defined(_MSC_VER)
#pragma section(".payload$20C", read, execute)
#pragma section(".payload$20D", read, execute)
#pragma section(".payload$20E", read, execute)
#pragma section(".payload$20F", read, execute)
#pragma section(".payload$210", read, execute)
#pragma section(".payload$211", read, execute)
#pragma section(".payload$212", read, execute)
#pragma section(".payload$213", read, execute)
#pragma section(".payload$214", read, execute)
#pragma section(".payload$215", read, execute)
#pragma section(".payload$216", read, execute)
#pragma section(".payload$217", read, execute)

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)
#endif

// Replaces 7 bytes at 0x0059414D in the campaign menu builder.
// Rebuilds the mission list, then resumes at 0x00594154.
PATCHER_CODE_SEG(".payload$20C")
PATCHER_NAKED static void Trampoline_MenuEntry()
{
#if defined(_MSC_VER)
    __asm {
        pushad
        mov eax, ds:[0x00CCD000]
        call eax
        popad
        mov esi, eax
        mov eax, ds:[0x009BE2C0]
        push 0x00594154
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "pushad\n\t"
        "mov eax, ds:[0x00CCD000]\n\t"
        "call eax\n\t"
        "popad\n\t"
        "mov esi, eax\n\t"
        "mov eax, ds:[0x009BE2C0]\n\t"
        "push 0x00594154\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$20D")
PATCHER_NAKED static void End_MenuEntry() PAYLOAD_END_MARKER(0x07)

// Replaces 5 bytes at 0x00594290. Entries 0..9 use the stock title lookup,
// extra entries use the list built by the payload.
PATCHER_CODE_SEG(".payload$20E")
PATCHER_NAKED static void Trampoline_GetTitle()
{
#if defined(_MSC_VER)
    __asm {
        cmp esi, 0x0A
        jge extra_title
        mov eax, 0x00504F10
        call eax
        push 0x00594295
        ret
    extra_title:
        push ecx
        push edx
        push esi
        mov eax, ds:[0x00CCD004]
        call eax
        pop edx
        pop ecx
        push 0x00594295
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "cmp esi, 0x0A\n\t"
        "jge 1f\n\t"
        "mov eax, 0x00504F10\n\t"
        "call eax\n\t"
        "push 0x00594295\n\t"
        "ret\n\t"
        "1:\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "push esi\n\t"
        "mov eax, ds:[0x00CCD004]\n\t"
        "call eax\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "push 0x00594295\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$20F")
PATCHER_NAKED static void End_GetTitle() PAYLOAD_END_MARKER(0x08)

// Replaces 6 bytes at 0x00594304.
PATCHER_CODE_SEG(".payload$210")
PATCHER_NAKED static void Trampoline_GetFolderId()
{
#if defined(_MSC_VER)
    __asm {
        cmp esi, 0x0A
        jge extra_id
        mov cl, byte ptr[esi + 0x0079CEA0]
        push 0x0059430A
        ret
    extra_id:
        push eax
        push edx
        push esi
        mov eax, ds:[0x00CCD008]
        call eax
        mov cl, al
        pop edx
        pop eax
        push 0x0059430A
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "cmp esi, 0x0A\n\t"
        "jge 1f\n\t"
        "mov cl, byte ptr [esi + 0x0079CEA0]\n\t"
        "push 0x0059430A\n\t"
        "ret\n\t"
        "1:\n\t"
        "push eax\n\t"
        "push edx\n\t"
        "push esi\n\t"
        "mov eax, ds:[0x00CCD008]\n\t"
        "call eax\n\t"
        "mov cl, al\n\t"
        "pop edx\n\t"
        "pop eax\n\t"
        "push 0x0059430A\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$211")
PATCHER_NAKED static void End_GetFolderId() PAYLOAD_END_MARKER(0x09)

// Replaces 9 bytes at 0x00594338: loop bound becomes 10 + extraCount.
PATCHER_CODE_SEG(".payload$212")
PATCHER_NAKED static void Trampoline_LoopBound()
{
#if defined(_MSC_VER)
    __asm {
        push ecx
        push edx
        mov eax, ds:[0x00CCD00C]
        call eax
        pop edx
        pop ecx
        cmp esi, eax
        mov [ebp - 0x10], esi
        mov [ebp - 0x14], ecx
        push 0x00594341
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "mov eax, ds:[0x00CCD00C]\n\t"
        "call eax\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "cmp esi, eax\n\t"
        "mov [ebp - 0x10], esi\n\t"
        "mov [ebp - 0x14], ecx\n\t"
        "push 0x00594341\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$213")
PATCHER_NAKED static void End_LoopBound() PAYLOAD_END_MARKER(0x0A)

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
PATCHER_CODE_SEG(".payload$214")
PATCHER_NAKED static void Trampoline_CreateWindowExA()
{
#if defined(_MSC_VER)
    __asm {
        pushad
        mov eax, ds:[0x00CCD010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds:[0x00CCD024]    // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "pushad\n\t"
        "mov eax, ds:[0x00CCD010]\n\t"
        "call eax\n\t"
        "popad\n\t"
        "mov eax, ds:[0x00CCD024]\n\t"
        "jmp dword ptr [eax]\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$215")
PATCHER_NAKED static void End_CreateWindowExA() PAYLOAD_END_MARKER(0x0B)

#if defined(_MSC_VER)
#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()
#endif

extern const PayloadSpan kTrampolines_1_01[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { nullptr,                        nullptr                },  // no menu guard hook
    { nullptr,                        nullptr                },  // no early GetCommandLineA hook
};

extern const VersionTargets kTargets_1_01 = {
    /* initMissionFn        */ 0x004BC160,
    /* profilePtrAddr       */ 0x009BE2C0,
    /* missionStructA       */ 0x008EF250,
    /* missionStructB       */ 0x008EF360,
    /* profileCapacityAddr  */ 0x009BE2C9,   // profile[9]: mission count
    /* versionFmtStringVA   */ 0x007AA254,
    /* versionFmtScanStart  */ 0x00644000,
    /* versionFmtScanEnd    */ 0x00646000,
    /* textVA               */ 0x00401000,
    /* textVSize            */ 0x0033AF86,
    /* versionFmt           */ nullptr,   // shared "%d.%02d-StartopiaPlus"
    /* hooks                */ {
        /* menuEntrySite    */ 0x0059414D,
        /* menuEntryLen     */ 7,
        /* getTitleSite     */ 0x00594290,
        /* getTitleLen      */ 5,
        /* getFolderIdSite  */ 0x00594304,
        /* getFolderIdLen   */ 6,
        /* loopBoundSite    */ 0x00594338,
        /* loopBoundLen     */ 9,
        /* menuGuardSite    */ 0,
        /* menuGuardLen     */ 0,
        /* missionStartSite */ 0x005863AA,
        /* cmdLineSite      */ 0,            // plugins load at CreateWindowExA
    },
    /* modSectionVA */ 0x00CCD000,
    /* stateVA      */ 0x00CCF000,
};

const VersionPatch kVersion_1_01 = {
    /* name        */ "1.01",
    /* timestamp   */ 0x3B727110,
    /* sizeOfImage */ 0x008CD000,
    /* status      */ VersionStatus::Supported,
    /* note        */ nullptr,
    /* targets     */ &kTargets_1_01,
    /* trampolines */ kTrampolines_1_01,
    /* payloadSpans */ kPayloadSpans_1_01,
};
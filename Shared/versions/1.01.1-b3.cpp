// =============================================================================
// Startopia 1.01.1-b3
//   PE TimeDateStamp 0x60985B0A  SizeOfImage 0x00857000
//
// Section map of this build:
//   .text   VA=0x00401000 VSize=0x0037F58C RawPtr=0x000400
//   .rdata  VA=0x00781000 VSize=0x00083F28 RawPtr=0x37FA00
//   .data   VA=0x00805000 VSize=0x00409DAC RawPtr=0x403A00
//   .rsrc   VA=0x00C0F000
//   .reloc  VA=0x00C11000
//
// The campaign menu builder of this build is FUN_005EBE50 (Ghidra numbering):
//   loop 1 (0x005EBED0..0x005EBF66) adds the 10 stock missions,
//   loop 2 (0x005EBF80..0x005EC05F) adds the entries taken from the profile.
// Loop 2 is the one the patch grows: its per-iteration guard (profile byte +8)
// and its final bound (10) are both redirected to GetTotalCount, and its title
// and mission-id lookups call the payload for indexes >= 10.
//
// Payload slot order in kTrampolines: MenuEntry, GetTitle, GetFolderId,
// LoopBound, CreateWindowExA, MenuGuard (.payload$70 .. .payload$7B).
// =============================================================================
#include "../PatcherTypes.h"

#if defined(_MSC_VER)
#pragma section(".payload$30C", read, execute)
#pragma section(".payload$30D", read, execute)
#pragma section(".payload$30E", read, execute)
#pragma section(".payload$30F", read, execute)
#pragma section(".payload$310", read, execute)
#pragma section(".payload$311", read, execute)
#pragma section(".payload$312", read, execute)
#pragma section(".payload$313", read, execute)
#pragma section(".payload$314", read, execute)
#pragma section(".payload$315", read, execute)
#pragma section(".payload$316", read, execute)
#pragma section(".payload$317", read, execute)
#pragma section(".payload$318", read, execute)
#pragma section(".payload$319", read, execute)

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)
#endif

// Replaces 6 bytes at 0x005EBE8D (mov ecx,[0x00C0457C]) in FUN_005EBE50.
// Builds the extra mission list once per menu build, then replays the original
// profile load and resumes at 0x005EBE93.
PATCHER_CODE_SEG(".payload$30C")
PATCHER_NAKED static void Trampoline_MenuEntry()
{
#if defined(_MSC_VER)
    __asm {
        pushad
        mov eax, ds:[0x00C57000]    // cfg->pBuildExtraList
        call eax
        popad
        mov ecx, ds:[0x00C0457C]    // profile pointer
        push 0x005EBE93
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "pushad\n\t"
        "mov eax, ds:[0x00C57000]\n\t"
        "call eax\n\t"
        "popad\n\t"
        "mov ecx, ds:[0x00C0457C]\n\t"
        "push 0x005EBE93\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$30D")
PATCHER_NAKED static void End_MenuEntry() PAYLOAD_END_MARKER(0x31)

// Replaces 5 bytes at 0x005EBFB0 (call title lookup 0x006A0DB0) in loop 2.
// Index 0..9 uses the stock lookup, extra entries use the payload list.
PATCHER_CODE_SEG(".payload$30E")
PATCHER_NAKED static void Trampoline_GetTitle()
{
#if defined(_MSC_VER)
    __asm {
        cmp ebx, 0x0A
        jge extra_title
        mov eax, 0x006A0DB0
        call eax
        push 0x005EBFB5
        ret
    extra_title:
        push ecx
        push edx
        push ebx
        mov eax, ds:[0x00C57004]    // cfg->pGetExtraTitle
        call eax
        pop ebx
        pop edx
        pop ecx
        push 0x005EBFB5
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "cmp ebx, 0x0A\n\t"
        "jge 1f\n\t"
        "mov eax, 0x006A0DB0\n\t"
        "call eax\n\t"
        "push 0x005EBFB5\n\t"
        "ret\n\t"
        "1:\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "push ebx\n\t"
        "mov eax, ds:[0x00C57004]\n\t"
        "call eax\n\t"
        "pop ebx\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "push 0x005EBFB5\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$30F")
PATCHER_NAKED static void End_GetTitle() PAYLOAD_END_MARKER(0x32)

// Replaces 7 bytes at 0x005EC00F (movzx eax,[ebx+0x0080E6AC]) in loop 2.
PATCHER_CODE_SEG(".payload$310")
PATCHER_NAKED static void Trampoline_GetFolderId()
{
#if defined(_MSC_VER)
    __asm {
        cmp ebx, 0x0A
        jge extra_id
        movzx eax, byte ptr[ebx + 0x0080E6AC]
        push 0x005EC016
        ret
    extra_id:
        push ecx
        push edx
        push ebx
        mov eax, ds:[0x00C57008]    // cfg->pGetExtraId
        call eax
        movzx eax, al               // original wrote a zero-extended byte to eax
        pop ebx
        pop edx
        pop ecx
        push 0x005EC016
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "cmp ebx, 0x0A\n\t"
        "jge 1f\n\t"
        "movzx eax, byte ptr [ebx + 0x0080E6AC]\n\t"
        "push 0x005EC016\n\t"
        "ret\n\t"
        "1:\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "push ebx\n\t"
        "mov eax, ds:[0x00C57008]\n\t"
        "call eax\n\t"
        "movzx eax, al\n\t"
        "pop ebx\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "push 0x005EC016\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$311")
PATCHER_NAKED static void End_GetFolderId() PAYLOAD_END_MARKER(0x33)

// Replaces 9 bytes at 0x005EC05C (cmp ebx,0x0A / jl 0x005EBF80).
// The loop now ends at 10 + extraCount instead of 10.
PATCHER_CODE_SEG(".payload$312")
PATCHER_NAKED static void Trampoline_LoopBound()
{
#if defined(_MSC_VER)
    __asm {
        push ecx
        push edx
        mov eax, ds:[0x00C5700C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        cmp ebx, eax
        jl loop_again
        push 0x005EC065
        ret
    loop_again:
        push 0x005EBF80
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "mov eax, ds:[0x00C5700C]\n\t"
        "call eax\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "cmp ebx, eax\n\t"
        "jl 1f\n\t"
        "push 0x005EC065\n\t"
        "ret\n\t"
        "1:\n\t"
        "push 0x005EBF80\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$313")
PATCHER_NAKED static void End_LoopBound() PAYLOAD_END_MARKER(0x34)

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
PATCHER_CODE_SEG(".payload$314")
PATCHER_NAKED static void Trampoline_CreateWindowExA()
{
#if defined(_MSC_VER)
    __asm {
        pushad
        mov eax, ds:[0x00C57010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds:[0x00C57024]    // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "pushad\n\t"
        "mov eax, ds:[0x00C57010]\n\t"
        "call eax\n\t"
        "popad\n\t"
        "mov eax, ds:[0x00C57024]\n\t"
        "jmp dword ptr [eax]\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$315")
PATCHER_NAKED static void End_CreateWindowExA() PAYLOAD_END_MARKER(0x35)

// Replaces 9 bytes at 0x005EBF80 (mov eax,[profile] / movzx eax,[eax+8]) at the
// top of loop 2. eax becomes max(profile[8], 10 + extraCount), so the guard
// "cmp ebx,eax / ja skip" lets the extra indexes through, then resumes at
// 0x005EBF89 where that compare is executed.
PATCHER_CODE_SEG(".payload$316")
PATCHER_NAKED static void Trampoline_MenuGuard()
{
#if defined(_MSC_VER)
    __asm {
        push ecx
        push edx
        mov eax, ds:[0x00C0457C]
        movzx eax, byte ptr[eax + 8]
        cmp ebx, 0x0A
        jb guard_stock              // indexes 0..9 keep the stock limit
        mov eax, ds:[0x00C5700C]    // cfg->pGetTotalCount
        call eax
        dec eax                     // eax = last allowed index
    guard_stock:
        pop edx
        pop ecx
        push 0x005EBF89
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "mov eax, ds:[0x00C0457C]\n\t"
        "movzx eax, byte ptr [eax + 8]\n\t"
        "cmp ebx, 0x0A\n\t"
        "jb 1f\n\t"
        "mov eax, ds:[0x00C5700C]\n\t"
        "call eax\n\t"
        "dec eax\n\t"
        "1:\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "push 0x005EBF89\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$317")
PATCHER_NAKED static void End_MenuGuard() PAYLOAD_END_MARKER(0x36)

#if defined(_MSC_VER)
#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()
#endif

extern const PayloadSpan kTrampolines_1_01_1_b3[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { reinterpret_cast<const void*>(&Trampoline_MenuGuard), reinterpret_cast<const void*>(&End_MenuGuard) },
    { nullptr,                        nullptr                },  // no early GetCommandLineA hook
};

extern const VersionTargets kTargets_1_01_1_b3 = {
    /* initMissionFn        */ 0x005EA5E0,   // FUN_005EA5E0(this, short id, int)
    /* profilePtrAddr       */ 0x00C0457C,   // DAT_00C0457C
    /* missionStructA       */ 0x00B7F5E8,   // DAT_00B7F5E8 (mission descriptor)
    /* missionStructB       */ 0x00B7F4C8,   // DAT_00B7F4C8 (copy target)
    /* profileCapacityAddr  */ 0x00C04584,   // profile[8]: profile mission count (FUN_005EBE50 guard)
    /* versionFmtStringVA   */ 0x007ACB04,   // "v%d.%02d"
    /* versionFmtScanStart  */ 0x005B7400,
    /* versionFmtScanEnd    */ 0x005B7500,
    /* textVA               */ 0x00401000,
    /* textVSize            */ 0x0037F58C,
    /* versionFmt           */ "v%d.%02d-StartopiaPlus",
    /* hooks                */ {
        /* menuEntrySite    */ 0x005EBE8D,
        /* menuEntryLen     */ 6,
        /* getTitleSite     */ 0x005EBFB0,
        /* getTitleLen      */ 5,
        /* getFolderIdSite  */ 0x005EC00F,
        /* getFolderIdLen   */ 7,
        /* loopBoundSite    */ 0x005EC05C,
        /* loopBoundLen     */ 9,
        /* menuGuardSite    */ 0x005EBF80,
        /* menuGuardLen     */ 9,
        /* missionStartSite */ 0x00671D1A,
        /* cmdLineSite      */ 0,            // plugins load at CreateWindowExA
    },
    /* modSectionVA */ 0x00C57000,
    /* stateVA      */ 0x00C59000,
};

const VersionPatch kVersion_1_01_1_b3 = {
    /* name        */ "1.01.1-b3",
    /* timestamp   */ 0x60985B0A,
    /* sizeOfImage */ 0x00857000,
    /* status      */ VersionStatus::Supported,
    /* note        */ nullptr,
    /* targets     */ &kTargets_1_01_1_b3,
    /* trampolines */ kTrampolines_1_01_1_b3,
    /* payloadSpans */ kPayloadSpans_1_01_1_b3,
};
// =============================================================================
// Startopia 1.02  (PE TimeDateStamp 0x4129209B, SizeOfImage 0x0098F000)
//
// Read from the supplied 1.02 StarTopia.exe (4 sections):
//   .text   VA=0x00401000 VSize=0x0048A5F1 RawPtr=0x00001000 RawSize=0x0048B000
//   .rdata  VA=0x0088C000 VSize=0x0006C010 RawPtr=0x0048C000 RawSize=0x0006D000
//   .data   VA=0x008F9000 VSize=0x0049380C RawPtr=0x004F9000 RawSize=0x0001A000
//   .rsrc   VA=0x00D8D000 VSize=0x00001C30 RawPtr=0x00513000 RawSize=0x00002000
//
// Cross-checked in the supplied 1.02 Ghidra dump (startopia.exe_1.02.c):
//   campaign menu builder  FUN_005C42A0
//   mission id table       VA 0x00907AD8  01 02 03 0B 0C 05 06 07 08 09
//   profile pointer        VA 0x00A8045C
//   mission descriptor B   VA 0x00A48218  (filled from the mission file)
//   mission descriptor A   VA 0x00A48328  (copy target, 0x10A bytes)
//   mission init function  FUN_004D9700  (this, short id, int flag)
//   start-with-id call     VA 0x005B7245
//   loading-screen label   "%d.%02d" at 0x008CD280 (pushed at 0x0068647B)
//   menu label format      "v%d.%02d" at 0x008B5408 (separate label; not the
//                          one shown on the loading and apology screens)
//
// 1.02 uses the same menu code shape as 1.01, with these differences:
//   - the builder keeps its loop index and mission count in stack slots, not
//     in esi, so the trampolines read [ebp-0x10] and [ebp-0x289]
//   - the stock list is guarded per item against profile[8]; that guard is
//     hooked too (menu guard slot) so extra entries are not skipped
//   - the campaign list starts at panel+0x170, not 0x170 of another object
//
// Payload slot order in kTrampolines: MenuEntry, GetTitle, GetFolderId,
// LoopBound, CreateWindowExA, MenuGuard (.payload$30 .. .payload$41).
// =============================================================================
#include "../PatcherTypes.h"

#if defined(_MSC_VER)
#pragma section(".payload$50C", read, execute)
#pragma section(".payload$50D", read, execute)
#pragma section(".payload$50E", read, execute)
#pragma section(".payload$50F", read, execute)
#pragma section(".payload$510", read, execute)
#pragma section(".payload$511", read, execute)
#pragma section(".payload$512", read, execute)
#pragma section(".payload$513", read, execute)
#pragma section(".payload$514", read, execute)
#pragma section(".payload$515", read, execute)
#pragma section(".payload$516", read, execute)
#pragma section(".payload$517", read, execute)
#pragma section(".payload$518", read, execute)
#pragma section(".payload$519", read, execute)

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)
#endif

// Replaces 5 bytes at 0x005C42DF (mov eax,[0x00A8045C]).
// Builds the extra mission list right after the campaign page is created,
// then replays the original load of the profile pointer and resumes.
PATCHER_CODE_SEG(".payload$50C")
PATCHER_NAKED static void Trampoline_MenuEntry()
{
#if defined(_MSC_VER)
    __asm {
        pushad
        mov eax, ds:[0x00D8F000]    // cfg->pBuildExtraList
        call eax
        popad
        mov eax, ds:[0x00A8045C]    // profile pointer
        push 0x005C42E4
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "pushad\n\t"
        "mov eax, ds:[0x00D8F000]\n\t"
        "call eax\n\t"
        "popad\n\t"
        "mov eax, ds:[0x00A8045C]\n\t"
        "push 0x005C42E4\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$50D")
PATCHER_NAKED static void End_MenuEntry() PAYLOAD_END_MARKER(0x61)

// Replaces 5 bytes at 0x005C4547 (call 0x00532730, the stock title lookup).
// ecx already points at the stock title array. Index 0..9 uses the stock
// lookup, index 10.. uses the list built by the payload. Resumes at 0x005C454C.
PATCHER_CODE_SEG(".payload$50E")
PATCHER_NAKED static void Trampoline_GetTitle()
{
#if defined(_MSC_VER)
    __asm {
        cmp dword ptr[ebp - 0x10], 0x0A
        jge extra_title
        mov eax, 0x00532730
        call eax
        push 0x005C454C
        ret
    extra_title:
        push ecx
        push edx
        mov eax, ds:[0x00D8F004]    // cfg->pGetExtraTitle
        push dword ptr[ebp - 0x10]
        call eax
        pop edx
        pop ecx
        push 0x005C454C
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "cmp dword ptr [ebp - 0x10], 0x0A\n\t"
        "jge 1f\n\t"
        "mov eax, 0x00532730\n\t"
        "call eax\n\t"
        "push 0x005C454C\n\t"
        "ret\n\t"
        "1:\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "mov eax, ds:[0x00D8F004]\n\t"
        "push dword ptr [ebp - 0x10]\n\t"
        "call eax\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "push 0x005C454C\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$50F")
PATCHER_NAKED static void End_GetTitle() PAYLOAD_END_MARKER(0x62)

// Replaces 7 bytes at 0x005C45D7 (movzx ecx,byte [eax+0x00907AD8]).
// eax holds the list index. Indexes 0..9 use the stock id table, index 10..
// asks the payload. Resumes at 0x005C45DE.
PATCHER_CODE_SEG(".payload$510")
PATCHER_NAKED static void Trampoline_GetFolderId()
{
#if defined(_MSC_VER)
    __asm {
        cmp eax, 0x0A
        jge extra_id
        movzx ecx, byte ptr[eax + 0x00907AD8]
        push 0x005C45DE
        ret
    extra_id:
        push eax
        push edx
        push eax
        mov eax, ds:[0x00D8F008]    // cfg->pGetExtraId
        call eax
        movzx ecx, al
        pop edx
        pop eax
        push 0x005C45DE
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "cmp eax, 0x0A\n\t"
        "jge 1f\n\t"
        "movzx ecx, byte ptr [eax + 0x00907AD8]\n\t"
        "push 0x005C45DE\n\t"
        "ret\n\t"
        "1:\n\t"
        "push eax\n\t"
        "push edx\n\t"
        "push eax\n\t"
        "mov eax, ds:[0x00D8F008]\n\t"
        "call eax\n\t"
        "movzx ecx, al\n\t"
        "pop edx\n\t"
        "pop eax\n\t"
        "push 0x005C45DE\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$511")
PATCHER_NAKED static void End_GetFolderId() PAYLOAD_END_MARKER(0x63)

// Replaces 10 bytes at 0x005C44EE (cmp [ebp-0x10],0x0A / jge 0x005C4671).
// The loop bound becomes 10 + extraCount. Resumes in the loop body at
// 0x005C44F8, or leaves the loop through 0x005C4671.
PATCHER_CODE_SEG(".payload$512")
PATCHER_NAKED static void Trampoline_LoopBound()
{
#if defined(_MSC_VER)
    __asm {
        push ecx
        push edx
        mov eax, ds:[0x00D8F00C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        cmp dword ptr[ebp - 0x10], eax
        jl continue_loop
        push 0x005C4671             // stock loop exit
        ret
    continue_loop:
        push 0x005C44F8             // stock loop body (guard hook)
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "mov eax, ds:[0x00D8F00C]\n\t"
        "call eax\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "cmp dword ptr [ebp - 0x10], eax\n\t"
        "jl 1f\n\t"
        "push 0x005C4671\n\t"
        "ret\n\t"
        "1:\n\t"
        "push 0x005C44F8\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$513")
PATCHER_NAKED static void End_LoopBound() PAYLOAD_END_MARKER(0x64)

// Replaces 9 bytes at 0x005C44F8 (mov edx,[0x00A8045C] / mov al,[edx+8]).
// The stock per-item guard is "cmp index, profile[8] / jg skip" (inclusive),
// so the limit is total - 1. Resumes at 0x005C4507 with that limit in the
// stack slot the builder reads.
PATCHER_CODE_SEG(".payload$516")
PATCHER_NAKED static void Trampoline_MenuGuard()
{
#if defined(_MSC_VER)
    __asm {
        push ecx
        push edx
        mov eax, ds:[0x00D8F00C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        dec eax                     // last allowed index
        mov byte ptr[ebp - 0x289], al
        push 0x005C4507
        ret
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "push ecx\n\t"
        "push edx\n\t"
        "mov eax, ds:[0x00D8F00C]\n\t"
        "call eax\n\t"
        "pop edx\n\t"
        "pop ecx\n\t"
        "dec eax\n\t"
        "mov byte ptr [ebp - 0x289], al\n\t"
        "push 0x005C4507\n\t"
        "ret\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$517")
PATCHER_NAKED static void End_MenuGuard() PAYLOAD_END_MARKER(0x65)

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
PATCHER_CODE_SEG(".payload$514")
PATCHER_NAKED static void Trampoline_CreateWindowExA()
{
#if defined(_MSC_VER)
    __asm {
        pushad
        mov eax, ds:[0x00D8F010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds:[0x00D8F024]    // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
#else
    __asm__ volatile (
        ".intel_syntax noprefix\n\t"
        "pushad\n\t"
        "mov eax, ds:[0x00D8F010]\n\t"
        "call eax\n\t"
        "popad\n\t"
        "mov eax, ds:[0x00D8F024]\n\t"
        "jmp dword ptr [eax]\n\t"
        ".att_syntax prefix\n\t"
    );
#endif
}
PATCHER_CODE_SEG(".payload$515")
PATCHER_NAKED static void End_CreateWindowExA() PAYLOAD_END_MARKER(0x66)

#if defined(_MSC_VER)
#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()
#endif

extern const PayloadSpan kTrampolines_1_02[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { reinterpret_cast<const void*>(&Trampoline_MenuGuard), reinterpret_cast<const void*>(&End_MenuGuard) },
    { nullptr,                        nullptr                },  // no early GetCommandLineA hook
};

extern const VersionTargets kTargets_1_02 = {
    /* initMissionFn        */ 0x004D9700,
    /* profilePtrAddr       */ 0x00A8045C,
    /* missionStructA       */ 0x00A48328,
    /* missionStructB       */ 0x00A48218,
    /* profileCapacityAddr  */ 0,            // the menu guard hook covers this
    /* versionFmtStringVA   */ 0x008CD280,   // "%d.%02d" (loading/apology slide)
    /* versionFmtScanStart  */ 0x00686400,
    /* versionFmtScanEnd    */ 0x00686500,
    /* textVA               */ 0x00401000,
    /* textVSize            */ 0x0048A5F1,
    /* versionFmt           */ "%d.%02d-StartopiaPlus",
    /* hooks                */ {
        /* menuEntrySite    */ 0x005C42DF,
        /* menuEntryLen     */ 5,
        /* getTitleSite     */ 0x005C4547,
        /* getTitleLen      */ 5,
        /* getFolderIdSite  */ 0x005C45D7,
        /* getFolderIdLen   */ 7,
        /* loopBoundSite    */ 0x005C44EE,
        /* loopBoundLen     */ 10,
        /* menuGuardSite    */ 0x005C44F8,
        /* menuGuardLen     */ 9,
        /* missionStartSite */ 0x005B7245,
        /* cmdLineSite      */ 0,            // plugins load at CreateWindowExA
    },
    /* modSectionVA */ 0x00D8F000,
    /* stateVA      */ 0x00D91000,
};

const VersionPatch kVersion_1_02 = {
    /* name        */ "1.02",
    /* timestamp   */ 0x4129209B,
    /* sizeOfImage */ 0x0098F000,
    /* status      */ VersionStatus::Supported,
    /* note        */ nullptr,
    /* targets     */ &kTargets_1_02,
    /* trampolines */ kTrampolines_1_02,
    /* payloadSpans */ kPayloadSpans_1_02,
};
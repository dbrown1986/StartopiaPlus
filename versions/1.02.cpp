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
//   version label format   "v%d.%02d" at 0x008B5408 (pushed at 0x005B8A99)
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

// Replaces 5 bytes at 0x005C42DF (mov eax,[0x00A8045C]).
// Builds the extra mission list right after the campaign page is created,
// then replays the original load of the profile pointer and resumes.
#pragma code_seg(".payload$50C")
__declspec(naked) static void Trampoline_MenuEntry()
{
    __asm {
        pushad
        mov eax, ds: [0x00D8F000]    // cfg->pBuildExtraList
        call eax
        popad
        mov eax, ds : [0x00A8045C]   // profile pointer
        push 0x005C42E4
        ret
    }
}
#pragma code_seg(".payload$50D")
__declspec(naked) static void End_MenuEntry() { __asm { mov eax, 0x61 } }

// Replaces 5 bytes at 0x005C4547 (call 0x00532730, the stock title lookup).
// ecx already points at the stock title array. Index 0..9 uses the stock
// lookup, index 10.. uses the list built by the payload. Resumes at 0x005C454C.
#pragma code_seg(".payload$50E")
__declspec(naked) static void Trampoline_GetTitle()
{
    __asm {
        cmp dword ptr[ebp - 0x10], 0x0A
        jge extra_title
        mov eax, 0x00532730
        call eax
        push 0x005C454C
        ret
        extra_title :
        push ecx
            push edx
            mov eax, ds : [0x00D8F004]   // cfg->pGetExtraTitle
            push dword ptr[ebp - 0x10]
            call eax
            pop edx
            pop ecx
            push 0x005C454C
            ret
    }
}
#pragma code_seg(".payload$50F")
__declspec(naked) static void End_GetTitle() { __asm { mov eax, 0x62 } }

// Replaces 7 bytes at 0x005C45D7 (movzx ecx,byte [eax+0x00907AD8]).
// eax holds the list index. Indexes 0..9 use the stock id table, index 10..
// asks the payload. Resumes at 0x005C45DE.
#pragma code_seg(".payload$510")
__declspec(naked) static void Trampoline_GetFolderId()
{
    __asm {
        cmp eax, 0x0A
        jge extra_id
        movzx ecx, byte ptr[eax + 0x00907AD8]
        push 0x005C45DE
        ret
        extra_id :
        push eax
            push edx
            push eax
            mov eax, ds : [0x00D8F008]   // cfg->pGetExtraId
            call eax
            movzx ecx, al
            pop edx
            pop eax
            push 0x005C45DE
            ret
    }
}
#pragma code_seg(".payload$511")
__declspec(naked) static void End_GetFolderId() { __asm { mov eax, 0x63 } }

// Replaces 10 bytes at 0x005C44EE (cmp [ebp-0x10],0x0A / jge 0x005C4671).
// The loop bound becomes 10 + extraCount. Resumes in the loop body at
// 0x005C44F8, or leaves the loop through 0x005C4671.
#pragma code_seg(".payload$512")
__declspec(naked) static void Trampoline_LoopBound()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00D8F00C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        cmp dword ptr[ebp - 0x10], eax
        jl continue_loop
        push 0x005C4671             // stock loop exit
        ret
        continue_loop :
        push 0x005C44F8             // stock loop body (guard hook)
        ret
    }
}
#pragma code_seg(".payload$513")
__declspec(naked) static void End_LoopBound() { __asm { mov eax, 0x64 } }

// Replaces 9 bytes at 0x005C44F8 (mov edx,[0x00A8045C] / mov al,[edx+8]).
// The stock per-item guard is "cmp index, profile[8] / jg skip" (inclusive),
// so the limit is total - 1. Resumes at 0x005C4507 with that limit in the
// stack slot the builder reads.
#pragma code_seg(".payload$516")
__declspec(naked) static void Trampoline_MenuGuard()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00D8F00C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        dec eax                      // last allowed index
        mov byte ptr[ebp - 0x289], al
        push 0x005C4507
        ret
    }
}
#pragma code_seg(".payload$517")
__declspec(naked) static void End_MenuGuard() { __asm { mov eax, 0x65 } }

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
#pragma code_seg(".payload$514")
__declspec(naked) static void Trampoline_CreateWindowExA()
{
    __asm {
        pushad
        mov eax, ds: [0x00D8F010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds : [0x00D8F024]   // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
}
#pragma code_seg(".payload$515")
__declspec(naked) static void End_CreateWindowExA() { __asm { mov eax, 0x66 } }

// Replaces the 6-byte indirect call at 0x0080CA04 in the CRT startup
// (FF 15 78 C0 88 00 = call dword ptr [GetCommandLineA IAT]). This is the
// first GetCommandLineA call in the process, before WinMain reads its
// arguments. Loads the plugins first, then jumps through the same IAT slot so
// a plugin hook on GetCommandLineA still runs. Resumes at 0x0080CA0A.
#pragma code_seg(".payload$518")
__declspec(naked) static void Trampoline_GetCommandLineA()
{
    __asm {
        pushad
        mov eax, ds: [0x00D8F010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds: [0x0088C078]    // startopia.exe IAT slot: GetCommandLineA
        jmp eax
    }
}
#pragma code_seg(".payload$519")
__declspec(naked) static void End_GetCommandLineA() { __asm { mov eax, 0x67 } }

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

extern const PayloadSpan kTrampolines_1_02[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { reinterpret_cast<const void*>(&Trampoline_MenuGuard), reinterpret_cast<const void*>(&End_MenuGuard) },
    { reinterpret_cast<const void*>(&Trampoline_GetCommandLineA), reinterpret_cast<const void*>(&End_GetCommandLineA) },
};

extern const VersionTargets kTargets_1_02 = {
    /* initMissionFn        */ 0x004D9700,
    /* profilePtrAddr       */ 0x00A8045C,
    /* missionStructA       */ 0x00A48328,
    /* missionStructB       */ 0x00A48218,
    /* profileCapacityAddr  */ 0,            // the menu guard hook covers this
    /* versionFmtStringVA   */ 0x008B5408,   // "v%d.%02d"
    /* versionFmtScanStart  */ 0x005B8000,
    /* versionFmtScanEnd    */ 0x005BA000,
    /* textVA               */ 0x00401000,
    /* textVSize            */ 0x0048A5F1,
    /* versionFmt           */ "v%d.%02d-StartopiaPlus",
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
        /* cmdLineSite      */ 0x0080CA04,   // CRT startup: GetCommandLineA before WinMain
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

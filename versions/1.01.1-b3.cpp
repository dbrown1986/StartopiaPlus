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

// Replaces 6 bytes at 0x005EBE8D (mov ecx,[0x00C0457C]) in FUN_005EBE50.
// Builds the extra mission list once per menu build, then replays the original
// profile load and resumes at 0x005EBE93.
#pragma code_seg(".payload$30C")
__declspec(naked) static void Trampoline_MenuEntry()
{
    __asm {
        pushad
        mov eax, ds: [0x00C57000]    // cfg->pBuildExtraList
        call eax
        popad
        mov ecx, ds : [0x00C0457C]   // profile pointer
        push 0x005EBE93
        ret
    }
}
#pragma code_seg(".payload$30D")
__declspec(naked) static void End_MenuEntry() { __asm { mov eax, 0x31 } }

// Replaces 5 bytes at 0x005EBFB0 (call title lookup 0x006A0DB0) in loop 2.
// Index 0..9 uses the stock lookup, extra entries use the payload list.
#pragma code_seg(".payload$30E")
__declspec(naked) static void Trampoline_GetTitle()
{
    __asm {
        cmp ebx, 0x0A
        jge extra_title
        mov eax, 0x006A0DB0
        call eax
        push 0x005EBFB5
        ret
        extra_title :
        push ecx
            push edx
            push ebx
            mov eax, ds : [0x00C57004]   // cfg->pGetExtraTitle
            call eax
            pop ebx
            pop edx
            pop ecx
            push 0x005EBFB5
            ret
    }
}
#pragma code_seg(".payload$30F")
__declspec(naked) static void End_GetTitle() { __asm { mov eax, 0x32 } }

// Replaces 7 bytes at 0x005EC00F (movzx eax,[ebx+0x0080E6AC]) in loop 2.
#pragma code_seg(".payload$310")
__declspec(naked) static void Trampoline_GetFolderId()
{
    __asm {
        cmp ebx, 0x0A
        jge extra_id
        movzx eax, byte ptr[ebx + 0x0080E6AC]
        push 0x005EC016
        ret
        extra_id :
        push ecx
            push edx
            push ebx
            mov eax, ds : [0x00C57008]   // cfg->pGetExtraId
            call eax
            movzx eax, al                // original wrote a zero-extended byte to eax
            pop ebx
            pop edx
            pop ecx
            push 0x005EC016
            ret
    }
}
#pragma code_seg(".payload$311")
__declspec(naked) static void End_GetFolderId() { __asm { mov eax, 0x33 } }

// Replaces 9 bytes at 0x005EC05C (cmp ebx,0x0A / jl 0x005EBF80).
// The loop now ends at 10 + extraCount instead of 10.
#pragma code_seg(".payload$312")
__declspec(naked) static void Trampoline_LoopBound()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00C5700C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        cmp ebx, eax
        jl loop_again
        push 0x005EC065
        ret
        loop_again :
        push 0x005EBF80
            ret
    }
}
#pragma code_seg(".payload$313")
__declspec(naked) static void End_LoopBound() { __asm { mov eax, 0x34 } }

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
#pragma code_seg(".payload$314")
__declspec(naked) static void Trampoline_CreateWindowExA()
{
    __asm {
        pushad
        mov eax, ds: [0x00C57010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds : [0x00C57024]   // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
}
#pragma code_seg(".payload$315")
__declspec(naked) static void End_CreateWindowExA() { __asm { mov eax, 0x35 } }

// Replaces 9 bytes at 0x005EBF80 (mov eax,[profile] / movzx eax,[eax+8]) at the
// top of loop 2. eax becomes max(profile[8], 10 + extraCount), so the guard
// "cmp ebx,eax / ja skip" lets the extra indexes through, then resumes at
// 0x005EBF89 where that compare is executed.
#pragma code_seg(".payload$316")
__declspec(naked) static void Trampoline_MenuGuard()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00C0457C]
        movzx eax, byte ptr[eax + 8]
        cmp ebx, 0x0A
        jb guard_stock               // indexes 0..9 keep the stock limit
        mov eax, ds : [0x00C5700C]   // cfg->pGetTotalCount
        call eax
        dec eax                      // eax = last allowed index
        guard_stock :
        pop edx
        pop ecx
        push 0x005EBF89
        ret
    }
}
#pragma code_seg(".payload$317")
__declspec(naked) static void End_MenuGuard() { __asm { mov eax, 0x36 } }

// Replaces the 6-byte indirect call at 0x00749F4E in the CRT startup
// (FF 15 7C 12 78 00 = call dword ptr [GetCommandLineA IAT]). This helper
// caches the command line before main() runs, so plugins load before WinMain
// parses its arguments. The IAT slot is not overwritten: a plugin hook on
// GetCommandLineA still runs. Execution resumes at 0x00749F54.
#pragma code_seg(".payload$318")
__declspec(naked) static void Trampoline_GetCommandLineA()
{
    __asm {
        pushad
        mov eax, ds: [0x00C57010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds: [0x0078127C]    // startopia.exe IAT slot: GetCommandLineA
        jmp eax
    }
}
#pragma code_seg(".payload$319")
__declspec(naked) static void End_GetCommandLineA() { __asm { mov eax, 0x37 } }

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

extern const PayloadSpan kTrampolines_1_01_1_b3[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { reinterpret_cast<const void*>(&Trampoline_MenuGuard), reinterpret_cast<const void*>(&End_MenuGuard) },
    { reinterpret_cast<const void*>(&Trampoline_GetCommandLineA), reinterpret_cast<const void*>(&End_GetCommandLineA) },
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
        /* cmdLineSite      */ 0x00749F4E,   // CRT startup: GetCommandLineA before main/WinMain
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

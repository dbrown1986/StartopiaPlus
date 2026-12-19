// =============================================================================
// Startopia 1.01.1-b3 (debug build)
//   PE TimeDateStamp 0x625AC486  SizeOfImage 0x00866000
//
// Section map of this build:
//   .text   VA=0x00401000 VSize=0x00389F7C RawPtr=0x000400
//   .rdata  VA=0x0078B000 VSize=0x00086D86 RawPtr=0x38A400
//   .data   VA=0x00812000 VSize=0x0040A4A4 RawPtr=0x411200
//   .rsrc   VA=0x00C1D000
//   .reloc  VA=0x00C1F000
//
// Same game code as 1.01.1-b3, but every function moved because of the debug
// build flags. The campaign menu builder is FUN_005F06B0; the hook sites below
// were read from that function in the exe itself:
//   loop 1 0x005F0730..0x005F07C3 adds the 10 stock missions,
//   loop 2 0x005F07E0..0x005F08C4 adds the entries taken from the profile.
// Payload slot order in kTrampolines: MenuEntry, GetTitle, GetFolderId,
// LoopBound, CreateWindowExA, MenuGuard (.payload$80 .. .payload$8B).
// =============================================================================
#include "../PatcherTypes.h"

#pragma section(".payload$40C", read, execute)
#pragma section(".payload$40D", read, execute)
#pragma section(".payload$40E", read, execute)
#pragma section(".payload$40F", read, execute)
#pragma section(".payload$410", read, execute)
#pragma section(".payload$411", read, execute)
#pragma section(".payload$412", read, execute)
#pragma section(".payload$413", read, execute)
#pragma section(".payload$414", read, execute)
#pragma section(".payload$415", read, execute)
#pragma section(".payload$416", read, execute)
#pragma section(".payload$417", read, execute)
#pragma section(".payload$418", read, execute)
#pragma section(".payload$419", read, execute)

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)

// Replaces 6 bytes at 0x005F06ED (mov ecx,[0x00C11ADC]) in FUN_005F06B0.
#pragma code_seg(".payload$40C")
__declspec(naked) static void Trampoline_MenuEntry()
{
    __asm {
        pushad
        mov eax, ds: [0x00C66000]    // cfg->pBuildExtraList
        call eax
        popad
        mov ecx, ds : [0x00C11ADC]   // profile pointer
        push 0x005F06F3
        ret
    }
}
#pragma code_seg(".payload$40D")
__declspec(naked) static void End_MenuEntry() { __asm { mov eax, 0x41 } }

// Replaces 5 bytes at 0x005F0810 (call title lookup 0x006A63B0) in loop 2.
#pragma code_seg(".payload$40E")
__declspec(naked) static void Trampoline_GetTitle()
{
    __asm {
        cmp ebx, 0x0A
        jge extra_title
        mov eax, 0x006A63B0
        call eax
        push 0x005F0815
        ret
        extra_title :
        push ecx
            push edx
            push ebx
            mov eax, ds : [0x00C66004]   // cfg->pGetExtraTitle
            call eax
            pop ebx
            pop edx
            pop ecx
            push 0x005F0815
            ret
    }
}
#pragma code_seg(".payload$40F")
__declspec(naked) static void End_GetTitle() { __asm { mov eax, 0x42 } }

// Replaces 7 bytes at 0x005F086F (movzx eax,[ebx+0x0081B6C4]) in loop 2.
#pragma code_seg(".payload$410")
__declspec(naked) static void Trampoline_GetFolderId()
{
    __asm {
        cmp ebx, 0x0A
        jge extra_id
        movzx eax, byte ptr[ebx + 0x0081B6C4]
        push 0x005F0876
        ret
        extra_id :
        push ecx
            push edx
            push ebx
            mov eax, ds : [0x00C66008]   // cfg->pGetExtraId
            call eax
            movzx eax, al                // original wrote a zero-extended byte to eax
            pop ebx
            pop edx
            pop ecx
            push 0x005F0876
            ret
    }
}
#pragma code_seg(".payload$411")
__declspec(naked) static void End_GetFolderId() { __asm { mov eax, 0x43 } }

// Replaces 9 bytes at 0x005F08BC (cmp ebx,0x0A / jl 0x005F07E0).
#pragma code_seg(".payload$412")
__declspec(naked) static void Trampoline_LoopBound()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00C6600C]    // cfg->pGetTotalCount
        call eax
        pop edx
        pop ecx
        cmp ebx, eax
        jl loop_again
        push 0x005F08C5
        ret
        loop_again :
        push 0x005F07E0
            ret
    }
}
#pragma code_seg(".payload$413")
__declspec(naked) static void End_LoopBound() { __asm { mov eax, 0x44 } }

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
#pragma code_seg(".payload$414")
__declspec(naked) static void Trampoline_CreateWindowExA()
{
    __asm {
        pushad
        mov eax, ds: [0x00C66010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds : [0x00C66024]   // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
}
#pragma code_seg(".payload$415")
__declspec(naked) static void End_CreateWindowExA() { __asm { mov eax, 0x45 } }

// Replaces 9 bytes at 0x005F07E0 (mov eax,[profile] / movzx eax,[eax+8]).
// eax becomes max(profile[8], 10 + extraCount), then resumes at 0x005F07E9.
#pragma code_seg(".payload$416")
__declspec(naked) static void Trampoline_MenuGuard()
{
    __asm {
        push ecx
        push edx
        mov eax, ds: [0x00C11ADC]
        movzx eax, byte ptr[eax + 8]
        cmp ebx, 0x0A
        jb guard_stock               // indexes 0..9 keep the stock limit
        mov eax, ds : [0x00C6600C]   // cfg->pGetTotalCount
        call eax
        dec eax                      // eax = last allowed index
        guard_stock :
        pop edx
        pop ecx
        push 0x005F07E9
        ret
    }
}
#pragma code_seg(".payload$417")
__declspec(naked) static void End_MenuGuard() { __asm { mov eax, 0x46 } }

// Replaces the 6-byte indirect call at 0x007535F7 in the CRT startup
// (FF 15 BC B2 78 00 = call dword ptr [GetCommandLineA IAT]). This helper
// caches the command line before main() runs, so plugins load before WinMain
// parses its arguments. The IAT slot is not overwritten: a plugin hook on
// GetCommandLineA still runs. Execution resumes at 0x007535FD.
#pragma code_seg(".payload$418")
__declspec(naked) static void Trampoline_GetCommandLineA()
{
    __asm {
        pushad
        mov eax, ds: [0x00C66010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds: [0x0078B2BC]    // startopia.exe IAT slot: GetCommandLineA
        jmp eax
    }
}
#pragma code_seg(".payload$419")
__declspec(naked) static void End_GetCommandLineA() { __asm { mov eax, 0x47 } }

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

extern const PayloadSpan kTrampolines_1_01_1_b3_debug[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { reinterpret_cast<const void*>(&Trampoline_MenuGuard), reinterpret_cast<const void*>(&End_MenuGuard) },
    { reinterpret_cast<const void*>(&Trampoline_GetCommandLineA), reinterpret_cast<const void*>(&End_GetCommandLineA) },
};

extern const VersionTargets kTargets_1_01_1_b3_debug = {
    /* initMissionFn        */ 0x005EEE30,   // FUN_005EEE30(this, short id, int)
    /* profilePtrAddr       */ 0x00C11ADC,   // DAT_00C11ADC
    /* missionStructA       */ 0x00B8CB48,   // DAT_00B8CB48 (mission descriptor)
    /* missionStructB       */ 0x00B8CA28,   // DAT_00B8CA28 (copy target)
    /* profileCapacityAddr  */ 0x00C11AE4,   // profile[8]: profile mission count (FUN_005F06B0 guard)
    /* versionFmtStringVA   */ 0x007B7188,   // "v%d.%02d"
    /* versionFmtScanStart  */ 0x005BAF00,
    /* versionFmtScanEnd    */ 0x005BB000,
    /* textVA               */ 0x00401000,
    /* textVSize            */ 0x00389F7C,
    /* versionFmt           */ "v%d.%02d-StartopiaPlus",
    /* hooks                */ {
        /* menuEntrySite    */ 0x005F06ED,
        /* menuEntryLen     */ 6,
        /* getTitleSite     */ 0x005F0810,
        /* getTitleLen      */ 5,
        /* getFolderIdSite  */ 0x005F086F,
        /* getFolderIdLen   */ 7,
        /* loopBoundSite    */ 0x005F08BC,
        /* loopBoundLen     */ 9,
        /* menuGuardSite    */ 0x005F07E0,
        /* menuGuardLen     */ 9,
        /* missionStartSite */ 0x0067653A,
        /* cmdLineSite      */ 0x007535F7,   // CRT startup: GetCommandLineA before main/WinMain
    },
    /* modSectionVA */ 0x00C66000,
    /* stateVA      */ 0x00C68000,
};

const VersionPatch kVersion_1_01_1_b3_debug = {
    /* name        */ "1.01.1-b3_debug",
    /* timestamp   */ 0x625AC486,
    /* sizeOfImage */ 0x00866000,
    /* status      */ VersionStatus::Supported,
    /* note        */ nullptr,
    /* targets     */ &kTargets_1_01_1_b3_debug,
    /* trampolines */ kTrampolines_1_01_1_b3_debug,
    /* payloadSpans */ kPayloadSpans_1_01_1_b3_debug,
};

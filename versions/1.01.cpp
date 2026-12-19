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

// Replaces 7 bytes at 0x0059414D in the campaign menu builder.
// Rebuilds the mission list, then resumes at 0x00594154.
#pragma code_seg(".payload$20C")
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
#pragma code_seg(".payload$20D")
__declspec(naked) static void End_MenuEntry() { __asm { mov eax, 0x07 } }

// Replaces 5 bytes at 0x00594290. Entries 0..9 use the stock title lookup,
// extra entries use the list built by the payload.
#pragma code_seg(".payload$20E")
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
#pragma code_seg(".payload$20F")
__declspec(naked) static void End_GetTitle() { __asm { mov eax, 0x08 } }

// Replaces 6 bytes at 0x00594304.
#pragma code_seg(".payload$210")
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
#pragma code_seg(".payload$211")
__declspec(naked) static void End_GetFolderId() { __asm { mov eax, 0x09 } }

// Replaces 9 bytes at 0x00594338: loop bound becomes 10 + extraCount.
#pragma code_seg(".payload$212")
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
#pragma code_seg(".payload$213")
__declspec(naked) static void End_LoopBound() { __asm { mov eax, 0x0A } }

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
#pragma code_seg(".payload$214")
__declspec(naked) static void Trampoline_CreateWindowExA()
{
    __asm {
        pushad
        mov eax, ds: [0x00CCD010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds : [0x00CCD024]   // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
}
#pragma code_seg(".payload$215")
__declspec(naked) static void End_CreateWindowExA() { __asm { mov eax, 0x0B } }

// Replaces the 6-byte indirect call at 0x0071BC46 in the CRT startup
// (FF 15 0C C1 73 00 = call dword ptr [GetCommandLineA IAT]). This is the
// first GetCommandLineA call in the process, before WinMain reads the
// arguments. Loads the plugins first, so Display's GetCommandLineA hook can
// add "/rWxHx16" before the game parses it. Then jumps through the same IAT
// slot: if a plugin hooked it, the hook runs and calls the real function;
// otherwise the slot points at the real function. CALL + NOP layout means the
// return address is 0x0071BC4B (the NOP), so execution continues at 0x0071BC4C.
#pragma code_seg(".payload$216")
__declspec(naked) static void Trampoline_GetCommandLineA()
{
    __asm {
        pushad
        mov eax, ds: [0x00CCD010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds: [0x0073C10C]    // startopia.exe IAT slot: GetCommandLineA
        jmp eax
    }
}
#pragma code_seg(".payload$217")
__declspec(naked) static void End_GetCommandLineA() { __asm { mov eax, 0x0C } }

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

extern const PayloadSpan kTrampolines_1_01[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { reinterpret_cast<const void*>(&Trampoline_GetTitle), reinterpret_cast<const void*>(&End_GetTitle) },
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_LoopBound), reinterpret_cast<const void*>(&End_LoopBound) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { nullptr,                        nullptr                },  // no menu guard hook
    { reinterpret_cast<const void*>(&Trampoline_GetCommandLineA), reinterpret_cast<const void*>(&End_GetCommandLineA) },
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
        /* cmdLineSite      */ 0x0071BC46,   // CRT startup: GetCommandLineA before WinMain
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

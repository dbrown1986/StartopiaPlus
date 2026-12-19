// =============================================================================
// Startopia 1.00  (PE TimeDateStamp 0x3B1043EA, SizeOfImage 0x008C3A34)
//
// Read from a retail 1.00 startopia.exe:
//   .text   VA=0x00401000 VSize=0x0032F000 RawPtr=0x00001000 RawSize=0x0032F000
//   .rdata  VA=0x00730000 VSize=0x00035000 RawPtr=0x00330000 RawSize=0x00035000
//   .data   VA=0x00765000 VSize=0x00558000 RawPtr=0x00365000 RawSize=0x00049000
//   .rsrc   VA=0x00CBD000 VSize=0x00002000 RawPtr=0x003AE000 RawSize=0x00002000
//   stxt774 VA=0x00CBF000 (SafeDisc), stxt371 VA=0x00CC0000 (SafeDisc)
//
// 1.00 is a different binary from 1.01 (SafeDisc sections, other code layout),
// so it has its own addresses and its own trampolines.
//
// Cross-checked in the supplied 1.00 Ghidra dump (startopia.exe_1.00.c):
//   "Missions" string     VA 0x0077C978  (1.01 has it at 0x00788BB0)
//   mission id table      VA 0x007908A8  01 02 03 0B 0C 05 06 07 08 09
//   profile pointer       VA 0x009B11F0  (1.01: 0x009BE2C0)
//   campaign menu builder FUN_0058A140 .. 0x0058A336
//
// 1.00 works differently from 1.01. The builder creates two fixed lists and
// stores only titles in them; the mission id is looked up when the player
// picks an item (state machine 0x0057D070, case 0xB, table read at 0x0057D166).
// The patch therefore uses three points of its own:
//   1. 0x0058A155  call the shared list builder, then replay two instructions
//   2. 0x0058A330  after both stock loops: append one list node per extra
//                  mission, copying the title into a heap buffer
//   3. 0x0057D166  replace the 10-byte id table read for index >= extraFirst
//                  with the payload id lookup
// The builder has no per-index title lookup, so the GetTitle hook is unused.
// 1.00 also starts missions through a different call (FUN_004B98C0), so the
// 1.01-style mission start sync is unused as well.
//
// The stock version labels ("%d.%02d" at 0x0079DAE0, pushed at five places
// between 0x00639000 and 0x0063A000) are redirected like on every other build.
//
// Payload slot order in kTrampolines: MenuEntry, GetTitle, GetFolderId,
// LoopBound, CreateWindowExA, MenuGuard, GetCommandLine (.payload$10C .. .payload$115).
// =============================================================================
#include "../PatcherTypes.h"

#pragma section(".payload$10C", read, execute)
#pragma section(".payload$10D", read, execute)
#pragma section(".payload$10E", read, execute)
#pragma section(".payload$10F", read, execute)
#pragma section(".payload$110", read, execute)
#pragma section(".payload$111", read, execute)
#pragma section(".payload$112", read, execute)
#pragma section(".payload$113", read, execute)
#pragma section(".payload$114", read, execute)
#pragma section(".payload$115", read, execute)

#pragma optimize("gs", on)
#pragma auto_inline(off)
#pragma runtime_checks("", off)

// Replaces 7 bytes at 0x0058A155 (mov esi,eax / mov eax,[0x009B11F0]).
// Builds the extra mission list, then replays the original two instructions
// and resumes at 0x0058A15C.
#pragma code_seg(".payload$10C")
__declspec(naked) static void Trampoline_MenuEntry()
{
    __asm {
        pushad
        mov eax, ds: [0x00CC4000]    // cfg->pBuildExtraList
        call eax
        popad
        mov esi, eax                 // sub-panel created by FUN_0052EA50
        mov eax, ds : [0x009B11F0]   // profile pointer
        push 0x0058A15C
        ret
    }
}
#pragma code_seg(".payload$10D")
__declspec(naked) static void End_MenuEntry() { __asm { mov eax, 0x51 } }

// Replaces 6 bytes at 0x0057D166 (mov cl,[eax+0x007908A8]).
// eax is the id-table index. Indexes below extraFirstIndex use the stock
// table; extra entries ask the payload. Resumes at 0x0057D16C.
//
// pGetExtraId is __stdcall (it pops its own argument), so the trampoline must
// not pop the argument again. ecx is zero here (the stock code ran `xor ecx,ecx`
// at 0x0057D164 just before the hook), so `movzx ecx, al` after restoring the
// registers builds the mission id that 0x0057D16C stores into DAT_007FF4EC.
#pragma code_seg(".payload$10E")
__declspec(naked) static void Trampoline_GetFolderId()
{
    __asm {
        cmp eax, ds: [0x00CC6004]    // state->extraFirstIndex
        jge extra_id
        mov cl, byte ptr[eax + 0x007908A8]
        push 0x0057D16C
        ret
        extra_id :
        push edx
            push eax
            sub eax, ds : [0x00CC6004]
            add eax, 0x0A                // payload indexes extras from 10
            push eax
            mov eax, ds : [0x00CC4008]   // cfg->pGetExtraId (__stdcall, pops arg)
            call eax
            xor ecx, ecx
            mov cl, al
            pop eax
            pop edx
            push 0x0057D16C
            ret
    }
}
#pragma code_seg(".payload$10F")
__declspec(naked) static void End_GetFolderId() { __asm { mov eax, 0x52 } }

// Replaces 5 bytes at 0x0058A330 (pop edi / pop esi / pop ebx / mov esp,ebp).
// Appends one node per extra mission to the list at [panel+0x16F]. Node layout
// and list counters are copied from the stock insert loop (0x0058A2C3).
// Then replays the epilogue and returns to the caller.
#pragma code_seg(".payload$110")
__declspec(naked) static void Trampoline_AppendExtras()
{
    __asm {
        pushad
        mov edi, dword ptr[ebp - 0x0C]   // panel
        mov edx, dword ptr[edi + 0x16F]  // list object
        mov eax, dword ptr[edx + 0x82]   // total items in the list
        xor ecx, ecx
        mov cl, byte ptr[edi + 0x11E]    // stock campaign item count
        sub eax, ecx
        // MSVC's inline assembler rejects a store to a plain numeric absolute
        // address, so go through a register (ecx is free again after this).
        mov ecx, 0x00CC6000
        mov esi, dword ptr[ecx]          // state->extraCount
        mov dword ptr[ecx + 4], eax      // state->extraFirstIndex
        test esi, esi
        jle finish
        cmp esi, 85
        jle count_ok
        mov esi, 85
        count_ok :
        mov ebx, 0x00CC600C              // &state->entries[0]
        append_loop :
        // copy the 64-byte title into a heap buffer (the list owns its titles)
        mov ecx, 0x40
        mov eax, 0x006B5050
        call eax
        mov esi, eax
        mov edx, ebx
        inc edx
        mov ecx, 0x10
        copy_title :
        mov eax, dword ptr[edx]
            mov dword ptr[esi], eax
            add edx, 4
            add esi, 4
            dec ecx
            jne copy_title
            sub esi, 0x40                   // title pointer
        // allocate the 12-byte node
        mov ecx, 0x0C
        mov eax, 0x006B5050
        call eax
        mov edx, dword ptr[edi + 0x16F]
        mov ecx, dword ptr[edx + 0x7E]  // list head / sentinel
        mov dword ptr[eax], ecx         // node[0] = head
        mov ecx, dword ptr[ecx + 4]     // old tail
        test ecx, ecx                   // first item in an empty list?
        jne has_tail
        mov ecx, eax                    // stock code points an empty list at itself
        mov dword ptr[eax], ecx
        has_tail :
        mov dword ptr[eax + 4], ecx     // node[1] = old tail
        mov ecx, dword ptr[edx + 0x7E]
        mov dword ptr[ecx + 4], eax     // head->tail = node
        mov ecx, dword ptr[eax + 4]
        mov dword ptr[ecx], eax         // old tail->next = node
        mov dword ptr[eax + 8], esi     // node[2] = title
        inc dword ptr[edx + 0x82]
        inc word ptr[edx + 0x88]
        add ebx, 65                     // sizeof(ExtraMissionEntry)
        mov eax, 0x00CC6000              // &state->extraCount
        mov eax, dword ptr[eax]
        imul eax, eax, 65
        add eax, 0x00CC600C
        cmp ebx, eax
        jb append_loop
        finish :
        popad
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}
#pragma code_seg(".payload$111")
__declspec(naked) static void End_AppendExtras() { __asm { mov eax, 0x53 } }

// Replaces 6-byte indirect call: FF 15 <iatCreateWindowExA>
// Loads StartopiaPluginsLoader.dll right before CreateWindowExA opens the game
// window, then tail-jumps to the real CreateWindowExA via cfg->ppCreateWindowExA.
#pragma code_seg(".payload$112")
__declspec(naked) static void Trampoline_CreateWindowExA()
{
    __asm {
        pushad
        mov eax, ds: [0x00CC4010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds : [0x00CC4024]   // cfg->ppCreateWindowExA (startopia.exe IAT slot)
        jmp dword ptr[eax]
    }
}
#pragma code_seg(".payload$113")
__declspec(naked) static void End_CreateWindowExA() { __asm { mov eax, 0x54 } }

// Replaces the 6-byte indirect call at 0x0070FD06 in the CRT startup
// (FF 15 0C 01 73 00 = call dword ptr [GetCommandLineA IAT]). This is the
// first GetCommandLineA call in the process, before WinMain reads the
// arguments. Loads the plugins first, so Display's GetCommandLineA hook can
// add "/rWxHx16" before the game parses it. Then jumps through the same IAT
// slot: if a plugin hooked it, the hook runs and calls the real function;
// otherwise the slot points at the real function. CALL + NOP layout means the
// return address is 0x0070FD0B (the NOP), so execution continues at 0x0070FD0C.
#pragma code_seg(".payload$114")
__declspec(naked) static void Trampoline_GetCommandLineA()
{
    __asm {
        pushad
        mov eax, ds: [0x00CC4010]    // cfg->pEnsurePluginsLoaded
        call eax
        popad
        mov eax, ds: [0x0073010C]    // startopia.exe IAT slot: GetCommandLineA
        jmp eax
    }
}
#pragma code_seg(".payload$115")
__declspec(naked) static void End_GetCommandLineA() { __asm { mov eax, 0x55 } }

#pragma runtime_checks("", restore)
#pragma auto_inline(on)
#pragma optimize("", on)
#pragma code_seg()

extern const PayloadSpan kTrampolines_1_00[kTrampolineSlotCount] = {
    { reinterpret_cast<const void*>(&Trampoline_MenuEntry), reinterpret_cast<const void*>(&End_MenuEntry) },
    { nullptr,                        nullptr                },  // no per-index title lookup
    { reinterpret_cast<const void*>(&Trampoline_GetFolderId), reinterpret_cast<const void*>(&End_GetFolderId) },
    { reinterpret_cast<const void*>(&Trampoline_AppendExtras), reinterpret_cast<const void*>(&End_AppendExtras) },
    { reinterpret_cast<const void*>(&Trampoline_CreateWindowExA), reinterpret_cast<const void*>(&End_CreateWindowExA) },
    { nullptr,                        nullptr                },  // no separate menu guard
    { reinterpret_cast<const void*>(&Trampoline_GetCommandLineA), reinterpret_cast<const void*>(&End_GetCommandLineA) },
};

extern const VersionTargets kTargets_1_00 = {
    /* initMissionFn        */ 0,
    /* profilePtrAddr       */ 0x009B11F0,
    /* missionStructA       */ 0,
    /* missionStructB       */ 0,
    /* profileCapacityAddr  */ 0,            // 1.00 has no mission count byte
    /* versionFmtStringVA   */ 0x0079DAE0,   // "%d.%02d"
    /* versionFmtScanStart  */ 0x00639000,
    /* versionFmtScanEnd    */ 0x0063A000,
    /* textVA               */ 0x00401000,
    /* textVSize            */ 0x0032F000,
    /* versionFmt           */ nullptr,   // shared "%d.%02d-StartopiaPlus"
    /* hooks                */ {
        /* menuEntrySite    */ 0x0058A155,
        /* menuEntryLen     */ 7,
        /* getTitleSite     */ 0,
        /* getTitleLen      */ 0,
        /* getFolderIdSite  */ 0x0057D166,
        /* getFolderIdLen   */ 6,
        /* loopBoundSite    */ 0x0058A330,   // append trampoline
        /* loopBoundLen     */ 5,
        /* menuGuardSite    */ 0,
        /* menuGuardLen     */ 0,
        /* missionStartSite */ 0,            // 1.00 starts missions differently
        /* cmdLineSite      */ 0x0070FD06,   // CRT startup: GetCommandLineA before WinMain
    },
    /* modSectionVA */ 0x00CC4000,
    /* stateVA      */ 0x00CC6000,
};

const VersionPatch kVersion_1_00 = {
    /* name        */ "1.00",
    /* timestamp   */ 0x3B1043EA,
    /* sizeOfImage */ 0x008C3A34,
    /* status      */ VersionStatus::Supported,
    /* note        */ nullptr,
    /* targets     */ &kTargets_1_00,
    /* trampolines */ kTrampolines_1_00,
    /* payloadSpans */ kPayloadSpans_1_00,
};

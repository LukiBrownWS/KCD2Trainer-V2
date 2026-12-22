/* Transparent detour for CharacterManager::Update (vtable slot, see kcd2_layout.hpp). Saves the
   argument registers and xmm0-3, calls kt_v2_on_main_tick() on the game's main thread, restores
   everything and tail-jumps to the original function, so the original sees exactly the arguments
   it was called with whatever its real signature is.

   Ported verbatim (symbols renamed kt_v2_* to avoid any clash with KCD2Trainer-SP, a separate
   binary/process but the same porting lineage) from KCD2Trainer-SP's src/engine/tick_trampoline.S. */
    .intel_syntax noprefix
    .text
    .globl kt_v2_tick_trampoline
    .def kt_v2_tick_trampoline; .scl 2; .type 32; .endef
    .seh_proc kt_v2_tick_trampoline
kt_v2_tick_trampoline:
    push rcx
    .seh_pushreg rcx
    push rdx
    .seh_pushreg rdx
    push r8
    .seh_pushreg r8
    push r9
    .seh_pushreg r9
    sub rsp, 0x68
    .seh_stackalloc 0x68
    .seh_endprologue
    movdqu [rsp+0x20], xmm0
    movdqu [rsp+0x30], xmm1
    movdqu [rsp+0x40], xmm2
    movdqu [rsp+0x50], xmm3
    call kt_v2_on_main_tick
    movdqu xmm0, [rsp+0x20]
    movdqu xmm1, [rsp+0x30]
    movdqu xmm2, [rsp+0x40]
    movdqu xmm3, [rsp+0x50]
    add rsp, 0x68
    pop r9
    pop r8
    pop rdx
    pop rcx
    jmp qword ptr [rip + kt_v2_original_update]
    .seh_endproc

    .data
    .globl kt_v2_original_update
    .balign 8
kt_v2_original_update:
    .quad 0

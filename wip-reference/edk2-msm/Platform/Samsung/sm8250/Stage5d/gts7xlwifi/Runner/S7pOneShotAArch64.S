/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pOneShotOffsets.h"
.text
.balign 16

// Private access trampoline. All addresses/values originate in the fixed C
// policy. A precise local fault returns FALSE without retrying the instruction.
.global S7pIrqAccess
.type S7pIrqAccess, %function
S7pIrqAccess:
  adrp x12, S7pIrqAccessState
  add x12, x12, :lo12:S7pIrqAccessState
  str x0, [x12]
  str x1, [x12, #8]
  mov x14, x1
  mov x15, x2
  adr x10, .Laccess_fault
  str x10, [x12, #24]
  cmp x0, #16
  b.lo .Laccess_low
  cmp x0, #29
  b.hi .Laccess_other
  adr x10, .Lreads
  sub x9, x0, #16
  ldrsw x9, [x10, x9, lsl #2]
  add x11, x10, x9
  b .Laccess_go
.Laccess_low:
  cmp x0, #1
  b.eq .Lselect_brk
  cmp x0, #2
  b.eq .Lselect_unmapped
  b .Laccess_bad
.Lselect_brk: adr x11, .Lbrk; b .Laccess_go
.Lselect_unmapped: adr x11, .Lunmapped; b .Laccess_go
.Laccess_other:
  cmp x0, #40
  b.eq .Lselect_l32
  cmp x0, #41
  b.eq .Lselect_l64
  cmp x0, #42
  b.eq .Lselect_l8
  cmp x0, #64
  b.eq .Lselect_ctl
  cmp x0, #65
  b.eq .Lselect_cval
  cmp x0, #66
  b.eq .Lselect_group
  cmp x0, #67
  b.eq .Lselect_s32
  cmp x0, #80
  b.eq .Lselect_iar
  cmp x0, #81
  b.eq .Lselect_eoi
  b .Laccess_bad
.Lselect_l32: adr x11, .Ll32; b .Laccess_go
.Lselect_l64: adr x11, .Ll64; b .Laccess_go
.Lselect_l8:  adr x11, .Ll8;  b .Laccess_go
.Lselect_ctl: adr x11, .Lwctl; b .Laccess_value
.Lselect_cval:adr x11, .Lwcval;b .Laccess_value
.Lselect_group:adr x11, .Lwgroup;b .Laccess_value
.Lselect_s32: adr x11, .Ls32; b .Laccess_value
.Lselect_iar: adr x11, .Liar; b .Laccess_go
.Lselect_eoi: adr x11, .Leoi
.Laccess_value:
  ldr x16, [x15]
.Laccess_go:
  str x11, [x12, #16]
  mov x9, #1
  str x9, [x12, #32]
  dmb sy
  isb
  br x11
.Lbrk: brk #0x7355; b .Laccess_bad
.Lunmapped: ldr w16, [x14]; b .Laccess_read_done
.Ll32: ldr w16, [x14]; b .Laccess_read_done
.Ll64: ldr x16, [x14]; b .Laccess_read_done
.Ll8:  ldrb w16, [x14]; b .Laccess_read_done
.Lel: mrs x16, CurrentEL; lsr x16, x16, #2; b .Laccess_read_done
.Lmpidr: mrs x16, mpidr_el1; b .Laccess_read_done
.Ldaif: mrs x16, daif; b .Laccess_read_done
.Lvbar: mrs x16, vbar_el1; b .Laccess_read_done
.Lfreq: mrs x16, cntfrq_el0; b .Laccess_read_done
.Lcount: mrs x16, cntvct_el0; b .Laccess_read_done
.Lctl: mrs x16, cntv_ctl_el0; b .Laccess_read_done
.Lcval: mrs x16, cntv_cval_el0; b .Laccess_read_done
.Lsre: mrs x16, icc_sre_el1; b .Laccess_read_done
.Lctlr: mrs x16, icc_ctlr_el1; b .Laccess_read_done
.Lpmr: mrs x16, icc_pmr_el1; b .Laccess_read_done
.Lbpr: mrs x16, icc_bpr1_el1; b .Laccess_read_done
.Lgroup: mrs x16, icc_igrpen1_el1; b .Laccess_read_done
.Lrpr: mrs x16, icc_rpr_el1; b .Laccess_read_done
.Lwctl: msr cntv_ctl_el0, x16; isb; b .Laccess_done
.Lwcval: msr cntv_cval_el0, x16; isb; b .Laccess_done
.Lwgroup: msr icc_igrpen1_el1, x16; isb; b .Laccess_done
.Ls32: str w16, [x14]; dsb sy; b .Laccess_done
.Liar: mrs x16, icc_iar1_el1; dsb sy; b .Laccess_read_done
.Leoi: msr icc_eoir1_el1, x16; isb; b .Laccess_done
.Laccess_read_done:
  str x16, [x15]
.Laccess_done:
  str xzr, [x12, #32]
  mov x0, #1
  ret
.Laccess_bad:
  str xzr, [x12, #32]
.Laccess_fault:
  mov x0, #0
  ret
.size S7pIrqAccess, .-S7pIrqAccess
.balign 4
.Lreads:
  .word .Lel-.Lreads, .Lmpidr-.Lreads, .Ldaif-.Lreads, .Lvbar-.Lreads
  .word .Lfreq-.Lreads, .Lcount-.Lreads, .Lctl-.Lreads, .Lcval-.Lreads
  .word .Lsre-.Lreads, .Lctlr-.Lreads, .Lpmr-.Lreads, .Lbpr-.Lreads
  .word .Lgroup-.Lreads, .Lrpr-.Lreads

.balign 16
.global S7pIrqWindow
.type S7pIrqWindow, %function
S7pIrqWindow:
  stp x19, x20, [sp, #-96]!
  stp x21, x22, [sp, #16]
  stp x23, x24, [sp, #32]
  stp x25, x26, [sp, #48]
  stp x27, x28, [sp, #64]
  stp x29, x30, [sp, #80]
  mov x19, x0
  adrp x9, S7pIrqEvidence
  ldr x20, [x9, :lo12:S7pIrqEvidence]
  str xzr, [x20, #IRQ_E_ReturnSafe]
  mrs x9, CurrentEL
  cmp x9, #4
  b.ne .Lwindow_reject
  mrs x9, SPSel
  cmp x9, #1
  b.ne .Lwindow_reject
  mrs x9, mpidr_el1
  ldr x10, =0xFF00FFFFFF
  tst x9, x10
  b.ne .Lwindow_reject
  mov x9, sp
  tst x9, #15
  b.ne .Lwindow_reject
  mrs x9, sctlr_el1
  tbz x9, #0, .Lwindow_reject
  mrs x21, daif
  cmp x21, #0x3C0
  b.ne .Lwindow_reject
  mrs x22, vbar_el1
  cbz x22, .Lwindow_reject
  tst x22, #0x7FF
  b.ne .Lwindow_reject
  adr x23, S7pIrqVectors
  tst x23, #0x7FF
  b.ne .Lwindow_reject
  cbnz x19, .Lcheck_original
  str x21, [x20, #IRQ_E_OriginalDaif]
  str x22, [x20, #IRQ_E_OriginalVbar]
  b .Lwindow_install
.Lcheck_original:
  ldr x9, [x20, #IRQ_E_OriginalDaif]
  cmp x21, x9
  b.ne .Lwindow_reject
  ldr x9, [x20, #IRQ_E_OriginalVbar]
  cmp x22, x9
  b.eq .Lwindow_install
  cmp x19, #2
  b.ne .Lwindow_reject
  cmp x22, x23
  b.ne .Lwindow_reject
.Lwindow_install:
  str x23, [x20, #IRQ_E_PrivateVbar]
  dsb sy
  msr vbar_el1, x23
  isb
  mrs x9, vbar_el1
  cmp x9, x23
  b.ne .Lterminal
  mov x0, x19
  bl S7pIrqBody
  mov x19, x0
  msr daifset, #15
  isb
  adrp x9, S7pIrqKeepVector
  ldr x9, [x9, :lo12:S7pIrqKeepVector]
  str x9, [x20, #IRQ_E_VectorState]
  cbnz x9, .Lwindow_kept
  ldr x22, [x20, #IRQ_E_OriginalVbar]
  msr vbar_el1, x22
  isb
  b .Lwindow_verify
.Lwindow_kept:
  mov x22, x23
.Lwindow_verify:
  mrs x9, vbar_el1
  str x9, [x20, #IRQ_E_FinalVbar]
  cmp x9, x22
  b.ne .Lterminal
  ldr x21, [x20, #IRQ_E_OriginalDaif]
  msr daif, x21
  isb
  mrs x9, daif
  str x9, [x20, #IRQ_E_FinalDaif]
  cmp x9, #0x3C0
  b.ne .Lterminal
  mov x9, #1
  str x9, [x20, #IRQ_E_ReturnSafe]
  mov x0, x19
  b .Lwindow_return
.Lwindow_reject:
  mov x0, #3
  str x0, [x20, #IRQ_E_Outcome]
  mov x9, #1
  str x9, [x20, #IRQ_E_FirstFailure]
.Lwindow_return:
  ldp x21, x22, [sp, #16]
  ldp x23, x24, [sp, #32]
  ldp x25, x26, [sp, #48]
  ldp x27, x28, [sp, #64]
  ldp x29, x30, [sp, #80]
  ldp x19, x20, [sp], #96
  ret
.size S7pIrqWindow, .-S7pIrqWindow

// The entire interruptible closure: integer-only, bounded, no BL/callback/BS.
.balign 16
.global S7pIrqWait
.type S7pIrqWait, %function
S7pIrqWait:
  stp x19, x20, [sp, #-64]!
  stp x21, x22, [sp, #16]
  stp x23, x24, [sp, #32]
  stp x25, x30, [sp, #48]
  adrp x9, S7pIrqEvidence
  ldr x19, [x9, :lo12:S7pIrqEvidence]
  ldr x20, [x19, #IRQ_E_StartTick]
  ldr x21, [x19, #IRQ_E_Deadline]
  sub x21, x21, x20
  isb
  mrs x22, cntvct_el0
  str x22, [x19, #IRQ_E_UnmaskTick]
  mov x23, #0
  mov x24, #0
  mov x25, #0
  sub x9, x22, x20
  tbnz x9, #63, .Lwait_counter
  cmp x9, x21
  b.hs .Lwait_timeout
  ldr x10, [x19, #IRQ_E_Compare]
  sub x10, x10, x22
  cbz x10, .Lwait_late
  tbnz x10, #63, .Lwait_late
  b S7pIrqWaitStart
.Lwait_late:
  mov x25, #16
  b .Lwait_finish
.global S7pIrqWaitStart
S7pIrqWaitStart:
  msr daifclr, #2
  isb
.Lwait_loop:
  add x9, x19, #IRQ_E_IrqReturned
  ldar x9, [x9]
  cbnz x9, .Lwait_finish
  isb
  mrs x10, cntvct_el0
  add x24, x24, #1
  sub x11, x10, x20
  tbnz x11, #63, .Lwait_counter
  cmp x10, x22
  cinc x23, x23, eq
  csel x23, x23, xzr, eq
  mov x22, x10
  cmp x23, #16, lsl #12
  b.hs .Lwait_counter
  cmp x11, x21
  b.hs .Lwait_timeout
  mov x9, #0x1000000
  cmp x24, x9
  b.hs .Lwait_bound
  b .Lwait_loop
.Lwait_counter: mov x25, #8; b .Lwait_finish
.Lwait_timeout: mov x25, #9; b .Lwait_finish
.Lwait_bound: mov x25, #14
.Lwait_finish:
  msr daifset, #2
  isb
  // Resolve an IRQ delivered immediately before masking; it already set I.
  add x9, x19, #IRQ_E_IrqReturned
  ldar x9, [x9]
  cmp x9, #0
  csel x25, xzr, x25, ne
.global S7pIrqWaitEnd
S7pIrqWaitEnd:
  isb
  mrs x9, cntvct_el0
  str x9, [x19, #IRQ_E_ReturnTick]
  str x24, [x19, #IRQ_E_WaitReads]
  str x23, [x19, #IRQ_E_StagnantReads]
  mov x0, x25
  ldp x21, x22, [sp, #16]
  ldp x23, x24, [sp, #32]
  ldp x25, x30, [sp, #48]
  ldp x19, x20, [sp], #64
  ret
.size S7pIrqWait, .-S7pIrqWait

.macro SAVE_FRAME
  sub sp, sp, #272
  stp x0, x1, [sp]
  stp x2, x3, [sp, #16]
  stp x4, x5, [sp, #32]
  stp x6, x7, [sp, #48]
  stp x8, x9, [sp, #64]
  stp x10, x11, [sp, #80]
  stp x12, x13, [sp, #96]
  stp x14, x15, [sp, #112]
  stp x16, x17, [sp, #128]
  stp x18, x19, [sp, #144]
  stp x20, x21, [sp, #160]
  stp x22, x23, [sp, #176]
  stp x24, x25, [sp, #192]
  stp x26, x27, [sp, #208]
  stp x28, x29, [sp, #224]
  str x30, [sp, #240]
  mrs x0, elr_el1
  mrs x1, spsr_el1
  str x0, [sp, #248]
  str x1, [sp, #256]
.endm
.macro RESTORE_FRAME
  ldr x0, [sp, #248]
  ldr x1, [sp, #256]
  msr elr_el1, x0
  msr spsr_el1, x1
  ldp x2, x3, [sp, #16]
  ldp x4, x5, [sp, #32]
  ldp x6, x7, [sp, #48]
  ldp x8, x9, [sp, #64]
  ldp x10, x11, [sp, #80]
  ldp x12, x13, [sp, #96]
  ldp x14, x15, [sp, #112]
  ldp x16, x17, [sp, #128]
  ldp x18, x19, [sp, #144]
  ldp x20, x21, [sp, #160]
  ldp x22, x23, [sp, #176]
  ldp x24, x25, [sp, #192]
  ldp x26, x27, [sp, #208]
  ldp x28, x29, [sp, #224]
  ldr x30, [sp, #240]
  ldp x0, x1, [sp]
  add sp, sp, #272
  eret
.endm

.balign 2048
.global S7pIrqVectors
.type S7pIrqVectors, %object
S7pIrqVectors:
.set slot,0
.rept 16
  .if slot == 4
    b .Lsync
  .elseif slot == 5
    b .Lirq
  .else
    b .Lunexpected
  .endif
  .space 124
  .set slot,slot+1
.endr
.size S7pIrqVectors, .-S7pIrqVectors
.Lsync:
  SAVE_FRAME
  mov x0, sp
  bl S7pIrqSync
  cbz x0, .Lterminal
  RESTORE_FRAME
.Lirq:
  SAVE_FRAME
  mov x0, sp
  bl S7pIrqInterrupt
  adrp x9, S7pIrqEvidence
  ldr x9, [x9, :lo12:S7pIrqEvidence]
  ldr x9, [x9, #IRQ_E_Fatal]
  cbnz x9, .Lterminal
  RESTORE_FRAME
.Lunexpected:
  SAVE_FRAME
  mov x0, sp
  mov x1, #16
  bl S7pIrqFatal
.Lterminal:
  msr daifset, #15
  isb
  adrp x9, S7pIrqEvidence
  ldr x9, [x9, :lo12:S7pIrqEvidence]
  str xzr, [x9, #IRQ_E_ReturnSafe]
  ldr x10, [x9, #IRQ_E_Fatal]
  cbnz x10, .Lfatal_recorded
  mov x10, #1
  str x10, [x9, #IRQ_E_Fatal]
.Lfatal_recorded:
  dsb sy
.Lhalt:
  wfe
  b .Lhalt

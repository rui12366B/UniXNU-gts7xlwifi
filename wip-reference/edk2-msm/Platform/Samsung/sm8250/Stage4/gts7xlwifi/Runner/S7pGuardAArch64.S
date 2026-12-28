/* Short-lived same-EL exception window. SPDX-License-Identifier: BSD-2-Clause-Patent */
.text
.balign 16
.global S7pGuardExecute
.type S7pGuardExecute, %function
S7pGuardExecute:
  stp x19, x20, [sp, #-96]!
  stp x21, x22, [sp, #16]
  stp x23, x24, [sp, #32]
  stp x25, x26, [sp, #48]
  stp x27, x28, [sp, #64]
  stp x29, x30, [sp, #80]
  mov x19, x0                       // Private descriptor, validated before entry.
  mov x20, x1                       // Caller-owned result.
  mrs x21, CurrentEL
  cmp x21, #4
  b.eq .Lcheck_sp
  cmp x21, #8
  b.ne .Lrejected
.Lcheck_sp:
  lsr x10, x21, #2
  str x10, [x20, #48]             // Preserve EL even if no probe window is entered.
  mrs x9, SPSel
  cmp x9, #1
  b.ne .Lrejected                    // No SP0 support; never touch SP_EL0.
  mrs x9, mpidr_el1
  ldr x10, =0x000000ff00ffffff
  tst x9, x10
  b.ne .Lrejected
  mov x27, sp
  tst x27, #15
  b.ne .Lrejected
  cmp x21, #4
  b.eq .Lsctlr1
  mrs x9, sctlr_el2
  b .Lcheck_mmu
.Lsctlr1:
  mrs x9, sctlr_el1
.Lcheck_mmu:
  tbz x9, #0, .Lrejected             // Existing reviewed page tables required.
  ldr x28, [x19]                    // Kind.
  ldr x8, [x19, #16]               // Fixed policy-selected load address.
  adr x25, .Lrecovered
  cmp x28, #1
  b.eq .Lselect_brk
  cmp x28, #2
  b.eq .Lselect_load32
  cmp x28, #3
  b.eq .Lselect_load64
  cmp x28, #4
  b.ne .Lrejected
  ldr x9, [x19, #8]
  cmp x9, #64
  b.hs .Lselect_icc
  cmp x9, #16
  b.lo .Lrejected
  cmp x9, #30
  b.hi .Lrejected
  // Only current-EL variants; never attempt HCR/CNTHCTL/CNTVOFF at EL1.
  cmp x9, #24
  b.lo .Lselect_mrs
  cmp x9, #26
  b.hi .Lselect_mrs
  cmp x21, #8
  b.ne .Lrejected
.Lselect_mrs:
  adr x10, .Lmrs_offsets
  sub x9, x9, #16
  ldrsw x11, [x10, x9, lsl #2]
  add x24, x10, x11
  // The three level-specific reads use separate fixed sites.
  cmp x21, #8
  b.ne .Lprepare
  ldr x9, [x19, #8]
  cmp x9, #28
  b.eq .Lselect_sctlr2
  cmp x9, #29
  b.eq .Lselect_tcr2
  cmp x9, #30
  b.eq .Lselect_ttbr2
  b .Lprepare
.Lselect_icc:
  cmp x9, #68
  b.hi .Lrejected
  cmp x21, #4
  b.ne .Lrejected                    // ICC_EL1 semantics only; no EL2 alias assumption.
  adr x10, .Licc_offsets
  sub x9, x9, #64
  ldrsw x11, [x10, x9, lsl #2]
  add x24, x10, x11
  b .Lprepare
.Lselect_sctlr2: adr x24, .Lmrs_sctlr2; b .Lprepare
.Lselect_tcr2:   adr x24, .Lmrs_tcr2;   b .Lprepare
.Lselect_ttbr2:  adr x24, .Lmrs_ttbr2;  b .Lprepare
.Lselect_brk:    adr x24, .Lbrk;       b .Lprepare
.Lselect_load32: adr x24, .Lload32;    b .Lprepare
.Lselect_load64: adr x24, .Lload64
.Lprepare:
  adr x9, S7pGuardVectors
  tst x9, #0x7ff
  b.ne .Lrejected                    // LoadImage must preserve 2KiB alignment.
  mrs x22, daif
  cmp x21, #4
  b.eq .Lsave_vbar1
  mrs x23, vbar_el2
  b .Lvbar_saved
.Lsave_vbar1:
  mrs x23, vbar_el1
.Lvbar_saved:
  cbz x23, .Lrejected
  tst x23, #0x7ff
  b.ne .Lrejected
  lsr x10, x21, #2
  str x10, [x20, #48]
  str x23, [x20, #56]
  str x22, [x20, #72]
  str x24, [x20, #120]
  str x25, [x20, #128]
  // No calls or memory accesses between installed VBAR and the probe site.
  msr daifset, #15
  isb
  mov x26, #0x7350                   // Armed cookie, cleared on either exit.
  cmp x21, #4
  b.eq .Linstall1
  msr vbar_el2, x9
  b .Linstalled
.Linstall1:
  msr vbar_el1, x9
.Linstalled:
  isb
  br x24
.Lbrk:
  brk #0x7350
  b .Lfatal                         // A BRK that unexpectedly returns is fatal.
.Lload32:
  ldr w0, [x8]
  b .Lcompleted
.Lload64:
  ldr x0, [x8]
  b .Lcompleted
.Lmrs_el:       mrs x0, CurrentEL; lsr x0, x0, #2; b .Lcompleted
.Lsnapshot_daif:mov x0, x22;            b .Lcompleted
.Lsnapshot_vbar:mov x0, x23;            b .Lcompleted
.Lmrs_mpidr:    mrs x0, mpidr_el1;      b .Lcompleted
.Lmrs_pfr0:     mrs x0, id_aa64pfr0_el1; b .Lcompleted
.Lmrs_mmfr0:    mrs x0, id_aa64mmfr0_el1;b .Lcompleted
.Lmrs_ctr:      mrs x0, ctr_el0;        b .Lcompleted
.Lmrs_cntfrq:   mrs x0, cntfrq_el0;     b .Lcompleted
.Lmrs_hcr:      mrs x0, hcr_el2;        b .Lcompleted
.Lmrs_cnthctl:  mrs x0, cnthctl_el2;    b .Lcompleted
.Lmrs_cntvoff:  mrs x0, cntvoff_el2;    b .Lcompleted
.Lmrs_midr:     mrs x0, midr_el1;       b .Lcompleted
.Lmrs_sctlr1:   mrs x0, sctlr_el1;      b .Lcompleted
.Lmrs_tcr1:     mrs x0, tcr_el1;        b .Lcompleted
.Lmrs_ttbr1:    mrs x0, ttbr0_el1;      b .Lcompleted
.Lmrs_sctlr2:   mrs x0, sctlr_el2;      b .Lcompleted
.Lmrs_tcr2:     mrs x0, tcr_el2;        b .Lcompleted
.Lmrs_ttbr2:    mrs x0, ttbr0_el2;      b .Lcompleted
.Licc_sre:      mrs x0, icc_sre_el1;    b .Lcompleted
.Licc_ctlr:     mrs x0, icc_ctlr_el1;   b .Lcompleted
.Licc_pmr:      mrs x0, icc_pmr_el1;    b .Lcompleted
.Licc_bpr1:     mrs x0, icc_bpr1_el1;   b .Lcompleted
.Licc_igrpen1:  mrs x0, icc_igrpen1_el1;b .Lcompleted
.Lcompleted:
  mov x26, #0
  str x0, [x20, #40]
  str xzr, [x20, #32]
  b .Lrestore
.Lrecovered:
  mov x26, #0
  mov x9, #1
  str x9, [x20, #32]
  str xzr, [x20, #40]                // Faulted reads have no usable value.
.Lrestore:
  cmp x21, #4
  b.eq .Lrestore1
  msr vbar_el2, x23
  isb
  mrs x9, vbar_el2
  b .Lverify_restored
.Lrestore1:
  msr vbar_el1, x23
  isb
  mrs x9, vbar_el1
.Lverify_restored:
  cmp x9, x23
  b.ne .Lfatal
  str x9, [x20, #64]
  msr daif, x22
  isb
  mrs x9, daif
  str x9, [x20, #80]
  cmp x9, x22
  b.ne .Lfatal
  ldr x0, [x20, #32]
  b .Lreturn
.Lrejected:
  mov x0, #2
  str x0, [x20, #32]
.Lreturn:
  ldp x21, x22, [sp, #16]
  ldp x23, x24, [sp, #32]
  ldp x25, x26, [sp, #48]
  ldp x27, x28, [sp, #64]
  ldp x29, x30, [sp, #80]
  ldp x19, x20, [sp], #96
  ret
.size S7pGuardExecute, . - S7pGuardExecute

.balign 4
.Lmrs_offsets:
  .word .Lmrs_el - .Lmrs_offsets, .Lsnapshot_daif - .Lmrs_offsets
  .word .Lsnapshot_vbar - .Lmrs_offsets, .Lmrs_mpidr - .Lmrs_offsets
  .word .Lmrs_pfr0 - .Lmrs_offsets, .Lmrs_mmfr0 - .Lmrs_offsets
  .word .Lmrs_ctr - .Lmrs_offsets, .Lmrs_cntfrq - .Lmrs_offsets
  .word .Lmrs_hcr - .Lmrs_offsets, .Lmrs_cnthctl - .Lmrs_offsets
  .word .Lmrs_cntvoff - .Lmrs_offsets, .Lmrs_midr - .Lmrs_offsets
  .word .Lmrs_sctlr1 - .Lmrs_offsets, .Lmrs_tcr1 - .Lmrs_offsets
  .word .Lmrs_ttbr1 - .Lmrs_offsets

.balign 4
.Licc_offsets:
  .word .Licc_sre - .Licc_offsets, .Licc_ctlr - .Licc_offsets
  .word .Licc_pmr - .Licc_offsets, .Licc_bpr1 - .Licc_offsets
  .word .Licc_igrpen1 - .Licc_offsets

// Only current-EL SPx synchronous entry is recoverable. All 15 others halt.
.balign 2048
.global S7pGuardVectors
.type S7pGuardVectors, %object
S7pGuardVectors:
.rept 4
  b .Lfatal
  .space 124
.endr
  b .Lsync
  .space 124
.rept 11
  b .Lfatal
  .space 124
.endr
.size S7pGuardVectors, . - S7pGuardVectors

.global S7pGuardSync
.type S7pGuardSync, %function
S7pGuardSync:
.Lsync:
  mov x9, #0x7350
  cmp x26, x9
  b.ne .Lfatal
  mrs x9, CurrentEL
  cmp x9, x21
  b.ne .Lfatal
  mov x9, sp
  cmp x9, x27
  b.ne .Lfatal
  cmp x21, #4
  b.eq .Lsyndrome1
  cmp x21, #8
  b.ne .Lfatal
  mrs x9, elr_el2
  mrs x10, esr_el2
  mrs x11, far_el2
  mrs x12, spsr_el2
  b .Lsyndrome_ready
.Lsyndrome1:
  mrs x9, elr_el1
  mrs x10, esr_el1
  mrs x11, far_el1
  mrs x12, spsr_el1
.Lsyndrome_ready:
  cmp x9, x24                       // No recovery from handler/setup/cleanup faults.
  b.ne .Lfatal
  mov x26, #0                       // Nested exception cannot be accepted.
  str x9, [x20, #104]
  str x10, [x20, #88]
  str x11, [x20, #96]
  str x12, [x20, #112]
  mov x0, x19
  mov x1, x20
  bl S7pGuardAcceptFault             // Pure integer predicate, no BS/MMIO/FP.
  cbz x0, .Lfatal
  cmp x21, #4
  b.eq .Lresume1
  msr elr_el2, x25
  eret
.Lresume1:
  msr elr_el1, x25
  eret
.size S7pGuardSync, . - S7pGuardSync
.global S7pGuardFailStop
.type S7pGuardFailStop, %function
S7pGuardFailStop:
.Lfatal:
  msr daifset, #15
  b .Lfatal                         // No memory/MMIO access or return on mismatch.
.size S7pGuardFailStop, . - S7pGuardFailStop
.section .note.GNU-stack,"",%progbits

/* SPDX-License-Identifier: BSD-2-Clause-Patent */

.text
.balign 16

// Private access trampoline. All addresses/values originate in the fixed C
// policy. A precise local fault returns FALSE without retrying the instruction.
.global S7pTimerAccess
.type S7pTimerAccess, %function
S7pTimerAccess:
  adrp x12, S7pTimerAccessState
  add x12, x12, :lo12:S7pTimerAccessState
  ldr x9,[x12,#32]
  cbnz x9,.Laccess_busy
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
.Lbrk: brk #0x7362; b .Laccess_bad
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
.global S7pTimerAccessFailure
S7pTimerAccessFailure:
.Laccess_fault:
  mov x0, #0
  ret
.Laccess_busy:
  mov x0,#0
  ret
.size S7pTimerAccess, .-S7pTimerAccess
.balign 4
.Lreads:
  .word .Lel-.Lreads, .Lmpidr-.Lreads, .Ldaif-.Lreads, .Lvbar-.Lreads
  .word .Lfreq-.Lreads, .Lcount-.Lreads, .Lctl-.Lreads, .Lcval-.Lreads
  .word .Lsre-.Lreads, .Lctlr-.Lreads, .Lpmr-.Lreads, .Lbpr-.Lreads
  .word .Lgroup-.Lreads, .Lrpr-.Lreads


.balign 4
.global S7pTimerExpectedFaultPc
S7pTimerExpectedFaultPc:
  cmp x0,#16
  b.lo 1f
  cmp x0,#29
  b.hi 1f
  adr x9,.Lreads
  sub x0,x0,#16
  ldrsw x10,[x9,x0,lsl #2]
  add x0,x9,x10
  ret
1:
  cmp x0,#1
  b.eq .Lex_1
  cmp x0,#2
  b.eq .Lex_2
  cmp x0,#40
  b.eq .Lex_40
  cmp x0,#41
  b.eq .Lex_41
  cmp x0,#42
  b.eq .Lex_42
  cmp x0,#64
  b.eq .Lex_64
  cmp x0,#65
  b.eq .Lex_65
  cmp x0,#66
  b.eq .Lex_66
  cmp x0,#67
  b.eq .Lex_67
  cmp x0,#80
  b.eq .Lex_80
  cmp x0,#81
  b.eq .Lex_81
  mov x0,#0
  ret
.Lex_1: adr x0,.Lbrk; ret
.Lex_2: adr x0,.Lunmapped; ret
.Lex_40: adr x0,.Ll32; ret
.Lex_41: adr x0,.Ll64; ret
.Lex_42: adr x0,.Ll8; ret
.Lex_64: adr x0,.Lwctl; ret
.Lex_65: adr x0,.Lwcval; ret
.Lex_66: adr x0,.Lwgroup; ret
.Lex_67: adr x0,.Ls32; ret
.Lex_80: adr x0,.Liar; ret
.Lex_81: adr x0,.Leoi; ret

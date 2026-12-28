/* Fixed EL1 control-register evidence only. SPDX-License-Identifier: BSD-2-Clause-Patent */
.text
.p2align 2
.global Stage6ReadCurrentEl
.type Stage6ReadCurrentEl, %function
Stage6ReadCurrentEl:
  mrs x0, CurrentEL
  lsr x0, x0, #2
  ret
.global Stage6ReadSctlr
.type Stage6ReadSctlr, %function
Stage6ReadSctlr:
  mrs x0, SCTLR_EL1
  ret
.global Stage6ReadTcr
.type Stage6ReadTcr, %function
Stage6ReadTcr:
  mrs x0, TCR_EL1
  ret
.global Stage6ReadTtbr0
.type Stage6ReadTtbr0, %function
Stage6ReadTtbr0:
  mrs x0, TTBR0_EL1
  ret
.global Stage6ReadMair
.type Stage6ReadMair, %function
Stage6ReadMair:
  mrs x0, MAIR_EL1
  ret

.align 2
.global Stage6ReadDaif
.type Stage6ReadDaif, %function
Stage6ReadDaif:
  isb
  mrs x0, daif
  ret

.align 2
.global Stage6ReadCounter
.type Stage6ReadCounter, %function
Stage6ReadCounter:
  isb
  mrs x0, cntvct_el0
  ret

.align 2
.global Stage6ReadFrequency
.type Stage6ReadFrequency, %function
Stage6ReadFrequency:
  isb
  mrs x0, cntfrq_el0
  ret

.align 2
.global Stage6ReadVbar
.type Stage6ReadVbar, %function
Stage6ReadVbar:
  isb
  mrs x0, vbar_el1
  ret

.align 2
.global Stage6ReadTimerCtl
.type Stage6ReadTimerCtl, %function
Stage6ReadTimerCtl:
  isb
  mrs x0, cntv_ctl_el0
  ret

.align 2
.global Stage6ReadIgrpen
.type Stage6ReadIgrpen, %function
Stage6ReadIgrpen:
  mrs x0, icc_igrpen1_el1
  ret

.align 2
.global Stage6ReadTimerCval
.type Stage6ReadTimerCval, %function
Stage6ReadTimerCval:
  isb
  mrs x0,cntv_cval_el0
  ret

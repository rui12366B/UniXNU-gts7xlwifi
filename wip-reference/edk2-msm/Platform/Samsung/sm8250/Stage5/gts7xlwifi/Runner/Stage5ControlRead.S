/* Fixed EL1 control-register evidence only. SPDX-License-Identifier: BSD-2-Clause-Patent */
.text
.p2align 2
.global Stage5ReadCurrentEl
.type Stage5ReadCurrentEl, %function
Stage5ReadCurrentEl:
  mrs x0, CurrentEL
  lsr x0, x0, #2
  ret
.global Stage5ReadSctlr
.type Stage5ReadSctlr, %function
Stage5ReadSctlr:
  mrs x0, SCTLR_EL1
  ret
.global Stage5ReadTcr
.type Stage5ReadTcr, %function
Stage5ReadTcr:
  mrs x0, TCR_EL1
  ret
.global Stage5ReadTtbr0
.type Stage5ReadTtbr0, %function
Stage5ReadTtbr0:
  mrs x0, TTBR0_EL1
  ret
.global Stage5ReadMair
.type Stage5ReadMair, %function
Stage5ReadMair:
  mrs x0, MAIR_EL1
  ret

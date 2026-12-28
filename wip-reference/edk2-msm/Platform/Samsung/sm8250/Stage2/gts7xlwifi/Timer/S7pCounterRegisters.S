/* Read-only AArch64 counter access. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <AsmMacroIoLibV8.h>
.text
.align 2
ASM_FUNC(S7pReadCurrentEl)
  mrs x0, CurrentEL
  lsr x0, x0, #2
  ret
ASM_FUNC(S7pReadMmfr0)
  mrs x0, id_aa64mmfr0_el1
  ret
ASM_FUNC(S7pReadCounterFrequency)
  mrs x0, cntfrq_el0
  ret
ASM_FUNC(S7pReadVirtualCounter)
  isb
  mrs x0, cntvct_el0
  ret

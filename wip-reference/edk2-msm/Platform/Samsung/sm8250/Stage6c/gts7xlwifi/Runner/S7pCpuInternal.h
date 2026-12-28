/** @file Private resident CPU primitives. SPDX-License-Identifier: BSD-2-Clause-Patent **/
#ifndef S7P_CPU_INTERNAL_H
#define S7P_CPU_INTERNAL_H
#include "S7pCpuArch.h"
typedef struct {
  EFI_SYSTEM_CONTEXT_AARCH64 Public;
  UINT64 Fpcr;
} S7P_CPU_FRAME;
STATIC_ASSERT(sizeof(S7P_CPU_FRAME)==S7P_CPU_FRAME_SIZE,"private resident frame size");
STATIC_ASSERT(OFFSET_OF(S7P_CPU_FRAME,Fpcr)==S7P_CPU_FRAME_FPCR,"private FPCR slot");
typedef BOOLEAN (EFIAPI *S7P_CPU_SYNC_FILTER)(EFI_SYSTEM_CONTEXT_AARCH64 *Frame);
EFI_STATUS EFIAPI S7pCpuSetSyncFaultFilter(S7P_CPU_SYNC_FILTER Filter);
BOOLEAN EFIAPI S7pCpuOwnedIrqPermit(BOOLEAN Enable);
UINTN EFIAPI S7pCpuExceptionDepth(VOID);
BOOLEAN EFIAPI S7pTimerOwnedIrqMayEnable(VOID);
BOOLEAN EFIAPI S7pTimerAsyncTailSafe(VOID);
VOID EFIAPI S7pTimerOwnedIrqEnabled(VOID);
enum { CpuRegDaif=0, CpuRegVbar, CpuRegSpEl0, CpuRegEl, CpuRegSpSel,
 CpuRegCpacr, CpuRegSctlr, CpuRegTimerCtl, CpuRegCtr, CpuRegCount, CpuRegFrequency };
UINT64 S7pCpuRead(UINTN Register);
VOID S7pCpuWrite(UINTN Register, UINT64 Value);
VOID S7pCpuMaskIrq(BOOLEAN Mask);
VOID S7pCpuWaitForever(VOID);
BOOLEAN S7pCpuProbeAssembly(VOID);
// Deliberately destroys FP/SIMD/x18 inside the private integer-only probe handler;
// it is not an ordinary ABI-conforming general caller helper.
VOID EFIAPI S7pCpuClobberFpState(VOID);
extern UINT8 S7pCpuVectors[], S7pCpuVectorsEnd[], S7pCpuProbeInstruction[];
#endif

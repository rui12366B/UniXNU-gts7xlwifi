/** @file Exact resident access and timer policy, not a public MMIO API.
 SPDX-License-Identifier: BSD-2-Clause-Patent **/
#ifndef S7P_TIMER_INTERNAL_H
#define S7P_TIMER_INTERNAL_H
#include "S7pTimerArch.h"
#include "S7pCpuInternal.h"
enum {
 TimerOpBrk=1,TimerOpUnmapped=2,TimerOpEl=16,TimerOpMpidr,TimerOpDaif,
 TimerOpVbar,TimerOpFreq,TimerOpCount,TimerOpCtl,TimerOpCval,TimerOpSre,
 TimerOpCtlr,TimerOpPmr,TimerOpBpr,TimerOpIgrpen,TimerOpRpr,
 TimerOpLoad32=40,TimerOpLoad64,TimerOpLoad8,
 TimerOpSetCtl=64,TimerOpSetCval,TimerOpSetGroup,TimerOpStore32,
 TimerOpIar=80,TimerOpEoi=81
};
typedef struct {UINT64 Operation,Address,FaultPc,RecoveryPc,Active;} S7P_TIMER_ACCESS;
BOOLEAN S7pIrqAdmitSnapshot(CONST S7P_IRQ_SNAPSHOT *Snapshot);
STATIC_ASSERT(sizeof(S7P_TIMER_ACCESS)==40,"timer guard descriptor ABI");
STATIC_ASSERT(OFFSET_OF(S7P_TIMER_ACCESS,Active)==32,"timer guard active ABI");
BOOLEAN S7pTimerAccessAddressAllowed(UINT64 Operation,UINT64 Address);
extern S7P_TIMER_ACCESS S7pTimerAccessState;
extern UINT8 S7pTimerAccessFailure[];
BOOLEAN S7pTimerAccess(UINT64 Operation,UINT64 Address,UINT64 *Value);
UINTN S7pTimerExpectedFaultPc(UINT64 Operation);
BOOLEAN EFIAPI S7pTimerRecoverFault(EFI_SYSTEM_CONTEXT_AARCH64 *Frame);
BOOLEAN S7pTimerQuantize(UINT64 Request,UINT64 Frequency,UINT64 *Ticks,UINT64 *Reported);
BOOLEAN S7pTimerElapsed100ns(UINT64 Delta,UINT64 Frequency,UINT64 Carry,
 UINT64 *Duration,UINT64 *Remainder);
#endif

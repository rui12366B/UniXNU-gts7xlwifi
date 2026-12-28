/** @file Resident BSP-only Timer Architectural Protocol, Stage6b candidate.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_TIMER_ARCH_H
#define S7P_TIMER_ARCH_H
#include <Uefi.h>
#include <Protocol/Timer.h>
#include "S7pCpuArch.h"
#define S7P_TIMER_MAGIC 0x3141505450375354ULL
#define S7P_TIMER_VERSION 1ULL
#define S7P_TIMER_ADDRESS 0xCF02E000ULL
#define S7P_TIMER_TICK_LIMIT 64ULL
#define S7P_TIMER_LOG_COUNT 16U
#define S7P_TIMER_MIN_PERIOD 10000ULL

enum { S7pTimerNotInitialized=0, S7pTimerReady=1, S7pTimerPublicationArmed=2,
 S7pTimerPublished=3, S7pTimerRunning=4, S7pTimerStopped=5, S7pTimerTerminal=6 };
enum { S7pTimerNoError=0, S7pTimerBadState=1, S7pTimerAdmission=2,
 S7pTimerAccessFault=3, S7pTimerReadback=4, S7pTimerCounter=5,
 S7pTimerPollBound=6, S7pTimerUnknownIrq=7, S7pTimerSpuriousIrq=8,
 S7pTimerNested=9, S7pTimerTickBound=10, S7pTimerNotifyTpl=11,
 S7pTimerPermit=12, S7pTimerRestore=13, S7pTimerArithmetic=14 };
#define S7P_TF_INITIAL_QUIET (1ULL<<0)
#define S7P_TF_IRQ_HANDLER (1ULL<<1)
#define S7P_TF_PUBLICATION_SEALED (1ULL<<2)
#define S7P_TF_CORE_REGISTERED (1ULL<<3)
#define S7P_TF_PUBLICATION_OBSERVED (1ULL<<4)
#define S7P_TF_EVER_ARMED (1ULL<<5)
#define S7P_TF_STOP_VERIFIED (1ULL<<6)
#define S7P_TF_FINAL_QUIET (1ULL<<7)
#define S7P_TF_TERMINAL_MASKED (1ULL<<8)
#define S7P_TF_FAILED (1ULL<<9)
#define S7P_TL_ACK (1ULL<<0)
#define S7P_TL_SOURCE_STOPPED (1ULL<<1)
#define S7P_TL_NOTIFY_HIGH (1ULL<<2)
#define S7P_TL_NOTIFY_RETURNED (1ULL<<3)
#define S7P_TL_RESTORE_RETURNED (1ULL<<4)
#define S7P_TL_PERMIT_USED (1ULL<<5)
#define S7P_TL_REARMED (1ULL<<6)
#define S7P_TL_EOI (1ULL<<7)
#define S7P_TL_ACTIVE_CLEARED (1ULL<<8)
#define S7P_TL_FUTURE_VERIFIED (1ULL<<9)

typedef struct {
 UINT64 Sequence, CounterEntry, IarRaw, Duration100ns;
 UINT64 CounterAfterCallbacks, Compare, Generation, Flags;
} S7P_TIMER_IRQ_LOG;
STATIC_ASSERT(sizeof(S7P_TIMER_IRQ_LOG)==64,"timer IRQ log ABI");
typedef struct {
 UINT64 Magic,Version,Size,State,FirstFailure,Flags,Frequency;
 UINT64 RequestedPeriod,EffectivePeriod,PeriodTicks,InitialCval,CurrentCompare,Generation;
 UINT64 RegisterCalls,SetCalls,GetCalls,SoftCalls,NotifyPointer,RegisterSuccess,UnregisterCalls;
 UINT64 PublishArmed,PublishObserved,IrqEntries,IarReads,OwnedCount,EoiWrites,DirWrites;
 UINT64 UnexpectedCount,SpuriousCount,NotifyCalls,LastNotifyCounter,LastNotifyDuration;
 UINT64 NotifyRemainder,ElapsedTotal100ns,LastIar,LastRpr,EntryDaif,NotifyDaif;
 UINT64 AfterRestoreDaif,EoiDaif,FinalDaif,OwnedActive,PermitActive,DepthObserved;
 UINT64 SourceStoppedVerified,GatesRestoredVerified,CvalRestoredVerified;
 UINT64 InitialCtl,FinalCtl,FinalCval,FinalPending,FinalActive,FinalGicdCtlr,FinalIgrpen,FinalEnable;
 UINT64 PollLimit,StallLimit,BudgetTicks,TickLimit,LogNext,LogWraps,LogEntries;
 UINT64 AccessFaults,FaultEsr,FaultElr,FaultFar,FaultOperation,FaultAddress,RecoveryPc;
 UINT64 PendingOperation,WriteAttempts,WriteReadbacks,RollbackAttempts,RollbackVerified;
 UINT64 InIrq,DeferredArm,DeferredStop,CallbackGenerationChanges,PermitChecks,PermitEnables;
 UINT64 LastBeforeEoiCounter,LastEoiCounter,LastNotifyTpl,LastRestoreTpl;
 UINT64 InitialQuietChecks,RunningQuietChecks,FinalQuietChecks,StopCalls,StopSuccess;
 UINT64 CompareWrites,ControlWrites,PpiWrites,CpuGroupWrites,DistGroupWrites;
 UINT64 ClearReads,StagnantReads,CounterReads,ArithmeticRejects,PeriodChanges;
 UINT64 GuardBrkPassed,GuardAbortPassed,GuardSelfTests;
 UINT64 EpochCounter,EpochElapsedBase,EpochRemainderBase;
 UINT64 ReservedHeader[23];
 S7P_IRQ_SNAPSHOT Initial,Final;
 S7P_IRQ_SCAN ScanInitial,ScanFinal;
 S7P_TIMER_IRQ_LOG IrqLog[S7P_TIMER_LOG_COUNT];
 UINT64 Reserved[96];
} S7P_TIMER_RECORD;
STATIC_ASSERT(OFFSET_OF(S7P_TIMER_RECORD,Initial)==1024,"timer header ABI");
STATIC_ASSERT(OFFSET_OF(S7P_TIMER_RECORD,ScanInitial)==1536,"timer scan ABI");
STATIC_ASSERT(OFFSET_OF(S7P_TIMER_RECORD,IrqLog)==2304,"timer log ABI");
STATIC_ASSERT(sizeof(S7P_TIMER_RECORD)==4096,"timer record ABI");

typedef VOID (EFIAPI *S7P_TIMER_FATAL_SINK)(CONST S7P_TIMER_RECORD *Record);
EFI_STATUS EFIAPI S7pTimerInstallResident(S7P_TIMER_RECORD *Record,
 EFI_CPU_ARCH_PROTOCOL *Cpu,EFI_BOOT_SERVICES *BootServices,S7P_TIMER_FATAL_SINK Sink);
EFI_TIMER_ARCH_PROTOCOL *EFIAPI S7pTimerGetProtocol(VOID);
EFI_STATUS EFIAPI S7pTimerBeginPublication(VOID);
EFI_STATUS EFIAPI S7pTimerObservePublication(VOID);
// Direct terminal operation: masks I, keeps CPU/Timer resident, and attempts
// CTL2 + original CVAL + original closed controller gates; no BootServices.
BOOLEAN EFIAPI S7pTimerTerminalStop(UINT64 Code);
BOOLEAN EFIAPI S7pTimerCheckStopped(VOID);
#endif

/** Bounded CPU and real timer-event summary and direct framebuffer output. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE6_COMMON_H
#define S7P_STAGE6_COMMON_H
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#define S6_ADDRESS 0xCF021000ULL
#define S6_MAGIC 0x3647524450375354ULL
#define S6_WIDTH 2800U
#define S6_HEIGHT 1752U
#define S6_FB_ADDRESS 0x9C000000ULL
#define S6_FB_BYTES 0x012B6A00ULL
// 2048-byte record: <QII254Q>. No boot service dependency when publishing or drawing.
typedef struct {
 UINT64 Magic; UINT32 Version,Size;
 UINT64 Sequence,Stage,Status,FailureStage,Reason;
 UINT64 RunnerHandle,FvHandle,GopHandle,IncomingFdt;
 UINT64 CpuAddress,CpuSize,PrepAddress,PrepOutcome,RollbackOutcome;
 UINT64 CpuInstallStatus,PublicationStatus,PublicationObserved,CpuPublished;
 UINT64 ControlValidMask,CurrentEl,Sctlr,Tcr,Ttbr0,Mair;
 UINT64 CpuFound,TimerAbsent;
 UINT64 NotifyCreated,NotifyRegistered,NotifyCalls,NotifyMatched;
 UINT64 EventCreated,SignalCalls,CallbackCalls,CallbackTpl;
 UINT64 CallbackIrqState,InitialIrqState,HighIrqState,RestoredIrqState;
 UINT64 HighDaif,RestoredDaif,OriginalDaf;
 UINT64 EnableCallsAtPublish,DisableCallsAtPublish,EnableCallsFinal,DisableCallsFinal;
 UINT64 BeginCounter,EndCounter,Frequency,ContextProbePassed;
 UINT64 SourceStopped,GateFlags,PassedChecks,FailedCheck;
 UINT64 DisplayStatus,TerminalStopped,VbarFinal,DaifFinal;
 UINT64 TimerAddress,TimerSize,TimerPublished,TimerFound;
 UINT64 TimerNotifyCreated,TimerNotifyRegistered,TimerNotifyCalls,TimerNotifyMatched;
 UINT64 TimerRegistered,TimerInstallStatus,TimerPublicationStatus,PeriodSetStatus;
 UINT64 RequestedPeriod,ActualPeriod,RelativeCreated,PeriodicCreated;
 UINT64 RelativeScheduled,PeriodicScheduled,RelativeCalls,PeriodicCalls;
 UINT64 RelativeTpl,PeriodicTpl,RelativeIrqState,PeriodicIrqState;
 UINT64 RelativeAt,PeriodicFirstAt,PeriodicLastAt,RelativeDue;
 UINT64 PeriodicDue,ObserveBegin,ObserveEnd,HighBegin;
 UINT64 HighEnd,HighIrqBefore,HighNotifyBefore,HighIrqAfter;
 UINT64 HighNotifyAfter,DeferredIrq,DeferredNotify,StopPeriod;
 UINT64 StopStatus,StopIrq,StopNotify,StopRelative;
 UINT64 StopPeriodic,ObserveIrq,ObserveNotify,ObserveRelative;
 UINT64 ObservePeriodic,CallbackFailure,TimerTerminal,TimerIrq;
 UINT64 TimerOwned,TimerIar,TimerEoi,TimerDir;
 UINT64 TimerNotify,TimerRemainder,TimerGeneration,ControllerGateFlags;
 UINT64 AsyncPassed,AsyncInitial,AsyncFinal,AsyncDeadline;
 UINT64 HighRelativeBefore,HighPeriodicBefore,HighRelativeAfter,HighPeriodicAfter;
 UINT64 CoreRaiseTplAddress,StopDaif,ObserveDaif;
 UINT64 RunPeriodTicks,AsyncEntryIrq,AsyncExitIrq;
 UINT64 RuntimeImageHandle,RuntimeProtocol,RuntimeStartStatus,RuntimeCrcVector;
 UINT64 RuntimeReady,ChildImageHandle,ChildLoadStatus,ChildStartStatus;
 UINT64 ChildEntered,ChildRecordAddress,ChildRecordSize,HandoffAddress;
 UINT64 HandoffInstalled,RuntimeCodeBase,RuntimeCodeSize,ChildCodeBase;
 UINT64 ChildCodeSize,ChildDataType,CrcBoot,CrcSystem;
 UINT64 CrcRuntime,BeforeExitCounter,AfterExitCounter,EbsFailure;
 UINT64 EbsSuccess,EbsChildStatus,ActualEbsPointer,RuntimeCodeType;
 UINT64 WindowsAddress,WindowsSize,WindowsMediaHandle,WindowsMediaBytes;
 UINT64 WindowsMediaCrc,WindowsMediaReadOnly,WindowsProbeStatus,WindowsLoadPassed;
 UINT64 ConsoleRecordAddress,ConsoleRecordSize,ConsoleInstallStatus,ConsoleReady;
 UINT64 MetronomeImageHandle,MetronomeStatus,StallProbeStatus,StallProbeTicks;
 UINT64 VariablesImageHandle,VariablesCodeBase,VariablesCodeSize,VariablesRecordAddress,VariablesRecordSize,VariablesInstallStatus,VariablesReady,VariablesSelfTestCalls,VariablesTargetReadObserved,VariablesLastCaller,VariablesLastStatus,VariablesObservedCalls;
 UINT64 PsciRecordAddress,PsciRecordSize,PsciQueryStatus,PsciReady;
 UINT64 PsciSmcccVersion,PsciVersion,PsciBeforeDaif,PsciMaskedDaif,PsciAfterDaif,PsciIrqRestored;
 UINT64 PsciArmBootArch,PsciContextVerified;
 UINT64 AcpiRecordAddress,AcpiRecordSize,AcpiInstallStatus,AcpiReady;
 UINT64 AcpiRsdpAddress,AcpiXsdtAddress,AcpiFadtAddress,AcpiDsdtAddress;
 UINT64 AcpiAllocationBase,AcpiAllocationBytes,AcpiArmBootArch,AcpiPrivateHandle;
 UINT64 AcpiPrivateInterface,AcpiTablesCrc,AcpiConfigTableAddress,AcpiConfigTableEntries;
 UINT64 Reserved[39];
} S6_RECORD;
STATIC_ASSERT(sizeof(S6_RECORD)==2048,"Stage6 summary ABI");
S6_RECORD *S6Record(VOID);
VOID S6Publish(UINT64 Stage,EFI_STATUS Status);
EFI_STATUS S6ValidateGop(EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);
EFI_STATUS S6Text(UINTN Row,CONST CHAR8 *Text,UINT8 Red,UINT8 Green,UINT8 Blue);
EFI_STATUS S6Hex(UINTN Row,CONST CHAR8 *Label,UINT64 Value);
EFI_STATUS S6Pair(UINTN Row,CONST CHAR8 *First,UINT32 A,CONST CHAR8 *Second,UINT32 B);
VOID S6Clear(VOID);
UINT64 EFIAPI Stage6ReadCurrentEl(VOID);
UINT64 EFIAPI Stage6ReadSctlr(VOID);
UINT64 EFIAPI Stage6ReadTcr(VOID);
UINT64 EFIAPI Stage6ReadTtbr0(VOID);
UINT64 EFIAPI Stage6ReadMair(VOID);
UINT64 EFIAPI Stage6ReadDaif(VOID);
UINT64 EFIAPI Stage6ReadCounter(VOID);
UINT64 EFIAPI Stage6ReadFrequency(VOID);
UINT64 EFIAPI Stage6ReadVbar(VOID);
UINT64 EFIAPI Stage6ReadTimerCtl(VOID);
UINT64 EFIAPI Stage6ReadTimerCval(VOID);
UINT64 EFIAPI Stage6ReadIgrpen(VOID);
// Always returns with I masked; caller must explicitly resume through Cpu->EnableInterrupt.
UINT64 EFIAPI Stage6AsyncProbe(CONST volatile UINT64 *Counter,UINT64 Initial,UINT64 Deadline,UINT64 Iterations,UINT64 Delta);
VOID EFIAPI S7pCpuClobberFpState(VOID);
#endif

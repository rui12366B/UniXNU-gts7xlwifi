/** Bounded CPU-publication summary and direct framebuffer output. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE6_COMMON_H
#define S7P_STAGE6_COMMON_H
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#define S6_ADDRESS 0xCF021000ULL
#define S6_MAGIC 0x3641524450375354ULL
#define S6_WIDTH 2800U
#define S6_HEIGHT 1752U
#define S6_FB_ADDRESS 0x9C000000ULL
#define S6_FB_BYTES 0x012B6A00ULL
// 512-byte record: <QII62Q>. No boot service dependency when publishing or drawing.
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
 UINT64 Reserved[5];
} S6_RECORD;
STATIC_ASSERT(sizeof(S6_RECORD)==512,"Stage6 summary ABI");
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
UINT64 EFIAPI Stage6ReadIgrpen(VOID);
#endif

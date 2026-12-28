/** SM-T970 Stage5 one-shot IRQ runner summary. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE5_COMMON_H_
#define S7P_STAGE5_COMMON_H_
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include "S7pOneShot.h"
#define S7P_STAGE5_RECORD_ADDRESS 0xCF021000U
#define S7P_STAGE5_RECORD_MAGIC 0x3552474450375354ULL
#define S7P_STAGE5_RECORD_VERSION 1U
#define S7P_STAGE5_FRAME_BASE 0x9C000000U
#define S7P_STAGE5_FRAME_BYTES 0x012B6A00U
#define S7P_STAGE5_WIDTH 2800U
#define S7P_STAGE5_HEIGHT 1752U

enum { S5_ENTERED=1, S5_GOP_LOAD=2, S5_GOP_READY=10, S5_CONTROL_READ=15,
  S5_PREPARE=20, S5_ADMITTED=40, S5_ARMING=50, S5_RETURNED=70,
  S5_VALIDATED=80, S5_SUCCESS=100, S5_FAILURE=255 };
typedef struct {
  UINT64 Magic;
  UINT32 Version, Size;
  UINT64 Sequence, Stage, Status, FailureStage, Reason;
  UINT64 RunnerHandle, FvHandle, GopHandle, IncomingFdt, EvidenceAddress;
  UINT64 EvidenceSize, EvidenceVersion, EvidenceOutcome, PrepareReturn, RunReturn;
  UINT64 DisplaySafe, DisplayStatus, SummaryValid, CurrentEl, Sctlr;
  UINT64 Tcr, Ttbr0, Mair, ControlValidMask, PendingRead;
  UINT64 Mpidr, Frequency, BspGicr, IrqEntries, IarReads;
  UINT64 Intid, OwnedCount, UnexpectedCount, SpuriousCount, EoiWrites;
  UINT64 DirWrites, Compare, Deadline, IrqTick, WaitElapsed;
  UINT64 WaitReads, CleanupStatus, DirtyMask, RestoreVerifiedMask, PendingAction;
  UINT64 ActionCount, OriginalVbar, FinalVbar, OriginalDaif, FinalDaif;
  UINT64 VectorState, ReturnSafe, BeforeTimerCtl, AfterTimerCtl, BeforeEnable;
  UINT64 AfterEnable, AfterPending, AfterActive, PassedChecks, FailedCheck;
  UINT64 Reserved[2];
} S7P_STAGE5_RECORD;
STATIC_ASSERT (sizeof (S7P_STAGE5_RECORD) == 512, "Stage5 summary ABI");
STATIC_ASSERT (S7P_STAGE5_RECORD_ADDRESS + sizeof (S7P_STAGE5_RECORD) <= S7P_IRQ_EVIDENCE_ADDRESS, "Evidence overlap");

volatile S7P_STAGE5_RECORD *Stage5Record (VOID);
VOID Stage5Publish (UINT64 Stage, EFI_STATUS Status);
EFI_STATUS Stage5ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);
EFI_STATUS Stage5DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y, CONST CHAR8 *Text, UINT8 R, UINT8 G, UINT8 B);
EFI_STATUS Stage5FormatHexLine (CHAR8 *Out, UINTN Capacity, CONST CHAR8 *Label, UINT64 Value, UINTN Digits);
EFI_STATUS Stage5HexLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row, CONST CHAR8 *Label, UINT64 Value, UINTN Digits);
EFI_STATUS Stage5PairLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row, CONST CHAR8 *FirstLabel, UINT32 First, CONST CHAR8 *SecondLabel, UINT32 Second);
// Pure formatting of previously recorded evidence; no hardware access.
// Phase 1 selects Prepare/Before; phase 2 selects Run/After. Invalid snapshot
// fields display sixteen dashes, never an unobserved zero register value.
EFI_STATUS Stage5FormatRejectedLine (CHAR8 *Out, UINTN Capacity,
  CONST S7P_IRQ_EVIDENCE *Evidence, UINTN Phase, UINTN Row);
NORETURN VOID Stage5Stop (EFI_STATUS Status);
UINT64 EFIAPI Stage5ReadCurrentEl (VOID);
UINT64 EFIAPI Stage5ReadSctlr (VOID);
UINT64 EFIAPI Stage5ReadTcr (VOID);
UINT64 EFIAPI Stage5ReadTtbr0 (VOID);
UINT64 EFIAPI Stage5ReadMair (VOID);
#endif

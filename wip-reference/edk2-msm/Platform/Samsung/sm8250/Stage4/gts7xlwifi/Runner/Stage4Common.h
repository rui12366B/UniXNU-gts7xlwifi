/** SM-T970 Stage4 bounded read preflight. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE4_COMMON_H_
#define S7P_STAGE4_COMMON_H_
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>
#define S7P_STAGE4_RECORD_ADDRESS 0xCF020B00U
#define S7P_STAGE4_RECORD_MAGIC 0x3452474450375354ULL
#define S7P_STAGE4_RECORD_VERSION 1U
#define S7P_STAGE4_FRAME_BASE 0x9C000000U
#define S7P_STAGE4_FRAME_BYTES 0x012B6A00U
#define S7P_STAGE4_WIDTH 2800U
#define S7P_STAGE4_HEIGHT 1752U

enum { S4_ENTERED=1, S4_GOP_LOAD=2, S4_GOP_READY=10, S4_SELFTEST=20,
  S4_CPU=30, S4_ICC=64, S4_SUCCESS=80, S4_FAILURE=255 };

typedef struct { UINT64 Base, Typer, Iidr, Valid; } S7P_STAGE4_REDIST;
typedef struct {
  UINT64 Magic;
  UINT32 Version, Size;
  UINT64 Sequence, Stage, Status, RunnerHandle, FvHandle, GopHandle;
  UINT64 ValidMask, ReadCount, ProbeCount, RecoverCount, LastOperation, LastSelector;
  UINT64 CurrentEl, Daif, Vbar, Mpidr, Midr, Pfr0, Mmfr0, Ctr, Cntfrq;
  UINT64 Hcr, Cnthctl, Cntvoff, Sctlr, Tcr, Ttbr0;
  UINT64 GicDPidr2, GicDIidr, GicDTyper, GicDCtlr;
  UINT64 RdCount, RdLast, BspIndex, BspWaker, BspIgroup, BspEnable, BspGroupmod, BspIcfgr;
  UINT64 BrkRecovered, AbortRecovered, IccStatus, FailureStage, IncomingFdt;
  S7P_STAGE4_REDIST Redist[8];
  UINT64 LastGuardResult[20];
  UINT64 LastRecoveredResult[20];
  // The first 944 bytes retain the Stage3 wire layout; unused GIC fields are zero.
  UINT64 IccSre, IccCtlr, IccPmr, IccBpr1, IccIgrpen1;
  UINT64 IccValidMask, IccAttemptedMask, IccPendingOperation;
} S7P_STAGE4_RECORD;
STATIC_ASSERT (sizeof (S7P_STAGE4_RECORD) == 1008, "Stage4 record exceeds root allocation");

volatile S7P_STAGE4_RECORD *Stage4Record (VOID);
VOID Stage4Publish (UINT64 Stage, EFI_STATUS Status);
EFI_STATUS Stage4ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);
EFI_STATUS Stage4DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y,
  CONST CHAR8 *Text, UINT8 Red, UINT8 Green, UINT8 Blue);
EFI_STATUS Stage4ConsoleWrite (EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console, CHAR16 *Text);
EFI_STATUS Stage4FormatHexLine (CHAR8 *Out, UINTN Capacity, CONST CHAR8 *Label, UINT64 Value, UINTN Digits);
EFI_STATUS Stage4HexLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row, CONST CHAR8 *Label, UINT64 Value, UINTN Digits);
EFI_STATUS Stage4PairLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row,
  CONST CHAR8 *FirstLabel, UINT32 First, CONST CHAR8 *SecondLabel, UINT32 Second);
NORETURN VOID Stage4Stop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, EFI_STATUS Status);
#endif

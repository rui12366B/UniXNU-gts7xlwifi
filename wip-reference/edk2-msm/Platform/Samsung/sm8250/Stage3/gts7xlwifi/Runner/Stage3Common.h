/** SM-T970 Stage3 bounded read preflight. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE3_COMMON_H_
#define S7P_STAGE3_COMMON_H_
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>
#define S7P_STAGE3_RECORD_ADDRESS 0xCF020700U
#define S7P_STAGE3_RECORD_MAGIC 0x3352474450375354ULL
#define S7P_STAGE3_RECORD_VERSION 1U
#define S7P_STAGE3_FRAME_BASE 0x9C000000U
#define S7P_STAGE3_FRAME_BYTES 0x012B6A00U
#define S7P_STAGE3_WIDTH 2800U
#define S7P_STAGE3_HEIGHT 1752U
#define S7P_STAGE3_GICD_BASE 0x17A00000ULL
#define S7P_STAGE3_GICD_BYTES 0x10000ULL
#define S7P_STAGE3_GICR_BASE 0x17A60000ULL
#define S7P_STAGE3_GICR_BYTES 0x100000ULL

enum { S3_ENTERED=1, S3_GOP_LOAD=2, S3_GOP_READY=10, S3_SELFTEST=20,
  S3_CPU=30, S3_GICD=40, S3_GICR=50, S3_BSP=55, S3_SUCCESS=60, S3_FAILURE=255 };

typedef struct { UINT64 Base, Typer, Iidr, Valid; } S7P_STAGE3_REDIST;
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
  S7P_STAGE3_REDIST Redist[8];
  UINT64 LastGuardResult[20];
  UINT64 LastRecoveredResult[20];
} S7P_STAGE3_RECORD;
STATIC_ASSERT (sizeof (S7P_STAGE3_RECORD) <= 1024, "Stage3 record exceeds root allocation");

volatile S7P_STAGE3_RECORD *Stage3Record (VOID);
VOID Stage3Publish (UINT64 Stage, EFI_STATUS Status);
EFI_STATUS Stage3ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);
EFI_STATUS Stage3DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y,
  CONST CHAR8 *Text, UINT8 Red, UINT8 Green, UINT8 Blue);
EFI_STATUS Stage3ConsoleWrite (EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console, CHAR16 *Text);
EFI_STATUS Stage3FormatHexLine (CHAR8 *Out, UINTN Capacity, CONST CHAR8 *Label, UINT64 Value, UINTN Digits);
EFI_STATUS Stage3HexLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row, CONST CHAR8 *Label, UINT64 Value, UINTN Digits);
EFI_STATUS Stage3PairLine (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Row,
  CONST CHAR8 *FirstLabel, UINT32 First, CONST CHAR8 *SecondLabel, UINT32 Second);
NORETURN VOID Stage3Stop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, EFI_STATUS Status);
#endif

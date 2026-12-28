/** @file
  Private contract for the bounded SM-T970 Stage-1 experiment.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_STAGE1_COMMON_H_
#define S7P_STAGE1_COMMON_H_
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>

#define S7P_STAGE1_RECORD_ADDRESS  0xCF020100U
#define S7P_STAGE1_RECORD_MAGIC    0x3152474450375354ULL
#define S7P_STAGE1_RECORD_VERSION  1U
#define S7P_STAGE1_FRAME_BASE      0x9C000000U
#define S7P_STAGE1_FRAME_BYTES     0x012B6A00U
#define S7P_STAGE1_WIDTH           2800U
#define S7P_STAGE1_HEIGHT          1752U

enum {
  S1_ENTERED = 1, S1_GOP_LOAD, S1_GOP_START, S1_GOP_CONNECT,
  S1_GOP_READY, S1_HII_LOAD, S1_HII_START, S1_HII_READY,
  S1_CONSOLE_LOAD, S1_CONSOLE_START, S1_CONSOLE_CONNECT, S1_CONSOLE_READY,
  S1_APP_LOAD, S1_APP_START, S1_APP_ENTERED, S1_APP_GOP_TEST,
  S1_APP_MEMORY_MAP, S1_APP_COMPLETED, S1_APP_RETURNED, S1_SUCCESS,
  S1_FAILURE = 0xFF
};

typedef struct {
  UINT64 Magic;
  UINT32 Version;
  UINT32 Size;
  UINT64 Sequence;
  UINT64 Stage;
  UINT64 Status;
  UINT64 RunnerHandle;
  UINT64 FvHandle;
  UINT64 GopHandle;
  UINT64 AppHandle;
  UINT64 AppEntered;
  UINT64 AppCompleted;
  UINT64 AppReturned;
  UINT64 MemoryMapBytes;
  UINT64 MemoryDescriptors;
  UINT64 DescriptorSize;
  UINT64 ConsoleStatus;
  UINT64 FailureStage;
  UINT64 Reserved[3];
} S7P_STAGE1_RECORD;
STATIC_ASSERT (sizeof (S7P_STAGE1_RECORD) == 160, "Stage1 record wire size changed");

volatile S7P_STAGE1_RECORD *Stage1Record (VOID);
VOID Stage1Publish (UINT64 Stage, EFI_STATUS Status);
EFI_STATUS Stage1ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);
EFI_STATUS Stage1DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y,
  CONST CHAR8 *Text, UINT8 Red, UINT8 Green, UINT8 Blue);
EFI_STATUS Stage1ConsoleWrite (EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console, CHAR16 *Text);
NORETURN VOID Stage1Stop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, EFI_STATUS Status);

#endif

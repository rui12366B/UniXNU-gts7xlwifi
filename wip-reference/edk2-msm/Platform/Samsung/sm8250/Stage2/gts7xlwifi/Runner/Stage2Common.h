/** @file
  Private contract for the bounded SM-T970 Stage-2 experiment.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_STAGE2_COMMON_H_
#define S7P_STAGE2_COMMON_H_
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextOut.h>
#include <Protocol/DevicePath.h>

#define S7P_STAGE2_RECORD_ADDRESS  0xCF020300U
#define S7P_STAGE2_RECORD_MAGIC    0x3252474450375354ULL
#define S7P_STAGE2_RECORD_VERSION  1U
#define S7P_STAGE2_FRAME_BASE      0x9C000000U
#define S7P_STAGE2_FRAME_BYTES     0x012B6A00U
#define S7P_STAGE2_WIDTH           2800U
#define S7P_STAGE2_HEIGHT          1752U

enum {
  S2_ENTERED = 1, S2_RUNTIME_LOAD, S2_RUNTIME_START, S2_RUNTIME_READY,
  S2_COUNTER_LOAD, S2_COUNTER_START, S2_COUNTER_READY,
  S2_GOP_LOAD, S2_GOP_START, S2_GOP_CONNECT, S2_GOP_READY,
  S2_HII_LOAD, S2_HII_START, S2_HII_READY,
  S2_CONSOLE_LOAD, S2_CONSOLE_START, S2_CONSOLE_CONNECT, S2_CONSOLE_READY,
  S2_MEDIA_LOAD, S2_MEDIA_START, S2_MEDIA_READY,
  S2_ENGLISH_LOAD, S2_ENGLISH_START, S2_DISKIO_LOAD, S2_DISKIO_START,
  S2_FAT_LOAD, S2_FAT_START, S2_FILESYSTEM_READY,
  S2_APP_LOAD, S2_APP_START, S2_APP_ENTERED, S2_APP_FILE_READ,
  S2_APP_CRC_STALL, S2_APP_MEMORY_MAP, S2_APP_COMPLETED, S2_APP_RETURNED,
  S2_SUCCESS = 40, S2_FAILURE = 0xFF
};

typedef struct {
  UINT64 Magic;
  UINT32 Version;
  UINT32 Size;
  UINT64 Sequence, Stage, Status, RunnerHandle, FvHandle, GopHandle;
  UINT64 MediaHandle, AppHandle, AppEntered, AppCompleted, AppReturned;
  UINT64 FailureStage, ConsoleStatus, RuntimeStatus, CrcVector;
  UINT64 MarkerCrc, MarkerBytes, MediaCrc, MediaBytes, FilePathValid;
  UINT64 MediaReadOnly, Stall1Delta, Stall10Delta, CounterFrequency, CounterKind;
  UINT64 MemoryMapBytes, MemoryDescriptors, DescriptorSize, RuntimeCodePages, RuntimeDataPages;
} S7P_STAGE2_RECORD;
STATIC_ASSERT (sizeof (S7P_STAGE2_RECORD) == 256, "Stage2 record wire size changed");

// Private read-only RAM-media contract, agreed with S7pRamMedia driver.
typedef struct {
  UINT32 Signature, Revision, StructureSize, BlockSize, MediaId, Flags;
  UINT64 ByteSize;
  UINT32 ImageCrc32, Reserved;
} S7P_RAM_MEDIA_INFO;
STATIC_ASSERT (sizeof (S7P_RAM_MEDIA_INFO) == 40, "RAM media ABI");
#define S7P_RAM_MEDIA_GUID {0x613b6875,0x6b31,0x4e44,{0x8c,0x4f,0xe9,0xf2,0x37,0x0e,0x97,0x7a}}
#define S7P_APP_PATH L"\\EFI\\BOOT\\BOOTAA64.EFI"
#define S7P_MARKER_PATH L"\\EFI\\BOOT\\STAGE2.TXT"
#define S7P_MARKER_TEXT "S7P STAGE2 READ-ONLY RAM FAT MEDIA\nSM-T970 EXPERIMENTAL EFI DIAGNOSTIC\nNO PHYSICAL STORAGE ACCESS\n"
#define S7P_MARKER_CRC 0xCC54FAECU

EFI_STATUS Stage2ValidateMedia (EFI_HANDLE Handle, S7P_RAM_MEDIA_INFO **Info);
EFI_STATUS Stage2ValidateAppPath (EFI_DEVICE_PATH_PROTOCOL *Path);
EFI_STATUS Stage2RecomputeTableCrc (EFI_TABLE_HEADER *Hdr, UINTN MaximumSize);
volatile S7P_STAGE2_RECORD *Stage2Record (VOID);
VOID Stage2Publish (UINT64 Stage, EFI_STATUS Status);
EFI_STATUS Stage2ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop);
EFI_STATUS Stage2DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y,
  CONST CHAR8 *Text, UINT8 Red, UINT8 Green, UINT8 Blue);
EFI_STATUS Stage2ConsoleWrite (EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console, CHAR16 *Text);
NORETURN VOID Stage2Stop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, EFI_STATUS Status);

#endif

/** @file Stage6d Microsoft EFI LoadImage-only evidence, private ABI v1.
  This probe never invokes the Microsoft image entry point.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_WINDOWS_LOAD_H
#define S7P_WINDOWS_LOAD_H
#include <Uefi.h>
#include <Protocol/Timer.h>
#include <Protocol/BlockIo.h>
#define S7P_LOAD_MAGIC 0x31444C5750375354ULL
#define S7P_LOAD_VERSION 1ULL
#define S7P_LOAD_RECORD_ADDRESS 0xCF023000ULL
#define S7P_LOAD_RECORD_SIZE 4096ULL
#define S7P_LOAD_POOL_BASE 0xC0000000ULL
#define S7P_LOAD_POOL_END 0xCDFC0000ULL
#define S7P_LOAD_MAP_MAX 0x100000ULL
#define S7P_LOAD_PATH L"\\EFI\\BOOT\\BOOTAA64.EFI"
#define S7P_LOAD_FLAGS_ALL 0x3FFFFFFFULL
enum { S7pLoadEntry=0x200,S7pLoadMedia=0x210,S7pLoadFile=0x220,
 S7pLoadBefore=0x230,S7pLoadImage=0x240,S7pLoadValidated=0x250,
 S7pLoadCrc=0x260,S7pLoadUnloaded=0x270,S7pLoadAfter=0x280,
 S7pLoadPassed=0x290,S7pLoadFailed=0x2FF };
typedef struct {
 UINT64 Type,PhysicalStart,VirtualStart,NumberOfPages,Attribute,OriginalIndex;
} S7P_LOAD_MAP_SAMPLE;
typedef struct {
 UINT64 Status,ProbeStatus,Required,BufferBytes,Actual,Key,Stride,Version;
 UINT64 Count,Crc,ConventionalBytes,LargestConventional,InvalidField;
 UINT64 AllocationAddress,AllocationBytes,Complete;
 S7P_LOAD_MAP_SAMPLE Samples[8];
} S7P_LOAD_MAP;
STATIC_ASSERT(sizeof(S7P_LOAD_MAP)==512,"load map ABI");
typedef struct {
 UINT64 Magic,Version,Size,State,FirstFailure,FailedAt,Flags,FinalStatus;
 UINT64 ParentHandle,MediaController,BootServices,TimerProtocol;
 UINT64 ExpectedBytes,ExpectedCrc,ExpectedSizeOfImage;
 UINT64 ParentProtocolStatus,MediaPathStatus,FilesystemStatus,OpenVolumeStatus;
 UINT64 FileOpenStatus,FileInfoStatus,FileBytes,FileAttributes;
 UINT64 FileReadStatus,FileReadBytes,FileCrcStatus,FileCrc;
 UINT64 FileCloseStatus,VolumeCloseStatus,TimerBeforeStatus,TimerBeforePeriod;
 UINT64 LoadStatus,LoadedHandle,LoadedProtocolStatus,ImageParent,ImageDevice;
 UINT64 ImageBase,ImageSize,ImageCodeType,ImageDataType,ImagePathBytes,ImagePathCrc;
 UINT64 ImageCrcStatus,ImageCrc,ImageEntryRva,ImageEntryAddress,ImageBoundsPass;
 UINT64 UnloadStatus,UnloadedProtocolStatus,UnloadedProtocolPointer;
 UINT64 TimerAfterStatus,TimerAfterPeriod,LoadCalls,UnloadCalls,StartCalls;
 UINT64 FileBufferAddress,FileBufferBytes,FileBufferFreeStatus,PathAddress,PathFreeStatus;
 UINT64 MapCalls,MapFreeFailures,MapGuardFailures,CleanupStatus,CleanupUnloadStatus;
 UINT64 ParentImageBase,ParentImageSize,MediaPathBytes,MediaPathCrc;
 UINT64 FileInfoFreeStatus,FileInfoAllocation,ExpectedPeEntryRva,ExpectedPeAlignment;
 UINT64 ImageDefinedCrc,ImageDefinedBytes,ImageHeadersBytes;
 UINT64 ActualLoadImage,ActualUnloadImage,BlockIoProtocol;
 UINT64 ReservedHeader[128-79];
 // Slot0 reserved for the parent's optional pre-media snapshot. Slot1 is
 // before LoadImage, Slot2 while loaded, Slot3 after real UnloadImage.
 S7P_LOAD_MAP Maps[4];
 UINT64 Reserved[128];
} S7P_LOAD_RECORD;
STATIC_ASSERT(OFFSET_OF(S7P_LOAD_RECORD,Maps)==1024,"load header ABI");
STATIC_ASSERT(sizeof(S7P_LOAD_RECORD)==4096,"load record ABI");
EFI_STATUS EFIAPI S7pWindowsLoadOnly (
 EFI_HANDLE Parent, EFI_HANDLE MediaController, EFI_TIMER_ARCH_PROTOCOL *Timer,
 UINT64 ExpectedFileBytes, UINT32 ExpectedFileCrc32, UINT64 ExpectedSizeOfImage);
// Pure bounds/map/header checks are exported solely for native sanitizer tests.
BOOLEAN S7pLoadOwned(UINT64 Base,UINT64 Bytes);
BOOLEAN S7pLoadMapValidate(S7P_LOAD_MAP *Out,CONST VOID *Map,UINTN Bytes,
 UINTN Stride,UINT32 Version);
BOOLEAN S7pLoadPeValidate(CONST VOID *File,UINTN Bytes,UINT64 ExpectedImage,
 UINT64 *EntryRva,UINT64 *Alignment);
BOOLEAN S7pLoadDefinedCrc(CONST VOID *File,UINTN FileBytes,CONST VOID *Loaded,
 UINT64 ImageSize,UINT32 *Crc,UINT64 *DefinedBytes,UINT64 *HeaderBytes);
UINT32 S7pLoadCrc32(CONST VOID *Data,UINTN Bytes);
#endif

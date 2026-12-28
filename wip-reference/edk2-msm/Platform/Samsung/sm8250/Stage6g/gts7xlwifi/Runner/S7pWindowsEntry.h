/** @file Stage6e Microsoft EFI StartImage observation, private ABI v1.
  Entry transfer, return, failure and EBS boundary are distinct evidence.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_WINDOWS_ENTRY_H
#define S7P_WINDOWS_ENTRY_H
#include <Uefi.h>
#include <Protocol/Timer.h>
#include <Protocol/BlockIo.h>
#define S7P_ENTRY_MAGIC 0x314E455750375354ULL
#define S7P_ENTRY_VERSION 1ULL
#define S7P_ENTRY_RECORD_ADDRESS 0xCF023000ULL
#define S7P_ENTRY_RECORD_SIZE 4096ULL
#define S7P_ENTRY_POOL_BASE 0xC0000000ULL
#define S7P_ENTRY_POOL_END 0xCDFC0000ULL
#define S7P_ENTRY_MAP_MAX 0x100000ULL
#define S7P_ENTRY_PATH L"\\EFI\\BOOT\\BOOTAA64.EFI"
#define S7P_ENTRY_FLAGS_ALL 0x3FFFFFFFULL
enum { S7pEntryEntry=0x300,S7pEntryMedia=0x310,S7pEntryFile=0x320,
 S7pEntryBefore=0x330,S7pEntryImage=0x340,S7pEntryValidated=0x350,
 S7pEntryCrc=0x360,S7pEntryPrepared=0x370,S7pEntryStarting=0x380,
 S7pEntryReturned=0x390,S7pEntryUnloaded=0x3A0,S7pEntryAfter=0x3B0,
 S7pEntryObserved=0x3C0,S7pEntryEbsBoundary=0x3E0,S7pEntryFailed=0x3FF };
typedef struct {
 UINT64 Type,PhysicalStart,VirtualStart,NumberOfPages,Attribute,OriginalIndex;
} S7P_ENTRY_MAP_SAMPLE;
typedef struct {
 UINT64 Status,ProbeStatus,Required,BufferBytes,Actual,Key,Stride,Version;
 UINT64 Count,Crc,ConventionalBytes,LargestConventional,InvalidField;
 UINT64 AllocationAddress,AllocationBytes,Complete;
 S7P_ENTRY_MAP_SAMPLE Samples[8];
} S7P_ENTRY_MAP;
STATIC_ASSERT(sizeof(S7P_ENTRY_MAP)==512,"load map ABI");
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
 UINT64 StartPointer,StartAttempted,StartReturned,StartStatus,EntryPoint,EntryRva;
 UINT64 BeforeStartCounter,AfterStartCounter,ExitDataAddress,ExitDataBytes;
 UINT64 ExitDataCopiedBytes,ExitDataCrc,ExitDataFreeStatus,CoreAutoUnloaded;
 UINT64 PostStartProtocolStatus,PostStartProtocolPointer;
 UINT64 ConOutPointer,StdErrPointer,ConInPointer,SystemTable,SystemTableCrc;
 UINT64 BeforeEbsEvents,ExitEbsEvents,EbsBoundaryStopped,StopReturned;
 UINT64 RuntimeTablePointer,RuntimePointers[14];
 UINT64 StallPointer,MonotonicPointer,WatchdogPointer,ParentStopPointer;
 UINT64 BeforeStartTpl,CleanupEventStatus;
 UINT64 ReservedHeader[3];
 // Slot0 is zero. Slot1 precedes LoadImage; Slot2 is before StartImage;
 // Slot3 follows an ordinary StartImage return and Core auto-unload check.
 S7P_ENTRY_MAP Maps[4];
 UINT8 ExitDataCopy[1024];
} S7P_ENTRY_RECORD;
STATIC_ASSERT(OFFSET_OF(S7P_ENTRY_RECORD,Maps)==1024,"load header ABI");
STATIC_ASSERT(sizeof(S7P_ENTRY_RECORD)==4096,"load record ABI");
typedef VOID (EFIAPI *S7P_ENTRY_STOP)(S7P_ENTRY_RECORD *Record,EFI_STATUS Status);
// Stop MUST NOT return and MUST NOT use any Boot Service or runtime stub.
// Ordinary completion returns the actual Microsoft StartImage status, which
// may be an EFI error even when FirstFailure==0 and State==Observed.
EFI_STATUS EFIAPI S7pWindowsStart (
 EFI_HANDLE Parent, EFI_HANDLE MediaController, EFI_TIMER_ARCH_PROTOCOL *Timer,
 UINT64 ExpectedFileBytes, UINT32 ExpectedFileCrc32, UINT64 ExpectedSizeOfImage,
 S7P_ENTRY_STOP Stop);
// Pure bounds/map/header checks are exported solely for native sanitizer tests.
BOOLEAN S7pEntryOwned(UINT64 Base,UINT64 Bytes);
BOOLEAN S7pEntryMapValidate(S7P_ENTRY_MAP *Out,CONST VOID *Map,UINTN Bytes,
 UINTN Stride,UINT32 Version);
BOOLEAN S7pEntryPeValidate(CONST VOID *File,UINTN Bytes,UINT64 ExpectedImage,
 UINT64 *EntryRva,UINT64 *Alignment);
BOOLEAN S7pEntryDefinedCrc(CONST VOID *File,UINTN FileBytes,CONST VOID *Loaded,
 UINT64 ImageSize,UINT32 *Crc,UINT64 *DefinedBytes,UINT64 *HeaderBytes);
BOOLEAN S7pEntryExitDataBounds(UINT64 Address,UINT64 Bytes,UINT64 *CopyBytes);
UINT32 S7pEntryCrc32(CONST VOID *Data,UINTN Bytes);
#endif

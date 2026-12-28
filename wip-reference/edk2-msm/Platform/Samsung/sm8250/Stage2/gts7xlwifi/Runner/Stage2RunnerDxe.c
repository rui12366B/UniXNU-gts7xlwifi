/** @file
  Explicit driver FV loads and read-only RAM FAT application launch. Never returns to the DXE dispatcher.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage2Common.h"
#include "S7pCounter.h"
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleTextOut.h>
#include <Protocol/HiiDatabase.h>
#include <Protocol/HiiFont.h>
#include <Protocol/HiiString.h>
#include <Protocol/HiiConfigRouting.h>
#include <Protocol/Runtime.h>
#include <Protocol/Metronome.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DiskIo.h>
#include <Protocol/UnicodeCollation.h>

STATIC EFI_GUID mGopFile = {0x3db0addd,0x2a4d,0x4e73,{0xb2,0x15,0x50,0x01,0xc6,0xd3,0x20,0xa9}};
STATIC EFI_GUID mHandoff = {0xf9a701b2,0xfaef,0x4d97,{0x83,0x8d,0x34,0xf2,0xac,0x80,0x11,0x9b}};
STATIC EFI_GUID mHiiFile = {0x348c4d62,0xbfbd,0x4882,{0x9e,0xce,0xc8,0x0b,0xb1,0xc4,0x78,0x3b}};
STATIC EFI_GUID mConsoleFile = {0xcccb0c28,0x4b24,0x11d5,{0x9a,0x5a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
STATIC EFI_GUID mRuntimeFile = {0xb601f8c4,0x43b7,0x4784,{0x95,0xb1,0xf4,0x22,0x6c,0xb4,0x0c,0xee}};
STATIC EFI_GUID mCounterFile = {0x220ca2e5,0xb887,0x4086,{0x91,0xac,0x37,0x3e,0x57,0x3f,0x41,0x13}};
STATIC EFI_GUID mMediaFile = {0x11be53da,0x601c,0x46e9,{0xad,0xc3,0xbf,0x30,0x55,0xda,0xa9,0x51}};
STATIC EFI_GUID mMediaMarker = S7P_RAM_MEDIA_GUID;
STATIC EFI_GUID mEnglishFile = {0xcd3bafb6,0x50fb,0x4fe8,{0x8e,0x4e,0xab,0x74,0xd2,0xc1,0xa6,0x00}};
STATIC EFI_GUID mDiskIoFile = {0x6b38f7b4,0xad98,0x40e9,{0x90,0x93,0xac,0xa2,0xb5,0xa2,0x53,0xc4}};
STATIC EFI_GUID mFatFile = {0x961578fe,0xb6b7,0x44c3,{0xaf,0x35,0x6b,0xc7,0x05,0xcd,0x2b,0x1f}};
STATIC EFI_HANDLE mParentImage;
STATIC EFI_HANDLE mParentFv;
STATIC EFI_DEVICE_PATH_PROTOCOL *mParentFvPath;

STATIC EFI_STATUS LoadFromParentFv (EFI_GUID *File, EFI_MEMORY_TYPE ExpectedCode,
  EFI_HANDLE *Image)
{
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH Node;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_STATUS Status;
  EFI_GUID *LoadedFile;
  *Image = NULL;
  EfiInitializeFwVolDevicepathNode (&Node, File);
  Path = AppendDevicePathNode (mParentFvPath, (EFI_DEVICE_PATH_PROTOCOL *)&Node);
  if (Path == NULL) { return EFI_OUT_OF_RESOURCES; }
  Status = gBS->LoadImage (FALSE, mParentImage, Path, NULL, 0, Image);
  FreePool (Path);
  if (EFI_ERROR (Status)) {
    if (*Image != NULL) { gBS->UnloadImage (*Image); *Image = NULL; }
    return Status;
  }
  Status = gBS->HandleProtocol (*Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (!EFI_ERROR (Status)) {
    if (Loaded == NULL || !IsDevicePathValid (Loaded->FilePath,
        sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH) + END_DEVICE_PATH_LENGTH)) {
      Status = EFI_COMPROMISED_DATA;
    } else {
      LoadedFile = EfiGetNameGuidFromFwVolDevicePathNode (
        (CONST MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Loaded->FilePath);
      if (Loaded->ParentHandle != mParentImage || Loaded->DeviceHandle != mParentFv ||
        LoadedFile == NULL || !CompareGuid (LoadedFile, File) ||
        !IsDevicePathEnd (NextDevicePathNode (Loaded->FilePath)) ||
        Loaded->ImageCodeType != ExpectedCode) {
        Status = EFI_COMPROMISED_DATA;
      }
    }
  }
  if (EFI_ERROR (Status)) { gBS->UnloadImage (*Image); *Image = NULL; }
  return Status;
}

STATIC EFI_STATUS StartDriver (EFI_GUID *File, UINT64 LoadStage,
  UINT64 StartStage, EFI_HANDLE *Image)
{
  EFI_STATUS Status;
  Stage2Publish (LoadStage, EFI_SUCCESS);
  Status = LoadFromParentFv (File, CompareGuid (File, &mRuntimeFile) ? EfiRuntimeServicesCode : EfiBootServicesCode, Image);
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (StartStage, EFI_SUCCESS);
  // StartImage itself frees ExitData when both output arguments are NULL.
  return gBS->StartImage (*Image, NULL, NULL);
}

STATIC EFI_STATUS ConnectAndRead (EFI_HANDLE Controller, EFI_HANDLE Driver,
  EFI_GUID *Protocol, VOID **Interface)
{
  EFI_HANDLE Drivers[2];
  EFI_STATUS Status;
  *Interface = NULL;
  Status = gBS->HandleProtocol (Controller, Protocol, Interface);
  if (!EFI_ERROR (Status) && *Interface != NULL) { return EFI_SUCCESS; }
  Drivers[0] = Driver; Drivers[1] = NULL;
  // DriverImageHandle is a priority list, not an exclusive allow-list. This independent FV
  // contains only the intentionally included GOP/console/DiskIo/FAT bindings. StartImage may
  // already have connected the controller: a repeated ConnectController can
  // return NOT_FOUND in this EDK2 even though the requested protocol is present.
  gBS->ConnectController (Controller, Drivers, NULL, FALSE);
  *Interface = NULL;
  Status = gBS->HandleProtocol (Controller, Protocol, Interface);
  return EFI_ERROR (Status) ? Status : (*Interface == NULL ? EFI_COMPROMISED_DATA : EFI_SUCCESS);
}

STATIC EFI_STATUS PrepareConsole (EFI_HANDLE Controller)
{
  EFI_HANDLE HiiImage, ConsoleImage;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console;
  VOID *Interface;
  EFI_STATUS Status;
  EFI_GUID *Required[] = { &gEfiHiiDatabaseProtocolGuid, &gEfiHiiFontProtocolGuid,
    &gEfiHiiStringProtocolGuid, &gEfiHiiConfigRoutingProtocolGuid };
  UINTN I;
  Status = StartDriver (&mHiiFile, S2_HII_LOAD, S2_HII_START, &HiiImage);
  if (EFI_ERROR (Status)) { return Status; }
  for (I = 0; I < ARRAY_SIZE (Required); I++) {
    Status = gBS->LocateProtocol (Required[I], NULL, &Interface);
    if (EFI_ERROR (Status) || Interface == NULL) {
      return EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    }
  }
  Stage2Publish (S2_HII_READY, EFI_SUCCESS);
  Status = StartDriver (&mConsoleFile, S2_CONSOLE_LOAD, S2_CONSOLE_START, &ConsoleImage);
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (S2_CONSOLE_CONNECT, EFI_SUCCESS);
  Status = ConnectAndRead (Controller, ConsoleImage,
    &gEfiSimpleTextOutProtocolGuid, (VOID **)&Console);
  if (EFI_ERROR (Status) || Console == NULL) {
    return EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
  }
  Status = Console->SetMode (Console, 0);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Console->SetAttribute (Console, EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK));
  if (EFI_ERROR (Status)) { return Status; }
  Status = Console->ClearScreen (Console);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Console->EnableCursor (Console, FALSE);
  if (EFI_ERROR (Status)) { return Status; }
  gST->ConsoleOutHandle = Controller; gST->ConOut = Console;
  gST->StandardErrorHandle = Controller; gST->StdErr = Console;
  Status = Stage2RecomputeTableCrc (&gST->Hdr, sizeof (*gST));
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage2RecomputeTableCrc (&gBS->Hdr, sizeof (*gBS));
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage2RecomputeTableCrc (&gRT->Hdr, sizeof (*gRT));
  if (EFI_ERROR (Status)) { return Status; }
  Status = Console->TestString (Console, L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 :+-/;");
  if (Status != EFI_SUCCESS) { return EFI_ERROR (Status) ? Status : EFI_UNSUPPORTED; }
  Status = Stage2ConsoleWrite (Console, L"STAGE2: GOP + CONOUT READY\r\n");
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (S2_CONSOLE_READY, EFI_SUCCESS);
  return EFI_SUCCESS;

}

STATIC EFI_STATUS PrepareRuntimeAndCounter (VOID)
{
  EFI_HANDLE Image;
  EFI_RUNTIME_ARCH_PROTOCOL *Runtime;
  EFI_METRONOME_ARCH_PROTOCOL *Metronome;
  S7P_COUNTER_PROTOCOL *Counter;
  EFI_GUID CounterGuid = S7P_COUNTER_PROTOCOL_GUID;
  EFI_STATUS Status;
  UINT32 Crc = 0;
  UINT64 Count;
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  Status = StartDriver (&mRuntimeFile, S2_RUNTIME_LOAD, S2_RUNTIME_START, &Image);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateProtocol (&gEfiRuntimeArchProtocolGuid, NULL, (VOID **)&Runtime);
  if (EFI_ERROR (Status) || Runtime == NULL) { return EFI_NOT_FOUND; }
  Status = gBS->CalculateCrc32 ("123456789", 9, &Crc);
  R->CrcVector = Crc; R->RuntimeStatus = Status;
  if (EFI_ERROR (Status) || Crc != 0xCBF43926U) { return EFI_CRC_ERROR; }
  Status = Stage2RecomputeTableCrc (&gBS->Hdr, sizeof (*gBS));
  if (!EFI_ERROR (Status)) { Status = Stage2RecomputeTableCrc (&gRT->Hdr, sizeof (*gRT)); }
  if (!EFI_ERROR (Status)) { Status = Stage2RecomputeTableCrc (&gST->Hdr, sizeof (*gST)); }
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (S2_RUNTIME_READY, EFI_SUCCESS);
  Status = StartDriver (&mCounterFile, S2_COUNTER_LOAD, S2_COUNTER_START, &Image);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateProtocol (&gEfiMetronomeArchProtocolGuid, NULL, (VOID **)&Metronome);
  if (EFI_ERROR (Status) || Metronome == NULL || Metronome->WaitForTick == NULL ||
      Metronome->TickPeriod != 100) { return EFI_COMPROMISED_DATA; }
  Status = gBS->LocateProtocol (&CounterGuid, NULL, (VOID **)&Counter);
  if (EFI_ERROR (Status) || Counter == NULL || Counter->ReadCounter == NULL ||
      Counter->Revision != S7P_COUNTER_REVISION ||
      Counter->Frequency < S7P_COUNTER_MIN_FREQUENCY || Counter->Frequency > S7P_COUNTER_MAX_FREQUENCY ||
      Counter->Record != (CONST volatile S7P_COUNTER_RECORD *)(UINTN)S7P_COUNTER_RECORD_ADDRESS) {
    return EFI_COMPROMISED_DATA;
  }
  if (Counter->Record->Magic != S7P_COUNTER_RECORD_MAGIC || Counter->Record->Version != 1 ||
      Counter->Record->Size != sizeof (S7P_COUNTER_RECORD) || Counter->Record->Installed != 1 ||
      Counter->Record->Frequency != Counter->Frequency || Counter->Record->Status != EFI_SUCCESS ||
      Counter->Record->Stage != S7pCounterReady || Counter->Record->Failures != 0 ||
      (Counter->Record->CurrentEl != 1 && Counter->Record->CurrentEl != 2)) {
    return EFI_COMPROMISED_DATA;
  }
  Status = Counter->ReadCounter (Counter, &Count);
  if (EFI_ERROR (Status)) { return Status; }
  R->CounterFrequency = Counter->Frequency;
  // CounterKind is copied from the provider's documented record by the app.
  Stage2Publish (S2_COUNTER_READY, EFI_SUCCESS);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS PrepareRamFilesystem (EFI_HANDLE *Controller)
{
  EFI_HANDLE MediaImage, EnglishImage, DiskImage, FatImage, *Handles;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
  EFI_DISK_IO_PROTOCOL *Disk;
  S7P_RAM_MEDIA_INFO *Info;
  VOID *Collation;
  UINTN Count;
  EFI_STATUS Status;
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  Status = StartDriver (&mMediaFile, S2_MEDIA_LOAD, S2_MEDIA_START, &MediaImage);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateHandleBuffer (ByProtocol, &mMediaMarker, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { return Status; }
  if (Count != 1) { FreePool (Handles); return EFI_COMPROMISED_DATA; }
  *Controller = Handles[0]; FreePool (Handles);
  Status = Stage2ValidateMedia (*Controller, &Info);
  if (EFI_ERROR (Status)) { return Status; }
  R->MediaHandle = (UINTN)*Controller; R->MediaReadOnly = 1;
  R->MediaBytes = Info->ByteSize; R->MediaCrc = Info->ImageCrc32;
  Stage2Publish (S2_MEDIA_READY, EFI_SUCCESS);
  Status = StartDriver (&mEnglishFile, S2_ENGLISH_LOAD, S2_ENGLISH_START, &EnglishImage);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateProtocol (&gEfiUnicodeCollation2ProtocolGuid, NULL, &Collation);
  if (EFI_ERROR (Status) || Collation == NULL) { return EFI_NOT_FOUND; }
  Status = StartDriver (&mDiskIoFile, S2_DISKIO_LOAD, S2_DISKIO_START, &DiskImage);
  if (EFI_ERROR (Status)) { return Status; }
  Status = ConnectAndRead (*Controller, DiskImage, &gEfiDiskIoProtocolGuid, (VOID **)&Disk);
  if (EFI_ERROR (Status)) { return Status; }
  Status = StartDriver (&mFatFile, S2_FAT_LOAD, S2_FAT_START, &FatImage);
  if (EFI_ERROR (Status)) { return Status; }
  Status = ConnectAndRead (*Controller, FatImage, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status) || Fs == NULL || Fs->OpenVolume == NULL) { return EFI_NOT_FOUND; }
  Stage2Publish (S2_FILESYSTEM_READY, EFI_SUCCESS);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS LoadFilesystemApp (EFI_HANDLE Controller, EFI_HANDLE *Image)
{
  EFI_DEVICE_PATH_PROTOCOL *Path;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_STATUS Status;
  *Image = NULL;
  Path = FileDevicePath (Controller, S7P_APP_PATH);
  if (Path == NULL) { return EFI_OUT_OF_RESOURCES; }
  Status = gBS->LoadImage (FALSE, mParentImage, Path, NULL, 0, Image);
  FreePool (Path);
  if (EFI_ERROR (Status)) {
    if (*Image != NULL) { gBS->UnloadImage (*Image); *Image = NULL; }
    return Status;
  }
  Status = gBS->HandleProtocol (*Image, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (!EFI_ERROR (Status)) {
    if (Loaded == NULL || Loaded->ParentHandle != mParentImage ||
        Loaded->DeviceHandle != Controller || Loaded->ImageCodeType != EfiLoaderCode) {
      Status = EFI_COMPROMISED_DATA;
    } else { Status = Stage2ValidateAppPath (Loaded->FilePath); }
  }
  if (EFI_ERROR (Status)) { gBS->UnloadImage (*Image); *Image = NULL; }
  return Status;
}

EFI_STATUS EFIAPI Stage2RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_LOADED_IMAGE_PROTOCOL *Self;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
  EFI_HANDLE GopImage, *Handles = NULL, Controller, MediaController, AppImage;
  EFI_STATUS Status;
  UINTN Count, ExitSize = 0;
  CHAR16 *ExitData = NULL;
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  (VOID)SystemTable;
  ZeroMem ((VOID *)(UINTN)R, sizeof (*R));
  R->Version = S7P_STAGE2_RECORD_VERSION; R->Size = sizeof (*R);
  R->RunnerHandle = (UINTN)ImageHandle;
  R->ConsoleStatus = EFI_NOT_STARTED; R->RuntimeStatus = EFI_NOT_STARTED;
  Stage2Publish (S2_ENTERED, EFI_SUCCESS);
  mParentImage = ImageHandle;
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Self);
  if (EFI_ERROR (Status) || Self == NULL) { Stage2Stop (Gop, EFI_NOT_FOUND); }
  mParentFv = Self->DeviceHandle;
  Status = gBS->HandleProtocol (mParentFv, &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Fv);
  if (EFI_ERROR (Status) || Fv == NULL) { Stage2Stop (Gop, EFI_NOT_FOUND); }
  Status = gBS->HandleProtocol (mParentFv, &gEfiDevicePathProtocolGuid, (VOID **)&mParentFvPath);
  if (EFI_ERROR (Status) || mParentFvPath == NULL ||
      !IsDevicePathValid (mParentFvPath, 4096)) { Stage2Stop (Gop, EFI_COMPROMISED_DATA); }
  R->FvHandle = (UINTN)mParentFv;
  Status = StartDriver (&mGopFile, S2_GOP_LOAD, S2_GOP_START, &GopImage);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Status = gBS->LocateHandleBuffer (ByProtocol, &mHandoff, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  if (Count != 1) { FreePool (Handles); Stage2Stop (Gop, EFI_COMPROMISED_DATA); }
  Controller = Handles[0]; FreePool (Handles);
  Stage2Publish (S2_GOP_CONNECT, EFI_SUCCESS);
  Status = ConnectAndRead (Controller, GopImage, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  if (EFI_ERROR (Status)) { Stage2Stop (NULL, Status); }
  Status = Stage2ValidateGop (Gop);
  if (EFI_ERROR (Status)) { Stage2Stop (NULL, Status); }
  R->GopHandle = (UINTN)Controller;
  Stage2Publish (S2_GOP_READY, EFI_SUCCESS);
  Status = Stage2DrawText (Gop, 96, "STAGE2: STARTING SERVICE TESTS", 255, 220, 80);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Status = PrepareRuntimeAndCounter ();
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Status = PrepareConsole (Controller); R->ConsoleStatus = Status;
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Status = Stage2DrawText (Gop, 96, "STAGE2: READ ONLY RAM FAT", 80, 220, 255);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Status = PrepareRamFilesystem (&MediaController);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  // Real RuntimeDxe CRC service is installed; recalculate after all table changes.
  Status = Stage2RecomputeTableCrc (&gST->Hdr, sizeof (*gST));
  if (!EFI_ERROR (Status)) { Status = Stage2RecomputeTableCrc (&gBS->Hdr, sizeof (*gBS)); }
  if (!EFI_ERROR (Status)) { Status = Stage2RecomputeTableCrc (&gRT->Hdr, sizeof (*gRT)); }
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Stage2Publish (S2_APP_LOAD, EFI_SUCCESS);
  Status = LoadFilesystemApp (MediaController, &AppImage);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  R->AppHandle = (UINTN)AppImage;
  Stage2Publish (S2_APP_START, EFI_SUCCESS);
  Status = gBS->StartImage (AppImage, &ExitSize, &ExitData);
  if (ExitData != NULL) { FreePool (ExitData); }
  if (EFI_ERROR (Status) || R->AppEntered != 1 || R->AppCompleted != 1) {
    if (R->FailureStage == 0) { R->FailureStage = R->Stage; }
  }
  R->AppReturned = 1;
  Stage2Publish (S2_APP_RETURNED, Status);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  if (R->AppEntered != 1 || R->AppCompleted != 1 || R->FilePathValid != 1 ||
      R->MediaReadOnly != 1 || R->MarkerCrc != S7P_MARKER_CRC ||
      R->Stall1Delta == 0 || R->Stall10Delta == 0) { Stage2Stop (Gop, EFI_COMPROMISED_DATA); }
  Status = Stage2ConsoleWrite (gST->ConOut, L"STAGE2 FILE APP RETURNED: PASS\r\n");
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Status = Stage2DrawText (Gop, 528, "APP RETURNED: PASS", 64, 255, 96);
  if (EFI_ERROR (Status)) { Stage2Stop (Gop, Status); }
  Stage2Stop (Gop, EFI_SUCCESS);
  return EFI_ABORTED;
}

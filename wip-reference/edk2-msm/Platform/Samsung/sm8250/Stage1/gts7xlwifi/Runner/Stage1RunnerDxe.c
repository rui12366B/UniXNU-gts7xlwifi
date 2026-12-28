/** @file
  Explicit FV-only diagnostic sequence. Never returns to the DXE dispatcher.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage1Common.h"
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

#ifndef STAGE1_ENABLE_CONOUT
#define STAGE1_ENABLE_CONOUT  1
#endif

STATIC EFI_GUID mGopFile = {0x3db0addd,0x2a4d,0x4e73,{0xb2,0x15,0x50,0x01,0xc6,0xd3,0x20,0xa9}};
STATIC EFI_GUID mHandoff = {0xf9a701b2,0xfaef,0x4d97,{0x83,0x8d,0x34,0xf2,0xac,0x80,0x11,0x9b}};
#if STAGE1_ENABLE_CONOUT
STATIC EFI_GUID mHiiFile = {0x348c4d62,0xbfbd,0x4882,{0x9e,0xce,0xc8,0x0b,0xb1,0xc4,0x78,0x3b}};
STATIC EFI_GUID mConsoleFile = {0xcccb0c28,0x4b24,0x11d5,{0x9a,0x5a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};
#endif
STATIC EFI_GUID mAppFile = {0xe683b83b,0x952a,0x40f0,{0xbc,0x98,0x67,0x06,0xc2,0x18,0xdd,0x78}};
STATIC EFI_HANDLE mParentImage;
STATIC EFI_HANDLE mParentFv;
STATIC EFI_DEVICE_PATH_PROTOCOL *mParentFvPath;

STATIC EFI_STATUS LoadFromParentFv (EFI_GUID *File, BOOLEAN Application,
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
        Loaded->ImageCodeType != (Application ? EfiLoaderCode : EfiBootServicesCode)) {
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
  Stage1Publish (LoadStage, EFI_SUCCESS);
  Status = LoadFromParentFv (File, FALSE, Image);
  if (EFI_ERROR (Status)) { return Status; }
  Stage1Publish (StartStage, EFI_SUCCESS);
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
  // DriverImageHandle is a priority list, not an exclusive allow-list. This FV
  // contains only our GOP binding and GraphicsConsole binding. StartImage may
  // already have connected the controller: a repeated ConnectController can
  // return NOT_FOUND in this EDK2 even though the requested protocol is present.
  gBS->ConnectController (Controller, Drivers, NULL, FALSE);
  *Interface = NULL;
  Status = gBS->HandleProtocol (Controller, Protocol, Interface);
  return EFI_ERROR (Status) ? Status : (*Interface == NULL ? EFI_COMPROMISED_DATA : EFI_SUCCESS);
}

#if STAGE1_ENABLE_CONOUT
STATIC EFI_STATUS RecomputeTableCrc (EFI_TABLE_HEADER *Hdr, UINTN MaximumSize)
{
  if (Hdr == NULL || Hdr->HeaderSize < sizeof (*Hdr) ||
      Hdr->HeaderSize > MaximumSize) { return EFI_COMPROMISED_DATA; }
  Hdr->CRC32 = 0;
  Hdr->CRC32 = CalculateCrc32 (Hdr, Hdr->HeaderSize);
  return EFI_SUCCESS;
}
#endif

STATIC EFI_STATUS PrepareConsole (EFI_HANDLE Controller)
{
#if STAGE1_ENABLE_CONOUT
  EFI_HANDLE HiiImage, ConsoleImage;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console;
  VOID *Interface;
  EFI_STATUS Status;
  EFI_GUID *Required[] = { &gEfiHiiDatabaseProtocolGuid, &gEfiHiiFontProtocolGuid,
    &gEfiHiiStringProtocolGuid, &gEfiHiiConfigRoutingProtocolGuid };
  UINTN I;
  Status = StartDriver (&mHiiFile, S1_HII_LOAD, S1_HII_START, &HiiImage);
  if (EFI_ERROR (Status)) { return Status; }
  for (I = 0; I < ARRAY_SIZE (Required); I++) {
    Status = gBS->LocateProtocol (Required[I], NULL, &Interface);
    if (EFI_ERROR (Status) || Interface == NULL) {
      return EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    }
  }
  Stage1Publish (S1_HII_READY, EFI_SUCCESS);
  Status = StartDriver (&mConsoleFile, S1_CONSOLE_LOAD, S1_CONSOLE_START, &ConsoleImage);
  if (EFI_ERROR (Status)) { return Status; }
  Stage1Publish (S1_CONSOLE_CONNECT, EFI_SUCCESS);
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
  Status = RecomputeTableCrc (&gST->Hdr, sizeof (*gST));
  if (EFI_ERROR (Status)) { return Status; }
  Status = RecomputeTableCrc (&gBS->Hdr, sizeof (*gBS));
  if (EFI_ERROR (Status)) { return Status; }
  Status = RecomputeTableCrc (&gRT->Hdr, sizeof (*gRT));
  if (EFI_ERROR (Status)) { return Status; }
  Status = Console->TestString (Console, L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 :+-/;");
  if (Status != EFI_SUCCESS) { return EFI_ERROR (Status) ? Status : EFI_UNSUPPORTED; }
  Status = Stage1ConsoleWrite (Console, L"STAGE1: GOP + CONOUT READY\r\n");
  if (EFI_ERROR (Status)) { return Status; }
  Stage1Publish (S1_CONSOLE_READY, EFI_SUCCESS);
  return EFI_SUCCESS;
#else
  (VOID)Controller;
  return EFI_UNSUPPORTED;
#endif
}

EFI_STATUS EFIAPI Stage1RunnerEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_LOADED_IMAGE_PROTOCOL *Self;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
  EFI_HANDLE GopImage, *Handles = NULL, Controller, AppImage;
  EFI_STATUS Status;
  UINTN Count, ExitSize = 0;
  CHAR16 *ExitData = NULL;
  volatile S7P_STAGE1_RECORD *R = Stage1Record ();
  (VOID)SystemTable;
  STATIC_ASSERT (sizeof (*R) <= 0x100, "Stage1 record exceeds assigned slot");
  ZeroMem ((VOID *)(UINTN)R, sizeof (*R));
  R->Version = S7P_STAGE1_RECORD_VERSION; R->Size = sizeof (*R);
  R->RunnerHandle = (UINTN)ImageHandle;
  R->ConsoleStatus = EFI_NOT_STARTED;
  Stage1Publish (S1_ENTERED, EFI_SUCCESS);
  mParentImage = ImageHandle;
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Self);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  mParentFv = Self->DeviceHandle;
  Status = gBS->HandleProtocol (mParentFv, &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Fv);
  if (EFI_ERROR (Status) || Fv == NULL) { Stage1Stop (Gop, EFI_NOT_FOUND); }
  Status = gBS->HandleProtocol (mParentFv, &gEfiDevicePathProtocolGuid, (VOID **)&mParentFvPath);
  if (EFI_ERROR (Status) || mParentFvPath == NULL ||
      !IsDevicePathValid (mParentFvPath, 4096)) { Stage1Stop (Gop, EFI_COMPROMISED_DATA); }
  R->FvHandle = (UINTN)mParentFv;
  Status = StartDriver (&mGopFile, S1_GOP_LOAD, S1_GOP_START, &GopImage);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  Status = gBS->LocateHandleBuffer (ByProtocol, &mHandoff, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  if (Count != 1) { FreePool (Handles); Stage1Stop (Gop, EFI_COMPROMISED_DATA); }
  Controller = Handles[0]; FreePool (Handles);
  Stage1Publish (S1_GOP_CONNECT, EFI_SUCCESS);
  Status = ConnectAndRead (Controller, GopImage,
    &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  if (EFI_ERROR (Status)) { Stage1Stop (NULL, Status); }
  Status = Stage1ValidateGop (Gop);
  if (EFI_ERROR (Status)) { Stage1Stop (NULL, Status); }
  R->GopHandle = (UINTN)Controller;
  Stage1Publish (S1_GOP_READY, EFI_SUCCESS);
  Status = PrepareConsole (Controller);
  R->ConsoleStatus = Status;
#if STAGE1_ENABLE_CONOUT
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
#endif
  Status = Stage1DrawText (Gop, 96, "STAGE1 RUNNER: GOP READY", 80, 220, 255);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  Stage1Publish (S1_APP_LOAD, EFI_SUCCESS);
  Status = LoadFromParentFv (&mAppFile, TRUE, &AppImage);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  R->AppHandle = (UINTN)AppImage;
  Stage1Publish (S1_APP_START, EFI_SUCCESS);
  Status = gBS->StartImage (AppImage, &ExitSize, &ExitData);
  if (ExitData != NULL) { FreePool (ExitData); }
  // An application is already unloaded after StartImage returns.
  if (EFI_ERROR (Status) || R->AppEntered != 1 || R->AppCompleted != 1) {
    R->FailureStage = R->Stage;
  }
  R->AppReturned = 1;
  Stage1Publish (S1_APP_RETURNED, Status);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  if (R->AppEntered != 1 || R->AppCompleted != 1) { Stage1Stop (Gop, EFI_COMPROMISED_DATA); }
#if STAGE1_ENABLE_CONOUT
  Status = Stage1ConsoleWrite (gST->ConOut, L"APP RETURNED: PASS\r\n");
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
#endif
  Status = Stage1DrawText (Gop, 528, "APP RETURNED: PASS", 64, 255, 96);
  if (EFI_ERROR (Status)) { Stage1Stop (Gop, Status); }
  Stage1Stop (Gop, EFI_SUCCESS);
  return EFI_ABORTED; // Unreachable; never hand control back to absent BDS.
}

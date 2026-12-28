// SPDX-License-Identifier: BSD-2-Clause-Patent
// Software-created virtual controller: only the image's own parent FV is read.
#include "S7pRamMedia.h"
#include <Pi/PiMultiPhase.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC S7P_RAM_MEDIA_CONTEXT *mContext;
STATIC EFI_GUID mRawGuid = S7P_RAM_MEDIA_RAW_GUID;
STATIC EFI_GUID mMarkerGuid = S7P_RAM_MEDIA_INFO_GUID;

EFI_STATUS EFIAPI S7pRamMediaEntry(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv;
  S7P_RAM_MEDIA_CONTEXT *C = NULL;
  VOID *Raw = NULL;
  VOID *Owned = NULL;
  UINTN RawSize = 0;
  UINT32 Authentication = 0;
  EFI_STATUS Status;
  (VOID)SystemTable;
  if (mContext != NULL) { return EFI_ALREADY_STARTED; }
  Status = gBS->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (EFI_ERROR(Status)) { return Status; }
  if (Loaded == NULL || Loaded->DeviceHandle == NULL) { return EFI_UNSUPPORTED; }
  Status = gBS->HandleProtocol(Loaded->DeviceHandle, &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Fv);
  if (EFI_ERROR(Status)) { return Status; }
  Status = Fv->ReadSection(Fv, &mRawGuid, EFI_SECTION_RAW, 0, &Raw, &RawSize, &Authentication);
  if (EFI_ERROR(Status)) { goto Done; }
  if ((Authentication & EFI_AUTH_STATUS_TEST_FAILED) != 0) { Status = EFI_SECURITY_VIOLATION; goto Done; }
  Status = S7pRamMediaValidateImage(Raw, RawSize);
  if (EFI_ERROR(Status)) { goto Done; }
  C = AllocateZeroPool(sizeof(*C));
  if (C == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  Owned = AllocatePages(EFI_SIZE_TO_PAGES(S7P_RAM_MEDIA_BYTES));
  if (Owned == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  CopyMem(Owned, Raw, S7P_RAM_MEDIA_BYTES);
  FreePool(Raw); Raw = NULL;
  Status = S7pRamMediaInitialize(C, Owned, S7P_RAM_MEDIA_BYTES);
  if (EFI_ERROR(Status)) { goto Done; }
  Status = gBS->InstallMultipleProtocolInterfaces(&C->Handle,
    &gEfiBlockIoProtocolGuid, &C->BlockIo,
    &gEfiDevicePathProtocolGuid, &C->DevicePath,
    &mMarkerGuid, &C->Info, NULL);
  if (EFI_ERROR(Status)) { goto Done; }
  // Boot-service resident. There is deliberately no Unload callback while FAT
  // and DiskIo may hold protocol opens into this controller/backing allocation.
  mContext = C;
  return EFI_SUCCESS;
Done:
  if (Raw != NULL) { FreePool(Raw); }
  if (Owned != NULL) { FreePages(Owned, EFI_SIZE_TO_PAGES(S7P_RAM_MEDIA_BYTES)); }
  if (C != NULL) { FreePool(C); }
  return Status;
}

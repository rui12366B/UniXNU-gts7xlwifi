/** Observe the existing Core dispatcher INIT_BEGIN/END only.
 * Never changes a driver entry, return value, dispatch order, StartImage or EBS.
 * RETURN means CoreStartImage returned; its EFI_STATUS is not present here.
 * SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/DevicePath.h>
#include "S7pInitProgress.h"
#include "../EarlyProgress/S7pEarlyProgress.h"

typedef struct { EFI_GUID Guid; CONST CHAR8 *Name; } IMAGE_NAME;
#include "image-names.inc"
STATIC BOOLEAN mInObserver;

VOID S7pReportInitProgress (EFI_STATUS_CODE_TYPE Type, EFI_STATUS_CODE_VALUE Value,
                           CONST VOID *ExtendedData, UINTN ExtendedDataSize) {
  EFI_HANDLE Image; EFI_STATUS Status;
  EFI_LOADED_IMAGE_PROTOCOL *Loaded=NULL;
  EFI_DEVICE_PATH_PROTOCOL *Path; EFI_GUID Guid;
  CHAR8 Identity[64], Detail[64]; CONST CHAR8 *Name="UNKNOWN IMAGE";
  CONST CHAR8 *Phase; UINTN I;
  if (mInObserver || Type!=EFI_PROGRESS_CODE || ExtendedData==NULL ||
      ExtendedDataSize!=sizeof(EFI_HANDLE) ||
      (Value!=(EFI_SOFTWARE_DXE_CORE|EFI_SW_PC_INIT_BEGIN) &&
       Value!=(EFI_SOFTWARE_DXE_CORE|EFI_SW_PC_INIT_END))) return;
  mInObserver=TRUE;
  // Core passes &DriverEntry->ImageHandle. Copy, do not assume pointer alignment.
  CopyMem(&Image,ExtendedData,sizeof(Image));
  Phase=Value==(EFI_SOFTWARE_DXE_CORE|EFI_SW_PC_INIT_BEGIN)?"DXE BEGIN":"DXE RETURN";
  AsciiSPrint(Identity,sizeof(Identity),"FV GUID UNKNOWN");
  AsciiSPrint(Detail,sizeof(Detail),"HANDLE %016lx",(UINT64)(UINTN)Image);
  if (Image!=NULL && gBS!=NULL && gBS->OpenProtocol!=NULL) {
    // GET_PROTOCOL with no agent is a genuine read of the protocol interface.
    // Pinned CoreOpenProtocol exits at ImageHandle==NULL before creating an
    // OPEN_PROTOCOL_DATA allocation. HandleProtocol would supply Core's agent
    // and record/increment an open, so use this narrower actual service.
    Status=gBS->OpenProtocol(Image,&gEfiLoadedImageProtocolGuid,(VOID **)&Loaded,
                            NULL,NULL,EFI_OPEN_PROTOCOL_GET_PROTOCOL);
    if (!EFI_ERROR(Status) && Loaded!=NULL && Loaded->FilePath!=NULL) {
      Path=Loaded->FilePath;
      // Core trims the FV handle's prefix before duplicating Info.FilePath.
      // Only accept the first exact 20-byte FV-file node; do not scan arbitrary
      // paths or guess identities when this expected source is unavailable.
      if (Path->Type==MEDIA_DEVICE_PATH && Path->SubType==MEDIA_PIWG_FW_FILE_DP &&
          Path->Length[0]==sizeof(MEDIA_FW_VOL_FILEPATH_DEVICE_PATH) && Path->Length[1]==0) {
        CopyMem(&Guid,(CONST UINT8 *)Path+sizeof(*Path),sizeof(Guid));
        AsciiSPrint(Identity,sizeof(Identity),"FV %g",&Guid);
        for (I=0;I<ARRAY_SIZE(mImageNames);I++) if (CompareGuid(&Guid,&mImageNames[I].Guid)) {
          Name=mImageNames[I].Name; break;
        }
      }
    }
  }
  S7pEarlyProgressShow(Phase,Name,Identity,Detail);
  mInObserver=FALSE;
}

/** Fixed-board GOP controller + Driver Binding. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pGop.h"
#include <Guid/EventGroup.h>
#include <Protocol/DevicePath.h>
#include <Protocol/DriverBinding.h>
#include <Library/ArmLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC EFI_GUID mHandoffGuid = {
  0xf9a701b2,0xfaef,0x4d97,{0x83,0x8d,0x34,0xf2,0xac,0x80,0x11,0x9b}
};
STATIC struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath = {
  { { HARDWARE_DEVICE_PATH, HW_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 } },
    { 0xf9a701b2,0xfaef,0x4d97,{0x83,0x8d,0x34,0xf2,0xac,0x80,0x11,0x9b} } },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { 4, 0 } }
};
STATIC UINT32 mHandoff = 0x53374750; // Private I/O abstraction identity, not OS data.
STATIC EFI_HANDLE mController;
STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL *mGop;
STATIC EFI_EVENT mExitEvent;
STATIC EFI_DRIVER_BINDING_PROTOCOL mBinding;

STATIC VOID EFIAPI ExitBootServices (EFI_EVENT Event, VOID *Context)
{
  (VOID)Event; (VOID)Context;
  S7pGopPublishFrame (); // No panel shutdown, mode switch, or register access.
}

STATIC EFI_STATUS Claim (EFI_DRIVER_BINDING_PROTOCOL *This, EFI_HANDLE Controller)
{
  EFI_STATUS Status;
  VOID *Interface = NULL;
  if (This != &mBinding || Controller != mController) return EFI_UNSUPPORTED;
  Status = gBS->OpenProtocol (Controller, &mHandoffGuid, &Interface,
    This->DriverBindingHandle, Controller, EFI_OPEN_PROTOCOL_BY_DRIVER);
  if (EFI_ERROR (Status)) return Status;
  if (Interface != &mHandoff) {
    gBS->CloseProtocol (Controller, &mHandoffGuid, This->DriverBindingHandle, Controller);
    return EFI_UNSUPPORTED;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI Supported (EFI_DRIVER_BINDING_PROTOCOL *This,
  EFI_HANDLE Controller, EFI_DEVICE_PATH_PROTOCOL *Remaining)
{
  EFI_STATUS Status;
  (VOID)Remaining; // Device driver, no child handles.
  Status = Claim (This, Controller);
  if (!EFI_ERROR (Status))
    gBS->CloseProtocol (Controller, &mHandoffGuid, This->DriverBindingHandle, Controller);
  return Status; // No hardware access in Supported().
}

STATIC EFI_STATUS EFIAPI Start (EFI_DRIVER_BINDING_PROTOCOL *This,
  EFI_HANDLE Controller, EFI_DEVICE_PATH_PROTOCOL *Remaining)
{
  volatile CONST UINT32 *Words = (volatile CONST UINT32 *)(UINTN)S7P_GOP_COOKIE_ADDRESS;
  S7P_GOP_COOKIE Cookie;
  EFI_STATUS Status;
  (VOID)Remaining;
  Status = Claim (This, Controller);
  if (EFI_ERROR (Status)) return Status;
  Cookie.Flags = Words[0]; Cookie.Base = Words[1];
  Cookie.Reserved = Words[2]; Cookie.Magic = Words[3];
  ArmDataSynchronizationBarrier ();
  Status = S7pGopValidateCookie (&Cookie);
  if (EFI_ERROR (Status)) goto CloseClaim;
  Status = S7pGopInitialize ((VOID *)(UINTN)S7P_GOP_BASE, &mGop);
  if (EFI_ERROR (Status)) goto CloseClaim;
  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, ExitBootServices,
    NULL, &gEfiEventExitBootServicesGuid, &mExitEvent);
  if (EFI_ERROR (Status)) goto ReleaseEngine;
  Status = gBS->InstallMultipleProtocolInterfaces (&Controller,
    &gEfiGraphicsOutputProtocolGuid, mGop, NULL);
  if (!EFI_ERROR (Status)) return EFI_SUCCESS;
  gBS->CloseEvent (mExitEvent); mExitEvent = NULL;
ReleaseEngine:
  S7pGopUninitialize (); mGop = NULL;
CloseClaim:
  gBS->CloseProtocol (Controller, &mHandoffGuid, This->DriverBindingHandle, Controller);
  return Status;
}

STATIC EFI_STATUS EFIAPI Stop (EFI_DRIVER_BINDING_PROTOCOL *This,
  EFI_HANDLE Controller, UINTN Children, EFI_HANDLE *ChildBuffer)
{
  EFI_STATUS Status;
  (VOID)ChildBuffer;
  if (This != &mBinding || Controller != mController || Children != 0 || mGop == NULL)
    return EFI_INVALID_PARAMETER;
  Status = gBS->UninstallMultipleProtocolInterfaces (Controller,
    &gEfiGraphicsOutputProtocolGuid, mGop, NULL);
  if (EFI_ERROR (Status)) return Status; // Consumers must disconnect first.
  if (mExitEvent != NULL) gBS->CloseEvent (mExitEvent);
  mExitEvent = NULL;
  S7pGopUninitialize (); mGop = NULL;
  return gBS->CloseProtocol (Controller, &mHandoffGuid,
    This->DriverBindingHandle, Controller);
}

STATIC EFI_DRIVER_BINDING_PROTOCOL mBinding = {
  Supported, Start, Stop, 0x10, NULL, NULL
};

EFI_STATUS EFIAPI S7pGopEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_STATUS Status;
  (VOID)SystemTable;
  if (mController != NULL) return EFI_ALREADY_STARTED;
  mBinding.ImageHandle = ImageHandle;
  mBinding.DriverBindingHandle = ImageHandle;
  Status = gBS->InstallMultipleProtocolInterfaces (&mController,
    &gEfiDevicePathProtocolGuid, &mPath, &mHandoffGuid, &mHandoff, NULL);
  if (EFI_ERROR (Status)) return Status;
  Status = gBS->InstallMultipleProtocolInterfaces (&mBinding.DriverBindingHandle,
    &gEfiDriverBindingProtocolGuid, &mBinding, NULL);
  if (EFI_ERROR (Status)) {
    gBS->UninstallMultipleProtocolInterfaces (mController,
      &gEfiDevicePathProtocolGuid, &mPath, &mHandoffGuid, &mHandoff, NULL);
    mController = NULL;
  }
  // The runner connects this driver to its vendor controller, then connects
  // GraphicsConsole. This driver never edits ConOut or persistent variables.
  return Status;
}

/** @file
  Real independent EFI application for the Stage-1 Load/Start/Return experiment.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage1Common.h"
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleTextOut.h>

STATIC EFI_STATUS TestBlt (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Info = NULL;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixels[16], Readback[16];
  EFI_STATUS Status;
  UINTN Size = 0, I;
  Status = Gop->QueryMode (Gop, 0, &Size, &Info);
  if (EFI_ERROR (Status)) { return Status; }
  if (Info == NULL || Size < sizeof (*Info) ||
      CompareMem (Info, Gop->Mode->Info, sizeof (*Info)) != 0) {
    if (Info != NULL) { FreePool (Info); }
    return EFI_COMPROMISED_DATA;
  }
  FreePool (Info); Info = NULL; Size = 0;
  Status = Gop->QueryMode (Gop, 1, &Size, &Info);
  if (Info != NULL) { FreePool (Info); }
  if (Status != EFI_INVALID_PARAMETER) { return EFI_COMPROMISED_DATA; }
  if (Gop->SetMode (Gop, 1) != EFI_UNSUPPORTED) { return EFI_COMPROMISED_DATA; }
  for (I = 0; I < 16; I++) {
    Pixels[I].Blue = (UINT8)(I * 11);
    Pixels[I].Green = (UINT8)(I * 13);
    Pixels[I].Red = (UINT8)(I * 17);
    Pixels[I].Reserved = 0;
  }
  Status = Gop->Blt (Gop, Pixels, EfiBltBufferToVideo, 0, 0, 2600, 1600, 4, 4, 16);
  if (EFI_ERROR (Status)) { return Status; }
  ZeroMem (Readback, sizeof (Readback));
  Status = Gop->Blt (Gop, Readback, EfiBltVideoToBltBuffer, 2600, 1600, 0, 0, 4, 4, 16);
  if (EFI_ERROR (Status)) { return Status; }
  if (CompareMem (Pixels, Readback, sizeof (Pixels)) != 0) { return EFI_CRC_ERROR; }
  Status = Gop->Blt (Gop, NULL, EfiBltVideoToVideo, 2600, 1600, 2601, 1601, 4, 4, 0);
  if (EFI_ERROR (Status)) { return Status; }
  ZeroMem (Readback, sizeof (Readback));
  Status = Gop->Blt (Gop, Readback, EfiBltVideoToBltBuffer, 2601, 1601, 0, 0, 4, 4, 16);
  if (EFI_ERROR (Status)) { return Status; }
  if (CompareMem (Pixels, Readback, sizeof (Pixels)) != 0) { return EFI_CRC_ERROR; }
  // No outside-frame pointer is supplied; rejection must occur before access.
  Status = Gop->Blt (Gop, Pixels, EfiBltVideoFill, 0, 0,
    S7P_STAGE1_WIDTH, 0, 1, 1, 0);
  return Status == EFI_INVALID_PARAMETER ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}

STATIC EFI_STATUS TestMemoryMap (VOID)
{
  EFI_MEMORY_DESCRIPTOR *Map = NULL;
  EFI_STATUS Status;
  UINTN Size = 0, Capacity = 0, Key = 0, DescSize = 0, Attempt;
  UINT32 Version = 0;
  volatile S7P_STAGE1_RECORD *R = Stage1Record ();
  for (Attempt = 0; Attempt < 3; Attempt++) {
    Size = Capacity;
    Status = gBS->GetMemoryMap (&Size, Map, &Key, &DescSize, &Version);
    if (Status != EFI_BUFFER_TOO_SMALL) { break; }
    if (Map != NULL) { FreePool (Map); Map = NULL; }
    if (DescSize < sizeof (EFI_MEMORY_DESCRIPTOR) || DescSize > 4096 ||
        Size > 0x100000 - 16 * DescSize) { return EFI_BAD_BUFFER_SIZE; }
    Capacity = Size + 16 * DescSize;
    Map = AllocatePool (Capacity);
    if (Map == NULL) { return EFI_OUT_OF_RESOURCES; }
  }
  if (!EFI_ERROR (Status)) {
    if (Map == NULL || Size > Capacity || DescSize < sizeof (*Map) ||
        Size == 0 || Size % DescSize != 0 || Version != EFI_MEMORY_DESCRIPTOR_VERSION) {
      Status = EFI_COMPROMISED_DATA;
    } else {
      R->MemoryMapBytes = Size;
      R->MemoryDescriptors = Size / DescSize;
      R->DescriptorSize = DescSize;
    }
  }
  if (Map != NULL) { FreePool (Map); }
  return Status;
}

EFI_STATUS EFIAPI Stage1DiagnosticEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE1_RECORD *R = Stage1Record ();
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console;
  EFI_HANDLE Controller;
  EFI_STATUS Status;
  if (SystemTable == NULL || SystemTable->BootServices != gBS ||
      R->Magic != S7P_STAGE1_RECORD_MAGIC || R->Version != S7P_STAGE1_RECORD_VERSION ||
      R->Size != sizeof (*R) || R->AppHandle != (UINTN)ImageHandle ||
      R->Stage != S1_APP_START || R->AppEntered != 0 || R->AppCompleted != 0) {
    return EFI_COMPROMISED_DATA;
  }
  R->AppEntered = 1;
  Stage1Publish (S1_APP_ENTERED, EFI_SUCCESS);
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (EFI_ERROR (Status)) { return Status; }
  if (Loaded->ParentHandle != (EFI_HANDLE)(UINTN)R->RunnerHandle ||
      Loaded->DeviceHandle != (EFI_HANDLE)(UINTN)R->FvHandle ||
      Loaded->ImageCodeType != EfiLoaderCode) { return EFI_COMPROMISED_DATA; }
  Controller = (EFI_HANDLE)(UINTN)R->GopHandle;
  Status = gBS->HandleProtocol (Controller, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage1ValidateGop (Gop);
  if (EFI_ERROR (Status)) { return Status; }
  if (R->ConsoleStatus == EFI_SUCCESS) {
    Status = gBS->HandleProtocol (Controller, &gEfiSimpleTextOutProtocolGuid, (VOID **)&Console);
    if (EFI_ERROR (Status)) { return Status; }
    if (SystemTable->ConsoleOutHandle != Controller || SystemTable->ConOut != Console) {
      return EFI_COMPROMISED_DATA;
    }
    Status = Stage1ConsoleWrite (Console, L"APP: INDEPENDENT EFI ENTRY REACHED\r\n");
    if (EFI_ERROR (Status)) { return Status; }
  } else if (R->ConsoleStatus != EFI_UNSUPPORTED) {
    return EFI_NOT_READY;
  }
  Status = Stage1DrawText (Gop, 240, "INDEPENDENT EFI APP ENTERED", 255, 220, 80);
  if (EFI_ERROR (Status)) { return Status; }
  Stage1Publish (S1_APP_GOP_TEST, EFI_SUCCESS);
  Status = TestBlt (Gop);
  if (EFI_ERROR (Status)) { return Status; }
  Stage1Publish (S1_APP_MEMORY_MAP, EFI_SUCCESS);
  Status = TestMemoryMap ();
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage1DrawText (Gop, 384, "APP: GOP AND MEMORY MAP PASS", 64, 255, 96);
  if (EFI_ERROR (Status)) { return Status; }
  if (R->ConsoleStatus == EFI_SUCCESS) {
    Status = Stage1ConsoleWrite (SystemTable->ConOut,
      L"APP: GOP + MEMORY MAP PASS; RETURNING\r\n");
    if (EFI_ERROR (Status)) { return Status; }
  }
  R->AppCompleted = 1;
  Stage1Publish (S1_APP_COMPLETED, EFI_SUCCESS);
  return EFI_SUCCESS;
}

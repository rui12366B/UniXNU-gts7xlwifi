/** @file
  Independent application loaded through the known read-only RAM FAT filesystem.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage2Common.h"
#include "S7pCounter.h"
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/SimpleTextOut.h>

STATIC EFI_STATUS ValidateTableCrc (EFI_TABLE_HEADER *Hdr, UINTN Limit)
{
  EFI_BOOT_SERVICES Copy;
  UINT32 Expected, Actual;
  EFI_STATUS Status;
  if (Hdr == NULL || Hdr->HeaderSize < sizeof (*Hdr) ||
      Hdr->HeaderSize > Limit || Hdr->HeaderSize > sizeof (Copy)) {
    return EFI_COMPROMISED_DATA;
  }
  CopyMem (&Copy, Hdr, Hdr->HeaderSize);
  Expected = Hdr->CRC32;
  Copy.Hdr.CRC32 = 0;
  Status = gBS->CalculateCrc32 (&Copy, Hdr->HeaderSize, &Actual);
  if (EFI_ERROR (Status)) { return Status; }
  return Actual == Expected ? EFI_SUCCESS : EFI_CRC_ERROR;
}

STATIC EFI_STATUS ReadMarker (EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs)
{
  CONST CHAR8 Expected[] = S7P_MARKER_TEXT;
  CHAR8 Buffer[sizeof (Expected)];
  EFI_FILE_PROTOCOL *Root = NULL, *File = NULL;
  EFI_STATUS Status, CloseStatus;
  UINTN Size;
  UINT32 Crc = 0;
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  Status = Fs->OpenVolume (Fs, &Root);
  if (EFI_ERROR (Status) || Root == NULL) { return EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA; }
  Status = Root->Open (Root, &File, S7P_MARKER_PATH, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status) || File == NULL) {
    Root->Close (Root); return EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
  }
  Size = sizeof (Buffer); ZeroMem (Buffer, sizeof (Buffer));
  Status = File->Read (File, &Size, Buffer);
  if (!EFI_ERROR (Status)) {
    if (Size != sizeof (Expected) - 1 || CompareMem (Buffer, Expected, Size) != 0) {
      Status = EFI_COMPROMISED_DATA;
    } else {
      Status = gBS->CalculateCrc32 (Buffer, Size, &Crc);
      R->MarkerBytes = Size; R->MarkerCrc = Crc;
      if (!EFI_ERROR (Status) && Crc != S7P_MARKER_CRC) { Status = EFI_CRC_ERROR; }
    }
  }
  if (!EFI_ERROR (Status)) {
    Size = 1;
    Status = File->Read (File, &Size, Buffer);
    if (!EFI_ERROR (Status) && Size != 0) { Status = EFI_COMPROMISED_DATA; }
  }
  CloseStatus = File->Close (File);
  if (!EFI_ERROR (Status) && EFI_ERROR (CloseStatus)) { Status = CloseStatus; }
  CloseStatus = Root->Close (Root);
  if (!EFI_ERROR (Status) && EFI_ERROR (CloseStatus)) { Status = CloseStatus; }
  return Status;
}

STATIC EFI_STATUS TestCrcAndStall (VOID)
{
  EFI_GUID Guid = S7P_COUNTER_PROTOCOL_GUID;
  S7P_COUNTER_PROTOCOL *Counter;
  CONST volatile S7P_COUNTER_RECORD *Evidence;
  EFI_STATUS Status;
  UINT32 Crc = 0;
  UINT64 Before, After, Calls, Failures, Required, Delta;
  UINTN I;
  CONST UINTN Delays[] = { 1000, 10000 };
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  Status = gBS->CalculateCrc32 ("123456789", 9, &Crc);
  if (EFI_ERROR (Status) || Crc != 0xCBF43926U) { return EFI_CRC_ERROR; }
  R->CrcVector = Crc;
  Status = ValidateTableCrc (&gST->Hdr, sizeof (*gST));
  if (!EFI_ERROR (Status)) { Status = ValidateTableCrc (&gBS->Hdr, sizeof (*gBS)); }
  if (!EFI_ERROR (Status)) { Status = ValidateTableCrc (&gST->RuntimeServices->Hdr, sizeof (*gST->RuntimeServices)); }
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->LocateProtocol (&Guid, NULL, (VOID **)&Counter);
  if (EFI_ERROR (Status) || Counter == NULL || Counter->Revision != S7P_COUNTER_REVISION ||
      Counter->ReadCounter == NULL || Counter->Frequency < S7P_COUNTER_MIN_FREQUENCY ||
      Counter->Frequency > S7P_COUNTER_MAX_FREQUENCY ||
      Counter->Record != (CONST volatile S7P_COUNTER_RECORD *)(UINTN)S7P_COUNTER_RECORD_ADDRESS) {
    return EFI_COMPROMISED_DATA;
  }
  Evidence = Counter->Record;
  if (Evidence->Magic != S7P_COUNTER_RECORD_MAGIC || Evidence->Version != 1 ||
      Evidence->Size != sizeof (*Evidence) || Evidence->Installed != 1 ||
      Evidence->Frequency != Counter->Frequency) { return EFI_COMPROMISED_DATA; }
  R->CounterFrequency = Counter->Frequency; R->CounterKind = 1; // Provider ABI: CNTVCT_EL0.
  for (I = 0; I < ARRAY_SIZE (Delays); I++) {
    Calls = Evidence->WaitCalls; Failures = Evidence->Failures;
    Status = Counter->ReadCounter (Counter, &Before);
    if (EFI_ERROR (Status)) { return Status; }
    Status = gBS->Stall (Delays[I]);
    if (EFI_ERROR (Status)) { return Status; }
    Status = Counter->ReadCounter (Counter, &After);
    if (EFI_ERROR (Status)) { return Status; }
    // CoreStall ignores the Metronome WaitForTick return: validate provider evidence too.
    Delta = After - Before; // Counter provider contract permits one UINT64 wrap.
    if (Delta > MAX_UINT64 / 2 || Calls == MAX_UINT64 || Evidence->WaitCalls <= Calls ||
        Evidence->LastWaitStatus != EFI_SUCCESS || Evidence->Failures != Failures ||
        Evidence->Magic != S7P_COUNTER_RECORD_MAGIC) { return EFI_DEVICE_ERROR; }
    Required = (Counter->Frequency * Delays[I] + 999999ULL) / 1000000ULL;
    if (Delta < Required) { return EFI_TIMEOUT; }
    if (I == 0) { R->Stall1Delta = Delta; } else { R->Stall10Delta = Delta; }
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS TestMemoryMap (VOID)
{
  EFI_MEMORY_DESCRIPTOR *Map = NULL, *Entry;
  EFI_STATUS Status;
  UINTN Size = 0, Capacity = 0, Key = 0, DescSize = 0, Attempt, Offset;
  UINT32 Version = 0;
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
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
      R->MemoryMapBytes = Size; R->MemoryDescriptors = Size / DescSize; R->DescriptorSize = DescSize;
      for (Offset = 0; Offset < Size; Offset += DescSize) {
        Entry = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Offset);
        if (Entry->Type == EfiRuntimeServicesCode || Entry->Type == EfiRuntimeServicesData) {
          if ((Entry->Attribute & EFI_MEMORY_RUNTIME) == 0) { Status = EFI_COMPROMISED_DATA; break; }
          if (Entry->Type == EfiRuntimeServicesCode) { R->RuntimeCodePages += Entry->NumberOfPages; }
          else { R->RuntimeDataPages += Entry->NumberOfPages; }
        }
      }
      if (!EFI_ERROR (Status) && R->RuntimeCodePages == 0) { Status = EFI_NOT_FOUND; }
    }
  }
  if (Map != NULL) { FreePool (Map); }
  return Status;
}

EFI_STATUS EFIAPI Stage2DiagnosticEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
  S7P_RAM_MEDIA_INFO *Media;
  EFI_HANDLE Controller;
  EFI_STATUS Status;
  if (SystemTable == NULL || SystemTable != gST || SystemTable->BootServices != gBS ||
      SystemTable->RuntimeServices == NULL || R->Magic != S7P_STAGE2_RECORD_MAGIC ||
      R->Version != S7P_STAGE2_RECORD_VERSION || R->Size != sizeof (*R) ||
      R->AppHandle != (UINTN)ImageHandle || R->Stage != S2_APP_START ||
      R->AppEntered != 0 || R->AppCompleted != 0) { return EFI_COMPROMISED_DATA; }
  R->AppEntered = 1; Stage2Publish (S2_APP_ENTERED, EFI_SUCCESS);
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (EFI_ERROR (Status) || Loaded == NULL) { return EFI_NOT_FOUND; }
  if (Loaded->ParentHandle != (EFI_HANDLE)(UINTN)R->RunnerHandle ||
      Loaded->DeviceHandle != (EFI_HANDLE)(UINTN)R->MediaHandle ||
      Loaded->DeviceHandle == (EFI_HANDLE)(UINTN)R->FvHandle ||
      Loaded->ImageCodeType != EfiLoaderCode) { return EFI_COMPROMISED_DATA; }
  Status = Stage2ValidateAppPath (Loaded->FilePath);
  if (EFI_ERROR (Status)) { return Status; }
  R->FilePathValid = 1;
  Status = Stage2ValidateMedia (Loaded->DeviceHandle, &Media);
  if (EFI_ERROR (Status)) { return Status; }
  if (Media->ImageCrc32 != R->MediaCrc || Media->ByteSize != R->MediaBytes ||
      R->MediaReadOnly != 1) { return EFI_COMPROMISED_DATA; }
  Status = gBS->HandleProtocol (Loaded->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status) || Fs == NULL || Fs->OpenVolume == NULL) { return EFI_NOT_FOUND; }
  Controller = (EFI_HANDLE)(UINTN)R->GopHandle;
  Status = gBS->HandleProtocol (Controller, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage2ValidateGop (Gop);
  if (EFI_ERROR (Status)) { return Status; }
  Status = gBS->HandleProtocol (Controller, &gEfiSimpleTextOutProtocolGuid, (VOID **)&Console);
  if (EFI_ERROR (Status) || R->ConsoleStatus != EFI_SUCCESS ||
      SystemTable->ConsoleOutHandle != Controller || SystemTable->ConOut != Console) {
    return EFI_COMPROMISED_DATA;
  }
  Status = Stage2ConsoleWrite (Console, L"STAGE2: FILESYSTEM EFI APP ENTERED\r\n");
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage2DrawText (Gop, 240, "FAT EFI APP ENTERED", 255, 220, 80);
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (S2_APP_FILE_READ, EFI_SUCCESS);
  Status = ReadMarker (Fs);
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (S2_APP_CRC_STALL, EFI_SUCCESS);
  Status = TestCrcAndStall ();
  if (EFI_ERROR (Status)) { return Status; }
  Stage2Publish (S2_APP_MEMORY_MAP, EFI_SUCCESS);
  Status = TestMemoryMap ();
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage2DrawText (Gop, 384, "FILE CRC AND DELAY PASS", 64, 255, 96);
  if (EFI_ERROR (Status)) { return Status; }
  Status = Stage2ConsoleWrite (Console, L"READ ONLY FILE + CRC + STALL PASS; RETURNING\r\n");
  if (EFI_ERROR (Status)) { return Status; }
  R->AppCompleted = 1;
  Stage2Publish (S2_APP_COMPLETED, EFI_SUCCESS);
  return EFI_SUCCESS;
}

/** @file
  Shared bounded RAM record and large ASCII status rendering.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Stage2Common.h"
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BlockIo.h>

typedef struct { CHAR8 Ch; UINT8 Row[7]; } GLYPH;
STATIC CONST GLYPH mGlyphs[] = {
  {' ',{0,0,0,0,0,0,0}}, {'A',{14,17,17,31,17,17,17}},
  {'B',{30,17,17,30,17,17,30}}, {'C',{14,17,16,16,16,17,14}},
  {'D',{30,17,17,17,17,17,30}}, {'E',{31,16,16,30,16,16,31}},
  {'F',{31,16,16,30,16,16,16}}, {'G',{14,17,16,23,17,17,15}},
  {'H',{17,17,17,31,17,17,17}}, {'I',{14,4,4,4,4,4,14}},
  {'J',{7,2,2,2,2,18,12}}, {'K',{17,18,20,24,20,18,17}},
  {'L',{16,16,16,16,16,16,31}}, {'M',{17,27,21,21,17,17,17}},
  {'N',{17,25,25,21,19,19,17}}, {'O',{14,17,17,17,17,17,14}},
  {'P',{30,17,17,30,16,16,16}}, {'Q',{14,17,17,17,21,18,13}},
  {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}},
  {'T',{31,4,4,4,4,4,4}}, {'U',{17,17,17,17,17,17,14}},
  {'V',{17,17,17,17,17,10,4}}, {'W',{17,17,17,21,21,21,10}},
  {'X',{17,17,10,4,10,17,17}}, {'Y',{17,17,10,4,4,4,4}},
  {'Z',{31,1,2,4,8,16,31}}, {'0',{14,17,19,21,25,17,14}},
  {'1',{4,12,4,4,4,4,14}}, {'2',{14,17,1,2,4,8,31}},
  {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}},
  {'5',{31,16,16,30,1,1,30}}, {'6',{14,16,16,30,17,17,14}},
  {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}},
  {'9',{14,17,17,15,1,1,14}}, {':',{0,4,4,0,4,4,0}},
  {'-',{0,0,0,31,0,0,0}}, {'/',{1,2,2,4,8,8,16}},
  {'.',{0,0,0,0,0,4,4}}
};

volatile S7P_STAGE2_RECORD *Stage2Record (VOID)
{
  return (volatile S7P_STAGE2_RECORD *)(UINTN)S7P_STAGE2_RECORD_ADDRESS;
}

VOID Stage2Publish (UINT64 Stage, EFI_STATUS Status)
{
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  R->Magic = 0;
  R->Stage = Stage;
  R->Status = Status;
  R->Sequence++;
  MemoryFence ();
  R->Magic = S7P_STAGE2_RECORD_MAGIC;
  WriteBackDataCacheRange ((VOID *)(UINTN)R, sizeof (*R));
}

EFI_STATUS Stage2ValidateGop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop)
{
  if (Gop == NULL || Gop->QueryMode == NULL || Gop->SetMode == NULL ||
      Gop->Blt == NULL || Gop->Mode == NULL || Gop->Mode->Info == NULL ||
      Gop->Mode->MaxMode != 1 || Gop->Mode->Mode != 0 ||
      Gop->Mode->SizeOfInfo < sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) ||
      Gop->Mode->Info->Version != 0 ||
      Gop->Mode->Info->HorizontalResolution != S7P_STAGE2_WIDTH ||
      Gop->Mode->Info->VerticalResolution != S7P_STAGE2_HEIGHT ||
      Gop->Mode->Info->PixelsPerScanLine != S7P_STAGE2_WIDTH ||
      Gop->Mode->Info->PixelFormat != PixelBlueGreenRedReserved8BitPerColor ||
      Gop->Mode->FrameBufferBase != S7P_STAGE2_FRAME_BASE ||
      Gop->Mode->FrameBufferSize != S7P_STAGE2_FRAME_BYTES) {
    return EFI_COMPROMISED_DATA;
  }
  return EFI_SUCCESS;
}

STATIC CONST GLYPH *FindGlyph (CHAR8 Ch)
{
  UINTN I;
  for (I = 0; I < ARRAY_SIZE (mGlyphs); I++) {
    if (mGlyphs[I].Ch == Ch) { return &mGlyphs[I]; }
  }
  return NULL;
}

EFI_STATUS Stage2DrawText (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, UINTN Y,
  CONST CHAR8 *Text, UINT8 Red, UINT8 Green, UINT8 Blue)
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Black = { 0, 0, 0, 0 };
  EFI_STATUS Status;
  UINTN Length, I, Row, Col, Run;
  CONST GLYPH *Glyph;
  if (EFI_ERROR (Stage2ValidateGop (Gop)) || Text == NULL ||
      Y > S7P_STAGE2_HEIGHT - 64) { return EFI_INVALID_PARAMETER; }
  for (Length = 0; Length < 49 && Text[Length] != 0; Length++) {
    if (FindGlyph (Text[Length]) == NULL) { return EFI_UNSUPPORTED; }
  }
  if (Length == 49) { return EFI_BAD_BUFFER_SIZE; }
  Pixel.Blue = Blue; Pixel.Green = Green; Pixel.Red = Red; Pixel.Reserved = 0;
  Status = Gop->Blt (Gop, &Black, EfiBltVideoFill, 0, 0, 64, Y, 2352, 64, 0);
  if (EFI_ERROR (Status)) { return Status; }
  for (I = 0; I < Length; I++) {
    Glyph = FindGlyph (Text[I]);
    for (Row = 0; Row < 7; Row++) {
      for (Col = 0; Col < 5; Col += Run) {
        Run = 1;
        if ((Glyph->Row[Row] & (16U >> Col)) == 0) { continue; }
        while (Col + Run < 5 && (Glyph->Row[Row] & (16U >> (Col + Run))) != 0) {
          Run++;
        }
        Status = Gop->Blt (Gop, &Pixel, EfiBltVideoFill, 0, 0,
          64 + I * 48 + Col * 8, Y + Row * 8, Run * 8, 8, 0);
        if (EFI_ERROR (Status)) { return Status; }
      }
    }
  }
  return EFI_SUCCESS;
}

EFI_STATUS Stage2ConsoleWrite (EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Console, CHAR16 *Text)
{
  EFI_STATUS Status;
  if (Console == NULL || Console->OutputString == NULL || Text == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  Status = Console->OutputString (Console, Text);
  // Missing glyphs can be warnings, not EFI_ERROR; do not declare text success.
  return Status == EFI_SUCCESS ? EFI_SUCCESS : (EFI_ERROR (Status) ? Status : EFI_UNSUPPORTED);
}

NORETURN VOID Stage2Stop (EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop, EFI_STATUS Status)
{
  volatile S7P_STAGE2_RECORD *R = Stage2Record ();
  if (EFI_ERROR (Status)) {
    if (R->FailureStage == 0) { R->FailureStage = R->Stage; }
    Stage2Publish (S2_FAILURE, Status);
    // Best-effort display only; preserve the primary error in the RAM record.
    Stage2DrawText (Gop, 1400, "STAGE2 FAILED - STOPPED", 255, 64, 64);
  } else {
    Stage2Publish (S2_SUCCESS, EFI_SUCCESS);
  }
  CpuDeadLoop ();
  UNREACHABLE ();
}

EFI_STATUS Stage2ValidateMedia (EFI_HANDLE Handle, S7P_RAM_MEDIA_INFO **Info)
{
  EFI_GUID Guid = S7P_RAM_MEDIA_GUID;
  EFI_BLOCK_IO_PROTOCOL *Block;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  S7P_RAM_MEDIA_INFO *Media;
  EFI_STATUS Status;
  VENDOR_DEVICE_PATH *Vendor;
  if (Handle == NULL || Info == NULL) { return EFI_INVALID_PARAMETER; }
  *Info = NULL;
  Status = gBS->HandleProtocol (Handle, &Guid, (VOID **)&Media);
  if (EFI_ERROR (Status) || Media == NULL) { return EFI_NOT_FOUND; }
  if (Media->Signature != SIGNATURE_32 ('S','7','R','2') || Media->Revision != 1 ||
      Media->StructureSize != sizeof (*Media) || Media->BlockSize != 512 ||
      Media->MediaId != 0x53375232U || Media->Flags != 1 ||
      Media->ByteSize != 0x800000 || Media->Reserved != 0) {
    return EFI_COMPROMISED_DATA;
  }
  Status = gBS->HandleProtocol (Handle, &gEfiBlockIoProtocolGuid, (VOID **)&Block);
  if (EFI_ERROR (Status) || Block == NULL || Block->Media == NULL ||
      !Block->Media->MediaPresent || !Block->Media->ReadOnly ||
      Block->Media->LogicalPartition || Block->Media->BlockSize != 512 ||
      Block->Media->MediaId != Media->MediaId || Block->Media->LastBlock != 0x3FFF ||
      Block->ReadBlocks == NULL) { return EFI_COMPROMISED_DATA; }
  Status = gBS->HandleProtocol (Handle, &gEfiDevicePathProtocolGuid, (VOID **)&Path);
  if (EFI_ERROR (Status) || !IsDevicePathValid (Path, sizeof (VENDOR_DEVICE_PATH) + END_DEVICE_PATH_LENGTH) ||
      DevicePathType (Path) != HARDWARE_DEVICE_PATH || DevicePathSubType (Path) != HW_VENDOR_DP ||
      DevicePathNodeLength (Path) != sizeof (VENDOR_DEVICE_PATH) ||
      !IsDevicePathEnd (NextDevicePathNode (Path))) { return EFI_COMPROMISED_DATA; }
  Vendor = (VENDOR_DEVICE_PATH *)Path;
  if (!CompareGuid (&Vendor->Guid, &Guid)) { return EFI_COMPROMISED_DATA; }
  *Info = Media;
  return EFI_SUCCESS;
}

EFI_STATUS Stage2ValidateAppPath (EFI_DEVICE_PATH_PROTOCOL *Path)
{
  CONST CHAR16 Expected[] = S7P_APP_PATH;
  CONST UINTN NodeBytes = OFFSET_OF (FILEPATH_DEVICE_PATH, PathName) + sizeof (Expected);
  FILEPATH_DEVICE_PATH *File;
  if (Path == NULL || !IsDevicePathValid (Path, NodeBytes + END_DEVICE_PATH_LENGTH) ||
      DevicePathType (Path) != MEDIA_DEVICE_PATH || DevicePathSubType (Path) != MEDIA_FILEPATH_DP ||
      DevicePathNodeLength (Path) != NodeBytes || !IsDevicePathEnd (NextDevicePathNode (Path))) {
    return EFI_COMPROMISED_DATA;
  }
  File = (FILEPATH_DEVICE_PATH *)Path;
  return CompareMem (File->PathName, Expected, sizeof (Expected)) == 0 ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}

EFI_STATUS Stage2RecomputeTableCrc (EFI_TABLE_HEADER *Hdr, UINTN MaximumSize)
{
  UINT32 Crc;
  EFI_STATUS Status;
  if (Hdr == NULL || Hdr->HeaderSize < sizeof (*Hdr) || Hdr->HeaderSize > MaximumSize) {
    return EFI_COMPROMISED_DATA;
  }
  Hdr->CRC32 = 0;
  Status = gBS->CalculateCrc32 (Hdr, Hdr->HeaderSize, &Crc);
  if (EFI_ERROR (Status)) { return Status; }
  Hdr->CRC32 = Crc;
  return EFI_SUCCESS;
}

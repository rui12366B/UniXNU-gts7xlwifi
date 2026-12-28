// SPDX-License-Identifier: BSD-2-Clause-Patent
// Heap-only core: no physical addresses, device enumeration, MMIO, or writes to media.
#include "S7pRamMedia.h"
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>

#define CONTEXT_SIGNATURE SIGNATURE_32('R','M','C','2')
#define FAT_START 512U
#define FAT_BYTES (64U * 512U)
#define ROOT_START (129U * 512U)
#define DATA_START (161U * 512U)
#define CLUSTER_COUNT (16384U - 161U)

STATIC UINT16 U16(CONST UINT8 *P) { return (UINT16)(P[0] | ((UINT16)P[1] << 8)); }
STATIC UINT32 U32(CONST UINT8 *P) {
  return (UINT32)P[0] | ((UINT32)P[1] << 8) | ((UINT32)P[2] << 16) | ((UINT32)P[3] << 24);
}
STATIC BOOLEAN SpanValid(CONST VOID *P, UINTN Size) {
  return P != NULL && Size <= MAX_UINTN - (UINTN)P;
}
STATIC BOOLEAN Overlaps(UINTN A, UINTN ASize, UINTN B, UINTN BSize) {
  // Both spans must already have passed SpanValid.
  return A < B + BSize && B < A + ASize;
}

EFI_STATUS
S7pRamMediaValidateImage(CONST VOID *Image, UINTN Size)
{
  CONST UINT8 *P = Image;
  CONST UINT8 *App;
  CONST UINT8 *Text;
  UINT32 AppBytes, AppClusters, TextCluster;
  UINTN I;
  STATIC CONST CHAR8 TextBytes[] =
    "S7P STAGE2 READ-ONLY RAM FAT MEDIA\n"
    "SM-T970 EXPERIMENTAL EFI DIAGNOSTIC\n"
    "NO PHYSICAL STORAGE ACCESS\n";
  if (Size != S7P_RAM_MEDIA_BYTES || !SpanValid(Image, Size)) {
    return EFI_INVALID_PARAMETER;
  }
  // This is deliberately the exact builder profile, not a general FAT parser.
  if (CompareMem(P, "\xeb\x3c\x90", 3) != 0 || CompareMem(P + 3, "S7PRAM2 ", 8) != 0 ||
      U16(P + 11) != 512 || P[13] != 1 || U16(P + 14) != 1 || P[16] != 2 ||
      U16(P + 17) != 512 || U16(P + 19) != 16384 || P[21] != 0xf8 ||
      U16(P + 22) != 64 || U16(P + 24) != 32 || U16(P + 26) != 64 ||
      U32(P + 28) != 0 || U32(P + 32) != 0 || P[36] != 0x80 || P[37] != 0 ||
      P[38] != 0x29 || U32(P + 39) != S7P_RAM_MEDIA_ID ||
      CompareMem(P + 43, "S7PSTAGE2  ", 11) != 0 ||
      CompareMem(P + 54, "FAT16   ", 8) != 0 || U16(P + 510) != 0xaa55 ||
      CompareMem(P + FAT_START, P + FAT_START + FAT_BYTES, FAT_BYTES) != 0 ||
      U16(P + FAT_START) != 0xfff8 || U16(P + FAT_START + 2) != 0xffff ||
      U16(P + FAT_START + 4) != 0xffff || U16(P + FAT_START + 6) != 0xffff) {
    return EFI_VOLUME_CORRUPTED;
  }
  // Root/EFI/BOOT entries and chain geometry are bounded before any indexed read.
  if (CompareMem(P + ROOT_START, "EFI        ", 11) != 0 ||
      P[ROOT_START + 11] != 0x10 || U16(P + ROOT_START + 26) != 2 ||
      CompareMem(P + DATA_START + 64, "BOOT       ", 11) != 0 ||
      P[DATA_START + 75] != 0x10 || U16(P + DATA_START + 90) != 3) {
    return EFI_VOLUME_CORRUPTED;
  }
  App = P + DATA_START + 512 + 64;
  Text = App + 32;
  AppBytes = U32(App + 28);
  if (CompareMem(App, "BOOTAA64EFI", 11) != 0 || App[11] != 0x21 ||
      U16(App + 26) != 4 || AppBytes == 0 ||
      AppBytes > (CLUSTER_COUNT - 3U) * 512U ||
      CompareMem(Text, "STAGE2  TXT", 11) != 0 || Text[11] != 0x21 ||
      U32(Text + 28) != sizeof(TextBytes) - 1) {
    return EFI_VOLUME_CORRUPTED;
  }
  AppClusters = (AppBytes + 511U) / 512U;
  TextCluster = 4U + AppClusters;
  if (U16(Text + 26) != TextCluster || TextCluster > CLUSTER_COUNT + 1U) {
    return EFI_VOLUME_CORRUPTED;
  }
  for (I = 4; I < TextCluster; ++I) {
    if (U16(P + FAT_START + I * 2) != (I + 1 == TextCluster ? 0xffff : I + 1)) {
      return EFI_VOLUME_CORRUPTED;
    }
  }
  if (U16(P + FAT_START + TextCluster * 2) != 0xffff ||
      CompareMem(P + DATA_START + (TextCluster - 2U) * 512U, TextBytes, sizeof(TextBytes) - 1) != 0) {
    return EFI_VOLUME_CORRUPTED;
  }
  for (I = TextCluster + 1; I < FAT_BYTES / 2; ++I) {
    if (U16(P + FAT_START + I * 2) != 0) {
      return EFI_VOLUME_CORRUPTED;
    }
  }
  return EFI_SUCCESS;
}

STATIC S7P_RAM_MEDIA_CONTEXT *GetContext(EFI_BLOCK_IO_PROTOCOL *This) {
  S7P_RAM_MEDIA_CONTEXT *C;
  if (This == NULL) { return NULL; }
  C = BASE_CR(This, S7P_RAM_MEDIA_CONTEXT, BlockIo);
  if (C->Signature != CONTEXT_SIGNATURE || This->Media != &C->Media ||
      !SpanValid(C->Bytes, S7P_RAM_MEDIA_BYTES)) { return NULL; }
  return C;
}

STATIC EFI_STATUS EFIAPI Reset(EFI_BLOCK_IO_PROTOCOL *This, BOOLEAN ExtendedVerification) {
  S7P_RAM_MEDIA_CONTEXT *C = GetContext(This);
  if (C == NULL) { return EFI_INVALID_PARAMETER; }
  if (!C->Media.MediaPresent) { return EFI_NO_MEDIA; }
  if (ExtendedVerification &&
      (EFI_ERROR(S7pRamMediaValidateImage(C->Bytes, S7P_RAM_MEDIA_BYTES)) ||
       CalculateCrc32(C->Bytes, S7P_RAM_MEDIA_BYTES) != C->Info.ImageCrc32)) {
    return EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI ReadBlocks(EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId,
                                    EFI_LBA Lba, UINTN BufferSize, VOID *Buffer) {
  S7P_RAM_MEDIA_CONTEXT *C = GetContext(This);
  UINTN Blocks, Offset;
  if (C == NULL) { return EFI_INVALID_PARAMETER; }
  if (!C->Media.MediaPresent) { return EFI_NO_MEDIA; }
  if (MediaId != S7P_RAM_MEDIA_ID) { return EFI_MEDIA_CHANGED; }
  if (BufferSize == 0) { return EFI_SUCCESS; }
  if (BufferSize % S7P_RAM_MEDIA_BLOCK != 0) { return EFI_BAD_BUFFER_SIZE; }
  if (!SpanValid(Buffer, BufferSize)) { return EFI_INVALID_PARAMETER; }
  Blocks = BufferSize / S7P_RAM_MEDIA_BLOCK;
  if (Lba >= S7P_RAM_MEDIA_BYTES / S7P_RAM_MEDIA_BLOCK ||
      Blocks > S7P_RAM_MEDIA_BYTES / S7P_RAM_MEDIA_BLOCK - Lba) {
    return EFI_INVALID_PARAMETER;
  }
  // IoAlign=1: arbitrary byte alignment is supported by CopyMem. Refuse aliases
  // into our owned bytes/context so ReadBlocks cannot be used to mutate media.
  if (Overlaps((UINTN)Buffer, BufferSize, (UINTN)C->Bytes, S7P_RAM_MEDIA_BYTES) ||
      Overlaps((UINTN)Buffer, BufferSize, (UINTN)C, sizeof(*C))) {
    return EFI_INVALID_PARAMETER;
  }
  Offset = (UINTN)Lba * S7P_RAM_MEDIA_BLOCK; // multiplication only after the bounds above
  CopyMem(Buffer, C->Bytes + Offset, BufferSize);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI WriteBlocks(EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId,
                                     EFI_LBA Lba, UINTN BufferSize, VOID *Buffer) {
  S7P_RAM_MEDIA_CONTEXT *C = GetContext(This);
  (VOID)Lba; (VOID)BufferSize; (VOID)Buffer;
  if (C == NULL) { return EFI_INVALID_PARAMETER; }
  if (!C->Media.MediaPresent) { return EFI_NO_MEDIA; }
  if (MediaId != S7P_RAM_MEDIA_ID) { return EFI_MEDIA_CHANGED; }
  // Protection takes priority over size/LBA/buffer checks, including zero-size
  // writes. No source pointer is dereferenced and no media byte is written.
  return EFI_WRITE_PROTECTED;
}

STATIC EFI_STATUS EFIAPI Flush(EFI_BLOCK_IO_PROTOCOL *This) {
  S7P_RAM_MEDIA_CONTEXT *C = GetContext(This);
  if (C == NULL) { return EFI_INVALID_PARAMETER; }
  return C->Media.MediaPresent ? EFI_SUCCESS : EFI_NO_MEDIA;
}

EFI_STATUS S7pRamMediaInitialize(S7P_RAM_MEDIA_CONTEXT *C, VOID *OwnedPages, UINTN Size) {
  EFI_STATUS Status;
  EFI_GUID MarkerGuid = S7P_RAM_MEDIA_INFO_GUID;
  if (!SpanValid(C, sizeof(*C)) || !SpanValid(OwnedPages, Size) ||
      ((UINTN)OwnedPages & EFI_PAGE_MASK) != 0 ||
      Overlaps((UINTN)C, sizeof(*C), (UINTN)OwnedPages, Size)) {
    return EFI_INVALID_PARAMETER;
  }
  Status = S7pRamMediaValidateImage(OwnedPages, Size);
  if (EFI_ERROR(Status)) { return Status; }
  ZeroMem(C, sizeof(*C));
  C->Signature = CONTEXT_SIGNATURE;
  C->Bytes = OwnedPages;
  C->Media.MediaId = S7P_RAM_MEDIA_ID;
  C->Media.MediaPresent = TRUE;
  C->Media.ReadOnly = TRUE;
  C->Media.BlockSize = S7P_RAM_MEDIA_BLOCK;
  C->Media.IoAlign = 1;
  C->Media.LastBlock = S7P_RAM_MEDIA_BYTES / S7P_RAM_MEDIA_BLOCK - 1;
  // Physical superfloppy semantics: no partition table or child partition handle.
  C->Media.LogicalPartition = FALSE;
  C->BlockIo.Revision = EFI_BLOCK_IO_PROTOCOL_REVISION;
  C->BlockIo.Media = &C->Media;
  C->BlockIo.Reset = Reset; C->BlockIo.ReadBlocks = ReadBlocks;
  C->BlockIo.WriteBlocks = WriteBlocks; C->BlockIo.FlushBlocks = Flush;
  C->Info.Signature = S7P_RAM_MEDIA_SIGNATURE;
  C->Info.Revision = 1; C->Info.StructureSize = sizeof(C->Info);
  C->Info.BlockSize = S7P_RAM_MEDIA_BLOCK; C->Info.MediaId = S7P_RAM_MEDIA_ID;
  C->Info.Flags = S7P_RAM_MEDIA_READ_ONLY; C->Info.ByteSize = S7P_RAM_MEDIA_BYTES;
  C->Info.ImageCrc32 = CalculateCrc32(OwnedPages, Size);
  C->DevicePath.Vendor.Header.Type = HARDWARE_DEVICE_PATH;
  C->DevicePath.Vendor.Header.SubType = HW_VENDOR_DP;
  C->DevicePath.Vendor.Header.Length[0] = sizeof(VENDOR_DEVICE_PATH);
  C->DevicePath.Vendor.Guid = MarkerGuid;
  C->DevicePath.End.Type = END_DEVICE_PATH_TYPE;
  C->DevicePath.End.SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
  C->DevicePath.End.Length[0] = sizeof(EFI_DEVICE_PATH_PROTOCOL);
  return EFI_SUCCESS;
}

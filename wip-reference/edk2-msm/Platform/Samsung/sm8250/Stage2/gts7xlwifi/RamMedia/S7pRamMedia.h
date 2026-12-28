// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef S7P_RAM_MEDIA_H
#define S7P_RAM_MEDIA_H
#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>

#define S7P_RAM_MEDIA_DRIVER_GUID \
  {0x11be53da,0x601c,0x46e9,{0xad,0xc3,0xbf,0x30,0x55,0xda,0xa9,0x51}}
#define S7P_RAM_MEDIA_RAW_GUID \
  {0x45260553,0x1b75,0x4a1c,{0xb5,0x01,0xc7,0x82,0xf5,0xcf,0x14,0x9b}}
#define S7P_RAM_MEDIA_INFO_GUID \
  {0x613b6875,0x6b31,0x4e44,{0x8c,0x4f,0xe9,0xf2,0x37,0x0e,0x97,0x7a}}
#define S7P_RAM_MEDIA_SIGNATURE SIGNATURE_32('S','7','R','2')
#define S7P_RAM_MEDIA_BYTES     0x00800000U
#define S7P_RAM_MEDIA_BLOCK     512U
#define S7P_RAM_MEDIA_ID        0x53375232U
#define S7P_RAM_MEDIA_READ_ONLY 1U

// Published marker protocol; fixed ABI used by the Stage2 runner and app.
typedef struct {
  UINT32 Signature;          // +0 S7R2
  UINT32 Revision;           // +4 1
  UINT32 StructureSize;      // +8 40
  UINT32 BlockSize;          // +12 512
  UINT32 MediaId;            // +16 S7P_RAM_MEDIA_ID
  UINT32 Flags;              // +20 READ_ONLY, no other bits
  UINT64 ByteSize;           // +24 0x800000
  UINT32 ImageCrc32;         // +32 CRC32 of the complete owned copy
  UINT32 Reserved;           // +36 zero
} S7P_RAM_MEDIA_INFO;
STATIC_ASSERT(sizeof(S7P_RAM_MEDIA_INFO) == 40, "RAM media marker ABI");
STATIC_ASSERT(OFFSET_OF(S7P_RAM_MEDIA_INFO, ByteSize) == 24, "RAM media marker alignment");

typedef struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} S7P_RAM_MEDIA_DEVICE_PATH;

typedef struct {
  UINT32 Signature;
  EFI_HANDLE Handle;
  EFI_BLOCK_IO_PROTOCOL BlockIo;
  EFI_BLOCK_IO_MEDIA Media;
  S7P_RAM_MEDIA_INFO Info;
  S7P_RAM_MEDIA_DEVICE_PATH DevicePath;
  UINT8 *Bytes;              // owned pages; never exposed through a protocol
} S7P_RAM_MEDIA_CONTEXT;

EFI_STATUS S7pRamMediaValidateImage(CONST VOID *Image, UINTN Size);
EFI_STATUS S7pRamMediaInitialize(S7P_RAM_MEDIA_CONTEXT *Context, VOID *OwnedPages, UINTN Size);
EFI_STATUS EFIAPI S7pRamMediaEntry(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable);
#endif

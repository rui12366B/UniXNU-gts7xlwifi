/** @file Pure-memory validation helpers. No firmware services or MMIO. */
#ifndef S7P_EXIT_BOOT_MEMORY_H
#define S7P_EXIT_BOOT_MEMORY_H
#include "S7pExitBoot.h"
#define S7P_EBS_GUARD_SIZE 256U
#define S7P_EBS_GUARD_BYTE 0xA7U
#define S7P_EBS_DESCRIPTOR_LIMIT 1024U
UINT32 S7pEbsCrc32(CONST VOID *Data,UINTN Bytes,UINTN ZeroOffset,UINTN ZeroBytes);
BOOLEAN S7pEbsOwnedPool(UINT64 Base,UINT64 Size);
BOOLEAN S7pEbsTableValid(CONST EFI_TABLE_HEADER *Header,UINTN Maximum,UINT64 Signature);
BOOLEAN S7pEbsAllZero(CONST VOID *Buffer,UINTN Size);
VOID S7pEbsFillGuard(VOID *Buffer,UINTN Size);
BOOLEAN S7pEbsGuardValid(CONST VOID *Buffer,UINTN Size);
BOOLEAN S7pEbsHandoffValid(CONST S7P_EBS_HANDOFF *H,EFI_HANDLE Child,EFI_SYSTEM_TABLE *St);
BOOLEAN S7pEbsValidateMap(S7P_EBS_RECORD *Record,CONST VOID *Map,UINTN Bytes,
 UINTN Stride,UINT32 Version,CONST S7P_EBS_HANDOFF *H);
#endif

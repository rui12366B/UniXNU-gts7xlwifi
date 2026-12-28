/** Isolated SEC-only experimental producer of the canonical Arm MMU helper HOB.
 * No page-table, protection-policy, peripheral, or persistent-storage writes.
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */
#include <PiPei.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include "S7pLowFdMmuGate.h"
#if S7P_LOW_FD_MMU_HELPER_ENABLE
#include "S7pLowFdMmuPolicy.h"
extern EFI_GUID gArmMmuReplaceLiveTranslationEntryFuncGuid;
VOID EFIAPI S7pLowFdReplaceLiveTranslationEntry (
  IN UINT64 *Entry, IN UINT64 Value, IN UINT64 RegionStart, IN BOOLEAN DisableMmu
  );
extern CONST UINT32 S7pLowFdReplaceLiveTranslationEntrySize;
STATIC_ASSERT (sizeof (UINTN) == 8, "Only the actual AArch64 pointer ABI is admitted");
STATIC_ASSERT (sizeof (EFI_HOB_GUID_TYPE) + sizeof (UINTN) == 32, "Canonical HOB payload is one pointer");

/* Read only, bounded by the validated PHIT end, with no HOB-list mutation.
 * The existing PrePiHobLib allocator's NULL behavior is checked BEFORE calling
 * BuildGuidDataHob: its BuildGuidHob assumes successful allocation.
 */
STATIC EFI_STATUS
ValidateHobState (
  IN BOOLEAN Published, IN UINTN Helper, OUT UINTN *ExpectedData
  )
{
  EFI_HOB_HANDOFF_INFO_TABLE *H;
  EFI_HOB_GENERIC_HEADER *Header;
  EFI_HOB_MEMORY_ALLOCATION *Allocation;
  EFI_HOB_GUID_TYPE *GuidHob;
  UINTN At, End, Begin, Count, FdCount = 0, GuidCount = 0;
  UINTN Length, Need = Published ? 0 : sizeof (EFI_HOB_GUID_TYPE) + sizeof (UINTN);
  UINT64 Base, Bytes;

  Begin = (UINTN)GetHobList ();
  if (Begin != S7P_LOW_FD_POOL) return EFI_COMPROMISED_DATA;
  H = (EFI_HOB_HANDOFF_INFO_TABLE *)Begin;
  if (H->Header.HobType != EFI_HOB_TYPE_HANDOFF ||
      H->Header.HobLength != sizeof (*H) || H->Header.Reserved != 0 ||
      H->Version != EFI_HOB_HANDOFF_TABLE_VERSION ||
      !S7pLowFdHobBoundsValid (Begin, H->EfiMemoryBottom, H->EfiMemoryTop,
       H->EfiFreeMemoryBottom, H->EfiFreeMemoryTop, H->EfiEndOfHobList, Need))
    return EFI_COMPROMISED_DATA;
  End = (UINTN)H->EfiEndOfHobList;
  At = Begin;
  for (Count = 0; Count < S7P_LOW_FD_MAX_HOBS; ++Count) {
    Header = (EFI_HOB_GENERIC_HEADER *)At;
    if (At == End) {
      if (Header->HobType != EFI_HOB_TYPE_END_OF_HOB_LIST ||
          Header->HobLength != sizeof (*Header) || Header->Reserved != 0 ||
          FdCount != 1 || GuidCount != (Published ? 1U : 0U))
        return EFI_COMPROMISED_DATA;
      *ExpectedData = End + sizeof (EFI_HOB_GUID_TYPE);
      return EFI_SUCCESS;
    }
    Length = Header->HobLength;
    if (Header->Reserved != 0 || Header->HobType == EFI_HOB_TYPE_END_OF_HOB_LIST ||
        !S7pLowFdHobSpanValid (At, End, (unsigned int)Length))
      return EFI_COMPROMISED_DATA;
    if (Header->HobType == EFI_HOB_TYPE_MEMORY_ALLOCATION) {
      if (Length < sizeof (EFI_HOB_MEMORY_ALLOCATION)) return EFI_COMPROMISED_DATA;
      Allocation = (EFI_HOB_MEMORY_ALLOCATION *)Header;
      Base = Allocation->AllocDescriptor.MemoryBaseAddress;
      Bytes = Allocation->AllocDescriptor.MemoryLength;
      if (Bytes > MAX_UINT64 - Base) return EFI_COMPROMISED_DATA;
      if (Base < Helper + S7P_LOW_FD_SLOT && Helper < Base + Bytes) {
        if (Base != S7P_LOW_FD_BASE || Bytes != S7P_LOW_FD_SIZE ||
            Allocation->AllocDescriptor.MemoryType != EfiBootServicesCode)
          return EFI_COMPROMISED_DATA;
        ++FdCount;
      }
    } else if (Header->HobType == EFI_HOB_TYPE_GUID_EXTENSION) {
      if (Length < sizeof (EFI_HOB_GUID_TYPE)) return EFI_COMPROMISED_DATA;
      GuidHob = (EFI_HOB_GUID_TYPE *)Header;
      if (CompareGuid (&GuidHob->Name, &gArmMmuReplaceLiveTranslationEntryFuncGuid)) {
        ++GuidCount;
        if (!Published) return EFI_ALREADY_STARTED;
        if (Length != sizeof (EFI_HOB_GUID_TYPE) + sizeof (UINTN) ||
            *(UINTN *)(GuidHob + 1) != Helper || GuidCount != 1)
          return EFI_COMPROMISED_DATA;
      }
    }
    At += Length;
  }
  return EFI_COMPROMISED_DATA;
}
#endif

EFI_STATUS EFIAPI
S7pPublishLowFdMmuHelper (OUT UINTN *Selected)
{
#if S7P_LOW_FD_MMU_HELPER_ENABLE
  EFI_STATUS Status;
  VOID *Data;
  UINTN Helper = (UINTN)S7pLowFdReplaceLiveTranslationEntry;
  UINTN BeforeData, AfterData;
  UINT64 FdBase = FixedPcdGet64 (PcdFdBaseAddress);
  UINT64 FdSize = FixedPcdGet32 (PcdFdSize);
  UINT32 Body;
  if (Selected == NULL) return EFI_INVALID_PARAMETER;
  *Selected = 0;
  /* Validate the symbol range before reading its linked size word. */
  if (!S7pLowFdLayoutValid (FdBase, FdSize, Helper, S7P_LOW_FD_BODY) ||
      (UINTN)&S7pLowFdReplaceLiveTranslationEntrySize != Helper + S7P_LOW_FD_BODY)
    return EFI_COMPROMISED_DATA;
  Body = S7pLowFdReplaceLiveTranslationEntrySize;
  if (!S7pLowFdLayoutValid (FdBase, FdSize, Helper, Body)) return EFI_COMPROMISED_DATA;
  Status = ValidateHobState (FALSE, Helper, &BeforeData);
  if (EFI_ERROR (Status)) return Status;
  /* FD is DRAM, not NOR. Publish existing immutable code to PoC and I-cache.
   * No new page allocation or code copy is performed. The platform shim already
   * publishes the whole FD; these bounded calls additionally cover this body.
   */
  WriteBackDataCacheRange ((VOID *)Helper, Body);
  InvalidateInstructionCacheRange ((VOID *)Helper, Body);
  Data = BuildGuidDataHob (&gArmMmuReplaceLiveTranslationEntryFuncGuid,
                          &Helper, sizeof (Helper));
  if ((UINTN)Data != BeforeData || *(UINTN *)Data != Helper)
    return EFI_COMPROMISED_DATA;
  Status = ValidateHobState (TRUE, Helper, &AfterData);
  if (EFI_ERROR (Status)) return Status;
  if (AfterData != BeforeData + sizeof (EFI_HOB_GUID_TYPE) + sizeof (UINTN))
    return EFI_COMPROMISED_DATA;
  *Selected = Helper;
  return EFI_SUCCESS;
#else
  if (Selected != NULL) *Selected = 0;
  return EFI_UNSUPPORTED;
#endif
}

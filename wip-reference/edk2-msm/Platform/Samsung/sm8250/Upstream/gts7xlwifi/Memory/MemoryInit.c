/** Actual MMU mappings and resource HOBs, no fixed diagnostic IRQ ownership.
 * Standard ArmGicDxe intentionally receives writable GICD/GICR windows.
 * SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiPei.h>
#include <Library/ArmMmuLib.h>
#include <Library/BaseLib.h>
#include <Library/HobLib.h>
#include <Library/PlatformMemoryMapLib.h>
EFI_STATUS EFIAPI MemoryPeim (EFI_PHYSICAL_ADDRESS Base, UINT64 Bytes) {
  ARM_MEMORY_REGION_DESCRIPTOR T[MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT];
  ARM_MEMORY_REGION_DESCRIPTOR_EX *M = GetPlatformMemoryMap ();
  VOID *TableBase; UINTN TableBytes; UINTN I, N = 0; UINT64 End = 0;
  RETURN_STATUS Status;
  if (Base != 0xC0000000 || Bytes != 0x0E000000) return EFI_INVALID_PARAMETER;
  for (I=0; I<MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT; I++) {
    if (M[I].Length == 0) break;
    if (M[I].Address < End || M[I].Length > MAX_UINT64-M[I].Address ||
        ((M[I].Address | M[I].Length) & EFI_PAGE_MASK)) return EFI_COMPROMISED_DATA;
    End = M[I].Address + M[I].Length;
  }
  if (I == MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT) return EFI_COMPROMISED_DATA;
  for (I=0; M[I].Length; I++) {
    if (M[I].HobOption != NoHob) {
      BuildResourceDescriptorHob (M[I].ResourceType,M[I].ResourceAttribute,M[I].Address,M[I].Length);
      if (M[I].ResourceType == EFI_RESOURCE_SYSTEM_MEMORY)
        BuildMemoryAllocationHob (M[I].Address,M[I].Length,M[I].MemoryType);
    }
    if (M[I].HobOption == HobOnlyNoCacheSetting) continue;
    if (N >= MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT-1) return EFI_OUT_OF_RESOURCES;
    T[N].PhysicalBase=M[I].Address; T[N].VirtualBase=M[I].Address;
    T[N].Length=M[I].Length; T[N++].Attributes=M[I].ArmAttributes;
  }
  T[N].PhysicalBase=0; T[N].VirtualBase=0; T[N].Length=0; T[N].Attributes=0;
  Status=ArmConfigureMmu(T,&TableBase,&TableBytes);
  if (RETURN_ERROR(Status)) return (EFI_STATUS)Status;
  Status=ArmSetMemoryRegionNoExec(0x9C000000,0x2400000);
  if (RETURN_ERROR(Status)) return (EFI_STATUS)Status;
  Status=ArmSetMemoryRegionReadOnly(0x146BF000,0x1000);
  if (RETURN_ERROR(Status)) return (EFI_STATUS)Status;
  return EFI_SUCCESS;
}

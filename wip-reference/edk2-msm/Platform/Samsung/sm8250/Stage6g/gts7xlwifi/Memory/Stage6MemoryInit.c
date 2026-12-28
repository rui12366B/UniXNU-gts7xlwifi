/** @file
  Stage-5d inherited timer IRQ map for a bounded BSP timer IRQ experiment.
  Checks are ordinary branches, not DEBUG-only assertions. This code maps but does not read GIC registers.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <PiPei.h>
#include <Library/ArmMmuLib.h>
#include <Library/BaseLib.h>
#include <Library/HobLib.h>
#include <Library/PlatformMemoryMapLib.h>
#include <Library/PcdLib.h>
#include "../../../Library/gts7xlwifi/PlatformMemoryMapLib/Gts7xlwifiMemoryProfile.h"

EFI_STATUS
EFIAPI
MemoryPeim (IN EFI_PHYSICAL_ADDRESS UefiMemoryBase, IN UINT64 UefiMemorySize)
{
  ARM_MEMORY_REGION_DESCRIPTOR Tables[MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT];
  ARM_MEMORY_REGION_DESCRIPTOR_EX *Map;
  VOID *TranslationTableBase;
  UINTN TranslationTableSize;
  UINTN Index;
  UINTN Count;
  UINT64 PreviousEnd;
  UINT64 ProbeFramebufferBytes;
  RETURN_STATUS Status;

  // Each diagnostic target selects exactly one writer and one mapped extent.
  if ((FeaturePcdGet (PcdGts7xlwifiVisualProbe) +
       FeaturePcdGet (PcdGts7xlwifiFullScreenProbe) +
       FeaturePcdGet (PcdGts7xlwifiStage1Console)) > 1) {
    CpuDeadLoop ();
  }
  ProbeFramebufferBytes = 0;
  if (FeaturePcdGet (PcdGts7xlwifiFullScreenProbe) ||
      FeaturePcdGet (PcdGts7xlwifiStage1Console)) {
    // 2800 * 1752 * 4 bytes, rounded up only for page mapping. The full-screen
    // writer stores 0x012B6A00 bytes and leaves the final 1536 mapped bytes alone.
    ProbeFramebufferBytes = 0x012B7000;
  } else if (FeaturePcdGet (PcdGts7xlwifiVisualProbe)) {
    ProbeFramebufferBytes = 0x00040000;
  }

  // This target is deliberately fixed to the independently checked board map.
  if (UefiMemoryBase != 0xC0000000 || UefiMemorySize != 0x0E000000 ||
      !Gts7xlwifiValidateMemoryProfile () ||
      Gts7xlwifiClassifyRange (0xC0000000, 0x10000000) != GtsRangeCandidateUnvalidated) {
    CpuDeadLoop ();
  }

  Map = GetPlatformMemoryMap ();
  Count = 0;
  PreviousEnd = 0;
  // Validate the entire table before publishing any descriptor.
  for (Index = 0; Index < MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT; Index++) {
    if (Map[Index].Length == 0) {
      break;
    }
    if (Map[Index].Address < PreviousEnd ||
        Map[Index].Length > MAX_UINT64 - Map[Index].Address ||
        ((Map[Index].Address | Map[Index].Length) & EFI_PAGE_MASK) != 0) {
      CpuDeadLoop ();
    }
    PreviousEnd = Map[Index].Address + Map[Index].Length;
  }
  if (Index == MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT) {
    CpuDeadLoop ();
  }

  for (Index = 0; Map[Index].Length != 0; Index++) {
    BuildResourceDescriptorHob (Map[Index].ResourceType,
      Map[Index].ResourceAttribute, Map[Index].Address, Map[Index].Length);
    if (Map[Index].ResourceType == EFI_RESOURCE_SYSTEM_MEMORY) {
      BuildMemoryAllocationHob (Map[Index].Address, Map[Index].Length,
        Map[Index].MemoryType);
    }
    if (Map[Index].HobOption == HobOnlyNoCacheSetting) {
      continue;
    }
    if (Count >= MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT - 1) {
      CpuDeadLoop ();
    }
    Tables[Count].PhysicalBase = Map[Index].Address;
    Tables[Count].VirtualBase = Map[Index].Address;
    Tables[Count].Length = Map[Index].Length;
    Tables[Count].Attributes = Map[Index].ArmAttributes;
    Count++;
  }
  if (ProbeFramebufferBytes != 0) {
    // These are narrowly bounded mappings of existing reserved firmware data,
    // never allocator memory. The real XBL map uses DEVICE for the IMEM cookie
    // page and WRITE_THROUGH for Display Reserved. All old mappings/caches are
    // invalidated at SEC entry; no alternative cache alias is created here.
    if (Count > MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT - 3) {
      CpuDeadLoop ();
    }
    Tables[Count].PhysicalBase = 0x146BF000;
    Tables[Count].VirtualBase = 0x146BF000;
    Tables[Count].Length = 0x1000;
    Tables[Count].Attributes = ARM_MEMORY_REGION_ATTRIBUTE_DEVICE;
    Count++;
    Tables[Count].PhysicalBase = 0x9C000000;
    Tables[Count].VirtualBase = 0x9C000000;
    Tables[Count].Length = ProbeFramebufferBytes;
    Tables[Count].Attributes = ARM_MEMORY_REGION_ATTRIBUTE_WRITE_THROUGH;
    Count++;
  }
  // Dedicated Stage6f target only: observed recovery/Android DT GIC windows.
  // Only the GICD control page and fixed BSP SGI page remain writable.
  // The backend revalidates BSP identity before any controller write.
  if (Count > MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT - 3) {
    CpuDeadLoop ();
  }
  Tables[Count].PhysicalBase = 0x17A00000;
  Tables[Count].VirtualBase = 0x17A00000;
  Tables[Count].Length = 0x00010000;
  Tables[Count].Attributes = ARM_MEMORY_REGION_ATTRIBUTE_DEVICE;
  Count++;
  Tables[Count].PhysicalBase = 0x17A60000;
  Tables[Count].VirtualBase = 0x17A60000;
  Tables[Count].Length = 0x00100000;
  Tables[Count].Attributes = ARM_MEMORY_REGION_ATTRIBUTE_DEVICE;
  Count++;
  Tables[Count].PhysicalBase = 0;
  Tables[Count].VirtualBase = 0;
  Tables[Count].Length = 0;
  Tables[Count].Attributes = 0;
  Status = ArmConfigureMmu (Tables, &TranslationTableBase, &TranslationTableSize);
  if (RETURN_ERROR (Status)) {
    CpuDeadLoop ();
  }
  if (ProbeFramebufferBytes != 0) {
    // The common WT enum does not imply execute-never. Apply that separately;
    // the cookie page is also read-only because this probe only consumes it.
    Status = ArmSetMemoryRegionNoExec (0x9C000000, ProbeFramebufferBytes);
    if (RETURN_ERROR (Status)) {
      CpuDeadLoop ();
    }
    Status = ArmSetMemoryRegionReadOnly (0x146BF000, 0x1000);
    if (RETURN_ERROR (Status)) {
      CpuDeadLoop ();
    }
  }
  Status = ArmSetMemoryRegionReadOnly (0x17A01000, 0xF000);
  if (RETURN_ERROR (Status)) { CpuDeadLoop (); }
  Status = ArmSetMemoryRegionNoExec (0x17A00000, 0x10000);
  if (RETURN_ERROR (Status)) { CpuDeadLoop (); }
  Status = ArmSetMemoryRegionReadOnly (0x17A60000, 0x10000);
  if (RETURN_ERROR (Status)) { CpuDeadLoop (); }
  Status = ArmSetMemoryRegionReadOnly (0x17A71000, 0xEF000);
  if (RETURN_ERROR (Status)) { CpuDeadLoop (); }
  Status = ArmSetMemoryRegionNoExec (0x17A60000, 0x100000);
  if (RETURN_ERROR (Status)) { CpuDeadLoop (); }
  return EFI_SUCCESS;
}

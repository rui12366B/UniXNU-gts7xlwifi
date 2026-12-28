/** @file
  Inspect compiled-in board evidence using an already-running UEFI console.
  No tablet hardware, block, filesystem, variables, or MMIO is accessed.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Library/UefiLib.h>
#include "Gts7xlwifiMemoryProfile.h"

EFI_STATUS
EFIAPI
UefiMain (IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
{
  const GTS7XLWIFI_MEMORY_PROFILE *Profile;
  UINTN Index;

  (void)ImageHandle;
  (void)SystemTable;
  Profile = Gts7xlwifiGetMemoryProfile ();
  Print (L"SM-T970 memory evidence check; not tablet firmware.\r\n");
  Print (L"%a\r\n", Profile->Model);
  Print (L"Recovery FDT SHA256: %a\r\n", Profile->EvidenceSha256);
  if (!Gts7xlwifiValidateMemoryProfile ()) {
    Print (L"FAIL: compiled evidence table is inconsistent.\r\n");
    return EFI_COMPROMISED_DATA;
  }
  Print (L"Evidence table valid: %u banks, %u protected ranges, %u unplaced pools.\r\n",
         Profile->DramCount, Profile->ProtectedCount, Profile->UnplacedDynamicPoolCount);
  for (Index = 0; Index < Profile->DramCount; Index++) {
    Print (L"%a: start 0x%lx length 0x%lx\r\n",
           Profile->Dram[Index].Name, Profile->Dram[Index].Start, Profile->Dram[Index].Length);
  }
  Print (L"No range is certified allocatable. FD/stack/heap/GOP handoff remain unvalidated.\r\n");
  Print (L"Success validates offline evidence only, not UEFI or Windows boot on this tablet.\r\n");
  return EFI_SUCCESS;
}

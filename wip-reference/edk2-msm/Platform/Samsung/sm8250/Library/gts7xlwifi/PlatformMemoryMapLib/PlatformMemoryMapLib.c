/** @file
  Experimental SM-T970 8-GB stage-0 memory map. NOT BOOT VALIDATED.

  The sole allocatable window is inside observed DRAM and outside the union of
  live recovery and selected Android static reservations. This establishes a
  candidate, not the lifetime of every Samsung bootloader allocation. All other
  observed DRAM is reserved and omitted from MMU mappings. Do not generalize to
  another RAM size, board revision, or bootloader without new evidence.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Library/PlatformMemoryMapLib.h>

STATIC ARM_MEMORY_REGION_DESCRIPTOR_EX mMap[] = {
  // Name, base, length, HOB policy, resource, attributes, EFI type, MMU type.
  { "ProtectedLowDram", 0x80000000, 0x3BB00000, HobOnlyNoCacheSetting, MEM_RES, 0, Reserv, WRITE_BACK },
  // 0xBBB00000..0xC0000000 is absent from the captured DRAM banks.
  { "CandidatePool",    0xC0000000, 0x0DFC0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK },
  { "UEFI Stack",       0xCDFC0000, 0x00040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK },
  { "UEFI FD",          0xCE000000, 0x00700000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK },
  { "CandidateGuard1",  0xCE700000, 0x00900000, HobOnlyNoCacheSetting, MEM_RES, 0, Reserv, WRITE_BACK },
  { "CPU Vectors",      0xCF000000, 0x00010000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK },
  { "FDT Pointer",      0xCF010000, 0x00001000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK },
  { "CandidateGuard2",  0xCF011000, 0x0000F000, HobOnlyNoCacheSetting, MEM_RES, 0, Reserv, WRITE_BACK },
  { "Stage0 Checkpoint",0xCF020000, 0x00010000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK },
  { "CandidateGuard3",  0xCF030000, 0x00FD0000, HobOnlyNoCacheSetting, MEM_RES, 0, Reserv, WRITE_BACK },
  { "ProtectedMidDram", 0xD0000000, 0xB0000000, HobOnlyNoCacheSetting, MEM_RES, 0, Reserv, WRITE_BACK },
  { "ProtectedHighDram",0x180000000ULL, 0x100000000ULL, HobOnlyNoCacheSetting, MEM_RES, 0, Reserv, WRITE_BACK },
  { "End", 0, 0, NoHob, 0, 0, 0, 0 }
};

ARM_MEMORY_REGION_DESCRIPTOR_EX *
GetPlatformMemoryMap (VOID)
{
  return mMap;
}

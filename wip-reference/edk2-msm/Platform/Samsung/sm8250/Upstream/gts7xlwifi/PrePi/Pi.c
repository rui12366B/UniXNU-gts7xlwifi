/* SM-T970 stage-0 local copy of Silicon/Qualcomm/QcomPkg/PrePi/Pi.c;
 * upstream implementation retained except explicit fail-stop checks in Pi.c.
 * Experimental memory allocations and device entry remain unvalidated.
 */
// Pi.c: Entry point for SEC(Security).

#include <PiPei.h>
#include <Pi/PiBootMode.h>

#include <Library/PrePiLib.h>
#include <Library/BaseLib.h>
#include <Library/PrintLib.h>
#include <Library/PrePiHobListPointerLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/PlatformPrePiLib.h>

#include <Ppi/GuidedSectionExtraction.h>

#include "Pi.h"
#include "S7pLowFdMmuGate.h"
#if S7P_LOW_FD_MMU_HELPER_ENABLE
EFI_STATUS EFIAPI S7pPublishLowFdMmuHelper (OUT UINTN *Selected);
#endif
#include "../EarlyProgress/S7pEarlyProgress.h"

#define IS_XIP()  (((UINT64)FixedPcdGet64 (PcdFdBaseAddress) > mSystemMemoryEnd) ||\
                  ((FixedPcdGet64 (PcdFdBaseAddress) + FixedPcdGet32 (PcdFdSize)) <= FixedPcdGet64 (PcdSystemMemoryBase)))

UINT64  mSystemMemoryEnd = FixedPcdGet64 (PcdSystemMemoryBase) +
                           FixedPcdGet64 (PcdSystemMemorySize) - 1;

VOID EFIAPI ProcessLibraryConstructorList(VOID);

VOID
PrePiMain(
  IN VOID *StackBase,
  IN UINTN StackSize
  )
{

  EFI_HOB_HANDOFF_INFO_TABLE *HobList;
  EFI_STATUS                  Status;

  UINTN UefiMemoryBase = 0;
  UINTN UefiMemorySize = 0;

  // Architecture-specific initialization
  // Enable Floating Point
  ArmEnableVFP();

  if (ArmReadCurrentEL() == AARCH64_EL2) {
    // Trap General Exceptions. All exceptions that would be routed to EL1 are routed to EL2
    ArmWriteHcr(ARM_HCR_TGE);

    /* Enable Timer access for non-secure EL1 and EL0
       The cnthctl_el2 register bits are architecturally
       UNKNOWN on reset.
       Disable event stream as it is not in use at this stage
    */
    ArmWriteCntHctl(CNTHCTL_EL2_EL1PCTEN | CNTHCTL_EL2_EL1PCEN);
  }

  /* Enable program flow prediction, if supported */
  ArmEnableBranchPrediction();

  // Declare UEFI region
  UefiMemoryBase = FixedPcdGet32(PcdUefiMemPoolBase);
  UefiMemorySize = FixedPcdGet32(PcdUefiMemPoolSize);
  // Keep the actual assembly stack and the HOB-reserved stack identical.
  if ((UINTN)StackBase != UefiMemoryBase + UefiMemorySize - StackSize) {
    CpuDeadLoop ();
  }

  DEBUG(
      (EFI_D_INFO | EFI_D_LOAD,
       "UEFI Memory Base = 0x%llx, Size = 0x%llx \n"
       "Stack Base = 0x%llx, Stack Size = 0x%llx \n",
       UefiMemoryBase, UefiMemorySize, StackBase, StackSize));

  // The PHIT describes the allocator resource, not the adjacent stack resource.
  // DXE subtracts EfiMemoryTop from the end of the resource containing the free
  // interval. Including the separately described stack would underflow there.
  // The stack itself is published below using BuildStackHob.
  HobList = HobConstructor(
      (VOID *)UefiMemoryBase, UefiMemorySize - StackSize, (VOID *)UefiMemoryBase,
      StackBase);

  PrePeiSetHobList (HobList);

  // Invalidate cache
  InvalidateDataCacheRange(
      (VOID *)(UINTN)PcdGet64(PcdFdBaseAddress), PcdGet32(PcdFdSize));

  // Initialize MMU
  S7pEarlyProgressShow ("SEC BEFORE MMU", "CONFIGURE REAL MEMORY", "", "");
  Status = MemoryPeim(UefiMemoryBase, UefiMemorySize);
  if (EFI_ERROR (Status)) {
    CpuDeadLoop ();
  }

  S7pEarlyProgressShow ("SEC AFTER MMU", "REAL MEMORY INITIALIZED", "", "");

  // Add HOBs
  BuildStackHob ((UINTN)StackBase, StackSize);

  // TODO: Call CpuPei as a library
  BuildCpuHob (ArmGetPhysicalAddressBits (), PcdGet8 (PcdPrePiCpuIoSize));

  // Set the Boot Mode
  SetBootMode (BOOT_WITH_DEFAULT_SETTINGS);

  // Initialize Platform HOBs (CpuHob and FvHob)
  DEBUG((EFI_D_INFO, "PlatformPeim In \n"));
  Status = PlatformPeim();
  if (EFI_ERROR (Status)) {
    CpuDeadLoop ();
  }

  // Now, the HOB List has been initialized, we can register performance information
  // PERF_START (NULL, "PEI", NULL, StartTimeStamp);

  // SEC phase needs to run library constructors by hand.
  ProcessLibraryConstructorList();

#if S7P_LOW_FD_MMU_HELPER_ENABLE
  {
    UINTN Selected;
    CHAR8 Detail[64];
    Status = S7pPublishLowFdMmuHelper (&Selected);
    if (EFI_ERROR (Status)) {
      S7pEarlyProgressShow ("SEC LOW HELPER REJECT", "GUID OR FD VALIDATION FAILED", "", "");
      CpuDeadLoop ();
    }
    AsciiSPrint (Detail, sizeof (Detail), "HELPER %016lx SIZE 0154", (UINT64)Selected);
    S7pEarlyProgressShow ("SEC LOW FD HELPER", "CANONICAL GUID HOB READY", Detail, "");
  }
#endif

  // Assume the FV that contains the SEC (our code) also contains a compressed FV.
  DEBUG((EFI_D_INFO, "DecompressFirstFv In \n"));
  Status = DecompressFirstFv();
  if (EFI_ERROR (Status)) {
    CpuDeadLoop ();
  }

  // Load the DXE Core and transfer control to it
  DEBUG((EFI_D_INFO, "LoadDxeCoreFromFv In \n"));
  S7pEarlyProgressShow ("SEC BEFORE DXE", "FV DECOMPRESSED", "", "");
  Status = LoadDxeCoreFromFv(NULL, 0);
  if (EFI_ERROR (Status)) {
    CpuDeadLoop ();
  }
}

VOID
CEntryPoint(
  IN VOID *StackBase,
  IN UINTN StackSize
  )
{
  S7pEarlyProgressShow ("SEC ENTRY", "C ENTRYPOINT", "", "");

  // Do platform specific initialization here
  PlatformInitialize();

  // Goto primary Main.
  PrePiMain(StackBase, StackSize);

  // Fail closed if DXE loading returns, even with a null DebugLib.
  CpuDeadLoop ();
}

VOID
SecondaryCEntryPoint(
  IN  UINTN  MpId
  )
{
  // We must never get into this function on UniCore system
  CpuDeadLoop ();
}

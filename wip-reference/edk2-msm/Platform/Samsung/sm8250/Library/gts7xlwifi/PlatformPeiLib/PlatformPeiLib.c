/** @file
  Publish only the stage-0 firmware volume.

  The donor platform also publishes a fixed information-block address and a
  proprietary shared-library interface. This diagnostic target has no binary
  consumers for those interfaces and does not publish them.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiPei.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>

EFI_STATUS
EFIAPI
PlatformPeim (
  VOID
  )
{
  BuildFvHob (FixedPcdGet64 (PcdFvBaseAddress), FixedPcdGet32 (PcdFvSize));
  return EFI_SUCCESS;
}

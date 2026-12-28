/** @file
  Device-local platform hook for the untested SM-T970 stage-0 target.

  The SM8250 donor hook initializes framebuffer cursor memory and changes the
  watchdog register. Neither operation belongs in this initial target. Entry
  code still writes its separately reserved stack, vectors, and FDT pointer;
  this hook does not validate those allocations or the device boot path.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Base.h>
#include <Library/PlatformPrePiLib.h>

VOID
PlatformInitialize (
  VOID
  )
{
  // Preserve firmware peripheral state until a device-specific driver is tested.
}

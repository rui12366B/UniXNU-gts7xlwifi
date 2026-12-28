/** Pure bounded redistributor interpretation; no I/O. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "Stage3Policy.h"

UINT64 Stage3AffinityFromMpidr (UINT64 Mpidr)
{
  return ((Mpidr >> 8) & 0xFF000000ULL) | (Mpidr & 0xFFFFFFULL);
}

EFI_STATUS Stage3AcceptRedist (S7P_STAGE3_SCAN *Scan, UINT64 Base, UINT64 Typer)
{
  UINT64 Stride, Affinity, I, End;
  if (Scan == NULL || Scan->Count >= 8 || Scan->Complete ||
      Base != Scan->NextBase || Base < S7P_STAGE3_GICR_BASE ||
      Base > S7P_STAGE3_GICR_BASE + S7P_STAGE3_GICR_BYTES - 0x20000) {
    return EFI_INVALID_PARAMETER;
  }
  End = S7P_STAGE3_GICR_BASE + S7P_STAGE3_GICR_BYTES;
  Stride = (Typer & BIT1) ? 0x40000 : 0x20000;
  if (Stride > End - Base) { return EFI_BAD_BUFFER_SIZE; }
  Affinity = Typer >> 32;
  for (I = 0; I < Scan->Count; I++) {
    if (Scan->Affinity[I] == Affinity) { return EFI_COMPROMISED_DATA; }
  }
  Scan->Affinity[Scan->Count] = Affinity;
  if (Affinity == Scan->BspAffinity) { Scan->BspIndex = Scan->Count; }
  Scan->Count++;
  Scan->NextBase = Base + Stride;
  if ((Typer & BIT4) != 0) {
    Scan->Complete = TRUE;
    return Scan->BspIndex < Scan->Count ? EFI_SUCCESS : EFI_NOT_FOUND;
  }
  if (Scan->Count == 8 || Scan->NextBase > End - 0x20000) { return EFI_BAD_BUFFER_SIZE; }
  return EFI_SUCCESS;
}

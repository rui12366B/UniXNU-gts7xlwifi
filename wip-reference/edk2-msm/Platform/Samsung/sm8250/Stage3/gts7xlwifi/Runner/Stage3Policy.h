/** Pure bounds/identity policy. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE3_POLICY_H_
#define S7P_STAGE3_POLICY_H_
#include "Stage3Common.h"
typedef struct {
  UINT64 NextBase, BspAffinity, BspIndex, Count;
  UINT64 Affinity[8];
  BOOLEAN Complete;
} S7P_STAGE3_SCAN;
UINT64 Stage3AffinityFromMpidr (UINT64 Mpidr);
EFI_STATUS Stage3AcceptRedist (S7P_STAGE3_SCAN *Scan, UINT64 Base, UINT64 Typer);
#endif

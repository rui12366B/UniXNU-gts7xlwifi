/** Pure, bounded ICC read-state policy. SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_STAGE4_ICC_POLICY_H
#define S7P_STAGE4_ICC_POLICY_H
#include "Stage4Common.h"
#include "S7pGuard.h"
EFI_STATUS Stage4IccBegin (volatile S7P_STAGE4_RECORD *Record, UINTN Index);
EFI_STATUS Stage4IccAccept (volatile S7P_STAGE4_RECORD *Record, UINTN Index,
  UINTN Outcome, CONST S7P_GUARD_RESULT *Result);
#endif

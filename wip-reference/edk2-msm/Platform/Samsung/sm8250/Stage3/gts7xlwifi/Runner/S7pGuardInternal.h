/** SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef S7P_GUARD_INTERNAL_H
#define S7P_GUARD_INTERNAL_H
#include "S7pGuard.h"
#define S7P_GUARD_KIND_BRK 1ULL
#define S7P_GUARD_KIND_LOAD32 2ULL
#define S7P_GUARD_KIND_LOAD64 3ULL
#define S7P_GUARD_KIND_MRS 4ULL
typedef struct {
  UINT64 Kind, RegisterId, Address, Operation, Selector;
} S7P_GUARD_DESCRIPTOR;
STATIC_ASSERT (sizeof (S7P_GUARD_DESCRIPTOR) == 40, "Private descriptor ABI");
BOOLEAN EFIAPI S7pGuardAcceptFault (CONST S7P_GUARD_DESCRIPTOR *Desc, CONST S7P_GUARD_RESULT *Result);
// Private assembly backend: never expose as a public arbitrary-load API.
UINTN EFIAPI S7pGuardExecute (CONST S7P_GUARD_DESCRIPTOR *Desc, S7P_GUARD_RESULT *Result);
#endif

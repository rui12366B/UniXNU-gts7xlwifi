/** @file
  Captured SM-T970 memory evidence, not an allocator or a hardware driver.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef GTS7XLWIFI_MEMORY_PROFILE_H_
#define GTS7XLWIFI_MEMORY_PROFILE_H_

#ifdef GTS7XLWIFI_HOST_CHECK
#include <stddef.h>
#include <stdint.h>
typedef uint64_t UINT64;
typedef size_t UINTN;
typedef char CHAR8;
#else
#include <Base.h>
#endif

typedef struct {
  const CHAR8 *Name;
  UINT64 Start;
  UINT64 Length;
} GTS7XLWIFI_RANGE;

typedef struct {
  const CHAR8 *Model;
  const CHAR8 *EvidenceSha256;
  const GTS7XLWIFI_RANGE *Dram;
  UINTN DramCount;
  const GTS7XLWIFI_RANGE *Protected;
  UINTN ProtectedCount;
  UINTN UnplacedDynamicPoolCount;
  UINT64 DeclaredDramBytes;
} GTS7XLWIFI_MEMORY_PROFILE;

typedef enum {
  GtsRangeInvalid = 0,
  GtsRangeOutsideObservedDram,
  GtsRangeProtected,
  GtsRangeCandidateUnvalidated
} GTS7XLWIFI_RANGE_RESULT;

const GTS7XLWIFI_MEMORY_PROFILE *Gts7xlwifiGetMemoryProfile (void);

/* Pure table validation; success does not authorize physical memory writes. */
int Gts7xlwifiValidateMemoryProfile (void);

/* Classifies a page-aligned range against observed static evidence only.
   There is intentionally no "safe" or "allocatable" result. Dynamic pools,
   bootloader live allocations, FD/stack lifetime and cache policy are unknown.
   Ranges crossing observed bank boundaries are conservatively rejected. */
GTS7XLWIFI_RANGE_RESULT Gts7xlwifiClassifyRange (UINT64 Start, UINT64 Length);

#endif

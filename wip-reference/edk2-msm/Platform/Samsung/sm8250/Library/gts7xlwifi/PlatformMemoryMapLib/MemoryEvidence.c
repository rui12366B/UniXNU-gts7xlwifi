/** @file
  SM-T970 stage-0 memory evidence validator.
  This file does not implement GetPlatformMemoryMap(), install HOBs, map memory,
  access physical addresses, or expose any conventional-memory descriptors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include "Gts7xlwifiMemoryProfile.h"
#include "BoardMemoryData.inc"

#define ARRAY_COUNT(Array) (sizeof (Array) / sizeof ((Array)[0]))
#define MAX_U64_VALUE      ((UINT64)~(UINT64)0)

static const GTS7XLWIFI_MEMORY_PROFILE mProfile = {
  "SM-T970 / gts7xlwifi / board 8,6 / SM8250 v2.1",
  "f3e1ba3e24b55680c5de19709c8d981462896d1cbc8a5b100a4d9d64527dd3c7",
  mObservedDram,
  ARRAY_COUNT (mObservedDram),
  mProtectedRanges,
  ARRAY_COUNT (mProtectedRanges),
  13,
  8517582848ULL
};

static int
RangeValid (UINT64 Start, UINT64 Length)
{
  return Length != 0 && Length <= MAX_U64_VALUE - Start &&
         ((Start | Length) & 0xfffULL) == 0;
}

static int
WithinOneObservedBank (UINT64 Start, UINT64 Length)
{
  UINTN Index;

  for (Index = 0; Index < mProfile.DramCount; Index++) {
    const GTS7XLWIFI_RANGE *Bank = &mProfile.Dram[Index];
    if (Start >= Bank->Start && Start + Length <= Bank->Start + Bank->Length) {
      return 1;
    }
  }
  return 0;
}

const GTS7XLWIFI_MEMORY_PROFILE *
Gts7xlwifiGetMemoryProfile (void)
{
  return &mProfile;
}

int
Gts7xlwifiValidateMemoryProfile (void)
{
  UINTN Index;
  UINT64 Total = 0;

  for (Index = 0; Index < mProfile.DramCount; Index++) {
    const GTS7XLWIFI_RANGE *Bank = &mProfile.Dram[Index];
    if (!RangeValid (Bank->Start, Bank->Length) ||
        Bank->Length > MAX_U64_VALUE - Total) {
      return 0;
    }
    if (Index != 0 && mProfile.Dram[Index-1].Start +
        mProfile.Dram[Index-1].Length > Bank->Start) {
      return 0;
    }
    Total += Bank->Length;
  }
  if (Total != mProfile.DeclaredDramBytes) {
    return 0;
  }
  for (Index = 0; Index < mProfile.ProtectedCount; Index++) {
    const GTS7XLWIFI_RANGE *Region = &mProfile.Protected[Index];
    if (!RangeValid (Region->Start, Region->Length) ||
        !WithinOneObservedBank (Region->Start, Region->Length)) {
      return 0;
    }
    /* Reservations can overlap: splash and display dump are a captured alias. */
    if (Index != 0 && mProfile.Protected[Index-1].Start > Region->Start) {
      return 0;
    }
  }
  return 1;
}

GTS7XLWIFI_RANGE_RESULT
Gts7xlwifiClassifyRange (UINT64 Start, UINT64 Length)
{
  UINTN Index;

  if (!RangeValid (Start, Length) || !Gts7xlwifiValidateMemoryProfile ()) {
    return GtsRangeInvalid;
  }
  if (!WithinOneObservedBank (Start, Length)) {
    return GtsRangeOutsideObservedDram;
  }
  for (Index = 0; Index < mProfile.ProtectedCount; Index++) {
    const GTS7XLWIFI_RANGE *Region = &mProfile.Protected[Index];
    if (Start < Region->Start + Region->Length && Region->Start < Start + Length) {
      return GtsRangeProtected;
    }
  }
  return GtsRangeCandidateUnvalidated;
}

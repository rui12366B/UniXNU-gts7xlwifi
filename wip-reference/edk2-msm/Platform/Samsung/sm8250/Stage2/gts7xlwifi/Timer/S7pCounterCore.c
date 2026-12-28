/** Pure bounded-counter arithmetic and polling. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pCounter.h"

EFI_STATUS S7pCounterValidateEnvironment (UINT64 El, UINT64 Mmfr0, UINT64 Frequency)
{
  if (El != 1 && El != 2) return EFI_UNSUPPORTED;
  // At EL1, ECV permits EL2 to trap CNTVCT. Do not read inaccessible EL2
  // controls or attempt the counter read on such a CPU. EL2 has direct access.
  if (El == 1 && (Mmfr0 >> 60) != 0) return EFI_UNSUPPORTED;
  if (Frequency < S7P_COUNTER_MIN_FREQUENCY ||
      Frequency > S7P_COUNTER_MAX_FREQUENCY) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}

EFI_STATUS S7pCounterWaitBounded (S7P_COUNTER_SAMPLE Sample, VOID *Context,
  UINT64 Frequency, UINT32 TickNumber, UINT32 TotalReadBudget,
  UINT32 StalledReadBudget, S7P_COUNTER_WAIT *Result)
{
  UINT64 Product, Delta, Last;
  UINT32 Stalled = 0;
  if (Result == NULL) return EFI_INVALID_PARAMETER;
  Result->First = 0; Result->Last = 0; Result->Target = 0; Result->Reads = 0;
  Result->Status = EFI_INVALID_PARAMETER;
  if (Sample == NULL || StalledReadBudget == 0 ||
      StalledReadBudget > S7P_COUNTER_STALLED_READ_BUDGET ||
      Frequency < S7P_COUNTER_MIN_FREQUENCY ||
      Frequency > S7P_COUNTER_MAX_FREQUENCY) return Result->Status;
  // ceil(TickNumber * Frequency / 100000): each protocol tick is 10us.
  // UINT32_MAX * 1GHz fits UINT64, including the rounding addition.
  Product = (UINT64)TickNumber * Frequency;
  Result->Target = (Product + 99999ULL) / 100000ULL;
  Result->First = Sample (Context); Result->Last = Result->First; Result->Reads = 1;
  Result->Status = EFI_TIMEOUT;
  if (Result->Target == 0) { Result->Status = EFI_SUCCESS; return EFI_SUCCESS; }
  // A probe uses TotalReadBudget. Installed waits have no total cap: a healthy
  // long delay must not return early. A stuck counter still fails after a
  // bounded consecutive-read window. Every accepted progress increment is >=1,
  // so target * (StalledReadBudget + 1) bounds the total reads too (<2^64 here).
  while (TRUE) {
    if (TotalReadBudget != 0 && Result->Reads >= TotalReadBudget) break;
    Last = Sample (Context); Result->Reads++;
    Delta = Last - Result->Last;
    Result->Last = Last;
    // Modular subtraction accepts a real UINT64 wrap; a backwards jump of
    // less than half the counter range is rejected instead of fast success.
    if (Delta > MAX_UINT64 / 2) { Result->Status = EFI_DEVICE_ERROR; break; }
    if (Delta == 0) {
      Stalled++;
      if (Stalled >= StalledReadBudget) break;
    } else {
      Stalled = 0;
    }
    Delta = Last - Result->First;
    if (Delta > MAX_UINT64 / 2) { Result->Status = EFI_DEVICE_ERROR; break; }
    if (Delta >= Result->Target) { Result->Status = EFI_SUCCESS; break; }
  }
  return Result->Status;
}

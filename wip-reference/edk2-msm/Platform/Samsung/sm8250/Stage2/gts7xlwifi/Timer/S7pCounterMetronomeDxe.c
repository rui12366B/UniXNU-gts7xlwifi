/** Board-local genuine Metronome AP with finite polling. SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "S7pCounter.h"
#include <Protocol/Metronome.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC EFI_GUID mCounterGuid = S7P_COUNTER_PROTOCOL_GUID;
STATIC S7P_COUNTER_PROTOCOL mCounter;
STATIC EFI_METRONOME_ARCH_PROTOCOL mMetronome;
STATIC BOOLEAN mReady;
STATIC volatile S7P_COUNTER_RECORD *CONST mRecord =
  (volatile S7P_COUNTER_RECORD *)(UINTN)S7P_COUNTER_RECORD_ADDRESS;

STATIC VOID Publish (UINT64 Stage, EFI_STATUS Status)
{
  mRecord->Magic = 0; mRecord->Stage = Stage; mRecord->Status = Status;
  mRecord->Sequence++;
  MemoryFence ();
  mRecord->Magic = S7P_COUNTER_RECORD_MAGIC;
  WriteBackDataCacheRange ((VOID *)(UINTN)mRecord, sizeof (*mRecord));
}

STATIC UINT64 Sample (VOID *Context)
{
  (VOID)Context;
  return S7pReadVirtualCounter ();
}

STATIC EFI_STATUS EFIAPI ReadCounter (S7P_COUNTER_PROTOCOL *This, UINT64 *Value)
{
  if (This != &mCounter || Value == NULL) return EFI_INVALID_PARAMETER;
  if (!mReady) return EFI_NOT_READY;
  if (S7pReadCounterFrequency () != mCounter.Frequency) return EFI_DEVICE_ERROR;
  *Value = S7pReadVirtualCounter ();
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI WaitForTick (EFI_METRONOME_ARCH_PROTOCOL *This, UINT32 Ticks)
{
  S7P_COUNTER_WAIT Wait;
  EFI_STATUS Status;
  if (This != &mMetronome) return EFI_INVALID_PARAMETER;
  if (!mReady) return EFI_NOT_READY;
  mRecord->WaitCalls++; mRecord->LastWaitTicks = Ticks;
  mRecord->LastWaitStart = 0; mRecord->LastWaitEnd = 0;
  mRecord->LastWaitReads = 0; mRecord->LastWaitTarget = 0;
  mRecord->LastWaitStatus = EFI_NOT_READY;
  Publish (S7pCounterWaiting, EFI_NOT_READY);
  if (S7pReadCounterFrequency () != mCounter.Frequency) {
    Status = EFI_DEVICE_ERROR;
  } else {
    Status = S7pCounterWaitBounded (Sample, NULL, mCounter.Frequency, Ticks,
      0, S7P_COUNTER_STALLED_READ_BUDGET, &Wait);
    mRecord->LastWaitStart = Wait.First; mRecord->LastWaitEnd = Wait.Last;
    mRecord->LastWaitReads = Wait.Reads; mRecord->LastWaitTarget = Wait.Target;
    if (S7pReadCounterFrequency () != mCounter.Frequency) Status = EFI_DEVICE_ERROR;
  }
  mRecord->LastWaitStatus = Status;
  if (EFI_ERROR (Status)) mRecord->Failures++;
  Publish (S7pCounterWaitDone, Status);
  return Status;
}

STATIC EFI_METRONOME_ARCH_PROTOCOL mMetronome = { WaitForTick, S7P_COUNTER_TICK_PERIOD };

EFI_STATUS EFIAPI S7pCounterMetronomeEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  S7P_COUNTER_WAIT Probe;
  EFI_STATUS Status;
  EFI_HANDLE Handle = NULL;
  VOID *Existing = NULL;
  UINT64 El, Mmfr0, Frequency;
  (VOID)ImageHandle; (VOID)SystemTable;
  // Do not replace an existing AP or erase its evidence on duplicate entry.
  Status = gBS->LocateProtocol (&gEfiMetronomeArchProtocolGuid, NULL, &Existing);
  if (mReady || !EFI_ERROR (Status)) return EFI_ALREADY_STARTED;
  ZeroMem ((VOID *)(UINTN)mRecord, sizeof (*mRecord));
  mRecord->Version = S7P_COUNTER_REVISION; mRecord->Size = sizeof (*mRecord);
  mRecord->LastWaitStatus = EFI_NOT_READY;
  Publish (S7pCounterEntered, EFI_NOT_READY);
  El = S7pReadCurrentEl (); mRecord->CurrentEl = El;
  if (El != 1 && El != 2) { Status = EFI_UNSUPPORTED; goto Fail; }
  // This ID register has already been read by the existing SEC memory/MMU path.
  Mmfr0 = S7pReadMmfr0 (); mRecord->Mmfr0 = Mmfr0;
  if (El == 1 && (Mmfr0 >> 60) != 0) { Status = EFI_UNSUPPORTED; goto Fail; }
  Frequency = S7pReadCounterFrequency (); mRecord->Frequency = Frequency;
  Status = S7pCounterValidateEnvironment (El, Mmfr0, Frequency);
  if (EFI_ERROR (Status)) goto Fail;
  Publish (S7pCounterEnvironment, EFI_SUCCESS);
  Publish (S7pCounterProbing, EFI_NOT_READY);
  Status = S7pCounterWaitBounded (Sample, NULL, Frequency, 1,
    S7P_COUNTER_PROBE_READ_BUDGET, S7P_COUNTER_STALLED_READ_BUDGET, &Probe);
  mRecord->ProbeFirst = Probe.First; mRecord->ProbeLast = Probe.Last;
  mRecord->ProbeReads = Probe.Reads;
  if (S7pReadCounterFrequency () != Frequency) Status = EFI_DEVICE_ERROR;
  if (EFI_ERROR (Status)) goto Fail;
  mCounter.Revision = S7P_COUNTER_REVISION; mCounter.Frequency = Frequency;
  mCounter.Record = mRecord; mCounter.ReadCounter = ReadCounter;
  mReady = TRUE;
  Status = gBS->InstallMultipleProtocolInterfaces (&Handle,
    &mCounterGuid, &mCounter, &gEfiMetronomeArchProtocolGuid, &mMetronome, NULL);
  if (EFI_ERROR (Status)) { mReady = FALSE; goto Fail; }
  mRecord->Installed = 1;
  Publish (S7pCounterReady, EFI_SUCCESS);
  return EFI_SUCCESS;
Fail:
  mRecord->Failures++;
  Publish (S7pCounterFailed, Status);
  return Status;
}

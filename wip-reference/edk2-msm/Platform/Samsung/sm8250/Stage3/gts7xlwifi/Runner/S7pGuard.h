/** @file Bounded Stage3 probe contract; no arbitrary-address interface.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef S7P_GUARD_H
#define S7P_GUARD_H
#include <Base.h>

#define S7P_GUARD_VERSION 1ULL
#define S7P_GUARD_COMPLETED 0ULL
#define S7P_GUARD_RECOVERED 1ULL
#define S7P_GUARD_REJECTED 2ULL
#define S7P_GUARD_BRK_IMMEDIATE 0x7350U
#define S7P_GUARD_UNMAPPED_ADDRESS 0x40000000ULL
#define S7P_GUARD_MAX_FRAMES 8U

typedef enum {
  S7pGuardBrk = 1, S7pGuardUnmapped32 = 2,
  S7pGuardCurrentEl = 16, S7pGuardOriginalDaif = 17, S7pGuardOriginalVbar = 18,
  S7pGuardMpidr = 19, S7pGuardPfr0 = 20, S7pGuardMmfr0 = 21,
  S7pGuardCtr = 22, S7pGuardCntfrq = 23, S7pGuardHcr = 24,
  S7pGuardCnthctl = 25, S7pGuardCntvoff = 26, S7pGuardMidr = 27,
  S7pGuardSctlr = 28, S7pGuardTcr = 29, S7pGuardTtbr0 = 30,
  S7pGuardGicdPidr2 = 32, S7pGuardGicdIidr = 33,
  S7pGuardGicdTyper = 34, S7pGuardGicdCtlr = 35,
  S7pGuardGicrTyper = 48, S7pGuardGicrIidr = 49, S7pGuardGicrWaker = 50,
  S7pGuardGicrIgroup0 = 51, S7pGuardGicrIsenable0 = 52,
  S7pGuardGicrIgrpmod0 = 53, S7pGuardGicrIcfgr1 = 54
} S7P_GUARD_OPERATION;

typedef struct {
  UINT64 Version, Size, Operation, Selector;
  UINT64 Outcome, Value, CurrentEl, OriginalVbar, RestoredVbar;
  UINT64 OriginalDaif, RestoredDaif, Esr, Far, Elr, Spsr;
  UINT64 FaultPc, RecoveryPc, Address, Kind, Reserved;
} S7P_GUARD_RESULT;
STATIC_ASSERT (sizeof (S7P_GUARD_RESULT) == 160, "Guard result ABI");

// Caller supplies valid aligned writable RAM. No callbacks/BS inside the window.
// Unknown exceptions halt; no promise of recovery from higher-EL traps or stalls.
UINTN EFIAPI S7pGuardProbe (UINT64 Operation, UINT64 Selector, S7P_GUARD_RESULT *Result);
// Returns a discovered frame's offset from 0x17a60000, not a hardware access.
BOOLEAN EFIAPI S7pGuardGetFrameOffset (UINTN Index, UINT64 *Offset);
#endif

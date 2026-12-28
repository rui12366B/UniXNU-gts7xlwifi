/** Minimal diagnostic ACPI publisher. No kernel platform-support claim. */
#ifndef S7P_ACPI_H
#define S7P_ACPI_H
#include <Uefi.h>
#include "S7pPsciQuery.h"

#define S7P_ACPI_OWNERSHIP_GUID \
  {0xf8597bd7,0xc1c6,0x4c52,{0xbf,0xc1,0x6b,0x03,0x37,0x54,0xdf,0xcc}}
#define S7P_ACPI_MAGIC 0x3149504350375354ULL
#define S7P_ACPI_REVISION 1
#define S7P_ACPI_RECORD_BYTES 4096
#define S7P_ACPI_ALLOCATION_BYTES 65536
#define S7P_ACPI_ALLOCATION_PAGES 16
#define S7P_ACPI_RSDP_OFFSET 0
#define S7P_ACPI_XSDT_OFFSET 64
#define S7P_ACPI_FADT_OFFSET 128
#define S7P_ACPI_DSDT_OFFSET 416
#define S7P_ACPI_USED_BYTES 452
#define S7P_ACPI_MAP_CAPACITY 65536
#define S7P_ACPI_POOL_BASE 0xC0000000ULL
#define S7P_ACPI_POOL_END 0xCDFC0000ULL
#define S7P_ACPI_STATE_INSTALLING 1
#define S7P_ACPI_STATE_READY 2
#define S7P_ACPI_STATE_FAILED 255

/* No methods or mutable caller-selected flags. Fields are fixed before its
   sole installation and retained with the table allocation until terminal. */
typedef struct {
  UINT64 Magic, Revision, Bytes, ParentHandle, RecordAddress, RecordBytes;
  UINT64 PsciRecordAddress, AllocationBase, AllocationBytes;
  UINT64 RsdpAddress, XsdtAddress, FadtAddress, DsdtAddress, ArmBootArch;
} S7P_ACPI_OWNERSHIP;

typedef struct {
  UINT64 Magic, Revision, Bytes, State, Failure, Ready;
  UINT64 ParentHandle, SystemTable, BootServices, PsciRecordAddress, PsciRecordBytes;
  UINT64 PsciGateStatus, ArmBootArch, AllocationBase, AllocationBytes, AllocationPages;
  UINT64 AllocateStatus, GraphBuildStatus, GraphValid, TablesCrcStatus, TablesCrc;
  UINT64 RsdpAddress, XsdtAddress, FadtAddress, DsdtAddress;
  UINT64 RsdpBytes, XsdtBytes, FadtBytes, DsdtBytes;
  UINT64 PrivateHandle, PrivateInterface, PrivateInterfaceBytes, PrivateInstallStatus;
  UINT64 ConfigInstallStatus, ConfigMatches, ConfigTableAddress, ConfigTableEntries;
  UINT64 SystemTableCrcStatus, SystemTableCrcStored, SystemTableCrcComputed;
  UINT64 MapStatus, MapBuffer, MapCapacity, MapBytes, MapKey, MapStride, MapVersion;
  UINT64 MapCrcStatus, MapCrc, MapGuardBefore, MapGuardAfter, MapGuardsValid;
  UINT64 MapValid, MapDescriptorCount, ReclaimCoveredBytes;
  UINT64 RollbackAttempted, ConfigRemoveStatus, ConfigRemoved;
  UINT64 PrivateRemoveStatus, PrivateRemoved, FreePagesStatus, PagesFreed, Retained;
  UINT64 InstallCalls, CompleteCalls;
  UINT64 BeforeSystemTableCrcStatus, BeforeSystemTableCrcStored, BeforeSystemTableCrcComputed;
  UINT64 BeforeMapStatus, BeforeMapBuffer, BeforeMapCapacity, BeforeMapBytes, BeforeMapKey;
  UINT64 BeforeMapStride, BeforeMapVersion, BeforeMapCrcStatus, BeforeMapCrc;
  UINT64 BeforeMapGuardBefore, BeforeMapGuardAfter, BeforeMapGuardsValid, BeforeRangeConventional;
  UINT64 ParentImageStatus, ParentImageBase, ParentImageBytes, OwnedDataValid;
  UINT64 PrivateVerifyStatus;
  UINT64 Reserved[426];
} S7P_ACPI_RECORD;

/** Single BSP / single attempt, before EBS, called with normal parent IRQ/TPL.
    Requires unchanged real SMC evidence owned by the query module. Does not
    implement ACPI table protocol, ACPI1, MADT, GTDT, devices, reset or sleep.
    On failure Ready is zero; failed cleanup retains any referenced allocation.
    The parent Runner must stay resident for the private interface lifetime. */
EFI_STATUS EFIAPI S7pAcpiInstall (
  EFI_HANDLE ParentHandle, EFI_SYSTEM_TABLE *SystemTable,
  const volatile S7P_PSCI_QUERY_RECORD *Evidence
  );

const volatile S7P_ACPI_RECORD *EFIAPI S7pAcpiGetRecord (UINTN *Bytes);
#endif

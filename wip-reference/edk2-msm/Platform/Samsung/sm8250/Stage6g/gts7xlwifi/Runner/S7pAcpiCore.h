#ifndef S7P_ACPI_CORE_H
#define S7P_ACPI_CORE_H
#include "S7pAcpi.h"
/* Internal pure helpers; these do not publish tables or grant readiness. */
BOOLEAN S7pAcpiAllocationValid (UINT64 Base, UINT64 Bytes);
EFI_STATUS S7pAcpiBuildGraph (VOID *Buffer, UINTN Bytes, UINT64 PhysicalBase, UINT16 ArmBootArch);
BOOLEAN S7pAcpiGraphValid (const VOID *Buffer, UINTN Bytes, UINT64 PhysicalBase, UINT16 ArmBootArch);
BOOLEAN S7pAcpiMapValid (const VOID *Map, UINTN Bytes, UINTN Stride, UINT32 Version,
                       UINT64 Base, UINT64 AllocationBytes, UINT64 *Count, UINT64 *Covered);
BOOLEAN S7pAcpiBeforeMapValid (const VOID *Map, UINTN Bytes, UINTN Stride, UINT32 Version,
                             UINT64 Base, UINT64 AllocationBytes);
#endif

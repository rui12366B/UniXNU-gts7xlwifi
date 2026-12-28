/** @file
  SM-T970 chassis identity only. No posture signal, input driver or OS setting.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Protocol/Smbios.h>
#include <Library/UefiBootServicesTableLib.h>

// SMBIOS 2.7+ Type 3, no contained elements, SKU absent, Samsung string only.
// No new serial, asset tag, UUID, model, board or Type 1 identity is invented.
STATIC UINT8 mGts7ChassisRecord[] = {
  3, 0x16, 0, 0, 1, 0x20, 0, 0, 0, 2, 2, 2, 2,
  0, 0, 0, 0, 0, 0, 0, 0, 0,
  'S', 'a', 'm', 's', 'u', 'n', 'g', 0, 0
};

STATIC_ASSERT (OFFSET_OF (SMBIOS_TABLE_TYPE3, Type) == 5, "Type 3 byte offset");
STATIC_ASSERT (MiscChassisDetachable == 0x20, "DMTF detachable identity");
STATIC_ASSERT (sizeof (mGts7ChassisRecord) == 31, "Type 3 record and strings");

EFI_STATUS
EFIAPI
Gts7ChassisEntry (
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_SMBIOS_PROTOCOL *Smbios;
  EFI_SMBIOS_HANDLE Handle;
  EFI_SMBIOS_HANDLE NextHandle;
  EFI_SMBIOS_TYPE Type;
  EFI_SMBIOS_TABLE_HEADER *Record;
  EFI_SMBIOS_TABLE_HEADER *NextRecord;

  (VOID)SystemTable;
  Smbios = NULL;
  Status = gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, (VOID **)&Smbios);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (Smbios == NULL || Smbios->GetNext == NULL || Smbios->Add == NULL) {
    return EFI_DEVICE_ERROR;
  }
  if ((Smbios->MajorVersion < 2) ||
      ((Smbios->MajorVersion == 2) && (Smbios->MinorVersion < 7))) {
    return EFI_UNSUPPORTED;
  }

  Type = EFI_SMBIOS_TYPE_SYSTEM_ENCLOSURE;
  Handle = SMBIOS_HANDLE_PI_RESERVED;
  Record = NULL;
  Status = Smbios->GetNext (Smbios, &Handle, &Type, &Record, NULL);
  if (Status == EFI_NOT_FOUND) {
    // Only the absent-record path publishes anything. Standard SmbiosDxe owns
    // final table serialization/checksums and copies this source record.
    Handle = SMBIOS_HANDLE_PI_RESERVED;
    return Smbios->Add (Smbios, ImageHandle, &Handle,
                        (EFI_SMBIOS_TABLE_HEADER *)mGts7ChassisRecord);
  }
  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (Record == NULL || Record->Type != Type || Record->Length < 6) {
    return EFI_COMPROMISED_DATA;
  }

  // Never guess which enclosure to change or break existing handle references.
  // In particular, do not Remove/Add a real manufacturer's identity record.
  NextHandle = Handle;
  NextRecord = NULL;
  Status = Smbios->GetNext (Smbios, &NextHandle, &Type, &NextRecord, NULL);
  if (Status != EFI_NOT_FOUND) {
    return EFI_ERROR (Status) ? Status : EFI_UNSUPPORTED;
  }
  // Bit 7 is the chassis-lock flag. Preserve the entire existing record,
  // including that flag, all optional strings, serials and other identities.
  if ((((UINT8 *)Record)[5] & 0x7F) == MiscChassisDetachable) {
    return EFI_SUCCESS;
  }
  return EFI_UNSUPPORTED;
}

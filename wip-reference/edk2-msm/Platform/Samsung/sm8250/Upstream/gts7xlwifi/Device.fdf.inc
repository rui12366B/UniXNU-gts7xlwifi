# PSCI SMC is declared by the captured Samsung DT, not version/FEATURES tested.
# Opt-in must be explicit. Standard AcpiTableDxe allocates/checksums root tables.
!if $(ACPI_PSCI_SMC_ENABLE) == 1
FILE FREEFORM = 7E374E25-8E01-4FEE-87F2-390C23C606CD {
  SECTION RAW = Platform/Samsung/sm8250/Upstream/gts7xlwifi/Acpi/DSDT.aml
  SECTION RAW = Platform/Samsung/sm8250/Upstream/gts7xlwifi/Acpi/MADT.aml
  SECTION RAW = Platform/Samsung/sm8250/Upstream/gts7xlwifi/Acpi/FADT.aml
  SECTION RAW = Platform/Samsung/sm8250/Upstream/gts7xlwifi/Acpi/GTDT.aml
!if $(UFS_INHERITED_HANDOFF_ENABLE) == 1
  # Inherited UFS handoff experiment; does not initialize power or DMA domains.
  SECTION RAW = Platform/Samsung/sm8250/Upstream/gts7xlwifi/Acpi/UFS0.aml
!endif
!if $(TOUCH_FULL_INPUT_ENABLE) == 1
  # Inherited-state full input: real STFT190A, QUP5 and GPIO15.
  SECTION RAW = Platform/Samsung/sm8250/Upstream/gts7xlwifi/Acpi/TSPF.aml
!endif
  SECTION UI = "Samsung SM-T970 initial ACPI tables"
}
!endif

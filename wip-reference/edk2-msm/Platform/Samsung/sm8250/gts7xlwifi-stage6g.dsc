## @file
# SM-T970 independent Stage6g resident services and Microsoft entry observation.
# Uses the demonstrated CPU service and inherited timer ownership guards.
# Stage6g is host development until its own physical test is completed.
# SPDX-License-Identifier: BSD-2-Clause-Patent
##
[Defines]
  PLATFORM_NAME           = Gts7xlwifiStage6gProbe
  PLATFORM_GUID           = 51bb4bfa-aaca-417a-9302-c9b412aa02cb
  PLATFORM_VERSION        = 0.2
  DSC_SPECIFICATION        = 0x0001001B
  DEFINE STAGE5_OUTPUT     = Build/Gts7xlwifiStage6gProbe
  OUTPUT_DIRECTORY        = $(STAGE5_OUTPUT)
  SUPPORTED_ARCHITECTURES  = AARCH64
  BUILD_TARGETS           = DEBUG|RELEASE
  SKUID_IDENTIFIER        = DEFAULT
  FLASH_DEFINITION        = Platform/Samsung/sm8250/gts7xlwifi-stage6g.fdf
  DEFINE FD_BASE          = 0xCE000000
  DEFINE FD_SIZE          = 0x00700000

!include MdePkg/MdeLibs.dsc.inc

[PcdsFeatureFlag]
  gEfiMdeModulePkgTokenSpaceGuid.PcdUnicodeCollationSupport|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdUnicodeCollation2Support|TRUE
  gEmbeddedTokenSpaceGuid.PcdPrePiProduceMemoryTypeInformationHob|FALSE
  gGts7xlwifiTokenSpaceGuid.PcdGts7xlwifiVisualProbe|FALSE
  gGts7xlwifiTokenSpaceGuid.PcdGts7xlwifiFullScreenProbe|FALSE

  gGts7xlwifiTokenSpaceGuid.PcdGts7xlwifiStage1Console|TRUE
  gEfiMdePkgTokenSpaceGuid.PcdUgaConsumeSupport|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdSupportHiiImageProtocol|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdHiiOsRuntimeSupport|FALSE

[PcdsPatchableInModule]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|2800
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|1752
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|80
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|25

[PcdsFixedAtBuild]
  gEfiMdePkgTokenSpaceGuid.PcdUefiVariableDefaultPlatformLang|"en"
  # Envelope only. The device map exposes ONLY the explicit candidate pool.
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x50000000
  gArmTokenSpaceGuid.PcdCpuVectorBaseAddress|0xCF000000
  gArmTokenSpaceGuid.PcdArmArchTimerFreqInHz|19200000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackBase|0xCDFC0000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackSize|0x00040000
  gEmbeddedTokenSpaceGuid.PcdPrePiCpuIoSize|44
  gQcomTokenSpaceGuid.PcdUefiMemPoolBase|0xC0000000
  gQcomTokenSpaceGuid.PcdUefiMemPoolSize|0x0E000000
  # Device-owned pointer slot; no SimpleInit package dependency.
  gGts7xlwifiTokenSpaceGuid.PcdDeviceTreeStore|0xCF010000
  gEfiMdeModulePkgTokenSpaceGuid.PcdFirmwareVendor|L"SM-T970 diagnostic ACPI discovery with native PSCI queries"
  gEfiMdeModulePkgTokenSpaceGuid.PcdFirmwareVersionString|L"STAGE6G-ACPI-DISCOVERY-0.1"
  gEfiMdePkgTokenSpaceGuid.PcdDebugPropertyMask|0
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0
  gEfiMdePkgTokenSpaceGuid.PcdPerformanceLibraryPropertyMask|0
  gEfiMdePkgTokenSpaceGuid.PcdReportStatusCodePropertyMask|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdImageProtectionPolicy|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdDxeNxMemoryProtectionPolicy|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdNullPointerDetectionPropertyMask|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdCpuStackGuard|FALSE
  gEfiMdeModulePkgTokenSpaceGuid.PcdHeapGuardPropertyMask|0

[LibraryClasses]
  FrameBufferBltLib|MdeModulePkg/Library/FrameBufferBltLib/FrameBufferBltLib.inf
  HiiLib|MdeModulePkg/Library/UefiHiiLib/UefiHiiLib.inf
  UefiHiiServicesLib|MdeModulePkg/Library/UefiHiiServicesLib/UefiHiiServicesLib.inf
  ArmLib|ArmPkg/Library/ArmLib/ArmBaseLib.inf
  ArmSmcLib|ArmPkg/Library/ArmSmcLib/ArmSmcLib.inf
  ArmMmuLib|ArmPkg/Library/ArmMmuLib/ArmMmuBaseLib.inf
  ArmGenericTimerCounterLib|ArmPkg/Library/ArmGenericTimerVirtCounterLib/ArmGenericTimerVirtCounterLib.inf
  TimerLib|ArmPkg/Library/ArmArchTimerLib/ArmArchTimerLib.inf
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  BaseMemoryLib|MdePkg/Library/BaseMemoryLib/BaseMemoryLib.inf
  SynchronizationLib|MdePkg/Library/BaseSynchronizationLib/BaseSynchronizationLib.inf
  CacheMaintenanceLib|ArmPkg/Library/ArmCacheMaintenanceLib/ArmCacheMaintenanceLib.inf
  NULL|ArmPkg/Library/CompilerIntrinsicsLib/CompilerIntrinsicsLib.inf
  CompilerIntrinsicsLib|ArmPkg/Library/CompilerIntrinsicsLib/CompilerIntrinsicsLib.inf
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
  DebugAgentLib|MdeModulePkg/Library/DebugAgentLibNull/DebugAgentLibNull.inf
  SerialPortLib|MdePkg/Library/BaseSerialPortLibNull/BaseSerialPortLibNull.inf
  PcdLib|MdePkg/Library/BasePcdLibNull/BasePcdLibNull.inf
  PrintLib|MdePkg/Library/BasePrintLib/BasePrintLib.inf
  IoLib|MdePkg/Library/BaseIoLibIntrinsic/BaseIoLibIntrinsic.inf
  PerformanceLib|MdePkg/Library/BasePerformanceLibNull/BasePerformanceLibNull.inf
  ReportStatusCodeLib|MdePkg/Library/BaseReportStatusCodeLibNull/BaseReportStatusCodeLibNull.inf
  UefiLib|MdePkg/Library/UefiLib/UefiLib.inf
  UefiDriverEntryPoint|MdePkg/Library/UefiDriverEntryPoint/UefiDriverEntryPoint.inf
  UefiApplicationEntryPoint|MdePkg/Library/UefiApplicationEntryPoint/UefiApplicationEntryPoint.inf
  UefiBootServicesTableLib|MdePkg/Library/UefiBootServicesTableLib/UefiBootServicesTableLib.inf
  UefiRuntimeServicesTableLib|MdePkg/Library/UefiRuntimeServicesTableLib/UefiRuntimeServicesTableLib.inf
  DxeServicesLib|MdePkg/Library/DxeServicesLib/DxeServicesLib.inf
  DxeServicesTableLib|MdePkg/Library/DxeServicesTableLib/DxeServicesTableLib.inf
  DevicePathLib|MdePkg/Library/UefiDevicePathLib/UefiDevicePathLib.inf
  PeCoffLib|MdePkg/Library/BasePeCoffLib/BasePeCoffLib.inf
  PeCoffExtraActionLib|MdePkg/Library/BasePeCoffExtraActionLibNull/BasePeCoffExtraActionLibNull.inf
  PeCoffGetEntryPointLib|MdePkg/Library/BasePeCoffGetEntryPointLib/BasePeCoffGetEntryPointLib.inf
  UefiDecompressLib|MdePkg/Library/BaseUefiDecompressLib/BaseUefiDecompressLib.inf
  LzmaDecompressLib|MdeModulePkg/Library/LzmaCustomDecompressLib/LzmaCustomDecompressLib.inf
  PrePiLib|EmbeddedPkg/Library/PrePiLib/PrePiLib.inf
  PrePiHobListPointerLib|ArmPlatformPkg/Library/PrePiHobListPointerLib/PrePiHobListPointerLib.inf
  CpuExceptionHandlerLib|ArmPkg/Library/ArmExceptionLib/ArmExceptionLib.inf
  DefaultExceptionHandlerLib|ArmPkg/Library/DefaultExceptionHandlerLib/DefaultExceptionHandlerLib.inf
  ArmDisassemblerLib|ArmPkg/Library/ArmDisassemblerLib/ArmDisassemblerLib.inf
  PlatformMemoryMapLib|Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformMemoryMapLib/PlatformMemoryMapLib.inf
  MemoryInitPeiLib|Platform/Samsung/sm8250/Stage6g/gts7xlwifi/Memory/Stage6MemoryInit.inf
  PlatformPeiLib|Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformPeiLib/PlatformPeiLib.inf
  PlatformPrePiLib|Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformPrePiLib/PlatformPrePiLib.inf

[LibraryClasses.common.SEC]
  HobLib|EmbeddedPkg/Library/PrePiHobLib/PrePiHobLib.inf
  MemoryAllocationLib|EmbeddedPkg/Library/PrePiMemoryAllocationLib/PrePiMemoryAllocationLib.inf
  PrePiMemoryAllocationLib|EmbeddedPkg/Library/PrePiMemoryAllocationLib/PrePiMemoryAllocationLib.inf
  ExtractGuidedSectionLib|EmbeddedPkg/Library/PrePiExtractGuidedSectionLib/PrePiExtractGuidedSectionLib.inf

[LibraryClasses.common.DXE_CORE]
  HobLib|MdePkg/Library/DxeCoreHobLib/DxeCoreHobLib.inf
  MemoryAllocationLib|MdeModulePkg/Library/DxeCoreMemoryAllocationLib/DxeCoreMemoryAllocationLib.inf
  DxeCoreEntryPoint|MdePkg/Library/DxeCoreEntryPoint/DxeCoreEntryPoint.inf
  ExtractGuidedSectionLib|MdePkg/Library/DxeExtractGuidedSectionLib/DxeExtractGuidedSectionLib.inf

[LibraryClasses.common.DXE_DRIVER, LibraryClasses.common.DXE_RUNTIME_DRIVER, LibraryClasses.common.UEFI_DRIVER, LibraryClasses.common.UEFI_APPLICATION]
  HobLib|MdePkg/Library/DxeHobLib/DxeHobLib.inf
  MemoryAllocationLib|MdePkg/Library/UefiMemoryAllocationLib/UefiMemoryAllocationLib.inf

[Components]
  Platform/Samsung/sm8250/PrePi/gts7xlwifi/PrePi.inf
  Platform/Samsung/sm8250/Stage6g/gts7xlwifi/Core/DxeMain.inf {
    <LibraryClasses>
      NULL|MdeModulePkg/Library/DxeCrc32GuidedSectionExtractLib/DxeCrc32GuidedSectionExtractLib.inf
      NULL|MdeModulePkg/Library/LzmaCustomDecompressLib/LzmaCustomDecompressLib.inf
  }
  Platform/Samsung/sm8250/Stage6g/gts7xlwifi/Runner/Stage6RunnerDxe.inf
  MdeModulePkg/Core/RuntimeDxe/RuntimeDxe.inf
  Platform/Samsung/sm8250/Stage6g/gts7xlwifi/Variables/S7pBootstrapVariablesDxe.inf
  Platform/Samsung/sm8250/Stage1/gts7xlwifi/Gop/S7pGopDxe.inf
  Platform/Samsung/sm8250/Stage2/gts7xlwifi/RamMedia/S7pRamMediaDxe.inf
  MdeModulePkg/Universal/Disk/DiskIoDxe/DiskIoDxe.inf
  MdeModulePkg/Universal/Disk/UnicodeCollation/EnglishDxe/EnglishDxe.inf
  FatPkg/EnhancedFatDxe/Fat.inf
  MdeModulePkg/Universal/HiiDatabaseDxe/HiiDatabaseDxe.inf
  MdeModulePkg/Universal/Console/GraphicsConsoleDxe/GraphicsConsoleDxe.inf
  Platform/Samsung/sm8250/Stage2/gts7xlwifi/Timer/S7pCounterMetronomeDxe.inf

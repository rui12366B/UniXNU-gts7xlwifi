## @file
# SM-T970 8-GB experimental stage-0 SEC -> DXE checkpoint.
# Local compile candidate only; addresses and boot entry are not device validated.
# No BDS, OS handoff, storage, filesystem, USB, variables or installers.
# Optional bounded framebuffer probe; headless by default.
# SPDX-License-Identifier: BSD-2-Clause-Patent
##
[Defines]
  PLATFORM_NAME           = Gts7xlwifiStage0
  PLATFORM_GUID           = 095d051c-b918-4f64-98fc-81ee59763fb2
  PLATFORM_VERSION        = 0.2
  DSC_SPECIFICATION        = 0x0001001B
  DEFINE STAGE0_OUTPUT     = Build/Gts7xlwifiStage0
  DEFINE VISUAL_PROBE      = FALSE
  DEFINE FULLSCREEN_PROBE  = FALSE
  OUTPUT_DIRECTORY        = $(STAGE0_OUTPUT)
  SUPPORTED_ARCHITECTURES  = AARCH64
  BUILD_TARGETS           = DEBUG|RELEASE
  SKUID_IDENTIFIER        = DEFAULT
  FLASH_DEFINITION        = Platform/Samsung/sm8250/gts7xlwifi.fdf
  DEFINE FD_BASE          = 0xCE000000
  DEFINE FD_SIZE          = 0x00700000

!include MdePkg/MdeLibs.dsc.inc

!if $(VISUAL_PROBE) == TRUE && $(FULLSCREEN_PROBE) == TRUE
  !error VISUAL_PROBE and FULLSCREEN_PROBE are mutually exclusive
!endif

[PcdsFeatureFlag]
  gEmbeddedTokenSpaceGuid.PcdPrePiProduceMemoryTypeInformationHob|FALSE
  gGts7xlwifiTokenSpaceGuid.PcdGts7xlwifiVisualProbe|$(VISUAL_PROBE)
  gGts7xlwifiTokenSpaceGuid.PcdGts7xlwifiFullScreenProbe|$(FULLSCREEN_PROBE)

[PcdsFixedAtBuild]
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
  gEfiMdeModulePkgTokenSpaceGuid.PcdFirmwareVendor|L"SM-T970 experimental stage 0"
  gEfiMdeModulePkgTokenSpaceGuid.PcdFirmwareVersionString|L"UNVALIDATED-0.2"
  gEfiMdePkgTokenSpaceGuid.PcdDebugPropertyMask|0
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0
  gEfiMdePkgTokenSpaceGuid.PcdPerformanceLibraryPropertyMask|0
  gEfiMdePkgTokenSpaceGuid.PcdReportStatusCodePropertyMask|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdImageProtectionPolicy|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdDxeNxMemoryProtectionPolicy|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdNullPointerDetectionPropertyMask|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdCpuStackGuard|FALSE

[LibraryClasses]
  ArmLib|ArmPkg/Library/ArmLib/ArmBaseLib.inf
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
  MemoryInitPeiLib|Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformMemoryMapLib/MemoryInitPeiLib.inf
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

[LibraryClasses.common.DXE_DRIVER, LibraryClasses.common.UEFI_APPLICATION]
  HobLib|MdePkg/Library/DxeHobLib/DxeHobLib.inf
  MemoryAllocationLib|MdePkg/Library/UefiMemoryAllocationLib/UefiMemoryAllocationLib.inf

[Components]
  Platform/Samsung/sm8250/PrePi/gts7xlwifi/PrePi.inf
  MdeModulePkg/Core/Dxe/DxeMain.inf {
    <LibraryClasses>
      NULL|MdeModulePkg/Library/DxeCrc32GuidedSectionExtractLib/DxeCrc32GuidedSectionExtractLib.inf
      NULL|MdeModulePkg/Library/LzmaCustomDecompressLib/LzmaCustomDecompressLib.inf
  }
  Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformMemoryMapLib/Stage0CheckpointDxe.inf
  # Separate read-only evidence utility; built but NOT placed in the FD.
  Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformMemoryMapLib/MemoryMapCheck.inf

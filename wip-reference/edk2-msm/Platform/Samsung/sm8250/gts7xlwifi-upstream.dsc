# Samsung SM-T970 complete upstream service target; NOT HARDWARE VALIDATED.
# SPDX-License-Identifier: BSD-2-Clause-Patent
[Defines]
  PLATFORM_NAME = Gts7xlwifiUpstream
  PLATFORM_GUID = 5bf46874-2df7-5d95-9d78-3ea0803bc5e6
  PLATFORM_VERSION = 0.1
  DSC_SPECIFICATION = 0x0001001B
  OUTPUT_DIRECTORY = Build/Gts7xlwifiUpstream
  SUPPORTED_ARCHITECTURES = AARCH64
  BUILD_TARGETS = DEBUG|RELEASE
  SKUID_IDENTIFIER = DEFAULT
  FLASH_DEFINITION = Platform/Samsung/sm8250/gts7xlwifi-upstream.fdf
  DEFINE SOC_PLATFORM = SM8250
  DEFINE VENDOR_NAME = Samsung
  DEFINE USE_PHYSICAL_TIMER = FALSE
  DEFINE FD_BASE = 0xCE000000
  DEFINE FD_SIZE = 0x00700000
!ifndef LOW_FD_MMU_HELPER_ENABLE
  DEFINE LOW_FD_MMU_HELPER_ENABLE = 0
!endif
!ifndef MEMORY_ENABLE
  DEFINE MEMORY_ENABLE = 0
!endif
!ifndef ACPI_PSCI_SMC_ENABLE
  DEFINE ACPI_PSCI_SMC_ENABLE = 0
!endif
!ifndef VENDOR_CHAIN_ENABLE
  DEFINE VENDOR_CHAIN_ENABLE = 1
!endif
!ifndef UFS_INHERITED_HANDOFF_ENABLE
  DEFINE UFS_INHERITED_HANDOFF_ENABLE = 0
!endif
!ifndef TOUCH_FULL_INPUT_ENABLE
  DEFINE TOUCH_FULL_INPUT_ENABLE = 0
!endif
!ifdef TOUCH_SPB_PROBE_ENABLE
!if $(TOUCH_FULL_INPUT_ENABLE) == 1 AND $(TOUCH_SPB_PROBE_ENABLE) == 1
!error Full input and chip-only touch tables are mutually exclusive
!endif
!endif
!ifndef SMBIOS_FORMFACTOR_ENABLE
  DEFINE SMBIOS_FORMFACTOR_ENABLE = 0
!endif
!ifndef SHELL_EXTENDED
  DEFINE SHELL_EXTENDED = 0
!endif
  DEFINE SECURE_BOOT_ENABLE = TRUE
  DEFINE AB_SLOTS_SUPPORT = FALSE
  DEFINE ENABLE_LINUX_UTILS = 0
  DEFINE USE_UART = 0
  DEFINE NO_EXCEPTION_DISPLAY = TRUE
  DEFINE FIX_CLANG = 0
!ifndef FIRMWARE_VER
  DEFINE FIRMWARE_VER = SM-T970-UPSTREAM-CANDIDATE
!endif

!include Platform/Samsung/sm8250/Upstream/gts7xlwifi/CommonLibraries.dsc.inc

[BuildOptions.common]
  *_*_*_CC_FLAGS = -DGTS7_MEMORY_ENABLE=$(MEMORY_ENABLE)

[PcdsFixedAtBuild.common]
  # Scalar describes only the low SEC envelope. Explicit 64-bit HOB resources
  # admit high RAM only with MEMORY_ENABLE=1; no 32-bit truncation of that range.
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x50000000
  gArmTokenSpaceGuid.PcdCpuVectorBaseAddress|0xCF000000
  gArmTokenSpaceGuid.PcdArmArchTimerFreqInHz|19200000
  gArmTokenSpaceGuid.PcdArmArchTimerSecIntrNum|29
  gArmTokenSpaceGuid.PcdArmArchTimerIntrNum|30
  gArmTokenSpaceGuid.PcdArmArchTimerVirtIntrNum|27
  gArmTokenSpaceGuid.PcdArmArchTimerHypIntrNum|28
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x17A00000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x17A60000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackBase|0xCDFC0000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackSize|0x40000
  gEmbeddedTokenSpaceGuid.PcdPrePiCpuIoSize|44
  gQcomTokenSpaceGuid.PcdUefiMemPoolBase|0xC0000000
  gQcomTokenSpaceGuid.PcdUefiMemPoolSize|0x0E000000
  gQcomTokenSpaceGuid.PcdMipiFrameBufferAddress|0x9C000000
  gQcomTokenSpaceGuid.PcdMipiFrameBufferWidth|2800
  gQcomTokenSpaceGuid.PcdMipiFrameBufferHeight|1752
  gGts7xlwifiTokenSpaceGuid.PcdDeviceTreeStore|0xCF010000
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8
  gArmPlatformTokenSpaceGuid.PcdClusterCount|3
  gEfiMdeModulePkgTokenSpaceGuid.PcdFirmwareVendor|L"Samsung SM-T970 upstream candidate"
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemId|"SAMSNG"
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemTableId|0x37424154474D4153
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiDefaultOemRevision|1
  gEfiMdePkgTokenSpaceGuid.PcdDebugPropertyMask|0
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0
  gEfiMdePkgTokenSpaceGuid.PcdPerformanceLibraryPropertyMask|0
  gEfiMdePkgTokenSpaceGuid.PcdReportStatusCodePropertyMask|0
  # Standard RAM-backed emulated NV; no Samsung persistent store or disk writes.
  gEfiMdeModulePkgTokenSpaceGuid.PcdEmuVariableNvModeEnable|TRUE

[LibraryClasses.common]
  # Standard PK variable-policy protection consumed by SecureBootVariableLib.
  PlatformPKProtectionLib|SecurityPkg/Library/PlatformPKProtectionLibVarPolicy/PlatformPKProtectionLibVarPolicy.inf
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
  SerialPortLib|MdePkg/Library/BaseSerialPortLibNull/BaseSerialPortLibNull.inf
  PlatformMemoryMapLib|Platform/Samsung/sm8250/Upstream/gts7xlwifi/Memory/PlatformMemoryMapLib.inf
  PlatformPeiLib|Platform/Samsung/sm8250/Upstream/gts7xlwifi/PlatformPei/PlatformPeiLib.inf
  PlatformPrePiLib|Platform/Samsung/sm8250/Library/gts7xlwifi/PlatformPrePiLib/PlatformPrePiLib.inf
  MsPlatformDevicesLib|Silicon/Qualcomm/sm8250/Library/MsPlatformDevicesLib/MsPlatformDevicesLib.inf
  SOCSmbiosInfoLib|Silicon/Qualcomm/sm8250/Library/SOCSmbiosInfoLib/SOCSmbiosInfoLib.inf

!include Platform/Samsung/sm8250/Upstream/gts7xlwifi/Components.dsc.inc

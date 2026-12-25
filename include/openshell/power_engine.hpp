/*
 * UltraShell Zero-Dependency Power, Advanced Startup & Direct Motherboard Engine
 *
 * Pure C++20 core + dynamically loaded Win32 / NT Kernel / ACPI Firmware calls:
 *  - Windows XP-style Power Icon taxonomy (Stand By, Turn Off, Restart, Hibernate, Log Off, Lock, UEFI, WinRE, Safe Mode, Emergency)
 *  - Advanced Startup Options: WinRE (shutdown /r /o), UEFI/BIOS Firmware (shutdown /r /fw),
 *    Safe Mode (Minimal / Networking / CMD), Boot Manager Menu (F8), Clear Safe Mode, Memory Diag
 *  - Live Motherboard ACPI FADT ('FACP') binary table parser (PM1a_CNT_BLK, RESET_REG, RESET_VALUE, OEMID)
 *  - Direct Emergency Motherboard Shutdown / Hard Reset cascade:
 *      Tier 1: ntdll!NtSetSystemPowerState(PowerActionShutdownOff/Reset, POWER_ACTION_CRITICAL)
 *      Tier 2: ntdll!NtShutdownSystem(ShutdownPowerOff/Reboot) -> Kernel HAL -> ACPI PM1a_CNT / FADT RESET_REG / 0xCF9 / KBC 0x64
 *      Tier 3: UltraShellMftSvc LocalSystem Named-Pipe Broker (IpcCommand::EmergencyPower)
 *      Tier 4: ExitWindowsEx(EWX_POWEROFF/REBOOT | EWX_FORCE | EWX_FORCEIFHUNG)
 *
 * Strictly WinXP SP3 (5.01) safe: all Vista+ APIs (GetSystemFirmwareTable, InitiateShutdownW,
 * NtSetSystemPowerState, NtShutdownSystem, RtlAdjustPrivilege) are resolved dynamically at runtime.
 */
#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace openshell {

enum class PowerCategory : uint8_t {
    Standard        = 0,
    AdvancedStartup = 1,
    EmergencyDirect = 2
};

enum class PowerIconKind : uint8_t {
    TurnOffRed       = 0,  /* Iconic XP Red Power Button */
    RestartGreen     = 1,  /* Iconic XP Green Circular Arrow */
    RestartAppsTeal  = 2,  /* Hydrated Reboot (shutdown -g) */
    StandByAmber     = 3,  /* Iconic XP Amber Crescent Moon */
    HibernateIndigo  = 4,  /* Indigo Crescent + Disk */
    LogOffGoldKey    = 5,  /* Iconic XP Gold Key */
    LockBluePadlock  = 6,  /* Steel-Blue Padlock */
    SwitchUserCyan   = 7,  /* Dual-User Switch Arrows */
    AdvWinReGear     = 8,  /* Advanced Startup / WinRE Recovery */
    AdvUefiChip      = 9,  /* UEFI / BIOS Firmware IC Chip */
    AdvSafeModeShield = 10,/* Safe Mode Shield */
    AdvBootMenuList  = 11, /* F8 / Boot Options Menu */
    AdvNormalCheck   = 12, /* Restore Normal Boot / Clear Safe Mode */
    AdvMemDiagRam    = 13, /* Memory Diagnostic RAM Chip */
    EmergencyPowerOff = 14,/* Direct ACPI S5 Hard Power Cut (Hazard Lightning) */
    EmergencyReset   = 15, /* Direct Mobo FADT/0xCF9 Hard Reset (Hazard Reset Chip) */
    EmergencyHalt    = 16  /* Direct Kernel Halt (No Reboot) */
};

enum class EmergencyPowerAction : uint8_t {
    PowerOffAcpiS5 = 1, /* Direct motherboard ATX/ACPI S5 power-off */
    HardResetMobo  = 2, /* Direct motherboard FADT RESET_REG / 0xCF9 / KBC 0x64 reset */
    KernelHalt     = 3  /* Direct kernel halt without reboot */
};

constexpr uint32_t OS_EMERGENCY_POWER_MAGIC = 0x50575221U; /* "PWR!" */

/* Flags for EmergencyPowerRequest */
constexpr uint8_t OS_EMERG_FLAG_SKIP_DISK_FLUSH = 0x01U; /* Zero-wait instant hardware cut without FlushFileBuffers */
constexpr uint8_t OS_EMERG_FLAG_ALLOW_SVC_IPC   = 0x02U; /* Escalate via LocalSystem UltraShellMftSvc if needed */

struct PowerActionSpec {
    std::string   verb;          /* e.g. "power:shutdown", "power:adv_uefi", "power:emergency_poweroff" */
    std::string   label;         /* Display title */
    std::string   subtitle;      /* Short technical hint / shortcut */
    PowerCategory category = PowerCategory::Standard;
    PowerIconKind icon = PowerIconKind::TurnOffRed;
    uint32_t      accent_rgb = 0xDC2626U;
    bool          requires_confirm = false;
};

/* Decoded fields from the motherboard's ACPI FADT ('FACP') hardware firmware table */
struct AcpiFadtInfo {
    bool        valid = false;
    uint8_t     revision = 0;
    std::string oem_id;             /* 6-char board OEM ID (e.g. "ALASKA", "ASUS  ") */
    std::string oem_table_id;       /* 8-char OEM table ID */
    uint32_t    smi_cmd_port = 0;   /* Usually 0x00B2 */
    uint32_t    pm1a_cnt_blk = 0;   /* ACPI PM1a Control Register I/O port (S5 soft-off) */
    uint32_t    pm1b_cnt_blk = 0;   /* Optional PM1b Control Register */
    uint32_t    fadt_flags = 0;     /* Bit 10 (0x400) = RESET_REG_SUP */
    bool        reset_reg_supported = false;
    uint8_t     reset_reg_space = 0;/* 0 = System Memory, 1 = System I/O, 2 = PCI Config */
    uint64_t    reset_reg_addr = 0; /* e.g. 0x0CF9 (PCI Reset Control) or 0x0064 (KBC) */
    uint8_t     reset_value = 0;    /* e.g. 0x06 (Full Reset) or 0x0E (Cold Reset) */
    std::string summary_line;       /* Compact UI summary of detected motherboard hardware ports */
};

struct PowerExecResult {
    bool        success = false;
    uint32_t    error_code = 0;
    std::string method;     /* e.g. "NtSetSystemPowerState(CRITICAL)", "NtShutdownSystem(HAL/ACPI)", "ServiceBroker", "bcdedit+shutdown" */
    std::string detail;
};

/* Catalog of all XP Power, Advanced Startup, and Emergency Direct Motherboard actions */
std::vector<PowerActionSpec> build_all_power_specs();
const PowerActionSpec* find_power_spec(const std::string& verb, const std::vector<PowerActionSpec>& specs);
PowerIconKind power_icon_for_verb(const std::string& verb);

/* Pure-C++20 ACPI 1.0–6.5 FADT ('FACP') binary parser (cross-platform, unit-testable) */
AcpiFadtInfo parse_acpi_fadt(const uint8_t* data, size_t len);
const char* acpi_address_space_name(uint8_t space_id);

/* Build clean Windows CLI command descriptions for Advanced Startup actions (unit-testable) */
struct BootCmdSpec {
    std::string exe;
    std::string args;
    std::string followup_exe;
    std::string followup_args;
    bool        needs_admin = false;
};
bool build_advanced_startup_command(const std::string& verb, BootCmdSpec& out);

#ifdef _WIN32
/* Query live motherboard ACPI FADT hardware registers via dynamic kernel32!GetSystemFirmwareTable */
AcpiFadtInfo query_motherboard_acpi_info_win32();

/* Execute any standard or advanced startup power verb (power:shutdown, power:adv_uefi, etc.) */
PowerExecResult execute_power_verb_win32(const std::string& verb);

/* Execute direct emergency motherboard shutdown/reset/halt via Kernel HAL / ACPI / Service IPC */
PowerExecResult execute_emergency_motherboard_power_win32(
    EmergencyPowerAction action,
    uint8_t flags = OS_EMERG_FLAG_ALLOW_SVC_IPC);
#endif

} // namespace openshell

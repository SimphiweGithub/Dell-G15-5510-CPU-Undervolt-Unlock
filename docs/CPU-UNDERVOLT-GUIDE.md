# Guide 03 — Dell G15 5510 (`BIOS <= 1.38.0`) CPU Undervolt Unlock (`dell-g15-5510-cpu-unlock.exe`)

> [!IMPORTANT]
> **Hardware Scope:** This tool is strictly locked to **Dell G15 5510** (`10th Gen Intel Comet Lake-H`, CPUID `0x000A065x`) on **BIOS `1.38.0` or earlier**. It refuses to run on any other laptop model.

## Why Previous Undervolt Unlocks Reverted on Every Reboot

On Dell G15 5510 (`BIOS 1.38.0`), entering Dell's **`Ctrl+Esc` BIOS Recovery menu** even once latches Dell EC property **`0x0E9A = 1`**. Because live `DVAR` holds an active record, `DellVariable2Dxe` skips clearing `EC 0x0E9A` during boot, and `PlatformInitPreMem` enters PEI **Mode 4 (`BOOT_WITH_DEFAULT_SETTINGS`)** on every cold boot—rebuilding factory `CpuSetup` defaults and re-locking:
- **CFG Lock** (`CpuSetup[0x3E]` → `MSR 0xE2[15]`)
- **Overclocking Lock** (`CpuSetup[0xDA]` → `MSR 0x194[20]`)

Even clearing CMOS / disconnecting the battery does not clear `EC 0x0E9A`.

## How `cpu-ec-unlock.efi` Solves It Permanently

1. Locates Dell's `EcStorageAgentDxe` protocol in pre-boot DXE and clears **`EC 0x0E9A -> 0x00`** (with readback verification).
2. Modifies **`CpuSetup`** NVRAM (`0x3E = 0`, `0xDA = 0`), verifying all `820` bytes after `SetVariable`.
3. Performs an **`EfiResetCold`** (`0xCF9 = 0x0E`) so CPU MSRs re-initialize unlocked and **stay unlocked across Windows reboots and cold shutdowns**.

---

## Step-by-Step Unlock Procedure

1. **Disable Secure Boot Temporarily:**
   - Restart, tap **`F2`** to enter BIOS Setup → **Boot Configuration** → set **Secure Boot = Disabled** → **Apply Changes** → **Exit**.
2. **Stage the UEFI Tool from Windows:**
   - Plug in AC power, run **Administrator PowerShell** (or double-click `bin\dell-g15-5510-cpu-unlock.exe`):
     ```powershell
     .\bin\dell-g15-5510-cpu-unlock.exe stage
     ```
   - This verifies hardware identity + SHA-256 and writes `\EFI\DELL-G15-UNLOCK\unlock.efi` to your EFI System Partition.
3. **Add or Boot the UEFI Entry Once:**
   - Restart and tap **`F2`** → **Boot Configuration** → **Add Boot Option** → Name: `unlock` → File: `\EFI\DELL-G15-UNLOCK\unlock.efi` → **OK**.
   - Restart and tap **`F12`** → select **`unlock`**.
   - When the blue/white tool opens:
     - Press **`U`** to clear `EC 0x0E9A` and unlock `CpuSetup`.
     - Verify it prints `VERIFIED: EC 0x0E9A = 0` and `CpuSetup unlocked`.
     - Press **`C`** for **Cold Reset** and boot into Windows.
   - *(Optional)* You may re-enable Secure Boot in `F2` afterward — `CpuSetup` and `EC 0x0E9A` remain unlocked!
4. **Block Windows Update BIOS Capsule Flashes (Recommended):**
   - In `F2` BIOS, turn **OFF** *"UEFI Capsule Firmware Updates"*.
   - Also run in Windows:
     ```powershell
     .\bin\dell-g15-5510-cpu-unlock.exe block-capsule
     ```
5. **Recommended ThrottleStop 9.7 Starter Settings (`i7-10870H`):**
   - **CPU Core:** `-95` to `-100 mV` (`IccMax = 255.75 A`)
   - **CPU Cache:** `-70` to `-75 mV` (`IccMax = 255.75 A`) — main stability limiter on Comet Lake-H
   - **Intel GPU & iGPU Unslice:** `-45 mV`
   - **System Agent:** `0 mV` (leave stock)
   - **TPL / Turbo:** `PL1 = 55 W`, `PL2 = 70 W` (`Tau = 28 s`, `Clamp = Checked`), Turbo Limits `45/45/43/43/42/42/41/41`

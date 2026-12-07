# Dell G15 5510 (`BIOS <= 1.38.0`) CPU Undervolt Unlock (`EC 0x0E9A` + `CpuSetup`)

> **[Download Latest Release (`v1.0.0` standalone `.zip`)](https://github.com/SimphiweGithub/Dell-G15-5510-CPU-Undervolt-Unlock/releases/latest)**
>
> **GPU stuck at `210 MHz` (`752 W` reported power)?** Also see the sibling **[NVIDIA RTX 30-Series 210 MHz Power Telemetry Fix](https://github.com/SimphiweGithub/Nvidia-rtx-3060-210MHZ-Documentation)**.

Standalone Windows stager and pre-boot UEFI utility fixing the persistent CPU undervolt re-lock on **Dell G15 5510** laptops (`10th Gen Intel Core i7-10870H` / `i5-10200H`, tested on BIOS `1.38.0`).

---

## Why Standard `setup_var` / `RU.efi` Edits Keep Reverting

On Dell G15 5510 (`BIOS 1.38.0`), entering Dell's **`Ctrl+Esc` BIOS Recovery menu** even once latches Embedded Controller property **`EC 0x0E9A = 1`**:

1. Because live `DVAR` holds an active `0x074D = 0x00` record and RTC/CMOS power is healthy, `BindingsPei` sets `0xD001 = 0`.
2. As a result, `DellVariable2Dxe` skips clearing `EC 0x0E9A`, leaving `0x0E9A = 1` latched across reboots, shutdowns, and battery/CMOS resets.
3. On every subsequent boot, `PlatformInitPreMem` observes `EC 0x0E9A = 1`, enters PEI **`Mode 4` (`BOOT_WITH_DEFAULT_SETTINGS`)**, rebuilds the 5-record factory-defaults HOB (`Setup`, `SaSetup`, `MeSetup`, `CpuSetup`, `PchSetup`), and re-locks `CFG Lock` and `Overclocking Lock`.

### How This Kit Fixes It Permanently
[`bin/cpu-ec-unlock.efi`](bin/cpu-ec-unlock.efi) clears **`EC 0x0E9A -> 0x00`** directly via Dell's `EcStorageAgentDxe` protocol before writing **`CpuSetup[0x3E] = 0`** (`CFG Lock`) and **`CpuSetup[0xDA] = 0`** (`Overclocking Lock`), verifies all `820` bytes via `GetVariable` readback, and performs `EfiResetCold` so CPU MSRs initialize unlocked and stay persistent across reboots.

---

## Verified Hardware Results (Dell G15 5510, `i7-10870H`, BIOS `1.38.0`)

- **Post-unlock MSR audit:** `MSR 0x194[20] = 0` (`Overclocking Lock` cleared) and `MSR 0xE2[15] = 0` (`CFG Lock` cleared), persistent across reboots.
- **ThrottleStop 9.7 (`-100.6 mV` Core / `-75.2 mV` Cache / `-45.9 mV` iGPU & Unslice):**
  - TS Bench `960M` (16T): **`84.694s` -> `83.776s`** with **`0` errors**
  - Idle temperatures dropped to **`50–60 °C`** range

---

## Hardware Scope & Safety Gates

- **Supported Model:** **Dell G15 5510 ONLY** (`SMBIOS Manufacturer` contains `Dell`, `Product Name == Dell G15 5510`, CPUID `0x000A065x` Comet Lake-H). Refuses to stage on any other machine.
- **Pre-Flight Checks:** Requires `Secure Boot = Disabled` while booting unsigned `unlock.efi` (`F2` BIOS), AC power plugged in, and battery `>= 15%`.
- **Reversible:** Press **`[R]`** inside `cpu-ec-unlock.efi` anytime to restore stock locks (`0x3E = 1`, `0xDA = 1`).

- **Other Dell models (`G16` / `G15 5511` / `G5 5500`):** Run `.\bin\dell-g15-5510-cpu-unlock.exe probe` (100% read-only; never touches ESP or NVRAM) to export an anonymized Markdown compatibility block you can paste into a GitHub Issue.

---

## Release Artifacts & SHA-256

| Artifact | Purpose | Size & SHA-256 |
| :--- | :--- | :--- |
| [`bin/dell-g15-5510-cpu-unlock.exe`](bin/dell-g15-5510-cpu-unlock.exe) | Hardware-gated Windows stager, read-only `probe` exporter & `UEFI\RES_*` Windows Update BIOS capsule blocker (embeds `cpu-ec-unlock.efi`) | `102,400` B<br>`DFD0685A2832F8913AF6502D22DA9B98950EA6FA7946A73DE2D215C487A1DFE2` |
| [`bin/cpu-ec-unlock.efi`](bin/cpu-ec-unlock.efi) | Pre-boot UEFI application (`EC 0x0E9A` clear + `CpuSetup` unlock/restore) | `9,216` B<br>`D718E0C3703D798C9C152EB1771B2BD404EDFEDE4F02FB19928085977B149684` |

---

## Quick Start

1. Verify your **BitLocker recovery key** is backed up (`https://aka.ms/myrecoverykey`), then temporarily set **Secure Boot = Disabled** in `F2` BIOS Setup.
2. Plug in AC power, open **Administrator PowerShell**, and check/stage (or run `probe` on any Dell):
   ```powershell
   .\bin\dell-g15-5510-cpu-unlock.exe status
   .\bin\dell-g15-5510-cpu-unlock.exe probe
   .\bin\dell-g15-5510-cpu-unlock.exe stage
   ```
   This verifies hardware gates and writes `\EFI\DELL-G15-UNLOCK\unlock.efi` onto your GPT EFI System Partition.
3. Boot `\EFI\DELL-G15-UNLOCK\unlock.efi` via `F12` (add boot option in `F2` if needed):
   - Press **`[U]`** to clear `EC 0x0E9A` and unlock `CpuSetup` (`0x3E = 0`, `0xDA = 0`).
   - Press **`[C]`** for **Cold Reset** into Windows.
4. *(Recommended)* Disable *"UEFI Capsule Firmware Updates"* in `F2` BIOS and run:
   ```powershell
   .\bin\dell-g15-5510-cpu-unlock.exe block-capsule
   ```
   so Windows Update does not silently flash a newer locked BIOS.

See [docs/CPU-UNDERVOLT-GUIDE.md](docs/CPU-UNDERVOLT-GUIDE.md) for the complete step-by-step walkthrough and recommended ThrottleStop 9.7 settings.

---

## Common Symptoms & FAQ

**Why is ThrottleStop FIVR still greyed out ("Locked") even after using `setup_var` or `RU.efi`?**
If you ever opened Dell's **`Ctrl+Esc` BIOS Recovery** menu on a Dell G15 5510 (`BIOS <= 1.38.0`), the Embedded Controller latches **`EC 0x0E9A = 1`**. Until `EC 0x0E9A` is cleared back to `0`, the BIOS boots into PEI `Mode 4` (`BOOT_WITH_DEFAULT_SETTINGS`) on every restart and overwrites `CpuSetup[0x3E]` (`CFG Lock`) and `CpuSetup[0xDA]` (`Overclocking Lock`) back to locked — even after CMOS or battery resets.

**Will this work on Dell G15 5511, 5515, 5520, G16, or G5 5500?**
**Do not force it on other models** — the `stage` command is intentionally hard-gated to **Dell G15 5510** (`10th Gen Intel Comet Lake-H`: `i7-10870H` / `i5-10200H` / `i5-10500H`) so it cannot write wrong NVRAM offsets to a different board. If you own another Dell laptop, run `.\bin\dell-g15-5510-cpu-unlock.exe probe` (100% read-only) and open an Issue with the output.

**Can I undo the unlock later or re-enable Secure Boot?**
**Yes.** After pressing `[U]` and `[C]` to unlock, you can re-enable **Secure Boot** in `F2` BIOS if you wish (Windows does not need `unlock.efi` again unless BIOS defaults are reset). To restore stock locks at any time, boot `unlock.efi` and press **`[R]`**.

**Machine-readable summary:** See [`llms.txt`](llms.txt) for a concise specification of symptoms, hardware scope, and CLI commands for AI tools and search indexing.

---

## Building from Source

Both Windows and UEFI binaries compile cleanly with [Zig](https://ziglang.org/) (`0.16+`):

- **Windows stager + verification:**
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
  ```
- **Pre-boot UEFI binary (`src/uefi/cpu_ec_unlock.c`):**
  ```powershell
  zig cc -target x86_64-uefi-msvc -std=c11 -O2 -mno-stack-arg-probe src\uefi\cpu_ec_unlock.c -o bin\cpu-ec-unlock.efi -Wl,/entry:efi_main
  ```

---

## License

Licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [LICENSE](LICENSE). This project is 100% free and open source; any modified or redistributed versions must remain open source under GPLv3.

**Hardware & Firmware Disclaimer:** `dell-g15-5510-cpu-unlock` is strictly gated for Dell G15 5510 (10th Gen Intel Comet Lake-H, `BIOS <= 1.38.0`). Modifying UEFI NVRAM Setup variables or EC state carries inherent risk; keep AC power and battery connected and preserve backups.

## Support

This project is and will always remain **100% free and open source (GPL-3.0)**. If it helped unlock your Dell G15 5510 and you'd like to say thanks, optional support is welcome via **[GitHub Sponsors](https://github.com/sponsors/SimphiweGithub)**.

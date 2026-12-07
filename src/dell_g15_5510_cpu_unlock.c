/*
 * dell-g15-5510-cpu-unlock.c
 *
 * Strictly hardware-gated Windows stager & capsule blocker for:
 *   Model    : Dell G15 5510 (10th Gen Intel Core i7-10870H / i5-10200H Comet Lake-H)
 *   Problem  : Ctrl+Esc BIOS Recovery latches Dell EC 0x0E9A = 1, causing
 *              PlatformInitPreMem PEI Mode 4 to reset CpuSetup CFG Lock (0x3E)
 *              & Overclocking Lock (0xDA) on every boot.
 *
 * Embeds verified cpu-ec-unlock.efi (SHA-256: D718E0C3703D798C9C152EB1771B2BD404EDFEDE4F02FB19928085977B149684)
 * and stages it cleanly onto the GPT EFI System Partition (\EFI\DELL-G15-UNLOCK\unlock.efi).
 */

#include "common_win32.h"
#include "cpu_ec_unlock_efi_blob.h"
#include <winioctl.h>

#ifndef PARTITION_SYSTEM_GUID
static const GUID ESP_GPT_TYPE = {
    0xC12A7328u, 0xF81Fu, 0x11D2u, {0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B}
};
#else
static const GUID ESP_GPT_TYPE = PARTITION_SYSTEM_GUID;
#endif

static uint32_t read_cpuid_sig(void) {
    uint32_t eax = 1, ebx = 0, ecx = 0, edx = 0;
    __asm__ volatile("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
    return eax;
}

static int find_esp_volume_root(wchar_t *out_vol_root, size_t cch) {
    wchar_t vol[MAX_PATH];
    HANDLE find = FindFirstVolumeW(vol, MAX_PATH);
    if (find == INVALID_HANDLE_VALUE) return 0;

    int found = 0;
    do {
        size_t vlen = wcslen(vol);
        if (vlen < 5) continue;
        wchar_t dev_path[MAX_PATH];
        wcsncpy(dev_path, vol, MAX_PATH - 1);
        dev_path[MAX_PATH - 1] = L'\0';
        if (dev_path[vlen - 1] == L'\\') dev_path[vlen - 1] = L'\0';

        HANDLE hv = CreateFileW(dev_path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                OPEN_EXISTING, 0, NULL);
        if (hv != INVALID_HANDLE_VALUE) {
            PARTITION_INFORMATION_EX pinfo;
            DWORD ret = 0;
            if (DeviceIoControl(hv, IOCTL_DISK_GET_PARTITION_INFO_EX, NULL, 0,
                                &pinfo, sizeof(pinfo), &ret, NULL)) {
                if (pinfo.PartitionStyle == PARTITION_STYLE_GPT &&
                    memcmp(&pinfo.Gpt.PartitionType, &ESP_GPT_TYPE, sizeof(GUID)) == 0) {
                    wcsncpy(out_vol_root, vol, cch - 1);
                    out_vol_root[cch - 1] = L'\0';
                    found = 1;
                }
            }
            CloseHandle(hv);
        }
        if (found) break;
    } while (FindNextVolumeW(find, vol, MAX_PATH));

    FindVolumeClose(find);
    return found;
}

static int get_secure_boot_enabled(int *out_enabled) {
    *out_enabled = -1;
    HKEY hk = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State",
                      0, KEY_READ, &hk) != ERROR_SUCCESS) {
        return 0;
    }
    DWORD val = 0, sz = sizeof(val), type = 0;
    LONG rc = RegQueryValueExW(hk, L"UEFISecureBootEnabled", NULL, &type, (LPBYTE)&val, &sz);
    RegCloseKey(hk);
    if (rc == ERROR_SUCCESS && type == REG_DWORD) {
        *out_enabled = (val != 0) ? 1 : 0;
        return 1;
    }
    return 0;
}

static int check_hardware_gate(smbios_info_t *sm, uint32_t *cpuid_eax, char *err, size_t err_sz) {
    read_smbios_info(sm);
    *cpuid_eax = read_cpuid_sig();

    if (!str_icontains(sm->sys_manufacturer, "Dell")) {
        snprintf(err, err_sz, "System Manufacturer '%s' is not Dell.", sm->sys_manufacturer);
        return 0;
    }
    if (_stricmp(sm->sys_product, "Dell G15 5510") != 0) {
        snprintf(err, err_sz, "System Product '%s' is not 'Dell G15 5510'. Refusing to stage.", sm->sys_product);
        return 0;
    }
    if ((*cpuid_eax & 0x0FFF0FF0u) != 0x000A0650u) {
        snprintf(err, err_sz, "CPUID 0x%08X is not 10th Gen Comet Lake-H (0x000A065x).", *cpuid_eax);
        return 0;
    }
    return 1;
}

static int cmd_status(void) {
    smbios_info_t sm;
    uint32_t cpuid = 0;
    char gate_err[256] = {0};
    int gate_ok = check_hardware_gate(&sm, &cpuid, gate_err, sizeof(gate_err));

    int sb = -1;
    get_secure_boot_enabled(&sb);
    int has_bat = 0, bat_pct = -1;
    int ac_on = is_ac_power_online(&has_bat, &bat_pct);

    char blob_sha[65];
    sha256_hex(g_cpu_ec_unlock_efi, CPU_EC_UNLOCK_EFI_SIZE, blob_sha);

    printf("=================================================================\n");
    printf(" Dell G15 5510 CPU Undervolt Unlock Status (Read-Only)\n");
    printf("=================================================================\n");
    printf("System Manufacturer : %s\n", sm.sys_manufacturer);
    printf("System Product      : %s\n", sm.sys_product);
    printf("BIOS Version        : %s (%s)\n", sm.bios_version, sm.bios_vendor);
    printf("CPUID Signature     : 0x%08X\n", cpuid);
    printf("Hardware Gate       : %s%s%s\n",
           gate_ok ? "PASS (Dell G15 5510 / Comet Lake-H)" : "FAIL (",
           gate_ok ? "" : gate_err,
           gate_ok ? "" : ")");
    printf("Secure Boot         : %s\n",
           sb == 0 ? "DISABLED (ready for unsigned EFI tool)" :
           sb == 1 ? "ENABLED (must disable in F2 BIOS to boot unlock.efi)" : "Unknown");
    if (sb == 1) {
        printf("BitLocker Reminder  : Save your 48-digit BitLocker key (aka.ms/myrecoverykey) before disabling Secure Boot.\n");
    }
    printf("AC / Battery        : %s (Battery: %d%%)\n", ac_on ? "Plugged In" : "ON BATTERY", bat_pct);
    printf("Embedded EFI Tool   : %u bytes, SHA-256: %s\n", CPU_EC_UNLOCK_EFI_SIZE, blob_sha);

    wchar_t esp_vol[MAX_PATH];
    if (find_esp_volume_root(esp_vol, MAX_PATH)) {
        printf("EFI System Part.    : %ls\n", esp_vol);
        const wchar_t *rel_paths[] = {
            L"EFI\\DELL-G15-UNLOCK\\unlock.efi",
            L"EFI\\CPU-LOCK-PROBE\\unlock.efi"
        };
        for (size_t i = 0; i < 2; ++i) {
            wchar_t p[MAX_PATH];
            _snwprintf(p, MAX_PATH, L"%s%s", esp_vol, rel_paths[i]);
            size_t flen = 0;
            uint8_t *fb = read_file_bytes_w(p, &flen);
            DWORD err_rd = GetLastError();
            if (fb) {
                char fsha[65];
                sha256_hex(fb, flen, fsha);
                printf("  Staged %-32ls : PRESENT (%zu bytes, %s)\n",
                       rel_paths[i], flen,
                       strcmp(fsha, CPU_EC_UNLOCK_EFI_SHA256) == 0 ? "MATCHES EMBEDDED EFI" : fsha);
                free(fb);
            } else if (err_rd == ERROR_ACCESS_DENIED) {
                printf("  Staged %-32ls : (Run as Administrator to inspect ESP)\n", rel_paths[i]);
            } else {
                printf("  Staged %-32ls : Not present\n", rel_paths[i]);
            }
        }
    } else {
        printf("EFI System Part.    : %s\n",
               is_running_as_admin() ? "Not found" : "Run as Administrator to inspect ESP partition");
    }
    return gate_ok ? 0 : 1;
}

static int cmd_stage(void) {
    if (!is_running_as_admin()) {
        fprintf(stderr, "ERROR: Administrator rights required to write to EFI System Partition.\n");
        return 1;
    }
    smbios_info_t sm;
    uint32_t cpuid = 0;
    char gate_err[256] = {0};
    if (!check_hardware_gate(&sm, &cpuid, gate_err, sizeof(gate_err))) {
        fprintf(stderr, "ERROR: Hardware gate failed: %s\n", gate_err);
        return 1;
    }
    int sb = -1;
    if (get_secure_boot_enabled(&sb) && sb != 0) {
        fprintf(stderr, "ERROR: Secure Boot is ENABLED. Enter BIOS (F2) -> Boot -> Secure Boot = Disabled first.\n");
        return 1;
    }
    int has_bat = 0, pct = -1;
    if (!is_ac_power_online(&has_bat, &pct) || (has_bat && pct >= 0 && pct < 15)) {
        fprintf(stderr, "ERROR: Plug in AC power and ensure battery >= 15%% before staging.\n");
        return 1;
    }

    char blob_sha[65];
    sha256_hex(g_cpu_ec_unlock_efi, CPU_EC_UNLOCK_EFI_SIZE, blob_sha);
    if (strcmp(blob_sha, CPU_EC_UNLOCK_EFI_SHA256) != 0) {
        fprintf(stderr, "ERROR: Embedded EFI integrity check failed!\n");
        return 1;
    }

    wchar_t esp_vol[MAX_PATH];
    if (!find_esp_volume_root(esp_vol, MAX_PATH)) {
        fprintf(stderr, "ERROR: Could not locate GPT EFI System Partition.\n");
        return 1;
    }

    wchar_t efi_root[MAX_PATH], unlock_dir[MAX_PATH], unlock_file[MAX_PATH];
    _snwprintf(efi_root, MAX_PATH, L"%sEFI", esp_vol);
    _snwprintf(unlock_dir, MAX_PATH, L"%sEFI\\DELL-G15-UNLOCK", esp_vol);
    _snwprintf(unlock_file, MAX_PATH, L"%sEFI\\DELL-G15-UNLOCK\\unlock.efi", esp_vol);
    ensure_dir_w(efi_root);
    if (!ensure_dir_w(unlock_dir)) {
        fprintf(stderr, "ERROR: Failed to create %ls\n", unlock_dir);
        return 1;
    }

    if (!write_file_bytes_w(unlock_file, g_cpu_ec_unlock_efi, CPU_EC_UNLOCK_EFI_SIZE)) {
        fprintf(stderr, "ERROR: Failed to write %ls\n", unlock_file);
        return 1;
    }

    size_t rb_len = 0;
    uint8_t *rb = read_file_bytes_w(unlock_file, &rb_len);
    if (!rb || rb_len != CPU_EC_UNLOCK_EFI_SIZE) {
        fprintf(stderr, "ERROR: Failed to read back staged EFI binary.\n");
        if (rb) free(rb);
        return 1;
    }
    char rb_sha[65];
    sha256_hex(rb, rb_len, rb_sha);
    free(rb);

    if (strcmp(rb_sha, CPU_EC_UNLOCK_EFI_SHA256) != 0) {
        fprintf(stderr, "ERROR: Readback SHA-256 mismatch (%s)!\n", rb_sha);
        return 1;
    }

    printf("\nSUCCESS: Staged \\EFI\\DELL-G15-UNLOCK\\unlock.efi (%zu bytes, SHA-256: %s)\n\n",
           rb_len, rb_sha);
    printf("Next Steps:\n");
    printf("  0. BitLocker Check: If BitLocker is on, confirm your 48-digit recovery key is saved (https://aka.ms/myrecoverykey).\n");
    printf("  1. Restart and tap F12 at the Dell logo -> choose 'BIOS Setup' or 'Boot From File' (or add boot option).\n");
    printf("     If adding a boot entry in F2 BIOS: General -> Boot Sequence -> Add Boot Option -> select \\EFI\\DELL-G15-UNLOCK\\unlock.efi.\n");
    printf("  2. Boot unlock.efi -> press [U] to clear EC 0x0E9A & unlock CpuSetup (0x3E=0, 0xDA=0).\n");
    printf("  3. Press [C] for Cold Reset (port 0xCF9) and boot into Windows.\n");
    printf("  4. Open ThrottleStop 9.7 and verify FIVR no longer says 'Locked'.\n");
    return 0;
}

static int cmd_remove(void) {
    if (!is_running_as_admin()) {
        fprintf(stderr, "ERROR: Administrator rights required.\n");
        return 1;
    }
    wchar_t esp_vol[MAX_PATH], unlock_dir[MAX_PATH], unlock_file[MAX_PATH];
    if (!find_esp_volume_root(esp_vol, MAX_PATH)) {
        fprintf(stderr, "ERROR: Could not locate GPT EFI System Partition.\n");
        return 1;
    }
    _snwprintf(unlock_dir, MAX_PATH, L"%sEFI\\DELL-G15-UNLOCK", esp_vol);
    _snwprintf(unlock_file, MAX_PATH, L"%sEFI\\DELL-G15-UNLOCK\\unlock.efi", esp_vol);
    DeleteFileW(unlock_file);
    RemoveDirectoryW(unlock_dir);
    printf("Removed \\EFI\\DELL-G15-UNLOCK\\unlock.efi (if present).\n");
    return 0;
}

static int cmd_block_capsule(void) {
    if (!is_running_as_admin()) {
        fprintf(stderr, "ERROR: Administrator rights required.\n");
        return 1;
    }
    HKEY res_root = NULL;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Enum\\UEFI", 0, KEY_READ, &res_root) != ERROR_SUCCESS) {
        printf("No HKLM\\SYSTEM\\CurrentControlSet\\Enum\\UEFI entries found.\n");
        return 0;
    }
    int disabled = 0;
    for (DWORD i = 0; i < 64; ++i) {
        wchar_t sub[256];
        DWORD slen = 256;
        if (RegEnumKeyExW(res_root, i, sub, &slen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
        if (_wcsnicmp(sub, L"RES_{", 5) != 0) continue;
        wchar_t sub_path[512];
        _snwprintf(sub_path, 512, L"SYSTEM\\CurrentControlSet\\Enum\\UEFI\\%s", sub);
        HKEY sk = NULL;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, sub_path, 0, KEY_READ, &sk) == ERROR_SUCCESS) {
            for (DWORD j = 0; j < 16; ++j) {
                wchar_t inst[64];
                DWORD ilen = 64;
                if (RegEnumKeyExW(sk, j, inst, &ilen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
                wchar_t cmd[512];
                char out[1024];
                DWORD code = 1;
                _snwprintf(cmd, 512, L"pnputil.exe /disable-device \"UEFI\\%s\\%s\"", sub, inst);
                if (run_cmd_capture_w(cmd, &code, out, sizeof(out)) && code == 0) {
                    printf("Disabled UEFI Capsule device: UEFI\\%ls\\%ls\n", sub, inst);
                    ++disabled;
                }
            }
            RegCloseKey(sk);
        }
    }
    RegCloseKey(res_root);
    if (!disabled) {
        printf("No active UEFI\\RES_* capsule firmware devices disabled (already disabled or none present).\n");
    }
    return 0;
}

static int cmd_probe(void) {
    smbios_info_t sm;
    read_smbios_info(&sm);
    uint32_t cpuid = read_cpuid_sig();
    char gate_err[256] = {0};
    int gate_ok = check_hardware_gate(&sm, &cpuid, gate_err, sizeof(gate_err));

    int sb = -1;
    get_secure_boot_enabled(&sb);
    int has_bat = 0, bat_pct = -1;
    int ac_on = is_ac_power_online(&has_bat, &bat_pct);

    uint32_t ext_model = ((cpuid >> 16) & 0xFu);
    uint32_t model = ((cpuid >> 4) & 0xFu) | (ext_model << 4);
    uint32_t family = ((cpuid >> 8) & 0xFu) + ((cpuid >> 20) & 0xFFu);
    uint32_t stepping = cpuid & 0xFu;

    printf("### Read-Only Compatibility Probe (`dell-g15-5510-cpu-unlock.exe probe`)\n");
    printf("- **System:** %s %s\n",
           sm.sys_manufacturer[0] ? sm.sys_manufacturer : "(unknown)",
           sm.sys_product[0] ? sm.sys_product : "(unknown)");
    printf("- **BIOS:** `%s` (%s)\n",
           sm.bios_version[0] ? sm.bios_version : "(unknown)",
           sm.bios_vendor[0] ? sm.bios_vendor : "(unknown)");
    printf("- **CPUID:** `0x%08X` (Family `%u`, Model `0x%02X`, Stepping `%u`)\n",
           cpuid, family, model, stepping);
    printf("- **Secure Boot:** %s\n",
           sb == 0 ? "Disabled" : sb == 1 ? "Enabled" : "Unknown");
    printf("- **Power:** %s (Battery %d%%)\n", ac_on ? "AC Online" : "Battery", bat_pct);
    printf("- **G15 5510 Gate:** %s%s%s\n",
           gate_ok ? "PASS" : "NOT_G15_5510 (`",
           gate_ok ? "" : gate_err,
           gate_ok ? "" : "`)");

    HKEY res_root = NULL;
    printf("- **UEFI Capsule Entries (`UEFI\\RES_*`):** ");
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Enum\\UEFI", 0, KEY_READ, &res_root) == ERROR_SUCCESS) {
        int cnt = 0;
        for (DWORD i = 0; i < 64; ++i) {
            wchar_t sub[256];
            DWORD slen = 256;
            if (RegEnumKeyExW(res_root, i, sub, &slen, NULL, NULL, NULL, NULL) != ERROR_SUCCESS) break;
            if (_wcsnicmp(sub, L"RES_{", 5) != 0) continue;
            printf("%s`%ls`", cnt ? ", " : "", sub);
            ++cnt;
        }
        if (!cnt) printf("None");
        RegCloseKey(res_root);
    } else {
        printf("Unavailable");
    }
    printf("\n");
    return 0;
}

static void print_usage(void) {
    printf("dell-g15-5510-cpu-unlock.exe — Dell G15 5510 (BIOS <= 1.38.0) EC + CpuSetup Unlock Stager\n\n");
    printf("Usage:\n");
    printf("  dell-g15-5510-cpu-unlock.exe                 Interactive menu\n");
    printf("  dell-g15-5510-cpu-unlock.exe status          Hardware & ESP status (Read-Only)\n");
    printf("  dell-g15-5510-cpu-unlock.exe probe           Anonymized Markdown probe (Read-Only, safe on any Dell)\n");
    printf("  dell-g15-5510-cpu-unlock.exe stage           Stage cpu-ec-unlock.efi onto ESP (Admin)\n");
    printf("  dell-g15-5510-cpu-unlock.exe remove          Remove staged unlock.efi from ESP (Admin)\n");
    printf("  dell-g15-5510-cpu-unlock.exe block-capsule   Disable Windows Update BIOS Capsule devices (Admin)\n");
}

int wmain(int argc, wchar_t **argv) {
    if (argc >= 2) {
        if (_wcsicmp(argv[1], L"--help") == 0 || _wcsicmp(argv[1], L"-h") == 0 || _wcsicmp(argv[1], L"help") == 0) {
            print_usage();
            return 0;
        }
        if (_wcsicmp(argv[1], L"status") == 0) return cmd_status();
        if (_wcsicmp(argv[1], L"probe") == 0) return cmd_probe();
        if (_wcsicmp(argv[1], L"stage") == 0) return cmd_stage();
        if (_wcsicmp(argv[1], L"remove") == 0) return cmd_remove();
        if (_wcsicmp(argv[1], L"block-capsule") == 0) return cmd_block_capsule();
        print_usage();
        return 1;
    }

    for (;;) {
        printf("\n=== Dell G15 5510 CPU Undervolt Unlock Stager (%s) ===\n",
               is_running_as_admin() ? "Administrator" : "Standard User");
        printf("1. Check Dell G15 5510 Compatibility & ESP Status (Read-Only)\n");
        printf("2. Stage cpu-ec-unlock.efi onto EFI System Partition\n");
        printf("3. Block Windows Update UEFI Capsule BIOS Flashes\n");
        printf("4. Remove Staged unlock.efi from ESP\n");
        printf("5. Export Read-Only Probe Report for GitHub Issue (Safe on Any Dell)\n");
        printf("Q. Quit\n");
        printf("Choice: ");
        fflush(stdout);

        char buf[32] = {0};
        if (!fgets(buf, sizeof(buf), stdin)) break;
        char c = (char)toupper((unsigned char)buf[0]);
        if (c == 'Q') break;
        if (c == '1') {
            cmd_status();
        } else if (c == '5') {
            cmd_probe();
        } else if (c == '2' || c == '3' || c == '4') {
            const wchar_t *arg = (c == '2') ? L"stage" : (c == '3') ? L"block-capsule" : L"remove";
            if (!is_running_as_admin()) {
                if (!relaunch_as_admin(arg)) printf("Elevation declined or failed.\n");
            } else {
                if (c == '2') cmd_stage();
                else if (c == '3') cmd_block_capsule();
                else cmd_remove();
            }
        }
    }
    pause_if_interactive();
    return 0;
}

int main(void) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    int rc = wmain(argc, argv);
    if (argv) LocalFree(argv);
    return rc;
}

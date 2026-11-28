/*
 * Dell G15 5510 (BIOS 1.38.0) Guarded EC 0x0E9A Clear + CpuSetup Unlock UEFI Utility
 *
 * 1. Reads and displays live MSR 0x194[20] (OC Lock), MSR 0xE2[15] (CFG Lock),
 *    PEI BootMode (from PHIT HOB), Dell EC property 0x0E9A (via EcStorageAgentDxe
 *    and/or DellVariable2Dxe), and CpuSetup (820 bytes, attrs=7).
 * 2. Waits for explicit user key confirmation:
 *      [U] Clear EC 0x0E9A -> 0 (verified by readback) AND unlock CpuSetup
 *          offsets 0x3E=0 (CFG Lock) & 0xDA=0 (Overclocking Lock), verified
 *          across all 820 bytes by immediate GetVariable readback.
 *      [R] Restore CpuSetup locks (0x3E=1, 0xDA=1) with full 820-byte readback.
 *      [Q/Esc] Cancel with zero writes.
 * 3. After verified write (or cancel), prompts [C] Cold Reset (port 0xCF9=0x0E via
 *    UEFI ResetSystem(EfiResetCold), matching Dell Setup Save & Exit so sticky CPU
 *    MSR locks re-initialize from unlocked CpuSetup) or [W] Warm Reset.
 */

#include <stdint.h>
#include <stddef.h>

typedef uint64_t EFI_STATUS;
typedef uint64_t UINTN;
typedef uint16_t CHAR16;

typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } EFI_GUID;
typedef struct { uint64_t signature; uint32_t revision, size, crc, reserved; } EFI_HEADER;

typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_OUTPUT;
struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    void *reset;
    EFI_STATUS (*output_string)(EFI_OUTPUT *, const CHAR16 *);
};

typedef struct { uint16_t scan_code, unicode_char; } EFI_KEY;
typedef struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_INPUT;
struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STATUS (*reset)(EFI_INPUT *, uint8_t);
    EFI_STATUS (*read_key)(EFI_INPUT *, EFI_KEY *);
    void *wait_for_key;
};

typedef struct {
    EFI_HEADER header;
    void *get_time, *set_time, *get_wakeup, *set_wakeup, *set_virtual_map, *convert_pointer;
    EFI_STATUS (*get_variable)(const CHAR16 *, const EFI_GUID *, uint32_t *, UINTN *, void *);
    void *next_variable;
    EFI_STATUS (*set_variable)(const CHAR16 *, const EFI_GUID *, uint32_t, UINTN, const void *);
    void *get_next_high_mono;
    void (*reset_system)(uint32_t reset_type, EFI_STATUS status, UINTN data_size, void *data);
} EFI_RUNTIME;

typedef struct {
    EFI_HEADER header;
    void *before_events[7];
    EFI_STATUS (*create_event)(uint32_t, UINTN, void *, void *, void **);
    EFI_STATUS (*set_timer)(void *, uint32_t, uint64_t);
    EFI_STATUS (*wait_for_event)(UINTN, void **, UINTN *);
    void *signal_event;
    EFI_STATUS (*close_event)(void *);
    void *before_stall[16];
    EFI_STATUS (*stall)(UINTN);
    void *after_stall[8];
    EFI_STATUS (*locate_protocol)(const EFI_GUID *, void *, void **);
} EFI_BOOT;

typedef struct {
    EFI_GUID vendor_guid;
    void *vendor_table;
} EFI_CONFIG_TABLE;

typedef struct {
    EFI_HEADER header;
    CHAR16 *vendor; uint32_t revision; uint32_t pad;
    void *con_in_handle; EFI_INPUT *con_in; void *con_out_handle;
    EFI_OUTPUT *con_out;
    void *stderr_handle, *stderr_output;
    EFI_RUNTIME *runtime;
    EFI_BOOT *boot;
    UINTN num_table_entries;
    EFI_CONFIG_TABLE *config_table;
} EFI_SYSTEM;

_Static_assert(sizeof(EFI_GUID) == 16 && sizeof(UINTN) == 8, "UEFI x64 ABI required");
_Static_assert(offsetof(EFI_SYSTEM, con_out) == 64, "con_out offset");
_Static_assert(offsetof(EFI_SYSTEM, runtime) == 88, "runtime offset");
_Static_assert(offsetof(EFI_SYSTEM, boot) == 96, "boot offset");
_Static_assert(offsetof(EFI_SYSTEM, num_table_entries) == 104, "num_table_entries offset");
_Static_assert(offsetof(EFI_SYSTEM, config_table) == 112, "config_table offset");
_Static_assert(offsetof(EFI_RUNTIME, get_variable) == 72, "get_variable offset");
_Static_assert(offsetof(EFI_RUNTIME, set_variable) == 88, "set_variable offset");
_Static_assert(offsetof(EFI_RUNTIME, reset_system) == 104, "reset_system offset");
_Static_assert(offsetof(EFI_BOOT, create_event) == 80, "create_event offset");
_Static_assert(offsetof(EFI_BOOT, stall) == 248, "stall offset");
_Static_assert(offsetof(EFI_BOOT, locate_protocol) == 320, "locate_protocol offset");

/* EcStorageAgentDxe protocol: 00c051df-0e01-4640-bcdb-facb217885b0
 * Verified from 1.38.0 binary (SHA256 f00e8c5e...): +0x10 GetProperty, +0x18 SetProperty */
typedef struct DELL_EC_AGENT DELL_EC_AGENT;
struct DELL_EC_AGENT {
    void *reserved0;
    void *reserved1;
    EFI_STATUS (*get_property)(DELL_EC_AGENT *, uint32_t prop_id, const EFI_GUID *ns, uint64_t *size, void *buf);
    EFI_STATUS (*set_property)(DELL_EC_AGENT *, uint32_t prop_id, const EFI_GUID *ns, uint64_t size, const void *buf);
};

/* DellVariable2Dxe protocol: 71db7b7e-4165-48fa-ac9d-f9af4cefc534
 * Verified from 1.38.0 binary (SHA256 0a3bab9d...): +0x00 GetProperty, +0x08 SetProperty */
typedef struct DELL_VAR2_PROTO DELL_VAR2_PROTO;
struct DELL_VAR2_PROTO {
    EFI_STATUS (*get_property)(DELL_VAR2_PROTO *, uint32_t prop_id, const EFI_GUID *ns, uint64_t *size, void *buf);
    EFI_STATUS (*set_property)(DELL_VAR2_PROTO *, uint32_t prop_id, const EFI_GUID *ns, uint64_t size, const void *buf);
};

static const EFI_GUID cpu_guid = {0xb08f97ff, 0xe6e8, 0x4193, {0xa9,0x97,0x5e,0x9e,0x9b,0x0a,0xdb,0x32}};
static const EFI_GUID ec_agent_guid = {0x00c051df, 0x0e01, 0x4640, {0xbc,0xdb,0xfa,0xcb,0x21,0x78,0x85,0xb0}};
static const EFI_GUID dell_var2_guid = {0x71db7b7e, 0x4165, 0x48fa, {0xac,0x9d,0xf9,0xaf,0x4c,0xef,0xc5,0x34}};
static const EFI_GUID dell_ns_guid = {0x417acee0, 0x6fa9, 0x4a82, {0x99,0xd7,0xf9,0xb1,0xdd,0x27,0x1e,0x48}};
static const EFI_GUID hob_list_guid = {0x7739f24c, 0x93d7, 0x11d4, {0x9a,0x3a,0x00,0x90,0x27,0x3f,0xc1,0x4d}};

static const CHAR16 cpu_name[] = L"CpuSetup";

static const uint8_t known_locked_sha[32] = {
    0x14,0x00,0xc5,0xf9,0x8f,0x27,0x60,0x99,0x9c,0xed,0x04,0x44,0x4d,0xe7,0x4d,0xca,
    0x1b,0x59,0x14,0x7c,0xa9,0x54,0xb1,0xb2,0xae,0x7f,0x25,0x93,0x7e,0x9c,0x28,0xd5
};
static const uint8_t known_unlocked_sha[32] = {
    0x0b,0x88,0xa1,0x3c,0x23,0x1c,0x7a,0x24,0x6c,0x72,0x1b,0x61,0xf8,0xee,0xa0,0xd8,
    0xfb,0x0d,0x82,0x39,0x8f,0x56,0x15,0x00,0x1b,0x8f,0x9e,0xe7,0x36,0x87,0x18,0x3d
};

static uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }
static const uint32_t sha_k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static void sha256_820(const uint8_t *data, uint8_t digest[32]) {
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                     0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    uint8_t block[64];
    for (unsigned b = 0; b < 13; ++b) {
        for (unsigned i = 0; i < 64; ++i) {
            unsigned pos = b * 64 + i;
            block[i] = pos < 820 ? data[pos] : pos == 820 ? 0x80 : 0;
        }
        if (b == 12) { block[62] = 0x19; block[63] = 0xa0; }
        uint32_t w[64];
        for (unsigned i = 0; i < 16; ++i)
            w[i] = ((uint32_t)block[4*i]<<24) | ((uint32_t)block[4*i+1]<<16) |
                   ((uint32_t)block[4*i+2]<<8) | block[4*i+3];
        for (unsigned i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15]>>3);
            uint32_t s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2]>>10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0], bb=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], j=h[7];
        for (unsigned i = 0; i < 64; ++i) {
            uint32_t s1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = j + s1 + ch + sha_k[i] + w[i];
            uint32_t s0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
            uint32_t maj = (a & bb) ^ (a & c) ^ (bb & c);
            uint32_t t2 = s0 + maj;
            j=g; g=f; f=e; e=d+t1; d=c; c=bb; bb=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=bb; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=j;
    }
    for (unsigned i = 0; i < 8; ++i)
        for (unsigned j = 0; j < 4; ++j)
            digest[4*i+j] = (uint8_t)(h[i] >> (24 - 8*j));
}

static int equal_bytes(const uint8_t *a, const uint8_t *b, unsigned n) {
    for (unsigned i = 0; i < n; ++i) if (a[i] != b[i]) return 0;
    return 1;
}

static void puts16(EFI_SYSTEM *st, const CHAR16 *s) {
    st->con_out->output_string(st->con_out, s);
}

static void print_hex64(EFI_SYSTEM *st, uint64_t val, int nibbles) {
    CHAR16 buf[20];
    buf[0] = '0'; buf[1] = 'x';
    for (int i = 0; i < nibbles; ++i) {
        unsigned nib = (unsigned)((val >> ((nibbles - 1 - i) * 4)) & 0xFU);
        buf[2 + i] = (CHAR16)(nib < 10 ? ('0' + nib) : ('A' + nib - 10));
    }
    buf[2 + nibbles] = 0;
    puts16(st, buf);
}

static uint64_t rdmsr_safe(uint32_t reg) {
    uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
    __asm__ volatile ("cpuid" : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "a"(1), "c"(0));
    if ((eax & 0x0FFF0FF0U) != 0x000A0650U || (edx & (1U << 5)) == 0) return 0xFFFFFFFFFFFFFFFFULL;
    uint32_t lo = 0, hi = 0;
    __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(reg));
    return ((uint64_t)hi << 32) | lo;
}

static int guid_eq(const EFI_GUID *x, const EFI_GUID *y) {
    return equal_bytes((const uint8_t *)x, (const uint8_t *)y, 16);
}

static uint32_t read_pei_boot_mode(EFI_SYSTEM *st) {
    if (!st->config_table) return 0xFFFFFFFFU;
    for (UINTN i = 0; i < st->num_table_entries && i < 128; ++i) {
        if (guid_eq(&st->config_table[i].vendor_guid, &hob_list_guid) && st->config_table[i].vendor_table) {
            const uint8_t *p = (const uint8_t *)st->config_table[i].vendor_table;
            uint16_t htype = *(const uint16_t *)(p + 0);
            uint16_t hlen  = *(const uint16_t *)(p + 2);
            if (htype == 0x0001 && hlen >= 56) {
                return *(const uint32_t *)(p + 12); /* PHIT BootMode at +12 */
            }
        }
    }
    return 0xFFFFFFFFU;
}

static CHAR16 wait_key_60s(EFI_SYSTEM *st) {
    if (!st->con_in || !st->con_in->wait_for_key) return 0;
    if (st->con_in->reset) st->con_in->reset(st->con_in, 0);
    void *timer = 0, *events[2];
    UINTN idx = 0;
    EFI_KEY key = {0, 0};
    if (st->boot->create_event(0x80000000U, 0, 0, 0, &timer) != 0) return 0;
    if (st->boot->set_timer(timer, 2, 600000000ULL) != 0) {
        st->boot->close_event(timer);
        return 0;
    }
    events[0] = st->con_in->wait_for_key;
    events[1] = timer;
    EFI_STATUS ws = st->boot->wait_for_event(2, events, &idx);
    st->boot->close_event(timer);
    if (ws != 0 || idx != 0) return 0;
    if (st->con_in->read_key(st->con_in, &key) != 0) return 0;
    if (key.unicode_char >= 'a' && key.unicode_char <= 'z')
        return (CHAR16)(key.unicode_char - 'a' + 'A');
    return key.unicode_char;
}

static EFI_STATUS read_ec_0e9a(EFI_SYSTEM *st, DELL_EC_AGENT **out_ec, DELL_VAR2_PROTO **out_v2, uint8_t *out_val, int *via_which) {
    *out_ec = 0; *out_v2 = 0; *via_which = 0;
    DELL_EC_AGENT *ec = 0;
    if (st->boot->locate_protocol(&ec_agent_guid, 0, (void **)&ec) == 0 && ec && ec->get_property && ec->set_property) {
        *out_ec = ec;
        uint64_t sz = 1; uint8_t v = 0xFF;
        EFI_STATUS s = ec->get_property(ec, 0x0E9A, &dell_ns_guid, &sz, &v);
        if (s == 0 && sz == 1) { *out_val = v; *via_which = 1; return 0; }
    }
    DELL_VAR2_PROTO *v2 = 0;
    if (st->boot->locate_protocol(&dell_var2_guid, 0, (void **)&v2) == 0 && v2 && v2->get_property && v2->set_property) {
        *out_v2 = v2;
        uint64_t sz = 1; uint8_t v = 0xFF;
        EFI_STATUS s = v2->get_property(v2, 0x0E9A, &dell_ns_guid, &sz, &v);
        if (s == 0 && sz == 1) { *out_val = v; *via_which = 2; return 0; }
    }
    return 0x800000000000000EULL;
}

static EFI_STATUS clear_ec_0e9a(DELL_EC_AGENT *ec, DELL_VAR2_PROTO *v2, uint8_t *after_val) {
    uint8_t zero = 0;
    EFI_STATUS ws = 0x800000000000000EULL;
    if (ec) {
        ws = ec->set_property(ec, 0x0E9A, &dell_ns_guid, 1, &zero);
        if (ws == 0) {
            uint64_t sz = 1; uint8_t rb = 0xFF;
            EFI_STATUS rs = ec->get_property(ec, 0x0E9A, &dell_ns_guid, &sz, &rb);
            if (rs == 0 && sz == 1) { *after_val = rb; return rb == 0 ? 0 : 0x8000000000000007ULL; }
            return rs;
        }
    }
    if (v2) {
        ws = v2->set_property(v2, 0x0E9A, &dell_ns_guid, 1, &zero);
        if (ws == 0) {
            uint64_t sz = 1; uint8_t rb = 0xFF;
            EFI_STATUS rs = v2->get_property(v2, 0x0E9A, &dell_ns_guid, &sz, &rb);
            if (rs == 0 && sz == 1) { *after_val = rb; return rb == 0 ? 0 : 0x8000000000000007ULL; }
            return rs;
        }
    }
    return ws;
}

static EFI_STATUS read_cpusetup(EFI_SYSTEM *st, uint8_t buf[820], uint32_t *attrs) {
    UINTN sz = 820; *attrs = 0;
    EFI_STATUS s = st->runtime->get_variable(cpu_name, &cpu_guid, attrs, &sz, buf);
    if (s != 0) return s;
    if (sz != 820 || *attrs != 7) return 0x8000000000000002ULL;
    return 0;
}

static uint8_t g_orig[820], g_second[820], g_candidate[820], g_after[820], g_digest[32];

EFI_STATUS efi_main(void *image, EFI_SYSTEM *st) {
    (void)image;
    puts16(st, L"\r\n=== Dell G15 5510 (BIOS 1.38.0) EC + CpuSetup Unlock Utility ===\r\n");

    uint32_t boot_mode = read_pei_boot_mode(st);
    puts16(st, L"PEI BootMode : ");
    print_hex64(st, boot_mode, 8);
    puts16(st, boot_mode == 4 ? L" (BOOT_WITH_DEFAULT_SETTINGS)\r\n" : boot_mode == 0 ? L" (NORMAL)\r\n" : L"\r\n");

    uint64_t msr194 = rdmsr_safe(0x194);
    uint64_t msre2  = rdmsr_safe(0xE2);
    puts16(st, L"MSR 0x194    : "); print_hex64(st, msr194, 16);
    puts16(st, ((msr194 >> 20) & 1) ? L" [OC_LOCK=1]\r\n" : L" [OC_LOCK=0 UNLOCKED!]\r\n");
    puts16(st, L"MSR 0xE2     : "); print_hex64(st, msre2, 16);
    puts16(st, ((msre2 >> 15) & 1) ? L" [CFG_LOCK=1]\r\n" : L" [CFG_LOCK=0 UNLOCKED!]\r\n");

    DELL_EC_AGENT *ec = 0; DELL_VAR2_PROTO *v2 = 0;
    uint8_t ec_val = 0xFF; int via = 0;
    EFI_STATUS ec_st = read_ec_0e9a(st, &ec, &v2, &ec_val, &via);
    puts16(st, L"EC 0x0E9A    : ");
    if (ec_st == 0) {
        print_hex64(st, ec_val, 2);
        puts16(st, via == 1 ? L" (via EcStorageAgentDxe)\r\n" : L" (via DellVariable2Dxe)\r\n");
    } else {
        puts16(st, L"UNAVAILABLE (status="); print_hex64(st, ec_st, 16); puts16(st, L")\r\n");
    }

    uint32_t attrs = 0, attrs2 = 0, attrs3 = 0;
    EFI_STATUS cs = read_cpusetup(st, g_orig, &attrs);
    if (cs != 0) {
        puts16(st, L"ERROR: CpuSetup read failed: "); print_hex64(st, cs, 16); puts16(st, L"\r\n");
        st->boot->stall(10000000);
        return cs;
    }
    sha256_820(g_orig, g_digest);
    int is_known_locked   = equal_bytes(g_digest, known_locked_sha, 32);
    int is_known_unlocked = equal_bytes(g_digest, known_unlocked_sha, 32);

    puts16(st, L"CpuSetup     : 0x3E(CFG)="); print_hex64(st, g_orig[0x3E], 2);
    puts16(st, L"  0xDA(OC)="); print_hex64(st, g_orig[0xDA], 2);
    puts16(st, L"  0x1B7(Feat)="); print_hex64(st, g_orig[0x1B7], 2);
    if (is_known_locked) puts16(st, L" [EXACT LOCKED BASELINE]\r\n");
    else if (is_known_unlocked) puts16(st, L" [EXACT UNLOCKED TARGET]\r\n");
    else puts16(st, L" [VALID 820B, OTHER TELEMETRY]\r\n");

    if (g_orig[0x3E] > 1 || g_orig[0xDA] > 1 || g_orig[0x1B7] != 0) {
        puts16(st, L"REFUSED: Unexpected CpuSetup lock/feature byte values.\r\n");
        st->boot->stall(10000000);
        return 0x800000000000001AULL;
    }

    puts16(st, L"\r\nActions (60s timeout):\r\n");
    puts16(st, L"  [U] Clear EC 0x0E9A -> 0 AND Unlock CpuSetup (0x3E=0, 0xDA=0)\r\n");
    puts16(st, L"  [R] Restore Locked CpuSetup (0x3E=1, 0xDA=1)\r\n");
    puts16(st, L"  [Any other key] Cancel with no writes\r\n> ");

    CHAR16 action = wait_key_60s(st);
    puts16(st, L"\r\n");

    if (action == 'U' || action == 'R') {
        uint8_t target_bit = (action == 'U') ? 0 : 1;

        if (action == 'U' && ec_st == 0 && ec_val != 0) {
            puts16(st, L"Clearing EC 0x0E9A to 0x00... ");
            uint8_t ec_after = 0xFF;
            EFI_STATUS clr = clear_ec_0e9a(ec, v2, &ec_after);
            if (clr != 0) {
                puts16(st, L"FAILED (status="); print_hex64(st, clr, 16);
                puts16(st, L", readback="); print_hex64(st, ec_after, 2);
                puts16(st, L"). Aborting before CpuSetup write.\r\n");
                st->boot->stall(10000000);
                return clr;
            }
            puts16(st, L"VERIFIED (readback=0x00)!\r\n");
        } else if (action == 'U' && ec_st == 0 && ec_val == 0) {
            puts16(st, L"EC 0x0E9A is already 0x00 (clean).\r\n");
        }

        if (read_cpusetup(st, g_second, &attrs2) != 0 || attrs2 != attrs || !equal_bytes(g_orig, g_second, 820)) {
            puts16(st, L"ABORTED: CpuSetup changed before write.\r\n");
            st->boot->stall(10000000);
            return 0x800000000000001AULL;
        }

        for (unsigned i = 0; i < 820; ++i) g_candidate[i] = g_second[i];
        g_candidate[0x3E] = target_bit;
        g_candidate[0xDA] = target_bit;

        if (action == 'U' && is_known_locked) {
            uint8_t cand_sha[32];
            sha256_820(g_candidate, cand_sha);
            if (!equal_bytes(cand_sha, known_unlocked_sha, 32)) {
                puts16(st, L"ABORTED: Candidate SHA-256 mismatch.\r\n");
                st->boot->stall(10000000);
                return 0x800000000000001AULL;
            }
        }

        puts16(st, L"Writing CpuSetup via SetVariable... ");
        EFI_STATUS ws = st->runtime->set_variable(cpu_name, &cpu_guid, attrs, 820, g_candidate);
        EFI_STATUS rs = read_cpusetup(st, g_after, &attrs3);
        if (ws == 0 && rs == 0 && attrs3 == attrs && equal_bytes(g_after, g_candidate, 820)) {
            puts16(st, L"WRITE & FULL 820-BYTE READBACK VERIFIED!\r\n");
        } else {
            puts16(st, L"FAILED/UNCERTAIN (write="); print_hex64(st, ws, 16);
            puts16(st, L", read="); print_hex64(st, rs, 16); puts16(st, L")\r\n");
            st->boot->stall(10000000);
            return ws != 0 ? ws : 0x8000000000000007ULL;
        }
    } else {
        puts16(st, L"Cancelled - zero writes performed.\r\n");
    }

    puts16(st, L"\r\nReboot options (60s timeout):\r\n");
    puts16(st, L"  [C] Cold Reset (Recommended - re-inits CPU MSRs & boots Windows)\r\n");
    puts16(st, L"  [W] Warm Reset\r\n");
    puts16(st, L"  [Any other key] Return to firmware\r\n> ");
    CHAR16 rkey = wait_key_60s(st);
    puts16(st, L"\r\n");
    if (rkey == 'C') {
        st->runtime->reset_system(0 /* EfiResetCold */, 0, 0, 0);
    } else if (rkey == 'W') {
        st->runtime->reset_system(1 /* EfiResetWarm */, 0, 0, 0);
    }
    return 0;
}

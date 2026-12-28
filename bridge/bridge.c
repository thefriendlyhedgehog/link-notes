/*
 * link-notes-bridge: In-process Link Notes (libPorterDll) bridge for TOTK Switch 2 Edition.
 *
 * Hooks nn::account::EnsureNetworkServiceAccountAvailable and nn::ro::LoadModule in main's
 * GOT so TOTK unlocks the in-game ZELDA NOTES menu offline without Nintendo Account sign-in,
 * redirects porter::global::* calls cleanly after libPorterDll loads, and streams live Link
 * (X, Y, Z, front, layer) telemetry over LAN UDP to the Link Notes companion app.
 */
#include "common/arch/arch.h"
#include "common/cmif.h"
#include "common/kaihen_ro.h"
#include "common/mem.h"
#include "common/sdlog.h"
#include "common/types.h"
#include "mod_flags.h" /* generated, see Makefile */
#include "quest_flags.h"
#include "korok_flags.h"
#include "overlay_link.h"

typedef int s32;
typedef short s16;

#ifndef S2_DEBUG_LOG
#define S2_DEBUG_LOG 1
#endif

extern u64 self_base(void) HIDDEN;
extern int hook_invoke_request_tramp(void *self) HIDDEN;
int hook_invoke_request_c(void *self, u64 x19_val, u64 x29_val) HIDDEN;

enum {
    MaxModules = 16,
    R_AARCH64_JUMP_SLOT = 1026,
    DefaultPort = 8766,
    DefaultHttpPort = 8765,
    DefaultIpBe = (10u << 24) | (100u << 16) | (100u << 8) | 1u, /* 10.100.100.1 */
};

typedef struct {
    u64 base, text, span;
} Module;

typedef struct {
    u64 hash, gnu_hash, strtab, symtab, strsz, jmprel, pltrelsz;
} DynInfo;

typedef struct {
    u32 st_name;
    u8  st_info;
    u8  st_other;
    u16 st_shndx;
    u64 st_value;
    u64 st_size;
} ElfSym;

typedef struct {
    u64 r_offset;
    u64 r_info;
    s64 r_addend;
} ElfRela;

typedef struct {
    u8  sin_len;
    u8  sin_family;
    u16 sin_port;
    u32 sin_addr;
    u8  sin_zero[8];
} SockAddrIn;

typedef Result (*FnLoadModule)(void *, const void *, void *, u64, int);
typedef Result (*FnLookupModSym)(u64 *out_addr, const void *mod, const char *name);
typedef void * (*FnMsgCreate)(void *heap);
typedef int    (*FnSocket)(int, int, int);
typedef s64    (*FnSendTo)(int, const void *, u64, int, const void *, u32);
typedef int    (*FnSockIsInit)(void);
typedef Result (*FnSockInit)(void *, u64, u64, int);
typedef int    (*FnSetSockOpt)(int, int, int, const void *, u32);
typedef int    (*FnConnect)(int, const void *, u32);
typedef s64    (*FnSend)(int, const void *, u64, int);
typedef s64    (*FnRecv)(int, void *, u64, int);
typedef int    (*FnClose)(int);
typedef int    (*FnBind)(int, const void *, u32);
typedef int    (*FnFcntl)(int, int, ...);
typedef int    (*FnGetSockOpt)(int, int, int, void *, u32 *);
typedef struct { int fd; s16 events, revents; } PollFd;
typedef int    (*FnPoll)(PollFd *, u64, int);
typedef u64    FsFileHandle;
typedef Result (*FnFsOpen)(FsFileHandle *, const char *, int);
typedef Result (*FnFsSize)(s64 *, FsFileHandle);
typedef Result (*FnFsRead)(u64 *, FsFileHandle, s64, void *, u64);
typedef void   (*FnFsClose)(FsFileHandle);
typedef Result (*FnMountSave)(const char *, const void *);
typedef void   (*FnUnmount)(const char *);
typedef Result (*FnCommit)(const char *);
typedef Result (*FnCreateThread)(void *, void (*)(void *), void *, void *, u64, int);
typedef void   (*FnStartThread)(void *);
typedef Result (*FnExtendSave)(const void *, s64, s64);
typedef Result (*FnGetSaveSize)(s64 *, s64 *, const void *);
typedef Result (*FnCreateCache)(int, s64, s64);

static Module g_modules[MaxModules];
static u32 g_module_count;
static u32 g_self_idx;
static u32 g_main_idx = 1;
static u32 g_sdk_idx;

static u32 g_sd_fs;

static int bridge_open_sd_fs(void) {
    if (g_sd_fs) return 1;
    u32 ro = 0;
    if (kh_ro_open(&ro) || !ro) return 0;

    u32 hen = 0, fsp = 0, sd = 0;
    if (!kh_ro_get_hen_session(ro, &hen) && hen) {
        const KhCmifRequest get_fsp = {.out_handle = &fsp};
        if (!kh_cmif_send(hen, 16, &get_fsp) && fsp) {
            const KhCmifRequest get_sd = {.out_handle = &sd};
            if (!kh_cmif_send(fsp, 18, &get_sd) && sd) {
                g_sd_fs = sd;
            }
            svc_close_handle(fsp);
        }
        svc_close_handle(hen);
    }
    svc_close_handle(ro);
    return g_sd_fs != 0;
}

static Result bridge_sd_open_write_file(const char *name, u32 *out_file) {
    *out_file = 0;
    if (!g_sd_fs) return 0xdead0010u;

    char path[0x301];
    kh_memset(path, 0, sizeof(path));
    for (u32 i = 0; name[i] && i + 1 < sizeof(path); i++) path[i] = name[i];

    const struct { u32 option, pad; u64 size; } create = {0, 0, 0};
    const KhCmifRequest make = {
        .in = &create,
        .in_size = sizeof(create),
        .pointer = path,
        .pointer_size = sizeof(path),
    };
    kh_cmif_send(g_sd_fs, 0, &make); /* fails if file already exists */

    const u32 mode = 7; /* read | write | append */
    const KhCmifRequest open = {
        .in = &mode,
        .in_size = sizeof(mode),
        .pointer = path,
        .pointer_size = sizeof(path),
        .out_handle = out_file,
    };
    Result rc = kh_cmif_send(g_sd_fs, 8, &open);
    if (!rc && *out_file) kh_sd_set_size(*out_file, 0);
    return rc ? rc : (*out_file ? 0 : 0xdead0011u);
}
static u32 g_host_ip_be = DefaultIpBe;
static u16 g_host_port = DefaultPort;
static u16 g_http_port = DefaultHttpPort;
static char g_token[68];
static u32 g_broadcast_enabled = 0;

static FnLoadModule   g_orig_load_module;
static FnLookupModSym g_nn_lookup_mod_sym;
static FnMsgCreate    g_msg_create_instance;
static FnSocket       g_nn_socket;
static FnSendTo       g_nn_sendto;
static FnSockIsInit   g_nn_sock_is_init;
static FnSockInit     g_nn_sock_init;
static FnSetSockOpt   g_nn_setsockopt;
static FnConnect      g_nn_connect;
static FnSend         g_nn_send;
static FnRecv         g_nn_recv;
static FnClose        g_nn_close;
static FnBind         g_nn_bind;
static FnFcntl        g_nn_fcntl;
static FnPoll         g_nn_poll;
static FnGetSockOpt   g_nn_getsockopt;
static FnFsOpen       g_nn_fs_open;
static FnFsSize       g_nn_fs_size;
static FnFsRead       g_nn_fs_read;
static FnFsClose      g_nn_fs_close;
static FnMountSave    g_orig_mount_save;
static FnUnmount      g_orig_unmount;
static FnCommit       g_orig_commit;
static FnCreateThread g_nn_create_thread;
static FnStartThread  g_nn_start_thread;
static FnExtendSave   g_orig_extend_save;
static FnGetSaveSize  g_orig_get_save_size;
static FnCreateCache  g_orig_create_cache;
static char           g_save_mount[16];
static volatile u32   g_save_mounted;

static u8 g_sock_pool[0x100000] __attribute__((aligned(0x1000)));
static u8 g_io_buf[16384] __attribute__((aligned(16)));
static u8 g_combine_buf[65536] __attribute__((aligned(8)));
static char g_http_buf[8192];
static char g_ugc_tx[4096];
static char g_ugc_rx[4096];
static volatile u32 g_http_lock;
static u32 g_sock_init_tried;
static int g_sock_fd = -1;
static int g_pair_fd = -1;
static volatile u32 g_udp_lock;
static volatile u32 g_sync_busy;
/* Save Slot 1 keeps its files at the mount root, Save Slot 2 under "01/". */
static const char *const g_save_roots[2] = {":/slot_0", ":/01/slot_0"};
static u32 g_seen_playtime[2][6]; /* last playtime read from each file */
static int g_active_root = -1;    /* playthrough and file saved most recently */
static int g_active_file = -1;
static u32 g_sync_pending = 1;
static u32 g_state_pending;       /* overlay state file is older than the save */
static u32 g_state_checked;
static LnStateHeader g_state;
static u32 g_quest_values[LN_MAX_WATCH]; /* as in the last save, for the state file */
static u32 g_korok_found[LN_MAX_KOROKS / 32u];
static u64 g_last_sync_scan_tick;
static u32 g_commit_hooked;       /* the game tells when a save is finished */
static volatile u32 g_spool_again; /* newly paired: send the last save once more */
static u64 g_last_send_tick;
static u64 g_last_pair_tick;
static u32 g_http_fail_streak;
static u64 g_last_overlay_tick;
static u64 g_tick_freq;
static u32 g_send_count;

#if S2_DEBUG_LOG
static char g_log[4096];
static u32 g_log_len;
static volatile u32 g_trace_mask;

static void log_s(const char *s) {
    while (*s && g_log_len < sizeof(g_log)) g_log[g_log_len++] = *s++;
}

static void log_x(const char *k, u64 v) {
    log_s(k);
    log_s("0x");
    int started = 0;
    for (int sh = 60; sh >= 0; sh -= 4) {
        u32 d = (u32)((v >> sh) & 15u);
        if (!d && !started && sh) continue;
        started = 1;
        char buf[2] = {"0123456789abcdef"[d], 0};
        log_s(buf);
    }
}

static void flush_log(void) {
    if (!g_sd_fs || !g_log_len) return;
    u32 f = 0;
    if (bridge_sd_open_write_file("/kaihen/link-notes-bridge.log", &f)) return;
    kh_sd_write_file(f, 0, g_log, g_log_len);
    svc_close_handle(f);
}

static void log_once(u32 bit, const char *msg) {
    const u32 mask = 1u << bit;
    if (!(__atomic_fetch_or(&g_trace_mask, mask, __ATOMIC_ACQ_REL) & mask)) {
        log_s(msg);
        flush_log();
    }
}
#else
static inline void log_s(const char *s) { (void)s; }
static inline void log_x(const char *k, u64 v) { (void)k; (void)v; }
static inline void flush_log(void) {}
static inline void log_once(u32 bit, const char *msg) { (void)bit; (void)msg; }
#endif

static int str_eq(const char *a, const char *b) {
    while (*a && *b) {
        if (*a++ != *b++) return 0;
    }
    return *a == *b;
}

static inline void spin_lock(volatile u32 *l) {
    /* Sleep instead of only spinning: a thread of lower priority may hold the lock, and on
     * the same core it does not get to run while this one keeps going. */
    for (u32 tries = 0; __atomic_exchange_n(l, 1u, __ATOMIC_ACQUIRE); tries++) {
        if (tries > 32u) svc_sleep_thread(100000); /* 0.1 ms */
    }
}

static inline void spin_unlock(volatile u32 *l) {
    __atomic_store_n(l, 0u, __ATOMIC_RELEASE);
}

static u64 read_cntvct(void) {
    u64 v;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v));
    return v;
}

static u64 read_cntfrq(void) {
    u64 v;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(v));
    return v;
}

static int is_readable(u64 addr, u64 size) {
    MemoryInfo info;
    u32 page = 0;
    if (svc_query_memory(&info, &page, addr)) return 0;
    return (info.perm & 1u) != 0 && addr >= info.addr && addr + size <= info.addr + info.size;
}

static int is_writable(u64 addr, u64 size) {
    MemoryInfo info;
    u32 page = 0;
    if (svc_query_memory(&info, &page, addr)) return 0;
    return (info.perm & 2u) != 0 && addr >= info.addr && addr + size <= info.addr + info.size;
}

#include "live_flags.h"

/* ---- Dynamic ELF inspection --------------------------------------------- */

static int read_dynamic(const Module *m, DynInfo *out) {
    kh_memset(out, 0, sizeof(*out));
    const u32 mod0 = *(const u32 *)(m->base + 4);
    if ((mod0 & 3u) || mod0 > m->span - 8) return 0;
    if (*(const u32 *)(m->base + mod0) != 0x30444f4du) return 0;
    const u64 dyn_va = m->base + mod0 + (s64)*(const int *)(m->base + mod0 + 4);
    if ((dyn_va & 7u) || dyn_va < m->base || dyn_va >= m->base + m->span) return 0;
    const u64 *e = (const u64 *)dyn_va;
    for (u32 i = 0; i < 128 && e[0]; i++, e += 2) {
        switch (e[0]) {
        case 2:             out->pltrelsz = e[1]; break;
        case 4:             out->hash     = e[1]; break;
        case 5:             out->strtab   = e[1]; break;
        case 6:             out->symtab   = e[1]; break;
        case 10:            out->strsz    = e[1]; break;
        case 23:            out->jmprel   = e[1]; break;
        case 0x6ffffef5ULL: out->gnu_hash = e[1]; break;
        }
    }
    return out->strtab && out->symtab && out->strsz;
}

static u32 gnu_hash_str(const char *s) {
    u32 h = 5381u;
    for (; *s; s++) h = (h * 33u) + (u8)*s;
    return h;
}

static u64 find_export_in(u32 mod_idx, const char *name) {
    const Module *m = &g_modules[mod_idx];
    DynInfo d;
    if (!read_dynamic(m, &d)) return 0;
    const ElfSym *syms = (const ElfSym *)(m->base + d.symtab);
    const char *strs = (const char *)(m->base + d.strtab);

    if (d.gnu_hash) {
        const u32 *gh = (const u32 *)(m->base + d.gnu_hash);
        const u32 nbuckets = gh[0];
        const u32 symoffset = gh[1];
        const u32 bloom_size = gh[2];
        if (!nbuckets) return 0;
        const u32 *buckets = (const u32 *)(m->base + d.gnu_hash + 16u + (u64)bloom_size * 8u);
        const u32 *chains = buckets + nbuckets;
        const u32 h = gnu_hash_str(name);
        u32 idx = buckets[h % nbuckets];
        if (idx >= symoffset) {
            for (u32 guard = 0; guard < 1024u; guard++, idx++) {
                const u32 ch = chains[idx - symoffset];
                if ((ch & ~1u) == (h & ~1u)) {
                    if (syms[idx].st_shndx != 0 && syms[idx].st_name < d.strsz &&
                        str_eq(strs + syms[idx].st_name, name)) {
                        return m->base + syms[idx].st_value;
                    }
                }
                if (ch & 1u) break;
            }
        }
        return 0;
    }

    if (!d.hash) return 0;
    const u32 nchain = *(const u32 *)(m->base + d.hash + 4);
    for (u32 i = 0; i < nchain; i++) {
        if (syms[i].st_shndx == 0 || syms[i].st_name >= d.strsz) continue;
        if (str_eq(strs + syms[i].st_name, name))
            return m->base + syms[i].st_value;
    }
    return 0;
}

static int find_modules(void) {
    const u64 self = self_base();
    u64 addr = 0;
    g_module_count = 0;
    for (u32 i = 0; i < 65536; i++) {
        MemoryInfo info;
        u32 page = 0;
        if (svc_query_memory(&info, &page, addr)) break;
        if (info.type == 3 && info.perm == 5) {
            if (g_module_count >= MaxModules) break;
            if (info.addr == self) g_self_idx = g_module_count;
            g_modules[g_module_count++] = (Module){info.addr, info.size, info.size};
        } else if (g_module_count && (info.type == 3 || info.type == 4)) {
            g_modules[g_module_count - 1].span =
                info.addr + info.size - g_modules[g_module_count - 1].base;
        }
        const u64 next = info.addr + info.size;
        if (next <= addr) break;
        addr = next;
    }
    for (u32 i = 0; i + 1 < g_module_count; i++)
        g_modules[i].span = g_modules[i + 1].base - g_modules[i].base;

    for (u32 i = 0; i < g_module_count; i++) {
        if (i == g_self_idx) continue;
        u64 fn = find_export_in(i, "nnsocketSocket");
        if (fn) {
            g_sdk_idx = i;
            g_nn_socket = (FnSocket)fn;
            g_nn_sendto = (FnSendTo)find_export_in(i, "nnsocketSendTo");
            g_nn_sock_is_init = (FnSockIsInit)find_export_in(i, "_ZN2nn6socket13IsInitializedEv");
            g_nn_sock_init = (FnSockInit)find_export_in(i, "_ZN2nn6socket10InitializeEPvmmi");
            g_nn_setsockopt = (FnSetSockOpt)find_export_in(i, "nnsocketSetSockOpt");
            g_nn_connect = (FnConnect)find_export_in(i, "nnsocketConnect");
            g_nn_send = (FnSend)find_export_in(i, "nnsocketSend");
            g_nn_recv = (FnRecv)find_export_in(i, "nnsocketRecv");
            g_nn_close = (FnClose)find_export_in(i, "nnsocketClose");
            g_nn_bind = (FnBind)find_export_in(i, "nnsocketBind");
            g_nn_fcntl = (FnFcntl)find_export_in(i, "nnsocketFcntl");
            g_nn_poll = (FnPoll)find_export_in(i, "nnsocketPoll");
            g_nn_getsockopt = (FnGetSockOpt)find_export_in(i, "nnsocketGetSockOpt");
            g_nn_fs_open = (FnFsOpen)find_export_in(i, "_ZN2nn2fs8OpenFileEPNS0_10FileHandleEPKci");
            g_nn_fs_size = (FnFsSize)find_export_in(i, "_ZN2nn2fs11GetFileSizeEPlNS0_10FileHandleE");
            g_nn_fs_read = (FnFsRead)find_export_in(i, "_ZN2nn2fs8ReadFileEPmNS0_10FileHandleElPvm");
            g_nn_fs_close = (FnFsClose)find_export_in(i, "_ZN2nn2fs9CloseFileENS0_10FileHandleE");
            break;
        }
    }
    return g_module_count >= 3 && g_sdk_idx != 0;
}

/* ---- SD config (/kaihen/config/link-notes.ini) -------------------------- */

static int parse_ipv4(const char *s, u32 *out_be) {
    u32 octets[4] = {0, 0, 0, 0};
    u32 idx = 0, val = 0, digits = 0;
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') {
            val = val * 10u + (u32)(*s - '0');
            if (val > 255u) return 0;
            digits++;
        } else if (*s == '.') {
            if (!digits || idx >= 3) return 0;
            octets[idx++] = val;
            val = 0;
            digits = 0;
        } else if (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
            break;
        } else {
            return 0;
        }
    }
    if (!digits || idx != 3) return 0;
    octets[3] = val;
    *out_be = (octets[0] << 24) | (octets[1] << 16) | (octets[2] << 8) | octets[3];
    return 1;
}

static void load_config(void) {
    if (!g_sd_fs) return;
    static char path[0x301];
    static char buf[512];
    kh_memset(path, 0, sizeof(path));
    const char *cfg = "/kaihen/config/link-notes.ini";
    const char *cfg_legacy = "/kaihen/config/zelda-notes.ini";
    for (u32 i = 0; cfg[i] && i + 1 < sizeof(path); i++) path[i] = cfg[i];

    u32 fh = 0;
    const u32 mode = 1; /* Read */
    const KhCmifRequest open = {
        .in = &mode,
        .in_size = sizeof(mode),
        .pointer = path,
        .pointer_size = sizeof(path),
        .out_handle = &fh,
    };
    if (kh_cmif_send(g_sd_fs, 8, &open) || !fh) {
        fh = 0;
        kh_memset(path, 0, sizeof(path));
        for (u32 i = 0; cfg_legacy[i] && i + 1 < sizeof(path); i++) path[i] = cfg_legacy[i];
        kh_cmif_send(g_sd_fs, 8, &open);
    }
    if (fh) {
        kh_memset(buf, 0, sizeof(buf));
        const struct { u32 option, pad; u64 offset, size; } rd = {0, 0, 0, sizeof(buf) - 1};
        u64 got = 0;
        const KhCmifRequest r = {
            .in = &rd,
            .in_size = sizeof(rd),
            .out = &got,
            .out_size = sizeof(got),
            .recv_buffer = {buf, sizeof(buf) - 1, 1},
        };
        if (!kh_cmif_send(fh, 0, &r) && got > 0) {
            const char *p = buf;
            while (*p) {
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
                if (!*p) break;
                if (p[0] == 'h' && p[1] == 'o' && p[2] == 's' && p[3] == 't') {
                    const char *eq = p + 4;
                    while (*eq == ' ' || *eq == '\t' || *eq == '=') eq++;
                    u32 ip = 0;
                    if (parse_ipv4(eq, &ip)) g_host_ip_be = ip;
                } else if (p[0] == 'p' && p[1] == 'o' && p[2] == 'r' && p[3] == 't') {
                    const char *eq = p + 4;
                    while (*eq == ' ' || *eq == '\t' || *eq == '=') eq++;
                    u32 port = 0;
                    while (*eq >= '0' && *eq <= '9') {
                        port = port * 10u + (u32)(*eq - '0');
                        eq++;
                    }
                    if (port > 0 && port < 65536u) g_host_port = (u16)port;
                } else if (p[0] == 'h' && p[1] == 't' && p[2] == 't' && p[3] == 'p' &&
                           p[4] == '_' && p[5] == 'p' && p[6] == 'o' && p[7] == 'r' && p[8] == 't') {
                    const char *eq = p + 9;
                    while (*eq == ' ' || *eq == '\t' || *eq == '=') eq++;
                    u32 port = 0;
                    while (*eq >= '0' && *eq <= '9') {
                        port = port * 10u + (u32)(*eq - '0');
                        eq++;
                    }
                    if (port > 0 && port < 65536u) g_http_port = (u16)port;
                } else if (p[0] == 't' && p[1] == 'o' && p[2] == 'k' && p[3] == 'e' && p[4] == 'n') {
                    const char *eq = p + 5;
                    while (*eq == ' ' || *eq == '\t' || *eq == '=') eq++;
                    u32 ti = 0;
                    while (eq[ti] && eq[ti] != ' ' && eq[ti] != '\t' && eq[ti] != '\r' &&
                           eq[ti] != '\n' && ti + 1u < sizeof(g_token)) {
                        g_token[ti] = eq[ti];
                        ti++;
                    }
                    g_token[ti] = 0;
                } else if (p[0] == 'b' && p[1] == 'r' && p[2] == 'o' && p[3] == 'a' && p[4] == 'd' &&
                           p[5] == 'c' && p[6] == 'a' && p[7] == 's' && p[8] == 't') {
                    const char *eq = p + 9;
                    while (*eq == ' ' || *eq == '\t' || *eq == '=') eq++;
                    g_broadcast_enabled = (*eq == '1') ? 1u : 0u;
                }
                while (*p && *p != '\n') p++;
            }
        }
        svc_close_handle(fh);
    }
}

/* ---- Integer-only IEEE-754 float formatting & UDP telemetry ------------- */

static s64 f32_to_hundredths(u32 bits) {
    const u32 sign = bits >> 31;
    const u32 exp = (bits >> 23) & 0xffu;
    const u32 frac = bits & 0x7fffffu;
    if (exp == 0 || exp == 0xffu) return 0;
    const u64 mant = (u64)(frac | 0x800000u);
    const int shift = (int)exp - 150;
    u64 mag = 0;
    if (shift >= 0) {
        if (shift > 30) mag = 99999900ULL;
        else mag = (mant * 100ULL) << shift;
    } else {
        const int rshift = -shift;
        if (rshift >= 40) mag = 0;
        else mag = ((mant * 100ULL) + (1ULL << (rshift - 1))) >> rshift;
    }
    return sign ? -(s64)mag : (s64)mag;
}

static u32 append_str(char *dst, u32 pos, u32 cap, const char *s) {
    while (*s && pos + 1 < cap) dst[pos++] = *s++;
    return pos;
}

static u32 append_hundredths(char *dst, u32 pos, u32 cap, u32 fbits) {
    s64 v = f32_to_hundredths(fbits);
    if (v < 0) {
        if (pos + 1 < cap) dst[pos++] = '-';
        v = -v;
    }
    u64 whole = (u64)(v / 100);
    u32 frac = (u32)(v % 100);
    char rev[24];
    u32 n = 0;
    do {
        rev[n++] = (char)('0' + (whole % 10ULL));
        whole /= 10ULL;
    } while (whole && n < sizeof(rev));
    while (n && pos + 1 < cap) dst[pos++] = rev[--n];
    if (pos + 3 < cap) {
        dst[pos++] = '.';
        dst[pos++] = (char)('0' + (frac / 10u));
        dst[pos++] = (char)('0' + (frac % 10u));
    }
    return pos;
}

static u32 append_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char rev[12];
    u32 n = 0;
    do {
        rev[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v && n < sizeof(rev));
    while (n && pos + 1 < cap) dst[pos++] = rev[--n];
    return pos;
}

static u32 append_s32(char *dst, u32 pos, u32 cap, s32 v) {
    if (v < 0) {
        if (pos + 1 < cap) dst[pos++] = '-';
        return append_u32(dst, pos, cap, (u32)(-(s64)v));
    }
    return append_u32(dst, pos, cap, (u32)v);
}

static u32 append_sanitized_tsv(char *dst, u32 pos, u32 cap, const char *s) {
    if (!s || !is_readable((u64)(uintptr_t)s, 1u)) return pos;
    for (u32 i = 0; i < 63u && pos + 1u < cap; i++) {
        const char c = s[i];
        if (!c) break;
        dst[pos++] = (c == '\t' || c == '\r' || c == '\n') ? ' ' : c;
    }
    return pos;
}

static const char *parse_s32_step(const char *p, const char *end, s32 *out) {
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    int neg = 0;
    if (p < end && *p == '-') {
        neg = 1;
        p++;
    } else if (p < end && *p == '+') {
        p++;
    }
    u64 val = 0;
    int any = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        val = val * 10ULL + (u64)(*p - '0');
        any = 1;
        p++;
    }
    if (out) {
        if (!any) *out = 0;
        else *out = neg ? -(s32)val : (s32)val;
    }
    return p;
}

static void copy_fixed_str64(u8 *base, u32 ptr_off, u32 cap_off, u32 buf_off, const char *src, u32 src_len) {
    char *dst = (char *)(base + buf_off);
    *(char **)(base + ptr_off) = dst;
    *(s32 *)(base + cap_off) = 64;
    const u32 n = src_len < 63u ? src_len : 63u;
    for (u32 i = 0; i < n; i++) dst[i] = src[i];
    dst[n] = 0;
    dst[63] = 0;
}

static int ensure_sock_init_locked(void) {
    if (g_nn_sock_is_init && !g_nn_sock_is_init()) {
        if (!g_sock_init_tried && g_nn_sock_init) {
            g_sock_init_tried = 1u;
            const Result irc = g_nn_sock_init(g_sock_pool, sizeof(g_sock_pool), 0x20000u, 14);
            log_x("porter: socket::Initialize rc=", irc);
            log_s("\n");
            flush_log();
        }
        if (!g_nn_sock_is_init()) return 0;
    }
    return 1;
}

static void save_config_sd(void) {
    if (!g_sd_fs || !g_token[0]) return;
    char buf[256];
    u32 pos = 0;
    pos = append_str(buf, pos, sizeof(buf), "# SD:/kaihen/config/link-notes.ini\nhost=");
    pos = append_u32(buf, pos, sizeof(buf), (g_host_ip_be >> 24) & 0xffu);
    pos = append_str(buf, pos, sizeof(buf), ".");
    pos = append_u32(buf, pos, sizeof(buf), (g_host_ip_be >> 16) & 0xffu);
    pos = append_str(buf, pos, sizeof(buf), ".");
    pos = append_u32(buf, pos, sizeof(buf), (g_host_ip_be >> 8) & 0xffu);
    pos = append_str(buf, pos, sizeof(buf), ".");
    pos = append_u32(buf, pos, sizeof(buf), g_host_ip_be & 0xffu);
    pos = append_str(buf, pos, sizeof(buf), "\nport=");
    pos = append_u32(buf, pos, sizeof(buf), g_host_port);
    pos = append_str(buf, pos, sizeof(buf), "\nhttp_port=");
    pos = append_u32(buf, pos, sizeof(buf), g_http_port);
    pos = append_str(buf, pos, sizeof(buf), "\ntoken=");
    pos = append_str(buf, pos, sizeof(buf), g_token);
    pos = append_str(buf, pos, sizeof(buf), "\nbroadcast=0\n");

    u32 f = 0;
    if (bridge_sd_open_write_file("/kaihen/config/link-notes.ini", &f)) return;
    kh_sd_set_size(f, pos);
    kh_sd_write_file(f, 0, buf, pos);
    svc_close_handle(f);
}

static int handle_znpair_rx(const char *rx, s64 rlen) {
    if (rlen <= 7 || rx[0] != 'Z' || rx[1] != 'N' || rx[2] != 'P' ||
        rx[3] != 'A' || rx[4] != 'I' || rx[5] != 'R' || rx[6] != '\n') {
        return 0;
    }
    u32 new_ip = 0;
    u16 new_port = g_host_port;
    u16 new_http = g_http_port;
    char new_tok[68];
    kh_memset(new_tok, 0, sizeof(new_tok));

    const char *p = rx + 7;
    while (*p) {
        while (*p == ' ' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        if (p[0] == 'h' && p[1] == 'o' && p[2] == 's' && p[3] == 't' && p[4] == '=') {
            parse_ipv4(p + 5, &new_ip);
        } else if (p[0] == 'p' && p[1] == 'o' && p[2] == 'r' && p[3] == 't' && p[4] == '=') {
            s32 v = 0;
            parse_s32_step(p + 5, rx + rlen, &v);
            if (v > 0 && v < 65536) new_port = (u16)v;
        } else if (p[0] == 'h' && p[1] == 't' && p[2] == 't' && p[3] == 'p' && p[4] == '_' &&
                   p[5] == 'p' && p[6] == 'o' && p[7] == 'r' && p[8] == 't' && p[9] == '=') {
            s32 v = 0;
            parse_s32_step(p + 10, rx + rlen, &v);
            if (v > 0 && v < 65536) new_http = (u16)v;
        } else if (p[0] == 't' && p[1] == 'o' && p[2] == 'k' && p[3] == 'e' && p[4] == 'n' && p[5] == '=') {
            const char *t = p + 6;
            u32 ti = 0;
            while (t[ti] && t[ti] != '\r' && t[ti] != '\n' && ti + 1u < sizeof(new_tok)) {
                new_tok[ti] = t[ti];
                ti++;
            }
            new_tok[ti] = 0;
        }
        while (*p && *p != '\n') p++;
    }

    if (new_ip != 0 && new_tok[0] != 0) {
        g_host_ip_be = new_ip;
        g_host_port = new_port;
        g_http_port = new_http;
        for (u32 i = 0; i < sizeof(g_token); i++) g_token[i] = new_tok[i];
        g_http_fail_streak = 0;
        __atomic_store_n(&g_spool_again, 1u, __ATOMIC_RELEASE);
        save_config_sd();
        log_x("porter: paired host=", g_host_ip_be);
        log_s("\n");
        flush_log();
        return 1;
    }
    return 0;
}

static void poll_pair_discovery_locked(int fd) {
    if (fd < 0 || !g_nn_sendto || !g_nn_recv) return;
    const u64 now = read_cntvct();
    const u64 min_step = g_tick_freq ? (g_tick_freq * 2u) : 38400000ULL;

    /* Ensure dedicated UDP :8767 beacon listener is bound for Phone -> Switch 2 ZNPAIR broadcasts */
    if (g_pair_fd < 0 && g_nn_socket && g_nn_bind) {
        const int pfd = g_nn_socket(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 17 /* IPPROTO_UDP */);
        if (pfd >= 0) {
            if (g_nn_setsockopt) {
                int one = 1;
                g_nn_setsockopt(pfd, 0xffff /* SOL_SOCKET */, 0x04 /* SO_REUSEADDR */, &one, sizeof(one));
                g_nn_setsockopt(pfd, 0xffff /* SOL_SOCKET */, 0x20 /* SO_BROADCAST */, &one, sizeof(one));
            }
            SockAddrIn laddr;
            kh_memset(&laddr, 0, sizeof(laddr));
            laddr.sin_len = sizeof(laddr);
            laddr.sin_family = 2; /* AF_INET */
            const u16 pair_port = 8767u;
            laddr.sin_port = (u16)((pair_port >> 8) | (pair_port << 8));
            laddr.sin_addr = 0u; /* INADDR_ANY */
            if (g_nn_bind(pfd, &laddr, sizeof(laddr)) == 0) {
                g_pair_fd = pfd;
                log_s("porter: pair listener bound :8767\n");
                flush_log();
            } else if (g_nn_close) {
                g_nn_close(pfd);
            }
        }
    }

    /* The :8767 beacon listener; read_inbox_locked reads the other socket. */
    char rx[256];
    if (g_pair_fd >= 0) {
        const s64 rlen = g_nn_recv(g_pair_fd, rx, sizeof(rx) - 1u, 0x80);
        if (rlen > 7) {
            rx[rlen] = 0;
            if (handle_znpair_rx(rx, rlen)) return;
        }
    }

    if (g_last_pair_tick && (now - g_last_pair_tick) < min_step) return;
    g_last_pair_tick = now;

    if (g_nn_setsockopt) {
        int one = 1;
        g_nn_setsockopt(fd, 0xffff /* SOL_SOCKET */, 0x20 /* SO_BROADCAST */, &one, sizeof(one));
    }
    char ping[160];
    u32 pos = 0;
    pos = append_str(ping, pos, sizeof(ping), "{\"type\":\"discover\",\"ver\":1");
    if (g_token[0]) {
        pos = append_str(ping, pos, sizeof(ping), ",\"tok\":\"");
        pos = append_str(ping, pos, sizeof(ping), g_token);
        pos = append_str(ping, pos, sizeof(ping), "\"");
    }
    pos = append_str(ping, pos, sizeof(ping), "}");

    SockAddrIn baddr;
    kh_memset(&baddr, 0, sizeof(baddr));
    baddr.sin_len = sizeof(baddr);
    baddr.sin_family = 2; /* AF_INET */
    baddr.sin_port = (u16)((g_host_port >> 8) | (g_host_port << 8));
    baddr.sin_addr = 0xffffffffu; /* 255.255.255.255 */
    g_nn_sendto(fd, ping, pos, 0, &baddr, sizeof(baddr));
}

/* [choice] */
/* What the player follows, see LnChoicePacket. Changed only while g_udp_lock is held. */
static LnChoicePacket g_choice = {.magic = LN_CHOICE_MAGIC};
static u32 g_choice_for_phone, g_choice_for_overlay; /* 1 = to be sent */
static LnVoicePacket g_voices = {.magic = LN_VOICE_MAGIC};
static u32 g_voices_for_phone, g_voices_for_overlay; /* 1 = to be sent */

/* The line after `key` in a message from the phone, or 0. */
static const char *choice_field(const char *msg, const char *key) {
    for (const char *p = msg; *p; p++) {
        if (p != msg && p[-1] != '\n') continue;
        u32 i = 0;
        while (key[i] && p[i] == key[i]) i++;
        if (!key[i]) return p + i;
    }
    return 0;
}

/* At most 8 digits. Returns how many there were. */
static u32 choice_hex(const char *p, u32 *out) {
    u32 n = 0, v = 0;
    for (; n < 8u; n++) {
        const char c = p[n];
        if (c >= '0' && c <= '9') v = v << 4 | (u32)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v << 4 | (u32)(c - 'a' + 10);
        else break;
    }
    *out = v;
    return n;
}

/* Text from the phone, all numbers in hex: "LNCHOICE", or "LNWANT" when it asks for ours. */
static void choice_from_phone(const char *msg) {
    const char *tok = choice_field(msg, "token=");
    u32 i = 0;
    if (!tok || !g_token[0]) return;
    while (g_token[i] && tok[i] == g_token[i]) i++;
    if (g_token[i] || (tok[i] && tok[i] != '\n')) return;
    if (msg[2] == 'W') {
        g_choice_for_phone = 1;
        return;
    }
    static LnChoicePacket in;
    kh_memset(&in, 0, sizeof(in));
    in.magic = LN_CHOICE_MAGIC;
    static const char *const keys[] = {"rev=", "goal=", "only=", "kinds="};
    u32 *const to[] = {&in.rev, &in.goal, &in.only, &in.kinds};
    for (i = 0; i < 4u; i++) {
        const char *v = choice_field(msg, keys[i]);
        if (!v || !choice_hex(v, to[i])) return;
    }
    const char *s = choice_field(msg, "skips=");
    for (; s && in.count < LN_MAX_SKIPS; s += 16) {
        if (*s == ',') s++;
        if (choice_hex(s, &in.skip[in.count][0]) != 8u || choice_hex(s + 8, &in.skip[in.count][1]) != 8u) break;
        in.count++;
    }
    if (in.rev <= g_choice.rev || !ln_choice_ok(&in, LN_CHOICE_SIZE(in.count))) return;
    kh_memcpy(&g_choice, &in, sizeof(in));
    g_choice_for_overlay = 1;
}

static void voice_from_phone(const char *msg) {
    const char *tok = choice_field(msg, "token=");
    u32 i = 0;
    if (!tok || !g_token[0]) return;
    while (g_token[i] && tok[i] == g_token[i]) i++;
    if (g_token[i] || (tok[i] && tok[i] != '\n')) return;
    if (msg[3] == 'W') {
        g_voices_for_phone = 1;
        return;
    }
    if (msg[3] != 'O') return;
    static LnVoicePacket in;
    kh_memset(&in, 0, sizeof(in));
    in.magic = LN_VOICE_MAGIC;
    const char *v = choice_field(msg, "rev=");
    if (!v || !choice_hex(v, &in.rev)) return;
    const char *h = choice_field(msg, "heard=");
    if (!h) return;
    for (i = 0; i < LN_VOICE_WORDS; i++) {
        if (choice_hex(h + i * 8u, &in.heard[i]) != 8u) return;
    }
    if (in.rev <= g_voices.rev) return;
    kh_memcpy(&g_voices, &in, sizeof(in));
    g_voices_for_overlay = 1;
}

static u32 choice_cookie(void) {
    static u32 cookie;
    while (!cookie) cookie = (u32)(read_cntvct() * 0x9e3779b97f4a7c15ULL >> 32);
    return cookie;
}

/* Answers from the phone and the overlay, without waiting. */
static void read_inbox_locked(int fd) {
    static union { char text[1400]; LnChoicePacket choice; LnVoicePacket voice; } rx;
    for (u32 i = 0; g_nn_recv && i < 4u; i++) {
        const s64 n = g_nn_recv(fd, rx.text, sizeof(rx.text) - 1u, 0x80 /* MSG_DONTWAIT */);
        if (n <= 7) return;
        rx.text[n] = 0;
        if (ln_choice_ok(&rx.choice, n)) {
            if (rx.choice.cookie != choice_cookie() || rx.choice.rev <= g_choice.rev) continue;
            kh_memcpy(&g_choice, &rx.choice, (u32)n);
            g_choice_for_phone = 1;
        } else if (ln_voice_ok(&rx.voice, n)) {
            if (rx.voice.cookie != choice_cookie() || rx.voice.rev <= g_voices.rev) continue;
            kh_memcpy(&g_voices, &rx.voice, sizeof(g_voices));
            g_voices_for_phone = 1;
        } else if (rx.text[0] == 'L' && rx.text[1] == 'N' && (rx.text[2] == 'C' || rx.text[2] == 'W')) {
            choice_from_phone(rx.text);
        } else if (rx.text[0] == 'L' && rx.text[1] == 'N' && rx.text[2] == 'V') {
            voice_from_phone(rx.text);
        } else if (!g_token[0] || g_http_fail_streak >= 2u) {
            handle_znpair_rx(rx.text, n);
        }
    }
}

static u32 append_hex(char *d, u32 p, u32 cap, u32 v) {
    for (int at = 28; at >= 0 && p + 1u < cap; at -= 4) d[p++] = "0123456789abcdef"[v >> at & 15u];
    return p;
}

static u32 voice_json(char *d, u32 cap) {
    u32 p = append_str(d, 0, cap, "{\"type\":\"voices\",\"rev\":");
    p = append_u32(d, p, cap, g_voices.rev);
    p = append_str(d, p, cap, ",\"heard\":\"");
    for (u32 i = 0; i < LN_VOICE_WORDS; i++) p = append_hex(d, p, cap, g_voices.heard[i]);
    p = append_str(d, p, cap, "\",\"tok\":\"");
    p = append_str(d, p, cap, g_token);
    p = append_str(d, p, cap, "\"}");
    d[p] = 0;
    return p;
}

static u32 choice_json(char *d, u32 cap) {
    u32 p = append_str(d, 0, cap, "{\"type\":\"choice\",\"rev\":");
    p = append_u32(d, p, cap, g_choice.rev);
    p = append_str(d, p, cap, ",\"goal\":");
    p = append_u32(d, p, cap, g_choice.goal);
    p = append_str(d, p, cap, ",\"only\":");
    p = append_u32(d, p, cap, g_choice.only);
    p = append_str(d, p, cap, ",\"kinds\":");
    p = append_u32(d, p, cap, g_choice.kinds);
    p = append_str(d, p, cap, ",\"skips\":[");
    for (u32 i = 0; i < g_choice.count; i++) {
        p = append_str(d, p, cap, i ? ",\"" : "\"");
        p = append_hex(d, p, cap, g_choice.skip[i][0]);
        p = append_hex(d, p, cap, g_choice.skip[i][1]);
        p = append_str(d, p, cap, "\"");
    }
    p = append_str(d, p, cap, "],\"tok\":\"");
    p = append_str(d, p, cap, g_token);
    p = append_str(d, p, cap, "\"}");
    d[p] = 0;
    return p;
}
/* [/choice] */

static void send_udp_packet(const char *msg, u32 len) {
    if (!g_nn_socket || !g_nn_sendto) return;

    spin_lock(&g_udp_lock);
    if (!ensure_sock_init_locked()) {
        spin_unlock(&g_udp_lock);
        return;
    }
    if (g_sock_fd < 0) {
        g_sock_fd = g_nn_socket(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 17 /* IPPROTO_UDP */);
        if (g_sock_fd >= 0 && g_nn_setsockopt && g_broadcast_enabled) {
            int one = 1;
            g_nn_setsockopt(g_sock_fd, 0xffff /* SOL_SOCKET */, 0x20 /* SO_BROADCAST */, &one, sizeof(one));
        }
        log_x("porter: udp fd=", (u64)(s64)g_sock_fd);
        log_s("\n");
        flush_log();
    }
    const int fd = g_sock_fd;
    if (fd >= 0) {
        read_inbox_locked(fd);
        if (!g_token[0] || g_http_fail_streak >= 2u) {
            poll_pair_discovery_locked(fd);
        }
        if (g_token[0]) {
            SockAddrIn addr;
            kh_memset(&addr, 0, sizeof(addr));
            addr.sin_len = sizeof(addr);
            addr.sin_family = 2; /* AF_INET */
            addr.sin_port = (u16)((g_host_port >> 8) | (g_host_port << 8));
            addr.sin_addr = __builtin_bswap32(g_host_ip_be);
            g_nn_sendto(fd, msg, len, 0, &addr, sizeof(addr));
            if (g_broadcast_enabled) {
                const u32 bcast_be = (g_host_ip_be & 0xffffff00u) | 0xffu;
                if (g_host_ip_be != bcast_be) {
                    addr.sin_addr = __builtin_bswap32(bcast_be);
                    g_nn_sendto(fd, msg, len, 0, &addr, sizeof(addr));
                }
            }
            g_send_count++;
        }
    }
    spin_unlock(&g_udp_lock);
}

/* [net] */
/* connect() with a time limit. On its own it can wait more than a minute for a phone that is
 * not there, and the game waits with it. Returns 0 when connected. */
static int connect_in_time(int fd, const SockAddrIn *addr) {
    enum { SetFl = 4, NonBlock = 0x800, PollOut = 4, SolSocket = 0xffff, SoError = 0x1007, SoSndTimeo = 0x1005,
           SoRcvTimeo = 0x1006, ConnectMs = 1500 };
    if (g_nn_setsockopt) {
        const s64 snd[2] = {3, 0}, rcv[2] = {5, 0}; /* seconds, microseconds */
        g_nn_setsockopt(fd, SolSocket, SoSndTimeo, snd, sizeof(snd));
        g_nn_setsockopt(fd, SolSocket, SoRcvTimeo, rcv, sizeof(rcv));
    }
    if (!g_nn_fcntl || !g_nn_poll || !g_nn_getsockopt || g_nn_fcntl(fd, SetFl, NonBlock) < 0)
        return g_nn_connect(fd, addr, sizeof(*addr));
    if (g_nn_connect(fd, addr, sizeof(*addr)) != 0) {
        PollFd p = {fd, PollOut, 0};
        int err = -1;
        u32 len = sizeof(err);
        if (g_nn_poll(&p, 1, ConnectMs) != 1 || g_nn_getsockopt(fd, SolSocket, SoError, &err, &len) != 0 || err) return -1;
    }
    return g_nn_fcntl(fd, SetFl, 0) < 0 ? -1 : 0;
}

static int tcp_connect_host(u16 port) {
    if (!g_nn_socket || !g_nn_connect || !g_nn_send || !g_nn_close) return -1;
    spin_lock(&g_udp_lock);
    const int ready = ensure_sock_init_locked();
    spin_unlock(&g_udp_lock);
    if (!ready) return -1;

    const int fd = g_nn_socket(2 /* AF_INET */, 1 /* SOCK_STREAM */, 6 /* IPPROTO_TCP */);
    if (fd < 0) return -1;

    SockAddrIn addr;
    kh_memset(&addr, 0, sizeof(addr));
    addr.sin_len = sizeof(addr);
    addr.sin_family = 2;
    addr.sin_port = (u16)((port >> 8) | (port << 8));
    addr.sin_addr = __builtin_bswap32(g_host_ip_be);
    if (connect_in_time(fd, &addr) != 0) {
        g_nn_close(fd);
        g_http_fail_streak++;
        if (g_http_fail_streak == 1u) {
            log_s("porter: phone not reachable\n");
            flush_log();
        }
        return -1;
    }
    g_http_fail_streak = 0;
    return fd;
}

static int tcp_send_all(int fd, const void *buf, u32 len) {
    const u8 *p = (const u8 *)buf;
    u32 sent = 0;
    while (sent < len) {
        const s64 r = g_nn_send(fd, p + sent, len - sent, 0);
        if (r <= 0) return 0;
        sent += (u32)r;
    }
    return 1;
}

static int http_request_simple(const char *method, const char *path,
                               const char *body, u32 body_len,
                               char *resp_body, u32 resp_cap) {
    if (!g_token[0] || !g_nn_recv) return -1;

    spin_lock(&g_http_lock);
    const int sock = tcp_connect_host(g_http_port);
    if (sock < 0) {
        spin_unlock(&g_http_lock);
        return -1;
    }

    char hdr[384];
    u32 hp = 0;
    hp = append_str(hdr, hp, sizeof(hdr), method);
    hp = append_str(hdr, hp, sizeof(hdr), " ");
    hp = append_str(hdr, hp, sizeof(hdr), path);
    hp = append_str(hdr, hp, sizeof(hdr), " HTTP/1.1\r\nHost: local\r\nX-Bridge-Token: ");
    hp = append_str(hdr, hp, sizeof(hdr), g_token);
    if (body != 0 || body_len > 0u) {
        hp = append_str(hdr, hp, sizeof(hdr), "\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: ");
        hp = append_u32(hdr, hp, sizeof(hdr), body_len);
    }
    hp = append_str(hdr, hp, sizeof(hdr), "\r\nConnection: close\r\n\r\n");

    int ok = tcp_send_all(sock, hdr, hp);
    if (ok && body != 0 && body_len > 0u) {
        ok = tcp_send_all(sock, body, body_len);
    }

    u32 total = 0;
    while (ok && total + 1u < sizeof(g_http_buf)) {
        const s64 r = g_nn_recv(sock, g_http_buf + total, sizeof(g_http_buf) - 1u - total, 0);
        if (r <= 0) break;
        total += (u32)r;
    }
    g_nn_close(sock);

    int ret = -1;
    if (ok && total >= 12u && g_http_buf[9] == '2' && g_http_buf[10] == '0' && g_http_buf[11] == '0') {
        g_http_buf[total] = 0;
        u32 body_off = 0;
        for (u32 i = 0; i + 3u < total; i++) {
            if (g_http_buf[i] == '\r' && g_http_buf[i + 1u] == '\n' &&
                g_http_buf[i + 2u] == '\r' && g_http_buf[i + 3u] == '\n') {
                body_off = i + 4u;
                break;
            }
        }
        if (body_off > 0u) {
            const u32 blen = total - body_off;
            if (resp_body && resp_cap > 0u) {
                const u32 copy_len = blen < (resp_cap - 1u) ? blen : (resp_cap - 1u);
                for (u32 i = 0; i < copy_len; i++) resp_body[i] = g_http_buf[body_off + i];
                resp_body[copy_len] = 0;
                ret = (int)copy_len;
            } else {
                ret = 0;
            }
        }
    }
    spin_unlock(&g_http_lock);
    return ret;
}

/* [/net] */

static int http_get_binary(const char *path, u8 *out_buf, u32 out_cap) {
    if (!g_token[0] || !g_nn_recv || !out_buf || !out_cap) return -1;

    spin_lock(&g_http_lock);
    const int sock = tcp_connect_host(g_http_port);
    if (sock < 0) {
        spin_unlock(&g_http_lock);
        return -1;
    }

    char hdr[384];
    u32 hp = 0;
    hp = append_str(hdr, hp, sizeof(hdr), "GET ");
    hp = append_str(hdr, hp, sizeof(hdr), path);
    hp = append_str(hdr, hp, sizeof(hdr), " HTTP/1.1\r\nHost: local\r\nX-Bridge-Token: ");
    hp = append_str(hdr, hp, sizeof(hdr), g_token);
    hp = append_str(hdr, hp, sizeof(hdr), "\r\nConnection: close\r\n\r\n");

    int ok = tcp_send_all(sock, hdr, hp);
    u8 hbuf[1024];
    u32 hlen = 0;
    u32 body_off = 0;
    while (ok && !body_off && hlen < sizeof(hbuf)) {
        const s64 r = g_nn_recv(sock, hbuf + hlen, sizeof(hbuf) - hlen, 0);
        if (r <= 0) break;
        hlen += (u32)r;
        for (u32 i = 0; i + 3u < hlen; i++) {
            if (hbuf[i] == '\r' && hbuf[i + 1u] == '\n' &&
                hbuf[i + 2u] == '\r' && hbuf[i + 3u] == '\n') {
                body_off = i + 4u;
                break;
            }
        }
    }

    int ret = -1;
    if (ok && body_off >= 12u && hbuf[9] == '2' && hbuf[10] == '0' && hbuf[11] == '0') {
        u32 total_body = 0;
        const u32 rem = hlen - body_off;
        const u32 first_copy = rem < out_cap ? rem : out_cap;
        for (u32 i = 0; i < first_copy; i++) out_buf[i] = hbuf[body_off + i];
        total_body = first_copy;
        while (total_body < out_cap) {
            const s64 r = g_nn_recv(sock, out_buf + total_body, out_cap - total_body, 0);
            if (r <= 0) break;
            total_body += (u32)r;
        }
        ret = (int)total_body;
    }

    g_nn_close(sock);
    spin_unlock(&g_http_lock);
    return ret;
}

/* [save-scan] */
static void save_file_path(char *path, u32 cap, int root, int file) {
    u32 pp = 0;
    pp = append_str(path, pp, cap, g_save_mount);
    pp = append_str(path, pp, cap, g_save_roots[root]);
    if (pp + 1u < cap) path[pp++] = (char)('0' + file);
    pp = append_str(path, pp, cap, "/progress.sav");
    path[pp] = 0;
}

/* Playtime from the (hash, value) table, or 0. Mods can grow the table well past 256 KiB, so the
 * place where it was found last time (*at) is tried first. */
static u32 read_save_playtime(FsFileHandle fh, s64 fsz, u32 *at) {
    u32 hv[2];
    u64 n = 0;
    if (*at && (s64)*at + 8 <= fsz && g_nn_fs_read(&n, fh, *at, hv, 8) == 0 && n == 8 && hv[0] == 0xE573F564u) return hv[1];
    for (s64 off = 0; off < fsz; off += sizeof(g_io_buf)) {
        const u64 chunk = (u64)((fsz - off) < (s64)sizeof(g_io_buf) ? (fsz - off) : (s64)sizeof(g_io_buf));
        u64 got = 0;
        if (g_nn_fs_read(&got, fh, off, g_io_buf, chunk) != 0 || got < 8) return 0;
        const u32 words = (u32)(got / 4u);
        const u32 *u = (const u32 *)g_io_buf;
        for (u32 i = (off == 0) ? (0x28u / 4u) : 0u; i + 1u < words; i += 2u) {
            if (u[i] == 0xE573F564u) {
                *at = (u32)off + i * 4u;
                return u[i + 1u];
            }
            if (u[i] == 0xA3DB7114u) return 0; /* end of table */
        }
    }
    return 0;
}

/* Find the file TOTK wrote last: the one whose playtime changed since the previous scan.
 * On the first scan nothing is known yet, so the longest playtime wins. */
static void scan_save_files(void) {
    static u32 at[2]; /* per Save Slot: mods differ between them */
    int root_hit = -1, file_hit = -1;
    u32 best = 0;
    for (int root = 0; root < 2; root++) {
        for (int file = 0; file <= 5; file++) {
            char path[48];
            save_file_path(path, sizeof(path), root, file);
            FsFileHandle fh = 0;
            if (g_nn_fs_open(&fh, path, 1 /* OpenMode_Read */) != 0) continue;
            s64 fsz = 0;
            u32 pt = 0;
            if (g_nn_fs_size(&fsz, fh) == 0 && fsz > 0x1000 && fsz < 16 * 1024 * 1024) {
                pt = read_save_playtime(fh, fsz, &at[root]);
            }
            g_nn_fs_close(fh);
            if (!pt || pt == g_seen_playtime[root][file]) continue;
            g_seen_playtime[root][file] = pt;
            if (pt > best) {
                best = pt;
                root_hit = root;
                file_hit = file;
            }
        }
    }
    if (root_hit >= 0) {
        g_active_root = root_hit;
        g_active_file = file_hit;
        g_sync_pending = 1;
        g_state_pending = 1;
    }
}

/* Place of a flag in a sorted list, or -1. */
static int find_flag(const u32 *flags, u32 n, u32 flag) {
    u32 lo = 0, hi = n;
    while (lo < hi) {
        const u32 mid = lo + (hi - lo) / 2u;
        if (flags[mid] < flag) lo = mid + 1u;
        else hi = mid;
    }
    return lo < n && flags[lo] == flag ? (int)lo : -1;
}

#define LN_KOROK_CLEAR 1654019904u /* "Clear": the korok reached its friend */
static void set_korok(u32 *found, u32 i) { found[i / 32u] |= 1u << (i % 32u); }

/* Copy what the overlay needs from the active save: mod flags, quests, koroks, saved position, opened GUIDs.
 * Uses g_io_buf, so g_sync_busy must be held. */
static int build_overlay_state(FsFileHandle fh, s64 fsz, u32 out) {
    _Static_assert(ARRAY_LEN(k_quest_flags) <= LN_MAX_QUESTS, "too many quests");
    _Static_assert(ARRAY_LEN(k_quest_flags) + ARRAY_LEN(k_quest_switches) <= LN_MAX_WATCH, "too many quest flags");
    kh_memset(&g_state, 0, sizeof(g_state));
    _Static_assert(ARRAY_LEN(k_korok_hidden) + ARRAY_LEN(k_korok_friends) <= LN_MAX_KOROKS, "too many koroks");
    kh_memset(g_quest_values, 0, sizeof(g_quest_values));
    kh_memset(g_korok_found, 0, sizeof(g_korok_found));
    g_state.korok_table_id = LN_KOROK_TABLE_ID;
    g_state.korok_count = ARRAY_LEN(k_korok_hidden) + ARRAY_LEN(k_korok_friends);
    g_state.quest_table_id = LN_QUEST_TABLE_ID;
    g_state.quest_count = ARRAY_LEN(k_quest_flags) + ARRAY_LEN(k_quest_switches);
    g_state.version = LN_STATE_VERSION;
    g_state.slot = (u32)g_active_root;
    g_state.file = (u32)g_active_file;
    g_state.playtime = g_seen_playtime[g_active_root][g_active_file];

    u32 pos_off = 0, guid_off = 0;
    for (s64 off = 0; off < fsz && !guid_off; off += sizeof(g_io_buf)) {
        const u64 want = (u64)((fsz - off) < (s64)sizeof(g_io_buf) ? (fsz - off) : (s64)sizeof(g_io_buf));
        u64 got = 0;
        if (g_nn_fs_read(&got, fh, off, g_io_buf, want) != 0 || got != want) return 0;
        const u32 *u = (const u32 *)g_io_buf;
        const u32 words = (u32)(got / 4u);
        for (u32 i = (off == 0) ? (0x28u / 4u) : 0u; i + 1u < words; i += 2u) {
            if (u[i] == 0xA3DB7114u) { /* end of table, value = GUID array offset */
                guid_off = u[i + 1u];
                break;
            }
            if (u[i] == 0xC884818Du) pos_off = u[i + 1u]; /* PlayerStatus.SavePos */
            int q = find_flag(k_quest_flags, ARRAY_LEN(k_quest_flags), u[i]);
            if (q < 0 && (q = find_flag(k_quest_switches, ARRAY_LEN(k_quest_switches), u[i])) >= 0) q += (int)ARRAY_LEN(k_quest_flags);
            if (q >= 0) g_quest_values[q] = u[i + 1u];
            if ((q = find_flag(k_korok_hidden, ARRAY_LEN(k_korok_hidden), u[i])) >= 0) {
                if (u[i + 1u]) set_korok(g_korok_found, (u32)q);
            } else if ((q = find_flag(k_korok_friends, ARRAY_LEN(k_korok_friends), u[i])) >= 0) {
                if (u[i + 1u] == LN_KOROK_CLEAR) set_korok(g_korok_found, ARRAY_LEN(k_korok_hidden) + (u32)q);
            }
            for (u32 f = 0; f < ARRAY_LEN(k_need_flags); f++) {
                if (u[i] == k_need_flags[f]) g_state.progress[f] = (LnProgress){u[i], u[i + 1u]};
            }
            for (u32 f = 0; f < ARRAY_LEN(k_mod_flags); f++) {
                if (u[i] == k_mod_flags[f] && g_state.flag_count < LN_MAX_FLAGS) {
                    g_state.flags[g_state.flag_count++] = u[i];
                    break;
                }
            }
        }
    }
    if (!guid_off || (s64)guid_off >= fsz) return 0;

    if (pos_off && (s64)pos_off + 12 <= fsz) {
        u64 got = 0;
        if (g_nn_fs_read(&got, fh, pos_off, g_io_buf, 12) == 0 && got == 12) {
            kh_memcpy(g_state.pos, g_io_buf, 12);
            g_state.has_pos = 1;
        }
    }

    u32 sum = LN_FNV_START;
    for (s64 off = guid_off; off + 8 <= fsz;) {
        const u64 want = (u64)((fsz - off) < (s64)sizeof(g_io_buf) ? ((fsz - off) & ~7LL) : (s64)sizeof(g_io_buf));
        u64 got = 0;
        if (g_nn_fs_read(&got, fh, off, g_io_buf, want) != 0 || got != want) return 0;
        const u64 *g = (const u64 *)g_io_buf;
        u32 n = 0;
        while (n < want / 8u && g[n]) n++;
        if (g_state.guid_count + n > LN_MAX_GUIDS) return 0;
        if (n && kh_sd_write_file(out, sizeof(g_state) + g_state.guid_count * 8ull, g_io_buf, n * 8ull)) return 0;
        sum = ln_fnv(sum, g_io_buf, n * 8u);
        g_state.guid_count += n;
        if (n < want / 8u) break;
        off += (s64)want;
    }

    const u32 bytes = g_state.quest_count * 4u;
    if (kh_sd_write_file(out, sizeof(g_state) + g_state.guid_count * 8ull, g_quest_values, bytes)) return 0;
    sum = ln_fnv(sum, g_quest_values, bytes);
    const u32 korok_bytes = (g_state.korok_count + 31u) / 32u * 4u;
    if (kh_sd_write_file(out, sizeof(g_state) + g_state.guid_count * 8ull + bytes, g_korok_found, korok_bytes)) return 0;
    sum = ln_fnv(sum, g_korok_found, korok_bytes);

    g_state.magic = LN_STATE_MAGIC;
    g_state.checksum = ln_fnv(sum, &g_state, sizeof(g_state));
    return kh_sd_write_file(out, 0, &g_state, sizeof(g_state)) == 0;
}
/* [/save-scan] */

static Result bridge_sd_open_read_file(const char *name, u32 *out_file) {
    char path[0x301];
    kh_memset(path, 0, sizeof(path));
    append_str(path, 0, sizeof(path), name);
    *out_file = 0;
    const u32 mode = 1; /* Read */
    const KhCmifRequest open = {
        .in = &mode,
        .in_size = sizeof(mode),
        .pointer = path,
        .pointer_size = sizeof(path),
        .out_handle = out_file,
    };
    const Result rc = kh_cmif_send(g_sd_fs, 8, &open);
    return rc ? rc : (*out_file ? 0 : 0xdead0011u);
}

static int bridge_sd_read_file(u32 fh, u64 offset, void *data, u32 size) {
    const struct { u32 option, pad; u64 offset, size; } rd = {0, 0, offset, size};
    u64 got = 0;
    const KhCmifRequest r = {
        .in = &rd,
        .in_size = sizeof(rd),
        .out = &got,
        .out_size = sizeof(got),
        .recv_buffer = {data, size, 1},
    };
    return !kh_cmif_send(fh, 0, &r) && got == size;
}

/* After a launch the scan can only guess which file is in play. If the state file already
 * describes a save that has not changed since, it knows better than the guess: keep it. */
static int overlay_state_is_current(void) {
    u32 fh = 0;
    if (bridge_sd_open_read_file(LN_STATE_PATH, &fh)) return 0;
    const int ok = bridge_sd_read_file(fh, 0, &g_state, sizeof(g_state));
    svc_close_handle(fh);
    return ok && g_state.magic == LN_STATE_MAGIC && g_state.version == LN_STATE_VERSION
        && g_state.quest_table_id == LN_QUEST_TABLE_ID
        && g_state.korok_table_id == LN_KOROK_TABLE_ID
        && g_state.slot < 2u && g_state.file < 6u && g_state.playtime
        && g_seen_playtime[g_state.slot][g_state.file] == g_state.playtime;
}

static void write_overlay_state(void) {
    if (!g_sd_fs || !g_state_pending || g_active_root < 0) return;
    if (!g_state_checked) {
        g_state_checked = 1;
        if (overlay_state_is_current()) {
            g_state_pending = 0;
            return;
        }
    }
    char path[48];
    save_file_path(path, sizeof(path), g_active_root, g_active_file);
    FsFileHandle fh = 0;
    if (g_nn_fs_open(&fh, path, 1) != 0) return;
    s64 fsz = 0;
    u32 out = 0;
    if (g_nn_fs_size(&fsz, fh) == 0 && !bridge_sd_open_write_file(LN_STATE_PATH, &out)) {
        const int ok = build_overlay_state(fh, fsz, out);
        svc_close_handle(out);
        if (ok) g_state_pending = 0;
        log_x("porter: overlay state ok=", (u64)ok);
        log_x(" guids=", g_state.guid_count);
        log_x(" flags=", g_state.flag_count);
        log_s("\n");
        flush_log();
    }
    g_nn_fs_close(fh);
}

/* ---- Save sync ----------------------------------------------------------
 * The game's save files are only read on the thread that has just finished writing them, so that
 * neither side gets in the way of the other. That thread makes a copy on the SD card; a thread of
 * our own sends the copy, and tries again until the phone has confirmed it. */
/* [spool] */
static const char *const k_spool_paths[2] = {"/kaihen/config/link-notes-save0.bin", "/kaihen/config/link-notes-save1.bin"};
static struct { u32 size, playtime; u8 root, file; } g_spool[2];
static int g_spool_ready = -1;   /* copy the phone does not have yet */
static int g_spool_reading = -1; /* copy being sent: must not be overwritten */
static int g_spool_sent = -1;
static volatile u32 g_spool_lock;
static u8 g_spool_buf[16384] __attribute__((aligned(16)));

/* Copy the active save to the SD card. Needs g_sync_busy, for g_io_buf. The game waits for this, so
 * the card is only asked once, at the end, to finish storing everything.
 * Without a phone there is nobody to copy for: g_sync_pending stays set, and the first save after
 * pairing is copied. */
static int spool_store(void) {
    if (!g_token[0]) return 0;
    const u64 start = read_cntvct();
    char path[48];
    save_file_path(path, sizeof(path), g_active_root, g_active_file);
    FsFileHandle fh = 0;
    if (g_nn_fs_open(&fh, path, 1) != 0) return 0;

    spin_lock(&g_spool_lock);
    const int idx = g_spool_reading == 0 ? 1 : 0;
    if (g_spool_ready == idx) g_spool_ready = -1;
    if (g_spool_sent == idx) g_spool_sent = -1;
    spin_unlock(&g_spool_lock);

    s64 size = 0;
    u32 out = 0;
    int ok = g_nn_fs_size(&size, fh) == 0 && size > 0x1000 && size < 16 * 1024 * 1024
             && !bridge_sd_open_write_file(k_spool_paths[idx], &out) && !kh_sd_set_size(out, (u64)size);
    for (s64 off = 0; ok && off < size; off += sizeof(g_io_buf)) {
        const u64 want = (u64)((size - off) < (s64)sizeof(g_io_buf) ? (size - off) : (s64)sizeof(g_io_buf));
        u64 got = 0;
        ok = g_nn_fs_read(&got, fh, off, g_io_buf, want) == 0 && got == want
             && !kh_sd_write_part(out, (u64)off, g_io_buf, want);
    }
    ok = ok && !kh_sd_flush_file(out);
    if (out) svc_close_handle(out);
    g_nn_fs_close(fh);
    if (!ok) return 0;
    log_x("porter: save copied ms=", (read_cntvct() - start) * 1000u / (g_tick_freq ? g_tick_freq : 19200000ULL));
    log_s("\n"); /* written to the card with the next line, about sending it */

    g_spool[idx].size = (u32)size;
    g_spool[idx].playtime = g_seen_playtime[g_active_root][g_active_file];
    g_spool[idx].root = (u8)g_active_root;
    g_spool[idx].file = (u8)g_active_file;
    spin_lock(&g_spool_lock);
    g_spool_ready = idx;
    spin_unlock(&g_spool_lock);
    return 1;
}

static int spool_send(int idx) {
    u32 fh = 0;
    if (bridge_sd_open_read_file(k_spool_paths[idx], &fh)) return 0;
    const int sock = tcp_connect_host(g_http_port);
    int ok = sock >= 0;
    if (ok) {
        char hdr[384];
        char fname[40] = "live_slot_00_save1_progress.sav";
        fname[11] = (char)('0' + g_spool[idx].file);
        fname[17] = (char)('1' + g_spool[idx].root);
        u32 hp = 0;
        hp = append_str(hdr, hp, sizeof(hdr), "POST /api/upload HTTP/1.1\r\nHost: local\r\nX-Bridge-Token: ");
        hp = append_str(hdr, hp, sizeof(hdr), g_token);
        hp = append_str(hdr, hp, sizeof(hdr), "\r\nContent-Type: application/octet-stream\r\nX-Filename: ");
        hp = append_str(hdr, hp, sizeof(hdr), fname);
        hp = append_str(hdr, hp, sizeof(hdr), "\r\nContent-Length: ");
        hp = append_u32(hdr, hp, sizeof(hdr), g_spool[idx].size);
        hp = append_str(hdr, hp, sizeof(hdr), "\r\nConnection: close\r\n\r\n");
        ok = tcp_send_all(sock, hdr, hp);
    }
    for (u32 off = 0; ok && off < g_spool[idx].size; off += sizeof(g_spool_buf)) {
        const u32 left = g_spool[idx].size - off;
        const u32 want = left < sizeof(g_spool_buf) ? left : (u32)sizeof(g_spool_buf);
        ok = bridge_sd_read_file(fh, off, g_spool_buf, want) && tcp_send_all(sock, g_spool_buf, want);
    }
    if (ok) {
        char rbuf[64];
        const s64 rlen = g_nn_recv ? g_nn_recv(sock, rbuf, sizeof(rbuf) - 1, 0) : 0;
        ok = rlen >= 12 && rbuf[9] == '2' && rbuf[10] == '0' && rbuf[11] == '0';
    }
    if (sock >= 0) g_nn_close(sock);
    svc_close_handle(fh);
    return ok;
}

/* Send the newest copy if the phone does not have it yet. After a failure: again in 2, 4, 8, 16 and
 * then every 30 seconds. Waits for the first position packet, because the game must be the one to
 * start the network. */
static void spool_step(void) {
    static u32 fails;
    static u64 last_fail;
    if (!g_token[0] || g_sock_fd < 0) return;
    const u32 secs = fails > 4u ? 30u : (1u << fails);
    if (fails && (read_cntvct() - last_fail) < (g_tick_freq ? g_tick_freq : 19200000ULL) * secs) return;

    spin_lock(&g_spool_lock);
    if (__atomic_exchange_n(&g_spool_again, 0u, __ATOMIC_ACQ_REL) && g_spool_ready < 0) g_spool_ready = g_spool_sent;
    const int idx = g_spool_ready;
    g_spool_reading = idx;
    spin_unlock(&g_spool_lock);
    if (idx < 0) return;

    const int ok = spool_send(idx);
    spin_lock(&g_spool_lock);
    g_spool_reading = -1;
    if (ok) {
        g_spool_sent = idx;
        if (g_spool_ready == idx) g_spool_ready = -1; /* otherwise a newer save is already waiting */
    }
    spin_unlock(&g_spool_lock);

    if (ok || !fails) {
        log_x(ok ? "porter: live save synced save slot=" : "porter: save not sent, trying again: save slot=",
              (u64)g_spool[idx].root + 1u);
        log_x(" file=", (u64)g_spool[idx].file);
        log_x(" pt=", g_spool[idx].playtime);
        log_x(" failed=", fails);
        log_s("\n");
        flush_log();
    }
    fails = ok ? 0 : fails + 1u;
    last_fail = read_cntvct();
}
/* [/spool] */

static void spool_thread(void *arg) {
    (void)arg;
    for (;;) {
        svc_sleep_thread(1000000000); /* 1 s */
        spool_step();
    }
}

static int start_spool_thread(void) {
    static u8 thread[0x1000] __attribute__((aligned(0x40))); /* nn::os::ThreadType, with room to spare */
    static u8 stack[0x8000] __attribute__((aligned(0x1000)));
    static int state;
    if (!state) {
        state = -1;
        /* 24: behind the game's own threads, whose default is 16 */
        if (g_nn_create_thread && g_nn_start_thread
            && !g_nn_create_thread(thread, spool_thread, 0, stack, sizeof(stack), 24)) {
            g_nn_start_thread(thread);
            state = 1;
        }
        log_x("porter: sync thread=", (u64)(state == 1));
        log_s("\n");
        flush_log();
    }
    return state == 1;
}

/* The save files are complete and this thread may read them. */
static void on_save_written(void) {
    if (!g_save_mount[0] || !g_nn_fs_open || !g_nn_fs_size || !g_nn_fs_read || !g_nn_fs_close) return;
    spin_lock(&g_sync_busy);
    if (__atomic_load_n(&g_save_mounted, __ATOMIC_ACQUIRE)) {
        scan_save_files();
        write_overlay_state();
        if (g_sync_pending && g_active_root >= 0 && spool_store()) g_sync_pending = 0;
    }
    spin_unlock(&g_sync_busy);
}

/* The game reported its save data. This says nothing about when the file is written, so it only
 * counts for a version of the game where the end of a save cannot be seen. */
static void on_save_report(void) {
    const u64 now = read_cntvct();
    const u64 min_step = g_tick_freq ? (g_tick_freq * 2u) : 38400000ULL;
    if (!g_commit_hooked && (!g_last_sync_scan_tick || (now - g_last_sync_scan_tick) >= min_step)) {
        g_last_sync_scan_tick = now;
        on_save_written();
    }
    if (!start_spool_thread()) spool_step();
}

/* ---- Hook implementations ----------------------------------------------- */

static Result hook_ensure_nsa(const void *user_handle) {
    (void)user_handle;
    static volatile u32 logged;
    if (!__atomic_exchange_n(&logged, 1u, __ATOMIC_ACQ_REL)) {
        log_s("porter: EnsureNetworkServiceAccountAvailable bypassed\n");
        flush_log();
    }
    return 0; /* ResultSuccess */
}

static int hook_ret_one(void *self) {
    (void)self;
    return 1;
}

static void hook_init_msg(void *self) {
    (void)self;
    log_once(0u, "porter: initMessaging\n");
}

static void hook_fin_msg(void *self) {
    (void)self;
    log_once(1u, "porter: finMessaging\n");
}

static void hook_upd_amiibo(void *self) {
    (void)self;
    log_once(3u, "porter: updateAmiiboCfg\n");
}

static void hook_upd_voice(void *self) {
    (void)self;
    log_once(4u, "porter: updateVoiceCfg\n");
}

static int hook_is_amiibo(void *self, int id) {
    (void)self; (void)id;
    log_once(5u, "porter: isVirtualAmiiboTarget\n");
    return 0;
}

static int hook_get_voice_info(void *self, void *out, int id) {
    (void)self; (void)out; (void)id;
    log_once(6u, "porter: GetVoiceMemoryInfo\n");
    return 0;
}

static void hook_for_each_voice(void *self, void *del) {
    (void)self; (void)del;
    log_once(7u, "porter: ForEachVoiceMemory\n");
}

static void hook_get_npln_id(void *self, void *out) {
    (void)self; (void)out;
    log_once(8u, "porter: getNplnUserIdForDebug\n");
}

static void hook_invoke_recv(void *self) {
    (void)self;
    log_once(9u, "porter: invokeReceivedMessages_\n");
}

static void hook_env_initialize(void *self, void *heap, const void *user, int a, void *s, const void *creds, const char *c) {
    (void)user; (void)a; (void)s; (void)creds; (void)c;
    if (self) {
        *(volatile u32 *)((u8 *)self + 0x90) |= 1u; /* mIsConnected */
        *(volatile u32 *)((u8 *)self + 0xb8) = 0u;  /* mLastError */
    }
    if (g_msg_create_instance && heap) {
        void *msg = g_msg_create_instance(heap);
        log_x("porter: Messaging::createInstance=", (u64)(uintptr_t)msg);
        log_s("\n");
    }
    log_s("porter: Env::initialize bypassed\n");
    flush_log();
}

static void hook_env_connect(void *self) {
    if (self) {
        *(volatile u32 *)((u8 *)self + 0x90) |= 1u; /* mIsConnected */
        *(volatile u32 *)((u8 *)self + 0xb8) = 0u;  /* mLastError */
    }
    log_s("porter: Env::connect bypassed\n");
    flush_log();
}

static u32 hook_env_is_auth(const void *self) {
    (void)self;
    return 0x0101u; /* authenticated=1, initialized=1 */
}

static void hook_env_get_creds(const void *self, u8 *out_creds) {
    (void)self;
    (void)out_creds;
    log_once(2u, "porter: getCredentials\n");
}

/* Same update for the overlay on this console. Skipped until send_udp_packet has opened the socket. */
static void send_to_overlay(const void *pkt, u32 size) {
    SockAddrIn addr;
    kh_memset(&addr, 0, sizeof(addr));
    addr.sin_len = sizeof(addr);
    addr.sin_family = 2; /* AF_INET */
    addr.sin_port = (u16)((LN_POS_PORT >> 8) | ((LN_POS_PORT & 0xffu) << 8));
    addr.sin_addr = __builtin_bswap32(0x7f000001u); /* 127.0.0.1 */
    spin_lock(&g_udp_lock);
    if (g_sock_fd >= 0 && g_nn_sendto) g_nn_sendto(g_sock_fd, pkt, size, 0x80 /* MSG_DONTWAIT */, &addr, sizeof(addr));
    spin_unlock(&g_udp_lock);
}

/* Both are sent when something moved, and every third time for an overlay that was just opened.
 * They return how many flags the game has. */
/* The player's choices: when the phone changed them, and every third second for an overlay that was
 * just opened or has newer ones. */
static void send_choice_overlay(int due) {
    static LnChoicePacket pkt;
    static u32 waited;
    spin_lock(&g_udp_lock);
    if (due) waited++;
    const int send = g_choice_for_overlay || waited >= 3u;
    if (send) {
        waited = g_choice_for_overlay = 0;
        kh_memcpy(&pkt, &g_choice, sizeof(pkt));
        pkt.cookie = choice_cookie();
    }
    spin_unlock(&g_udp_lock);
    if (send) send_to_overlay(&pkt, LN_CHOICE_SIZE(pkt.count));
}

static void send_voice_overlay(int due) {
    static LnVoicePacket pkt;
    static u32 waited;
    spin_lock(&g_udp_lock);
    if (due) waited++;
    const int send = g_voices_for_overlay || waited >= 3u;
    if (send) {
        waited = g_voices_for_overlay = 0;
        kh_memcpy(&pkt, &g_voices, sizeof(pkt));
        pkt.cookie = choice_cookie();
    }
    spin_unlock(&g_udp_lock);
    if (send) send_to_overlay(&pkt, sizeof(pkt));
}

static u32 send_live_quests(u64 mgr) {
    static LnQuestPacket now, sent;
    static u32 waited;
    const u32 n = ARRAY_LEN(k_quest_flags), all = n + ARRAY_LEN(k_quest_switches);
    const u32 known = ln_read_flags(mgr, 0, k_quest_flags, n, now.value, 0);
    if (!known) return 0;
    ln_read_flags(mgr, 1, k_quest_switches, all - n, now.value + n, LN_UNKNOWN);
    int moved = ++waited >= 3u;
    for (u32 i = 0; i < all; i++) moved |= now.value[i] != sent.value[i];
    if (!moved) return known;
    now.magic = LN_QUEST_MAGIC;
    now.table_id = LN_QUEST_TABLE_ID;
    now.count = all;
    kh_memcpy(&sent, &now, sizeof(sent));
    waited = 0;
    send_to_overlay(&now, 12u + all * 4u);
    return known;
}

static u32 send_live_koroks(u64 mgr) {
    static LnKorokPacket now, sent;
    static u32 value[LN_MAX_KOROKS], waited;
    const u32 n = ARRAY_LEN(k_korok_hidden), friends = ARRAY_LEN(k_korok_friends);
    const u32 known = ln_read_flags(mgr, 1, k_korok_hidden, n, value, 0);
    /* All or nothing: a korok that can't be read must not come back as not found. */
    if (known != n || ln_read_flags(mgr, 0, k_korok_friends, friends, value + n, 0) != friends) return known;
    kh_memset(now.found, 0, sizeof(now.found));
    for (u32 i = 0; i < n + friends; i++)
        if (i < n ? value[i] : value[i] == LN_KOROK_CLEAR) set_korok(now.found, i);
    int moved = ++waited >= 3u;
    for (u32 i = 0; i < ARRAY_LEN(now.found); i++) moved |= now.found[i] != sent.found[i];
    if (!moved) return known + friends;
    now.magic = LN_KOROK_MAGIC;
    now.table_id = LN_KOROK_TABLE_ID;
    kh_memcpy(&sent, &now, sizeof(sent));
    waited = 0;
    send_to_overlay(&now, sizeof(now));
    return known + friends;
}

/* Opened chests, quests and koroks straight from the running game, once a second. */
static void send_live_flags(u64 now) {
    static u64 last;
    static volatile u32 busy;
    if (last && (now - last) < (g_tick_freq ? g_tick_freq : 19200000ULL)) return;
    if (__atomic_exchange_n(&busy, 1u, __ATOMIC_ACQ_REL)) return;
    last = now;
    send_choice_overlay(1);
    send_voice_overlay(1);
    static LnLivePacket pkt;
    u32 found = 0;
    const u64 mgr = ln_flag_manager(g_modules[g_main_idx].base);
    if (mgr && ln_read_opened(mgr, k_chest_guids, ARRAY_LEN(k_chest_guids), pkt.opened, &found)) {
        pkt.magic = LN_LIVE_MAGIC;
        pkt.table_id = LN_TABLE_ID;
        for (u32 i = 0; i < ARRAY_LEN(k_need_flags); i++) pkt.progress[i] = ln_read_progress(mgr, k_need_flags[i]);
        send_to_overlay(&pkt, sizeof(pkt));
    }
    const u32 koroks = mgr ? send_live_koroks(mgr) : 0;
    const u32 known = mgr ? send_live_quests(mgr) : 0;
    u32 opened = 0; /* counted by hand: __builtin_popcount would call libgcc, which is not linked */
    for (u32 i = 0; i < ARRAY_LEN(k_chest_guids); i++) opened += (pkt.opened[i / 32u] >> (i % 32u)) & 1u;
    static u32 logged = ~0u;
    const u32 seen = mgr ? (found << 16 | opened) ^ known << 8 ^ koroks << 4 : 0;
    if (seen != logged) {
        logged = seen;
        log_x("porter: live flags known game=", mgr != 0);
        log_x(" chests=", found);
        log_x(" opened=", opened);
        log_x(" quests=", known);
        log_x(" koroks=", koroks);
        for (u32 i = 0; i < ARRAY_LEN(k_need_flags); i++) log_x(" quest=", pkt.progress[i]);
        log_s("\n");
        flush_log();
    }
    __atomic_store_n(&busy, 0u, __ATOMIC_RELEASE);
}

static void send_pos_overlay(u32 px, u32 py, u32 pz, u32 fx, u32 fy, u32 fz, const char *layer) {
    static u32 seq;
    const LnPosPacket pkt = {
        .magic = LN_POS_MAGIC,
        .seq = ++seq,
        .pos = {px, py, pz},
        .front = {fx, fy, fz},
        .layer = layer[1] == 'k' ? LnLayer_Sky : (layer[0] == 'd' ? LnLayer_Depths : LnLayer_Surface),
    };
    send_to_overlay(&pkt, sizeof(pkt));
}

static int overlay_update_due(u64 now) {
    return !g_last_overlay_tick || (now - g_last_overlay_tick) >= (g_tick_freq ? g_tick_freq / 20u : 960000ULL);
}

/* Passes on what read_inbox_locked got. */
static void share_choice(void) {
    static char json[1536];
    static volatile u32 busy;
    if (__atomic_exchange_n(&busy, 1u, __ATOMIC_ACQ_REL)) return;
    if (g_choice_for_overlay) send_choice_overlay(0);
    if (g_voices_for_overlay) send_voice_overlay(0);
    u32 len = 0, vlen = 0;
    static char vjson[256];
    spin_lock(&g_udp_lock);
    if (g_choice_for_phone && g_choice.rev) len = choice_json(json, sizeof(json));
    g_choice_for_phone = 0;
    if (g_voices_for_phone && g_voices.rev) vlen = voice_json(vjson, sizeof(vjson));
    g_voices_for_phone = 0;
    spin_unlock(&g_udp_lock);
    if (len) {
        send_udp_packet(json, len);
        log_x("porter: choices sent to the phone rev=", g_choice.rev);
        log_s("\n");
        flush_log();
    }
    if (vlen) {
        send_udp_packet(vjson, vlen);
        log_x("porter: voices sent to the phone rev=", g_voices.rev);
        log_s("\n");
        flush_log();
    }
    __atomic_store_n(&busy, 0u, __ATOMIC_RELEASE);
}

static void send_pos_udp(u32 px, u32 py, u32 pz, u32 fx, u32 fy, u32 fz, const char *layer) {
    const u64 now = read_cntvct();
    /* The on-screen arrow gets up to 20 updates a second; the phone needs only 5. */
    if (overlay_update_due(now)) {
        g_last_overlay_tick = now;
        send_pos_overlay(px, py, pz, fx, fy, fz, layer);
        send_live_flags(now);
    }
    const u64 min_step = g_tick_freq ? (g_tick_freq / 5u) : 3840000ULL; /* ~200 ms */
    if (g_last_send_tick && (now - g_last_send_tick) < min_step) return;
    g_last_send_tick = now;

    char json[384];
    u32 pos = 0;
    pos = append_str(json, pos, sizeof(json), "{\"type\":\"pos\",\"x\":");
    pos = append_hundredths(json, pos, sizeof(json), px);
    pos = append_str(json, pos, sizeof(json), ",\"y\":");
    pos = append_hundredths(json, pos, sizeof(json), py);
    pos = append_str(json, pos, sizeof(json), ",\"z\":");
    pos = append_hundredths(json, pos, sizeof(json), pz);
    pos = append_str(json, pos, sizeof(json), ",\"fx\":");
    pos = append_hundredths(json, pos, sizeof(json), fx);
    pos = append_str(json, pos, sizeof(json), ",\"fy\":");
    pos = append_hundredths(json, pos, sizeof(json), fy);
    pos = append_str(json, pos, sizeof(json), ",\"fz\":");
    pos = append_hundredths(json, pos, sizeof(json), fz);
    pos = append_str(json, pos, sizeof(json), ",\"layer\":\"");
    pos = append_str(json, pos, sizeof(json), layer);
    pos = append_str(json, pos, sizeof(json), "\",\"ch\":"); /* the phone answers when it has another one */
    pos = append_u32(json, pos, sizeof(json), g_choice.rev);
    pos = append_str(json, pos, sizeof(json), ",\"vr\":");
    pos = append_u32(json, pos, sizeof(json), g_voices.rev);
    pos = append_str(json, pos, sizeof(json), ",\"tok\":\"");
    pos = append_str(json, pos, sizeof(json), g_token);
    pos = append_str(json, pos, sizeof(json), "\"}");
    json[pos] = 0;

    send_udp_packet(json, pos);
    share_choice();
    static volatile u32 logged_pos;
    if (!__atomic_exchange_n(&logged_pos, 1u, __ATOMIC_ACQ_REL)) {
        log_s("porter: first pos UDP packet sent\n");
        flush_log();
    }
}

static u32 hook_send_concierge(void *self, const u8 *arg) {
    (void)self;
    if (!arg || !arg[0x3c]) return 1u;
    const u32 *uarg = (const u32 *)arg;
    const u32 layer_idx = uarg[0x38 / 4];
    const char *layer = layer_idx == 0 ? "sky" : (layer_idx == 2 ? "depths" : "surface");
    send_pos_udp(uarg[0x20 / 4], uarg[0x24 / 4], uarg[0x28 / 4],
                 uarg[0x2c / 4], uarg[0x30 / 4], uarg[0x34 / 4], layer);
    return 1u;
}

static u32 hook_send_memory(void *self, const void *arg) {
    (void)self;
    log_once(10u, "porter: sendMemoryMessage\n");
    s32 memory_id = -1;
    if (arg && is_readable((u64)(uintptr_t)arg, sizeof(s32))) {
        memory_id = *(const s32 *)arg;
    }
    const char *action = (memory_id >= 0) ? "play" : "stop";
    char pkt[224];
    u32 pos = 0;
    pos = append_str(pkt, pos, sizeof(pkt), "{\"type\":\"memory\",\"action\":\"");
    pos = append_str(pkt, pos, sizeof(pkt), action);
    pos = append_str(pkt, pos, sizeof(pkt), "\",\"memory_id\":");
    pos = append_s32(pkt, pos, sizeof(pkt), memory_id);
    pos = append_str(pkt, pos, sizeof(pkt), ",\"tok\":\"");
    pos = append_str(pkt, pos, sizeof(pkt), g_token);
    pos = append_str(pkt, pos, sizeof(pkt), "\"}");
    pkt[pos] = 0;
    send_udp_packet(pkt, pos);
    return 1u;
}

typedef struct {
    const u8 *f0;
    const u8 *f1;
    const u8 *d0;
    int sz0;
    int sz1;
} SaveFlagsArg;

static void send_flag_chunks(const char *cat, const u8 *data, u32 total, u32 total_bits) {
    if (!data || !total) return;
    if (!is_readable((u64)(uintptr_t)data, total)) return;
    for (u32 off = 0; off < total; off += 256u) {
        const u32 chunk = (total - off) < 256u ? (total - off) : 256u;
        char pkt[768];
        u32 pos = 0;
        pos = append_str(pkt, pos, sizeof(pkt), "{\"type\":\"flags\",\"cat\":\"");
        pos = append_str(pkt, pos, sizeof(pkt), cat);
        pos = append_str(pkt, pos, sizeof(pkt), "\",\"sz\":");
        pos = append_u32(pkt, pos, sizeof(pkt), total);
        pos = append_str(pkt, pos, sizeof(pkt), ",\"bits\":");
        pos = append_u32(pkt, pos, sizeof(pkt), total_bits);
        pos = append_str(pkt, pos, sizeof(pkt), ",\"off\":");
        pos = append_u32(pkt, pos, sizeof(pkt), off);
        pos = append_str(pkt, pos, sizeof(pkt), ",\"tok\":\"");
        pos = append_str(pkt, pos, sizeof(pkt), g_token);
        pos = append_str(pkt, pos, sizeof(pkt), "\",\"hex\":\"");
        for (u32 i = 0; i < chunk && pos + 2u < sizeof(pkt); i++) {
            const u8 b = data[off + i];
            pkt[pos++] = "0123456789abcdef"[b >> 4];
            pkt[pos++] = "0123456789abcdef"[b & 15u];
        }
        pos = append_str(pkt, pos, sizeof(pkt), "\"}");
        pkt[pos] = 0;
        send_udp_packet(pkt, pos);
    }
}

static void sf_cb_invoke(void *cb_obj, const SaveFlagsArg *arg) {
    (void)cb_obj;
    if (!arg) return;

    char cat[32];
    u32 ci = 0;
    if (arg->f0 && is_readable((u64)(uintptr_t)arg->f0, 1u)) {
        while (ci + 1u < sizeof(cat)) {
            const char c = (char)arg->f0[ci];
            if (c < 0x20 || c >= 0x7f || c == '"' || c == '\\') break;
            cat[ci++] = c;
        }
    }
    if (ci == 0) {
        static const char unk[] = "unknown";
        for (u32 k = 0; unk[k]; k++) cat[ci++] = unk[k];
    }
    cat[ci] = 0;

    static u32 seen_hashes[16];
    static u32 seen_count;
    const u32 ch = gnu_hash_str(cat);
    int is_new = 1;
    for (u32 i = 0; i < seen_count; i++) {
        if (seen_hashes[i] == ch) {
            is_new = 0;
            break;
        }
    }
    if (is_new && seen_count < ARRAY_LEN(seen_hashes)) {
        seen_hashes[seen_count++] = ch;
        log_s("porter: flag cat=");
        log_s(cat);
        log_x(" sz0=", (u64)(u32)arg->sz0);
        log_x(" sz1=", (u64)(u32)arg->sz1);
        log_s("\n");
        flush_log();
    }

    const u32 total_bits = arg->sz1 > 0 ? (u32)arg->sz1 : 0u;
    if (arg->d0 && arg->sz0 > 0) {
        const u32 sz = (u32)arg->sz0 > 8192u ? 8192u : (u32)arg->sz0;
        send_flag_chunks(cat, arg->d0, sz, total_bits);
    } else if (arg->f1 && arg->sz1 > 0 && arg->sz0 == 0) {
        const u32 sz = (u32)arg->sz1 > 4096u ? 4096u : (u32)arg->sz1;
        send_flag_chunks(cat, arg->f1, sz, total_bits);
    }
}

static void *sf_cb_clone(void *cb_obj) {
    return cb_obj;
}

static int sf_cb_ok(void *cb_obj) {
    (void)cb_obj;
    return 1;
}

static void sf_cb_dtor(void *cb_obj) {
    (void)cb_obj;
}

static u32 hook_send_save_flags(void *self, void *delegate) {
    log_once(11u, "porter: sendSaveDataFlagsMessage\n");
    if (delegate) {
        static const void *const sf_vtbl[4] = {
            (const void *)sf_cb_invoke,
            (const void *)sf_cb_clone,
            (const void *)sf_cb_ok,
            (const void *)sf_cb_dtor,
        };
        struct {
            const void *const *vtbl;
            void *self_ptr;
        } cb = {sf_vtbl, self};
        void (**fn)(void *, void *) = *(void (***)(void *, void *))delegate;
        if (fn && fn[0]) fn[0](delegate, &cb);
        log_once(15u, "porter: sendSaveDataFlagsMessage done\n");
        on_save_report();
        return 1u;
    }
    char ping[160];
    u32 pos = 0;
    pos = append_str(ping, pos, sizeof(ping), "{\"type\":\"save_flags\",\"tok\":\"");
    pos = append_str(ping, pos, sizeof(ping), g_token);
    pos = append_str(ping, pos, sizeof(ping), "\"}");
    ping[pos] = 0;
    send_udp_packet(ping, pos);
    on_save_report();
    return 1u;
}

int hook_invoke_request_c(void *self, u64 x19_val, u64 x29_val) {
    (void)self;
    log_once(12u, "porter: invokeRequest enter\n");
    if (!overlay_update_due(read_cntvct())) return 0; /* nothing would be sent: skip the memory checks */
    if (x29_val <= 0x10000000ULL || (x29_val & 7u) != 0) return 0;
    const u64 pos_addr = x29_val - 0x48u;
    if (!is_writable(pos_addr, 12u)) return 0;

    const u32 *p = (const u32 *)(uintptr_t)pos_addr;
    const u32 px = p[0], py = p[1], pz = p[2];
    if ((px & 0x7f800000u) == 0x7f800000u) return 0; /* NaN/Inf on title/loading */

    log_once(13u, "porter: invokeRequest pos valid\n");

    u32 fx = 0u, fy = 0u, fz = 0xbf800000u; /* default facing -Z */
    if (x19_val > 0x10000000ULL && (x19_val & 7u) == 0) {
        const u64 front_addr = x19_val + 0x4b4u;
        if (is_writable(front_addr, 12u)) {
            const u32 *f = (const u32 *)(uintptr_t)front_addr;
            if ((f[0] & 0x7f800000u) != 0x7f800000u) {
                fx = f[0];
                fy = f[1];
                fz = f[2];
            }
        }
    }

    const s64 y_cm = f32_to_hundredths(py);
    /* Surface places go from -105 to 749 m; the Depths start at -132 m. Same limits as chests::layerAt. */
    const char *layer = y_cm < -11800 ? "depths" : (y_cm >= 75000 ? "sky" : "surface");
    send_pos_udp(px, py, pz, fx, fy, fz, layer);
    return 0;
}

static u32 hook_ugc_get_status(void *out_status, const void *s, const char *p, u64 m) {
    (void)s; (void)p; (void)m;
    char rbuf[32];
    const int rlen = http_request_simple("GET", "/api/bridge/status", 0, 0, rbuf, sizeof(rbuf));
    if (out_status && is_writable((u64)(uintptr_t)out_status, 1u)) {
        *(u8 *)out_status = (rlen > 0 && rbuf[0] == '1') ? 1u : 0u;
    }
    if (out_status && is_writable((u64)(uintptr_t)out_status, 0x40u)) {
        char *eff = *(char **)((u8 *)out_status + 0x08);
        if (eff && is_writable((u64)(uintptr_t)eff, 1u)) eff[0] = 0;
        *(s64 *)((u8 *)out_status + 0x38) = 0;
    }
    static volatile u32 logged_ugc;
    if (!__atomic_exchange_n(&logged_ugc, 1u, __ATOMIC_ACQ_REL)) {
        log_x("porter: Ugcstore::GetStatus rc=", (u64)(rlen >= 0 ? 0 : 1));
        log_s("\n");
        flush_log();
    }
    return 0u; /* ResultSuccess */
}

static int hook_ugc_insert_item(const void *arg) {
    if (!arg || !is_readable((u64)(uintptr_t)arg, 0x58u)) return 0x20000;
    const u8 *a = (const u8 *)arg;
    const u8 *items_buf = *(const u8 *const *)(a + 0x00);
    s32 count = 0;
    const u8 *data = 0;
    if (items_buf && is_readable((u64)(uintptr_t)items_buf, 16u)) {
        count = *(const s32 *)(items_buf + 0x00);
        data = *(const u8 *const *)(items_buf + 0x08);
    }

    u32 pos = 0;
    if (count > 0 && data && is_readable((u64)(uintptr_t)data, 0x30u)) {
        const u32 n = (u32)count > 20u ? 20u : (u32)count;
        for (u32 i = 0; i < n; i++) {
            const u8 *it = data + i * 0x30u;
            if (!is_readable((u64)(uintptr_t)it, 0x30u)) break;
            const char *id0 = *(const char *const *)(it + 0x00);
            const char *id1 = *(const char *const *)(it + 0x08);
            const s32 cur_dur = *(const s32 *)(it + 0x10);
            const s32 max_dur = *(const s32 *)(it + 0x14);
            const char *ex_type = *(const char *const *)(it + 0x18);
            const s32 ex_val = *(const s32 *)(it + 0x20);
            const s32 extra_life = *(const s32 *)(it + 0x24);
            const u8 has_extra = *(const u8 *)(it + 0x28);

            pos = append_sanitized_tsv(g_ugc_tx, pos, sizeof(g_ugc_tx), id0);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_sanitized_tsv(g_ugc_tx, pos, sizeof(g_ugc_tx), id1);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_s32(g_ugc_tx, pos, sizeof(g_ugc_tx), cur_dur);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_s32(g_ugc_tx, pos, sizeof(g_ugc_tx), max_dur);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_sanitized_tsv(g_ugc_tx, pos, sizeof(g_ugc_tx), ex_type);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_s32(g_ugc_tx, pos, sizeof(g_ugc_tx), ex_val);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_s32(g_ugc_tx, pos, sizeof(g_ugc_tx), extra_life);
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), "\t");
            pos = append_str(g_ugc_tx, pos, sizeof(g_ugc_tx), has_extra ? "1\n" : "0\n");
        }
    }

    char rbuf[64];
    const int rlen = http_request_simple("POST", "/api/bridge/itembox/insert",
                                         g_ugc_tx, pos, rbuf, sizeof(rbuf));
    if (rlen < 0) return 0x20000;

    s32 total_deposited = 0;
    if (rlen >= 3 && rbuf[0] == 'O' && rbuf[1] == 'K') {
        parse_s32_step(rbuf + 2, rbuf + rlen, &total_deposited);
    }

    s32 *box_cnt = *(s32 *const *)(a + 0x08);
    u8  *has_sel = *(u8  *const *)(a + 0x10);
    u8  *lim_hit = *(u8  *const *)(a + 0x18);
    u8  *box_ful = *(u8  *const *)(a + 0x20);
    s32 *rem = *(s32 *const *)(a + 0x28);
    s32 *mx = *(s32 *const *)(a + 0x30);
    s64 *rst = *(s64 *const *)(a + 0x48);
    s64 *tot = *(s64 *const *)(a + 0x50);
    if (box_cnt && is_writable((u64)(uintptr_t)box_cnt, sizeof(s32))) *box_cnt = total_deposited;
    if (has_sel && is_writable((u64)(uintptr_t)has_sel, sizeof(u8)))  *has_sel = 1u;
    if (lim_hit && is_writable((u64)(uintptr_t)lim_hit, sizeof(u8)))  *lim_hit = 0u;
    if (box_ful && is_writable((u64)(uintptr_t)box_ful, sizeof(u8)))  *box_ful = 0u;
    if (rem && is_writable((u64)(uintptr_t)rem, sizeof(s32))) *rem = 10;
    if (mx && is_writable((u64)(uintptr_t)mx, sizeof(s32))) *mx = 10;
    if (rst && is_writable((u64)(uintptr_t)rst, sizeof(s64))) *rst = 0;
    if (tot && is_writable((u64)(uintptr_t)tot, sizeof(s64))) *tot = (s64)total_deposited;

    log_x("porter: InsertToItemBox count=", (u64)(count > 0 ? count : 0));
    log_s("\n");
    flush_log();
    return 0; /* ResultSuccess */
}

static const char *split_tsv_field(const char *p, const char *end, const char **out_start, u32 *out_len) {
    const char *s = p;
    while (p < end && *p != '\t' && *p != '\n' && *p != '\r') p++;
    if (out_start) *out_start = s;
    if (out_len) *out_len = (u32)(p - s);
    if (p < end && *p == '\t') p++;
    return p;
}

static int hook_ugc_withdraw_item(const void *arg) {
    if (!arg || !is_readable((u64)(uintptr_t)arg, 0x40u)) return 0x20000;
    const u8 *a = (const u8 *)arg;

    const int rlen = http_request_simple("GET", "/api/bridge/itembox/withdraw",
                                         0, 0, g_ugc_rx, sizeof(g_ugc_rx));
    if (rlen < 0) return 0x20000;

    const char *p = g_ugc_rx;
    const char *end = g_ugc_rx + rlen;

    char batch_id[32];
    kh_memset(batch_id, 0, sizeof(batch_id));
    s32 rupees = 0;

    if (p + 6 <= end && p[0] == 'B' && p[1] == 'A' && p[2] == 'T' &&
        p[3] == 'C' && p[4] == 'H' && p[5] == ' ') {
        p += 6;
        u32 bi = 0;
        while (p < end && *p != ' ' && *p != '\r' && *p != '\n') {
            if (bi + 1u < sizeof(batch_id)) batch_id[bi++] = *p;
            p++;
        }
        batch_id[bi] = 0;
        p = parse_s32_step(p, end, &rupees);
        while (p < end && *p != '\n') p++;
        if (p < end && *p == '\n') p++;
    }

    u8 *ring = *(u8 *const *)(a + 0x08);
    if (!ring || !is_writable((u64)(uintptr_t)ring, 16u)) return 0x20000;
    u8 *ring_buf = *(u8 *const *)(ring + 0x00);
    const s32 ring_max = *(const s32 *)(ring + 0x08);

    s32 count = 0;
    if (ring_buf && ring_max > 0) {
        while (p < end && count < ring_max) {
            if (*p == '\r' || *p == '\n') {
                p++;
                continue;
            }
            const char *lend = p;
            while (lend < end && *lend != '\n' && *lend != '\r') lend++;

            const char *f_id0 = 0, *f_id1 = 0, *f_ex = 0;
            const char *f_cd = 0, *f_md = 0, *f_ev = 0, *f_el = 0, *f_he = 0;
            u32 l_id0 = 0, l_id1 = 0, l_ex = 0;
            u32 l_cd = 0, l_md = 0, l_ev = 0, l_el = 0, l_he = 0;

            const char *lp = p;
            lp = split_tsv_field(lp, lend, &f_id0, &l_id0);
            lp = split_tsv_field(lp, lend, &f_id1, &l_id1);
            lp = split_tsv_field(lp, lend, &f_cd, &l_cd);
            lp = split_tsv_field(lp, lend, &f_md, &l_md);
            lp = split_tsv_field(lp, lend, &f_ex, &l_ex);
            lp = split_tsv_field(lp, lend, &f_ev, &l_ev);
            lp = split_tsv_field(lp, lend, &f_el, &l_el);
            split_tsv_field(lp, lend, &f_he, &l_he);

            p = (lend < end) ? (lend + 1) : lend;
            if (!l_id0) continue;

            u8 *item = ring_buf + (u32)count * 0x108u;
            if (!is_writable((u64)(uintptr_t)item, 0x108u)) break;
            kh_memset(item, 0, 0x108u);

            copy_fixed_str64(item, 0x00u, 0x08u, 0x0Cu, f_id0, l_id0);
            copy_fixed_str64(item, 0x50u, 0x58u, 0x5Cu, f_id1, l_id1);
            copy_fixed_str64(item, 0xA8u, 0xB0u, 0xB4u, f_ex, l_ex);

            s32 cur_dur = -1, max_dur = -1, ex_val = 0, extra_life = 0, has_extra = 0;
            if (l_cd) parse_s32_step(f_cd, f_cd + l_cd, &cur_dur);
            if (l_md) parse_s32_step(f_md, f_md + l_md, &max_dur);
            if (max_dur >= 0 && cur_dur > max_dur) cur_dur = max_dur;
            if (l_ev) parse_s32_step(f_ev, f_ev + l_ev, &ex_val);
            if (l_el) parse_s32_step(f_el, f_el + l_el, &extra_life);
            if (l_he) has_extra = (f_he[0] == '1') ? 1 : 0;

            *(s32 *)(item + 0xA0u) = cur_dur;
            *(s32 *)(item + 0xA4u) = max_dur;
            *(s32 *)(item + 0xF8u) = ex_val;
            *(s32 *)(item + 0xFCu) = extra_life;
            *(u8 *)(item + 0x100u) = (u8)has_extra;
            count++;
        }
    }

    *(s32 *)(ring + 0x0Cu) = 0;
    *(s32 *)(ring + 0x10u) = count;

    if (count > 0 || rupees > 0) {
        void *delegate = *(void *const *)(a + 0x38);
        int rejected = 0;
        if (delegate && is_readable((u64)(uintptr_t)delegate, sizeof(void *))) {
            int (**vtbl)(void *, const void *) = *(int (***)(void *, const void *))delegate;
            if (vtbl && vtbl[0]) {
                struct {
                    s32 count;
                    u32 pad;
                    u8 *data;
                } cb_buf = {count, 0u, ring_buf};
                rejected = vtbl[0](delegate, &cb_buf) ? 1 : 0;
            }
        }
        if (rejected) {
            *(s32 *)(ring + 0x0Cu) = 0;
            *(s32 *)(ring + 0x10u) = 0;
        } else {
            s32 *out_rupees = *(s32 *const *)(a + 0x10);
            if (out_rupees && is_writable((u64)(uintptr_t)out_rupees, sizeof(s32))) {
                *out_rupees = rupees;
            }
            const u8 *j_str = *(const u8 *const *)(a + 0x00);
            if (j_str && is_readable((u64)(uintptr_t)j_str, 16u)) {
                char *jbuf = *(char *const *)(j_str + 0x00);
                const s32 jcap = *(const s32 *)(j_str + 0x08);
                if (jbuf && jcap > 0 && is_writable((u64)(uintptr_t)jbuf, 1u)) {
                    jbuf[0] = 0;
                }
            }
            if (batch_id[0]) {
                u32 blen = 0;
                while (batch_id[blen]) blen++;
                http_request_simple("POST", "/api/bridge/itembox/ack", batch_id, blen, 0, 0);
            }
            log_x("porter: WithdrawFromItemBox accepted=", (u64)count);
            log_s("\n");
            flush_log();
        }
    }
    return 0; /* ResultSuccess */
}

static int hook_ugc_create_combine(const void *arg) {
    if (!arg || !is_readable((u64)(uintptr_t)arg, 0x38u)) return 0x20000;
    const u8 *a = (const u8 *)arg;
    const u8 *body_ptr = *(const u8 *const *)(a + 0x00);
    const u64 body_size64 = *(const u64 *)(a + 0x08);
    const u8 *thumb_ptr = *(const u8 *const *)(a + 0x10);
    const u64 thumb_size64 = *(const u64 *)(a + 0x18);

    if (!body_ptr || body_size64 == 0 || body_size64 > 256u * 1024u ||
        !is_readable((u64)(uintptr_t)body_ptr, body_size64)) {
        return 0x20000;
    }

    const u32 bsize = (u32)body_size64;
    u32 tsize = 0u;
    if (thumb_size64 > 0 && thumb_ptr && thumb_size64 <= 1024u * 1024u &&
        is_readable((u64)(uintptr_t)thumb_ptr, thumb_size64)) {
        tsize = (u32)thumb_size64;
    }

    u32 hdr40[10];
    hdr40[0] = 0x424D435Au; /* "ZCMB" */
    hdr40[1] = bsize;
    hdr40[2] = tsize;
    hdr40[3] = 0u;
    hdr40[4] = *(const u32 *)(a + 0x20);
    hdr40[5] = *(const u32 *)(a + 0x24);
    hdr40[6] = *(const u32 *)(a + 0x28);
    hdr40[7] = *(const u32 *)(a + 0x2C);
    hdr40[8] = *(const u32 *)(a + 0x30);
    hdr40[9] = *(const u32 *)(a + 0x34);

    if (!g_token[0] || !g_nn_recv) return 0x20000;

    spin_lock(&g_http_lock);
    const int sock = tcp_connect_host(g_http_port);
    if (sock < 0) {
        spin_unlock(&g_http_lock);
        return 0x20000;
    }

    char http_hdr[384];
    u32 hp = 0;
    hp = append_str(http_hdr, hp, sizeof(http_hdr), "POST /api/bridge/combine/create HTTP/1.1\r\nHost: local\r\nX-Bridge-Token: ");
    hp = append_str(http_hdr, hp, sizeof(http_hdr), g_token);
    hp = append_str(http_hdr, hp, sizeof(http_hdr), "\r\nContent-Type: application/octet-stream\r\nContent-Length: ");
    hp = append_u32(http_hdr, hp, sizeof(http_hdr), 40u + bsize + tsize);
    hp = append_str(http_hdr, hp, sizeof(http_hdr), "\r\nConnection: close\r\n\r\n");

    int ok = tcp_send_all(sock, http_hdr, hp);
    if (ok) ok = tcp_send_all(sock, hdr40, sizeof(hdr40));
    if (ok) ok = tcp_send_all(sock, body_ptr, bsize);
    if (ok && tsize > 0u) ok = tcp_send_all(sock, thumb_ptr, tsize);

    int ret = 0x20000;
    if (ok) {
        char rbuf[256];
        const s64 rlen = g_nn_recv(sock, rbuf, sizeof(rbuf) - 1u, 0);
        if (rlen >= 12 && rbuf[9] == '2' && rbuf[10] == '0' && rbuf[11] == '0') {
            ret = 0;
        }
    }
    g_nn_close(sock);
    spin_unlock(&g_http_lock);

    if (ret == 0) {
        log_x("porter: CreateCombine uploaded b=", (u64)bsize);
        log_x(" t=", (u64)tsize);
        log_s("\n");
        flush_log();
    }
    return ret;
}

static int hook_ugc_get_combine(void *delegate) {
    const int rlen = http_request_simple("GET", "/api/bridge/combine/list",
                                         0, 0, g_ugc_rx, sizeof(g_ugc_rx));
    if (rlen < 0) return 0x20000;

    u32 received = 0;
    const char *p = g_ugc_rx;
    const char *end = g_ugc_rx + rlen;

    while (p < end) {
        while (p < end && (*p == '\r' || *p == '\n' || *p == ' ' || *p == '\t')) p++;
        if (p >= end) break;

        char id[32];
        u32 ilen = 0;
        while (p < end && *p != '\r' && *p != '\n' && *p != ' ' && *p != '\t') {
            if (ilen + 1u < sizeof(id)) id[ilen++] = *p;
            p++;
        }
        id[ilen] = 0;
        if (!ilen) continue;

        char path[80];
        u32 pp = 0;
        pp = append_str(path, pp, sizeof(path), "/api/bridge/combine/get/");
        pp = append_str(path, pp, sizeof(path), id);
        path[pp] = 0;

        const int blen = http_get_binary(path, g_combine_buf, sizeof(g_combine_buf));
        if (blen < 32) continue;

        const u32 *w = (const u32 *)(const void *)g_combine_buf;
        if (w[0] != 0x424D435Au) continue;
        const u32 bsize = w[1];
        if (bsize == 0u || 32u + bsize > (u32)blen) continue;

        struct {
            const u8 *body;
            u64 body_size;
            const u8 *thumb;
            u64 thumb_size;
            u32 cam_pos[3];
            u32 cam_at[3];
        } cb_data;
        cb_data.body = g_combine_buf + 32;
        cb_data.body_size = (u64)bsize;
        cb_data.thumb = 0;
        cb_data.thumb_size = 0;
        cb_data.cam_pos[0] = w[2];
        cb_data.cam_pos[1] = w[3];
        cb_data.cam_pos[2] = w[4];
        cb_data.cam_at[0] = w[5];
        cb_data.cam_at[1] = w[6];
        cb_data.cam_at[2] = w[7];

        if (delegate && is_readable((u64)(uintptr_t)delegate, sizeof(void *))) {
            int (**vtbl)(void *, const void *) = *(int (***)(void *, const void *))delegate;
            if (vtbl && vtbl[0]) {
                vtbl[0](delegate, &cb_data);
            }
        }
        http_request_simple("POST", "/api/bridge/combine/ack", id, ilen, 0, 0);
        received++;
    }

    if (received > 0u) {
        log_x("porter: GetCombine delivered=", (u64)received);
        log_s("\n");
        flush_log();
    }
    return 0; /* ResultSuccess */
}

static int hook_ugc_create_photo(const void *photos, u64 posix_time, int count_arg, u8 *out_full) {
    (void)posix_time;
    (void)count_arg;
    if (out_full && is_writable((u64)(uintptr_t)out_full, 1u)) {
        *out_full = 0;
    }
    if (!photos || !is_readable((u64)(uintptr_t)photos, 16u)) return 0x20000;
    const s32 raw_count = *(const s32 *)photos;
    const u8 *data = *(const u8 *const *)((const u8 *)photos + 0x08);
    if (raw_count <= 0) return 0;
    if (!data || !g_token[0] || !g_nn_recv) return 0x20000;

    const u32 n = (u32)raw_count > 20u ? 20u : (u32)raw_count;
    u32 uploaded = 0;

    for (u32 i = 0; i < n; i++) {
        const u8 *ph = data + i * 0x20u;
        if (!is_readable((u64)(uintptr_t)ph, 0x20u)) return 0x20000;
        const u8 *img_ptr = *(const u8 *const *)(ph + 0x00);
        const u64 img_size64 = *(const u64 *)(ph + 0x08);
        const u32 captured_off = *(const u32 *)(ph + 0x10);
        const u32 width = *(const u32 *)(ph + 0x14);
        const u32 height = *(const u32 *)(ph + 0x18);

        if (!img_ptr || img_size64 == 0 || img_size64 > 4u * 1024u * 1024u ||
            !is_readable((u64)(uintptr_t)img_ptr, img_size64)) {
            return 0x20000;
        }
        const u32 isize = (u32)img_size64;

        u32 hdr20[5];
        hdr20[0] = 0x4F48505Au; /* "ZPHO" */
        hdr20[1] = isize;
        hdr20[2] = width;
        hdr20[3] = height;
        hdr20[4] = captured_off;

        spin_lock(&g_http_lock);
        const int sock = tcp_connect_host(g_http_port);
        if (sock < 0) {
            spin_unlock(&g_http_lock);
            return 0x20000;
        }

        char http_hdr[384];
        u32 hp = 0;
        hp = append_str(http_hdr, hp, sizeof(http_hdr), "POST /api/bridge/photo/create HTTP/1.1\r\nHost: local\r\nX-Bridge-Token: ");
        hp = append_str(http_hdr, hp, sizeof(http_hdr), g_token);
        hp = append_str(http_hdr, hp, sizeof(http_hdr), "\r\nContent-Type: application/octet-stream\r\nContent-Length: ");
        hp = append_u32(http_hdr, hp, sizeof(http_hdr), 20u + isize);
        hp = append_str(http_hdr, hp, sizeof(http_hdr), "\r\nConnection: close\r\n\r\n");

        int ok = tcp_send_all(sock, http_hdr, hp);
        if (ok) ok = tcp_send_all(sock, hdr20, sizeof(hdr20));
        if (ok) ok = tcp_send_all(sock, img_ptr, isize);

        int photo_ok = 0;
        if (ok) {
            char rbuf[256];
            const s64 rlen = g_nn_recv(sock, rbuf, sizeof(rbuf) - 1u, 0);
            if (rlen >= 12 && rbuf[9] == '2' && rbuf[10] == '0' && rbuf[11] == '0') {
                photo_ok = 1;
            }
        }
        g_nn_close(sock);
        spin_unlock(&g_http_lock);

        if (!photo_ok) return 0x20000;
        uploaded++;
    }

    log_x("porter: CreatePhoto uploaded=", (u64)uploaded);
    log_s("\n");
    flush_log();
    return 0; /* ResultSuccess */
}

static int hook_ugc_amiibo(void) {
    log_once(14u, "porter: ugc_amiibo\n");
    return 0;
}

typedef struct {
    const char *sym;
    void *hook;
} GotHook;

static u32 patch_main_got(const GotHook *hooks, u32 count, int log_hits) {
    const Module *m = &g_modules[g_main_idx];
    DynInfo d;
    if (!read_dynamic(m, &d) || !d.jmprel || !d.pltrelsz) return 0;
    const ElfRela *relas = (const ElfRela *)(m->base + d.jmprel);
    const ElfSym *syms = (const ElfSym *)(m->base + d.symtab);
    const char *strs = (const char *)(m->base + d.strtab);
    const u64 n = d.pltrelsz / sizeof(ElfRela);
    u32 patched = 0;

    for (u64 i = 0; i < n; i++) {
        if ((u32)relas[i].r_info != R_AARCH64_JUMP_SLOT) continue;
        const u32 sidx = (u32)(relas[i].r_info >> 32);
        if (sidx == 0 || syms[sidx].st_name >= d.strsz) continue;
        const char *name = strs + syms[sidx].st_name;
        for (u32 h = 0; h < count; h++) {
            if (str_eq(name, hooks[h].sym)) {
                const u64 slot = m->base + relas[i].r_offset;
                if (is_writable(slot, sizeof(u64))) {
                    *(volatile u64 *)slot = (u64)(uintptr_t)hooks[h].hook;
                    patched++;
                }
                break;
            }
        }
    }
    if (log_hits) {
        log_x("porter: GOT slots patched=", patched);
        log_s("\n");
        flush_log();
    }
    return patched;
}

static void install_porter_hooks(void) {
    static const GotHook porter_hooks[] = {
        {"_ZN6porter6global11Environment10initializeEPN4sead4HeapERKN2nn7account10UserHandleEiNS2_14SafeStringBaseIcEEPKNS0_11CredentialsEPKc", (void *)hook_env_initialize},
        {"_ZN6porter6global11Environment7connectEv", (void *)hook_env_connect},
        {"_ZN6porter6global11Environment19initializeMessagingEv", (void *)hook_init_msg},
        {"_ZN6porter6global11Environment17finalizeMessagingEv", (void *)hook_fin_msg},
        {"_ZN6porter6global11Environment15isAuthenticatedEv", (void *)hook_env_is_auth},
        {"_ZNK6porter6global11Environment14getCredentialsEPNS0_11CredentialsE", (void *)hook_env_get_creds},
        {"_ZN6porter6global11Environment31updateVirtualAmiiboTargetConfigEv", (void *)hook_upd_amiibo},
        {"_ZN6porter6global11Environment23updateVoiceMemoryConfigEv", (void *)hook_upd_voice},
        {"_ZNK6porter6global11Environment21isVirtualAmiiboTargetEi", (void *)hook_is_amiibo},
        {"_ZNK6porter6global11Environment18GetVoiceMemoryInfoEPNS0_19VoiceMemorySpotInfoEi", (void *)hook_get_voice_info},
        {"_ZNK6porter6global11Environment18ForEachVoiceMemoryEPN4sead10IDelegate2IiRKNS0_19VoiceMemorySpotInfoEEE", (void *)hook_for_each_voice},
        {"_ZNK6porter6global11Environment21getNplnUserIdForDebugEPN4sead22BufferedSafeStringBaseIcEE", (void *)hook_get_npln_id},
        {"_ZN6porter6global9Messaging13invokeRequestEv", (void *)hook_invoke_request_tramp},
        {"_ZN6porter6global9Messaging20sendConciergeMessageERKNS0_21MessagingConciergeArgE", (void *)hook_send_concierge},
        {"_ZN6porter6global9Messaging17sendMemoryMessageERKNS0_18MessagingMemoryArgE", (void *)hook_send_memory},
        {"_ZN6porter6global9Messaging24sendSaveDataFlagsMessageEPN4sead10IDelegate1IPNS3_IRKNS0_39MessagingUpdateSaveDataFlagsCallbackArgEEEEE", (void *)hook_send_save_flags},
        {"_ZN6porter6global9Messaging23invokeReceivedMessages_Ev", (void *)hook_invoke_recv},
        {"_ZN6porter6global8Ugcstore9GetStatusEPNS0_14UgcstoreStatusERKN4sead14SafeStringBaseIcEEPKcm", (void *)hook_ugc_get_status},
        {"_ZN6porter6global8Ugcstore15InsertToItemBoxERKNS0_26UgcstoreInsertToItemBoxArgE", (void *)hook_ugc_insert_item},
        {"_ZN6porter6global8Ugcstore19WithdrawFromItemBoxERKNS0_30UgcstoreWithdrawFromItemBoxArgE", (void *)hook_ugc_withdraw_item},
        {"_ZN6porter6global8Ugcstore13CreateCombineERKNS0_19UgcstoreCombineDataE", (void *)hook_ugc_create_combine},
        {"_ZN6porter6global8Ugcstore10GetCombineEPN4sead11IDelegate1RIRKNS0_19UgcstoreCombineDataEbEE", (void *)hook_ugc_get_combine},
        {"_ZN6porter6global8Ugcstore20UpdateAmiiboUsedDataEPN4sead6BufferINS0_22UgcstoreAmiiboUsedDataEEEPiS7_", (void *)hook_ugc_amiibo},
        {"_ZN6porter6global8Ugcstore13ConsumeAmiiboEPbi", (void *)hook_ugc_amiibo},
        {"_ZN6porter6global8Ugcstore27SetDailyChallengeEffectUsedEN2nn4time9PosixTimeE", (void *)hook_ugc_amiibo},
        {"_ZN6porter6global8Ugcstore11CreatePhotoERKN4sead6BufferINS0_17UgcstorePhotoDataEEERKN2nn4time9PosixTimeEiPb", (void *)hook_ugc_create_photo},
    };
    patch_main_got(porter_hooks, ARRAY_LEN(porter_hooks), 1);
    (void)hook_ret_one;
}

static Result hook_mount_save(const char *name, const void *uid) {
    const Result rc = g_orig_mount_save ? g_orig_mount_save(name, uid) : 0;
    if (rc == 0 && name && is_readable((u64)(uintptr_t)name, 1u)) {
        u32 i = 0;
        while (i + 1u < sizeof(g_save_mount) && name[i]) {
            g_save_mount[i] = name[i];
            i++;
        }
        g_save_mount[i] = 0;
        g_sync_pending = 1;
        __atomic_store_n(&g_save_mounted, 1u, __ATOMIC_RELEASE);
        log_s("porter: MountSaveData=");
        log_s(g_save_mount);
        log_s("\n");
        flush_log();
        on_save_written();
        start_spool_thread();
    }
    return rc;
}

static Result hook_commit(const char *name) {
    const Result rc = g_orig_commit(name);
    if (rc == 0 && name && g_save_mount[0] && is_readable((u64)(uintptr_t)name, 1u) && str_eq(name, g_save_mount))
        on_save_written();
    return rc;
}

static void hook_unmount(const char *name) {
    if (name && g_save_mount[0] && is_readable((u64)(uintptr_t)name, 1u) && str_eq(name, g_save_mount)) {
        __atomic_store_n(&g_save_mounted, 0u, __ATOMIC_RELEASE);
        while (__atomic_load_n(&g_sync_busy, __ATOMIC_ACQUIRE)) {
            svc_sleep_thread(1000000); /* 1 ms */
        }
        log_s("porter: Unmount=");
        log_s(g_save_mount);
        log_s("\n");
        flush_log();
        g_save_mount[0] = 0;
    }
    if (g_orig_unmount) g_orig_unmount(name);
}

static Result hook_create_cache(int index, s64 size, s64 journal_size) {
    s64 req_size = size;
    if (req_size > 0x33b0000) {
        req_size = 0x33b0000;
        log_x("porter: clamp CreateCacheStorage=", (u64)size);
        log_x(" -> ", (u64)req_size);
        log_s("\n");
        flush_log();
    }
    return g_orig_create_cache ? g_orig_create_cache(index, req_size, journal_size) : 0;
}

static Result hook_extend_save(const void *uid, s64 save_sz, s64 journal_sz) {
    s64 cur_save = 0, cur_journal = 0;
    if (g_orig_get_save_size && g_orig_get_save_size(&cur_save, &cur_journal, uid) == 0) {
        if (save_sz <= cur_save && journal_sz <= cur_journal) {
            log_x("porter: skip ExtendSaveData save=", (u64)save_sz);
            log_x(" cur=", (u64)cur_save);
            log_s("\n");
            flush_log();
            return 0;
        }
    }
    return g_orig_extend_save ? g_orig_extend_save(uid, save_sz, journal_sz) : 0;
}

static Result hook_load_module(void *out_mod, const void *nro, void *bss, u64 bss_size, int flag) {
    const Result rc = g_orig_load_module ? g_orig_load_module(out_mod, nro, bss, bss_size, flag) : 0;
    if (!rc) {
        if (g_nn_lookup_mod_sym && out_mod) {
            u64 fn = 0;
            if (!g_nn_lookup_mod_sym(&fn, out_mod, "_ZN6porter6global9Messaging14createInstanceEPN4sead4HeapE") && fn) {
                g_msg_create_instance = (FnMsgCreate)fn;
            }
        }
        install_porter_hooks();
    }
    return rc;
}

void bridge_init(void) {
    g_tick_freq = read_cntfrq();
    if (!find_modules()) return;

    if (bridge_open_sd_fs()) load_config();

    log_x("porter-s2-bridge: main=", g_modules[g_main_idx].base);
    log_x(" sdk=", g_modules[g_sdk_idx].base);
    log_x(" udp_ip=", g_host_ip_be);
    log_x(" udp_port=", g_host_port);
    log_s("\n");

    g_orig_load_module = (FnLoadModule)find_export_in(
        g_sdk_idx, "_ZN2nn2ro10LoadModuleEPNS0_6ModuleEPKvPvmi");
    g_nn_lookup_mod_sym = (FnLookupModSym)find_export_in(
        g_sdk_idx, "_ZN2nn2ro18LookupModuleSymbolEPmPKNS0_6ModuleEPKc");
    g_orig_mount_save = (FnMountSave)find_export_in(
        g_sdk_idx, "_ZN2nn2fs13MountSaveDataEPKcRKNS_7account3UidE");
    g_orig_unmount = (FnUnmount)find_export_in(
        g_sdk_idx, "_ZN2nn2fs7UnmountEPKc");
    g_orig_commit = (FnCommit)find_export_in(g_sdk_idx, "_ZN2nn2fs6CommitEPKc");
    g_nn_create_thread = (FnCreateThread)find_export_in(g_sdk_idx, "_ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mi");
    g_nn_start_thread = (FnStartThread)find_export_in(g_sdk_idx, "_ZN2nn2os11StartThreadEPNS0_10ThreadTypeE");
    g_orig_extend_save = (FnExtendSave)find_export_in(
        g_sdk_idx, "_ZN2nn2fs14ExtendSaveDataERKNS_7account3UidEll");
    g_orig_get_save_size = (FnGetSaveSize)find_export_in(
        g_sdk_idx, "_ZN2nn2fs15GetSaveDataSizeEPlS1_RKNS_7account3UidE");
    g_orig_create_cache = (FnCreateCache)find_export_in(
        g_sdk_idx, "_ZN2nn2fs18CreateCacheStorageEill");

    if (g_orig_commit) {
        const GotHook commit = {"_ZN2nn2fs6CommitEPKc", (void *)hook_commit};
        g_commit_hooked = patch_main_got(&commit, 1, 0) != 0;
        log_x("porter: save commit seen=", g_commit_hooked);
        log_s("\n");
    }
    if (g_orig_load_module) {
        GotHook boot_hooks[8];
        u32 n_boot = 0;
        boot_hooks[n_boot++] = (GotHook){"_ZN2nn7account36EnsureNetworkServiceAccountAvailableERKNS0_10UserHandleE", (void *)hook_ensure_nsa};
        boot_hooks[n_boot++] = (GotHook){"_ZN2nn4nifm18IsNetworkAvailableEv", (void *)hook_ret_one};
        boot_hooks[n_boot++] = (GotHook){"_ZN2nn2ro10LoadModuleEPNS0_6ModuleEPKvPvmi", (void *)hook_load_module};
        if (g_orig_mount_save)
            boot_hooks[n_boot++] = (GotHook){"_ZN2nn2fs13MountSaveDataEPKcRKNS_7account3UidE", (void *)hook_mount_save};
        if (g_orig_unmount)
            boot_hooks[n_boot++] = (GotHook){"_ZN2nn2fs7UnmountEPKc", (void *)hook_unmount};
        if (g_orig_create_cache)
            boot_hooks[n_boot++] = (GotHook){"_ZN2nn2fs18CreateCacheStorageEill", (void *)hook_create_cache};
        if (g_orig_extend_save)
            boot_hooks[n_boot++] = (GotHook){"_ZN2nn2fs14ExtendSaveDataERKNS_7account3UidEll", (void *)hook_extend_save};
        patch_main_got(boot_hooks, n_boot, 1);
    } else {
        log_s("porter-s2-bridge: LoadModule export missing in sdk!\n");
        flush_log();
    }
}

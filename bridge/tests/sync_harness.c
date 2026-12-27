/* Runs the bridge's own save scan, copy and upload code (the marked parts of bridge.c) on a Mac.
 * ./sync_harness SAVE_FOLDER SD_FOLDER PORT, then one command per line:
 *   commit       the game has finished writing its save
 *   step SECS    SECS later, the sync thread looks for work
 *   start / join the same step in the background, and waiting for it
 *   pair         a phone was paired
 *   unpair       there is no paired phone
 *   full / room  the SD card has no space left, or has space again
 * Each answer also says how often the card had to finish storing data (flushes). */
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#define main net_main /* the connection fakes are shared with net_harness.c */
#include "net_harness.c"
#undef main
#include "mod_flags.h"
#include "quest_flags.h"
#include "korok_flags.h"
#define HIDDEN
#include "overlay_link.h"

typedef u32 Result;
typedef u64 FsFileHandle;
#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))
#define kh_memcpy memcpy
static u8 g_io_buf[16384];
static const char *g_save_mount = "save", *g_dir, *g_sd;
static const char *const g_save_roots[2] = {":/slot_0", ":/01/slot_0"};
static u32 g_seen_playtime[2][6], g_sync_pending = 1, g_state_pending;
static int g_active_root = -1, g_active_file = -1, g_sock_fd = -1;
static volatile u32 g_spool_again;
static LnStateHeader g_state;
static u32 g_quest_values[LN_MAX_WATCH];
static u32 g_korok_found[LN_MAX_KOROKS / 32u];
static u64 g_tick_freq = 1000000000u, g_later;
static FILE *g_files[64];
static u64 later_cntvct(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC) + g_later; }
#define read_cntvct later_cntvct
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
#define spin_lock(l) ((void)(l), pthread_mutex_lock(&g_mutex))
#define spin_unlock(l) ((void)(l), pthread_mutex_unlock(&g_mutex))
static void log_x(const char *k, u64 v) { (void)k; (void)v; }

static int keep(FILE *f) {
    if (!f) return 0;
    for (int i = 1; i < 64; i++) if (!g_files[i]) { g_files[i] = f; return i; }
    abort(); /* files are not being closed */
}
static FILE *open_in(const char *dir, const char *name, const char *mode) {
    char full[1024];
    snprintf(full, sizeof(full), "%s/%s", dir, name);
    return fopen(full, mode);
}
static void close_file(u64 h) { fclose(g_files[h]); g_files[h] = 0; }
static Result g_nn_fs_open(FsFileHandle *h, const char *path, int mode) {
    (void)mode;
    *h = (u64)keep(open_in(g_dir, strchr(path, ':') + 2, "rb"));
    return *h ? 0 : 1;
}
static Result g_nn_fs_size(s64 *n, FsFileHandle h) { fseek(g_files[h], 0, SEEK_END); *n = ftell(g_files[h]); return 0; }
static Result g_nn_fs_read(u64 *got, FsFileHandle h, s64 off, void *buf, u64 n) {
    fseek(g_files[h], (long)off, SEEK_SET);
    *got = fread(buf, 1, n, g_files[h]);
    return 0;
}
static void g_nn_fs_close(FsFileHandle h) { close_file(h); }
static void svc_close_handle(u32 h) { close_file(h); }
static Result bridge_sd_open_write_file(const char *name, u32 *h) { *h = (u32)keep(open_in(g_sd, strrchr(name, '/') + 1, "wb+")); return !*h; }
static Result bridge_sd_open_read_file(const char *name, u32 *h) { *h = (u32)keep(open_in(g_sd, strrchr(name, '/') + 1, "rb")); return !*h; }
static int bridge_sd_read_file(u32 h, u64 off, void *data, u32 n) { fseek(g_files[h], (long)off, SEEK_SET); return fread(data, 1, n, g_files[h]) == n; }
static int g_full, g_flushes;
static Result kh_sd_set_size(u32 h, u64 n) { return g_full || ftruncate(fileno(g_files[h]), (off_t)n); }
static Result kh_sd_flush_file(u32 h) { g_flushes++; return fflush(g_files[h]); }
static Result kh_sd_write_file(u32 h, u64 off, const void *data, u64 n) { fseek(g_files[h], (long)off, SEEK_SET); return fwrite(data, 1, n, g_files[h]) != n || kh_sd_flush_file(h); }
static Result kh_sd_write_part(u32 h, u64 off, const void *data, u64 n) {
    fseek(g_files[h], 0, SEEK_END);
    if (ftell(g_files[h]) < (long)(off + n)) return 1; /* the size must be set first */
    fseek(g_files[h], (long)off, SEEK_SET);
    return fwrite(data, 1, n, g_files[h]) != n;
}

#include "save_scan.inc"
#include "spool.inc"

static void *run_step(void *arg) { (void)arg; spool_step(); return 0; }

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    (void)build_overlay_state;
    (void)net_main;
    signal(SIGPIPE, SIG_IGN); /* the console has no signals */
    g_dir = argv[1];
    g_sd = argv[2];
    g_host_ip_be = ntohl(inet_addr("127.0.0.1"));
    g_http_port = (u16)atoi(argv[3]);
    g_sock_fd = 1;
    char line[64];
    pthread_t t;
    while (fgets(line, sizeof(line), stdin)) {
        if (!strncmp(line, "commit", 6)) {
            scan_save_files();
            if (g_sync_pending && g_active_root >= 0 && spool_store()) g_sync_pending = 0;
        } else if (!strncmp(line, "step", 4)) {
            g_later += (u64)atoi(line + 4) * g_tick_freq;
            spool_step();
        } else if (!strncmp(line, "start", 5)) {
            pthread_create(&t, 0, run_step, 0);
        } else if (!strncmp(line, "join", 4)) {
            pthread_join(t, 0);
        } else if (!strncmp(line, "pair", 4)) {
            strcpy(g_token, "test");
            g_spool_again = 1;
        } else if (!strncmp(line, "unpair", 6)) {
            g_token[0] = 0;
        } else if (!strncmp(line, "full", 4) || !strncmp(line, "room", 4)) {
            g_full = line[0] == 'f';
        }
        int open = 0;
        for (int i = 1; i < 64; i++) open += g_files[i] != 0;
        printf("waiting=%d flushes=%d open=%d\n", g_spool_ready >= 0, g_flushes, open);
        g_flushes = 0;
        fflush(stdout);
    }
    return 0;
}

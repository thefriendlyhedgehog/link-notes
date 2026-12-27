/* Runs the bridge's own save scan and state writer (the save-scan part of bridge.c) on a PC.
 * argv: folder laid out like the save mount, output state file. */
#include <stdio.h>
#include <string.h>
#undef NULL
#include "common/types.h"
#include "mod_flags.h"
#include "quest_flags.h"
#include "korok_flags.h"
#include "overlay_link.h"

typedef u64 FsFileHandle;
static u8 g_io_buf[16384] __attribute__((aligned(16)));
static const char *g_save_mount;
static const char *const g_save_roots[2] = {":/slot_0", ":/01/slot_0"};
static u32 g_seen_playtime[2][6], g_sync_pending, g_state_pending;
static int g_active_root = -1, g_active_file = -1;
static LnStateHeader g_state;
static u32 g_quest_values[LN_MAX_WATCH];
static u32 g_korok_found[LN_MAX_KOROKS / 32u];
static const char *g_dir;
static FILE *g_out;

static void kh_memset(void *d, u8 v, size_t n) { memset(d, v, n); }
static void kh_memcpy(void *d, const void *s, size_t n) { memcpy(d, s, n); }
static u32 append_str(char *d, u32 p, u32 cap, const char *s) {
    while (*s && p + 1 < cap) d[p++] = *s++;
    return p;
}
static Result g_nn_fs_open(FsFileHandle *h, const char *path, int mode) {
    (void)mode;
    char full[1024];
    snprintf(full, sizeof(full), "%s/%s", g_dir, strchr(path, ':') + 2);
    FILE *f = fopen(full, "rb");
    *h = (u64)(uintptr_t)f;
    return f ? 0 : 1;
}
static Result g_nn_fs_size(s64 *n, FsFileHandle h) {
    fseek((FILE *)(uintptr_t)h, 0, SEEK_END);
    *n = ftell((FILE *)(uintptr_t)h);
    return 0;
}
static Result g_nn_fs_read(u64 *got, FsFileHandle h, s64 off, void *buf, u64 n) {
    fseek((FILE *)(uintptr_t)h, (long)off, SEEK_SET);
    *got = fread(buf, 1, n, (FILE *)(uintptr_t)h);
    return 0;
}
static void g_nn_fs_close(FsFileHandle h) { fclose((FILE *)(uintptr_t)h); }
static Result kh_sd_write_file(u32 f, u64 off, const void *data, u64 n) {
    (void)f;
    fseek(g_out, (long)off, SEEK_SET);
    return fwrite(data, 1, n, g_out) != n;
}

#include "save_scan.inc"

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    g_dir = argv[1];
    g_save_mount = "save";
    scan_save_files();
    if (g_active_root < 0 || !g_state_pending) return 3;
    char path[48];
    save_file_path(path, sizeof(path), g_active_root, g_active_file);
    FsFileHandle fh = 0;
    s64 size = 0;
    if (g_nn_fs_open(&fh, path, 1)) return 4;
    g_nn_fs_size(&size, fh);
    g_out = fopen(argv[2], "wb+");
    const int ok = build_overlay_state(fh, size, 1);
    fclose(g_out);
    return ok ? 0 : 5;
}

/* Runs the bridge's own code for shared choices ([choice] in bridge.c) on a Mac: ./choice_harness token.
 * Each line on stdin is a command, see test_choice.py. */
#include <arpa/inet.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "overlay_link.h"
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
static s64 nn_recv(int fd, void *p, u64 n, int flags) { (void)flags; return recv(fd, p, n, MSG_DONTWAIT); }
#define g_nn_recv nn_recv
#define kh_memset memset
#define kh_memcpy memcpy
static char g_token[68];
static u32 g_http_fail_streak, paired;
static u64 read_cntvct(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
static int handle_znpair_rx(const char *rx, s64 n) { (void)n; paired += !strncmp(rx, "ZNPAIR", 6); return 1; }
static u32 append_str(char *d, u32 p, u32 c, const char *s) { while (*s && p + 1 < c) d[p++] = *s++; return p; }
static u32 append_u32(char *d, u32 p, u32 c, u32 v) { char b[12]; snprintf(b, sizeof(b), "%u", v); return append_str(d, p, c, b); }
#include "choice.inc"
static void to(int fd, int port, const void *p, u64 n) {
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((u16)port), .sin_addr.s_addr = htonl(0x7f000001)};
    sendto(fd, p, n, 0, (struct sockaddr *)&a, sizeof(a));
}
int main(int argc, char **argv) {
    if (argc != 2) return 2;
    strncpy(g_token, argv[1], sizeof(g_token) - 1);
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    char cmd;
    int port;
    while (scanf(" %c %d", &cmd, &port) == 2) {
        static char json[1536];
        if (cmd == 'p') { /* a position for the phone, then what it asked for */
            const int n = snprintf(json, sizeof(json), "{\"type\":\"pos\",\"x\":1,\"y\":2,\"z\":3,\"ch\":%u,\"vr\":%u,\"tok\":\"%s\"}", g_choice.rev, g_voices.rev, g_token);
            to(fd, port, json, (u64)n);
        } else if (cmd == 'r') {
            read_inbox_locked(fd);
            if (g_choice_for_phone && g_choice.rev) to(fd, port, json, choice_json(json, sizeof(json)));
            g_choice_for_phone = 0;
            if (g_voices_for_phone && g_voices.rev) to(fd, port, json, voice_json(json, sizeof(json)));
            g_voices_for_phone = 0;
        } else if (cmd == 'o') { /* our copy for the overlay */
            LnChoicePacket p = g_choice;
            p.cookie = choice_cookie();
            to(fd, port, &p, LN_CHOICE_SIZE(p.count));
        } else if (cmd == 'v') { /* our voice state for the overlay */
            LnVoicePacket v = g_voices;
            v.cookie = choice_cookie();
            to(fd, port, &v, sizeof(v));
        } else if (cmd == 'w') { /* inject an overlay voice packet back with valid cookie */
            LnVoicePacket v = {.magic = LN_VOICE_MAGIC, .cookie = choice_cookie(), .rev = (u32)port};
            v.heard[0] = 0x5u;
            v.heard[7] = 0x80u;
            struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = 0, .sin_addr.s_addr = htonl(0x7f000001)};
            int tmp = socket(AF_INET, SOCK_DGRAM, 0);
            struct sockaddr_in me = {.sin_family = AF_INET, .sin_port = 0, .sin_addr.s_addr = htonl(0x7f000001)};
            bind(tmp, (struct sockaddr *)&me, sizeof(me));
            socklen_t len = sizeof(a);
            getsockname(fd, (struct sockaddr *)&a, &len);
            if (a.sin_port) sendto(tmp, &v, sizeof(v), 0, (struct sockaddr *)&a, sizeof(a));
            close(tmp);
        }
        printf("%u %u %u %u %u %u %u", g_choice.rev, g_choice.goal, g_choice.only, g_choice.kinds, g_choice.count, g_choice_for_overlay, paired);
        for (u32 i = 0; i < g_choice.count; i++) printf(" %08x%08x", g_choice.skip[i][0], g_choice.skip[i][1]);
        printf("\n");
        g_choice_for_overlay = 0;
        g_voices_for_overlay = 0;
        fflush(stdout);
    }
    return 0;
}

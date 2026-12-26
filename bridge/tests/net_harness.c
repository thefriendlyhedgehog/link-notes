/* Runs the bridge's own connection code ([net] in bridge.c) on a Mac: ./net_harness host port */
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64; typedef int16_t s16;
typedef struct { u8 sin_len, sin_family; u16 sin_port; u32 sin_addr; u8 sin_zero[8]; } SockAddrIn;
typedef struct { int fd; s16 events, revents; } PollFd;
static int nn_fcntl(int fd, int cmd, ...) {
    va_list v; va_start(v, cmd); const int f = va_arg(v, int); va_end(v);
    return fcntl(fd, cmd, f == 0x800 ? O_NONBLOCK : 0); /* the console's O_NONBLOCK is 0x800 */
}
static int nn_connect(int fd, const void *a, u32 n) { return connect(fd, (const struct sockaddr *)a, n); }
static int nn_poll(PollFd *p, u64 n, int ms) { return poll((struct pollfd *)p, (nfds_t)n, ms); }
#define g_nn_socket socket
#define g_nn_connect nn_connect
#define g_nn_send send
#define g_nn_recv recv
#define g_nn_close close
#define g_nn_setsockopt setsockopt
#define g_nn_getsockopt getsockopt
#define g_nn_fcntl nn_fcntl
#define g_nn_poll nn_poll
#define kh_memset memset
static volatile u32 g_udp_lock, g_http_lock;
static u32 g_host_ip_be, g_http_fail_streak;
static u16 g_http_port;
static char g_token[68] = "test", g_http_buf[8192];
static __attribute__((unused)) u64 read_cntvct(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
static void spin_lock(volatile u32 *l) { *l = 1; }
static void spin_unlock(volatile u32 *l) { *l = 0; }
static void log_s(const char *s) { (void)s; }
static void flush_log(void) {}
static int ensure_sock_init_locked(void) { return 1; }
static u32 append_str(char *d, u32 p, u32 c, const char *s) { while (*s && p + 1 < c) d[p++] = *s++; return p; }
static u32 append_u32(char *d, u32 p, u32 c, u32 v) { char b[12]; snprintf(b, sizeof(b), "%u", v); return append_str(d, p, c, b); }
#include "net.inc"
int main(int argc, char **argv) {
    if (argc != 3) return 2;
    g_host_ip_be = ntohl(inet_addr(argv[1]));
    g_http_port = (u16)atoi(argv[2]);
    char out[64] = "";
    const u64 t = read_cntvct();
    const int r = http_request_simple("GET", "/", 0, 0, out, sizeof(out));
    printf("%d %u %.2f %s\n", r, g_http_fail_streak, (read_cntvct() - t) / 1e9, out);
    return 0;
}

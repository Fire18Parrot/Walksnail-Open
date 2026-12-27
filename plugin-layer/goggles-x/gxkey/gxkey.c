/*
 * gxkey — goggles-os: inject a glass-key press into the stock UI, exactly as
 * fpv_grd_service does: a 3-byte UDP datagram "40 <key> <flag>" to 127.0.0.1:6222.
 *
 *   gxkey <key> [long]      key: up down middle record back  (or 0..7)
 *
 * Lets tests drive the goggles' UI remotely. Static (musl), no dependencies.
 *
 * It follows the keyshim's rules, so a simulated press behaves like a real one: while
 * /tmp/keygrab or /tmp/keyreserve (matching gesture) names a live PID, the press is NOT
 * sent to the stock UI, only to the shim's mirror port 6223 as "40 k f 1". (A plain
 * send to 6222 would bypass the shim, which lives inside fpv_grd_service.)
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int key_code(const char *s)
{
    static const struct { const char *n; int k; } t[] = {
        { "up", 0 }, { "down", 1 }, { "middle", 4 }, { "center", 4 },
        { "match", 5 }, { "record", 6 }, { "back", 7 },
    };
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (!strcmp(s, t[i].n)) return t[i].k;
    if (s[0] >= '0' && s[0] <= '7' && !s[1]) return s[0] - '0';
    return -1;
}

/* "<pid> [key flag]" from a file; returns how many numbers were read */
static int read_nums(const char *f, long *v, int max)
{
    FILE *fp = fopen(f, "r");
    if (!fp) return 0;
    int n = 0;
    while (n < max && fscanf(fp, "%ld", &v[n]) == 1) n++;
    fclose(fp);
    return n;
}

static int alive(long pid)
{
    char p[32];
    snprintf(p, sizeof(p), "/proc/%ld", pid);
    return pid > 1 && access(p, F_OK) == 0;
}

int main(int argc, char **argv)
{
    int k = argc > 1 ? key_code(argv[1]) : -1;
    if (k < 0) {
        fprintf(stderr, "usage: gxkey up|down|middle|record|back [long]\n");
        return 2;
    }
    unsigned char pkt[3] = { 0x40, (unsigned char)k, (unsigned char)(argc > 2 && !strcmp(argv[2], "long")) };
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("socket"); return 1; }
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    long v[3];
    int held = (read_nums("/tmp/keygrab", v, 1) == 1 && alive(v[0])) ||
               (read_nums("/tmp/keyreserve", v, 3) == 3 && v[1] == pkt[1] && v[2] == pkt[2] && alive(v[0]));
    unsigned char mir[4] = { pkt[0], pkt[1], pkt[2], 1 };
    a.sin_port = htons(held ? 6223 : 6222);
    const void *out = held ? (const void *)mir : (const void *)pkt;
    size_t len = held ? sizeof(mir) : sizeof(pkt);
    if (sendto(fd, out, len, 0, (struct sockaddr *)&a, sizeof(a)) != (ssize_t)len) {
        perror("sendto");
        return 1;
    }
    close(fd);
    return 0;
}

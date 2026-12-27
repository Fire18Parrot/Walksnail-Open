/*
 * keyshim - LD_PRELOAD key-packet interposer for fpv_grd_service (goggles V1).
 *
 * fpv_grd_service reports every glass key to the stock UI as a 3-byte UDP
 * datagram to 127.0.0.1:6222:   40 <key> <flag>
 * This shim sits in front of sendto()/send() inside that one process and:
 *
 *   1. mirrors every such datagram to 127.0.0.1:6223 as   40 <key> <flag> <grabbed>
 *      (modmenu / doom listen there; nobody listening is harmless), and
 *   2. while a live "grab" is held, swallows it so GlassesUI never sees it.
 *
 * Grab = /tmp/keygrab contains the PID of the owner (modmenu, doom, ...), and
 * /proc/<pid> exists.  If the owner dies, the grab lapses by itself and stock
 * keys flow again, so a crashed menu can never leave the UI without keys.
 *
 * Freestanding on purpose: no libc dependency (raw ARM EABI syscalls), so a
 * musl-built .so can be preloaded into the glibc armhf process.  Only
 * __errno_location() is referenced, and it resolves from the host libc.
 *
 * Build:
 *   arm-linux-musleabihf-gcc -nostdlib -shared -fPIC -O2 -ffreestanding \
 *       -fno-stack-protector -o libkeyshim.so keyshim.c
 *
 * Install: LD_PRELOAD=/local/plugins/keyshim/libkeyshim.so fpv_grd_service ...
 * (see plugin-layer/overlay/plugins/keyshim/).
 */

typedef unsigned long size_t_;
typedef long ssize_t_;

#if defined(__arm__)
#define SYS_read        3
#define SYS_close       6
#define SYS_open        5
#define SYS_access      33
#define SYS_socket      281
#define SYS_sendto      290
#define SYS_getpeername 287   /* ARM EABI: 368 is fanotify_mark */
#elif defined(__x86_64__)
/* x86-64 path exists only so the shim logic can be tested on a PC. */
#define SYS_read        0
#define SYS_close       3
#define SYS_open        2
#define SYS_access      21
#define SYS_socket      41
#define SYS_sendto      44
#define SYS_getpeername 52
#else
#error "unsupported architecture"
#endif

#define AF_INET        2
#define SOCK_DGRAM     2
#define SOCK_CLOEXEC   0x80000
#define O_RDONLY       0
#define O_CLOEXEC      0x80000

/* Overridable only for the on-device self-test (ports free of GlassesUI). */
#ifndef UI_PORT
#define UI_PORT        6222
#endif
#ifndef MIRROR_PORT
#define MIRROR_PORT    6223
#endif
#ifndef GRAB_FILE
#define GRAB_FILE      "/tmp/keygrab"
#endif
#ifndef RESERVE_FILE
#define RESERVE_FILE   "/tmp/keyreserve"  /* "<pid> <key> <flag>": gesture owned by a live tool */
#endif

extern int *__errno_location(void);

#if defined(__arm__)
static inline long sc(long n, long a, long b, long c, long d, long e, long f)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    register long r4 __asm__("r4") = e;
    register long r5 __asm__("r5") = f;
    register long r7 __asm__("r7") = n;
    __asm__ volatile("svc 0"
                     : "+r"(r0)
                     : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7)
                     : "memory");
    return r0;
}
#else
static inline long sc(long n, long a, long b, long c, long d, long e, long f)
{
    long ret;
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    __asm__ volatile("syscall"
                     : "=a"(ret)
                     : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9)
                     : "rcx", "r11", "memory");
    return ret;
}
#endif

struct sin4 {
    unsigned short family;
    unsigned short port;      /* network order */
    unsigned int   addr;      /* network order */
    unsigned char  zero[8];
};

static inline unsigned short bswap16(unsigned short v)
{
    return (unsigned short)((v >> 8) | (v << 8));
}

#define LOOPBACK_BE 0x0100007fu /* 127.0.0.1 in network order on little-endian */

static ssize_t_ fin(long r)
{
    if (r < 0 && r > -4096) {
        *__errno_location() = (int)-r;
        return -1;
    }
    return r;
}

static int is_key_pkt(const void *buf, size_t_ len)
{
    return len == 3 && buf && ((const unsigned char *)buf)[0] == 0x40;
}

static int addr_is_ui(const struct sin4 *a, unsigned int alen)
{
    return a && alen >= 8 && a->family == AF_INET &&
           a->port == bswap16(UI_PORT) && a->addr == LOOPBACK_BE;
}

/* Read up to 3 unsigned numbers from a small file. Returns how many were read. */
static int read_nums(const char *file, long *v, int max)
{
    long fd = sc(SYS_open, (long)file, O_RDONLY | O_CLOEXEC, 0, 0, 0, 0);
    if (fd < 0)
        return 0;
    char b[32];
    long n = sc(SYS_read, fd, (long)b, sizeof(b) - 1, 0, 0, 0);
    sc(SYS_close, fd, 0, 0, 0, 0, 0);
    int got = 0;
    long i = 0;
    while (i < n && got < max) {
        while (i < n && (b[i] < '0' || b[i] > '9'))
            i++;
        if (i >= n)
            break;
        long x = 0;
        while (i < n && b[i] >= '0' && b[i] <= '9') {
            x = x * 10 + (b[i] - '0');
            if (x > 4194304)
                return got;
            i++;
        }
        v[got++] = x;
    }
    return got;
}

static int pid_alive(long pid)
{
    if (pid <= 1)
        return 0;
    char path[32] = "/proc/";
    int o = 6;
    char tmp[12];
    int t = 0;
    while (pid > 0) {
        tmp[t++] = (char)('0' + pid % 10);
        pid /= 10;
    }
    while (t > 0)
        path[o++] = tmp[--t];
    path[o] = 0;
    return sc(SYS_access, (long)path, 0, 0, 0, 0, 0) == 0;
}

/* Live grab? /tmp/keygrab holds the owner PID; require /proc/<pid>. */
static int grab_active(void)
{
    long v[1];
    return read_nums(GRAB_FILE, v, 1) == 1 && pid_alive(v[0]);
}

/* Reserved gesture? /tmp/keyreserve = "<pid> <key> <flag>": while that PID lives,
 * this exact gesture never reaches the stock UI (e.g. the menu's open gesture;
 * on the Goggles X a long UP otherwise opens a hidden factory-calibration page). */
static int reserved(const void *buf)
{
    long v[3];
    const unsigned char *p = buf;
    return read_nums(RESERVE_FILE, v, 3) == 3 && v[1] == p[1] && v[2] == p[2] && pid_alive(v[0]);
}

static int mirror_fd = -1;

static void mirror(const void *buf, int grabbed)
{
    if (mirror_fd < 0) {
        long s = sc(SYS_socket, AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0, 0, 0, 0);
        if (s < 0)
            return;
        mirror_fd = (int)s;
    }
    unsigned char pkt[4];
    const unsigned char *in = buf;
    pkt[0] = in[0]; pkt[1] = in[1]; pkt[2] = in[2];
    pkt[3] = grabbed ? 1 : 0;

    struct sin4 to;
    to.family = AF_INET;
    to.port = bswap16(MIRROR_PORT);
    to.addr = LOOPBACK_BE;
    for (int i = 0; i < 8; i++)
        to.zero[i] = 0;
    sc(SYS_sendto, mirror_fd, (long)pkt, 4, 0, (long)&to, sizeof(to));
}

__attribute__((visibility("default")))
ssize_t_ sendto(int fd, const void *buf, size_t_ len, int flags,
                const void *addr, unsigned int alen)
{
    if (is_key_pkt(buf, len) && addr_is_ui(addr, alen)) {
        int g = grab_active() || reserved(buf);
        mirror(buf, g);
        if (g)
            return (ssize_t_)len;
    }
    return fin(sc(SYS_sendto, fd, (long)buf, (long)len, flags, (long)addr, alen));
}

__attribute__((visibility("default")))
ssize_t_ send(int fd, const void *buf, size_t_ len, int flags)
{
    if (is_key_pkt(buf, len)) {
        struct sin4 peer;
        unsigned int pl = sizeof(peer);
        if (sc(SYS_getpeername, fd, (long)&peer, (long)&pl, 0, 0, 0) == 0 &&
            addr_is_ui(&peer, pl)) {
            int g = grab_active() || reserved(buf);
            mirror(buf, g);
            if (g)
                return (ssize_t_)len;
        }
    }
    return fin(sc(SYS_sendto, fd, (long)buf, (long)len, flags, 0, 0));
}

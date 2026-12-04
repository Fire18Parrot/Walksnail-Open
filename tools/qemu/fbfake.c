/*
 * fbfake.c - ARM LD_PRELOAD shim that makes /dev/fb0 usable off-device.
 *
 * The V1 Qt UI (GlassesUI) uses the QWS linuxfb screen driver, which needs a real
 * framebuffer: FBIOGET_FSCREENINFO/FBIOGET_VSCREENINFO must succeed and mmap must
 * give a writable buffer. Under QEMU user-mode there is no framebuffer, so this
 * shim intercepts open/openat/ioctl/close, recognises /dev/fb0 and answers the
 * framebuffer ioctls with a 1920x1080x32 true-colour description. mmap then maps
 * the real backing file, so the rendered image can be read back from disk.
 *
 * Built freestanding for armv7a-linux-gnueabihf with clang+lld:
 *
 *   clang -target armv7a-linux-gnueabihf -mfloat-abi=hard -mfpu=neon-vfpv4 \
 *     -O2 -fPIC -shared -nostdlib -fuse-ld=lld \
 *     -o tools/qemu/fbfake-arm.so tools/qemu/fbfake.c
 *
 * Raw syscalls are used so the shim needs no libc and cannot recurse.
 */
#define AT_FDCWD (-100)
#define SYS_openat 322
#define SYS_ioctl 54
#define SYS_close 6

#define FBIOGET_VSCREENINFO 0x4600
#define FBIOPUT_VSCREENINFO 0x4601
#define FBIOGET_FSCREENINFO 0x4602
#define FBIOGETCMAP 0x4604
#define FBIOPUTCMAP 0x4605
#define FBIOPAN_DISPLAY 0x4606
#define FBIOBLANK 0x4611
#define FBIO_WAITFORVSYNC 0x4620

#define FB_WIDTH 1920
#define FB_HEIGHT 1080
#define FB_BPP 32

static inline long sys4(long n, long a, long b, long c, long d) {
    register long r7 __asm__("r7") = n;
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d;
    __asm__ volatile("svc 0"
                     : "+r"(r0)
                     : "r"(r7), "r"(r1), "r"(r2), "r"(r3)
                     : "memory");
    return r0;
}

struct fb_bitfield {
    unsigned int offset, length, msb_right;
};

struct fb_var_screeninfo {
    unsigned int xres, yres, xres_virtual, yres_virtual, xoffset, yoffset;
    unsigned int bits_per_pixel, grayscale;
    struct fb_bitfield red, green, blue, transp;
    unsigned int nonstd, activate, height, width;
    unsigned int accel_flags, pixclock;
    unsigned int left_margin, right_margin, upper_margin, lower_margin;
    unsigned int hsync_len, vsync_len, sync, vmode, rotate, colorspace;
    unsigned int reserved[4];
};

struct fb_fix_screeninfo {
    char id[16];
    unsigned long smem_start;
    unsigned int smem_len, type, type_aux, visual;
    unsigned short xpanstep, ypanstep, ywrapstep, pad;
    unsigned int line_length;
    unsigned long mmio_start;
    unsigned int mmio_len, accel, capabilities;
    unsigned short reserved[2];
};

#define SYS_nanosleep 162
struct timespec { long tv_sec; long tv_nsec; };

/* Baseband ioctl requests observed with qemu -strace. */
#define BB_CMD_FIXED 0xc108410fu
#define BB_MSG_ACQUIRE 0xc1084106u
#define BB_CMD_VAR 0xc00c4110u

static volatile int g_fb = -2;
static volatile int g_bb = -2;

static int str_eq(const char *a, const char *b);

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    sys4(SYS_nanosleep, (long)&ts, 0, 0, 0);
}

static int is_bb_path(const char *p) {
    if (!p) return 0;
    return str_eq(p, "/dev/baseband");
}

static int str_eq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static int is_fb_path(const char *p) {
    if (!p) return 0;
    return str_eq(p, "/dev/fb0") || str_eq(p, "/dev/fb");
}

static void zero(void *p, unsigned n) {
    unsigned char *c = (unsigned char *)p;
    while (n--) *c++ = 0;
}

int open(const char *path, int flags, unsigned mode) {
    long fd = sys4(SYS_openat, AT_FDCWD, (long)path, flags, mode);
    if (fd >= 0 && is_fb_path(path)) g_fb = (int)fd;
    if (fd >= 0 && is_bb_path(path)) g_bb = (int)fd;
    return (int)fd;
}

int open64(const char *path, int flags, unsigned mode) {
    return open(path, flags, mode);
}

int openat(int dirfd, const char *path, int flags, unsigned mode) {
    long fd = sys4(SYS_openat, dirfd, (long)path, flags, mode);
    if (fd >= 0 && is_fb_path(path)) g_fb = (int)fd;
    if (fd >= 0 && is_bb_path(path)) g_bb = (int)fd;
    return (int)fd;
}

int openat64(int dirfd, const char *path, int flags, unsigned mode) {
    return openat(dirfd, path, flags, mode);
}

int close(int fd) {
    if (fd == g_fb) g_fb = -2;
    if (fd == g_bb) g_bb = -2;
    return (int)sys4(SYS_close, fd, 0, 0, 0);
}

static int fb_ioctl(unsigned long req, void *arg) {
    struct fb_var_screeninfo *v;
    struct fb_fix_screeninfo *f;
    switch (req) {
    case FBIOGET_FSCREENINFO:
        f = (struct fb_fix_screeninfo *)arg;
        zero(f, sizeof(*f));
        f->id[0] = 'f'; f->id[1] = 'b'; f->id[2] = '0';
        f->smem_len = FB_WIDTH * FB_HEIGHT * (FB_BPP / 8);
        f->type = 0;      /* FB_TYPE_PACKED_PIXELS */
        f->visual = 2;    /* FB_VISUAL_TRUECOLOR */
        f->line_length = FB_WIDTH * (FB_BPP / 8);
        f->accel = 0;     /* FB_ACCEL_NONE */
        return 0;
    case FBIOGET_VSCREENINFO:
    case FBIOPUT_VSCREENINFO:
        v = (struct fb_var_screeninfo *)arg;
        if (req == FBIOPUT_VSCREENINFO) return 0;
        zero(v, sizeof(*v));
        v->xres = v->xres_virtual = FB_WIDTH;
        v->yres = v->yres_virtual = FB_HEIGHT;
        v->bits_per_pixel = FB_BPP;
        v->red.offset = 16; v->red.length = 8;
        v->green.offset = 8; v->green.length = 8;
        v->blue.offset = 0; v->blue.length = 8;
        v->transp.offset = 24; v->transp.length = 8;
        v->activate = 0;
        return 0;
    case FBIOGETCMAP:
    case FBIOPUTCMAP:
    case FBIOPAN_DISPLAY:
    case FBIOBLANK:
    case FBIO_WAITFORVSYNC:
        return 0;
    default:
        return (int)sys4(SYS_ioctl, g_fb, req, (long)arg, 0);
    }
}

int ioctl(int fd, unsigned long req, void *arg) {
    if (fd == g_fb) return fb_ioctl(req, arg);
    if (fd == g_bb) {
        /* Answer baseband setup commands as success; a missing message slot
         * is throttled so the caller no longer spins at millions/second. */
        if (req == BB_MSG_ACQUIRE) { sleep_ms(50); return -1; }
        if (req == BB_CMD_FIXED || req == BB_CMD_VAR) return 0;
    }
    return (int)sys4(SYS_ioctl, fd, req, (long)arg, 0);
}

int ioctl64(int fd, unsigned long req, void *arg) {
    return ioctl(fd, req, arg);
}

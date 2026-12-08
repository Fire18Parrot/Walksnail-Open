/*
 * doomgeneric platform backend for the Walksnail Avatar HD Goggles V1.
 *
 * Video : /dev/fb0 (32 bpp, alpha-composited by the panel). Like modmenu, the
 *         game paints opaque pixels into every fb buffer while GlassesUI keeps
 *         running underneath; it is never stopped or restarted. The 320x200
 *         game image is integer-scaled and centered. The original fb contents
 *         are restored on exit.
 * Keys  : the glass keys only report tap (flag 0) or long-press (flag 1);
 *         there is no key-up. Each event becomes a short synthetic key pulse.
 *         Source is the keyshim mirror (UDP 127.0.0.1:6223); without the shim
 *         the loopback sniff used by modmenu is the fallback.
 * Grab  : /tmp/keygrab holds our PID while running, which makes the keyshim
 *         swallow key packets so the stock UI does not react to the game.
 *
 * Controls (RECORD is left alone: the service may act on it directly):
 *   UP/DOWN        forward / back          LEFT/RIGHT   turn
 *   MIDDLE         fire (and Enter in menus)
 *   MATCH          use / open (long: next weapon)
 *   BACK           Esc / Doom menu (long: quit to the goggles UI)
 *
 * Test hooks (host builds): DOOM_FBFILE=<file> renders into a file instead of
 * /dev/fb0 (DOOM_FBW/DOOM_FBH, default 960x540, 3 buffers); DOOM_DUMP=<ppm>
 * with DOOM_DUMP_AT=<frame> writes buffer 0 and exits; DOOM_INJECT="key:flag@ms,..."
 * feeds scripted key events.
 */
#include "doomgeneric.h"
#include "doomkeys.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <linux/filter.h>
#include <linux/fb.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>

#define G_KEY_UP     0
#define G_KEY_DOWN   1
#define G_KEY_LEFT   2
#define G_KEY_RIGHT  3
#define G_KEY_MIDDLE 4
#define G_KEY_MATCH  5
#define G_KEY_RECORD 6
#define G_KEY_BACK   7

#define KEY_MAGIC       0x40
#define KEY_UDP_PORT    6222
#define KEY_MIRROR_PORT 6223
#define GRAB_FILE       "/tmp/keygrab"

#define PULSE_TAP_MS  190
#define PULSE_LONG_MS 520
#define PULSE_SHORT_MS 90

static volatile sig_atomic_t g_quit = 0;

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* ------------------------------------------------------------------ grab */

static int grab_on;

static void grab_set(void)
{
    FILE *f = fopen(GRAB_FILE, "w");
    if (f) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
        grab_on = 1;
    }
}

static void grab_clear(void)
{
    if (grab_on)
        unlink(GRAB_FILE);
    grab_on = 0;
}

/* ------------------------------------------------------------ framebuffer */

static struct {
    int fd, is_file;
    unsigned char *map;
    size_t len;
    int xres, yres, stride, bpp, nbuf;
    int r_off, g_off, b_off, a_off;
    int scale, ox, oy;
    unsigned char *saved;
} fb;

static unsigned frame_no, frame_skip = 2;
static uint32_t *rowbuf;

static void fb_fill_black(void)
{
    for (int b = 0; b < fb.nbuf; b++) {
        unsigned char *base = fb.map + (size_t)b * fb.yres * fb.stride;
        for (int y = 0; y < fb.yres; y++) {
            uint32_t *p = (uint32_t *)(base + (size_t)y * fb.stride);
            for (int x = 0; x < fb.xres; x++)
                p[x] = 0xffu << fb.a_off;
        }
    }
}

static void fb_restore(void)
{
    if (fb.saved && fb.map) {
        memcpy(fb.map, fb.saved, fb.len);
        __sync_synchronize();
    }
    free(fb.saved);
    fb.saved = NULL;
}

static void cleanup(void)
{
    fb_restore();
    grab_clear();
}

static void on_signal(int sig)
{
    (void)sig;
    g_quit = 1;
}

/* ---------------------------------------------------------------- input */

static int shim_fd = -1, sniff_fd = -1, shim_seen;
static int last_k = -1, last_f = -1;
static uint32_t last_ms;

static void open_key_sockets(void)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s >= 0) {
        int one = 1;
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        a.sin_family = AF_INET;
        a.sin_port = htons(KEY_MIRROR_PORT);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(s, (struct sockaddr *)&a, sizeof(a)) == 0) {
            fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
            shim_fd = s;
        } else {
            close(s);
        }
    }

    s = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (s >= 0) {
        struct sockaddr_ll sa;
        memset(&sa, 0, sizeof(sa));
        sa.sll_family = AF_PACKET;
        sa.sll_protocol = htons(ETH_P_ALL);
        sa.sll_ifindex = if_nametoindex("lo");
        if (!sa.sll_ifindex || bind(s, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
            close(s);
            return;
        }
        struct sock_filter code[] = {
            BPF_STMT(BPF_LD | BPF_H | BPF_ABS, 12),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 0x0800, 0, 5),
            BPF_STMT(BPF_LD | BPF_B | BPF_ABS, 14 + 9),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 17, 0, 3),
            BPF_STMT(BPF_LD | BPF_H | BPF_ABS, 14 + 20 + 2),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, KEY_UDP_PORT, 0, 1),
            BPF_STMT(BPF_RET | BPF_K, 0xffff),
            BPF_STMT(BPF_RET | BPF_K, 0),
        };
        struct sock_fprog prog = { .len = sizeof(code) / sizeof(code[0]), .filter = code };
        setsockopt(s, SOL_SOCKET, SO_ATTACH_FILTER, &prog, sizeof(prog));
        fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
        sniff_fd = s;
    }
}

/* One new glass-key gesture, or 0. Folds loopback duplicates within 60 ms. */
static int glass_poll(int *k, int *f)
{
    for (;;) {
        unsigned char buf[2048];
        ssize_t n;

        if (shim_fd >= 0 && (n = recv(shim_fd, buf, sizeof(buf), 0)) > 0) {
            if (n < 3 || buf[0] != KEY_MAGIC)
                continue;
            shim_seen = 1;
            *k = buf[1];
            *f = buf[2];
        } else {
            if (sniff_fd < 0 || (n = recv(sniff_fd, buf, sizeof(buf), 0)) <= 0)
                return 0;
            if (shim_seen || n < 14 + 20 + 8 + 3)
                continue;
            if (((buf[12] << 8) | buf[13]) != 0x0800 || buf[14 + 9] != 17)
                continue;
            int ihl = (buf[14] & 15) * 4;
            unsigned char *udp = buf + 14 + ihl;
            if ((size_t)(udp - buf) + 8 + 3 > (size_t)n ||
                ((udp[2] << 8) | udp[3]) != KEY_UDP_PORT || udp[8] != KEY_MAGIC)
                continue;
            *k = udp[9];
            *f = udp[10];
        }
        uint32_t t = now_ms();
        if (*k == last_k && *f == last_f && t - last_ms < 60)
            continue;
        last_k = *k;
        last_f = *f;
        last_ms = t;
        return 1;
    }
}

#define KQ 64
static struct { unsigned char pressed, key; } kq[KQ];
static unsigned kq_w, kq_r;
static unsigned char key_down[256];
static uint32_t key_until[256];

static void kq_push(int pressed, unsigned char key)
{
    unsigned nw = (kq_w + 1) % KQ;
    if (nw == kq_r)
        return;                 /* full: drop */
    kq[kq_w].pressed = (unsigned char)pressed;
    kq[kq_w].key = key;
    kq_w = nw;
}

static void pulse(unsigned char key, uint32_t ms)
{
    uint32_t until = now_ms() + ms;
    if (!key_down[key]) {
        key_down[key] = 1;
        kq_push(1, key);
    }
    if (until > key_until[key] || !key_until[key])
        key_until[key] = until;
}

static void handle_glass(int k, int f)
{
    static int weapon;
    uint32_t hold = f ? PULSE_LONG_MS : PULSE_TAP_MS;

    switch (k) {
    case G_KEY_UP:     pulse(KEY_UPARROW, hold); break;
    case G_KEY_DOWN:   pulse(KEY_DOWNARROW, hold); break;
    case G_KEY_LEFT:   pulse(KEY_LEFTARROW, hold); break;
    case G_KEY_RIGHT:  pulse(KEY_RIGHTARROW, hold); break;
    case G_KEY_MIDDLE:
        pulse(KEY_FIRE, hold);
        pulse(KEY_ENTER, PULSE_SHORT_MS);   /* menus */
        break;
    case G_KEY_MATCH:
        if (f) {
            weapon = weapon % 7 + 1;
            pulse((unsigned char)('0' + weapon), PULSE_SHORT_MS);
        } else {
            pulse(KEY_USE, PULSE_TAP_MS);
        }
        break;
    case G_KEY_BACK:
        if (f)
            g_quit = 1;
        else
            pulse(KEY_ESCAPE, PULSE_SHORT_MS);
        break;
    default:
        break;                   /* RECORD and unknown keys: ignored */
    }
}

/* Scripted events for host tests: "key:flag@ms,key:flag@ms" (ms since start). */
static struct { int k, f; uint32_t at; int done; } inject[32];
static int ninject;
static uint32_t start_ms;

static void parse_inject(const char *s)
{
    while (s && *s && ninject < 32) {
        int k, f;
        unsigned at;
        if (sscanf(s, "%d:%d@%u", &k, &f, &at) != 3)
            break;
        inject[ninject].k = k;
        inject[ninject].f = f;
        inject[ninject].at = at;
        ninject++;
        s = strchr(s, ',');
        if (s)
            s++;
    }
}

static void pump_input(void)
{
    int k, f;
    uint32_t t = now_ms();

    while (glass_poll(&k, &f))
        handle_glass(k, f);

    for (int i = 0; i < ninject; i++)
        if (!inject[i].done && t - start_ms >= inject[i].at) {
            inject[i].done = 1;
            handle_glass(inject[i].k, inject[i].f);
        }

    for (int i = 0; i < 256; i++)
        if (key_down[i] && (int32_t)(t - key_until[i]) >= 0) {
            key_down[i] = 0;
            key_until[i] = 0;
            kq_push(0, (unsigned char)i);
        }
}

/* ------------------------------------------------------- doomgeneric API */

static int fb_open(void)
{
    const char *ff = getenv("DOOM_FBFILE");
    memset(&fb, 0, sizeof(fb));

    if (ff) {
        fb.xres = getenv("DOOM_FBW") ? atoi(getenv("DOOM_FBW")) : 960;
        fb.yres = getenv("DOOM_FBH") ? atoi(getenv("DOOM_FBH")) : 540;
        fb.stride = fb.xres * 4;
        fb.bpp = 32;
        fb.nbuf = 3;
        fb.r_off = 16; fb.g_off = 8; fb.b_off = 0; fb.a_off = 24;
        fb.len = (size_t)fb.stride * fb.yres * fb.nbuf;
        fb.is_file = 1;
        fb.fd = open(ff, O_RDWR | O_CREAT, 0644);
        if (fb.fd < 0 || ftruncate(fb.fd, (off_t)fb.len) != 0)
            return -1;
    } else {
        struct fb_fix_screeninfo fix;
        struct fb_var_screeninfo var;
        fb.fd = open("/dev/fb0", O_RDWR);
        if (fb.fd < 0 || ioctl(fb.fd, FBIOGET_FSCREENINFO, &fix) ||
            ioctl(fb.fd, FBIOGET_VSCREENINFO, &var))
            return -1;
        fb.xres = (int)var.xres;
        fb.yres = (int)var.yres;
        fb.stride = (int)fix.line_length;
        fb.bpp = (int)var.bits_per_pixel;
        fb.nbuf = (int)(var.yres_virtual / var.yres);
        if (fb.nbuf < 1) fb.nbuf = 1;
        if (fb.nbuf > 4) fb.nbuf = 4;
        fb.r_off = (int)var.red.offset;
        fb.g_off = (int)var.green.offset;
        fb.b_off = (int)var.blue.offset;
        fb.a_off = var.transp.length ? (int)var.transp.offset : 24;
        fb.len = (size_t)fix.line_length * var.yres_virtual;
    }
    if (fb.bpp != 32) {
        fprintf(stderr, "doom: need a 32 bpp framebuffer, got %d\n", fb.bpp);
        return -1;
    }
    fb.map = mmap(NULL, fb.len, PROT_READ | PROT_WRITE, MAP_SHARED, fb.fd, 0);
    if (fb.map == MAP_FAILED) {
        fb.map = NULL;
        return -1;
    }

    int sx = fb.xres / DOOMGENERIC_RESX, sy = fb.yres / DOOMGENERIC_RESY;
    fb.scale = sx < sy ? sx : sy;
    if (getenv("DOOM_SCALE") && atoi(getenv("DOOM_SCALE")) > 0 &&
        atoi(getenv("DOOM_SCALE")) < fb.scale)
        fb.scale = atoi(getenv("DOOM_SCALE"));
    if (fb.scale < 1)
        fb.scale = 1;
    fb.ox = (fb.xres - DOOMGENERIC_RESX * fb.scale) / 2;
    fb.oy = (fb.yres - DOOMGENERIC_RESY * fb.scale) / 2;
    if (fb.ox < 0) fb.ox = 0;
    if (fb.oy < 0) fb.oy = 0;
    return 0;
}

void DG_Init(void)
{
    start_ms = now_ms();
    if (getenv("DOOM_FRAMESKIP"))
        frame_skip = (unsigned)atoi(getenv("DOOM_FRAMESKIP")) + 1;
    if (frame_skip < 1)
        frame_skip = 1;
    if (getenv("DOOM_INJECT"))
        parse_inject(getenv("DOOM_INJECT"));

    if (fb_open() != 0) {
        fprintf(stderr, "doom: cannot open the framebuffer: %s\n", strerror(errno));
        exit(1);
    }
    fb.saved = malloc(fb.len);
    if (fb.saved) {
        usleep(40000);              /* let the UI finish the frame it is composing */
        memcpy(fb.saved, fb.map, fb.len);
    }
    rowbuf = malloc((size_t)DOOMGENERIC_RESX * fb.scale * sizeof(uint32_t));
    if (!rowbuf)
        exit(1);
    fb_fill_black();
    fprintf(stderr, "doom: fb %dx%d %d buffers, scale %d, offset %d,%d, frameskip %u\n",
            fb.xres, fb.yres, fb.nbuf, fb.scale, fb.ox, fb.oy, frame_skip - 1);
}

static void dump_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", fb.xres, fb.yres);
    for (int y = 0; y < fb.yres; y++) {
        uint32_t *p = (uint32_t *)(fb.map + (size_t)y * fb.stride);
        for (int x = 0; x < fb.xres; x++) {
            unsigned char rgb[3] = { (unsigned char)(p[x] >> fb.r_off),
                                     (unsigned char)(p[x] >> fb.g_off),
                                     (unsigned char)(p[x] >> fb.b_off) };
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
}

void DG_DrawFrame(void)
{
    frame_no++;
    const char *dump_at = getenv("DOOM_DUMP_AT");
    int dumping = getenv("DOOM_DUMP") && dump_at && frame_no >= (unsigned)atoi(dump_at);

    if ((frame_no % frame_skip) != 0 && !dumping)
        return;

    int fast = fb.r_off == 16 && fb.g_off == 8 && fb.b_off == 0 && fb.a_off == 24;
    int s = fb.scale;

    for (int y = 0; y < DOOMGENERIC_RESY; y++) {
        const pixel_t *src = DG_ScreenBuffer + (size_t)y * DOOMGENERIC_RESX;
        uint32_t *o = rowbuf;

        for (int x = 0; x < DOOMGENERIC_RESX; x++) {
            uint32_t v = src[x];
            uint32_t d = fast ? (v | 0xff000000u)
                              : (0xffu << fb.a_off) |
                                (((v >> 16) & 0xffu) << fb.r_off) |
                                (((v >> 8) & 0xffu) << fb.g_off) |
                                ((v & 0xffu) << fb.b_off);
            for (int i = 0; i < s; i++)
                *o++ = d;
        }
        for (int dy = 0; dy < s; dy++) {
            size_t off = (size_t)(fb.oy + y * s + dy) * fb.stride + (size_t)fb.ox * 4;
            for (int b = 0; b < fb.nbuf; b++)
                memcpy(fb.map + (size_t)b * fb.yres * fb.stride + off, rowbuf,
                       (size_t)DOOMGENERIC_RESX * s * 4);
        }
    }
    if ((frame_no % 64) == 0)       /* the UI may scribble on the borders */
        fb_fill_black();
    __sync_synchronize();

    if (dumping) {
        dump_ppm(getenv("DOOM_DUMP"));
        exit(0);
    }
}

void DG_SleepMs(uint32_t ms)
{
    usleep(ms * 1000u);
}

uint32_t DG_GetTicksMs(void)
{
    return now_ms();
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    pump_input();
    if (kq_r == kq_w)
        return 0;
    *pressed = kq[kq_r].pressed;
    *key = kq[kq_r].key;
    kq_r = (kq_r + 1) % KQ;
    return 1;
}

void DG_SetWindowTitle(const char *title)
{
    (void)title;
}

int main(int argc, char **argv)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    atexit(cleanup);

    if (!getenv("DOOM_FBFILE"))
        grab_set();
    open_key_sockets();

    doomgeneric_Create(argc, argv);
    while (!g_quit)
        doomgeneric_Tick();
    return 0;
}

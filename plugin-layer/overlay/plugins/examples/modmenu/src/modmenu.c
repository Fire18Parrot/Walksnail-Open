/*
 * modmenu - always-on mod menu daemon for the Avatar HD Goggles V1.
 *
 * Keys: fpv_grd_service sends 3-byte UDP packets to 127.0.0.1:6222,
 *
 *     40 <key> <flag>
 *
 *   key: 0=UP 1=DOWN 4=MIDDLE 7=BACK (6=record, ...)
 *   flag: 0=tap, 1=long-press
 *
 * The port has no live reader on this firmware, so the daemon sniffs the
 * loopback packets passively (AF_PACKET + BPF) instead of touching the ADC
 * that fpv_grd_service owns. A BACK long-press opens the menu.
 *
 * Display: the panel composites /dev/fb0 with alpha, and GlassesUI keeps
 * rotating yres-sized buffers. The menu therefore writes opaque pixels
 * (alpha=0xff) into every buffer at ~20 Hz *while the UI keeps running*.
 * Never SIGSTOP the UI, never FBIOPAN_DISPLAY: the UI owns the panel stream
 * and stopping it blacks the panel.
 *
 * The menu provides a plugin list (start/stop/restart via pluginctl) and a
 * file browser under /record and /local that runs *.sh scripts.
 *
 * Build (static):
 *   arm-linux-musleabihf-gcc -static -O2 -o modmenu modmenu.c
 *
 * Test without a framebuffer:
 *   modmenu --render out.ppm
 *   modmenu --list /record
 *   modmenu --probe 20        # print key packets for 20 s
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/filter.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "font8x12.h"

#define KEY_NONE 8
#define KEY_UP 0
#define KEY_DOWN 1
#define KEY_MIDDLE 4
#define KEY_MATCH 5
#define KEY_RECORD 6
#define KEY_BACK 7

#define KEY_MAGIC 0x40
#define KEY_UDP_PORT 6222
#define KEY_MIRROR_PORT 6223   /* keyshim mirror (see plugins/keyshim) */
#define GRAB_FILE "/tmp/keygrab"

#define MAX_ENTRIES 512
#define NAME_MAX_UI 220
#define PAGE_ITEMS 13

static volatile sig_atomic_t running = 1;
static int menu_open = 0;
static int need_snapshot = 0;
static uint64_t back_grace_until = 0;
static unsigned char *saved_fb = NULL;
static size_t saved_len = 0;

/*
 * Key grab: while /tmp/keygrab holds our PID, the keyshim preload inside
 * fpv_grd_service swallows key packets instead of sending them to GlassesUI.
 * The shim also checks /proc/<pid>, so a crash cannot leave the UI keyless.
 * Without the shim loaded (before the next boot) this is a harmless no-op.
 */
static int grab_on = 0;
static uint64_t grab_release_at = 0;

static void grab_set(void)
{
    FILE *f = fopen(GRAB_FILE, "w");
    if (f) {
        fprintf(f, "%d\n", (int)getpid());
        fclose(f);
        grab_on = 1;
    }
    grab_release_at = 0;
}

static void grab_clear(void)
{
    if (grab_on)
        unlink(GRAB_FILE);
    grab_on = 0;
    grab_release_at = 0;
}

/* True when some other live process (e.g. doom) owns the key grab. */
static int other_grab_active(void)
{
    FILE *f = fopen(GRAB_FILE, "r");
    if (!f)
        return 0;
    int pid = 0;
    int ok = fscanf(f, "%d", &pid) == 1;
    fclose(f);
    if (!ok || pid <= 1 || pid == (int)getpid())
        return 0;
    char path[32];
    snprintf(path, sizeof(path), "/proc/%d", pid);
    return access(path, F_OK) == 0;
}

static void unlink_pidfiles(void)
{
    grab_clear();
    unlink("/tmp/modmenu.ui_pid");
    unlink("/tmp/modmenu.pid");
}

static void on_signal(int sig)
{
    (void)sig;
    running = 0;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* ---------------------------------------------------------------- canvas */

struct canvas {
    unsigned char *pix;
    int w, h, stride, bpp;
    int r_off, r_len, g_off, g_len, b_off, b_len, a_off, a_len;
};

static uint32_t pack(struct canvas *c, uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
    if (c->r_len && c->r_len < 8) r >>= (8 - c->r_len);
    if (c->g_len && c->g_len < 8) g >>= (8 - c->g_len);
    if (c->b_len && c->b_len < 8) b >>= (8 - c->b_len);
    uint32_t v = (r << c->r_off) | (g << c->g_off) | (b << c->b_off);
    if (c->a_len) {
        uint32_t a = 0xff;
        if (c->a_len < 8) a >>= (8 - c->a_len);
        v |= a << c->a_off;
    }
    return v;
}

static void put_px(struct canvas *c, int x, int y, uint32_t rgb)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h)
        return;
    unsigned char *p = c->pix + (size_t)y * c->stride + (size_t)x * (c->bpp / 8);
    uint32_t v = pack(c, rgb);
    if (c->bpp == 16) {
        *(uint16_t *)p = (uint16_t)v;
    } else if (c->bpp == 24) {
        p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; p[2] = (v >> 16) & 0xff;
    } else if (c->bpp == 32) {
        *(uint32_t *)p = v;
    }
}

static void fill_rect(struct canvas *c, int x, int y, int w, int h, uint32_t rgb)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            put_px(c, xx, yy, rgb);
}

static int char_width(int scale) { return 8 * scale; }
static int line_height(int scale) { return 12 * scale; }

static void draw_char(struct canvas *c, int x, int y, unsigned char ch, int scale, uint32_t rgb)
{
    if (ch < 32 || ch > 126) ch = '?';
    const unsigned char *g = font8x12[ch - 32];
    for (int row = 0; row < 12; row++) {
        unsigned char bits = g[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (1u << col))
                fill_rect(c, x + col * scale, y + row * scale, scale, scale, rgb);
        }
    }
}

static int draw_text(struct canvas *c, int x, int y, const char *s, int scale, uint32_t rgb)
{
    int cx = x;
    for (; *s; s++) {
        draw_char(c, cx, y, (unsigned char)*s, scale, rgb);
        cx += char_width(scale);
    }
    return cx;
}

static void draw_text_clip(struct canvas *c, int x, int y, const char *s, int scale,
                           int maxw, uint32_t rgb)
{
    int cx = x, cw = char_width(scale);
    for (; *s && cx + cw <= x + maxw; s++, cx += cw)
        draw_char(c, cx, y, (unsigned char)*s, scale, rgb);
}

/* ---------------------------------------------------------------- keys */

static int key_fd = -1;
static int shim_fd = -1;     /* keyshim mirror socket (127.0.0.1:6223) */
static int shim_seen = 0;    /* shim delivered at least one key: stop sniffing */
static int last_key = -1, last_flag = -1;
static uint64_t last_key_ms;

static void shim_open(void)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0)
        return;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(KEY_MIRROR_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) {
        close(s);
        return;
    }
    int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0)
        fcntl(s, F_SETFL, fl | O_NONBLOCK);
    shim_fd = s;
}

static int key_open(void)
{
    shim_open();

    int s = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (s < 0)
        return shim_fd >= 0 ? 0 : -1;

    struct sockaddr_ll sa;
    memset(&sa, 0, sizeof(sa));
    sa.sll_family = AF_PACKET;
    sa.sll_protocol = htons(ETH_P_ALL);
    sa.sll_ifindex = if_nametoindex("lo");
    if (!sa.sll_ifindex || bind(s, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        close(s);
        return -1;
    }

    /*
     * Accept only IPv4/UDP to 127.0.0.1:6222, so the 30 Hz video stream on
     * loopback never reaches userspace. Loopback frames carry a 14-byte
     * Ethernet header and a normal 20-byte IPv4 header.
     */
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

    int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0)
        fcntl(s, F_SETFL, fl | O_NONBLOCK);

    key_fd = s;
    return s;
}

/*
 * Returns 1 and fills key/flag for one new gesture, 0 when idle.
 * Loopback delivers an outgoing and an incoming copy of every packet, so
 * identical events within 60 ms are folded into one.
 */
static int key_poll(int *key, int *flag)
{
    if (key_fd < 0 && shim_fd < 0)
        return 0;

    for (;;) {
        unsigned char buf[2048];
        ssize_t n;

        /* Preferred source: the keyshim mirror (40 key flag grabbed). */
        if (shim_fd >= 0) {
            n = recv(shim_fd, buf, sizeof(buf), 0);
            if (n > 0) {
                if (n < 3 || buf[0] != KEY_MAGIC)
                    continue;
                shim_seen = 1;
                int k = buf[1], f = buf[2];
                uint64_t t = now_ms();
                if (k == last_key && f == last_flag && t - last_key_ms < 60)
                    continue;
                last_key = k;
                last_flag = f;
                last_key_ms = t;
                *key = k;
                *flag = f;
                return 1;
            }
        }

        /* Fallback: passive loopback sniff (stock UI still sees the keys). */
        if (key_fd < 0)
            return 0;
        n = recv(key_fd, buf, sizeof(buf), 0);
        if (n <= 0)
            return 0;
        if (shim_seen)
            continue;           /* shim is live: drain and ignore the sniff copy */
        if (n < 14 + 20 + 8 + 3)
            continue;
        if (((buf[12] << 8) | buf[13]) != 0x0800 || buf[14 + 9] != 17)
            continue;

        int ihl = (buf[14] & 15) * 4;
        unsigned char *udp = buf + 14 + ihl;
        if ((size_t)(udp - buf) + 8 + 3 > (size_t)n)
            continue;
        unsigned dport = (udp[2] << 8) | udp[3];
        if (dport != KEY_UDP_PORT)
            continue;

        unsigned char *pl = udp + 8;
        int plen = (int)n - (int)(pl - buf);
        if (plen < 3 || pl[0] != KEY_MAGIC)
            continue;

        int k = pl[1], f = pl[2];
        uint64_t t = now_ms();
        if (k == last_key && f == last_flag && t - last_key_ms < 60)
            continue;
        last_key = k;
        last_flag = f;
        last_key_ms = t;
        *key = k;
        *flag = f;
        return 1;
    }
}

/* ---------------------------------------------------------------- system */

static char *shell_quote(const char *s, char *out, size_t outsz)
{
    size_t o = 0;
    if (outsz < 3) return NULL;
    out[o++] = '\'';
    for (; *s && o + 5 < outsz; s++) {
        if (*s == '\'') {
            memcpy(out + o, "'\\''", 4);
            o += 4;
        } else {
            out[o++] = *s;
        }
    }
    out[o++] = '\'';
    out[o] = 0;
    return out;
}

static int run_cmd(const char *fmt, ...)
{
    char cmd[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(cmd, sizeof(cmd), fmt, ap);
    va_end(ap);
    int rc = system(cmd);
    if (rc == -1) return -1;
    if (WIFEXITED(rc)) return WEXITSTATUS(rc);
    return -2;
}

/* ---------------------------------------------------------------- state */

enum page { PAGE_MAIN, PAGE_PLUGINS, PAGE_PLUGIN_ACT, PAGE_FILES, PAGE_MSG };

struct entry {
    char name[256];
    int is_dir;
    int is_script;
};

struct app {
    enum page page, return_page;
    int sel, top;
    int act_sel;
    char cwd[512];
    char msg[512];
    char plugin_id[128];
    struct entry entries[MAX_ENTRIES];
    int nentries;
};

static struct app app;

static const char *page_title(enum page p)
{
    switch (p) {
    case PAGE_MAIN: return "MAIN";
    case PAGE_PLUGINS: return "PLUGINS";
    case PAGE_PLUGIN_ACT: return "PLUGIN";
    case PAGE_FILES: return "FILES";
    case PAGE_MSG: return "INFO";
    }
    return "";
}

static int has_suffix(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcasecmp(s + a - b, suf) == 0;
}

static int load_dir(const char *path)
{
    DIR *d = opendir(path);
    if (!d) {
        snprintf(app.msg, sizeof(app.msg), "cannot open %s: %s", path, strerror(errno));
        app.return_page = app.page;
        app.page = PAGE_MSG;
        return -1;
    }
    app.nentries = 0;
    if (strcmp(path, "/") != 0) {
        snprintf(app.entries[app.nentries].name, 256, "..");
        app.entries[app.nentries].is_dir = 1;
        app.nentries++;
    }
    struct dirent *de;
    while ((de = readdir(d)) && app.nentries < MAX_ENTRIES) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        char full[768];
        snprintf(full, sizeof(full), "%s/%s", path, de->d_name);

        /*
         * Do not use stat() here: this static musl binary gets EFAULT from
         * stat() on the vendor 4.9 kernel (32-bit time64 struct mismatch).
         * d_type is provided by the filesystem; fall back to opendir() to
         * tell directories apart when d_type is DT_UNKNOWN.
         */
        int is_dir = (de->d_type == DT_DIR);
        if (de->d_type == DT_UNKNOWN) {
            DIR *probe = opendir(full);
            if (probe) {
                is_dir = 1;
                closedir(probe);
            }
        }
        if (de->d_type == DT_LNK) {
            DIR *probe = opendir(full);
            if (probe) {
                is_dir = 1;
                closedir(probe);
            }
        }

        struct entry *e = &app.entries[app.nentries++];
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        e->is_dir = is_dir;
        e->is_script = !is_dir && has_suffix(e->name, ".sh");
    }
    closedir(d);

    /* directories first, then case-insensitive name; keep ".." first */
    int sort_start = (app.nentries > 0 && !strcmp(app.entries[0].name, "..")) ? 2 : 1;
    for (int i = sort_start; i < app.nentries; i++) {
        struct entry key = app.entries[i];
        int j = i - 1;
        while (j >= 0) {
            struct entry *a = &app.entries[j];
            int before;
            if (a->is_dir != key.is_dir)
                before = a->is_dir && !key.is_dir;
            else
                before = strcasecmp(a->name, key.name) <= 0;
            if (before) break;
            app.entries[j + 1] = app.entries[j];
            j--;
        }
        app.entries[j + 1] = key;
    }
    app.sel = 0;
    app.top = 0;
    return 0;
}

static int load_plugins(void)
{
    DIR *d = opendir("/local/plugins");
    if (!d) {
        snprintf(app.msg, sizeof(app.msg), "no /local/plugins: %s", strerror(errno));
        app.return_page = PAGE_MAIN;
        app.page = PAGE_MSG;
        return -1;
    }
    app.nentries = 0;
    struct dirent *de;
    while ((de = readdir(d)) && app.nentries < MAX_ENTRIES) {
        if (de->d_name[0] == '.')
            continue;
        char conf[512];
        snprintf(conf, sizeof(conf), "/local/plugins/%s/plugin.conf", de->d_name);
        if (access(conf, R_OK) != 0)
            continue;
        struct entry *e = &app.entries[app.nentries++];
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        e->is_dir = 1;
    }
    closedir(d);
    for (int i = 1; i < app.nentries; i++) {
        struct entry key = app.entries[i];
        int j = i - 1;
        while (j >= 0 && strcasecmp(app.entries[j].name, key.name) > 0) {
            app.entries[j + 1] = app.entries[j];
            j--;
        }
        app.entries[j + 1] = key;
    }
    app.sel = 0;
    app.top = 0;
    return 0;
}

static void show_msg(const char *text)
{
    snprintf(app.msg, sizeof(app.msg), "%s", text);
    app.return_page = app.page;
    app.page = PAGE_MSG;
    app.sel = 0;
    app.top = 0;
}

static void run_script(void)
{
    if (app.sel < 0 || app.sel >= app.nentries)
        return;
    char dir[512], name[256], qdir[600], qname[300], qlog[600], log[600];
    snprintf(dir, sizeof(dir), "%s", app.cwd);
    snprintf(name, sizeof(name), "%s", app.entries[app.sel].name);

    const char *logdir = access("/record", W_OK) == 0 ? "/record" : "/tmp";
    snprintf(log, sizeof(log), "%s/modmenu-%s.log", logdir, name);

    shell_quote(dir, qdir, sizeof(qdir));
    shell_quote(name, qname, sizeof(qname));
    shell_quote(log, qlog, sizeof(qlog));

    int rc = run_cmd("cd %s && sh %s </dev/null > %s 2>&1 &", qdir, qname, qlog);
    char buf[700];
    snprintf(buf, sizeof(buf), "started %s (rc=%d)\nlog: %s", name, rc, log);
    show_msg(buf);
}

static void plugin_action(int act)
{
    const char *id = app.plugin_id;
    char qid[300];
    shell_quote(id, qid, sizeof(qid));
    int rc = -1;
    switch (act) {
    case 0: rc = run_cmd("sh /local/plugins/pluginctl start %s >/tmp/modmenu-cmd.log 2>&1", qid); break;
    case 1: rc = run_cmd("sh /local/plugins/pluginctl stop %s >/tmp/modmenu-cmd.log 2>&1", qid); break;
    case 2: rc = run_cmd("sh /local/plugins/pluginctl restart %s >/tmp/modmenu-cmd.log 2>&1", qid); break;
    case 3: app.page = PAGE_PLUGINS; load_plugins(); return;
    }
    char buf[256];
    snprintf(buf, sizeof(buf), "%s %s: rc=%d", act == 0 ? "start" : act == 1 ? "stop" : act == 2 ? "restart" : "?", id, rc);
    show_msg(buf);
}

/* ---------------------------------------------------------------- draw */

static void draw_frame(struct canvas *c)
{
    fill_rect(c, 0, 0, c->w, c->h, 0x0b1018);
    fill_rect(c, 0, 0, c->w, 64, 0x182838);
    draw_text(c, 20, 12, "Walksnail-Open MOD", 4, 0x7fe0ff);
    draw_text(c, c->w - 260, 20, page_title(app.page), 3, 0x9fb0c0);

    if (app.page == PAGE_MSG) {
        int y = 200;
        draw_text(c, 40, y, "INFO", 4, 0xffd060);
        y += 60;
        const char *s = app.msg;
        char line[128];
        while (*s && y < c->h - 120) {
            size_t n = 0;
            while (s[n] && s[n] != '\n' && n < sizeof(line) - 1) n++;
            memcpy(line, s, n);
            line[n] = 0;
            draw_text_clip(c, 40, y, line, 3, c->w - 80, 0xe0e8f0);
            s += n;
            if (*s == '\n') s++;
            y += line_height(3) + 6;
        }
        draw_text(c, 40, c->h - 70, "MIDDLE/BACK: return", 3, 0x8090a0);
        return;
    }

    int lh = line_height(3) + 8;
    int y = 92;
    if (app.page == PAGE_FILES)
        draw_text_clip(c, 40, 70, app.cwd, 2, c->w - 80, 0x8090a0);

    for (int i = app.top; app.page != PAGE_PLUGIN_ACT &&
                    i < app.nentries && i < app.top + PAGE_ITEMS; i++) {
        int yy = y + (i - app.top) * lh;
        if (i == app.sel)
            fill_rect(c, 24, yy - 4, c->w - 48, lh - 2, 0x203a52);
        uint32_t col = (i == app.sel) ? 0xffe080 : 0xd8e0e8;
        char line[300];
        if (app.page == PAGE_FILES) {
            const char *mark = app.entries[i].is_dir ? "[D] " : app.entries[i].is_script ? "[S] " : "[ ] ";
            snprintf(line, sizeof(line), "%s%s%s", i == app.sel ? "> " : "  ", mark, app.entries[i].name);
        } else if (app.page == PAGE_PLUGINS) {
            snprintf(line, sizeof(line), "%s%s", i == app.sel ? "> " : "  ", app.entries[i].name);
        } else {
            snprintf(line, sizeof(line), "%s%s", i == app.sel ? "> " : "  ", app.entries[i].name);
        }
        draw_text_clip(c, 40, yy, line, 3, c->w - 80, col);
    }

    if (app.page == PAGE_MAIN) {
        /* entries are drawn from the same table for consistency */
    }

    if (app.page == PAGE_PLUGIN_ACT) {
        const char *acts[] = {"Start", "Stop", "Restart", "Back"};
        int ay = 200;
        draw_text(c, 40, 120, app.plugin_id, 4, 0x7fe0ff);
        for (int i = 0; i < 4; i++) {
            int yy = ay + i * lh;
            if (i == app.act_sel)
                fill_rect(c, 24, yy - 4, c->w - 48, lh - 2, 0x203a52);
            char line[64];
            snprintf(line, sizeof(line), "%s%s", i == app.act_sel ? "> " : "  ", acts[i]);
            draw_text(c, 40, yy, line, 3, i == app.act_sel ? 0xffe080 : 0xd8e0e8);
        }
    }

    draw_text(c, 40, c->h - 70, "UP/DOWN: move   MIDDLE: select   BACK: back/exit", 3, 0x8090a0);
}

/* ---------------------------------------------------------------- flow */

static void main_entries(void)
{
    app.nentries = 0;
    const char *names[] = {"Plugins", "Files: /record", "Files: /local",
                           "Run /record/modmenu.sh", "Exit"};
    for (int i = 0; i < 5; i++) {
        snprintf(app.entries[app.nentries].name, 256, "%s", names[i]);
        app.entries[app.nentries].is_dir = 0;
        app.nentries++;
    }
}

static void main_select(void)
{
    switch (app.sel) {
    case 0:
        app.page = PAGE_PLUGINS;
        load_plugins();
        break;
    case 1:
        snprintf(app.cwd, sizeof(app.cwd), "/record");
        app.page = PAGE_FILES;
        load_dir(app.cwd);
        break;
    case 2:
        snprintf(app.cwd, sizeof(app.cwd), "/local");
        app.page = PAGE_FILES;
        load_dir(app.cwd);
        break;
    case 3:
        if (access("/record/modmenu.sh", R_OK) == 0) {
            int rc = run_cmd("cd /record && sh modmenu.sh </dev/null >/record/modmenu.log 2>&1 &");
            char b[256];
            snprintf(b, sizeof(b), "started /record/modmenu.sh (rc=%d)\nlog: /record/modmenu.log", rc);
            show_msg(b);
        } else {
            show_msg("/record/modmenu.sh not found");
        }
        break;
    case 4:
        menu_open = 0;
        break;
    }
}

static void handle_key(int k)
{
    if (app.page == PAGE_MSG) {
        if (k == KEY_MIDDLE || k == KEY_BACK) {
            app.page = app.return_page;
            if (app.page == PAGE_MAIN) main_entries();
            else if (app.page == PAGE_PLUGINS) load_plugins();
            else if (app.page == PAGE_FILES) load_dir(app.cwd);
        }
        return;
    }

    if (app.page == PAGE_PLUGIN_ACT) {
        if (k == KEY_UP) app.act_sel = (app.act_sel + 3) % 4;
        else if (k == KEY_DOWN) app.act_sel = (app.act_sel + 1) % 4;
        else if (k == KEY_MIDDLE) plugin_action(app.act_sel);
        else if (k == KEY_BACK) { app.page = PAGE_PLUGINS; load_plugins(); }
        return;
    }

    if (k == KEY_BACK) {
        if (app.page == PAGE_MAIN) { menu_open = 0; return; }
        if (app.page == PAGE_FILES) {
            if (strcmp(app.cwd, "/") != 0) {
                char *slash = strrchr(app.cwd, '/');
                if (slash && slash != app.cwd) *slash = 0;
                else snprintf(app.cwd, sizeof(app.cwd), "/");
                load_dir(app.cwd);
                return;
            }
        }
        app.page = PAGE_MAIN;
        main_entries();
        return;
    }

    if (k == KEY_UP) {
        if (app.nentries) app.sel = (app.sel + app.nentries - 1) % app.nentries;
    } else if (k == KEY_DOWN) {
        if (app.nentries) app.sel = (app.sel + 1) % app.nentries;
    } else if (k == KEY_MIDDLE) {
        if (app.page == PAGE_MAIN) { main_select(); return; }
        if (app.page == PAGE_PLUGINS) {
            if (app.nentries == 0) return;
            snprintf(app.plugin_id, sizeof(app.plugin_id), "%s", app.entries[app.sel].name);
            app.page = PAGE_PLUGIN_ACT;
            app.act_sel = 0;
            return;
        }
        if (app.page == PAGE_FILES) {
            if (app.sel < 0 || app.sel >= app.nentries) return;
            struct entry *e = &app.entries[app.sel];
            if (e->is_dir) {
                if (!strcmp(e->name, "..")) {
                    char *slash = strrchr(app.cwd, '/');
                    if (slash && slash != app.cwd) *slash = 0;
                    else snprintf(app.cwd, sizeof(app.cwd), "/");
                } else {
                    char nw[768];
                    if (!strcmp(app.cwd, "/"))
                        snprintf(nw, sizeof(nw), "/%s", e->name);
                    else
                        snprintf(nw, sizeof(nw), "%s/%s", app.cwd, e->name);
                    snprintf(app.cwd, sizeof(app.cwd), "%s", nw);
                }
                load_dir(app.cwd);
            } else if (e->is_script) {
                run_script();
            } else {
                show_msg("not a .sh script");
            }
            return;
        }
    }

    if (app.sel < app.top) app.top = app.sel;
    if (app.sel >= app.top + PAGE_ITEMS) app.top = app.sel - PAGE_ITEMS + 1;
}

/* ---------------------------------------------------------------- fb */

struct fb {
    int fd;
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    void *map;
    size_t maplen;
};

static int fb_open(struct fb *fb)
{
    memset(fb, 0, sizeof(*fb));
    fb->fd = open("/dev/fb0", O_RDWR);
    if (fb->fd < 0)
        return -1;
    if (ioctl(fb->fd, FBIOGET_FSCREENINFO, &fb->fix) != 0 ||
        ioctl(fb->fd, FBIOGET_VSCREENINFO, &fb->var) != 0)
        return -1;
    fb->maplen = (size_t)fb->fix.line_length * fb->var.yres_virtual;
    fb->map = mmap(NULL, fb->maplen, PROT_READ | PROT_WRITE, MAP_SHARED, fb->fd, 0);
    if (fb->map == MAP_FAILED)
        return -1;
    return 0;
}

static void canvas_from_fb(struct canvas *c, struct fb *fb, int buf)
{
    memset(c, 0, sizeof(*c));
    c->pix = (unsigned char *)fb->map + (size_t)buf * fb->var.yres * fb->fix.line_length;
    c->w = fb->var.xres;
    c->h = fb->var.yres;
    c->stride = fb->fix.line_length;
    c->bpp = fb->var.bits_per_pixel;
    c->r_off = fb->var.red.offset; c->r_len = fb->var.red.length;
    c->g_off = fb->var.green.offset; c->g_len = fb->var.green.length;
    c->b_off = fb->var.blue.offset; c->b_len = fb->var.blue.length;
    c->a_off = fb->var.transp.offset; c->a_len = fb->var.transp.length;
    /* Some kernels expose alpha only as a reserved field; 32bpp is BGRA here. */
    if (c->bpp == 32 && c->a_len == 0) {
        c->a_off = 24;
        c->a_len = 8;
    }
}

static int render_ppm(const char *path)
{
    int w = 960, h = 540;
    struct canvas c;
    memset(&c, 0, sizeof(c));
    c.pix = calloc((size_t)w * h, 4);
    if (!c.pix) return 1;
    c.w = w; c.h = h; c.stride = w * 4; c.bpp = 32;
    c.r_off = 16; c.r_len = 8; c.g_off = 8; c.g_len = 8; c.b_off = 0; c.b_len = 8;

    app.page = PAGE_MAIN;
    main_entries();
    app.sel = 0;
    draw_frame(&c);

    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned char *p = c.pix + (size_t)y * c.stride + x * 4;
            unsigned char rgb[3] = {p[2], p[1], p[0]};
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    fprintf(stderr, "wrote %s\n", path);
    free(c.pix);
    return 0;
}

/* ---------------------------------------------------------------- main */

static void draw_all(struct fb *fb, int nbuf)
{
    for (int b = 0; b < nbuf; b++) {
        struct canvas c;
        canvas_from_fb(&c, fb, b);
        draw_frame(&c);
    }
    __sync_synchronize();
}

static void snapshot_fb(struct fb *fb)
{
    if (saved_fb)
        return;
    saved_fb = malloc(fb->maplen);
    if (!saved_fb)
        return;
    /* Let the UI finish the frame it is compositing, then copy all buffers. */
    usleep(40000);
    memcpy(saved_fb, fb->map, fb->maplen);
    saved_len = fb->maplen;
}

static void restore_fb(struct fb *fb)
{
    if (!saved_fb)
        return;
    memcpy(fb->map, saved_fb, saved_len);
    __sync_synchronize();
    free(saved_fb);
    saved_fb = NULL;
    saved_len = 0;
}

static void open_menu(void)
{
    app.page = PAGE_MAIN;
    main_entries();
    app.sel = 0;
    app.top = 0;
    menu_open = 1;
    need_snapshot = 1;
    grab_set();
    fprintf(stderr, "modmenu: open\n");
}

static int probe_mode(int secs)
{
    if (key_open() < 0) {
        perror("key socket");
        return 1;
    }
    uint64_t end = now_ms() + (uint64_t)secs * 1000;
    while (now_ms() < end) {
        int k, f;
        while (key_poll(&k, &f))
            printf("%llu key=%d flag=%d\n",
                   (unsigned long long)(now_ms() % 1000000), k, f);
        usleep(10000);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--render"))
        return render_ppm(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--probe"))
        return probe_mode(atoi(argv[2]));
    if (argc == 3 && !strcmp(argv[1], "--list")) {
        snprintf(app.cwd, sizeof(app.cwd), "%s", argv[2]);
        if (load_dir(app.cwd) != 0) return 1;
        for (int i = 0; i < app.nentries; i++)
            printf("%s%s\n", app.entries[i].is_dir ? "D " : app.entries[i].is_script ? "S " : "  ",
                   app.entries[i].name);
        return 0;
    }

    int force_open = (argc > 1 && !strcmp(argv[1], "--menu"));

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);

    int lock = open("/tmp/modmenu.lock", O_CREAT | O_RDWR, 0644);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) != 0)
        return 0;

    if (key_open() < 0) {
        fprintf(stderr, "modmenu: key socket: %s\n", strerror(errno));
        return 1;
    }

    FILE *pf = fopen("/tmp/modmenu.pid", "w");
    if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }

    struct fb fb;
    if (fb_open(&fb) != 0) {
        fprintf(stderr, "modmenu: /dev/fb0: %s\n", strerror(errno));
        return 1;
    }

    int nbuf = fb.var.yres_virtual / fb.var.yres;
    if (nbuf < 1) nbuf = 1;
    if (nbuf > 4) nbuf = 4;

    fprintf(stderr, "modmenu: daemon %dx%d bpp=%d buffers=%d alpha=%d/%d\n",
            fb.var.xres, fb.var.yres, fb.var.bits_per_pixel, nbuf,
            fb.var.transp.offset, fb.var.transp.length);

    uint64_t last_draw = 0, last_key = now_ms();

    if (force_open) {
        open_menu();
        back_grace_until = now_ms() + 2000;
        last_draw = 0;
    }

    while (running) {
        int k, f;

        /* Release the key grab shortly after the menu closes, so the trailing
         * packets of the closing BACK press do not reach the stock UI. */
        if (!menu_open && grab_on) {
            if (!grab_release_at)
                grab_release_at = now_ms() + 500;
            else if (now_ms() >= grab_release_at)
                grab_clear();
        }
        while (key_poll(&k, &f)) {
            if (!menu_open) {
                fprintf(stderr, "modmenu: closed ev %d/%d t=%llu\n",
                        k, f, (unsigned long long)now_ms());
                if (force_open) {
                    running = 0;
                    break;
                }
                if (k == KEY_BACK && f == 1 && now_ms() >= back_grace_until &&
                    !other_grab_active()) {
                    open_menu();
                    back_grace_until = now_ms() + 2000;
                    last_key = now_ms();
                    last_draw = 0;
                }
                continue;
            }
            last_key = now_ms();
            fprintf(stderr, "modmenu: ev %d/%d t=%llu open=%d\n",
                    k, f, (unsigned long long)last_key, menu_open);
            if (k == KEY_BACK && now_ms() < back_grace_until) {
                /* trailing press/release from the long-press that opened us */
            } else if (k == KEY_BACK && f == 1) {
                menu_open = 0;
                back_grace_until = now_ms() + 1500;
            } else {
                handle_key(k);
            }
            last_draw = 0;
        }
        if (!running)
            break;

        if (!menu_open) {
            if (saved_fb) {
                restore_fb(&fb);
                fprintf(stderr, "modmenu: close\n");
                if (force_open) {
                    running = 0;
                    break;
                }
            }
            usleep(20000);
            continue;
        }

        if (need_snapshot) {
            snapshot_fb(&fb);
            need_snapshot = 0;
            last_draw = 0;
        }
        if (now_ms() - last_key > 600000) {
            fprintf(stderr, "modmenu: idle timeout\n");
            menu_open = 0;
            continue;
        }
        if (last_draw == 0 || now_ms() - last_draw > 100) {
            draw_all(&fb, nbuf);
            last_draw = now_ms();
        }
        usleep(20000);
    }

    if (saved_fb) {
        restore_fb(&fb);
        menu_open = 0;
        fprintf(stderr, "modmenu: close\n");
    }

    munmap(fb.map, fb.maplen);
    close(fb.fd);
    close(lock);
    unlink_pidfiles();
    return 0;
}

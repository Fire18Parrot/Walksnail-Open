/*
 * modmenu - framebuffer mod menu for the Avatar HD Goggles V1.
 *
 * Opened by keymon when BACK is held for 10 s. It:
 *   - SIGSTOPs GlassesUI so the Qt UI stops repainting /dev/fb0,
 *   - draws a simple menu on /dev/fb0,
 *   - reads the same ADC key ladder as fpv_grd_service,
 *   - provides a plugin list (start/stop/restart via pluginctl),
 *   - provides a file browser under /record and /local and runs *.sh,
 *   - SIGCONTs GlassesUI on exit (including signal cleanup).
 *
 * Build (static):
 *   arm-linux-musleabihf-gcc -static -O2 -o modmenu modmenu.c
 *
 * Test without a framebuffer:
 *   modmenu --render out.ppm
 *   modmenu --list /record
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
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
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "font8x12.h"

#define ADC_BASE      0x60632000UL
#define ADC_MAP_SIZE  0x1000UL
#define REG_CTRL      0x018
#define REG_CHAN      0x038
#define REG_CFG       0x040
#define REG_MIRROR    0x800
#define REG_RESULT    0x810

#define KEY_NONE 8
#define KEY_UP 0
#define KEY_DOWN 1
#define KEY_MIDDLE 4
#define KEY_MATCH 5
#define KEY_BACK 7

#define MAX_ENTRIES 512
#define NAME_MAX_UI 220
#define PAGE_ITEMS 13

struct keyent { int key; uint32_t threshold; };
static const struct keyent keytab[] = {
    {6, 400}, {7, 600}, {0, 800}, {1, 1600},
    {3, 1200}, {2, 1000}, {4, 1400}, {5, 1800},
};

static volatile uint32_t *adc;
static volatile sig_atomic_t running = 1;
static pid_t ui_pid = -1;
static int ui_stopped = 0;

static void restore_ui(void)
{
    if (ui_stopped && ui_pid > 0)
        kill(ui_pid, SIGCONT);
    ui_stopped = 0;
    unlink("/tmp/modmenu.ui_pid");
    unlink("/tmp/modmenu.pid");
}

static void on_signal(int sig)
{
    (void)sig;
    running = 0;
    restore_ui();
    _exit(0);
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static uint32_t adc_raw(int channel)
{
    uint32_t v = adc[REG_CTRL / 4];
    if (v) {
        adc[REG_CTRL / 4] = v;
        adc[REG_MIRROR / 4] = v;
    }
    adc[REG_CFG / 4] = 0x8c;
    if ((adc[REG_CHAN / 4] & 0xff) != (uint32_t)channel)
        adc[REG_CHAN / 4] = (uint32_t)channel;
    uint32_t s = adc[REG_RESULT / 4];
    if (s < 0x73) {
        usleep(9000);
        s = adc[REG_RESULT / 4];
    }
    return s;
}

static uint32_t adc_scale(uint32_t raw)
{
    uint32_t r2 = raw * 0x708u;
    uint64_t prod = (uint64_t)r2 * 0x401005u;
    uint32_t hi = (uint32_t)(prod >> 32);
    r2 = (r2 - hi) >> 1;
    return (r2 + hi) >> 9;
}

static int key_from_value(uint32_t v)
{
    for (size_t i = 0; i < sizeof(keytab) / sizeof(keytab[0]); i++) {
        uint32_t th = keytab[i].threshold;
        if (v >= th - 100 && v < th + 100)
            return keytab[i].key;
    }
    return KEY_NONE;
}

/* ---------------------------------------------------------------- canvas */

struct canvas {
    unsigned char *pix;
    int w, h, stride, bpp;
    int r_off, r_len, g_off, g_len, b_off, b_len;
};

static uint32_t pack(struct canvas *c, uint32_t rgb)
{
    uint32_t r = (rgb >> 16) & 0xff, g = (rgb >> 8) & 0xff, b = rgb & 0xff;
    if (c->r_len && c->r_len < 8) r >>= (8 - c->r_len);
    if (c->g_len && c->g_len < 8) g >>= (8 - c->g_len);
    if (c->b_len && c->b_len < 8) b >>= (8 - c->b_len);
    return (r << c->r_off) | (g << c->g_off) | (b << c->b_off);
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

static int read_key(void)
{
    return key_from_value(adc_scale(adc_raw(6)));
}

static int poll_key(void)
{
    static int last = KEY_NONE;
    static int cand = KEY_NONE, stable = 0;
    int k = read_key();

    if (k == cand) {
        if (stable < 2) stable++;
    } else {
        cand = k;
        stable = 1;
    }
    if (stable < 2)
        return -1;
    if (cand != last) {
        last = cand;
        if (cand != KEY_NONE)
            return cand;
    }
    return -1;
}

static void wait_release(int max_ms)
{
    uint64_t end = now_ms() + max_ms;
    while (now_ms() < end) {
        if (read_key() == KEY_NONE)
            return;
        usleep(30000);
    }
}

/* ---------------------------------------------------------------- system */

static pid_t find_pid(const char *name)
{
    char cmd[128], buf[64];
    snprintf(cmd, sizeof(cmd), "pidof %s 2>/dev/null", name);
    FILE *f = popen(cmd, "r");
    if (!f) return -1;
    pid_t pid = -1;
    if (fgets(buf, sizeof(buf), f))
        pid = (pid_t)strtol(buf, NULL, 10);
    pclose(f);
    return pid;
}

static void stop_ui(void)
{
    ui_pid = find_pid("GlassesUI");
    if (ui_pid <= 0)
        return;
    if (kill(ui_pid, SIGSTOP) == 0) {
        ui_stopped = 1;
        FILE *f = fopen("/tmp/modmenu.ui_pid", "w");
        if (f) { fprintf(f, "%d\n", (int)ui_pid); fclose(f); }
        usleep(150000);
    }
}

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
        struct stat st;
        if (stat(full, &st) != 0)
            continue;
        struct entry *e = &app.entries[app.nentries++];
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        e->is_dir = S_ISDIR(st.st_mode);
        e->is_script = !e->is_dir && has_suffix(e->name, ".sh");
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
    draw_text(c, 20, 12, "OpenSnail MOD", 4, 0x7fe0ff);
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
        running = 0;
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
        if (app.page == PAGE_MAIN) { running = 0; return; }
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

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--render"))
        return render_ppm(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--list")) {
        snprintf(app.cwd, sizeof(app.cwd), "%s", argv[2]);
        if (load_dir(app.cwd) != 0) return 1;
        for (int i = 0; i < app.nentries; i++)
            printf("%s%s\n", app.entries[i].is_dir ? "D " : app.entries[i].is_script ? "S " : "  ",
                   app.entries[i].name);
        return 0;
    }

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    atexit(restore_ui);

    int lock = open("/tmp/modmenu.lock", O_CREAT | O_RDWR, 0644);
    if (lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) != 0)
        return 0;

    int mem = open("/dev/mem", O_RDWR | O_SYNC);
    if (mem < 0) {
        fprintf(stderr, "modmenu: /dev/mem: %s\n", strerror(errno));
        return 1;
    }
    void *m = mmap(NULL, ADC_MAP_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, mem, ADC_BASE);
    if (m == MAP_FAILED) {
        fprintf(stderr, "modmenu: mmap ADC: %s\n", strerror(errno));
        return 1;
    }
    adc = m;

    FILE *pf = fopen("/tmp/modmenu.pid", "w");
    if (pf) { fprintf(pf, "%d\n", (int)getpid()); fclose(pf); }

    /* Keep GlassesUI running: it owns the panel display stream. */

    struct fb fb;
    if (fb_open(&fb) != 0) {
        fprintf(stderr, "modmenu: /dev/fb0: %s\n", strerror(errno));
        return 1;
    }

    app.page = PAGE_MAIN;
    main_entries();
    app.sel = 0;
    app.top = 0;

    /* Do not let the still-held BACK key close the menu immediately. */
    wait_release(3000);

    int nbuf = fb.var.yres_virtual / fb.var.yres;
    if (nbuf < 1) nbuf = 1;
    if (nbuf > 3) nbuf = 3;
    int target = 0;
    unsigned int orig_yoff = fb.var.yoffset;
    uint64_t last_draw = 0, last_key = now_ms();

    while (running) {
        int k = poll_key();
        if (k >= 0) {
            last_key = now_ms();
            handle_key(k);
            last_draw = 0;
        }
        if (now_ms() - last_key > 600000) {
            fprintf(stderr, "modmenu: idle timeout\n");
            break;
        }
        /* Keep the panel stream alive even when the menu is static. */
        {
            static int flip = 0;
            struct fb_var_screeninfo pv = fb.var;
            pv.activate = FB_ACTIVATE_NOW;
            pv.yoffset = (flip++ & 1) ? fb.var.yres : 0;
            ioctl(fb.fd, FBIOPAN_DISPLAY, &pv);
        }
        if (last_draw == 0 || now_ms() - last_draw > 100) {
            for (int b = 0; b < nbuf; b++) {
                struct canvas c;
                canvas_from_fb(&c, &fb, b);
                draw_frame(&c);
            }
            msync(fb.map, fb.maplen, MS_SYNC);
            struct fb_var_screeninfo v = fb.var;
            v.yoffset = target * v.yres;
            v.activate = FB_ACTIVATE_NOW;
            if (ioctl(fb.fd, FBIOPAN_DISPLAY, &v) != 0)
                fprintf(stderr, "modmenu: FBIOPAN_DISPLAY: %s\n", strerror(errno));
            last_draw = now_ms();
        }
        usleep(40000);
    }

    struct fb_var_screeninfo v = fb.var;
    v.yoffset = orig_yoff;
    v.activate = FB_ACTIVATE_NOW;
    msync(fb.map, fb.maplen, MS_SYNC);
    ioctl(fb.fd, FBIOPAN_DISPLAY, &v);
    restore_ui();
    munmap(fb.map, fb.maplen);
    close(fb.fd);
    munmap(m, ADC_MAP_SIZE);
    close(mem);
    close(lock);
    unlink("/tmp/modmenu.pid");
    return 0;
}

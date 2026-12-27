/*
 * gxmenu — goggles-os on-screen menu as a real Qt 4 QWS window.
 *
 * The stock UI (GlassesUI) is a Qt 4.8 QWS server. gxmenu connects to it as a
 * client, so the server composites our window above its own: no fighting over
 * /dev/fb0 pixels, no flicker, the stock fonts, window opacity.
 *
 * Same job as the Walksnail-Open modmenu (plugins, file browser, .sh runner),
 * same key transport: keys are sniffed from fpv_grd_service's loopback UDP
 * packets (40 key flag -> 127.0.0.1:6222), or read from the keyshim mirror
 * (127.0.0.1:6223) when the shim is loaded; while the menu is open the shim
 * swallows them (/tmp/keygrab) so GlassesUI does not react underneath.
 *
 *   gxmenu [--open] [--exit-on-close] [--demo] [--style teal|dark|hud]
 *
 * Env: GXMENU_TRIGGER (default up-long), GXMENU_STYLE (default teal),
 *      GXOS_PLUGINS (default /local/plugins), GXOS_PLUGINCTL.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "qt4abi.h"

/* ------------------------------------------------------------------ keys */

#define KEY_UP 0
#define KEY_DOWN 1
#define KEY_MIDDLE 4
#define KEY_RECORD 6
#define KEY_BACK 7
#define KEY_MAGIC 0x40
#define KEY_UDP_PORT 6222
#define KEY_MIRROR_PORT 6223
#define GRAB_FILE "/tmp/keygrab"
#define RESERVE_FILE "/tmp/keyreserve" /* keyshim: our open gesture never reaches GlassesUI */

static volatile sig_atomic_t running = 1;
static void on_signal(int) { running = 0; }

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int key_fd = -1, shim_fd = -1, shim_seen = 0;
static int last_k = -1, last_f = -1;
static uint64_t last_k_ms;

static void set_nonblock(int s)
{
    int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0) fcntl(s, F_SETFL, fl | O_NONBLOCK);
}

static void keys_open(void)
{
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s >= 0) {
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
        struct sockaddr_in a;
        memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET;
        a.sin_port = htons(KEY_MIRROR_PORT);
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (bind(s, (struct sockaddr *)&a, sizeof(a)) == 0) { set_nonblock(s); shim_fd = s; }
        else close(s);
    }
    s = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (s < 0) return;
    struct sockaddr_ll sa;
    memset(&sa, 0, sizeof(sa));
    sa.sll_family = AF_PACKET;
    sa.sll_protocol = htons(ETH_P_ALL);
    sa.sll_ifindex = if_nametoindex("lo");
    if (!sa.sll_ifindex || bind(s, (struct sockaddr *)&sa, sizeof(sa)) < 0) { close(s); return; }
    /* only IPv4/UDP to port 6222: keeps the loopback video stream out of userspace */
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
    struct sock_fprog prog;
    prog.len = sizeof(code) / sizeof(code[0]);
    prog.filter = code;
    setsockopt(s, SOL_SOCKET, SO_ATTACH_FILTER, &prog, sizeof(prog));
    set_nonblock(s);
    key_fd = s;
}

static int accept_key(int k, int f, int *key, int *flag)
{
    uint64_t t = now_ms();
    /* loopback shows every packet twice (out + in): fold copies within 60 ms */
    if (k == last_k && f == last_f && t - last_k_ms < 60) return 0;
    last_k = k; last_f = f; last_k_ms = t;
    *key = k; *flag = f;
    return 1;
}

static int key_poll(int *key, int *flag)
{
    unsigned char buf[2048];
    for (;;) {
        ssize_t n;
        if (shim_fd >= 0 && (n = recv(shim_fd, buf, sizeof(buf), 0)) > 0) {
            if (n < 3 || buf[0] != KEY_MAGIC) continue;
            shim_seen = 1;
            if (accept_key(buf[1], buf[2], key, flag)) return 1;
            continue;
        }
        struct sockaddr_ll from;
        socklen_t fl = sizeof(from);
        if (key_fd < 0 || (n = recvfrom(key_fd, buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl)) <= 0) return 0;
        if (shim_seen) continue; /* shim live: the sniffed copy is a duplicate */
        /* loopback shows each datagram twice; keep only the incoming copy. Under load
         * the two copies can arrive >60 ms apart and were counted as two presses. */
        if (from.sll_pkttype == PACKET_OUTGOING) continue;
        if (n < 14 + 20 + 8 + 3 || ((buf[12] << 8) | buf[13]) != 0x0800 || buf[14 + 9] != 17) continue;
        int ihl = (buf[14] & 15) * 4;
        unsigned char *udp = buf + 14 + ihl;
        if ((udp - buf) + 8 + 3 > n || ((udp[2] << 8) | udp[3]) != KEY_UDP_PORT) continue;
        unsigned char *pl = udp + 8;
        if (n - (pl - buf) < 3 || pl[0] != KEY_MAGIC) continue;
        if (accept_key(pl[1], pl[2], key, flag)) return 1;
    }
}

/* Key grab for the keyshim: while /tmp/keygrab holds our PID the shim swallows keys. */
static int grab_on = 0;
static void grab_set(void)
{
    FILE *f = fopen(GRAB_FILE, "w");
    if (f) { fprintf(f, "%d\n", (int)getpid()); fclose(f); grab_on = 1; }
}
static void grab_clear(void)
{
    if (grab_on) unlink(GRAB_FILE);
    grab_on = 0;
}

/* ------------------------------------------------------------- trigger */

static int trig_key = KEY_UP, trig_flag = 1;

static int parse_trigger(const char *s)
{
    static const struct { const char *n; int k; } names[] = {
        { "up", KEY_UP }, { "down", KEY_DOWN }, { "middle", KEY_MIDDLE },
        { "record", KEY_RECORD }, { "back", KEY_BACK },
    };
    if (!s || !*s) return 0;
    const char *dash = strchr(s, '-');
    if (!dash) return -1;
    size_t n = (size_t)(dash - s);
    int key = -1;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (strlen(names[i].n) == n && !strncasecmp(s, names[i].n, n)) key = names[i].k;
    int flag;
    if (!strcasecmp(dash + 1, "long")) flag = 1;
    else if (!strcasecmp(dash + 1, "short")) flag = 0;
    else return -1;
    if (key < 0 || (flag == 0 && key != KEY_RECORD)) return -1;
    trig_key = key;
    trig_flag = flag;
    return 0;
}

/* --------------------------------------------------------------- styles */

struct style {
    const char *name;
    int x, y, w, h;          /* window geometry (1920x1080 panel) */
    float opacity;
    unsigned bg, fg, dim;    /* 0xRRGGBB */
    unsigned head_bg, head_fg, accent;
    unsigned sel_bg, sel_fg;
    int title_px, row_px, small_px, row_pad, rows;
};

static const struct style styles[] = {
    /* teal: matches the stock Walksnail UI palette, left panel */
    { "teal", 70, 110, 760, 860, 0.94f,
      0x08262a, 0xdff9f9, 0x7fb9bb, 0x00a7a7, 0x032326, 0x35f2f2,
      0x19e0e0, 0x032326, 40, 34, 24, 16, 9 },
    /* dark: neutral card, centered */
    { "dark", 510, 120, 900, 820, 1.0f,
      0x15171c, 0xf2f4f7, 0x8a93a3, 0x15171c, 0xffffff, 0x7fd3ff,
      0x263241, 0xffffff, 44, 34, 24, 18, 9 },
    /* hud: compact, see-through, top-left */
    { "hud", 50, 60, 600, 640, 0.80f,
      0x000000, 0xffffff, 0xa0a0a0, 0x000000, 0xffffff, 0xffd84d,
      0xffd84d, 0x000000, 30, 26, 20, 10, 10 },
};
static const struct style *st = &styles[0];

/* ----------------------------------------------------------------- state */

enum page { P_MAIN, P_PLUGINS, P_PLUGIN_ACT, P_FILES, P_MSG, P_SYSTEM };

#define MAX_ENTRIES 512
struct entry {
    char name[200];
    char badge[48];
    int is_dir, is_script;
};

static struct {
    enum page page, ret;
    int sel, top, act_sel;
    char cwd[512], msg[512], plugin_id[128];
    struct entry e[MAX_ENTRIES];
    int n;
} app;

static int demo = 0;
static const char *plugins_dir = "/local/plugins";
static char pluginctl[256];

static int has_suffix(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcasecmp(s + a - b, suf);
}

static void show_msg(const char *t)
{
    snprintf(app.msg, sizeof(app.msg), "%s", t);
    app.ret = app.page;
    app.page = P_MSG;
}

static void add_entry(const char *name, const char *badge, int is_dir, int is_script)
{
    if (app.n >= MAX_ENTRIES) return;
    struct entry *e = &app.e[app.n++];
    snprintf(e->name, sizeof(e->name), "%s", name);
    snprintf(e->badge, sizeof(e->badge), "%s", badge ? badge : "");
    e->is_dir = is_dir;
    e->is_script = is_script;
}

static int count_plugins(void)
{
    DIR *d = opendir(plugins_dir);
    if (!d) return -1;
    int c = 0;
    struct dirent *de;
    char conf[512];
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        snprintf(conf, sizeof(conf), "%s/%s/plugin.conf", plugins_dir, de->d_name);
        if (access(conf, R_OK) == 0) c++;
    }
    closedir(d);
    return c;
}

static int sd_mounted(void)
{
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), f))
        if (strstr(line, " /record ")) found = 1;
    fclose(f);
    return found;
}

static void load_main(void)
{
    app.page = P_MAIN;
    app.n = 0;
    char b[48];
    int np = demo ? 3 : count_plugins();
    if (np < 0) snprintf(b, sizeof(b), "none");
    else snprintf(b, sizeof(b), "%d", np);
    add_entry("Plugins", b, 1, 0);
    add_entry("Files  /local", "", 1, 0);
    add_entry("Files  SD card", (demo || sd_mounted()) ? "" : "no SD", 1, 0);
    add_entry("System", "", 1, 0);
    add_entry("Close menu", "", 0, 0);
    app.sel = app.top = 0;
}

static void load_plugins(void)
{
    app.page = P_PLUGINS;
    app.n = 0;
    app.sel = app.top = 0;
    if (demo) {
        add_entry("osd-stream", "running", 1, 0);
        add_entry("link-logger", "stopped", 1, 0);
        add_entry("hello", "running", 1, 0);
        return;
    }
    char cmd[400];
    snprintf(cmd, sizeof(cmd), "%s list 2>/dev/null", pluginctl);
    FILE *p = access(pluginctl, X_OK) == 0 ? popen(cmd, "r") : NULL;
    if (!p) { show_msg("No plugin runtime installed yet."); return; }
    char line[512];
    int first = 1;
    while (fgets(line, sizeof(line), p)) {
        if (first) { first = 0; continue; } /* header */
        char id[128], state[48];
        if (sscanf(line, "%127s %47s", id, state) == 2) add_entry(id, state, 1, 0);
    }
    pclose(p);
    if (app.n == 0) show_msg("No plugins installed.");
}

static void load_dir(const char *path)
{
    DIR *d = opendir(path);
    if (!d) {
        char b[600];
        snprintf(b, sizeof(b), "Cannot open %s:\n%s", path, strerror(errno));
        show_msg(b);
        return;
    }
    app.page = P_FILES;
    snprintf(app.cwd, sizeof(app.cwd), "%s", path);
    app.n = 0;
    if (strcmp(path, "/")) add_entry("..", "", 1, 0);
    struct dirent *de;
    while ((de = readdir(d)) && app.n < MAX_ENTRIES) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char full[768];
        snprintf(full, sizeof(full), "%s/%s", path, de->d_name);
        int is_dir = de->d_type == DT_DIR;
        if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
            DIR *pr = opendir(full);
            if (pr) { is_dir = 1; closedir(pr); }
        }
        add_entry(de->d_name, is_dir ? "" : (has_suffix(de->d_name, ".sh") ? "run" : ""), is_dir,
                  !is_dir && has_suffix(de->d_name, ".sh"));
    }
    closedir(d);
    int start = (app.n && !strcmp(app.e[0].name, "..")) ? 1 : 0;
    for (int i = start + 1; i < app.n; i++) { /* dirs first, then name */
        struct entry k = app.e[i];
        int j = i - 1;
        while (j >= start) {
            struct entry *a = &app.e[j];
            int before = a->is_dir != k.is_dir ? a->is_dir : strcasecmp(a->name, k.name) <= 0;
            if (before) break;
            app.e[j + 1] = app.e[j];
            j--;
        }
        app.e[j + 1] = k;
    }
    app.sel = app.top = 0;
}

static void read_first_line(const char *path, char *out, size_t n)
{
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)n, f)) out[strcspn(out, "\n")] = 0;
    fclose(f);
}

static void load_system(void)
{
    app.page = P_SYSTEM;
    app.n = 0;
    app.sel = app.top = 0;
    char b[128], v[128];
    read_first_line("/proc/sys/kernel/hostname", v, sizeof(v));
    add_entry("Host", v, 0, 0);
    {
        FILE *p = popen("grep -h gSDK_VERSION /etc/*version* /local/*version* 2>/dev/null | head -n 1 | cut -d= -f2", "r");
        v[0] = 0;
        if (p) { if (fgets(v, sizeof(v), p)) v[strcspn(v, "\n")] = 0; pclose(p); }
        add_entry("Firmware", v[0] ? v : "?", 0, 0);
    }
    read_first_line("/proc/uptime", v, sizeof(v));
    snprintf(b, sizeof(b), "%d min", atoi(v) / 60);
    add_entry("Uptime", b, 0, 0);
    struct statvfs s;
    if (statvfs("/local", &s) == 0) {
        snprintf(b, sizeof(b), "%lu KB free", (unsigned long)((unsigned long long)s.f_bavail * s.f_frsize / 1024));
        add_entry("/local", b, 0, 0);
    }
    if (statvfs("/tmp", &s) == 0) {
        snprintf(b, sizeof(b), "%lu MB free", (unsigned long)((unsigned long long)s.f_bavail * s.f_frsize / 1048576));
        add_entry("RAM (/tmp)", b, 0, 0);
    }
    add_entry("Key source", shim_seen ? "keyshim" : "sniff", 0, 0);
}

/* ------------------------------------------------------------- actions */

static void shell_quote(const char *s, char *out, size_t sz)
{
    size_t o = 0;
    out[o++] = '\'';
    for (; *s && o + 5 < sz; s++) {
        if (*s == '\'') { memcpy(out + o, "'\\''", 4); o += 4; }
        else out[o++] = *s;
    }
    out[o++] = '\'';
    out[o] = 0;
}

static int script_blocked(const char *dir)
{
    /* never re-run the stock boot/init scripts: run.sh relaunches the whole stack */
    return !strncmp(dir, "/local/shell", 12) || !strncmp(dir, "/etc", 4) ||
           !strncmp(dir, "/usrdata/shell", 14);
}

static void run_script(const struct entry *e)
{
    if (script_blocked(app.cwd)) { show_msg("Blocked: stock boot scripts\ncannot be run from the menu."); return; }
    char qd[600], qn[300], log[700], ql[800], cmd[2000];
    snprintf(log, sizeof(log), "%s/gxmenu-%s.log", sd_mounted() ? "/record" : "/tmp", e->name);
    shell_quote(app.cwd, qd, sizeof(qd));
    shell_quote(e->name, qn, sizeof(qn));
    shell_quote(log, ql, sizeof(ql));
    snprintf(cmd, sizeof(cmd), "cd %s && sh %s </dev/null >%s 2>&1 &", qd, qn, ql);
    int rc = system(cmd);
    char b[900];
    snprintf(b, sizeof(b), "Started %s (rc=%d)\nLog: %s", e->name, rc, log);
    show_msg(b);
}

static const char *acts[] = { "Start", "Stop", "Restart", "Back" };

static void plugin_action(int a)
{
    if (a == 3) { load_plugins(); return; }
    static const char *verbs[] = { "start", "stop", "restart" };
    char qid[300], cmd[700];
    shell_quote(app.plugin_id, qid, sizeof(qid));
    snprintf(cmd, sizeof(cmd), "%s %s %s >/dev/null 2>&1", pluginctl, verbs[a], qid);
    int rc = demo ? 0 : system(cmd);
    char b[300];
    snprintf(b, sizeof(b), "%s %s: %s", acts[a], app.plugin_id,
             rc == 0 ? "OK" : "failed (see pluginctl logs)");
    app.page = P_PLUGINS;
    show_msg(b);
    app.ret = P_PLUGINS;
}

static int menu_open = 0;

static void go_back(void)
{
    switch (app.page) {
    case P_MAIN: menu_open = 0; break;
    case P_PLUGIN_ACT: load_plugins(); break;
    case P_MSG:
        if (app.ret == P_PLUGINS) load_plugins();
        else if (app.ret == P_FILES) load_dir(app.cwd);
        else load_main();
        break;
    case P_FILES:
        if (strcmp(app.cwd, "/local") && strcmp(app.cwd, "/record") && strcmp(app.cwd, "/")) {
            char *s = strrchr(app.cwd, '/');
            if (s && s != app.cwd) *s = 0; else snprintf(app.cwd, sizeof(app.cwd), "/");
            load_dir(app.cwd);
        } else {
            load_main();
        }
        break;
    default: load_main(); break;
    }
}

static void handle_key(int k)
{
    if (k == KEY_BACK) { go_back(); return; }
    if (app.page == P_MSG) { if (k == KEY_MIDDLE) go_back(); return; }
    if (app.page == P_PLUGIN_ACT) {
        if (k == KEY_UP) app.act_sel = (app.act_sel + 3) % 4;
        else if (k == KEY_DOWN) app.act_sel = (app.act_sel + 1) % 4;
        else if (k == KEY_MIDDLE) plugin_action(app.act_sel);
        return;
    }
    if (k == KEY_UP && app.n) app.sel = (app.sel + app.n - 1) % app.n;
    else if (k == KEY_DOWN && app.n) app.sel = (app.sel + 1) % app.n;
    else if (k == KEY_MIDDLE && app.n) {
        struct entry *e = &app.e[app.sel];
        switch (app.page) {
        case P_MAIN:
            if (app.sel == 0) load_plugins();
            else if (app.sel == 1) load_dir("/local");
            else if (app.sel == 2) { if (demo || sd_mounted()) load_dir("/record"); else show_msg("No SD card inserted."); }
            else if (app.sel == 3) load_system();
            else menu_open = 0;
            break;
        case P_PLUGINS:
            snprintf(app.plugin_id, sizeof(app.plugin_id), "%s", e->name);
            app.page = P_PLUGIN_ACT;
            app.act_sel = 0;
            break;
        case P_FILES:
            if (e->is_dir) {
                char nw[768];
                if (!strcmp(e->name, "..")) { go_back(); break; }
                snprintf(nw, sizeof(nw), "%s/%s", strcmp(app.cwd, "/") ? app.cwd : "", e->name);
                load_dir(nw);
            } else if (e->is_script) {
                run_script(e);
            } else {
                show_msg("Only .sh scripts can be run.");
            }
            break;
        default: break;
        }
    }
    if (app.sel < app.top) app.top = app.sel;
    if (app.sel >= app.top + st->rows) app.top = app.sel - st->rows + 1;
}

/* -------------------------------------------------------------- render */

struct sbuf { char *p; size_t n, cap; };

static void sb_add(struct sbuf *b, const char *fmt, ...)
{
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int r = vsnprintf(b->p + b->n, b->cap - b->n, fmt, ap);
        va_end(ap);
        if (r >= 0 && (size_t)r < b->cap - b->n) { b->n += r; return; }
        b->cap = b->cap * 2 + (r > 0 ? r : 0) + 64;
        b->p = (char *)realloc(b->p, b->cap);
        if (!b->p) abort();
    }
}

static void sb_esc(struct sbuf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == '<') sb_add(b, "&lt;");
        else if (*s == '>') sb_add(b, "&gt;");
        else if (*s == '&') sb_add(b, "&amp;");
        else if (*s == '\n') sb_add(b, "<br>");
        else sb_add(b, "%c", *s);
    }
}

static const char *page_title(void)
{
    switch (app.page) {
    case P_MAIN: return "Menu";
    case P_PLUGINS: return "Plugins";
    case P_PLUGIN_ACT: return app.plugin_id;
    case P_FILES: return app.cwd;
    case P_MSG: return "Info";
    case P_SYSTEM: return "System";
    }
    return "";
}

static void row(struct sbuf *b, const char *label, const char *badge, int selected, int dim)
{
    unsigned bg = selected ? st->sel_bg : st->bg;
    unsigned fg = selected ? st->sel_fg : (dim ? st->dim : st->fg);
    unsigned bfg = selected ? st->sel_fg : st->accent;
    /* no <b>: the stock font has no bold face and Qt falls back to another family */
    sb_add(b, "<tr><td bgcolor=\"#%06x\" valign=\"middle\"><span style=\"font-size:%dpx; color:#%06x;\">",
           bg, st->row_px, fg);
    sb_esc(b, label);
    sb_add(b, "</span></td><td bgcolor=\"#%06x\" align=\"right\" valign=\"middle\"><span style=\"font-size:%dpx; color:#%06x;\">",
           bg, st->small_px, bfg);
    sb_esc(b, badge ? badge : "");
    sb_add(b, "</span></td></tr>");
}

static char *render(void)
{
    struct sbuf b = { (char *)malloc(8192), 0, 8192 };
    /* header */
    sb_add(&b, "<table width=\"100%%\" cellspacing=\"0\" cellpadding=\"%d\" bgcolor=\"#%06x\"><tr><td>"
               "<span style=\"font-size:%dpx; color:#%06x;\"><b>goggles-os</b></span>"
               "&nbsp;&nbsp;<span style=\"font-size:%dpx; color:#%06x;\">",
           st->row_pad + 4, st->head_bg, st->title_px, st->head_fg, st->small_px + 4,
           st->head_bg == st->bg ? st->accent : st->head_fg);
    sb_esc(&b, page_title());
    sb_add(&b, "</span></td></tr></table>");
    /* accent rule */
    sb_add(&b, "<table width=\"100%%\" cellspacing=\"0\" cellpadding=\"0\"><tr><td bgcolor=\"#%06x\" height=\"4\"></td></tr></table>",
           st->accent);
    /* body */
    sb_add(&b, "<table width=\"100%%\" cellspacing=\"0\" cellpadding=\"%d\" bgcolor=\"#%06x\">", st->row_pad, st->bg);
    if (app.page == P_MSG) {
        sb_add(&b, "<tr><td><span style=\"font-size:%dpx; color:#%06x;\">", st->row_px, st->fg);
        sb_esc(&b, app.msg);
        sb_add(&b, "</span></td></tr>");
        row(&b, "OK", "", 1, 0);
    } else if (app.page == P_PLUGIN_ACT) {
        for (int i = 0; i < 4; i++) row(&b, acts[i], "", i == app.act_sel, 0);
    } else {
        if (app.n == 0) row(&b, "(empty)", "", 0, 1);
        int end = app.top + st->rows;
        if (end > app.n) end = app.n;
        for (int i = app.top; i < end; i++) {
            const struct entry *e = &app.e[i];
            char label[260];
            snprintf(label, sizeof(label), "%s%s", e->name, app.page == P_FILES && e->is_dir && strcmp(e->name, "..") ? "/" : "");
            row(&b, label, e->badge, i == app.sel && app.page != P_SYSTEM, app.page == P_SYSTEM);
        }
        if (app.n > st->rows) {
            char more[64];
            snprintf(more, sizeof(more), "%d / %d", app.sel + 1, app.n);
            row(&b, "", more, 0, 1);
        }
    }
    sb_add(&b, "</table>");
    /* footer */
    const char *tk = trig_key == KEY_UP ? "UP" : trig_key == KEY_MIDDLE ? "OK" : trig_key == KEY_DOWN ? "DOWN"
                   : trig_key == KEY_RECORD ? "REC" : "BACK";
    sb_add(&b, "<table width=\"100%%\" cellspacing=\"0\" cellpadding=\"%d\"><tr><td>"
               "<span style=\"font-size:%dpx; color:#%06x;\">UP/DOWN move &middot; OK select &middot; BACK return &middot; hold %s close</span>"
               "</td></tr></table>",
           st->row_pad, st->small_px, st->dim, tk);
    return b.p;
}

/* ---------------------------------------------------------------- main */

int main(int argc, char **argv)
{
    int force_open = 0, exit_on_close = 0;
    const char *style_name = getenv("GXMENU_STYLE");
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--open")) force_open = 1;
        else if (!strcmp(argv[i], "--exit-on-close")) exit_on_close = 1;
        else if (!strcmp(argv[i], "--demo")) demo = 1;
        else if (!strcmp(argv[i], "--style") && i + 1 < argc) style_name = argv[++i];
        else if (!strcmp(argv[i], "--version")) { printf("gxmenu 0.1\n"); return 0; }
    }
    if (style_name)
        for (size_t i = 0; i < sizeof(styles) / sizeof(styles[0]); i++)
            if (!strcmp(styles[i].name, style_name)) st = &styles[i];
    const char *ts = getenv("GXMENU_TRIGGER");
    if (parse_trigger(ts) < 0) fprintf(stderr, "gxmenu: invalid GXMENU_TRIGGER '%s', using up-long\n", ts);
    if (getenv("GXOS_PLUGINS")) plugins_dir = getenv("GXOS_PLUGINS");
    snprintf(pluginctl, sizeof(pluginctl), "%s", getenv("GXOS_PLUGINCTL") ? getenv("GXOS_PLUGINCTL") : "");
    if (!pluginctl[0]) snprintf(pluginctl, sizeof(pluginctl), "%s/pluginctl", plugins_dir);

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);

    keys_open();
    {   /* reserve the open gesture in the keyshim (no-op without the shim) */
        FILE *rf = fopen(RESERVE_FILE, "w");
        if (rf) { fprintf(rf, "%d %d %d\n", (int)getpid(), trig_key, trig_flag); fclose(rf); }
    }
    if (key_fd < 0 && shim_fd < 0) fprintf(stderr, "gxmenu: no key source (need root)\n");

    int qargc = 1;
    char *qargv[] = { argv[0], 0 };
    QApplication qapp(qargc, qargv, QT_VERSION_487); /* no -qws: client of GlassesUI */

    QLabel win(QString::fromUtf8("", -1), 0, QFlags<Qt::WindowType>(GX_WINDOW_FLAGS));
    win.setTextFormat(Qt::RichText);
    win.setMargin(0);
    win.setAlignment(QFlags<Qt::AlignmentFlag>(0x0001 | 0x0020)); /* left | top */
    {
        QColor fg(0xff000000u | st->fg), bg(0xff000000u | st->bg);
        QPalette pal(fg, bg);
        win.setPalette(pal);
    }
    win.setAutoFillBackground(true);
    if (st->opacity < 0.999f) win.setWindowOpacity(st->opacity);
    QRect r = { st->x, st->y, st->x + st->w - 1, st->y + st->h - 1 };
    win.setGeometry(r);
    fprintf(stderr, "gxmenu: ready style=%s trigger=%d/%d demo=%d\n", st->name, trig_key, trig_flag, demo);

    int shown = 0, dirty = 1;
    uint64_t grace_until = 0, last_input = now_ms(), release_grab_at = 0;
    if (force_open) { menu_open = 1; load_main(); grab_set(); grace_until = now_ms() + 700; }

    while (running) {
        struct pollfd pf[2];
        int npf = 0;
        if (shim_fd >= 0) { pf[npf].fd = shim_fd; pf[npf++].events = POLLIN; }
        if (key_fd >= 0) { pf[npf].fd = key_fd; pf[npf++].events = POLLIN; }
        poll(pf, npf, 30);

        int k, f;
        while (key_poll(&k, &f)) {
            uint64_t t = now_ms();
            if (!menu_open) {
                if (k == trig_key && f == trig_flag && t >= grace_until) {
                    menu_open = 1;
                    load_main();
                    grab_set();
                    release_grab_at = 0;
                    grace_until = t + 700;
                    last_input = t;
                    dirty = 1;
                    fprintf(stderr, "gxmenu: open\n");
                }
                continue;
            }
            last_input = t;
            if (k == trig_key && t < grace_until) continue; /* tail of the opening gesture */
            if ((k == trig_key && f == trig_flag) || (k == KEY_BACK && f == 1)) {
                menu_open = 0;
                grace_until = t + 700;
            } else if (f == 0 || k != trig_key) {
                handle_key(k);
            }
            dirty = 1;
        }

        if (menu_open && now_ms() - last_input > 600000) { menu_open = 0; fprintf(stderr, "gxmenu: idle close\n"); }

        if (menu_open && dirty) {
            char *html = render();
            win.setText(QString::fromUtf8(html, -1));
            free(html);
            if (!shown) { win.setVisible(true); win.raise(); shown = 1; }
            dirty = 0;
        }
        if (!menu_open && shown) {
            win.setVisible(false);
            shown = 0;
            release_grab_at = now_ms() + 500; /* let the closing press drain before the UI gets keys back */
            fprintf(stderr, "gxmenu: close\n");
            if (exit_on_close) running = 0;
        }
        if (grab_on && !menu_open && release_grab_at && now_ms() >= release_grab_at) { grab_clear(); release_grab_at = 0; }

        QCoreApplication::processEvents(QFlags<QEventLoop::ProcessEventsFlag>(0));
    }

    if (shown) win.setVisible(false);
    QCoreApplication::processEvents(QFlags<QEventLoop::ProcessEventsFlag>(0));
    grab_clear();
    unlink(RESERVE_FILE);
    fprintf(stderr, "gxmenu: exit\n");
    /* Leave WITHOUT running the Qt/QWS client teardown: on this firmware it fails
     * (QWSLock EINVAL, then free() abort and a spinning process). The server drops
     * a client's windows by itself when its socket closes. */
    _exit(0);
}

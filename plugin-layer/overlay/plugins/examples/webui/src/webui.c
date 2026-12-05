#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

static const char *RECORD = "/record";
static const char *LOCAL = "/local";
static const char *PLUGINS = "/local/plugins";
static const char *PLUGINCTL = "/local/plugins/pluginctl";
static const char *RUNDIR = "/local/run/plugins";
static const char *STATEDIR = "/local/plugins/.state";
static int PORT = 8080;

static void env_init(void)
{
    if (getenv("WEBUI_RECORD")) RECORD = getenv("WEBUI_RECORD");
    if (getenv("WEBUI_LOCAL")) LOCAL = getenv("WEBUI_LOCAL");
    if (getenv("WEBUI_PLUGINS")) PLUGINS = getenv("WEBUI_PLUGINS");
    if (getenv("WEBUI_PLUGINCTL")) PLUGINCTL = getenv("WEBUI_PLUGINCTL");
    if (getenv("WEBUI_RUN_DIR")) RUNDIR = getenv("WEBUI_RUN_DIR");
    if (getenv("WEBUI_STATE_DIR")) STATEDIR = getenv("WEBUI_STATE_DIR");
    if (getenv("WEBUI_PORT")) PORT = atoi(getenv("WEBUI_PORT"));
    if (PORT <= 0) PORT = 8080;
}

static void esc(FILE *f, const char *s)
{
    for (; s && *s; s++) {
        switch (*s) {
        case '&': fputs("&amp;", f); break;
        case '<': fputs("&lt;", f); break;
        case '>': fputs("&gt;", f); break;
        case '"': fputs("&quot;", f); break;
        case '\'': fputs("&#39;", f); break;
        default: fputc(*s, f);
        }
    }
}

static void urlenc(FILE *f, const char *s)
{
    static const char h[] = "0123456789ABCDEF";
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-')
            fputc(c, f);
        else {
            fputc('%', f); fputc(h[c >> 4], f); fputc(h[c & 15], f);
        }
    }
}

static void urldec(char *s)
{
    char *o = s;
    while (*s) {
        if (*s == '+') { *o++ = ' '; s++; }
        else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            int v = 0;
            for (int i = 1; i <= 2; i++) {
                char c = s[i]; v <<= 4;
                v |= (c >= '0' && c <= '9') ? c - '0' : (tolower((unsigned char)c) - 'a' + 10);
            }
            *o++ = (char)v; s += 3;
        } else *o++ = *s++;
    }
    *o = 0;
}

static void get_param(const char *q, const char *key, char *out, size_t n)
{
    out[0] = 0;
    if (!q) return;
    size_t kl = strlen(key);
    const char *p = q;
    while (p && *p) {
        const char *amp = strchr(p, '&');
        size_t len = amp ? (size_t)(amp - p) : strlen(p);
        if (len > kl && !strncmp(p, key, kl) && p[kl] == '=') {
            size_t vlen = len - kl - 1;
            if (vlen >= n) vlen = n - 1;
            memcpy(out, p + kl + 1, vlen); out[vlen] = 0; urldec(out);
            return;
        }
        p = amp ? amp + 1 : NULL;
    }
}

static int safe_id(const char *s)
{
    if (!s || !*s) return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '.' && *s != '_' && *s != '-') return 0;
    return 1;
}

static int ends_with(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcasecmp(s + a - b, suf);
}

static int under(const char *p, const char *root)
{
    size_t n = strlen(root);
    return !strncmp(p, root, n) && (p[n] == 0 || p[n] == '/');
}

static int safe_path(const char *p)
{
    if (!p || p[0] != '/') return 0;
    if (strstr(p, "..") || strchr(p, '\'')) return 0;
    if (under(p, RECORD) || under(p, LOCAL)) return 1;
    if (!strncmp(p, "/tmp/webui-", 11)) return 1;
    return 0;
}

static void script_log(const char *script, char *out, size_t n)
{
    const char *base = strrchr(script, '/');
    base = base ? base + 1 : script;
    const char *dir = access(RECORD, W_OK) == 0 ? RECORD : "/tmp";
    snprintf(out, n, "%s/webui-%s.log", dir, base);
}

static void header(FILE *f, const char *title)
{
    fputs("<!doctype html><html><head><meta charset='utf-8'>"
          "<meta name='viewport' content='width=device-width,initial-scale=1'>"
          "<title>", f); esc(f, title); fputs("</title><style>"
          "body{font:14px system-ui,sans-serif;background:#0d141c;color:#d9e2ec;margin:0}"
          "header{background:#17273a;padding:12px 18px;font-size:18px;color:#7fe0ff}"
          "nav a{color:#9fd0ff;margin-right:14px;text-decoration:none}"
          "main{padding:18px;max-width:1100px}"
          "table{border-collapse:collapse;width:100%}td,th{padding:6px 8px;border-bottom:1px solid #23364a;text-align:left}"
          "a{color:#8fd0ff}button{background:#1f4f74;color:#fff;border:0;padding:5px 9px;border-radius:4px;cursor:pointer}"
          "pre{background:#101c28;padding:12px;overflow:auto;border:1px solid #23364a;max-height:60vh}"
          ".muted{color:#8296aa}.ok{color:#7bd88f}.bad{color:#ff8a8a}</style></head><body>"
          "<header>Walksnail-Open mod menu</header><main><nav>"
          "<a href='/'>Home</a><a href='/files?path=/record'>/record</a>"
          "<a href='/files?path=/local'>/local</a></nav><h2>", f);
    esc(f, title);
    fputs("</h2>", f);
}

static void footer(FILE *f) { fputs("</main></body></html>", f); }

static void plugin_rows(FILE *f)
{
    DIR *d = opendir(PLUGINS);
    fputs("<table><tr><th>Plugin</th><th>Version</th><th>State</th><th>Auto</th><th>Actions</th></tr>", f);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (de->d_name[0] == '.' || !safe_id(de->d_name)) continue;
            char conf[512]; snprintf(conf, sizeof(conf), "%s/%s/plugin.conf", PLUGINS, de->d_name);
            FILE *cf = fopen(conf, "r");
            if (!cf) continue;
            char name[128] = "", ver[64] = "", line[256];
            while (fgets(line, sizeof(line), cf)) {
                if (!strncmp(line, "name=", 5)) { snprintf(name, sizeof(name), "%s", line + 5); name[strcspn(name, "\r\n")] = 0; }
                if (!strncmp(line, "version=", 8)) { snprintf(ver, sizeof(ver), "%s", line + 8); ver[strcspn(ver, "\r\n")] = 0; }
            }
            fclose(cf);
            char stf[512], st[64] = "unknown";
            snprintf(stf, sizeof(stf), "%s/%s.status", RUNDIR, de->d_name);
            FILE *sf = fopen(stf, "r");
            if (sf) { if (fgets(st, sizeof(st), sf)) st[strcspn(st, "\r\n")] = 0; fclose(sf); }
            char enf[512];
            snprintf(enf, sizeof(enf), "%s/%s.enabled", STATEDIR, de->d_name);
            int en = access(enf, F_OK) == 0;
            fputs("<tr><td>", f); esc(f, de->d_name); fputs("</td><td>", f); esc(f, ver);
            fputs("</td><td>", f); esc(f, st); fputs("</td><td>", f); fputs(en ? "yes" : "no", f);
            fputs("</td><td>", f);
            const char *acts[] = {"start", "stop", "restart"};
            for (int i = 0; i < 3; i++) {
                fprintf(f, "<a href='/plugin?action=%s&id=", acts[i]); urlenc(f, de->d_name);
                fputs("'>", f); fputs(acts[i], f); fputs("</a> ", f);
            }
            fputs("</td></tr>", f);
        }
        closedir(d);
    } else {
        fputs("<tr><td colspan='5'>cannot open ", f); esc(f, PLUGINS); fputs("</td></tr>", f);
    }
    fputs("</table>", f);
}

static void page_home(FILE *f)
{
    header(f, "Status");
    struct utsname u;
    if (!uname(&u)) { fputs("<p>Kernel: ", f); esc(f, u.release); fputs("  Machine: ", f); esc(f, u.machine); fputs("</p>", f); }
    FILE *up = fopen("/proc/uptime", "r");
    if (up) { double v = 0; if (fscanf(up, "%lf", &v) == 1) fprintf(f, "<p>Uptime: %.0f s</p>", v); fclose(up); }
    struct statvfs v;
    for (int i = 0; i < 2; i++) {
        const char *p = i ? LOCAL : RECORD;
        if (!statvfs(p, &v)) fprintf(f, "<p>%s: %.0f / %.0f MB free</p>", p,
            (double)v.f_bavail * v.f_frsize / 1048576.0, (double)v.f_blocks * v.f_frsize / 1048576.0);
    }
    fputs("<h3>Plugins</h3>", f); plugin_rows(f);
    fputs("<h3>Run a script</h3><form action='/run' method='get'>"
          "<input name='path' size='60' placeholder='/record/script.sh'> <button>Run</button></form>", f);
    footer(f);
}

static void page_files(FILE *f, const char *path)
{
    header(f, "Files");
    fputs("<p class='muted'>", f); esc(f, path); fputs("</p>", f);
    DIR *d = opendir(path);
    if (!d) { fputs("<p class='bad'>cannot open: ", f); esc(f, strerror(errno)); fputs("</p>", f); footer(f); return; }
    fputs("<table><tr><th>Name</th><th>Size</th><th>Action</th></tr>", f);
    if (strcmp(path, "/")) {
        fputs("<tr><td><a href='/files?path=", f);
        char parent[1024]; snprintf(parent, sizeof(parent), "%s", path);
        char *s = strrchr(parent, '/');
        if (s && s != parent) *s = 0; else snprintf(parent, sizeof(parent), "/");
        urlenc(f, parent); fputs("'>..</a></td><td></td><td></td></tr>", f);
    }
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char full[1024]; snprintf(full, sizeof(full), "%s/%s", path, de->d_name);
        int isdir = (de->d_type == DT_DIR);
        if (de->d_type == DT_UNKNOWN) {
            DIR *sub = opendir(full);
            if (sub) { isdir = 1; closedir(sub); }
        }
        if (!isdir && de->d_type != DT_REG && de->d_type != DT_LNK && de->d_type != DT_UNKNOWN)
            continue;
        long long fsize = 0;
        if (!isdir) {
            int ffd = open(full, O_RDONLY);
            if (ffd >= 0) { fsize = lseek(ffd, 0, SEEK_END); close(ffd); }
        }
        fputs("<tr><td>", f);
        if (isdir) {
            fputs("<a href='/files?path=", f); urlenc(f, full); fputs("'>[D] ", f); esc(f, de->d_name); fputs("</a>", f);
        } else {
            esc(f, de->d_name);
        }
        fputs("</td><td>", f);
        if (!isdir) fprintf(f, "%lld", fsize);
        fputs("</td><td>", f);
        int sh = !isdir && ends_with(de->d_name, ".sh");
        if (sh) {
            fputs("<a href='/run?path=", f); urlenc(f, full); fputs("'>run</a> ", f);
            char lg[1200]; script_log(full, lg, sizeof(lg));
            fputs("<a href='/log?path=", f); urlenc(f, lg); fputs("'>log</a>", f);
        }
        fputs("</td></tr>", f);
    }
    closedir(d);
    fputs("</table>", f); footer(f);
}

static int run_capture(const char *cmd, char *out, size_t n)
{
    out[0] = 0;
    FILE *p = popen(cmd, "r");
    if (!p) { snprintf(out, n, "popen: %s", strerror(errno)); return -1; }
    size_t used = 0;
    while (used + 1 < n && fgets(out + used, (int)(n - used), p)) used = strlen(out);
    int rc = pclose(p);
    if (!out[0]) snprintf(out, n, "(no output, rc=%d)", rc);
    return rc;
}

static void page_run(FILE *f, const char *path)
{
    header(f, "Run script");
    if (!safe_path(path) || !ends_with(path, ".sh")) { fputs("<p class='bad'>refused</p>", f); footer(f); return; }
    char dir[1024], name[512], log[1200], qdir[1100], qname[600], qlog[1300], cmd[3000];
    snprintf(dir, sizeof(dir), "%s", path);
    char *s = strrchr(dir, '/');
    if (!s) { fputs("<p class='bad'>bad path</p>", f); footer(f); return; }
    snprintf(name, sizeof(name), "%s", s + 1);
    *s = 0;
    script_log(path, log, sizeof(log));
    /* single-quote the components */
    snprintf(qdir, sizeof(qdir), "'%s'", dir);
    snprintf(qname, sizeof(qname), "'%s'", name);
    snprintf(qlog, sizeof(qlog), "'%s'", log);
    snprintf(cmd, sizeof(cmd), "cd %s && sh %s </dev/null > %s 2>&1 &", qdir, qname, qlog);
    int rc = system(cmd);
    fputs("<p>Started: ", f); esc(f, path); fprintf(f, " (rc=%d)</p><p><a href='/log?path=", rc);
    urlenc(f, log); fputs("'>open log</a></p>", f);
    footer(f);
}

static void page_log(FILE *f, const char *path)
{
    header(f, "Log");
    if (!safe_path(path)) { fputs("<p class='bad'>refused</p>", f); footer(f); return; }
    FILE *in = fopen(path, "r");
    if (!in) { fputs("<p class='bad'>cannot open</p>", f); footer(f); return; }
    fputs("<pre>", f);
    char buf[2048]; size_t total = 0;
    while (total < 200000 && fgets(buf, sizeof(buf), in)) { esc(f, buf); total += strlen(buf); }
    fclose(in); fputs("</pre>", f); footer(f);
}

static void page_plugin(FILE *f, const char *id, const char *action)
{
    header(f, "Plugin");
    if (!safe_id(id) || (strcmp(action, "start") && strcmp(action, "stop") && strcmp(action, "restart"))) {
        fputs("<p class='bad'>refused</p>", f); footer(f); return;
    }
    char cmd[1024], out[8192];
    snprintf(cmd, sizeof(cmd), "sh '%s' %s %s 2>&1", PLUGINCTL, action, id);
    run_capture(cmd, out, sizeof(out));
    fputs("<pre>", f); esc(f, out); fputs("</pre><p><a href='/'>back</a></p>", f);
    footer(f);
}

static void serve(int cfd)
{
    char req[8192];
    ssize_t n = recv(cfd, req, sizeof(req) - 1, 0);
    if (n <= 0) return;
    req[n] = 0;
    char method[8], target[2048];
    if (sscanf(req, "%7s %2047s", method, target) != 2) return;
    if (strcmp(method, "GET")) return;
    char *q = strchr(target, '?');
    if (q) *q++ = 0;

    FILE *f = fdopen(cfd, "w");
    if (!f) return;
    fputs("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
          "Connection: close\r\nCache-Control: no-store\r\n\r\n", f);

    if (!strcmp(target, "/")) page_home(f);
    else if (!strcmp(target, "/files")) {
        char path[1024]; get_param(q, "path", path, sizeof(path));
        if (!safe_path(path)) snprintf(path, sizeof(path), "%s", RECORD);
        page_files(f, path);
    } else if (!strcmp(target, "/run")) {
        char path[1024]; get_param(q, "path", path, sizeof(path));
        page_run(f, path);
    } else if (!strcmp(target, "/log")) {
        char path[1024]; get_param(q, "path", path, sizeof(path));
        page_log(f, path);
    } else if (!strcmp(target, "/plugin")) {
        char id[128], act[32];
        get_param(q, "id", id, sizeof(id)); get_param(q, "action", act, sizeof(act));
        page_plugin(f, id, act);
    } else if (!strcmp(target, "/favicon.ico")) {
        fputs("", f);
    } else {
        header(f, "Not found"); fputs("<p class='bad'>not found</p>", f); footer(f);
    }
    fclose(f);
}

int main(void)
{
    env_init();
    signal(SIGPIPE, SIG_IGN);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return 1; }
    int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a; memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_ANY); a.sin_port = htons(PORT);
    if (bind(s, (struct sockaddr *)&a, sizeof(a)) < 0) { perror("bind"); return 1; }
    if (listen(s, 16) < 0) { perror("listen"); return 1; }
    fprintf(stderr, "webui listening on 0.0.0.0:%d\n", PORT);
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) continue;
        if (fork() == 0) {
            close(s);
            serve(c);
            _exit(0);
        }
        close(c);
    }
}

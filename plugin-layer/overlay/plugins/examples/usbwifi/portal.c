/*
 * portal.c — tiny captive-portal HTTP server for the usbwifi plugin.
 *
 * The goggles' busybox has NO httpd applet (verified against the device
 * initramfs), so the setup AP's web UI is this ~200-line server instead.
 * Build (laptop):  arm-linux-musleabihf-gcc -Os -static -no-pie -o portal portal.c
 * Run (device):    portal -p 80 -d <plugindir> -a apply-creds.sh -c creds.env -s status.txt
 *
 * Routes:
 *   GET  /            portal.html (catch-all: every unknown GET gets the
 *                     portal page, so DNS-catch-all phones pop the login sheet)
 *   GET  /status      plain text status line (for the orchestration scripts)
 *   POST /apply       body "ssid=...&pass=...&hidden=0|1" (application/x-www-form-
 *                     urlencoded). Strictly validated, written atomically to the
 *                     creds file, then apply-creds.sh is fork+exec'd.
 *
 * Single process, one connection at a time, no fork per request (SIGCHLD is
 * ignored so the apply-script child reaps itself). Runs as root on the device;
 * plain HTTP only (the setup AP is local-only, no upstream).
 *
 * This file is authored on the laptop; the binary is deployed to the device.
 */

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAXREQ    8192          /* request line + headers + body cap        */
#define MAXPASS   64            /* WPA passphrase max (ASCII)               */
#define MAXSSID   32            /* 802.11 SSID max bytes                    */

static const char PAGE_OK[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Walksnail USB Wi-Fi</title></head><body style='font-family:sans-serif;"
    "background:#111;color:#eee;margin:2em;text-align:center'>"
    "<h1>Credentials received</h1>"
    "<p>The goggles are leaving this setup network and joining your home Wi-Fi.<br>"
    "This page will stop responding once the switch happens.</p>"
    "<p><a href='/status' style='color:#7af'>connection status</a></p>"
    "</body></html>";

static const char PAGE_ERR[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Error</title></head>"
    "<body style='font-family:sans-serif;background:#111;color:#eee;margin:2em'>"
    "<h1>Bad request</h1><p>%s</p><p><a href='/' style='color:#7af'>back</a></p>"
    "</body></html>";

static const char PAGE_BAD[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'><title>Error</title></head>"
    "<body style='font-family:sans-serif;background:#111;color:#eee;margin:2em'>"
    "<h1>Bad request</h1><p>Missing or malformed form.</p>"
    "<p><a href='/' style='color:#7af'>back</a></p>"
    "</body></html>";

static const char PAGE_FALLBACK[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Walksnail USB Wi-Fi setup</title></head><body style='font-family:sans-serif;"
    "background:#111;color:#eee;margin:2em;text-align:center'>"
    "<h1>Setup page missing</h1><p>portal.html was not found next to the portal "
    "binary. Reinstall the usbwifi plugin.</p></body></html>";

static char docdir[512], apply_script[512], creds_file[512], status_file[512];

static void usage(const char *me)
{
    fprintf(stderr,
        "usage: %s [-p port] [-d docdir] [-a apply-script] [-c creds-file] [-s status-file]\n",
        me);
    exit(2);
}

/* percent-decode + '+'-to-space, in place; returns length. NUL-terminates. */
static size_t urldecode(char *s)
{
    char *r = s, *w = s;
    int v;
    while (*r) {
        if (*r == '+' ) { *w++ = ' '; r++; }
        else if (*r == '%' && isxdigit((unsigned char)r[1]) &&
                          isxdigit((unsigned char)r[2])) {
            sscanf(r + 1, "%2x", &v);
            *w++ = (char)v;
            r += 3;
        } else {
            *w++ = *r++;
        }
    }
    *w = 0;
    return (size_t)(w - s);
}

/* printable ASCII 0x20..0x7E only — no control chars, no quotes/newlines.
 * The creds file is parsed line-by-line with sed, but keeping the charset
 * strict also protects against anything that might later `source` it. */
static int printable(const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c > 0x7e)
            return 0;
    }
    return 1;
}

/* Read a complete HTTP request: headers up to "\r\n\r\n", then the
 * Content-Length body. NUL-terminates buf; *out is the total length.
 * Returns 0 on success, -1 on error / oversized request. */
static int read_request(int fd, char *buf, size_t cap, size_t *out)
{
    size_t total = 0;
    char *sep = NULL;
    int n;

    /* phase 1: headers */
    for (;;) {
        if (total + 1 >= cap)
            return -1;
        buf[total] = 0;
        sep = strstr(buf, "\r\n\r\n");
        if (sep)
            break;
        n = (int)read(fd, buf + total, cap - total - 1);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            break;                  /* peer closed early; use what we have */
        total += (size_t)n;
    }
    buf[total] = 0;

    if (!sep) {                     /* no headers seen at all */
        *out = total;
        return 0;
    }

    /* phase 2: body, if any. Phase 1 may already have slurped body bytes
     * into buf (reads run until the separator is seen, not until it ends),
     * so only read what is still missing. */
    {
        char *cl = NULL;
        size_t hlen = (size_t)(sep + 4 - buf);
        size_t have = total > hlen ? total - hlen : 0;
        long want = 0;
        cl = strstr(buf, "Content-Length:");
        if (!cl)
            cl = strstr(buf, "content-length:");
        if (cl && cl < sep)
            want = strtol(cl + 15, NULL, 10);
        if (want <= 0 || (size_t)want > cap - hlen - 1) {
            *out = total;
            return 0;               /* no body / refuse oversized */
        }
        if (have > (size_t)want)
            have = (size_t)want;
        while (have < (size_t)want) {
            n = (int)read(fd, buf + hlen + have, cap - hlen - have - 1);
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                return -1;
            }
            if (n == 0)
                break;
            have += (size_t)n;
        }
        total = hlen + have;
        buf[total] = 0;
    }
    *out = total;
    return 0;
}

static void send_response(int fd, int code, const char *ctype,
                          const char *body, size_t blen)
{
    char hdr[256];
    const char *reason = code == 200 ? "OK" :
                       code == 204 ? "No Content" :
                       code == 400 ? "Bad Request" : "Error";
    int hlen;
    if (code == 204) {
        hlen = snprintf(hdr, sizeof(hdr),
                        "HTTP/1.0 %d %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                        code, reason);
        (void)!write(fd, hdr, (size_t)hlen);
        return;
    }
    hlen = snprintf(hdr, sizeof(hdr),
                    "HTTP/1.0 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                    "Connection: close\r\n\r\n",
                    code, reason, ctype, blen);
    (void)!write(fd, hdr, (size_t)hlen);
    if (blen && body)
        (void)!write(fd, body, blen);
}

/* extract "key=value" from an urlencoded body; returns malloc'd decoded value
 * or NULL. */
static char *field(const char *body, const char *key)
{
    size_t klen = strlen(key);
    const char *p = body;
    char *buf;
    while (p && *p) {
        const char *amp = strchr(p, '&');
        size_t seglen = amp ? (size_t)(amp - p) : strlen(p);
        if (seglen > klen && !memcmp(p, key, klen) && p[klen] == '=') {
            /* value is seglen - klen - 1 chars (the '=' at p[klen] does
             * not count); +1 byte for the NUL */
            size_t vlen = seglen - klen - 1;
            buf = malloc(vlen + 1);
            if (!buf)
                return NULL;
            memcpy(buf, p + klen + 1, vlen);
            buf[vlen] = 0;
            urldecode(buf);
            return buf;
        }
        p = amp ? amp + 1 : NULL;
    }
    return NULL;
}

static int handle_apply(int fd, const char *body)
{
    char *ssid = field(body, "ssid");
    char *pass = field(body, "pass");
    char *hidden = field(body, "hidden");
    FILE *f;
    size_t slen, plen;

    if (!ssid) {
        send_response(fd, 400, "text/html", PAGE_BAD, sizeof(PAGE_BAD) - 1);
        free(pass); free(hidden);
        return 0;
    }
    slen = strlen(ssid);
    plen = pass ? strlen(pass) : 0;
    if (slen < 1 || slen > MAXSSID || !printable(ssid, slen) ||
        plen > MAXPASS || (pass && !printable(pass, plen))) {
        static const char msg[] =
            "SSID must be 1-32 printable ASCII characters; password at most 64.";
        char page[sizeof(PAGE_ERR) + sizeof(msg)];
        snprintf(page, sizeof(page), PAGE_ERR, msg);
        send_response(fd, 400, "text/html", page, strlen(page));
        free(ssid); free(pass); free(hidden);
        return 0;
    }

    /* atomic write: tmp + rename */
    char tmp[600];
    snprintf(tmp, sizeof(tmp), "%s.tmp", creds_file);
    f = fopen(tmp, "w");
    if (!f) {
        send_response(fd, 400, "text/html", PAGE_BAD, sizeof(PAGE_BAD) - 1);
        free(ssid); free(pass); free(hidden);
        return 0;
    }
    fprintf(f, "WIFI_SSID=%s\n", ssid);
    fprintf(f, "WIFI_PASS=%s\n", pass ? pass : "");
    if (hidden && hidden[0] == '1')
        fprintf(f, "HIDDEN=1\n");
    fclose(f);
    if (rename(tmp, creds_file) != 0) {
        unlink(tmp);
        send_response(fd, 400, "text/html", PAGE_BAD, sizeof(PAGE_BAD) - 1);
        free(ssid); free(pass); free(hidden);
        return 0;
    }

    send_response(fd, 200, "text/html", PAGE_OK, sizeof(PAGE_OK) - 1);
    free(ssid); free(pass); free(hidden);

    /* Hand off to the orchestration script (it logs + does the AP->STA
     * switch). Only AFTER the 200 is on the wire: apply-creds.sh stops the
     * AP stack, which includes killing this portal process -- forking
     * earlier could race the response away. */
    if (apply_script[0] && fork() == 0) {
        char *argv[] = { apply_script, creds_file, NULL };
        execv(apply_script, argv);
        _exit(127);
    }
    return 0;
}

int main(int argc, char **argv)
{
    int port = 80, lfd, fd, i;
    char req[MAXREQ];
    size_t rl = 0;
    struct sockaddr_in sa;
    socklen_t sl = sizeof(sa);

    docdir[0] = apply_script[0] = creds_file[0] = status_file[0] = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-p") && i + 1 < argc)
            port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-d") && i + 1 < argc)
            snprintf(docdir, sizeof(docdir), "%s", argv[++i]);
        else if (!strcmp(argv[i], "-a") && i + 1 < argc)
            snprintf(apply_script, sizeof(apply_script), "%s", argv[++i]);
        else if (!strcmp(argv[i], "-c") && i + 1 < argc)
            snprintf(creds_file, sizeof(creds_file), "%s", argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc)
            snprintf(status_file, sizeof(status_file), "%s", argv[++i]);
        else
            usage(argv[0]);
    }
    if (port <= 0 || port > 65535)
        usage(argv[0]);

    signal(SIGCHLD, SIG_IGN);      /* auto-reap the apply-script child */
    signal(SIGPIPE, SIG_IGN);

    lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { perror("socket"); return 1; }
    {
        int one = 1;
        setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    }
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons((unsigned short)port);
    if (bind(lfd, (struct sockaddr *)&sa, sl) < 0) { perror("bind"); return 1; }
    if (listen(lfd, 4) < 0) { perror("listen"); return 1; }
    fprintf(stderr, "portal: listening on 0.0.0.0:%d (doc=%s apply=%s creds=%s)\n",
            port, docdir, apply_script, creds_file);

    for (;;) {
        fd = accept(lfd, (struct sockaddr *)&sa, &sl);
        if (fd < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        /* don't leak the client socket into the exec'd apply script */
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
        if (read_request(fd, req, sizeof(req), &rl) < 0) {
            close(fd);
            continue;
        }
        /* request line: METHOD SP PATH SP HTTP/x */
        {
            char *sp1 = strchr(req, ' ');
            char *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
            char *eol = strpbrk(req, "\r\n");
            char method[8] = {0}, path[256] = {0};
            size_t mlen, plen;
            char *body = NULL;

            if (sp1 && sp2 && eol && eol > sp2 &&
                (size_t)(sp1 - req) < sizeof(method) &&
                (size_t)(sp2 - sp1 - 1) < sizeof(path)) {
                mlen = (size_t)(sp1 - req);
                plen = (size_t)(sp2 - sp1 - 1);
                memcpy(method, req, mlen);
                memcpy(path, sp1 + 1, plen);
            } else {
                send_response(fd, 404, "text/html", PAGE_BAD,
                              sizeof(PAGE_BAD) - 1);
                close(fd);
                continue;
            }


            /* body (if any) lives in req after the header separator */
            {
                char *sep = strstr(req, "\r\n\r\n");
                if (sep) {
                    size_t off = (size_t)(sep + 4 - req);
                    if (off < rl) {
                        body = malloc(rl - off + 1);
                        if (body) {
                            memcpy(body, req + off, rl - off);
                            body[rl - off] = 0;
                        }
                    }
                }
            }

            if (!strcmp(method, "GET") || !strcmp(method, "HEAD")) {
                if (!strcmp(path, "/status") && status_file[0]) {
                    char buf[256];
                    FILE *sf = fopen(status_file, "r");
                    size_t n = sf ? fread(buf, 1, sizeof(buf) - 1, sf) : 0;
                    if (sf)
                        fclose(sf);
                    buf[n] = 0;
                    if (!n)
                        n = (size_t)snprintf(buf, sizeof(buf),
                                             "no status yet\n");
                    send_response(fd, 200, "text/plain", buf, n);
                } else if (!strcmp(path, "/") || !strcmp(path, "/index.html") ||
                           !strcmp(path, "/portal.html")) {
                    char p[700];
                    FILE *df = NULL;
                    size_t n = 0;
                    if (docdir[0]) {
                        snprintf(p, sizeof(p), "%s/portal.html", docdir);
                        df = fopen(p, "rb");
                    }
                    if (df) {
                        static char page[8192];
                        n = fread(page, 1, sizeof(page) - 1, df);
                        fclose(df);
                        page[n] = 0;
                        send_response(fd, 200, "text/html", page, n);
                    } else {
                        send_response(fd, 200, "text/html", PAGE_FALLBACK,
                                      sizeof(PAGE_FALLBACK) - 1);
                    }
                } else {
                    /* catch-all: any other GET gets the portal page, so
                     * captive-portal probes (generate_204, ncsi.txt,
                     * hotspot-detect.html, ...) pop the login sheet. */
                    static char page[8192];
                    FILE *df = NULL;
                    size_t n = 0;
                    if (docdir[0]) {
                        char p[700];
                        snprintf(p, sizeof(p), "%s/portal.html", docdir);
                        df = fopen(p, "rb");
                    }
                    if (df) {
                        n = fread(page, 1, sizeof(page) - 1, df);
                        fclose(df);
                        page[n] = 0;
                        send_response(fd, 200, "text/html", page, n);
                    } else {
                        send_response(fd, 200, "text/html", PAGE_FALLBACK,
                                      sizeof(PAGE_FALLBACK) - 1);
                    }
                }
            } else if (!strcmp(method, "POST") && !strcmp(path, "/apply")) {
                if (body)
                    handle_apply(fd, body);
                else {
                    send_response(fd, 400, "text/html", PAGE_BAD,
                                  sizeof(PAGE_BAD) - 1);
                }
            } else {
                send_response(fd, 404, "text/html", PAGE_BAD,
                              sizeof(PAGE_BAD) - 1);
            }
            free(body);
            close(fd);
        }
    }
    close(lfd);
    return 0;
}

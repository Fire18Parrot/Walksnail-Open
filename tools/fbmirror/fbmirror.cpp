// fbmirror -- mirror the goggles' /dev/fb0 over Wi-Fi as MJPEG/HTTP.
//
//   fbmirror [-d /dev/fb0] [-p 8080] [-r 5] [-q 70] [-s 1] [--info] [--dump x.ppm]
//
//     -d  framebuffer device        (default /dev/fb0)
//     -p  HTTP port                 (default 8080)
//     -r  frames per second         (default 5)
//     -q  JPEG quality 1..100       (default 70)
//     -s  integer downscale factor  (default 1 = native resolution)
//     --info   print framebuffer geometry/format and exit
//     --dump F write one frame as binary PPM (P6) to F and exit
//
// Browser: http://<goggles-ip>:8080/         (HTML page with the live image)
//          http://<goggles-ip>:8080/stream.mjpg  (raw MJPEG, works in VLC too)
//          http://<goggles-ip>:8080/frame.jpg   (single frame)
//
// No external dependencies: TooJpeg is bundled, everything else is syscalls.
// Static musl build for the AR9201 (armv7, kernel 4.9.38).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <linux/fb.h>
#include <string>

#include "toojpeg.h"

static int      g_fd = -1;
static uint8_t *g_fb = nullptr;
static size_t   g_smem = 0;
static fb_fix_screeninfo g_fix;
static fb_var_screeninfo g_var;

static std::string g_jpg;
static void jpg_byte(unsigned char b) { g_jpg.push_back((char)b); }

static int fb_open(const char *dev)
{
    g_fd = open(dev, O_RDWR);
    if (g_fd < 0) { fprintf(stderr, "open %s: %s\n", dev, strerror(errno)); return -1; }
    if (ioctl(g_fd, FBIOGET_FSCREENINFO, &g_fix) < 0) {
        fprintf(stderr, "FBIOGET_FSCREENINFO: %s\n", strerror(errno)); return -1;
    }
    if (ioctl(g_fd, FBIOGET_VSCREENINFO, &g_var) < 0) {
        fprintf(stderr, "FBIOGET_VSCREENINFO: %s\n", strerror(errno)); return -1;
    }
    g_smem = g_fix.smem_len;
    g_fb = (uint8_t *)mmap(nullptr, g_smem, PROT_READ, MAP_SHARED, g_fd, 0);
    if (g_fb == MAP_FAILED) {
        fprintf(stderr, "mmap %zu bytes: %s\n", g_smem, strerror(errno));
        g_fb = nullptr;
        return -1;
    }
    return 0;
}

static void fb_info(FILE *out)
{
    fprintf(out,
            "id=%s xres=%u yres=%u xres_vir=%u yres_vir=%u xoffset=%u yoffset=%u\n"
            "bpp=%u line_length=%u smem_len=%zu\n"
            "red %u/%u green %u/%u blue %u/%u transp %u/%u\n",
            g_fix.id, g_var.xres, g_var.yres, g_var.xres_virtual, g_var.yres_virtual,
            g_var.xoffset, g_var.yoffset, g_var.bits_per_pixel,
            g_fix.line_length, (size_t)g_fix.smem_len,
            g_var.red.offset, g_var.red.length,
            g_var.green.offset, g_var.green.length,
            g_var.blue.offset, g_var.blue.length,
            g_var.transp.offset, g_var.transp.length);
}

static inline unsigned char scale8(uint32_t v, unsigned int len)
{
    if (len == 0) return 0;
    if (len >= 8) return (unsigned char)(v >> (len - 8));
    return (unsigned char)((v * 255) / ((1u << len) - 1));
}

// Extract the currently visible frame as packed RGB24, optionally downscaled.
static bool grab_rgb(std::string &out, int scale)
{
    fb_var_screeninfo v;
    if (ioctl(g_fd, FBIOGET_VSCREENINFO, &v) < 0)
        v = g_var;                      // fall back to the startup values

    const unsigned int bpp = v.bits_per_pixel / 8;
    if (bpp != 2 && bpp != 4) {
        fprintf(stderr, "unsupported bpp %u\n", v.bits_per_pixel);
        return false;
    }
    const unsigned int ow = v.xres / scale, oh = v.yres / scale;
    const uint32_t rmask = (1u << v.red.length) - 1;
    const uint32_t gmask = (1u << v.green.length) - 1;
    const uint32_t bmask = (1u << v.blue.length) - 1;

    out.resize((size_t)ow * oh * 3);
    char *dst = &out[0];

    for (unsigned int y = 0; y < oh; y++) {
        unsigned int sy = v.yoffset + y * scale;
        if (sy >= v.yres_virtual) sy = v.yres_virtual - 1;
        const uint8_t *row = g_fb + (size_t)sy * g_fix.line_length;
        for (unsigned int x = 0; x < ow; x++) {
            const uint8_t *p = row + (size_t)(v.xoffset + x * scale) * bpp;
            uint32_t px = (bpp == 4) ? *(const uint32_t *)p : *(const uint16_t *)p;
            *dst++ = scale8((px >> v.red.offset) & rmask, v.red.length);
            *dst++ = scale8((px >> v.green.offset) & gmask, v.green.length);
            *dst++ = scale8((px >> v.blue.offset) & bmask, v.blue.length);
        }
    }
    return true;
}

static bool encode_frame(std::string &rgb, int scale, int quality, unsigned int &w, unsigned int &h)
{
    fb_var_screeninfo v;
    if (ioctl(g_fd, FBIOGET_VSCREENINFO, &v) < 0) v = g_var;
    w = v.xres / scale;
    h = v.yres / scale;
    g_jpg.clear();
    g_jpg.reserve(256 * 1024);
    return TooJpeg::writeJpeg(jpg_byte, rgb.data(), (unsigned short)w, (unsigned short)h,
                              true, (unsigned char)quality, true /* 4:2:0 */, nullptr);
}

static void send_all(int fd, const void *buf, size_t len)
{
    const char *p = (const char *)buf;
    while (len > 0) {
        ssize_t n = send(fd, p, len, MSG_NOSIGNAL);
        if (n <= 0) return;
        p += n;
        len -= (size_t)n;
    }
}

static void send_str(int fd, const std::string &s) { send_all(fd, s.data(), s.size()); }

static void http_header(int fd, const char *ctype, size_t len, const char *extra = "")
{
    char buf[512];
    int n = snprintf(buf, sizeof(buf),
                     "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                     "Cache-Control: no-cache, no-store\r\n%sConnection: close\r\n\r\n",
                     ctype, len, extra);
    send_all(fd, buf, (size_t)n);
}

static double now_s()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void handle_client(int fd, const char *path, int scale, int quality, int fps)
{
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0) {
        char body[2048];
        int n = snprintf(body, sizeof(body),
            "<!doctype html><html><head><meta charset=utf-8>"
            "<title>Goggles framebuffer</title>"
            "<style>body{background:#111;color:#ddd;font-family:sans-serif;margin:1em}"
            "img{max-width:100%%;image-rendering:pixelated;border:1px solid #444}"
            "a{color:#8cf}</style></head><body>"
            "<h3>Goggles /dev/fb0 mirror</h3>"
            "<p>%d fps, quality %d, scale %d &middot; <a href=/frame.jpg>single frame</a>"
            " &middot; <a href=/stream.mjpg>raw MJPEG</a> &middot; <a href=/info>info</a></p>"
            "<img src=/stream.mjpg>"
            "</body></html>", fps, quality, scale);
        http_header(fd, "text/html", (size_t)n);
        send_all(fd, body, (size_t)n);
        return;
    }

    if (strcmp(path, "/info") == 0) {
        char buf[512];
        int n = snprintf(buf, sizeof(buf), "fbmirror: fps=%d quality=%d scale=%d\n", fps, quality, scale);
        std::string body(buf, (size_t)n);
        http_header(fd, "text/plain", body.size());
        send_str(fd, body);
        return;
    }

    std::string rgb;
    if (!grab_rgb(rgb, scale)) {
        fprintf(stderr, "client %s: grab failed\n", path);
        const char *err = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\n\r\n";
        send_all(fd, err, strlen(err));
        return;
    }
    unsigned int w = 0, h = 0;
    if (!encode_frame(rgb, scale, quality, w, h)) {
        fprintf(stderr, "client %s: encode failed\n", path);
        const char *err = "HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\n\r\n";
        send_all(fd, err, strlen(err));
        return;
    }

    if (strcmp(path, "/frame.jpg") == 0 || strcmp(path, "/frame.jpeg") == 0) {
        http_header(fd, "image/jpeg", g_jpg.size());
        send_str(fd, g_jpg);
        return;
    }

    // default: MJPEG stream
    {
        const char *hdr =
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: multipart/x-mixed-replace; boundary=fbmirror\r\n"
            "Cache-Control: no-cache, no-store\r\n"
            "Connection: close\r\n\r\n";
        send_all(fd, hdr, strlen(hdr));

        const double dt = (fps > 0) ? 1.0 / fps : 0.0;
        for (;;) {
            double t0 = now_s();
            if (!grab_rgb(rgb, scale)) break;
            if (!encode_frame(rgb, scale, quality, w, h)) break;

            char fh[256];
            int n = snprintf(fh, sizeof(fh),
                             "--fbmirror\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n",
                             g_jpg.size());
            send_all(fd, fh, (size_t)n);
            send_str(fd, g_jpg);
            send_all(fd, "\r\n", 2);

            double remain = dt - (now_s() - t0);
            if (remain > 0) usleep((useconds_t)(remain * 1e6));
        }
    }
}

int main(int argc, char **argv)
{
    const char *dev = "/dev/fb0";
    int port = 8088, fps = 10, quality = 70, scale = 2;
    bool info = false;
    const char *dump = nullptr;
    const char *dumpjpg = nullptr;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) dev = argv[++i];
        else if (!strcmp(argv[i], "-p") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-r") && i + 1 < argc) fps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-q") && i + 1 < argc) quality = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--info")) info = true;
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "--dumpjpg") && i + 1 < argc) dumpjpg = argv[++i];
        else {
            fprintf(stderr, "usage: %s [-d dev] [-p port] [-r fps] [-q quality] [-s scale] [--info] [--dump out.ppm] [--dumpjpg out.jpg]\n", argv[0]);
            return 1;
        }
    }
    if (scale < 1) scale = 1;
    if (fps < 1) fps = 1;

    if (fb_open(dev) < 0) return 1;
    fb_info(stderr);

    if (info) return 0;

    if (dump) {
        std::string rgb;
        if (!grab_rgb(rgb, scale)) return 1;
        fb_var_screeninfo v;
        if (ioctl(g_fd, FBIOGET_VSCREENINFO, &v) < 0) v = g_var;
        FILE *f = fopen(dump, "wb");
        if (!f) { fprintf(stderr, "fopen %s: %s\n", dump, strerror(errno)); return 1; }
        fprintf(f, "P6\n%u %u\n255\n", v.xres / scale, v.yres / scale);
        fwrite(rgb.data(), 1, rgb.size(), f);
        fclose(f);
        fprintf(stderr, "wrote %s (%zu bytes RGB24)\n", dump, rgb.size());
        return 0;
    }

    if (dumpjpg) {
        std::string rgb;
        if (!grab_rgb(rgb, scale)) return 1;
        unsigned int w = 0, h = 0;
        if (!encode_frame(rgb, scale, quality, w, h)) {
            fprintf(stderr, "jpeg encode failed\n");
            return 1;
        }
        FILE *f = fopen(dumpjpg, "wb");
        if (!f) { fprintf(stderr, "fopen %s: %s\n", dumpjpg, strerror(errno)); return 1; }
        fwrite(g_jpg.data(), 1, g_jpg.size(), f);
        fclose(f);
        fprintf(stderr, "wrote %s (%zu bytes, %ux%u, q=%d)\n", dumpjpg, g_jpg.size(), w, h, quality);
        return 0;
    }

    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);           // auto-reap viewer children

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { perror("socket"); return 1; }
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);
    if (bind(lfd, (sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    if (listen(lfd, 8) < 0) { perror("listen"); return 1; }

    fprintf(stderr, "fbmirror: http://0.0.0.0:%d/  (%d fps, q=%d, scale=%d)\n", port, fps, quality, scale);

    for (;;) {
        int cfd = accept(lfd, nullptr, nullptr);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            perror("accept");
            usleep(100000);
            continue;
        }
        pid_t pid = fork();
        if (pid == 0) {
            close(lfd);
            // Re-open the framebuffer in the child: the arfb mapping does not
            // survive fork reliably (inherited VMA faults kill the child), so
            // take a fresh mapping of our own.
            if (g_fb) munmap(g_fb, g_smem);
            if (g_fd >= 0) close(g_fd);
            g_fb = nullptr;
            g_fd = -1;
            if (fb_open(dev) < 0) { close(cfd); _exit(1); }
            char req[2048];
            ssize_t n = recv(cfd, req, sizeof(req) - 1, 0);
            if (n <= 0) { close(cfd); _exit(0); }
            req[n] = 0;
            char method[16] = "", path[1024] = "";
            sscanf(req, "%15s %1023s", method, path);
            char *q = strchr(path, '?');
            if (q) *q = 0;              // ignore query string
            if (strcmp(method, "GET") != 0) {
                const char *err = "HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\n\r\n";
                send_all(cfd, err, strlen(err));
            } else {
                handle_client(cfd, path, scale, quality, fps);
            }
            close(cfd);
            _exit(0);
        }
        close(cfd);
    }
    return 0;
}

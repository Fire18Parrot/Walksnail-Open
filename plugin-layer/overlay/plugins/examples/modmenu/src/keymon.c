/*
 * keymon - watch the goggles' ADC key ladder and run a script when BACK is
 * held for 10 seconds.
 *
 * Hardware, from fpv_grd_service (39.44.18):
 *   - ADC block at 0x60632000, key channel 6
 *   - read_adc_raw_data() 0x159c8: config 0x60632040=0x8c, channel 0x60632038,
 *     result 0x60632810
 *   - get_glass_key_type() 0x13019: scale raw and match a table at 0x28318
 *   - key table: {6,400} {7,600} {0,800} {1,1600} {3,1200}
 *                {2,1000} {4,1400} {5,1800}; 7 = BACK
 *
 * The daemon is intentionally read-mostly: it issues the same channel/config
 * writes as the stock service, then polls the result register. It does not
 * touch the framebuffer or the UI.
 *
 * Build (static, no libc on the device):
 *   arm-linux-musleabihf-gcc -static -O2 -o keymon keymon.c
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define ADC_BASE      0x60632000UL
#define ADC_MAP_SIZE  0x1000UL
#define REG_CTRL      0x018
#define REG_CHAN      0x038
#define REG_CFG       0x040
#define REG_MIRROR    0x800
#define REG_RESULT    0x810

#define KEY_NONE      8
#define KEY_BACK      7
#define HOLD_MS       10000
#define POLL_MS       50
#define STABLE_POLLS  3

#define ON_HOLD "/local/plugins/modmenu/on-hold.sh"

static volatile uint32_t *adc;
static volatile sig_atomic_t running = 1;

struct keyent { int key; uint32_t threshold; };
static const struct keyent keytab[] = {
    {6, 400}, {7, 600}, {0, 800}, {1, 1600},
    {3, 1200}, {2, 1000}, {4, 1400}, {5, 1800},
};

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void on_signal(int sig)
{
    (void)sig;
    running = 0;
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

/* Exact arithmetic from get_glass_key_type (0x13019). */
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

static pid_t read_pid(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    int p = -1;
    if (fscanf(f, "%d", &p) != 1) p = -1;
    fclose(f);
    return (pid_t)p;
}

/* If modmenu died without restoring the UI, resume GlassesUI. */
static void watchdog(void)
{
    pid_t mp = read_pid("/tmp/modmenu.pid");
    if (mp <= 0)
        return;
    if (kill(mp, 0) == 0 || errno != ESRCH)
        return;
    pid_t ui = read_pid("/tmp/modmenu.ui_pid");
    if (ui > 0)
        kill(ui, SIGCONT);
    unlink("/tmp/modmenu.pid");
    unlink("/tmp/modmenu.ui_pid");
    fprintf(stderr, "keymon: modmenu exited without cleanup, resumed UI pid %d\n", (int)ui);
}

static void cleanup_modmenu(void)
{
    pid_t mp = read_pid("/tmp/modmenu.pid");
    if (mp > 0)
        kill(mp, SIGTERM);
    pid_t ui = read_pid("/tmp/modmenu.ui_pid");
    if (ui > 0)
        kill(ui, SIGCONT);
    unlink("/tmp/modmenu.pid");
    unlink("/tmp/modmenu.ui_pid");
}

static void launch(void)
{
    struct stat st;
    if (stat(ON_HOLD, &st) != 0) {
        fprintf(stderr, "keymon: %s missing: %s\n", ON_HOLD, strerror(errno));
        return;
    }
    fprintf(stderr, "keymon: BACK held %d ms, launching %s\n", HOLD_MS, ON_HOLD);

    pid_t p = fork();
    if (p == 0) {
        setsid();
        execl("/bin/sh", "sh", "-c", ON_HOLD, (char *)NULL);
        _exit(127);
    }
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--map") == 0) {
        uint32_t raw = (uint32_t)strtoul(argv[2], NULL, 0);
        uint32_t v = adc_scale(raw);
        printf("raw=%u scaled=%u key=%d\n", raw, v, key_from_value(v));
        return 0;
    }

    setvbuf(stderr, NULL, _IOLBF, 0);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        fprintf(stderr, "keymon: open /dev/mem: %s\n", strerror(errno));
        return 1;
    }
    void *m = mmap(NULL, ADC_MAP_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, ADC_BASE);
    if (m == MAP_FAILED) {
        fprintf(stderr, "keymon: mmap ADC: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    adc = m;
    fprintf(stderr, "keymon: watching ADC channel 6, BACK hold %d ms\n", HOLD_MS);

    int last_key = -1;
    int back_active = 0, fired = 0;
    uint64_t back_start = 0, back_last = 0;
    uint64_t last_wd = now_ms();

    while (running) {
        uint64_t t = now_ms();
        if (t - last_wd > 2000) {
            watchdog();
            last_wd = t;
        }
        uint32_t raw = adc_raw(6);
        uint32_t val = adc_scale(raw);
        int k = key_from_value(val);

        if (k != last_key) {
            fprintf(stderr, "keymon: key=%d (raw=%u scaled=%u)\n", k, raw, val);
            last_key = k;
        }

        /* The stock service and this daemon share the ADC; samples flicker
         * between the key and "none". Keep BACK active across short gaps. */
        if (k == KEY_BACK) {
            if (!back_active) {
                back_active = 1;
                back_start = t;
                fprintf(stderr, "keymon: BACK down\n");
            }
            back_last = t;
            if (!fired && t - back_start >= HOLD_MS) {
                fired = 1;
                launch();
            }
        } else if (back_active && t - back_last > 1500) {
            back_active = 0;
            fired = 0;
            fprintf(stderr, "keymon: BACK up\n");
        }

        usleep(POLL_MS * 1000);
    }

    fprintf(stderr, "keymon: stopping\n");
    cleanup_modmenu();
    munmap(m, ADC_MAP_SIZE);
    close(fd);
    return 0;
}

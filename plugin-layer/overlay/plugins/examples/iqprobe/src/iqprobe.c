/*
 * iqprobe -- read-only hunt for an I/Q "sample tap" register in the AR9201
 * baseband block (0x60680000) from Linux, through /dev/mem.
 *
 * Background: on the AR8030 (AnalogAscention / Open8030) the only way to get
 * raw samples out of the radio is a single baseband register that always holds
 * the newest filtered I/Q sample (8-bit I low byte, 8-bit Q high byte). The
 * stock firmware never reads it, so a static scan of firmware register
 * accesses cannot find it. The AR9201 baseband block decodes 2 KiB
 * (0x60680000-0x606807ff; 0x800-0xfff is a mirror). This tool reads every
 * word of it in a tight loop to see which ones change at sample rate.
 *
 * This program NEVER writes a register. It maps /dev/mem read-only.
 *
 *   iqprobe sweep   [options]          read every word in a range N times,
 *                                      report which ones change and which
 *                                      bits toggle (crash-safe journal)
 *   iqprobe watch   [options]          round-robin every word for S seconds
 *                                      (catches registers that only move
 *                                      while the receive step runs)
 *   iqprobe capture <addr> [options]   tight-loop read of one register into
 *                                      a timestamped binary file
 *
 * Common options:
 *   --mem PATH     memory device (default /dev/mem; tests use a sparse file)
 *   --out PATH     output file (sweep: TSV, capture: .iqp binary)
 *
 * sweep options:
 *   --from ADDR    first address   (default 0x60680000)
 *   --to ADDR      end, exclusive  (default 0x60680800; the block
 *                  decodes 2 KiB, 0x800-0xfff mirrors 0x000-0x7ff)
 *   --reads N      reads per word  (default 256)
 *   --width 8|16|32 access width   (default 32)
 *   --settle-us N  pause between words (default 200)
 *   --journal PATH crash journal (default <out>.cursor)
 *
 * capture options:
 *   --n N          number of reads (default 4194304, max 16777216)
 *   --width 8|16|32 access width   (default 32)
 *   --stamp N      timestamp every N reads (default 256)
 *   --cpu C        pin to CPU C (default: last online CPU)
 *   --rt           run SCHED_FIFO for the capture (short captures only)
 *
 * Crash journal (sweep): before each word is read, its address is written and
 * fsync'd to the journal. Results are appended and fsync'd per word. If the
 * goggles hang on a read, power-cycle and run the same sweep again: the word
 * named in the journal that has no result line is recorded as HANG and
 * skipped, and the sweep resumes after it.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define IQP_MAGIC 0x42505149u /* "IQPB" little-endian */
#define IQP_VERSION 1u
#define MAX_CAPTURE (16u * 1024u * 1024u) /* 64 MiB at 32-bit: keep RAM free */

/* Safety fence: only the baseband block is ever mapped. The SPI controller
 * at 0x60681000 is deliberately excluded: reading its data register pops the
 * RF readback FIFO the RTOS relies on. */
#define FENCE_LO 0x60680000u
#define FENCE_HI 0x60681000u

static const char *mem_path = "/dev/mem";

static void die(const char *msg)
{
    fprintf(stderr, "iqprobe: %s: %s\n", msg, strerror(errno));
    exit(1);
}

static void usage(void)
{
    fputs("usage: iqprobe sweep [--from A] [--to A] [--reads N] [--width 8|16|32]\n"
          "                     [--settle-us N] [--out F] [--journal F] [--mem DEV]\n"
          "       iqprobe capture ADDR [--n N] [--width 8|16|32] [--stamp N]\n"
          "                     [--cpu C] [--rt] [--out F] [--mem DEV]\n"
          "       iqprobe spectrum [--reg A] [--dwell-ms N] [--secs S] [--bits B]\n"
          "                     [--no-swap] [--state a,b,..] [--out F] [--mem DEV]\n"
          "       iqprobe watch [--from A] [--to A] [--secs S] [--width 8|16|32]\n"
          "                     [--skip A|none]... [--out F] [--mem DEV]\n"
          "Read-only. Addresses must lie in 0x60680000-0x60680fff.\n",
          stderr);
    exit(2);
}

static uint32_t parse_u32(const char *s, const char *what)
{
    char *end;
    unsigned long v;
    errno = 0;
    v = strtoul(s, &end, 0);
    if (errno || *s == '\0' || *end != '\0' || v > 0xffffffffUL) {
        fprintf(stderr, "iqprobe: bad %s: %s\n", what, s);
        exit(2);
    }
    return (uint32_t)v;
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

/* Map the whole fenced block read-only; returns a pointer to FENCE_LO. */
static volatile uint8_t *map_block(void)
{
    long pg = sysconf(_SC_PAGESIZE);
    size_t len = FENCE_HI - FENCE_LO;
    int fd;
    void *p;

    if (pg <= 0 || (FENCE_LO % (unsigned long)pg) != 0) {
        errno = EINVAL;
        die("page size");
    }
    fd = open(mem_path, O_RDONLY | O_SYNC);
    if (fd < 0)
        die(mem_path);
    p = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, (off_t)FENCE_LO);
    if (p == MAP_FAILED)
        die("mmap");
    close(fd);
    return (volatile uint8_t *)p;
}

static void check_addr(uint32_t a, unsigned width)
{
    if (width != 8 && width != 16 && width != 32) {
        fprintf(stderr, "iqprobe: width must be 8, 16 or 32\n");
        exit(2);
    }
    if (a < FENCE_LO || a + width / 8 > FENCE_HI || a % (width / 8) != 0) {
        fprintf(stderr, "iqprobe: address 0x%08x outside 0x%08x-0x%08x or unaligned\n",
                a, FENCE_LO, FENCE_HI - 1);
        exit(2);
    }
}

static inline uint32_t rd(volatile uint8_t *base, uint32_t off, unsigned width)
{
    switch (width) {
    case 8:
        return *(volatile uint8_t *)(base + off);
    case 16:
        return *(volatile uint16_t *)(base + off);
    default:
        return *(volatile uint32_t *)(base + off);
    }
}

static void write_all(int fd, const void *buf, size_t len, const char *what)
{
    const uint8_t *p = buf;
    while (len) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            die(what);
        }
        p += n;
        len -= (size_t)n;
    }
}

/* ------------------------------------------------------------------ sweep */

/* Highest address already present in a previous results file, or 0. */
static uint32_t last_result(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[256];
    uint32_t last = 0;
    if (!f)
        return 0;
    while (fgets(line, sizeof line, f)) {
        unsigned long a;
        if (line[0] == '#')
            continue;
        if (sscanf(line, "%lx", &a) == 1 && a >= FENCE_LO && a < FENCE_HI)
            last = (uint32_t)a > last ? (uint32_t)a : last;
    }
    fclose(f);
    return last;
}

static uint32_t journal_cursor(const char *path)
{
    FILE *f = fopen(path, "r");
    unsigned long a = 0;
    if (!f)
        return 0;
    if (fscanf(f, "%lx", &a) != 1)
        a = 0;
    fclose(f);
    return (uint32_t)a;
}

static void journal_set(int fd, uint32_t addr)
{
    char buf[16];
    int n = snprintf(buf, sizeof buf, "%08x\n", addr);
    if (pwrite(fd, buf, (size_t)n, 0) != n)
        die("journal write");
    if (fsync(fd) != 0)
        die("journal fsync");
}

static int cmd_sweep(int argc, char **argv)
{
    uint32_t from = 0x60680000u, to = 0x60680800u, reads = 256, settle = 200;
    unsigned width = 32;
    const char *out = "/record/iqprobe/sweep.tsv";
    char jpath[512] = "";
    uint32_t start, last, cur, a;
    volatile uint8_t *base;
    FILE *res;
    int jfd, i, resumed = 0;
    uint32_t *buf;

    for (i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "--from") && i + 1 < argc)
            from = parse_u32(argv[++i], "--from");
        else if (!strcmp(argv[i], "--to") && i + 1 < argc)
            to = parse_u32(argv[++i], "--to");
        else if (!strcmp(argv[i], "--reads") && i + 1 < argc)
            reads = parse_u32(argv[++i], "--reads");
        else if (!strcmp(argv[i], "--width") && i + 1 < argc)
            width = parse_u32(argv[++i], "--width");
        else if (!strcmp(argv[i], "--settle-us") && i + 1 < argc)
            settle = parse_u32(argv[++i], "--settle-us");
        else if (!strcmp(argv[i], "--out") && i + 1 < argc)
            out = argv[++i];
        else if (!strcmp(argv[i], "--journal") && i + 1 < argc)
            snprintf(jpath, sizeof jpath, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--mem") && i + 1 < argc)
            mem_path = argv[++i];
        else
            usage();
    }
    if (reads < 2 || reads > 1000000) {
        fprintf(stderr, "iqprobe: --reads must be 2..1000000\n");
        return 2;
    }
    check_addr(from, width);
    if (to <= from || to > FENCE_HI) {
        fprintf(stderr, "iqprobe: --to must be above --from and <= 0x%08x\n", FENCE_HI);
        return 2;
    }
    if (!jpath[0])
        snprintf(jpath, sizeof jpath, "%s.cursor", out);

    /* Resume after a crash: the journal names the word being read when the
     * device died; if it has no result line it is recorded as HANG. */
    last = last_result(out);
    cur = journal_cursor(jpath);
    res = fopen(out, "a");
    if (!res)
        die(out);
    start = from;
    if (last >= from && last < to) {
        start = last + width / 8;
        resumed = 1;
    }
    if (cur >= start && cur < to) {
        fprintf(res, "%08x\tHANG\t-\t-\t-\t-\t-\t-\t-\n", cur);
        fflush(res);
        fsync(fileno(res));
        fprintf(stderr, "iqprobe: 0x%08x hung the last run; skipped\n", cur);
        start = cur + width / 8;
        resumed = 1;
    }
    if (!resumed) {
        fprintf(res, "# iqprobe sweep from=0x%08x to=0x%08x reads=%u width=%u\n",
                from, to, reads, width);
        fprintf(res, "# addr\tfirst\tmin\tmax\tchanges\ttoggle\tns_per_read\tchange_mhz\tflag\n");
        fflush(res);
    } else {
        fprintf(stderr, "iqprobe: resuming at 0x%08x\n", start);
    }

    jfd = open(jpath, O_WRONLY | O_CREAT, 0644);
    if (jfd < 0)
        die(jpath);
    buf = malloc(sizeof *buf * reads);
    if (!buf)
        die("malloc");
    base = map_block();

    for (a = start; a + width / 8 <= to; a += width / 8) {
        uint32_t off = a - FENCE_LO, first, mn, mx, tog = 0, distinct = 1, k;
        uint64_t t0, t1;
        double chg_mhz;
        const char *flag;

        journal_set(jfd, a);
        t0 = now_ns();
        for (k = 0; k < reads; k++)
            buf[k] = rd(base, off, width);
        t1 = now_ns();

        first = mn = mx = buf[0];
        for (k = 1; k < reads; k++) {
            uint32_t v = buf[k];
            tog |= v ^ first;
            if (v != buf[k - 1])
                distinct++; /* value changes between consecutive reads */
            if (v < mn)
                mn = v;
            if (v > mx)
                mx = v;
        }
        /* LIVE: the value changes at 1 MHz or faster (a sample-rate
         * candidate); slow: it changes, but at AGC/status cadence. A tap
         * also toggles many bits in both bytes of a 16-bit half. */
        chg_mhz = t1 > t0 ? (double)(distinct - 1) * 1e3 / (double)(t1 - t0) : 0.0;
        flag = distinct > 1 && chg_mhz >= 1.0 ? "LIVE" : distinct > 1 ? "slow" : "-";
        fprintf(res, "%08x\t%08x\t%08x\t%08x\t%u\t%08x\t%.1f\t%.3f\t%s\n", a, first,
                mn, mx, distinct, tog, (double)(t1 - t0) / reads, chg_mhz, flag);
        fflush(res);
        fsync(fileno(res));
        if (settle)
            usleep(settle);
    }
    journal_set(jfd, 0);
    close(jfd);
    fclose(res);
    free(buf);
    fprintf(stderr, "iqprobe: sweep done -> %s\n", out);
    return 0;
}

/* ---------------------------------------------------------------- capture */

struct iqp_header {
    uint32_t magic, version, addr, width;
    uint32_t n_reads, n_stamps, cpu, flags;
    uint64_t t_start_ns, t_end_ns;
};

struct iqp_stamp {
    uint32_t index, pad;
    uint64_t ns;
};

static int last_cpu(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n - 1 : 0;
}

static int cmd_capture(int argc, char **argv)
{
    uint32_t addr, n = 4u * 1024u * 1024u, stamp = 256, off, i, ns_count;
    unsigned width = 32, bytes;
    int cpu = -1, rt = 0, fd, j;
    const char *out = "/record/iqprobe/capture.iqp";
    volatile uint8_t *base;
    uint8_t *data;
    struct iqp_stamp *stamps;
    struct iqp_header h;
    cpu_set_t set;

    if (argc < 1)
        usage();
    addr = parse_u32(argv[0], "address");
    for (j = 1; j < argc; j++) {
        if (!strcmp(argv[j], "--n") && j + 1 < argc)
            n = parse_u32(argv[++j], "--n");
        else if (!strcmp(argv[j], "--width") && j + 1 < argc)
            width = parse_u32(argv[++j], "--width");
        else if (!strcmp(argv[j], "--stamp") && j + 1 < argc)
            stamp = parse_u32(argv[++j], "--stamp");
        else if (!strcmp(argv[j], "--cpu") && j + 1 < argc)
            cpu = (int)parse_u32(argv[++j], "--cpu");
        else if (!strcmp(argv[j], "--rt"))
            rt = 1;
        else if (!strcmp(argv[j], "--out") && j + 1 < argc)
            out = argv[++j];
        else if (!strcmp(argv[j], "--mem") && j + 1 < argc)
            mem_path = argv[++j];
        else
            usage();
    }
    check_addr(addr, width);
    if (n < 16 || n > MAX_CAPTURE) {
        fprintf(stderr, "iqprobe: --n must be 16..%u\n", MAX_CAPTURE);
        return 2;
    }
    if (stamp < 1 || stamp > n) {
        fprintf(stderr, "iqprobe: --stamp must be 1..n\n");
        return 2;
    }
    bytes = width / 8;
    ns_count = n / stamp + 2;
    data = malloc((size_t)n * bytes);
    stamps = calloc(ns_count, sizeof *stamps);
    if (!data || !stamps)
        die("malloc");
    memset(data, 0, (size_t)n * bytes); /* fault the pages in before timing */
    if (mlockall(MCL_CURRENT | MCL_FUTURE) != 0)
        fprintf(stderr, "iqprobe: mlockall failed (%s); continuing\n", strerror(errno));

    if (cpu < 0)
        cpu = last_cpu();
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set) != 0)
        fprintf(stderr, "iqprobe: cannot pin to cpu %d (%s)\n", cpu, strerror(errno));
    if (rt) {
        struct sched_param sp = { .sched_priority = 50 };
        if (sched_setscheduler(0, SCHED_FIFO, &sp) != 0)
            fprintf(stderr, "iqprobe: SCHED_FIFO failed (%s)\n", strerror(errno));
    }

    base = map_block();
    off = addr - FENCE_LO;
    memset(&h, 0, sizeof h);
    h.magic = IQP_MAGIC;
    h.version = IQP_VERSION;
    h.addr = addr;
    h.width = width;
    h.n_reads = n;
    h.cpu = (uint32_t)cpu;
    h.flags = rt ? 1u : 0u;

    /* The hot loops: one per width so the compiler emits a single load per
     * sample. A stamp (read index + CLOCK_MONOTONIC) every `stamp` reads lets
     * the host place every read on a time axis and spot preemption gaps. */
    {
        uint32_t s = 0, k;
        h.t_start_ns = now_ns();
        for (i = 0; i < n; i += stamp) {
            uint32_t end = i + stamp < n ? i + stamp : n;
            stamps[s].index = i;
            stamps[s].ns = now_ns();
            s++;
            switch (width) {
            case 8: {
                volatile uint8_t *r = (volatile uint8_t *)(base + off);
                for (k = i; k < end; k++)
                    data[k] = *r;
                break;
            }
            case 16: {
                volatile uint16_t *r = (volatile uint16_t *)(base + off);
                uint16_t *d = (uint16_t *)data;
                for (k = i; k < end; k++)
                    d[k] = *r;
                break;
            }
            default: {
                volatile uint32_t *r = (volatile uint32_t *)(base + off);
                uint32_t *d = (uint32_t *)data;
                for (k = i; k < end; k++)
                    d[k] = *r;
                break;
            }
            }
        }
        stamps[s].index = n;
        stamps[s].ns = now_ns();
        s++;
        h.t_end_ns = stamps[s - 1].ns;
        h.n_stamps = s;
    }
    if (rt) {
        struct sched_param sp = { .sched_priority = 0 };
        sched_setscheduler(0, SCHED_OTHER, &sp);
    }

    fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        die(out);
    write_all(fd, &h, sizeof h, out);
    write_all(fd, data, (size_t)n * bytes, out);
    write_all(fd, stamps, (size_t)h.n_stamps * sizeof *stamps, out);
    if (fsync(fd) != 0)
        die("fsync");
    close(fd);

    {
        double secs = (double)(h.t_end_ns - h.t_start_ns) / 1e9;
        fprintf(stderr, "iqprobe: %u reads of 0x%08x (%u-bit) on cpu %d in %.3f s = %.2f M reads/s -> %s\n",
                n, addr, width, cpu, secs, secs > 0 ? n / secs / 1e6 : 0.0, out);
    }
    free(data);
    free(stamps);
    return 0;
}

/* --------------------------------------------------------------- spectrum */
/* Read-only RF-energy / power-spectrum sampler.
 *
 * The baseband sweep energy-detector result is a CPU-readable word
 * (default 0x60680528, byte-swapped 24-bit; see analysis/rtos-iq-hunt.md:
 * BB_SweepSkyEnergy / freq_sweep_isr). This mode samples it in a tight loop
 * per dwell window and logs power statistics, alongside a snapshot of a few
 * sweep-state registers so each row can be tagged with the firmware's channel
 * context. Point the goggles at a known transmitter / let them scan to turn
 * the time series into a power-vs-frequency spectrum.
 *
 * Output: TSV, one row per dwell. Strictly read-only (same fence as sweep).
 */
#define SPEC_MAX_STATE 16

static int cmd_spectrum(int argc, char **argv)
{
    uint32_t ereg = 0x60680528u;      /* energy word */
    uint32_t dwell_ms = 10, secs = 10;
    int swap = 1, bits = 24;
    const char *out = "/record/iqprobe/spectrum.tsv";
    uint32_t state[SPEC_MAX_STATE] = { 0x606805d0u, 0x6068037cu, 0x6068017cu, 0x60680440u };
    int n_state = 4;
    volatile uint8_t *base;
    uint32_t emask, off, i;
    FILE *res;
    uint64_t t_start;

    for (i = 0; (int)i < argc; i++) {
        if (!strcmp(argv[i], "--reg") && (int)i + 1 < argc)
            ereg = parse_u32(argv[++i], "--reg");
        else if (!strcmp(argv[i], "--dwell-ms") && (int)i + 1 < argc)
            dwell_ms = parse_u32(argv[++i], "--dwell-ms");
        else if (!strcmp(argv[i], "--secs") && (int)i + 1 < argc)
            secs = parse_u32(argv[++i], "--secs");
        else if (!strcmp(argv[i], "--bits") && (int)i + 1 < argc)
            bits = (int)parse_u32(argv[++i], "--bits");
        else if (!strcmp(argv[i], "--no-swap"))
            swap = 0;
        else if (!strcmp(argv[i], "--state") && (int)i + 1 < argc) {
            /* comma list of state registers, replaces defaults */
            char *s = argv[++i], *tok;
            n_state = 0;
            for (tok = strtok(s, ","); tok && n_state < SPEC_MAX_STATE; tok = strtok(NULL, ","))
                state[n_state++] = parse_u32(tok, "--state");
        } else if (!strcmp(argv[i], "--out") && (int)i + 1 < argc)
            out = argv[++i];
        else if (!strcmp(argv[i], "--mem") && (int)i + 1 < argc)
            mem_path = argv[++i];
        else
            usage();
    }
    if (dwell_ms == 0 || secs == 0 || bits < 1 || bits > 32)
        usage();
    check_addr(ereg, 32);
    for (i = 0; (int)i < n_state; i++)
        check_addr(state[i], 32);
    emask = bits >= 32 ? 0xffffffffu : ((1u << bits) - 1u);

    res = fopen(out, "w");
    if (!res)
        die(out);
    fprintf(res, "# iqprobe spectrum reg=0x%08x swap=%d bits=%d dwell_ms=%u secs=%u\n",
            ereg, swap, bits, dwell_ms, secs);
    fprintf(res, "# e_* are energy stats over the dwell; state regs read once/dwell (raw hex)\n");
    fprintf(res, "idx\tt_ms\te_mean\te_min\te_max\te_last\tn_upd\tn_rd");
    for (i = 0; (int)i < n_state; i++)
        fprintf(res, "\tr_%08x", state[i]);
    fprintf(res, "\n");

    base = map_block();
    off = ereg - FENCE_LO;
    t_start = now_ns();

    {
        uint32_t row = 0;
        uint64_t t_end_all = t_start + (uint64_t)secs * 1000000000ull;
        while (now_ns() < t_end_all) {
            volatile uint32_t *r = (volatile uint32_t *)(base + off);
            uint64_t dend = now_ns() + (uint64_t)dwell_ms * 1000000ull;
            uint64_t sum = 0;
            uint32_t v, prev, first = 1, mn = 0xffffffffu, mx = 0, last = 0;
            uint32_t n_rd = 0, n_upd = 0;
            prev = 0;
            while (now_ns() < dend) {
                v = *r;
                if (swap)
                    v = __builtin_bswap32(v);
                v &= emask;
                if (first) { prev = v; first = 0; }
                else if (v != prev) { n_upd++; prev = v; }
                if (v < mn) mn = v;
                if (v > mx) mx = v;
                sum += v;
                last = v;
                n_rd++;
            }
            if (n_rd == 0) { mn = 0; }
            fprintf(res, "%u\t%llu\t%llu\t%u\t%u\t%u\t%u\t%u",
                    row,
                    (unsigned long long)((now_ns() - t_start) / 1000000ull),
                    (unsigned long long)(n_rd ? sum / n_rd : 0),
                    mn, mx, last, n_upd, n_rd);
            for (i = 0; (int)i < n_state; i++)
                fprintf(res, "\t%08x", rd(base, state[i] - FENCE_LO, 32));
            fprintf(res, "\n");
            row++;
        }
        fflush(res);
        if (fsync(fileno(res)) != 0)
            die("fsync");
        fclose(res);
        fprintf(stderr, "iqprobe: spectrum %u rows over %u s -> %s\n", row, secs, out);
    }
    return 0;
}

/* ------------------------------------------------------------------ watch */

/* Round-robin watch: read every word of the range once per pass, for many
 * seconds, so each word is seen across whole TDD frames instead of one ~1 ms
 * window (the gap in the first sweeps). A sample tap changes on almost every
 * pass while the receiver runs (a pass takes ~0.1-0.5 ms, i.e. thousands of
 * samples); status/AGC words change on few passes. The first pass is
 * journalled per word so a read that hangs the SoC is named after a
 * power-cycle and skipped automatically on the next run. */
#define MAX_WATCH 4096u
static int cmd_watch(int argc, char **argv)
{
    uint32_t from = 0x60680000u, to = 0x60680800u, secs = 20;
    unsigned width = 16, n, i, k;
    const char *out = "/record/iqprobe/watch.tsv";
    char jpath[512] = "";
    uint32_t skip[64];
    unsigned nskip = 0, defskip = 1;
    static uint32_t addr[MAX_WATCH], prev[MAX_WATCH], first[MAX_WATCH], mn[MAX_WATCH],
        mx[MAX_WATCH], tog[MAX_WATCH], chg[MAX_WATCH], run[MAX_WATCH], maxrun[MAX_WATCH];
    volatile uint8_t *base;
    uint64_t t0, tend, passes = 0;
    uint32_t hung;
    FILE *res;
    int jfd;

    for (i = 0; i < (unsigned)argc; i++) {
        if (!strcmp(argv[i], "--from") && i + 1 < (unsigned)argc)
            from = parse_u32(argv[++i], "--from");
        else if (!strcmp(argv[i], "--to") && i + 1 < (unsigned)argc)
            to = parse_u32(argv[++i], "--to");
        else if (!strcmp(argv[i], "--secs") && i + 1 < (unsigned)argc)
            secs = parse_u32(argv[++i], "--secs");
        else if (!strcmp(argv[i], "--width") && i + 1 < (unsigned)argc)
            width = parse_u32(argv[++i], "--width");
        else if (!strcmp(argv[i], "--skip") && i + 1 < (unsigned)argc) {
            const char *v = argv[++i];
            if (!strcmp(v, "none"))
                defskip = 0;
            else if (nskip < 64)
                skip[nskip++] = parse_u32(v, "--skip");
        } else if (!strcmp(argv[i], "--out") && i + 1 < (unsigned)argc)
            out = argv[++i];
        else if (!strcmp(argv[i], "--mem") && i + 1 < (unsigned)argc)
            mem_path = argv[++i];
        else
            usage();
    }
    check_addr(from, width);
    if (to <= from || to > FENCE_HI || secs < 1 || secs > 3600) {
        fprintf(stderr, "iqprobe: bad --to or --secs (1..3600)\n");
        return 2;
    }
    /* Read-to-clear status/IRQ words the RTOS ISRs consume (see
     * analysis/rtos-iq-hunt.md): skipped unless --skip none. */
    if (defskip && nskip < 62) {
        skip[nskip++] = 0x60680000u;
        skip[nskip++] = 0x60680344u;
    }
    snprintf(jpath, sizeof jpath, "%s.cursor", out);
    hung = journal_cursor(jpath);
    if (hung >= from && hung < to && nskip < 64) {
        fprintf(stderr, "iqprobe: 0x%08x hung a previous run; skipping it\n", hung);
        skip[nskip++] = hung;
    }

    n = 0;
    for (uint32_t a = from; a + width / 8 <= to && n < MAX_WATCH; a += width / 8) {
        int s = 0;
        for (k = 0; k < nskip; k++)
            if (a >= (skip[k] & ~3u) && a < (skip[k] & ~3u) + 4)
                s = 1;
        if (!s)
            addr[n++] = a;
    }
    jfd = open(jpath, O_WRONLY | O_CREAT, 0644);
    if (jfd < 0)
        die(jpath);
    base = map_block();

    /* first pass: journalled, one word at a time */
    for (i = 0; i < n; i++) {
        journal_set(jfd, addr[i]);
        prev[i] = first[i] = mn[i] = mx[i] = rd(base, addr[i] - FENCE_LO, width);
    }
    journal_set(jfd, 0);
    close(jfd);

    t0 = now_ns();
    tend = t0 + (uint64_t)secs * 1000000000ull;
    while (now_ns() < tend) {
        for (unsigned rep = 0; rep < 64; rep++) {
            for (i = 0; i < n; i++) {
                uint32_t v = rd(base, addr[i] - FENCE_LO, width);
                if (v != prev[i]) {
                    chg[i]++;
                    tog[i] |= v ^ prev[i];
                    if (++run[i] > maxrun[i])
                        maxrun[i] = run[i];
                    prev[i] = v;
                    if (v < mn[i])
                        mn[i] = v;
                    if (v > mx[i])
                        mx[i] = v;
                } else {
                    run[i] = 0;
                }
            }
            passes++;
        }
    }
    {
        double dt = (double)(now_ns() - t0) / 1e9;
        double pass_us = passes ? dt * 1e6 / (double)passes : 0;
        res = fopen(out, "w");
        if (!res)
            die(out);
        fprintf(res, "# iqprobe watch from=0x%08x to=0x%08x width=%u secs=%u passes=%llu pass_us=%.1f\n",
                from, to, width, secs, (unsigned long long)passes, pass_us);
        fprintf(res, "# addr\tfirst\tmin\tmax\tchanges\tchg_frac\tmax_run\ttoggle\tflag\n");
        for (i = 0; i < n; i++) {
            double frac = passes ? (double)chg[i] / (double)passes : 0;
            /* TAP?: changes on a large share of passes, in long runs, with
             * many bits toggling -- what a free-running sample register does
             * while the receiver is on. */
            const char *flag = (frac > 0.05 && maxrun[i] >= 32 &&
                                __builtin_popcount(tog[i]) >= 8) ? "TAP?" :
                               chg[i] ? "slow" : "-";
            fprintf(res, "%08x\t%08x\t%08x\t%08x\t%u\t%.4f\t%u\t%08x\t%s\n", addr[i],
                    first[i], mn[i], mx[i], chg[i], frac, maxrun[i], tog[i], flag);
        }
        fflush(res);
        fsync(fileno(res));
        fclose(res);
        fprintf(stderr, "iqprobe: watch %u words x %llu passes (%.1f us/pass) -> %s\n", n,
                (unsigned long long)passes, pass_us, out);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2)
        usage();
    if (!strcmp(argv[1], "sweep"))
        return cmd_sweep(argc - 2, argv + 2);
    if (!strcmp(argv[1], "capture"))
        return cmd_capture(argc - 2, argv + 2);
    if (!strcmp(argv[1], "watch"))
        return cmd_watch(argc - 2, argv + 2);
    if (!strcmp(argv[1], "spectrum"))
        return cmd_spectrum(argc - 2, argv + 2);
    usage();
    return 2;
}

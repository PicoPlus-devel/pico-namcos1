/*
 * Host harness for the Namco System 1 core: runs a set for a number of frames
 * and writes PPM frames, the sound as WAV and per-frame hashes.
 *
 *   ns1_host <romroot> <set> <frames> <dump-every-N> [outdir] [options]
 *
 * <romroot> holds the games' folders as on the SD card (GALAGA88, ...);
 * <set> is a MAME set name of one of the six games, or its folder.
 *
 *   --variant N    the version (the set's order); by default the first found
 *   --view V       0 raster, 1 turned half round, 2 ROT90, 3 ROT270 (default:
 *                  the game's rotation)
 *   --wav FILE     the sound (stereo, 16-bit, 44.1 kHz)
 *   --hash FILE    per frame a CRC32 of the RAM the CPUs share
 *   --coin F       a coin at frame F (6 frames); --start F: 1P start
 *   --play F       from frame F: mostly right, button 1 often, button 2 now
 *                  and then
 *   --keys F:MASK  inputs MASK (NS1_IN_*, hex) held from frame F for 6 frames
 *   --hold MASK F G  inputs MASK held from frame F to frame G (up to 8)
 *   --test F G     the service mode switch held from frame F to G
 *   --dsw N        the DIP switches (set bits on)
 *   --opts N       the port's own options (NS1_OPT_*; default: as the
 *                  arcade, the flashes shown)
 *   --sndmask M    what is heard: bit 0 the YM2151, 1 the CUS30, 2 the DACs
 *   --stats N      the CPUs' PCs and cycles every N frames
 *   --draw         every frame drawn (not written): the drawing's time
 *   --lum FILE     every frame drawn, its mean brightness (0-255) a line: to
 *                  find full-screen flashes
 *
 * From pico-toaplan's tp_host.c.
 */
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "ns1.h"
#include "ns1_internal.h"

#define SAMPLERATE 44100
#define SAMPLES_PER_FRAME (SAMPLERATE / 60)

const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "detect_leaks=0";
}

/* --- stdio implementation of ns1_io_t ---------------------------------------- */

static int host_list_dir(void *ctx, const char *dir, ns1_dir_cb cb, void *arg)
{
    (void)ctx;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL)
    {
        if (e->d_name[0] == '.')
            continue;
        char path[1024];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0)
            continue;
        cb(arg, e->d_name, (uint32_t)st.st_size, S_ISDIR(st.st_mode));
    }
    closedir(d);
    return 1;
}

static void *host_open(void *ctx, const char *path)
{
    (void)ctx;
    return fopen(path, "rb");
}

static uint32_t host_size(void *ctx, void *f)
{
    (void)ctx;
    long cur = ftell((FILE *)f);
    fseek((FILE *)f, 0, SEEK_END);
    long n = ftell((FILE *)f);
    fseek((FILE *)f, cur, SEEK_SET);
    return (uint32_t)n;
}

static int host_read_at(void *ctx, void *f, uint32_t ofs, void *buf, uint32_t len)
{
    (void)ctx;
    if (fseek((FILE *)f, ofs, SEEK_SET) != 0)
        return -1;
    return (int)fread(buf, 1, len, (FILE *)f);
}

static void host_close(void *ctx, void *f)
{
    (void)ctx;
    fclose((FILE *)f);
}

static const ns1_io_t io = {NULL, host_list_dir, host_open, host_size, host_read_at, host_close, NULL, NULL};

static uint32_t data_total;
static void *host_alloc(uint32_t size)
{
    data_total += size;
    return malloc(size);
}

static void *fast_alloc(uint32_t size)
{
    return calloc(1, size);
}

/* --- Output -------------------------------------------------------------------------- */

static void dump_ppm(const char *outdir, int frame, const uint16_t *fb, int w, int h)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/frame_%05d.ppm", outdir, frame);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++)
    {
        const uint16_t p = fb[i];
        const uint8_t rgb[3] = {(uint8_t)(((p >> 10) & 31) * 255 / 31), (uint8_t)(((p >> 5) & 31) * 255 / 31),
                                (uint8_t)((p & 31) * 255 / 31)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void wav_header(FILE *f, uint32_t samples)
{
    const uint32_t bytes = samples * 4;
    uint8_t h[44] = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                     0x44, 0xac, 0, 0, 0x10, 0xb1, 2, 0, 4, 0, 16, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0};
    const uint32_t riff = bytes + 36;
    memcpy(h + 4, &riff, 4);
    memcpy(h + 40, &bytes, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, size_t n)
{
    crc = ~crc;
    while (n--)
    {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

/* --- Main -------------------------------------------------------------------------- */

typedef struct
{
    uint32_t mask;
    int from, to;
} hold_t;

int main(int argc, char **argv)
{
    if (argc < 5)
    {
        fprintf(stderr, "usage: %s <romroot> <set> <frames> <dump-every-N> [outdir] [options]\n", argv[0]);
        return 1;
    }
    const char *romroot = argv[1], *setname = argv[2];
    const int frames = atoi(argv[3]), every = atoi(argv[4]);
    const char *outdir = ".";
    int a = 5;
    if (argc > 5 && argv[5][0] != '-')
        outdir = argv[a++];
    int variant = -1, view = -1, coin = -1, start = -1, play = -1, stats_every = 0;
    int dsw = 0;
    int opts = NS1_OPT_FLASHES; /* as the arcade */
    const char *wav_path = NULL, *hash_path = NULL;
    hold_t holds[16];
    int nholds = 0;
    int draw_all = 0;
    FILE *lum = NULL;
    double draw_secs = 0;
    for (; a < argc; a++)
    {
        if (!strcmp(argv[a], "--variant") && a + 1 < argc)
            variant = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--view") && a + 1 < argc)
            view = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--wav") && a + 1 < argc)
            wav_path = argv[++a];
        else if (!strcmp(argv[a], "--hash") && a + 1 < argc)
            hash_path = argv[++a];
        else if (!strcmp(argv[a], "--coin") && a + 1 < argc)
            coin = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--start") && a + 1 < argc)
            start = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--play") && a + 1 < argc)
            play = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--dsw") && a + 1 < argc)
            dsw = (int)strtol(argv[++a], NULL, 0);
        else if (!strcmp(argv[a], "--opts") && a + 1 < argc)
            opts = (int)strtol(argv[++a], NULL, 0);
        else if (!strcmp(argv[a], "--sndmask") && a + 1 < argc)
            ns1_snd_mask = (int)strtol(argv[++a], NULL, 0);
        else if (!strcmp(argv[a], "--stats") && a + 1 < argc)
            stats_every = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--keys") && a + 1 < argc && nholds < 16)
        {
            const char *s = argv[++a];
            const int f = atoi(s);
            const char *c = strchr(s, ':');
            holds[nholds++] = (hold_t){c ? (uint32_t)strtoul(c + 1, NULL, 16) : 0, f, f + 6};
        }
        else if (!strcmp(argv[a], "--hold") && a + 3 < argc && nholds < 16)
        {
            const uint32_t mk = (uint32_t)strtoul(argv[a + 1], NULL, 16);
            holds[nholds++] = (hold_t){mk, atoi(argv[a + 2]), atoi(argv[a + 3])};
            a += 3;
        }
        else if (!strcmp(argv[a], "--draw"))
            draw_all = 1;
        else if (!strcmp(argv[a], "--lum") && a + 1 < argc)
        {
            lum = fopen(argv[++a], "w");
            draw_all = 1;
        }
        else if (!strcmp(argv[a], "--test") && a + 2 < argc && nholds < 16)
        {
            holds[nholds++] = (hold_t){NS1_IN_TEST, atoi(argv[a + 1]), atoi(argv[a + 2])};
            a += 2;
        }
        else
        {
            fprintf(stderr, "unknown option %s\n", argv[a]);
            return 1;
        }
    }

    int set = -1;
    for (int s = 0; s < NS1_SET_COUNT && set < 0; s++)
    {
        if (!strcasecmp(setname, ns1_sets[s].folder))
            set = s;
        for (int v = 0; v < ns1_sets[s].nvariants; v++)
            if (!strcmp(setname, ns1_sets[s].variant_set[v]))
            {
                set = s;
                if (variant < 0)
                    variant = v;
            }
    }
    if (set < 0)
    {
        fprintf(stderr, "unknown set %s\n", setname);
        return 1;
    }
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s/%s", romroot, ns1_sets[set].folder);
    const ns1_files_t found = ns1_probe((ns1_set_id_t)set, &io, dir);
    if (variant < 0)
        variant = ns1_variant_found((ns1_set_id_t)set, found);
    if (variant < 0)
    {
        fprintf(stderr, "%s: incomplete (%d of %d files)\n", ns1_sets[set].title, __builtin_popcountll(found),
                ns1_sets[set].nfiles);
        return 1;
    }
    ns1_init(NS1_FMT_RGB555, SAMPLERATE);
    const uint8_t *parts[NS1_P_COUNT];
    uint32_t sizes[NS1_P_COUNT];
    const clock_t t0 = clock();
    const ns1_files_t got = ns1_load((ns1_set_id_t)set, variant, &io, dir, host_alloc, free, parts, sizes);
    if (got != ns1_variant_files((ns1_set_id_t)set, variant))
    {
        fprintf(stderr, "%s: load failed\n", ns1_sets[set].variant_set[variant]);
        return 1;
    }
    if (!ns1_start((ns1_set_id_t)set, variant, parts, sizes, fast_alloc, host_alloc))
    {
        fprintf(stderr, "start failed\n");
        return 1;
    }
    printf("%s (%s, %s): loaded in %.0f ms, %u KB of data\n", ns1_sets[set].title, ns1_sets[set].variant_set[variant],
           ns1_sets[set].variant_name[variant], (double)(clock() - t0) * 1000.0 / CLOCKS_PER_SEC, data_total / 1024);
    uint8_t ports[NS1_DIP_PORTS];
    ns1_dip_defaults((ns1_set_id_t)set, variant, ports);
    ports[NS1_DIP_DSW] = (uint8_t)dsw;
    ports[NS1_DIP_OPTS] = (uint8_t)opts;
    ns1_set_dips(ports);
    if (view < 0)
    {
        const int rot = ns1_sets[set].rot[variant];
        view = rot == 180 ? NS1_VIEW_TURNED : rot == 90 ? NS1_VIEW_ROT90 : rot == 270 ? NS1_VIEW_ROT270 : NS1_VIEW_RASTER;
    }
    ns1_set_view((ns1_view_t)view);
    const int w = ns1_view_w(), h = ns1_view_h();
    uint16_t *fb = calloc((size_t)w * h, 2);

    FILE *wav = wav_path ? fopen(wav_path, "wb") : NULL;
    if (wav)
        wav_header(wav, 0);
    FILE *hash = hash_path ? fopen(hash_path, "w") : NULL;
    static int16_t audio[SAMPLES_PER_FRAME * 2];
    double cyc_sum[4] = {0};
    int nv_frames = 0;
    uint32_t cyc_max[4] = {0};
    uint32_t samples = 0;
    const clock_t t1 = clock();
    for (int f = 0; f < frames; f++)
    {
        uint32_t in = 0;
        if (coin >= 0 && f >= coin && f < coin + 6)
            in |= NS1_IN_COIN1;
        if (start >= 0 && f >= start && f < start + 6)
            in |= NS1_IN_START1;
        if (play >= 0 && f >= play)
        {
            const int k = f - play;
            in |= (k % 200) < 150 ? NS1_IN_RIGHT : NS1_IN_LEFT;
            if ((k % 24) < 8)
                in |= NS1_IN_B1;
            if ((k % 90) < 10)
                in |= NS1_IN_B2;
            if ((k % 300) > 250)
                in |= NS1_IN_UP;
        }
        for (int i = 0; i < nholds; i++)
            if (f >= holds[i].from && f < holds[i].to)
                in |= holds[i].mask;
        ns1_run_frame(in);
        for (int c = 0; c < 4; c++)
        {
            const uint32_t r = ns1_stats()->cycles_run[c];
            cyc_sum[c] += r;
            if (f >= 300 && r > cyc_max[c])
                cyc_max[c] = r;
        }
        const ns1_event_t *ev;
        const int nev = ns1_take_events(&ev);
        if (getenv("NS1_EVDUMP") && f == atoi(getenv("NS1_EVDUMP")))
            for (int k = 0; k < nev; k++)
                fprintf(stderr, "ev %d cyc %u what %03x val %02x\n", k, NS1_EV_CYCLE(ev[k]), NS1_EV_WHAT(ev[k]),
                        NS1_EV_VALUE(ev[k]));
        ns1_sound_frame(ev, nev, audio, SAMPLES_PER_FRAME);
        if (wav)
        {
            fwrite(audio, 4, SAMPLES_PER_FRAME, wav);
            samples += SAMPLES_PER_FRAME;
        }
        if (hash)
        {
            uint32_t c = crc32_update(0, ns1_m.work, 0x8000);
            c = crc32_update(c, ns1_m.tiles, 0x8000);
            c = crc32_update(c, ns1_m.triram, 0x800);
            c = crc32_update(c, ns1_m.sprites, 0x800);
            c = crc32_update(c, ns1_m.sndram, 0x2000);
            fprintf(hash, "%d %08x\n", f, c);
        }
        if (draw_all)
        {
            const clock_t d0 = clock();
            const int pic = ns1_render_begin();
            ns1_render_rows(pic, fb, w, 0, h);
            draw_secs += (double)(clock() - d0) / CLOCKS_PER_SEC;
            if (lum)
            {
                /* RGB555: the mean of (r + g + b) / 3, 0-255 */
                uint64_t sum = 0;
                for (int k = 0; k < w * h; k++)
                {
                    const uint16_t c = fb[k];
                    sum += ((c >> 10) & 31) + ((c >> 5) & 31) + (c & 31);
                }
                fprintf(lum, "%d %.1f\n", f, (double)sum * 255.0 / (3.0 * 31.0 * w * h));
            }
        }
        if (every > 0 && (f % every == 0 || f == frames - 1))
        {
            const int pic = ns1_render_begin();
            ns1_render_rows(pic, fb, w, 0, h);
            dump_ppm(outdir, f, fb, w, h);
        }
        {
            int changed = 0;
            ns1_backup(&changed);
            nv_frames += changed;
        }
        if (stats_every > 0 && f % stats_every == 0)
        {
            const ns1_stats_t *st = ns1_stats();
            printf("frame %5d pc %04x %04x %04x %04x flip %d events %d wdog %u\n", f, st->pc[0], st->pc[1],
                   st->pc[2], st->pc[3], ns1_flip, nev, st->watchdog_resets);
        }
    }
    const double secs = (double)(clock() - t1) / CLOCKS_PER_SEC;
    printf("%d frames in %.2f s (%.0f fps); watchdog resets %u, events max %u dropped %u\n", frames, secs,
           frames / (secs > 0 ? secs : 1), ns1_stats()->watchdog_resets, ns1_stats()->max_events,
           ns1_stats()->events_dropped);
    printf("cycles run a frame (of %d), avg/max from frame 300: main %.0f/%u sub %.0f/%u sound %.0f/%u mcu %.0f/%u\n",
           NS1_FRAME_CYCLES, cyc_sum[0] / frames, cyc_max[0], cyc_sum[1] / frames, cyc_max[1], cyc_sum[2] / frames,
           cyc_max[2], cyc_sum[3] / frames, cyc_max[3]);
    printf("the EEPROM changed in %d frames\n", nv_frames);
    if (draw_all)
        printf("drawing: %.1f us a frame\n", draw_secs * 1e6 / frames);
    if (getenv("NS1_PEEK"))
    {
        /* NS1_PEEK=cpu:addr:len: the bytes the CPU sees there, into
         * <outdir>/peek.bin, for a disassembler */
        extern uint8_t ns1_peek(int c, uint16_t addr);
        int c = 0;
        unsigned ad = 0, len = 0;
        sscanf(getenv("NS1_PEEK"), "%d:%x:%x", &c, &ad, &len);
        char path[1024];
        snprintf(path, sizeof(path), "%s/peek.bin", outdir);
        FILE *pf = fopen(path, "wb");
        if (pf)
        {
            for (unsigned k = 0; k < len; k++)
                fputc(ns1_peek(c, (uint16_t)(ad + k)), pf);
            fclose(pf);
        }
    }
    {
        const ns1_stats_t *st = ns1_stats();
        for (int c = 0; c < 3; c++)
            printf("cpu %d: set aside %u, woken by writes %u, hidden reads %u, lines %u; no loop %u, not set aside %u\n", c,
                   st->parks[c], st->wake_write[c], st->wake_read[c], st->wake_line[c], st->park_none[c],
                   st->park_fail_bad[c]);
    }
    if (lum)
        fclose(lum);
    if (wav)
    {
        wav_header(wav, samples);
        fclose(wav);
    }
    if (hash)
        fclose(hash);
    free(fb);
    return 0;
}

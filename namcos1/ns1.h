/*
 * Namco System 1, after MAME's namco/namcos1.cpp (license BSD-3-Clause,
 * copyright-holders Ernesto Corvi) and the devices it uses: the board as
 * pico-namcos1 emulates it, plain C/C++ with no Pico dependencies, shared by
 * the firmware and the host harness.
 *
 *   - the main, sub and sound CPUs (MC6809E, 1.536 MHz) and the MCU
 *     (HD63701V0, 1.536 MHz), run in turn in slices of MAME's length;
 *   - the C117 MMU, the key chips, the MCU's inputs, DIP switches, EEPROM and
 *     DACs;
 *   - the C123 tile layers, the CUS39/48 sprites and the C116 palette
 *     (ns1_video.c);
 *   - the YM2151, the CUS30 and the two DACs (ns1_sound.c), rendered from the
 *     frame's events (on the board: by core 1).
 */
#ifndef NS1_CORE_H
#define NS1_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The picture: 288 x 224 (MAME's visible area), in a 320 x 240 canvas. */
#define NS1_PIC_W 288
#define NS1_PIC_H 224

typedef enum
{
    NS1_SET_GALAGA88 = 0,
    NS1_SET_PACMANIA,
    NS1_SET_SPLATTER,
    NS1_SET_DSPIRIT,
    NS1_SET_SHADOWLD,
    NS1_SET_DANGSEED,
    NS1_SET_COUNT
} ns1_set_id_t;

typedef enum
{
    NS1_FMT_RGB555 = 0, /* HSTX */
    NS1_FMT_RGB444      /* DVI */
} ns1_fmt_t;

/* Inputs: the controls as the MCU reads them (CONTROL0/1 and COIN), set
 * bits pressed. */
#define NS1_IN_RIGHT 0x01
#define NS1_IN_LEFT 0x02
#define NS1_IN_DOWN 0x04
#define NS1_IN_UP 0x08
#define NS1_IN_B1 0x10
#define NS1_IN_B2 0x20
#define NS1_IN_B3 0x40
#define NS1_IN_P2(b) ((uint32_t)(b) << 8)
#define NS1_IN_START1 0x10000u
#define NS1_IN_START2 0x20000u
#define NS1_IN_COIN1 0x40000u
#define NS1_IN_COIN2 0x80000u
#define NS1_IN_SERVICE 0x100000u /* the service coin (COIN bit 6) */
#define NS1_IN_TEST 0x80000000u  /* DIP switch 1, the service mode, held */

/* --- Reading files ----------------------------------------------------------- */

typedef void (*ns1_dir_cb)(void *arg, const char *name, uint32_t size, int is_dir);

typedef struct
{
    void *ctx;
    /* Calls cb for every entry of dir; returns 0 when dir cannot be opened. */
    int (*list_dir)(void *ctx, const char *dir, ns1_dir_cb cb, void *arg);
    void *(*open)(void *ctx, const char *path);
    uint32_t (*size)(void *ctx, void *file);
    /* Returns the number of bytes read, or -1. */
    int (*read_at)(void *ctx, void *file, uint32_t offset, void *buf, uint32_t len);
    void (*close)(void *ctx, void *file);
    /* The loader's scratch memory, all freed before it returns. NULL for
     * malloc and free. */
    void *(*alloc)(void *ctx, uint32_t size);
    void (*free)(void *ctx, void *p);
} ns1_io_t;

/* --- The ROM sets ------------------------------------------------------------ */

/* MAME's regions */
typedef enum
{
    NS1_R_SOUND = 0, /* the sound CPU's 128 KB */
    NS1_R_MAIN,      /* the program ROMs, eight slots of 512 KB (PRG0-7) */
    NS1_R_MCU,       /* the MCU's internal 4 KB */
    NS1_R_VOICE,     /* the MCU's voice ROMs, six of 128 KB */
    NS1_R_MASK,      /* the tiles' transparency masks, 128 KB */
    NS1_R_CHR,       /* the tiles, 8 bits a pixel, 1 MB */
    NS1_R_SPR,       /* the sprites, 4 bits a pixel, 1 MB */
    NS1_R_COUNT
} ns1_region_t;

typedef struct
{
    const char *name; /* MAME's name, for messages */
    uint32_t crc;
    uint32_t size;
    uint8_t region;  /* ns1_region_t */
    uint32_t offset; /* in the region */
    /* the bytes the file repeats through from its offset (MAME's
     * ROM_LOAD_512, _1024, _HS); its size for a plain ROM_LOAD */
    uint32_t span;
    /* 0: every variant of the set needs the file; else the variants (bit v)
     * whose own file it is */
    uint16_t variants;
} ns1_romfile_t;

#define NS1_MAX_VARIANTS 3

/* The game-specific inits (MAME's init_*): the key chip */
typedef enum
{
    NS1_INIT_GALAGA88 = 0,
    NS1_INIT_PACMANIA,
    NS1_INIT_SPLATTER,
    NS1_INIT_DSPIRIT,
    NS1_INIT_SHADOWLD,
    NS1_INIT_DANGSEED
} ns1_init_t;

/* The settings menu's rows: the DIP switches (one byte, set bits on) and the
 * port's own options. */
typedef enum
{
    NS1_DIP_DSW = 0, /* SW1-8 in bits 0-7, a set bit a switch turned on */
    NS1_DIP_OPTS,    /* NS1_OPT_* */
    NS1_DIP_PORTS
} ns1_dip_port_t;

/* The port's own options (NS1_DIP_OPTS); they apply at once.
 * NS1_OPT_FLASHES: a game's full-screen flashes shown (Dragon Spirit's
 * lightning at the start of a game); off, the picture leaves them out (the
 * game runs the same). */
#define NS1_OPT_FLASHES 0x01

typedef struct
{
    const char *label;        /* "Stage select" */
    const char *help;         /* at most 40 characters */
    uint8_t port;             /* ns1_dip_port_t */
    uint8_t mask;             /* its bits in that port */
    uint8_t count;            /* its choices */
    const char *const *names; /* what each choice is shown as */
    const uint8_t *values;    /* the bits of each choice */
} ns1_dip_t;

typedef struct
{
    const char *title;   /* "Galaga '88" */
    const char *folder;  /* below /roms/arcade: "GALAGA88" */
    const char *mameset; /* "galaga88": the zip the set is usually found in */
    const char *variant_set[NS1_MAX_VARIANTS];
    const char *variant_name[NS1_MAX_VARIANTS];
    uint8_t nvariants;
    const ns1_romfile_t *files;
    uint8_t nfiles;
    uint16_t rot[NS1_MAX_VARIANTS];   /* MAME's rotation: 0, 90, 180 or 270 */
    uint8_t init[NS1_MAX_VARIANTS];   /* ns1_init_t */
} ns1_set_info_t;

extern const ns1_set_info_t ns1_sets[NS1_SET_COUNT];

/* The rows of a variant (the parent of Splatterhouse has one more). */
const ns1_dip_t *ns1_variant_dips(ns1_set_id_t set, int variant, int *count);
/* The ports a variant starts with: MAME's defaults (all switches off). */
void ns1_dip_defaults(ns1_set_id_t set, int variant, uint8_t *ports);
int ns1_dip_choice(const ns1_dip_t *d, const uint8_t *ports);
void ns1_dip_select(const ns1_dip_t *d, uint8_t *ports, int choice);

typedef uint64_t ns1_files_t;
ns1_files_t ns1_variant_files(ns1_set_id_t set, int v);
int ns1_variant_found(ns1_set_id_t set, ns1_files_t found);
int ns1_variant_nearest(ns1_set_id_t set, ns1_files_t found);
/* The files of the set in dir (its zips or the files themselves, by name and
 * size; their CRCs are checked when they are loaded). */
ns1_files_t ns1_probe(ns1_set_id_t set, const ns1_io_t *io, const char *dir);

/* What the machine runs from, built by ns1_load in memory from alloc. */
typedef enum
{
    NS1_P_MAIN = 0, /* ns1_main_part_t, then the program slots' data */
    NS1_P_SOUND,    /* 128 KB */
    NS1_P_MCU,      /* 4 KB */
    NS1_P_VOICE,    /* 768 KB: MAME's region, the repeats filled in */
    NS1_P_MASK,     /* 128 KB */
    NS1_P_CHR,      /* 1 MB */
    NS1_P_SPR,      /* 1 MB */
    NS1_P_COUNT
} ns1_part_t;

/* NS1_P_MAIN's head: where each program slot's data is in the part (0: an
 * empty slot, read as 0) and its size less 1 (the data repeats through the
 * slot's 512 KB). PRG7 is stored with MAME's driver_init swap made. */
typedef struct
{
    uint32_t offset[8];
    uint32_t mask[8];
} ns1_main_part_t;

ns1_files_t ns1_load(ns1_set_id_t set, int v, const ns1_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                     void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes);
/* Called by ns1_load after each file: the bytes loaded and to load. NULL:
 * none. */
extern void (*ns1_load_progress)(uint32_t done, uint32_t total);

/* --- The machine ------------------------------------------------------------- */

void ns1_init(ns1_fmt_t fmt, int samplerate);

typedef void *(*ns1_alloc_fn)(uint32_t size);

/* What ns1_start takes, once, kept across sets: from fast (SRAM) the RAM the
 * CPUs share, their work RAM; from slow (PSRAM) the tile RAM, the palette's
 * colours and the sound CPU's RAM. */
#define NS1_FAST_BYTES (0x8000 + 0x800 + 0x800 + 0x400 + 0x800 + 0x800)
#define NS1_SLOW_BYTES (0x8000 + 3 * 0x2000 + 0x2000)

/* Starts a variant from its parts; fast (SRAM) for the hot memory, slow
 * (PSRAM) for the rest. Returns 0 when memory is short. */
int ns1_start(ns1_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
              ns1_alloc_fn fast, ns1_alloc_fn slow);
int ns1_running(void); /* the set running, or -1 */
uint32_t ns1_fast_bytes(void);
void ns1_reset(void);
void ns1_set_dips(const uint8_t *ports);

/* 25,344 cycles of each CPU a frame: 264 lines of 96 */
#define NS1_LINES 264
#define NS1_LINE_CYCLES 96
#define NS1_FRAME_CYCLES (NS1_LINES * NS1_LINE_CYCLES)

/* Runs a frame from the start of vblank (line 240) with these inputs. */
void ns1_run_frame(uint32_t inputs);

/* The EEPROM (the MCU's 2 KB at c800): what the game keeps across
 * power-offs. ns1_backup() is its bytes; *changed: written since the last
 * call (then cleared). Load it after ns1_start(), before the first frame. */
uint8_t *ns1_backup(int *changed);
#define NS1_BACKUP_BYTES 2048

/* --- Sound: the frame's events ---------------------------------------------- */

/* A write of a CPU to the sound: bits 0-14 its cycle in the frame, 15-23
 * what was written (a CUS30 offset 0-0x13f, its waveforms and voices, or one
 * of the NS1_EV_* after them), 24-31 the value. Four bytes: core1 keeps three
 * frames of them. */
typedef uint32_t ns1_event_t;

#define NS1_EV_CUS30_END 0x140 /* what below it: the CUS30 offset */
#define NS1_EV_YM_ADDR 0x140
#define NS1_EV_YM_DATA 0x141
#define NS1_EV_DAC0 0x142
#define NS1_EV_DAC1 0x143
#define NS1_EV_DAC_GAIN 0x144 /* MCU port 2 */
#define NS1_EV(cycle, what, value) ((uint32_t)(cycle) | (uint32_t)(what) << 15 | (uint32_t)(value) << 24)
#define NS1_EV_CYCLE(e) ((e) & 0x7fffu)
#define NS1_EV_WHAT(e) ((e) >> 15 & 0x1ffu)
#define NS1_EV_VALUE(e) ((uint8_t)((e) >> 24))
#define NS1_MAX_EVENTS 2048 /* the most seen in a frame: 1115 */

/* The frame's events, in order of time; valid until the next ns1_run_frame. */
int ns1_take_events(const ns1_event_t **events);
/* The sound of a frame from its events: n stereo samples. */
void ns1_sound_frame(const ns1_event_t *events, int nevents, int16_t *audio, int n);
void ns1_sound_init(int samplerate);
void ns1_sound_reset(void);
/* The host harness: what is heard (bit 0 the YM2151, 1 the CUS30, 2 the DACs) */
extern int ns1_snd_mask;

/* --- Video -------------------------------------------------------------------- */

/* How the picture is drawn: the raster as it is (288 x 224), turned half
 * round (MAME's ROT180), or turned to stand (224 x 288): a quarter turn
 * clockwise (ROT90) or counter-clockwise (ROT270). main.cpp picks the view
 * from the game's rotation and the Tate setting. */
typedef enum
{
    NS1_VIEW_RASTER = 0,
    NS1_VIEW_TURNED,
    NS1_VIEW_ROT90,
    NS1_VIEW_ROT270
} ns1_view_t;

void ns1_set_view(ns1_view_t view);
int ns1_view_w(void);
int ns1_view_h(void);
/* Takes the picture of the frame just run, for the view set: the colours,
 * the sprites and the layers' settings, into one of two buffers, used in
 * turn; returns it. The tile RAM is read when the rows are drawn. */
int ns1_render_begin(void);
/* Draws rows y0..y1-1 of picture pic into dst, pitch in pixels. A buffer
 * may be drawn until the second ns1_render_begin after the one that took
 * it. */
void ns1_render_rows(int pic, uint16_t *dst, int pitch, int y0, int y1);

/* --- Statistics ----------------------------------------------------------------- */

typedef struct
{
    uint16_t pc[4]; /* main, sub, sound, MCU */
    uint32_t cycles_run[4], spins[4];
    uint32_t max_events, events_dropped;
    uint32_t watchdog_resets;
    /* CPUs set aside: how often, and what woke them (a write, a hidden
     * read, an interrupt line, other) */
    uint32_t parks[3], wake_write[3], wake_read[3], wake_line[3];
    uint32_t park_fail_bad[3], park_none[3];
} ns1_stats_t;

const ns1_stats_t *ns1_stats(void);

#ifdef __cplusplus
}
#endif

#endif

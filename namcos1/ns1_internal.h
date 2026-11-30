/*
 * The machine's state, shared by ns1.cpp, ns1_video.c and the host harness.
 */
#ifndef NS1_INTERNAL_H
#define NS1_INTERNAL_H

#include <stdint.h>
#include "ns1.h"
#include "ns1_port.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The tile layers' control registers (MAME's namco_c123tmap control8) */
#define NS1_CTRL_BYTES 32

typedef struct
{
    int set, variant;
    const ns1_set_info_t *info;
    const uint8_t *part[NS1_P_COUNT];
    uint32_t part_size[NS1_P_COUNT];
    ns1_main_part_t slots; /* the program slots (NS1_P_MAIN's head) */

    /* memory the CPUs share (fast: SRAM) */
    uint8_t *work;    /* 32 KB, virtual $300000 */
    uint8_t *tiles;   /* 32 KB, virtual $2F0000: the C123's tile words, big-endian */
    uint8_t *scratch; /* 2 KB, $2FC000 */
    uint8_t *sprites; /* 2 KB, $2FC800 */
    uint8_t *cus30;   /* 1 KB, $2FE000: waveforms, voices, shared RAM */
    uint8_t *triram;  /* 2 KB, $2FF000 */
    uint8_t *sndram;  /* 8 KB, the sound CPU's $8000 */
    uint8_t *nvram;   /* 2 KB, the MCU's $C800 (the EEPROM) */
    uint8_t *pal;     /* the C116: red, green, blue, 0x2000 pens each */
    uint8_t ctrl[NS1_CTRL_BYTES];
    uint16_t pal_regs[8]; /* the C116's registers: 0-3 the clipping window */
    uint8_t copy_sprites; /* $7F2 of the sprite RAM written since the last copy */

    /* the C117 */
    uint32_t bank[2][8]; /* virtual address of each 8 KB bank, main and sub */
    uint8_t subres;      /* $F000 bit 0: 0 holds sub, sound and MCU in reset */
    uint8_t mcu_patch;   /* MAME's mcu_patch_w */

    /* the key chip */
    uint8_t key[8];
    uint16_t key_quotient, key_remainder, key_high;
    uint32_t rng;

    /* sound CPU and MCU banks */
    uint8_t snd_bank;
    uint8_t mcu_bank;

    /* inputs and switches */
    uint32_t inputs;
    uint8_t dsw, opts;

    /* the watchdog: the frame each of main, sub and sound last kicked it */
    uint32_t wdog_kick[3];

    uint32_t frame;
    uint8_t nvram_changed;
    /* Dragon Spirit's lightning (NS1_OPT_FLASHES): the frame its code last
     * set layer 0's palette bank, and the main CPU's count of that */
    uint32_t flash_frame;
    uint32_t flash_hits;

    ns1_stats_t stats;
    uint32_t fast_bytes;
} ns1_machine_t;

extern ns1_machine_t ns1_m;

/* NS1_FRAME_STATS: the cycles (main.cpp's ns1_cycles(), the DWT counter)
 * spent per part of a frame, summed until main.cpp clears them. ns1_prof[]:
 * 0-3 the main, sub and sound CPUs' and the MCU's runs (a CPU brought up to
 * time within another's run counts as its own), 4 the whole ns1_run_frame,
 * 5 the sound (core1), 6 the sprites, 7 the tile layers, 8 the drawing
 * (ns1_render_rows), 9 the pens to colours, 10 ns1_render_begin, 11 the
 * YM2151's timers on core0. */
#define NS1_NPROF 13
#if NS1_FRAME_STATS
extern uint32_t ns1_prof[NS1_NPROF];
uint32_t ns1_cycles(void);
#define NS1_PROF_START(t) const uint32_t t = ns1_cycles()
#define NS1_PROF_ADD(i, t) (ns1_prof[i] += ns1_cycles() - (t))
#else
#define NS1_PROF_START(t) ((void)0)
#define NS1_PROF_ADD(i, t) ((void)0)
#endif

/* --- ns1_video.c -------------------------------------------------------------- */
void ns1_video_init(ns1_fmt_t fmt);
void ns1_video_reset(void);
/* a set's parts in place: the tiles sorted by their masks */
void ns1_video_start(void);
/* a pen of the C116 written: its colour converted */
void ns1_palette_write(int pen);
/* MAME's copy_sprites, at the start of vblank */
void ns1_copy_sprites(void);
/* the flip screen (sprite RAM $7F6 bit 0) */
extern uint8_t ns1_flip;

#ifdef __cplusplus
}
#endif

#endif

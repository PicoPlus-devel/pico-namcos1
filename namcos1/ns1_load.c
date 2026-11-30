/*
 * Loading a set: its files into what the machine runs from, after MAME's
 * namco/namcos1.cpp (license BSD-3-Clause, copyright-holders Ernesto Corvi):
 * its ROM regions, the repeats of ROM_LOAD_512, _1024 and _HS, and
 * driver_init's swap of PRG7.
 *
 *   - the program ROMs (MAME's 4 MB "mainrom", eight slots of 512 KB, each
 *     a ROM repeated through it): each file once, after the part's head
 *     (ns1_main_part_t), which says where each slot's data is and its size;
 *     PRG7 has address bit 16 inverted (MAME swaps its 64 KB halves);
 *   - the voice ROMs as MAME's region, a ROM_LOAD_HS file repeated;
 *   - the sound CPU's ROM, the MCU's, the tiles' masks, the tiles and the
 *     sprites as they are (MAME's regions, 00 where no file is loaded).
 *
 * From pico-toaplan's tp_load.c.
 */
#include <string.h>
#include "ns1.h"

ns1_files_t ns1_load_files(ns1_set_id_t set, ns1_files_t want, const ns1_io_t *io, const char *dir,
                           uint8_t *(*dest)(void *arg, int i), void *arg);

static const uint32_t region_size[NS1_R_COUNT] = {
    [NS1_R_SOUND] = 0x20000, [NS1_R_MAIN] = 0x400000, [NS1_R_MCU] = 0x1000,     [NS1_R_VOICE] = 0xc0000,
    [NS1_R_MASK] = 0x20000,  [NS1_R_CHR] = 0x100000,  [NS1_R_SPR] = 0x100000,
};
/* the part each region becomes */
static const uint8_t region_part[NS1_R_COUNT] = {
    [NS1_R_SOUND] = NS1_P_SOUND, [NS1_R_MAIN] = NS1_P_MAIN, [NS1_R_MCU] = NS1_P_MCU, [NS1_R_VOICE] = NS1_P_VOICE,
    [NS1_R_MASK] = NS1_P_MASK,   [NS1_R_CHR] = NS1_P_CHR,   [NS1_R_SPR] = NS1_P_SPR,
};

typedef struct
{
    const ns1_set_info_t *s;
    uint8_t *out[NS1_P_COUNT];
    ns1_main_part_t *head;
} load_ctx_t;

/* where file i goes, or NULL */
static uint8_t *dest(void *arg, int i)
{
    load_ctx_t *c = (load_ctx_t *)arg;
    const ns1_romfile_t *f = &c->s->files[i];
    if (f->region == NS1_R_MAIN)
    {
        const int slot = (int)(f->offset >> 19);
        return c->head->offset[slot] ? c->out[NS1_P_MAIN] + c->head->offset[slot] : NULL;
    }
    if (f->offset + f->span > region_size[f->region])
        return NULL;
    return c->out[region_part[f->region]] + f->offset;
}

ns1_files_t ns1_load(ns1_set_id_t set, int v, const ns1_io_t *io, const char *dir, void *(*alloc)(uint32_t),
                     void (*free_fn)(void *), const uint8_t **parts, uint32_t *part_sizes)
{
    const ns1_set_info_t *s = &ns1_sets[set];
    load_ctx_t c;
    memset(&c, 0, sizeof(c));
    c.s = s;
    uint32_t size[NS1_P_COUNT];
    for (int p = 0; p < NS1_P_COUNT; p++)
    {
        parts[p] = NULL;
        part_sizes[p] = 0;
    }
    for (int r = 0; r < NS1_R_COUNT; r++)
        size[region_part[r]] = region_size[r];

    /* the program slots: the part's head, then each slot's file */
    const ns1_files_t want = ns1_variant_files(set, v);
    ns1_main_part_t head;
    memset(&head, 0, sizeof(head));
    uint32_t main_size = sizeof(head);
    for (int i = 0; i < s->nfiles; i++)
        if ((want >> i & 1) && s->files[i].region == NS1_R_MAIN)
        {
            const int slot = (int)(s->files[i].offset >> 19);
            head.offset[slot] = main_size;
            head.mask[slot] = s->files[i].size - 1;
            main_size += s->files[i].size;
        }
    size[NS1_P_MAIN] = main_size;

    ns1_files_t got = 0;
    for (int p = 0; p < NS1_P_COUNT; p++)
    {
        c.out[p] = (uint8_t *)alloc(size[p]);
        if (!c.out[p])
            goto fail;
        memset(c.out[p], 0, size[p]); /* MAME's regions are 00 where no file is loaded */
    }
    c.head = (ns1_main_part_t *)c.out[NS1_P_MAIN];
    *c.head = head;
    got = ns1_load_files(set, want, io, dir, dest, &c);
    if (got != want)
        goto out;

    /* the repeats of ROM_LOAD_HS (the program slots repeat by their mask) */
    for (int i = 0; i < s->nfiles; i++)
    {
        const ns1_romfile_t *f = &s->files[i];
        if (!(want >> i & 1) || f->region == NS1_R_MAIN)
            continue;
        uint8_t *p = c.out[region_part[f->region]] + f->offset;
        for (uint32_t o = f->size; o < f->span; o += f->size)
            memcpy(p + o, p, f->size);
    }
    /* driver_init: PRG7's address bit 16 inverted (a 64 KB ROM repeats, so
     * only a larger one changes) */
    if (head.offset[7] && head.mask[7] >= 0x1ffff)
    {
        uint8_t *p = c.out[NS1_P_MAIN] + head.offset[7];
        for (uint32_t a = 0; a <= head.mask[7]; a++)
            if (!(a & 0x10000))
            {
                const uint8_t t = p[a];
                p[a] = p[a + 0x10000];
                p[a + 0x10000] = t;
            }
    }
    for (int p = 0; p < NS1_P_COUNT; p++)
    {
        parts[p] = c.out[p];
        part_sizes[p] = size[p];
    }
    return got;
fail:
    got = 0;
out:
    for (int p = 0; p < NS1_P_COUNT; p++)
        if (c.out[p])
            free_fn(c.out[p]);
    return got;
}

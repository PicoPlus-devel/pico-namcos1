/*
 * The picture: the C123's six tile layers, the CUS39/48's sprites and the
 * C116's colours, after MAME's namco/namcos1_v.cpp, namco_c123tmap.cpp,
 * namcos1_sprite.cpp (license BSD-3-Clause, copyright-holders Ernesto Corvi;
 * David Haywood, Phil Stroffolino; Manuel Abadia, Nicola Salmoria, Ernesto
 * Corvi) and namco_c116.cpp (Alex W. Jackson).
 *
 * MAME's screen_update, as it is: black, then within the C116's clipping
 * window the layers of priority 0 to 7 (each in layer order), every opaque
 * pixel noting its priority, then the sprites from entry 126 down to 0. A
 * sprite of priority p shows over layer pixels of priority p or less; its
 * every pixel, shown or not, marks the place as a sprite's (MAME's priority
 * 31), so a sprite drawn earlier stays on top. Colour 0x7f is a shadow:
 * pens 0-14 turn a layer's pen n into n + 0x800 (the game's own darkened
 * colours).
 *
 * The flip screen (the sprite chip's $7F6) turns the picture half round. The
 * scrolling layers as MAME draws them flipped: the scroll negated
 * (namco_c123tmap's init_scroll), with their flipped offsets and MAME's
 * flipped visible area (from screen column 23 and row 24); the fixed layers
 * turned about the picture's middle; the sprites by MAME's own flip (their
 * position from the screen's column 73 and row 16, as unflipped), and the
 * C116's window, which compares with the screen's counters, as it is.
 * Checked against Galaga '88: its World version runs flipped (ROT270), its
 * Japanese one not (ROT90), and their pictures match.
 *
 * A band of the view is drawn as a rectangle of the raster, in pens with
 * their priorities, then turned into colours; the views turn the picture by
 * the steps the colours are written with (as pico-toaplan's tp_video.c).
 */
#include <string.h>
#include "ns1_internal.h"

#define W NS1_PIC_W
#define H NS1_PIC_H
#define RAW_X0 73 /* the picture's first column and row on the screen */
#define RAW_Y0 16
#define BLACK 0x1800 /* not a pen of the C116: the screen's black */
/* A pen word of the band: the pen (0-0x17ff, BLACK 0x1800) in bits 0-12, the
 * priority of the layer that drew it (0-7) in bits 13-15; a sprite's pen has
 * none (a pixel a sprite took is marked in `taken` instead). */
#define PEN_MASK 0x1fff
#define PRI_SHIFT 13

uint8_t ns1_flip;
static ns1_fmt_t fmt;
static ns1_view_t view = NS1_VIEW_RASTER;

/* the band's pens and priorities: up to 32 rows or columns of the raster */
#define BAND_ROWS 16 /* main.cpp draws bands of 16 rows */
#define BAND_PX (BAND_ROWS * W)
static uint16_t __attribute__((aligned(4))) pens[BAND_PX];
/* the band's pixels a sprite has taken (MAME's priority 31): a bit each */
static uint8_t __attribute__((aligned(4))) taken[BAND_PX / 8];

/* A picture as ns1_render_begin takes it: the layers' settings, the view,
 * the sprites and the colours. Two, used in turn: on the board one is drawn
 * on core1 while core0 runs the next frame and then takes the next picture
 * into the other. A buffer's pens written since it was last taken
 * (ns1_palette_write marks them in both) are converted when it is taken
 * again. */
typedef struct
{
    int clip_x0, clip_x1, clip_y0, clip_y1; /* in the picture, inclusive */
    uint16_t scroll_x[4], scroll_y[4];
    uint8_t pri[6], on[6], bank[6];
    uint8_t flip;
    ns1_view_t view;
    uint32_t serial; /* which picture it holds (the sprite list's, draw_sprites) */
    uint8_t spr[0x800];
    uint32_t dirty[BLACK / 32];
    uint16_t pal16[BLACK + 1]; /* the pens' colours */
} picture_t;
static picture_t pics[2];
static int next_pic; /* the buffer ns1_render_begin takes the next picture into */
static const picture_t *dp; /* the picture being drawn (ns1_render_rows) */

void ns1_set_view(ns1_view_t v)
{
    view = v;
}

int ns1_view_w(void)
{
    return view == NS1_VIEW_ROT90 || view == NS1_VIEW_ROT270 ? H : W;
}

int ns1_view_h(void)
{
    return view == NS1_VIEW_ROT90 || view == NS1_VIEW_ROT270 ? W : H;
}

void ns1_video_init(ns1_fmt_t format)
{
    fmt = format;
}

void NS1_HOT(ns1_palette_write)(int pen)
{
    if (pen < BLACK) /* $1800-$1FFF: never shown */
    {
        pics[0].dirty[pen >> 5] |= 1u << (pen & 31);
        pics[1].dirty[pen >> 5] |= 1u << (pen & 31);
    }
}

/* the pens written since the buffer was last taken, to its colours */
static void NS1_HOT(palette_convert)(picture_t *p)
{
    uint16_t *pal16 = p->pal16;
    for (int w = 0; w < BLACK / 32; w++)
    {
        uint32_t d = p->dirty[w];
        if (!d)
            continue;
        p->dirty[w] = 0;
        while (d)
        {
            const int pen = w * 32 + __builtin_ctz(d);
            d &= d - 1;
            const uint8_t r = ns1_m.pal[pen], g = ns1_m.pal[0x2000 + pen], b = ns1_m.pal[0x4000 + pen];
            if (fmt == NS1_FMT_RGB444)
                pal16[pen] = (uint16_t)((r >> 4) << 8 | (g >> 4) << 4 | (b >> 4));
            else
                pal16[pen] = (uint16_t)((r >> 3) << 10 | (g >> 3) << 5 | (b >> 3));
        }
    }
}

void ns1_video_reset(void)
{
    for (int i = 0; i < 2; i++)
    {
        memset(pics[i].pal16, 0, sizeof(pics[i].pal16));
        memset(pics[i].dirty, 0, sizeof(pics[i].dirty));
    }
    ns1_flip = 0;
}

/* MAME's copy_sprites: bytes 4-9 of every entry to 10-15 */
void NS1_HOT(ns1_copy_sprites)(void)
{
    uint8_t *s = ns1_m.sprites;
    for (int i = 0; i < 0x800; i += 16)
        for (int j = 10; j < 16; j++)
            s[i + j] = s[i + j - 6];
}

int NS1_HOT(ns1_render_begin)(void)
{
    NS1_PROF_START(t_begin);
    const ns1_machine_t *m = &ns1_m;
    const int pic = next_pic;
    picture_t *p = &pics[pic];
    next_pic ^= 1;
    static uint32_t serial;
    p->serial = ++serial;
    palette_convert(p);
    memcpy(p->spr, m->sprites, sizeof(p->spr));
    p->view = view;
    p->flip = ns1_flip;
    /* the clipping window: MAME's screen_update, in the picture's
     * coordinates (min x reg0 - 1, max x reg1 - 2, min y reg2 - 0x11, max y
     * reg3 - 0x12 on the screen) */
    p->clip_x0 = (int)m->pal_regs[0] - 1 - RAW_X0;
    p->clip_x1 = (int)m->pal_regs[1] - 2 - RAW_X0;
    p->clip_y0 = (int)m->pal_regs[2] - 0x11 - RAW_Y0;
    p->clip_y1 = (int)m->pal_regs[3] - 0x12 - RAW_Y0;
    if (p->clip_x0 < 0)
        p->clip_x0 = 0;
    if (p->clip_x1 > W - 1)
        p->clip_x1 = W - 1;
    if (p->clip_y0 < 0)
        p->clip_y0 = 0;
    if (p->clip_y1 > H - 1)
        p->clip_y1 = H - 1;
    for (int i = 0; i < 4; i++)
    {
        p->scroll_x[i] = (uint16_t)(m->ctrl[4 * i] << 8 | m->ctrl[4 * i + 1]);
        p->scroll_y[i] = (uint16_t)(m->ctrl[4 * i + 2] << 8 | m->ctrl[4 * i + 3]);
    }
    for (int i = 0; i < 6; i++)
    {
        p->pri[i] = m->ctrl[0x10 + i] & 7;
        p->on[i] = !(m->ctrl[0x10 + i] & 8);
        p->bank[i] = m->ctrl[0x18 + i] & 7;
    }
    /* Dragon Spirit's lightning left out (NS1_OPT_FLASHES off, ns1.cpp):
     * while its sequencer runs (it ran in the last 64 frames), layer 0, the
     * sky, keeps the storm's dark palette bank (3); its lit banks (0, and 2
     * at the strike) are the flashes */
    if (!(m->opts & NS1_OPT_FLASHES) && m->flash_frame && m->frame - m->flash_frame < 64)
        p->bank[0] = 3;
    NS1_PROF_ADD(10, t_begin);
    return pic;
}

/* --- Tile layers ----------------------------------------------------------------- */

static const int layer_adj[4] = {48, 46, 45, 44};

/* layer L over raster columns c0..c1-1, rows r0..r1-1, into the band */
#define ALWAYS_INLINE inline __attribute__((always_inline))

static ALWAYS_INLINE void store32(void *p, uint32_t v)
{
    memcpy(p, &v, 4); /* an unaligned store: the M33 makes it */
}

/* Eight pixels of a tile row (w0, w1: its bytes, pixel 0 the lowest), all
 * drawn: in the direction of x (dir 1) or against it (dir -1, the flipped
 * screen). Pens as pairs, four stores; the priorities two. */
static ALWAYS_INLINE void opaque8(const int dir, uint16_t *pp, uint32_t w0, uint32_t w1, uint32_t base2)
{
    if (dir > 0)
    {
        store32(pp + 0, ((w0 & 0xffu) | ((w0 << 8) & 0xff0000u)) + base2);
        store32(pp + 2, (((w0 >> 16) & 0xffu) | ((w0 >> 8) & 0xff0000u)) + base2);
        store32(pp + 4, ((w1 & 0xffu) | ((w1 << 8) & 0xff0000u)) + base2);
        store32(pp + 6, (((w1 >> 16) & 0xffu) | ((w1 >> 8) & 0xff0000u)) + base2);
    }
    else
    {
        store32(pp + 0, ((w1 >> 24) | (w1 & 0xff0000u)) + base2);
        store32(pp + 2, (((w1 >> 8) & 0xffu) | ((w1 & 0xffu) << 16)) + base2);
        store32(pp + 4, ((w0 >> 24) | (w0 & 0xff0000u)) + base2);
        store32(pp + 6, (((w0 >> 8) & 0xffu) | ((w0 & 0xffu) << 16)) + base2);
    }
}

/* Eight pixels of a tile row, those its mask byte (bit 7 pixel 0) has */
static ALWAYS_INLINE void masked8(const int dir, uint16_t *pp, const uint8_t *c8, uint32_t mrow, uint16_t base)
{
    for (int k = 0; k < 8; k++)
    {
        const int q = dir > 0 ? k : 7 - k;
        if (mrow & (0x80u >> q))
            pp[k] = (uint16_t)(base + c8[q]);
    }
}

/* What each of the 16384 tiles is, from its mask (the C123's transparency
 * ROM, a byte a row of 8 pixels): TILE_EMPTY, nothing in it; TILE_OPAQUE,
 * every pixel; else some. Two bits a tile, made when a set starts
 * (ns1_video_start): an empty tile is passed with no read of its mask, an
 * opaque one is drawn with none. */
#define TILE_EMPTY 0
#define TILE_OPAQUE 1
#define TILE_MIXED 2
static uint8_t tile_kind[0x4000 / 4];

static ALWAYS_INLINE int tile_kind_of(uint32_t code)
{
    return tile_kind[code >> 2] >> ((code & 3) * 2) & 3;
}

void ns1_video_start(void)
{
    const uint8_t *mask = ns1_m.part[NS1_P_MASK];
    memset(tile_kind, 0, sizeof(tile_kind));
    for (uint32_t code = 0; code < 0x4000; code++)
    {
        const uint8_t *mk = mask + code * 8;
        int all0 = 1, all1 = 1;
        for (int i = 0; i < 8; i++)
        {
            all0 &= mk[i] == 0x00;
            all1 &= mk[i] == 0xff;
        }
        const int k = all0 ? TILE_EMPTY : all1 ? TILE_OPAQUE : TILE_MIXED;
        tile_kind[code >> 2] |= (uint8_t)(k << ((code & 3) * 2));
    }
}

/* A tile's rows in the rectangle: n pixels from x on (its pixel px first,
 * then in the direction dir), rows gy0, gy0 + ydir, ... (ny of them). The
 * general case: a tile clipped at the rectangle's sides. */
static ALWAYS_INLINE void tile_part(const int dir, int ydir, uint16_t *pp, int bw, uint32_t code, int kind, int px,
                                    int n, int gy0, int ny, const uint8_t *chr, const uint8_t *mask, uint16_t base)
{
    const uint8_t *g = chr + code * 64;
    const uint8_t *mk = mask + code * 8;
    /* the mask bits of the n pixels drawn (bit 7 pixel 0) */
    const int lo = dir > 0 ? px : px - n + 1;
    const uint32_t win = (0xffu >> lo) & (0xffu << (8 - lo - n));
    for (int j = 0; j < ny; j++, pp += bw)
    {
        const int gy = gy0 + ydir * j;
        const uint32_t mrow = (kind == TILE_OPAQUE ? 0xffu : mk[gy]) & win;
        if (!mrow)
            continue;
        uint32_t w[2];
        memcpy(w, g + gy * 8, 8); /* eight pixels, 8-aligned */
        const uint8_t *c8 = (const uint8_t *)w;
        if (mrow == win)
            for (int k = 0; k < n; k++) /* all of them */
                pp[k] = (uint16_t)(base + c8[px + dir * k]);
        else
            for (int k = 0; k < n; k++)
            {
                const int q = px + dir * k;
                if (mrow & (0x80u >> q))
                    pp[k] = (uint16_t)(base + c8[q]);
            }
    }
}

/* A tile layer over raster columns c0..c1-1, rows r0..r1-1, in the
 * direction dir (the flipped screen: -1), a tile at a time: its code read
 * once for all its rows in the rectangle; an empty tile passed, an opaque
 * one's rows stored whole, a mixed one's rows by its mask (0x00: nothing,
 * 0xff: every pixel). The whole tiles in the middle by opaque8/masked8; the
 * clipped ones at the sides by tile_part. As pico-cps1's specialised loops. */
static ALWAYS_INLINE void layer_dir(const int dir, int L, int c0, int c1, int r0, int r1, int x0, int x1, int ya,
                                    int yb)
{
    const ns1_machine_t *m = &ns1_m;
    const uint8_t *chr = m->part[NS1_P_CHR], *mask = m->part[NS1_P_MASK];
    /* the layer's pens (its palette bank) and its priority, in a pen word */
    const uint16_t base = (uint16_t)((0x800 + dp->bank[L] * 256) | dp->pri[L] << PRI_SHIFT);
    const uint32_t base2 = (uint32_t)base * 0x10001u;
    const int bw = c1 - c0;
    /* the tile column of raster column x, (tx_add + dir * x) & tx_mask; the
     * tile row of raster row r, (ty_add + ydir * r) & ty_mask */
    int tx_add, tx_mask, ty_add, ydir, ty_mask;
    const uint8_t *map;
    int map_w; /* tiles a row of the map */
    if (L < 4)
    {
        tx_mask = 511;
        ty_mask = L == 3 ? 255 : 511;
        map = m->tiles + L * 0x2000;
        map_w = 64;
        if (dir > 0)
        {
            tx_add = dp->scroll_x[L] + layer_adj[L];
            ty_add = dp->scroll_y[L] + 24, ydir = 1;
        }
        else
        {
            /* MAME's flipped tilemap: the scroll negated, the flipped offsets
             * (73 + 288 + 44 + adj, 16 + 224 + 24), the visible area flipped */
            tx_add = 467 - (layer_adj[L] - 44) - dp->scroll_x[L];
            ty_add = ty_mask + 1 - 25 - dp->scroll_y[L], ydir = -1;
        }
    }
    else
    {
        tx_mask = ty_mask = 1023; /* no wrap */
        map = m->tiles + (L == 4 ? 0x7010 : 0x7810);
        map_w = 36;
        if (dir > 0)
            tx_add = 0, ty_add = 0, ydir = 1;
        else
            tx_add = W - 1, ty_add = H - 1, ydir = -1;
    }
    const int tc_mask = tx_mask >> 3;
    int r = ya;
    while (r < yb)
    {
        const int ty = (ty_add + ydir * r) & ty_mask;
        const int py = ty & 7;
        /* the rows of this tile row from r on */
        int ny = ydir > 0 ? 8 - py : py + 1;
        if (ny > yb - r)
            ny = yb - r;
        const uint8_t *row = map + (ty >> 3) * map_w * 2;
        /* the row's pixels in the band buffers: column x at [x - c0] */
        uint16_t *pp0 = pens + (r - r0) * bw;
        int x = x0;
        /* the first tile, clipped where the rectangle begins mid-tile */
        int tx = (tx_add + dir * x) & tx_mask;
        int px = tx & 7;
        int tc = tx >> 3;
        if (px != (dir > 0 ? 0 : 7))
        {
            int n = dir > 0 ? 8 - px : px + 1;
            if (n > x1 - x)
                n = x1 - x;
            const uint32_t code = (uint32_t)(row[tc * 2] << 8 | row[tc * 2 + 1]) & 0x3fff;
            const int kind = tile_kind_of(code);
            if (kind != TILE_EMPTY)
                tile_part(dir, ydir, pp0 + (x - c0), bw, code, kind, px, n, py, ny, chr, mask, base);
            x += n;
            tc = (tc + dir) & tc_mask;
        }
        /* the whole tiles */
        for (; x + 8 <= x1; x += 8, tc = (tc + dir) & tc_mask)
        {
            const uint32_t code = (uint32_t)(row[tc * 2] << 8 | row[tc * 2 + 1]) & 0x3fff;
            const int kind = tile_kind_of(code);
            if (kind == TILE_EMPTY)
                continue;
            const uint8_t *g = chr + code * 64;
            uint16_t *pp = pp0 + (x - c0);
            if (kind == TILE_OPAQUE)
            {
                for (int j = 0; j < ny; j++, pp += bw)
                {
                    uint32_t w[2];
                    memcpy(w, g + (py + ydir * j) * 8, 8);
                    opaque8(dir, pp, w[0], w[1], base2);
                }
            }
            else
            {
                const uint8_t *mk = mask + code * 8;
                for (int j = 0; j < ny; j++, pp += bw)
                {
                    const int gy = py + ydir * j;
                    const uint32_t mrow = mk[gy];
                    if (!mrow)
                        continue;
                    uint32_t w[2];
                    memcpy(w, g + gy * 8, 8);
                    if (mrow == 0xff)
                        opaque8(dir, pp, w[0], w[1], base2);
                    else
                        masked8(dir, pp, (const uint8_t *)w, mrow, base);
                }
            }
        }
        /* the last tile, clipped where the rectangle ends mid-tile */
        if (x < x1)
        {
            const uint32_t code = (uint32_t)(row[tc * 2] << 8 | row[tc * 2 + 1]) & 0x3fff;
            const int kind = tile_kind_of(code);
            if (kind != TILE_EMPTY)
                tile_part(dir, ydir, pp0 + (x - c0), bw, code, kind, dir > 0 ? 0 : 7, x1 - x, py, ny, chr, mask, base);
        }
        r += ny;
    }
}

static void NS1_HOT(draw_layer)(int L, int c0, int c1, int r0, int r1)
{
    const int x0 = c0 < dp->clip_x0 ? dp->clip_x0 : c0, x1 = c1 > dp->clip_x1 + 1 ? dp->clip_x1 + 1 : c1;
    const int ya = r0 < dp->clip_y0 ? dp->clip_y0 : r0, yb = r1 > dp->clip_y1 + 1 ? dp->clip_y1 + 1 : r1;
    if (x0 >= x1 || ya >= yb)
        return;
    if (!dp->flip)
        layer_dir(1, L, c0, c1, r0, r1, x0, x1, ya, yb);
    else
        layer_dir(-1, L, c0, c1, r0, r1, x0, x1, ya, yb);
}

/* --- Sprites --------------------------------------------------------------------- */

/* The sprites of the picture being drawn that are in its clipping window,
 * in the order they are drawn (MAME's: 126 down to 0), decoded once a
 * picture (at its first band) rather than in every band. */
typedef struct
{
    int16_t dx, dy;          /* the raster column and row of its top left */
    uint8_t sizex, sizey;    /* 4, 8, 16 or 32 */
    uint8_t tx, ty;          /* its part of the 32x32 cell */
    uint8_t flipx, flipy;
    uint8_t p, shadow;       /* its priority; colour 0x7f: it darkens */
    uint16_t pen_base, code; /* its colour's first pen; its cell */
} sprite_t;
static sprite_t slist[127];
static int nslist;
static uint32_t slist_serial;

static void NS1_HOT(list_sprites)(void)
{
    static const int size[4] = {16, 8, 32, 4};
    const uint8_t *s = dp->spr;
    const int xoffs = s[0x7f5] + ((s[0x7f4] & 1) << 8), yoffs = s[0x7f7];
    nslist = 0;
    slist_serial = dp->serial;
    if (dp->clip_x0 > dp->clip_x1 || dp->clip_y0 > dp->clip_y1)
        return;
    for (int e = 126; e >= 0; e--)
    {
        const uint8_t *src = s + e * 16;
        const uint8_t attr1 = src[10], attr2 = src[14];
        uint32_t color = src[12];
        int flipx = (attr1 >> 5) & 1, flipy = attr2 & 1;
        const int sizex = size[(attr1 & 0xc0) >> 6], sizey = size[(attr2 & 0x06) >> 1];
        const int tx = (attr1 & 0x18) & ~(sizex - 1), ty = (attr2 & 0x18) & ~(sizey - 1);
        int sx = src[13] + (int)((color & 1) << 8);
        int sy = -src[15] - sizey;
        const uint32_t code = src[11] + ((uint32_t)(attr1 & 7) << 8);
        color >>= 1;
        sx += xoffs;
        sy -= yoffs;
        if (dp->flip)
        {
            sx = -sx - sizex;
            sy = -sy - sizey;
            flipx = !flipx;
            flipy = !flipy;
        }
        sy++; /* the sprites are a line late */
        const int dx = (sx & 0x1ff) - RAW_X0, dy = (((sy + 16) & 0xff) - 16) - RAW_Y0;
        if (dx > dp->clip_x1 || dx + sizex <= dp->clip_x0 || dy > dp->clip_y1 || dy + sizey <= dp->clip_y0)
            continue;
        sprite_t *sp = &slist[nslist++];
        sp->dx = (int16_t)dx;
        sp->dy = (int16_t)dy;
        sp->sizex = (uint8_t)sizex;
        sp->sizey = (uint8_t)sizey;
        sp->tx = (uint8_t)tx;
        sp->ty = (uint8_t)ty;
        sp->flipx = (uint8_t)flipx;
        sp->flipy = (uint8_t)flipy;
        sp->p = (uint8_t)((attr2 & 0xe0) >> 5);
        sp->shadow = color == 0x7f;
        sp->pen_base = (uint16_t)(color * 16);
        sp->code = (uint16_t)(code & 0x7ff);
    }
}

static void NS1_HOT(draw_sprites)(int c0, int c1, int r0, int r1)
{
    if (slist_serial != dp->serial)
        list_sprites();
    const uint8_t *gfx = ns1_m.part[NS1_P_SPR];
    const int bw = c1 - c0;
    int cx0 = c0 < dp->clip_x0 ? dp->clip_x0 : c0, cx1 = c1 > dp->clip_x1 + 1 ? dp->clip_x1 + 1 : c1;
    int cy0 = r0 < dp->clip_y0 ? dp->clip_y0 : r0, cy1 = r1 > dp->clip_y1 + 1 ? dp->clip_y1 + 1 : r1;
    if (cx0 >= cx1 || cy0 >= cy1)
        return;
    for (int e = 0; e < nslist; e++)
    {
        const sprite_t *sp = &slist[e];
        const int dx = sp->dx, dy = sp->dy, sizex = sp->sizex, sizey = sp->sizey;
        if (dx >= cx1 || dx + sizex <= cx0 || dy >= cy1 || dy + sizey <= cy0)
            continue;
        const int tx = sp->tx, ty = sp->ty, flipx = sp->flipx, flipy = sp->flipy, p = sp->p;
        const int shadow = sp->shadow;
        const uint16_t pen_base = sp->pen_base;
        const uint8_t *g = gfx + sp->code * 512;
        /* the rows and columns of the sprite inside the rectangle */
        const int j0 = dy < cy0 ? cy0 - dy : 0, j1 = dy + sizey > cy1 ? cy1 - dy : sizey;
        const int i0 = dx < cx0 ? cx0 - dx : 0, i1 = dx + sizex > cx1 ? cx1 - dx : sizex;
        /* the columns drawn, a bit each (bit i: sprite column i) */
        const uint32_t cols = (i1 >= 32 ? 0xffffffffu : (1u << i1) - 1) & ~((1u << i0) - 1);
        /* the cell's columns those are (gx; flipped, the other way round),
         * their bytes and the halves of the 32x32 cell they are in: a sprite
         * clipped by the rectangle (a turned view's 16-column strip) is read
         * and decoded only where it is drawn */
        const int gxlo = flipx ? tx + sizex - i1 : tx + i0, gxhi = flipx ? tx + sizex - 1 - i0 : tx + i1 - 1;
        const int b0 = gxlo / 2, b1 = gxhi / 2;
        const int left = gxlo < 16, right = gxhi >= 16;
        for (int j = j0; j < j1; j++)
        {
            const int y = dy + j;
            const int gy = ty + (flipy ? sizey - 1 - j : j);
            const uint8_t *row = g + (gy >= 16 ? 256 : 0) + (gy & 15) * 8;
            /* the row's pixels in PSRAM, read once: 16 to a half, two to a
             * byte (the left one in the high nibble); cell column gx in
             * byte gx / 2 */
            uint8_t buf[16];
            if (left)
                memcpy(buf, row, 8);
            if (right)
                memcpy(buf + 8, row + 128, 8);
            /* its opaque pixels (not 15) by sprite column, two at a byte,
             * the bytes with neither skipped */
            uint32_t opq = 0;
            uint8_t pv[32];
            for (int b = b0; b <= b1; b++)
            {
                const uint32_t v = buf[b];
                if (v == 0xff)
                    continue;
                const int g0 = 2 * b - tx; /* the sprite column of its left pixel, unflipped */
                const int ia = flipx ? sizex - 1 - g0 : g0, ib = flipx ? sizex - 2 - g0 : g0 + 1;
                if ((v >> 4) != 15)
                {
                    opq |= 1u << ia;
                    pv[ia] = (uint8_t)(v >> 4);
                }
                if ((v & 15) != 15)
                {
                    opq |= 1u << ib;
                    pv[ib] = (uint8_t)(v & 15);
                }
            }
            opq &= cols;
            uint16_t *pp = pens + (y - r0) * bw;
            const int krow = (y - r0) * bw - c0;
            while (opq)
            {
                const int i = __builtin_ctz(opq);
                opq &= opq - 1;
                const int x = dx + i;
                /* MAME: drawn where the pixel's priority (that of the layer
                 * that drew it, 31 once a sprite took it) is at most p (the
                 * mask 0xff << (p + 1) and bit 31); taken either way */
                const int kk = krow + x;
                const uint8_t bit = (uint8_t)(1u << (kk & 7));
                if (taken[kk >> 3] & bit)
                    continue;
                taken[kk >> 3] |= bit;
                const int k = x - c0;
                if ((pp[k] >> PRI_SHIFT) <= p)
                {
                    if (!shadow)
                        pp[k] = (uint16_t)(pen_base + pv[i]);
                    else if ((pp[k] & PEN_MASK) >= 0x800 && (pp[k] & PEN_MASK) < 0x1000)
                        pp[k] = (uint16_t)(pp[k] + 0x800);
                }
            }
        }
    }
}

/* raster columns c0..c1-1, rows r0..r1-1 into dst: the pixel at (c, r) to
 * dst[(c - c0) * xs + (r - r0) * ys] */
static void NS1_HOT(draw_rect)(uint16_t *dst, int xs, int ys, int c0, int c1, int r0, int r1)
{
    const int bw = c1 - c0, n = bw * (r1 - r0);
    /* cleared a word at a time (n is a multiple of 4: bands of 16 rows or
     * columns) */
    for (int k = 0; k < n; k += 2)
        store32(pens + k, BLACK | (uint32_t)BLACK << 16);
    for (int k = 0; k < n / 8; k += 4)
        store32(taken + k, 0);
    if (dp->clip_x0 <= dp->clip_x1 && dp->clip_y0 <= dp->clip_y1)
    {
        NS1_PROF_START(t_layers);
        for (int p = 0; p < 8; p++)
            for (int L = 0; L < 6; L++)
                if (dp->on[L] && dp->pri[L] == p)
                    draw_layer(L, c0, c1, r0, r1);
        NS1_PROF_ADD(7, t_layers);
        NS1_PROF_START(t_sprites);
        draw_sprites(c0, c1, r0, r1);
        NS1_PROF_ADD(6, t_sprites);
    }
    NS1_PROF_START(t_out);
    const uint16_t *pal = dp->pal16;
    if (ys == 1 || ys == -1)
    {
        /* turned a quarter (ROT90, ROT270): a raster row is a column of the
         * view, and two raster rows next to each other are neighbours in the
         * view's rows: their pixels two at a store (r1 - r0 is even, the pair
         * starts at an even column of the view: the stores are aligned) */
        for (int r = r0; r < r1; r += 2)
        {
            const uint16_t *pa = pens + (r - r0) * bw, *pb = pa + bw;
            uint16_t *out = dst + (r - r0) * ys;
            if (ys > 0)
                for (int c = 0; c < bw; c++)
                    store32(out + c * xs, pal[pa[c] & PEN_MASK] | (uint32_t)pal[pb[c] & PEN_MASK] << 16);
            else
                for (int c = 0; c < bw; c++)
                    store32(out + c * xs - 1, pal[pb[c] & PEN_MASK] | (uint32_t)pal[pa[c] & PEN_MASK] << 16);
        }
    }
    else
        for (int r = r0; r < r1; r++)
        {
            const uint16_t *pp = pens + (r - r0) * bw;
            uint16_t *out = dst + (r - r0) * ys;
            if (xs == 1)
            {
                /* a raster row as it is: two pixels a store */
                for (int c = 0; c < bw; c += 2)
                    store32(out + c, pal[pp[c] & PEN_MASK] | (uint32_t)pal[pp[c + 1] & PEN_MASK] << 16);
            }
            else
            {
                /* turned half round: the row backwards */
                for (int c = 0; c < bw; c += 2)
                    store32(out - c - 1, pal[pp[c + 1] & PEN_MASK] | (uint32_t)pal[pp[c] & PEN_MASK] << 16);
            }
        }
    NS1_PROF_ADD(9, t_out);
}

void NS1_HOT(ns1_render_rows)(int pic, uint16_t *dst, int pitch, int y0, int y1)
{
    dp = &pics[pic];
    NS1_PROF_START(t_draw);
    while (y0 < y1)
    {
        /* at most BAND_ROWS rows (or columns) of the raster a rectangle */
        const int y2 = y1 - y0 > BAND_ROWS ? y0 + BAND_ROWS : y1;
        switch (dp->view)
        {
        case NS1_VIEW_RASTER:
            draw_rect(dst, 1, pitch, 0, W, y0, y2);
            break;
        case NS1_VIEW_TURNED:
        {
            /* the view's (x, y) is the raster's (287 - x, 223 - y) */
            const int r0 = H - y2;
            draw_rect(dst + (y2 - 1 - y0) * pitch + (W - 1), -1, -pitch, 0, W, r0, H - y0);
            break;
        }
        case NS1_VIEW_ROT270:
        {
            /* MAME's ROT270: the view's row v is the raster's column 287 - v,
             * its column u the raster's row u */
            const int c0 = W - y2;
            draw_rect(dst + (y2 - 1 - y0) * pitch, -pitch, 1, c0, W - y0, 0, H);
            break;
        }
        case NS1_VIEW_ROT90:
        {
            /* ROT90: the view's row v is the raster's column v, its column u
             * the raster's row 223 - u */
            draw_rect(dst + (H - 1), pitch, -1, y0, y2, 0, H);
            break;
        }
        }
        dst += (y2 - y0) * pitch;
        y0 = y2;
    }
    NS1_PROF_ADD(8, t_draw);
}

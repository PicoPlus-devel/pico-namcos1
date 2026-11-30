/*
 * Namco System 1: the CPUs, their memory and the board's chips, after MAME's
 * namco/namcos1.cpp, namcos1_m.cpp and namcos1_v.cpp (license BSD-3-Clause,
 * copyright-holders Ernesto Corvi), namco/c117.cpp and namco_c116.cpp
 * (license BSD-3-Clause, copyright-holders Alex W. Jackson).
 *
 * The four CPUs run in turn in slices of NS1_SLICE cycles (MAME:
 * set_maximum_quantum of 1/38400 s, about 40 cycles; "heavy sync required to
 * prevent CPUs from fighting for video RAM access"), main, sub, sound, MCU.
 * Nothing one CPU sees changes during its slice but what it does itself; the
 * interrupts are raised between slices.
 *
 * The main and the sub CPU reach a 23-bit space through the C117: eight
 * banks of 8 KB each, set by writes to $E000-$EFFF; writes to $F000-$FFFF
 * are the C117's other registers. Their 256-byte pages point straight at the
 * memory behind a bank (RAM, ROM, the palette's colours); the rest goes
 * through main_read/main_write (the palette's registers and writes, the key
 * chip, the tile layers' control registers, the sprite chip's, the CUS30).
 *
 * Sound: the sound CPU reads the YM2151's timers, so core 0 keeps a copy of
 * the chip for them (ym_timers, never rendered); every write to the YM2151,
 * to the CUS30's waveforms and voices and to the MCU's DACs is an event of
 * the frame, from which ns1_sound.c renders the sound (on the board, on core
 * 1, a frame later).
 */
#include <string.h>
#include "ns1_internal.h"
#include "cpu/m6809.h"
#include "cpu/hd63701.h"
#include "ym2151.h"

ns1_machine_t ns1_m;
#define m ns1_m

#define NS1_SLICE 32 /* three a line: MAME's quantum is at most 40 */
#define NS1_SLICES (NS1_FRAME_CYCLES / NS1_SLICE)
#define VBLANK_END_CYCLE (40 * NS1_LINE_CYCLES) /* line 16: the frame starts at line 240 */
#define WATCHDOG_FRAMES 182                      /* MAME's 3 s at 60.6 Hz */

enum
{
    C_MAIN = 0,
    C_SUB,
    C_SOUND,
    C_MCU
};

static m6809_cpu cpu[3];
static hd63701_cpu mcu;
static ym2151_timers_t ym_timers; /* the sound CPU's view of the YM2151: its timers */
static int samplerate = 44100, nout = 735;
static int ym_pos;   /* the samples ym_timers has advanced in the frame */
static int32_t t_end; /* the end of the slice running, in the frame's cycles */

/* --- CPUs set aside (pico-namcos1) -------------------------------------------------
 * A 6809 that its core finds in a loop that only reads (or only counts one
 * byte) is set aside: it gets no slices, and is brought to the time it would
 * be at in one run, when something it sees changes: a write by another CPU
 * to a page of shared memory its loop read (watch), one of its interrupt
 * lines, its bank 7 (the sub CPU's, set by the main CPU), the reset line,
 * the frame's end. In the slice model nothing it reads changes until then,
 * so the one run does what the slices would have done: the result is the
 * same (checked against NS1_NO_SPIN). A loop that counts a byte would have
 * changed it all along: the other CPUs' reads of its page go through their
 * callbacks while it is set aside (its page hidden from their tables), which
 * bring it up to time first. */
#define ARENA_BYTES NS1_FAST_BYTES
#define ARENA_PAGES (ARENA_BYTES / 256)
static uint8_t *arena;
/* per page of shared memory: bits 0-3 the CPUs set aside that read it,
 * bits 4-7 the CPUs whose turn being watched read it (m6809_mem). The tile
 * RAM and the palette (in slow memory) are not watched: a read of them
 * makes a turn unclean (m6809_mem's ext), and a CPU that reads them is not
 * set aside. The sound CPU's own RAM needs no watch: no other CPU writes it. */
static uint8_t watch[ARENA_PAGES];
static int32_t t_end_c[4];  /* the end of each CPU's budget */
static int32_t t_cpu[4];    /* the time each CPU has been given to */
static uint8_t parked[4];
static uint8_t park_n[4];
static uint16_t park_pages[4][16];
static uint8_t park_offs[4][16];
static int32_t park_until[4]; /* a counter loop: brought back by then (-1: none) */
static int running = -1;   /* the CPU running now, or -1 (the board, between slices) */
static uint8_t line_state[4][2]; /* the MCU's IRQ1 in [3][0] */
/* pages hidden from a CPU's reads (a counter's, while its CPU is set aside):
 * the CPU, its page table entry, the pointer it had, who hid it */
#define MAX_HIDDEN 16
static struct
{
    uint8_t cpu, entry, owner;
    const uint8_t *ptr;
    const uint8_t *counter;
} hidden[MAX_HIDDEN];
static int nhidden;
static uint8_t zero_page[256];

static ns1_event_t events[NS1_MAX_EVENTS];
static uint8_t event_cpu[NS1_MAX_EVENTS]; /* which wrote: for the sort */
static int nevents;

/* the frame's cycle a CPU is at, while it runs (its budget ends at t_end) */
static inline int32_t NS1_HOT(cycle_of)(int c)
{
    const int32_t left = c == C_MCU ? mcu.m_icount : cpu[c].m_icount;
    const int32_t t = t_end_c[c] - left;
    return t < 0 ? 0 : t;
}

/* gives CPU c its budget up to `until` */
#if NS1_FRAME_STATS
uint32_t ns1_prof[NS1_NPROF];
static uint32_t prof_t; /* when the running CPU's time last started counting */
#endif

static void NS1_HOT(run_cpu)(int c, int32_t until)
{
    if (t_cpu[c] >= until)
        return;
    const int prev = running;
#if NS1_FRAME_STATS
    {
        /* the CPU that was running stops counting while c runs */
        const uint32_t now = ns1_cycles();
        if (prev >= 0 && prev < 4)
            ns1_prof[prev] += now - prof_t;
        prof_t = now;
    }
#endif
    running = c;
    t_end_c[c] = until;
    const int32_t n = until - t_cpu[c];
    t_cpu[c] = until;
    if (c == C_MCU)
        mcu.run(n);
    else
        cpu[c].run(n);
    running = prev;
#if NS1_FRAME_STATS
    {
        const uint32_t now = ns1_cycles();
        ns1_prof[c] += now - prof_t;
        prof_t = now;
    }
#endif
}

static const uint8_t *const *NS1_HOT(rd_table)(int c)
{
    return c == C_MCU ? mcu.rd : cpu[c].mem.rd;
}

static void NS1_HOT(set_rd)(int c, int entry, const uint8_t *p)
{
    if (c == C_MCU)
        mcu.rd[entry] = p;
    else
        cpu[c].mem.rd[entry] = p;
}

/* CPU c set aside is brought up to `until` and runs again */
static void NS1_HOT(unpark)(int c, int32_t until)
{
    if (!parked[c])
        return;
    parked[c] = 0;
    for (int i = 0; i < park_n[c]; i++)
        watch[park_pages[c][i]] &= (uint8_t)~(1u << c);
    for (int i = 0; i < nhidden;)
        if (hidden[i].owner == c)
        {
            set_rd(hidden[i].cpu, hidden[i].entry, hidden[i].ptr);
            hidden[i] = hidden[--nhidden];
        }
        else
            i++;
    run_cpu(c, until);
}

/* where a CPU set aside is brought to when something it sees changes now:
 * in the slice model a CPU ahead of the one running (in the order main, sub,
 * sound, MCU) has run this slice already, one behind it has not */
static inline int32_t wake_time(int c)
{
    return running >= 0 && c < running ? t_end : t_end - NS1_SLICE;
}

/* a write at this page and offset of shared memory, by the CPU running:
 * the CPUs set aside that read that byte brought up to time, the turns being
 * watched that read it marked (their loop seen across a slice's end does
 * not count) */
static void NS1_HOT(wake_page)(void *ctx, uint32_t pg, uint32_t off)
{
    (void)ctx;
    const uint8_t w = watch[pg];
    for (int c = 0; c < 4; c++)
    {
        if (c == running)
            continue;
        if (w & (1u << c))
            for (int i = 0; i < park_n[c]; i++)
                if (park_pages[c][i] == pg && park_offs[c][i] == off)
                {
                    if (c < 3)
                        m.stats.wake_write[c]++;
                    unpark(c, wake_time(c));
                    break;
                }
        if (w & (0x10u << c))
        {
            if (c == C_MCU)
                mcu.track_written(pg, off);
            else
                cpu[c].track_written(pg, off);
        }
    }
}

/* the board writes shared memory at q (its callbacks) */
static inline void NS1_HOT(note_write)(const uint8_t *q)
{
    const uint32_t a = (uint32_t)(q - arena);
    if ((a >> 8) < ARENA_PAGES && watch[a >> 8])
        wake_page(NULL, a >> 8, a & 0xff);
}

/* a read through CPU c's callback of a page hidden from it: its owner
 * brought up to time, the byte read from memory; NULL when not hidden */
static const uint8_t *NS1_HOT(hidden_read)(int c, uint16_t addr)
{
    for (int i = 0; i < nhidden; i++)
        if (hidden[i].cpu == c && hidden[i].entry == addr >> 8)
        {
            /* only the counter is behind: the page's other bytes are read as
             * they are */
            const uint8_t *p = hidden[i].ptr + (addr & 0xff);
            if (p == hidden[i].counter)
            {
                m.stats.wake_read[hidden[i].owner]++;
                unpark(hidden[i].owner, wake_time(hidden[i].owner));
            }
            return p;
        }
    return NULL;
}

/* an interrupt line of a 6809 */
static void NS1_HOT(set_line)(int c, int line, int state)
{
    if ((int)line_state[c][line] == state)
        return;
    line_state[c][line] = (uint8_t)state;
    if (parked[c])
    {
        m.stats.wake_line[c]++;
        unpark(c, wake_time(c));
    }
    cpu[c].set_input(line, state);
}

/* the MCU's IRQ1 */
static void NS1_HOT(mcu_line)(int state)
{
    if ((int)line_state[C_MCU][0] == state)
        return;
    line_state[C_MCU][0] = (uint8_t)state;
    if (parked[C_MCU])
        unpark(C_MCU, wake_time(C_MCU));
    mcu.set_input(0, state);
}

/* after a run: the MCU set aside if its core found it waiting, up to its
 * next timer event */
static void NS1_HOT(try_park_mcu)(void)
{
    if (!mcu.m_park || parked[C_MCU] || mcu.m_writes != mcu.m_park_writes)
        return;
    const int32_t now = t_end_c[C_MCU] - mcu.m_icount;
    if (mcu.m_park_cycles <= 2 * NS1_SLICE)
        return;
    parked[C_MCU] = 1;
    park_until[C_MCU] = now + mcu.m_park_cycles - NS1_SLICE;
    park_n[C_MCU] = mcu.m_npark;
    for (int i = 0; i < mcu.m_npark; i++)
    {
        park_pages[C_MCU][i] = mcu.m_park_page[i];
        park_offs[C_MCU][i] = mcu.m_park_off[i];
        watch[mcu.m_park_page[i]] |= (uint8_t)(1u << C_MCU);
    }
}

/* after a run: CPU c set aside if its core found it in a loop */
static void NS1_HOT(try_park)(int c)
{
    m6809_cpu &k = cpu[c];
#if NS1_NO_PARK
    return; /* host harness: the skip without CPUs set aside */
#endif
    if (!k.m_park)
    {
        m.stats.park_none[c]++;
        return;
    }
    if (parked[c] || k.m_track_bad || k.pc() < k.m_park_lo || k.pc() > k.m_park_hi)
    {
        m.stats.park_fail_bad[c]++; /* or it left the loop since */
        return;
    }
    const int32_t now = t_end_c[c] - k.m_icount;
    if (k.m_park_counter)
    {
        /* back before its byte reaches a flag's change, a turn early */
        if (k.m_park_cycles <= 2 * NS1_SLICE)
            return;
        park_until[c] = now + k.m_park_cycles - NS1_SLICE;
    }
    else
        park_until[c] = -1;
    /* a counter loop: its byte hidden from the other CPUs' reads */
    const uint8_t *counter = k.m_spin_counter();
    if (counter)
    {
        const uint8_t *page = counter - ((counter - arena) & 0xff);
        int n = 0;
        for (int o = 0; o < 4; o++)
            if (o != c)
                for (int e = 0; e < 256; e++)
                    if (rd_table(o)[e] == page)
                        n++;
        if (nhidden + n > MAX_HIDDEN)
            return;
        for (int o = 0; o < 4; o++)
            if (o != c)
                for (int e = 0; e < 256; e++)
                    if (rd_table(o)[e] == page)
                    {
                        hidden[nhidden].cpu = (uint8_t)o;
                        hidden[nhidden].entry = (uint8_t)e;
                        hidden[nhidden].owner = (uint8_t)c;
                        hidden[nhidden].ptr = page;
                        hidden[nhidden].counter = counter;
                        nhidden++;
                        set_rd(o, e, NULL);
                    }
    }
    parked[c] = 1;
    m.stats.parks[c]++;
    park_n[c] = k.m_npark;
    for (int i = 0; i < k.m_npark; i++)
    {
        park_pages[c][i] = k.m_park_page[i];
        park_offs[c][i] = k.m_park_off[i];
        watch[k.m_park_page[i]] |= (uint8_t)(1u << c);
    }
}

/* what: a CUS30 offset or NS1_EV_* (ns1.h) */
static void NS1_HOT(add_event)(int c, uint32_t what, uint8_t value)
{
    if (nevents >= NS1_MAX_EVENTS)
    {
        m.stats.events_dropped++;
        return;
    }
    int32_t t = cycle_of(c);
    if (t >= NS1_FRAME_CYCLES)
        t = NS1_FRAME_CYCLES - 1;
    event_cpu[nevents] = (uint8_t)c;
    events[nevents++] = NS1_EV(t, what, value);
}

/* --- The C117 and the virtual space ------------------------------------------ */

/* where virtual address va (a 256-byte page) is read from, or NULL */
static const uint8_t *NS1_HOT(vpage_rd)(uint32_t va)
{
    if (va >= 0x400000)
    {
        const int slot = (int)((va - 0x400000) >> 19);
        if (!m.slots.offset[slot])
            return zero_page;
        return m.part[NS1_P_MAIN] + m.slots.offset[slot] + ((va & 0x7ffff) & m.slots.mask[slot]);
    }
    if (va >= 0x300000)
        return va < 0x308000 ? m.work + (va - 0x300000) : zero_page;
    if (va >= 0x2f0000 && va < 0x2f8000)
        return m.tiles + (va - 0x2f0000);
    if (va >= 0x2fc000 && va < 0x2fc800)
        return m.scratch + (va - 0x2fc000);
    if (va >= 0x2fc800 && va < 0x2fd000)
        return m.sprites + (va - 0x2fc800);
    if (va >= 0x2fe000 && va < 0x2ff000)
        return m.cus30 + ((va - 0x2fe000) & 0x3ff);
    if (va >= 0x2ff000 && va < 0x300000)
        return m.triram + ((va - 0x2ff000) & 0x7ff);
    if (va >= 0x2e0000 && va < 0x2e8000)
    {
        const uint32_t o = va - 0x2e0000;
        const int ch = (int)(o >> 11) & 3;
        if (ch < 3)
            return m.pal + ch * 0x2000 + (((o & 0x6000) >> 2) | (o & 0x7ff));
        return NULL; /* the C116's registers */
    }
    if (va >= 0x2f8000 && va < 0x2fa000)
        return NULL; /* the key chip */
    if (va >= 0x2fd000 && va < 0x2fe000)
        return NULL; /* the tile layers' control */
    return zero_page;
}

/* where it is written straight, or NULL (main_write) */
static uint8_t *NS1_HOT(vpage_wr)(uint32_t va)
{
    if (va >= 0x300000 && va < 0x308000)
        return m.work + (va - 0x300000);
    if (va >= 0x2f0000 && va < 0x2f8000)
        return m.tiles + (va - 0x2f0000);
    if (va >= 0x2fc000 && va < 0x2fcf00)
        return va < 0x2fc800 ? m.scratch + (va - 0x2fc000) : m.sprites + (va - 0x2fc800);
    if (va >= 0x2ff000 && va < 0x300000)
        return m.triram + ((va - 0x2ff000) & 0x7ff);
    return NULL;
}

static void NS1_HOT(map_bank)(int c, int b)
{
    m6809_mem *mem = &cpu[c].mem;
    for (int j = 0; j < 32; j++)
    {
        const uint32_t va = m.bank[c][b] + (uint32_t)j * 256;
        mem->rd[b * 32 + j] = vpage_rd(va);
        mem->wr[b * 32 + j] = b == 7 ? NULL : vpage_wr(va); /* $E000-$FFFF writes: the C117 */
    }
}

static void NS1_HOT(map_banks)(int c)
{
    for (int b = 0; b < 8; b++)
        map_bank(c, b);
}

/* --- The key chips (namcos1_m.cpp) ---------------------------------------------- */

static int key_type, key_id, key_reg, key_rng, key_swap4_arg, key_swap4, key_bottom4, key_top4;

static void key_init(int init)
{
    key_type = 0;
    key_id = 0;
    key_reg = key_rng = key_swap4_arg = key_swap4 = key_bottom4 = key_top4 = -1;
    switch (init)
    {
    case NS1_INIT_DSPIRIT:
        key_type = 1, key_id = 0x36;
        break;
    case NS1_INIT_PACMANIA:
        key_type = 2, key_id = 0x12;
        break;
    case NS1_INIT_GALAGA88:
        key_type = 2, key_id = 0x31;
        break;
    case NS1_INIT_SPLATTER: /* key_type_3_init(181, 3, 4, -1, -1, -1, -1) */
        key_type = 3, key_id = 181, key_reg = 3, key_rng = 4;
        break;
    case NS1_INIT_DANGSEED: /* key_type_3_init(308, 6, -1, 5, -1, 0, 4) */
        key_type = 3, key_id = 308, key_reg = 6, key_swap4_arg = 5, key_bottom4 = 0, key_top4 = 4;
        break;
    default: /* Shadowland: none */
        break;
    }
}

/* MAME's machine().rand(): any sequence will do; a fixed one keeps the host
 * harness's runs the same */
static uint8_t NS1_HOT(key_random)(void)
{
    m.rng = m.rng * 1103515245u + 12345u;
    return (uint8_t)(m.rng >> 16);
}

static uint8_t NS1_HOT(key_r)(uint32_t offset)
{
    switch (key_type)
    {
    case 1:
        if (offset < 3)
        {
            const int d = m.key[0], n = (m.key[1] << 8) | m.key[2];
            const int q = d ? n / d : 0xffff, r = d ? n % d : 0;
            return (uint8_t)(offset == 0 ? r : offset == 1 ? q >> 8 : q);
        }
        return offset == 3 ? (uint8_t)key_id : 0;
    case 2:
        m.key_high = 0;
        if (offset < 4)
            return (uint8_t)(offset == 0 ? m.key_remainder >> 8 : offset == 1 ? m.key_remainder
                             : offset == 2 ? m.key_quotient >> 8 : m.key_quotient);
        return offset == 4 ? (uint8_t)key_id : 0;
    case 3:
    {
        const int op = (int)(offset & 0x70) >> 4;
        if (op == key_reg)
            return (uint8_t)key_id;
        if (op == key_rng)
            return key_random();
        if (op == key_swap4)
            return (uint8_t)((m.key[key_swap4_arg] << 4) | (m.key[key_swap4_arg] >> 4));
        if (op == key_bottom4)
            return (uint8_t)((offset << 4) | (m.key[key_swap4_arg] & 0x0f));
        if (op == key_top4)
            return (uint8_t)((offset << 4) | (m.key[key_swap4_arg] >> 4));
        return 0;
    }
    default:
        return 0;
    }
}

static void NS1_HOT(key_w)(uint32_t offset, uint8_t data)
{
    switch (key_type)
    {
    case 1:
        if (offset < 4)
            m.key[offset] = data;
        break;
    case 2:
        if (offset < 5)
        {
            m.key[offset] = data;
            if (offset == 3)
            {
                const uint32_t d = (uint32_t)(m.key[0] << 8 | m.key[1]);
                const uint32_t n = (uint32_t)m.key_high << 16 | (uint32_t)(m.key[2] << 8 | m.key[3]);
                m.key_quotient = (uint16_t)(d ? n / d : 0xffff);
                m.key_remainder = (uint16_t)(d ? n % d : 0);
                m.key_high = (uint16_t)(m.key[2] << 8 | m.key[3]);
            }
        }
        break;
    case 3:
        m.key[(offset & 0x70) >> 4] = data;
        break;
    default:
        break;
    }
}

/* --- The watchdog ------------------------------------------------------------------ */

/* MAME: the watchdog is cleared when main, sub and sound have all kicked it
 * since it was last cleared (the main CPU alone while the others are held in
 * reset), and resets the board 3 s after. Here: it resets the board when a
 * CPU running has not kicked it for 3 s. The same unless a CPU stops kicking,
 * and a kick repeated is then no event: a loop that only kicks it is a wait
 * loop to skip. */
static void watchdog_clear(void)
{
    for (int c = 0; c < 3; c++)
        m.wdog_kick[c] = m.frame;
}

/* in: 0 main, 1 sub (C117 $F200), 2 sound ($D001) */
static void NS1_HOT(watchdog_kick)(int in)
{
    if (!m.subres)
        watchdog_clear(); /* the others held: the main CPU's kick alone */
    else
        m.wdog_kick[in] = m.frame;
}

/* --- The main and the sub CPU ---------------------------------------------------------- */

static void reset_others(void);

static uint8_t NS1_HOT(vread)(uint32_t va)
{
    if (va >= 0x2e0000 && va < 0x2e8000)
    {
        /* the C116's registers (the colours are read straight) */
        const uint32_t o = va - 0x2e0000;
        const int reg = (int)(o & 0xf) >> 1;
        return (uint8_t)((o & 1) ? m.pal_regs[reg] : m.pal_regs[reg] >> 8);
    }
    if (va >= 0x2f8000 && va < 0x2fa000)
        return key_r(va - 0x2f8000);
    if (va >= 0x2fd000 && va < 0x2fe000)
        return m.ctrl[va & 0x1f];
    return 0;
}

static void NS1_HOT(vwrite)(int c, uint32_t va, uint8_t data)
{
    if (va >= 0x2e0000 && va < 0x2e8000)
    {
        const uint32_t o = va - 0x2e0000;
        const int ch = (int)(o >> 11) & 3;
        if (ch == 3)
        {
            const int reg = (int)(o & 0xf) >> 1;
            m.pal_regs[reg] = (uint16_t)((o & 1) ? (m.pal_regs[reg] & 0xff00) | data
                                                 : (m.pal_regs[reg] & 0x00ff) | data << 8);
            return;
        }
        const int pen = (int)(((o & 0x6000) >> 2) | (o & 0x7ff));
        note_write(&m.pal[ch * 0x2000 + pen]);
        m.pal[ch * 0x2000 + pen] = data;
        ns1_palette_write(pen);
        return;
    }
    if (va >= 0x2fe000 && va < 0x2ff000)
    {
        const int o = (int)(va - 0x2fe000) & 0x3ff;
        note_write(&m.cus30[o]);
        m.cus30[o] = data;
        if (o < 0x140)
            add_event(c, (uint32_t)o, data);
        return;
    }
    if (va >= 0x2fcf00 && va < 0x2fd000)
    {
        /* the sprite chip's registers: $7F2 buffers the list, $7F6 flips */
        const int o = (int)(va - 0x2fc800);
        note_write(&m.sprites[o]);
        m.sprites[o] = data;
        if (o == 0x7f2)
            m.copy_sprites = 1;
        else if (o == 0x7f6)
            ns1_flip = data & 1;
        return;
    }
    if (va >= 0x2fd000 && va < 0x2fe000)
    {
        m.ctrl[va & 0x1f] = data;
        return;
    }
    if (va >= 0x2f8000 && va < 0x2fa000)
        key_w(va - 0x2f8000, data);
    /* the 3D glasses ($2C0000), the ROMs and the rest: nothing */
}

/* the C117's registers, $E000-$FFFF */
static void NS1_HOT(c117_w)(int c, uint16_t addr, uint8_t data)
{
    const int reg = (addr >> 9) & 0xf;
    switch (reg)
    {
    case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7:
    {
        uint32_t *bank = &m.bank[c][reg];
        if (!(addr & 1))
            *bank = (*bank & 0x1fe000) | (uint32_t)(data & 3) * 0x200000;
        else
            *bank = (*bank & 0x600000) | (uint32_t)data * 0x2000;
        map_bank(c, reg);
        break;
    }
    case 8: /* SUBRES */
        if (c == C_MAIN)
        {
            const uint8_t run = data & 1;
            if (run != m.subres)
            {
                for (int o = C_SUB; o <= C_SOUND; o++)
                    unpark(o, wake_time(o));
                m.mcu_patch = 0;
                m.subres = run;
                if (run)
                    reset_others();
            }
            watchdog_clear(); /* held or let go: their time starts now */
        }
        break;
    case 9: /* the watchdog */
        watchdog_kick(c);
        break;
    case 11: /* IRQ acknowledge */
        set_line(c, M6809_IRQ_LINE, CLEAR_LINE);
        break;
    case 12: /* FIRQ acknowledge */
        set_line(c, M6809_FIRQ_LINE, CLEAR_LINE);
        break;
    case 13: /* the sub CPU's FIRQ */
        if (c == C_MAIN)
            set_line(C_SUB, M6809_FIRQ_LINE, ASSERT_LINE);
        break;
    case 14: /* the sub CPU's first ROM bank */
        if (c == C_MAIN)
        {
            if (parked[C_SUB])
                unpark(C_SUB, wake_time(C_SUB));
            cpu[C_SUB].m_track_dirty = 1; /* its code may change under its loop */
            m.bank[C_SUB][7] = 0x600000 | (uint32_t)data * 0x2000;
            map_bank(C_SUB, 7);
        }
        break;
    default:
        break;
    }
}

static uint8_t NS1_HOT(main_read)(void *ctx, uint16_t addr)
{
    const int c = (int)(intptr_t)ctx;
    if (nhidden)
    {
        const uint8_t *h = hidden_read(c, addr);
        if (h)
            return *h;
    }
    return vread(m.bank[c][addr >> 13] | (addr & 0x1fffu));
}

static void NS1_HOT(main_write)(void *ctx, uint16_t addr, uint8_t data)
{
    const int c = (int)(intptr_t)ctx;
    /* the watchdog kicked again, an interrupt acknowledged again: no event */
    const int reg = (addr >> 9) & 0xf;
    if (!(addr >= 0xf000 && (reg == 9 || (reg == 11 && !line_state[c][M6809_IRQ_LINE]) ||
                             (reg == 12 && !line_state[c][M6809_FIRQ_LINE]))))
        cpu[c].spin_break();
    if (addr >= 0xe000)
        c117_w(c, addr, data);
    else
        vwrite(c, m.bank[c][addr >> 13] | (addr & 0x1fffu), data);
}

/* --- The sound CPU ------------------------------------------------------------------- */

static inline int NS1_HOT(sample_of)(int32_t cycle)
{
    return (int)(((uint32_t)cycle * (uint32_t)nout) / (uint32_t)NS1_FRAME_CYCLES);
}

/* ym_timers brought to the sound CPU's time */
static void NS1_HOT(ym_catch_up)(int32_t cycle)
{
    const int s = sample_of(cycle);
    if (s > ym_pos)
    {
        ym2151_timers_advance(&ym_timers, s - ym_pos);
        ym_pos = s;
    }
}

static void NS1_HOT(map_sound_bank)(void)
{
    const uint8_t *rom = m.part[NS1_P_SOUND] + m.snd_bank * 0x4000;
    for (int p = 0; p < 0x40; p++)
        cpu[C_SOUND].mem.rd[p] = rom + p * 256;
}

static uint8_t NS1_HOT(sound_read)(void *ctx, uint16_t addr)
{
    (void)ctx;
    if (nhidden)
    {
        const uint8_t *h = hidden_read(C_SOUND, addr);
        if (h)
            return *h;
    }
    if ((addr & 0xfffe) == 0x4000)
    {
        const int32_t now = cycle_of(C_SOUND);
        ym_catch_up(now);
        /* a loop polling the timers' flags is skipped no further than the
         * next change (as pico-contra's sound CPU) */
        const int n = ym2151_timers_horizon(&ym_timers);
        if (n >= 0)
        {
            const uint32_t change = (uint32_t)(ym_pos + n);
            const int32_t cyc = (int32_t)((change * (uint32_t)NS1_FRAME_CYCLES + (uint32_t)nout - 1) / (uint32_t)nout);
            cpu[C_SOUND].spin_floor(t_end_c[C_SOUND] - (cyc - 1)); /* its own budget's end */
        }
        return ym2151_timers_read(&ym_timers, addr & 1);
    }
    return 0;
}

static void NS1_HOT(sound_write)(void *ctx, uint16_t addr, uint8_t data)
{
    (void)ctx;
    if (!(addr == 0xd001 || (addr == 0xe000 && !line_state[C_SOUND][M6809_IRQ_LINE])))
        cpu[C_SOUND].spin_break(); /* not the watchdog or an acknowledge again */
    if ((addr & 0xfffe) == 0x4000)
    {
        ym_catch_up(cycle_of(C_SOUND));
        ym2151_timers_write(&ym_timers, addr & 1, data);
        add_event(C_SOUND, (addr & 1) ? NS1_EV_YM_DATA : NS1_EV_YM_ADDR, data);
        set_line(C_SOUND, M6809_FIRQ_LINE, ym2151_timers_irq(&ym_timers) ? ASSERT_LINE : CLEAR_LINE);
    }
    else if (addr >= 0x5000 && addr < 0x6000)
    {
        const int o = addr & 0x3ff;
        note_write(&m.cus30[o]);
        m.cus30[o] = data;
        if (o < 0x140)
            add_event(C_SOUND, (uint32_t)o, data);
    }
    else if ((addr & 0xfffe) == 0xc000)
    {
        m.snd_bank = (data & 0x70) >> 4;
        map_sound_bank();
    }
    else if (addr == 0xd001)
        watchdog_kick(2);
    else if (addr == 0xe000)
        set_line(C_SOUND, M6809_IRQ_LINE, CLEAR_LINE);
}

static void map_sound(void)
{
    m6809_mem *mem = &cpu[C_SOUND].mem;
    for (int p = 0; p < 256; p++)
        mem->rd[p] = mem->wr[p] = NULL;
    map_sound_bank();
    for (int p = 0x50; p < 0x60; p++)
        mem->rd[p] = m.cus30 + (p & 3) * 256; /* writes: logged */
    for (int p = 0x70; p < 0x80; p++)
        mem->rd[p] = mem->wr[p] = m.triram + (p & 7) * 256;
    for (int p = 0x80; p < 0xa0; p++)
        mem->rd[p] = mem->wr[p] = m.sndram + (p - 0x80) * 256;
    for (int p = 0xc0; p < 0x100; p++)
        mem->rd[p] = m.part[NS1_P_SOUND] + (p - 0xc0) * 256;
    mem->read = sound_read;
    mem->write = sound_write;
    mem->ctx = NULL;
    mem->irq_ack = NULL;
}

/* --- The MCU ------------------------------------------------------------------------ */

static void NS1_HOT(map_mcu_bank)(void)
{
    const uint8_t *rom = m.part[NS1_P_VOICE] + m.mcu_bank * 0x8000;
    for (int p = 0; p < 0x80; p++)
        mcu.rd[0x40 + p] = rom + p * 256;
}

static uint8_t NS1_HOT(mcu_read)(void *ctx, uint16_t addr)
{
    (void)ctx;
    if (nhidden)
    {
        const uint8_t *h = hidden_read(C_MCU, addr);
        if (h)
            return *h;
    }
    if (addr >= 0x1000 && addr < 0x1004)
    {
        /* dsw_r: an LS157 picks switches 1-4 or 5-8 (address bit 1), their
         * order reversed; active low */
        const uint8_t sw = (uint8_t)~(m.dsw | ((m.inputs & NS1_IN_TEST) ? 1 : 0));
        const uint8_t nib = (addr & 2) ? sw >> 4 : sw & 15;
        const uint8_t rev = (uint8_t)((nib & 1) << 3 | (nib & 2) << 1 | (nib & 4) >> 1 | (nib & 8) >> 3);
        return 0xf0 | rev;
    }
    if (addr == 0x1400 || addr == 0x1401)
    {
        const uint32_t p = addr == 0x1400 ? m.inputs : m.inputs >> 8;
        const uint32_t start = addr == 0x1400 ? NS1_IN_START1 : NS1_IN_START2;
        return (uint8_t)~((p & 0x7f) | ((m.inputs & start) ? 0x80 : 0));
    }
    return 0;
}

static void NS1_HOT(mcu_write)(void *ctx, uint16_t addr, uint8_t data)
{
    (void)ctx;
    if (addr >= 0xc000 && addr < 0xc100)
    {
        if (addr == 0xc000)
        {
            /* MAME's mcu_patch_w */
            if (m.mcu_patch == 0xa6)
                return;
            m.mcu_patch = data;
        }
        if (m.triram[addr - 0xc000] != data)
            mcu.spin_break();
        note_write(&m.triram[addr - 0xc000]);
        m.triram[addr - 0xc000] = data;
    }
    else if (addr >= 0xc800 && addr < 0xd000)
    {
        uint8_t *q = &m.nvram[addr - 0xc800];
        if (*q != data)
        {
            *q = data;
            mcu.spin_break();
            m.nvram_changed = 1;
        }
    }
    else if (addr == 0xd000)
    {
        mcu.spin_break();
        add_event(C_MCU, NS1_EV_DAC0, data);
    }
    else if (addr == 0xd400)
    {
        mcu.spin_break();
        add_event(C_MCU, NS1_EV_DAC1, data);
    }
    else if (addr == 0xd800)
    {
        /* mcu_bankswitch_w: bits 2-7 the ROM (ROM 0 with A16 inverted),
         * bits 0-1 A15-A16 */
        int bank;
        switch (data & 0xfc)
        {
        case 0xf8: bank = 0; data ^= 2; break;
        case 0xf4: bank = 4; break;
        case 0xec: bank = 8; break;
        case 0xdc: bank = 12; break;
        case 0xbc: bank = 16; break;
        case 0x7c: bank = 20; break;
        default: bank = 0; break;
        }
        if (m.mcu_bank != (uint8_t)(bank + (data & 3)))
        {
            mcu.spin_break(); /* the same bank again: no event */
            m.mcu_bank = (uint8_t)(bank + (data & 3));
            map_mcu_bank();
        }
    }
    else if (addr == 0xf000)
    {
        if (line_state[C_MCU][0])
            mcu.spin_break();
        line_state[C_MCU][0] = 0;
        mcu.set_input(0, CLEAR_LINE);
    }
}

static void NS1_HOT(mcu_port_w)(void *ctx, int port, uint8_t data)
{
    (void)ctx;
    if (port == 2)
    {
        mcu.spin_break();
        add_event(C_MCU, NS1_EV_DAC_GAIN, data);
    }
    /* port 1: the coin lockout and counters */
}

static uint8_t NS1_HOT(mcu_port_r)(void *ctx, int port)
{
    (void)ctx;
    if (port != 1)
        return 0xff;
    uint8_t v = 0xff; /* COIN, active low */
    if (m.inputs & NS1_IN_COIN2)
        v &= (uint8_t)~0x08;
    if (m.inputs & NS1_IN_COIN1)
        v &= (uint8_t)~0x10;
    if (m.inputs & NS1_IN_SERVICE)
        v &= (uint8_t)~0x40;
    return v;
}

/* the MCU's reads through its callback that cannot change within a frame:
 * the DIP switches, the controls, nothing at 0015-007f */
static int NS1_HOT(mcu_stable)(void *ctx, uint16_t addr)
{
    (void)ctx;
    return (addr >= 0x1000 && addr < 0x1004) || addr == 0x1400 || addr == 0x1401 || (addr >= 0x15 && addr < 0x80);
}

static void map_mcu(void)
{
    for (int p = 0; p < 256; p++)
    {
        mcu.rd[p] = NULL;
        mcu.wr[p] = NULL;
    }
    map_mcu_bank();
    for (int p = 0; p < 8; p++)
    {
        mcu.rd[0xc0 + p] = m.triram + p * 256;
        mcu.wr[0xc0 + p] = p ? m.triram + p * 256 : NULL; /* $C000: mcu_patch_w */
        mcu.rd[0xc8 + p] = m.nvram + p * 256; /* written in mcu_write: kept on the card */
    }
    mcu.read = mcu_read;
    mcu.write = mcu_write;
    mcu.port_w = mcu_port_w;
    mcu.port_r = mcu_port_r;
    mcu.ctx = NULL;
    mcu.rom = m.part[NS1_P_MCU];
    for (int p = 0; p < 0x10; p++)
        mcu.rd[0xf0 + p] = mcu.rom + p * 256; /* its internal ROM: the inline read (RM) */
}

/* --- Life cycle ---------------------------------------------------------------------- */

void ns1_init(ns1_fmt_t fmt, int rate)
{
    samplerate = rate;
    nout = rate / 60;
    ns1_video_init(fmt);
    ns1_sound_init(rate);
}

/* the sub CPU, the sound CPU and the MCU leave reset (MAME's subres_w) */
static void reset_others(void)
{
    cpu[C_SUB].reset();
    cpu[C_SOUND].reset();
    mcu.reset();
}

void ns1_reset(void)
{
    if (m.set < 0)
        return;
    memset(m.work, 0, 0x8000);
    memset(m.tiles, 0, 0x8000);
    memset(m.scratch, 0, 0x800);
    memset(m.sprites, 0, 0x800);
    memset(m.cus30, 0, 0x400);
    memset(m.triram, 0, 0x800);
    memset(m.sndram, 0, 0x2000);
    memset(m.pal, 0, 3 * 0x2000);
    memset(m.ctrl, 0, sizeof(m.ctrl));
    memset(m.pal_regs, 0, sizeof(m.pal_regs));
    memset(m.key, 0, sizeof(m.key));
    m.key_quotient = m.key_remainder = m.key_high = 0;
    m.rng = 0x12345678u;
    m.copy_sprites = 0;
    m.mcu_patch = 0;
    m.snd_bank = 0;
    m.mcu_bank = 0;
    m.frame = 0;
    m.flash_frame = 0;
    nevents = 0;
    watchdog_clear();
    ns1_video_reset();
    ym2151_timers_reset(&ym_timers);

    /* the C117's reset: the default banks, the others held in reset */
    memset(m.bank, 0, sizeof(m.bank));
    m.bank[C_MAIN][0] = m.bank[C_MAIN][1] = 0x180 * 0x2000;
    m.bank[C_MAIN][7] = 0x3ff * 0x2000;
    m.bank[C_SUB][0] = 0x180 * 0x2000;
    m.bank[C_SUB][7] = 0x3ff * 0x2000;
    m.subres = 0;
    for (int c = 0; c < 2; c++)
    {
        m6809_mem *mem = &cpu[c].mem;
        mem->read = main_read;
        mem->write = main_write;
        mem->ctx = (void *)(intptr_t)c;
        mem->irq_ack = NULL;
        map_banks(c);
    }
    map_sound();
    map_mcu();
    /* the shared memory and its watched pages (see "CPUs set aside") */
    memset(watch, 0, sizeof(watch));
    memset(parked, 0, sizeof(parked));
    memset(t_cpu, 0, sizeof(t_cpu));
    memset(line_state, 0, sizeof(line_state));
    nhidden = 0;
    running = -1;
    arena = m.work;
    for (int c = 0; c < 3; c++)
    {
        m6809_mem *mem = &cpu[c].mem;
        mem->arena = arena;
        mem->arena_pages = ARENA_PAGES;
        mem->watch = watch;
        mem->wake = wake_page;
        mem->stable = NULL;
        mem->self = c;
        mem->ext_lo = m.tiles;
        mem->ext_hi = m.pal + 3 * 0x2000;
    }
    mcu.arena = arena;
    mcu.arena_pages = ARENA_PAGES;
    mcu.watch = watch;
    mcu.wake = wake_page;
    mcu.stable = mcu_stable;
    mcu.self = C_MCU;
    for (int c = 0; c < 3; c++)
    {
        cpu[c].m_icount = 0;
        cpu[c].set_input(M6809_IRQ_LINE, CLEAR_LINE);
        cpu[c].set_input(M6809_FIRQ_LINE, CLEAR_LINE);
        cpu[c].reset();
    }
    mcu.m_icount = 0;
    mcu.set_input(0, CLEAR_LINE);
    mcu.reset();
}

int ns1_start(ns1_set_id_t set, int variant, const uint8_t *const *parts, const uint32_t *part_sizes,
              ns1_alloc_fn fast, ns1_alloc_fn slow)
{
    if ((int)set < 0 || set >= NS1_SET_COUNT || variant < 0 || variant >= ns1_sets[set].nvariants)
        return 0;
    m.set = -1;
    m.fast_bytes = 0;
    for (int p = 0; p < NS1_P_COUNT; p++)
    {
        m.part[p] = parts[p];
        m.part_size[p] = part_sizes[p];
    }
    memcpy(&m.slots, parts[NS1_P_MAIN], sizeof(m.slots));
    /* the shared memory: once, kept across sets */
    if (!m.work)
    {
        const uint32_t total = ARENA_BYTES; /* one block: the watched pages are its */
        uint8_t *p = fast ? (uint8_t *)fast(total) : NULL;
        uint8_t *q = slow ? (uint8_t *)slow(NS1_SLOW_BYTES) : NULL;
        if (!p || !q)
            return 0;
        m.work = p, p += 0x8000;
        m.scratch = p, p += 0x800;
        m.sprites = p, p += 0x800;
        m.cus30 = p, p += 0x400;
        m.triram = p, p += 0x800;
        m.nvram = p, p += 0x800;
        m.tiles = q, q += 0x8000;
        m.pal = q, q += 3 * 0x2000;
        m.sndram = q;
        m.fast_bytes = total;
    }
    memset(m.nvram, 0, 0x800); /* MAME's NVRAM default: all 0 */
    m.info = &ns1_sets[set];
    key_init(m.info->init[variant]);
    /* Dragon Spirit's lightning (NS1_OPT_FLASHES): the intro at the start of
     * a game sets layer 0's palette bank from a table of keyframes, the
     * instruction at $8A2D storing it in the layer table at $4071; bank 0
     * is a lightning flash (the sequencer plays the thunder with it). The
     * same in all three versions. Watched, so that the picture can leave
     * the flashes out (ns1_video.c). */
    for (int c = 0; c < 3; c++)
        cpu[c].m_spy_addr = cpu[c].m_spy_pc = 0;
    if (m.info->init[variant] == NS1_INIT_DSPIRIT)
    {
        cpu[C_MAIN].m_spy_addr = 0x4071;
        cpu[C_MAIN].m_spy_pc = 0x8a2d;
    }
    m.flash_frame = 0;
    m.flash_hits = cpu[C_MAIN].m_spy_hits;
    ns1_video_start();
    for (int c = 0; c < 3; c++)
        cpu[c].start();
    mcu.start();
    ym2151_timers_init(&ym_timers, 3579545, (uint32_t)samplerate);
    m.set = set;
    m.variant = variant;
    ns1_reset();
    return 1;
}

int ns1_running(void)
{
    return m.set;
}

uint32_t ns1_fast_bytes(void)
{
    return m.fast_bytes;
}

void ns1_set_dips(const uint8_t *ports)
{
    m.dsw = ports[NS1_DIP_DSW];
    m.opts = ports[NS1_DIP_OPTS];
}

uint8_t *ns1_backup(int *changed)
{
    if (changed)
    {
        *changed = m.nvram_changed;
        m.nvram_changed = 0;
    }
    return m.set < 0 ? NULL : m.nvram;
}

const ns1_stats_t *ns1_stats(void)
{
    for (int c = 0; c < 3; c++)
        m.stats.pc[c] = cpu[c].pc();
    m.stats.pc[C_MCU] = mcu.pc();
    return &m.stats;
}

int ns1_take_events(const ns1_event_t **ev)
{
    *ev = events;
    return nevents;
}

/* --- Running ------------------------------------------------------------------------ */

void NS1_HOT(ns1_run_frame)(uint32_t inputs)
{
    if (m.set < 0)
        return;
    NS1_PROF_START(t_frame);
    m.inputs = inputs;
    nevents = 0;
    ym_pos = 0;

    /* the start of vblank (MAME's screen_vblank, rising edge); no loop is
     * seen across it (the sprite list is copied by the board) */
    for (int c = 0; c < 3; c++)
        cpu[c].m_track_dirty = 1;
    mcu.m_track_dirty = 1; /* and the inputs may change */
    if (m.copy_sprites)
    {
        ns1_copy_sprites();
        m.copy_sprites = 0;
    }
    t_end = NS1_SLICE;
    set_line(C_MAIN, M6809_IRQ_LINE, ASSERT_LINE);
    set_line(C_SUB, M6809_IRQ_LINE, ASSERT_LINE);
    uint32_t skipped0[4];
    for (int c = 0; c < 3; c++)
        skipped0[c] = cpu[c].skipped;
    skipped0[C_MCU] = mcu.skipped;
    const int others = m.subres;

    for (int s = 0; s < NS1_SLICES; s++)
    {
        const int32_t t0 = s * NS1_SLICE;
        t_end = t0 + NS1_SLICE;
        /* counter loops whose byte nears a flag's change: back to slices */
        for (int c = 0; c < 4; c++)
            if (parked[c] && park_until[c] >= 0 && park_until[c] <= t_end)
            {
                const int r = running;
                running = -1;
                unpark(c, t0);
                running = r;
            }
        if (t0 == VBLANK_END_CYCLE && m.subres)
        {
            /* the end of vblank: the sound CPU's IRQ and the MCU's IRQ1 */
            set_line(C_SOUND, M6809_IRQ_LINE, ASSERT_LINE);
            mcu_line(ASSERT_LINE);
        }
        if (!parked[C_MAIN])
        {
            run_cpu(C_MAIN, t_end);
            try_park(C_MAIN);
        }
        if (m.subres)
        {
            for (int c = C_SUB; c <= C_SOUND; c++)
                if (!parked[c])
                {
                    run_cpu(c, t_end);
                    try_park(c);
                }
            if (!parked[C_MCU])
            {
                run_cpu(C_MCU, t_end);
                try_park_mcu();
            }
            NS1_PROF_START(t_ym);
            ym_catch_up(t_end);
            NS1_PROF_ADD(11, t_ym);
            /* after the slice's runs: a CPU set aside has run it already */
            running = 4;
            set_line(C_SOUND, M6809_FIRQ_LINE, ym2151_timers_irq(&ym_timers) ? ASSERT_LINE : CLEAR_LINE);
            running = -1;
        }
        else
            t_cpu[C_SUB] = t_cpu[C_SOUND] = t_cpu[C_MCU] = t_end; /* held in reset */
    }
    /* the frame's end: every CPU brought to it, the debts carried (the
     * cores keep their negative budgets), the clock of the timers wound
     * back */
    for (int c = 0; c < 4; c++)
        unpark(c, NS1_FRAME_CYCLES);
    for (int c = 0; c < 4; c++)
        t_cpu[c] = 0;
    ym_catch_up(NS1_FRAME_CYCLES);
    m.frame++;
    for (int c = 0; c < (m.subres ? 3 : 1); c++)
        if (m.frame - m.wdog_kick[c] >= WATCHDOG_FRAMES)
        {
            m.stats.watchdog_resets++;
            ns1_reset();
            break;
        }
    if (nevents > (int)m.stats.max_events)
        m.stats.max_events = (uint32_t)nevents;
    /* the events in order of time, a CPU's own in the order made: the
     * sound does not depend on when a CPU set aside was brought up to time
     * (they are nearly in order: an insertion sort) */
    for (int k = 1; k < nevents; k++)
    {
        const ns1_event_t e = events[k];
        const uint8_t c = event_cpu[k];
        const uint32_t key = NS1_EV_CYCLE(e) << 2 | c;
        int j = k;
        while (j > 0 && (NS1_EV_CYCLE(events[j - 1]) << 2 | event_cpu[j - 1]) > key)
        {
            events[j] = events[j - 1];
            event_cpu[j] = event_cpu[j - 1];
            j--;
        }
        events[j] = e;
        event_cpu[j] = c;
    }
    /* the cycles each CPU ran (not skipped) */
    for (int c = 0; c < 4; c++)
    {
        const uint32_t sk = (c == C_MCU ? mcu.skipped : cpu[c].skipped) - skipped0[c];
        m.stats.cycles_run[c] = c == C_MAIN || others ? NS1_FRAME_CYCLES - sk : 0;
    }
    if (cpu[C_MAIN].m_spy_hits != m.flash_hits)
    {
        m.flash_hits = cpu[C_MAIN].m_spy_hits;
        m.flash_frame = m.frame; /* Dragon Spirit's lightning sequencer ran */
    }
    NS1_PROF_ADD(4, t_frame);
}

#ifndef PICO_ON_DEVICE
/* the host harness: a byte as CPU c reads it, where it is memory (else 0) */
extern "C" uint8_t ns1_peek(int c, uint16_t addr)
{
    const uint8_t *p = rd_table(c)[addr >> 8];
    return p ? p[addr & 0xff] : 0;
}
#endif

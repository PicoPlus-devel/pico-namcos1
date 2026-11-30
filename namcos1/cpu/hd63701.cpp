// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Hitachi HD63701V0, after MAME's src/devices/cpu/m6800; see hd63701.h. The
 * macros and functions below are MAME's (m6800.cpp, m6801.cpp) with the
 * device framework taken out.
 */
#include "hd63701.h"

/* On the board the MCU's core runs from SRAM. */
#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "pico.h"
#ifndef M6801_HOT
#define M6801_HOT __not_in_flash("m6801")
#define M6801_HOT_INLINE __not_in_flash("m6801i") /* inline functions: a section of their own */
#endif
#endif
#ifndef M6801_HOT
#define M6801_HOT
#endif
#ifndef M6801_HOT_INLINE
#define M6801_HOT_INLINE
#endif

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int8_t s8;
typedef int16_t s16;

#define pPPC m_ppc
#define pPC m_pc
#define pS m_s
#define pX m_x
#define pD m_d

#define PC m_pc.w.l
#define PCD m_pc.d
#define S m_s.w.l
#define SD m_s.d
#define X m_x.w.l
#define D m_d.w.l
#define A m_d.b.h
#define B m_d.b.l
#define CC m_cc

#define EAD m_ea.d
#define EA m_ea.w.l

/* memory interface */
#define M_RDOP(Addr) RM(Addr)
#define M_RDOP_ARG(Addr) RM(Addr)

/* macros to access memory */
#define IMMBYTE(b) \
    b = M_RDOP_ARG(PCD); \
    PC++
#define IMMWORD(w) \
    w.d = (M_RDOP_ARG(PCD) << 8) | M_RDOP_ARG((PCD + 1) & 0xffff); \
    PC += 2

#define PUSHBYTE(b) \
    WM(SD, b); \
    --S
#define PUSHWORD(w) \
    WM(SD, w.b.l); \
    --S; \
    WM(SD, w.b.h); \
    --S
#define PULLBYTE(b) \
    S++; \
    b = RM(SD)
#define PULLWORD(w) \
    S++; \
    w.d = RM(SD) << 8; \
    S++; \
    w.d |= RM(SD)

/* CC masks                       HI NZVC
                                7654 3210   */
#define CLR_HNZVC CC &= 0xd0
#define CLR_NZV CC &= 0xf1
#define CLR_HNZC CC &= 0xd2
#define CLR_NZVC CC &= 0xf0
#define CLR_Z CC &= 0xfb
#define CLR_ZC CC &= 0xfa
#define CLR_C CC &= 0xfe

/* macros for CC -- CC bits affected should be reset before calling */
#define SET_Z(a) \
    if (!(a))    \
    SEZ
#define SET_Z8(a) SET_Z(u8(a))
#define SET_Z16(a) SET_Z(u16(a))
#define SET_N8(a) CC |= (((a) & 0x80) >> 4)
#define SET_N16(a) CC |= (((a) & 0x8000) >> 12)
#define SET_H(a, b, r) CC |= ((((a) ^ (b) ^ (r)) & 0x10) << 1)
#define SET_C8(a) CC |= (((a) & 0x100) >> 8)
#define SET_C16(a) CC |= (((a) & 0x10000) >> 16)
#define SET_V8(a, b, r) CC |= ((((a) ^ (b) ^ (r) ^ ((r) >> 1)) & 0x80) >> 6)
#define SET_V16(a, b, r) CC |= ((((a) ^ (b) ^ (r) ^ ((r) >> 1)) & 0x8000) >> 14)

#define SET_FLAGS8I(a)               \
    {                                \
        CC |= flags8i[(a) & 0xff];   \
    }
#define SET_FLAGS8D(a)               \
    {                                \
        CC |= flags8d[(a) & 0xff];   \
    }

/* combos */
#define SET_NZ8(a) \
    {              \
        SET_N8(a); \
        SET_Z8(a); \
    }
#define SET_NZ16(a) \
    {               \
        SET_N16(a); \
        SET_Z16(a); \
    }
#define SET_FLAGS8(a, b, r) \
    {                       \
        SET_N8(r);          \
        SET_Z8(r);          \
        SET_V8(a, b, r);    \
        SET_C8(r);          \
    }
#define SET_FLAGS16(a, b, r) \
    {                        \
        SET_N16(r);          \
        SET_Z16(r);          \
        SET_V16(a, b, r);    \
        SET_C16(r);          \
    }

/* for treating an u8 as a signed s16 */
#define SIGNED(b) (s16(b & 0x80 ? b | 0xff00 : b))

/* Macros for addressing modes */
#define DIRECT IMMBYTE(EAD)
#define IMM8 EA = PC++
#define IMM16      \
    {              \
        EA = PC;   \
        PC += 2;   \
    }
#define EXTENDED IMMWORD(m_ea)
#define INDEXED                              \
    {                                        \
        EA = X + (u8)M_RDOP_ARG(PCD);        \
        PC++;                                \
    }

/* macros to set status flags */
#if defined(SEC)
#undef SEC
#endif
#define SEC CC |= 0x01
#define CLC CC &= 0xfe
#define SEZ CC |= 0x04
#define CLZ CC &= 0xfb
#define SEN CC |= 0x08
#define CLN CC &= 0xf7
#define SEV CC |= 0x02
#define CLV CC &= 0xfd
#define SEH CC |= 0x20
#define CLH CC &= 0xdf
#define SEI CC |= 0x10
#define CLI CC &= ~0x10

/* macros for convenience */
#define DIRBYTE(b)       \
    {                    \
        DIRECT;          \
        b = RM(EAD);     \
    }
#define DIRWORD(w)       \
    {                    \
        DIRECT;          \
        w.d = RM16(EAD); \
    }
#define EXTBYTE(b)       \
    {                    \
        EXTENDED;        \
        b = RM(EAD);     \
    }
#define EXTWORD(w)       \
    {                    \
        EXTENDED;        \
        w.d = RM16(EAD); \
    }

#define IDXBYTE(b)       \
    {                    \
        INDEXED;         \
        b = RM(EAD);     \
    }
#define IDXWORD(w)       \
    {                    \
        INDEXED;         \
        w.d = RM16(EAD); \
    }

/* Macros for branch instructions */
#define BRANCH(f)              \
    {                          \
        IMMBYTE(t);            \
        if (f)                 \
        {                      \
            PC += SIGNED(t);   \
        }                      \
    }
#define NXORV ((CC & 0x08) ^ ((CC & 0x02) << 2))
#define NXORC ((CC & 0x08) ^ ((CC & 0x01) << 3))

/* ---------------------------------------------------------------------------
 * Memory: the chip's own, then what the board puts outside it
 * ------------------------------------------------------------------------ */

uint8_t M6801_HOT hd63701_cpu::RM_slow(uint32_t addr)
{
    addr &= 0xffff;
    if (addr >= 0xf000)
        return rom[addr - 0xf000];
    if (addr < 0x0100)
    {
        if (addr >= 0x0080)
            return m_iram[addr];
        if (addr <= 0x0014)
        {
#if NS1_MCU_SPIN
            if (m_track)
                m_track_bad = 1; /* the chip's registers: the timer moves on */
#endif
            return io_r((uint16_t)addr);
        }
#if NS1_MCU_SPIN
        if (m_track)
            track_read((uint16_t)addr, nullptr);
#endif
        return read(ctx, (uint16_t)addr); /* 0015-007f: outside the chip */
    }
    const uint8_t *p = rd[addr >> 8];
#if NS1_MCU_SPIN
    if (m_track)
        track_read((uint16_t)addr, p);
#endif
    return p ? p[addr & 0xff] : read(ctx, (uint16_t)addr);
}


inline void M6801_HOT_INLINE hd63701_cpu::WM(uint32_t addr, uint8_t value)
{
    addr &= 0xffff;
    if (addr >= 0xf000)
    {
        write(ctx, (uint16_t)addr, value); /* the ROM's addresses: writes go outside (Namco's IRQ1 ack at f000) */
        return;
    }
    if (addr < 0x0100)
    {
        if (addr >= 0x0080)
        {
            if (m_iram[addr] != value)
            {
                m_iram[addr] = value;
                m_writes++;
            }
        }
        else if (addr <= 0x0014)
        {
            io_w((uint16_t)addr, value);
            m_writes++;
        }
        else
            write(ctx, (uint16_t)addr, value); /* 0015-007f: outside the chip */
        return;
    }
    uint8_t *p = wr[addr >> 8];
    if (p)
    {
        uint8_t *q = p + (addr & 0xff);
        const uint32_t pg = (uint32_t)(q - arena) >> 8;
        if (pg < arena_pages && watch[pg])
            wake(ctx, pg, (uint32_t)(q - arena) & 0xff); /* another CPU reads this page */
        if (*q != value)
        {
            *q = value;
            m_writes++;
        }
    }
    else
        write(ctx, (uint16_t)addr, value);
}

#define TCSR_ETOI 0x04
#define TCSR_EOCI 0x08
#define TCSR_EICI 0x10
#define TCSR_TOF 0x20
#define TCSR_OCF 0x40
#define TCSR_ICF 0x80
#define P3CSR_IS3_ENABLE 0x40
#define P3CSR_IS3_FLAG 0x80
#define TSR_TOF 0x04
#define TSR_OCF1 0x08
#define TSR_OCF2 0x10
#define TSR_OCF3 0x20
#define TSR_ICF1 0x40
#define TSR_ICF2 0x80
#define TRCSR_TIE 0x04
#define TRCSR_RIE 0x10
#define TRCSR_TDRE 0x20
#define TRCSR_ORFE 0x40
#define TRCSR_RDRF 0x80

// A port's pins: the data where the DDR says output, the inputs elsewhere.
static inline uint8_t pins(uint8_t data, uint8_t ddr, uint8_t in) { return (uint8_t)((data & ddr) | (in & ~ddr)); }

uint8_t M6801_HOT hd63701_cpu::io_r(uint16_t reg)
{
    reg_read |= 1u << reg;
    switch (reg)
    {
    case 0x02: // port 1..4 data
    case 0x03:
    case 0x06:
    case 0x07:
    {
        const int p = reg == 0x02 ? 1 : reg == 0x03 ? 2 : reg == 0x06 ? 3 : 4;
        if (p == 3 && m_p3csr_is3_flag_read)
        {
            m_p3csr &= ~P3CSR_IS3_FLAG; // read P3CSR, then port 3: the flag goes
            m_p3csr_is3_flag_read = 0;
        }
        return pins(m_port_data[p], m_port_ddr[p], port_r ? port_r(ctx, p) : 0xff);
    }
    case 0x08: // TCSR: reading it arms the clearing of the flags set
        m_pending_tcsr = 0;
        return m_tcsr;
    case 0x09: // counter high: clears TOF (after a TCSR read)
    case 0x15: // the 6801U4's alternate address
        if (!(m_pending_tcsr & TCSR_TOF))
            m_tcsr &= ~TCSR_TOF;
        return (uint8_t)(m_ctd >> 8);
    case 0x0a:
    case 0x16:
        return (uint8_t)m_ctd;
    case 0x0b:
        return (uint8_t)(m_ocr >> 8);
    case 0x0c:
        return (uint8_t)m_ocr;
    case 0x0d: // input capture: clears ICF (after a TCSR read)
        if (!(m_pending_tcsr & TCSR_ICF))
            m_tcsr &= ~TCSR_ICF;
        return (uint8_t)(m_icr >> 8);
    case 0x0e:
        return (uint8_t)m_icr;
    case 0x0f: // P3CSR
        if (m_p3csr & P3CSR_IS3_FLAG)
            m_p3csr_is3_flag_read = 1;
        return m_p3csr;
    case 0x10:
        return m_rmcr;
    case 0x11:
        return m_trcsr;
    case 0x12:
        return 0; // nothing received
    case 0x18: // TCR2
        return (uint8_t)(m_tcr2 | 0x03);
    case 0x19: // TSR: the flags of TCSR and TSR, the pending ones cleared
        m_pending_tcsr &= ~(TCSR_ICF | TCSR_OCF | TCSR_TOF);
        m_pending_tsr = 0;
        return (uint8_t)(m_tsr | 0x03 | ((m_tcsr & TCSR_ICF) ? TSR_ICF1 : 0) | ((m_tcsr & TCSR_TOF) ? TSR_TOF : 0) |
                         ((m_tcsr & TCSR_OCF) ? TSR_OCF1 : 0));
    case 0x1a:
        return (uint8_t)(m_ocr2 >> 8);
    case 0x1b:
        return (uint8_t)m_ocr2;
    case 0x1c:
        return (uint8_t)(m_ocr3 >> 8);
    case 0x1d:
        return (uint8_t)m_ocr3;
    }
    return 0xff; // the DDRs and the rest read high
}

void M6801_HOT hd63701_cpu::io_w(uint16_t reg, uint8_t data)
{
    reg_written |= 1u << reg;
    switch (reg)
    {
    case 0x00: // port 1..4 DDR
    case 0x01:
    case 0x04:
    case 0x05:
    case 0x02: // port 1..4 data
    case 0x03:
    case 0x06:
    case 0x07:
    {
        const int p = (reg & 3) == 0 || (reg & 3) == 2 ? (reg < 4 ? 1 : 3) : (reg < 4 ? 2 : 4);
        if ((reg & 2) == 0)
            m_port_ddr[p] = data;
        else
            m_port_data[p] = data;
        if (p == 3 && (reg & 2) && m_p3csr_is3_flag_read)
        {
            m_p3csr &= ~P3CSR_IS3_FLAG;
            m_p3csr_is3_flag_read = 0;
        }
        if (port_w)
            port_w(ctx, p, pins(m_port_data[p], m_port_ddr[p], 0xff));
        return;
    }
    case 0x08: // TCSR: the enables and the output level
        m_tcsr = (uint8_t)((m_tcsr & 0xe0) | (data & 0x1f));
        m_pending_tcsr &= m_tcsr;
        check_irq2();
        return;
    case 0x09: // a write to the counter sets it to fff8
    case 0x0a:
    case 0x15:
    case 0x16:
        m_ctd = (m_ctd & 0xffff0000u) | 0xfff8;
        m_tod = m_ctd | 0xffff;
        modified_counters();
        return;
    case 0x0b: // output compare: clears OCF (after a TCSR read)
    case 0x0c:
        if (reg == 0x0b)
            m_ocr = (uint16_t)((m_ocr & 0x00ff) | (data << 8));
        else
            m_ocr = (uint16_t)((m_ocr & 0xff00) | data);
        if (!(m_pending_tcsr & TCSR_OCF))
            m_tcsr &= ~TCSR_OCF;
        modified_counters();
        return;
    case 0x0f: // P3CSR: the flag is the chip's
        m_p3csr = (uint8_t)((m_p3csr & P3CSR_IS3_FLAG) | (data & ~P3CSR_IS3_FLAG));
        check_irq2();
        return;
    case 0x10:
        m_rmcr = data;
        return;
    case 0x11: // TRCSR: the enables (the status bits are the chip's)
        m_trcsr = (uint8_t)((m_trcsr & 0xe0) | (data & 0x1f));
        check_irq2();
        return;
    case 0x18: // TCR2
        m_tcr2 = (uint8_t)(data & 0xfc);
        check_irq2();
        return;
    case 0x1a: // output compare 2 and 3: clear their flags (after a TSR read)
    case 0x1b:
    case 0x1c:
    case 0x1d:
    {
        const int n3 = reg >= 0x1c;
        uint16_t &ocr = n3 ? m_ocr3 : m_ocr2;
        const uint8_t flag = n3 ? TSR_OCF3 : TSR_OCF2;
        if (!(m_pending_tsr & flag))
            m_tsr &= (uint8_t)~flag;
        if (reg & 1)
            ocr = (uint16_t)((ocr & 0xff00) | data);
        else
            ocr = (uint16_t)((ocr & 0x00ff) | (data << 8));
        modified_counters();
        return;
    }
    }
}

// MAME's modified_counters: the next compare point after the counter
void M6801_HOT hd63701_cpu::modified_counters()
{
    const uint32_t hi = m_ctd & 0xffff0000u;
    m_ocd = hi | m_ocr;
    if (m_ocr < (uint16_t)m_ctd)
        m_ocd += 0x10000;
    m_oc2d = hi | m_ocr2;
    if (m_ocr2 < (uint16_t)m_ctd)
        m_oc2d += 0x10000;
    m_oc3d = hi | m_ocr3;
    if (m_ocr3 < (uint16_t)m_ctd)
        m_oc3d += 0x10000;
    set_timer_event();
}

// MAME's check_timer_event: OCF and TOF at their points, then the interrupts
void M6801_HOT hd63701_cpu::check_timer_event()
{
    if (m_ctd >= m_ocd)
    {
        m_ocd += 0x10000;
        m_tcsr |= TCSR_OCF;
        m_pending_tcsr |= TCSR_OCF;
    }
    if (m_ctd >= m_oc2d)
    {
        m_oc2d += 0x10000;
        m_tsr |= TSR_OCF2;
        m_pending_tsr |= TSR_OCF2;
    }
    if (m_ctd >= m_oc3d)
    {
        m_oc3d += 0x10000;
        m_tsr |= TSR_OCF3;
        m_pending_tsr |= TSR_OCF3;
    }
    if (m_ctd >= m_tod)
    {
        m_tod += 0x10000;
        m_tcsr |= TCSR_TOF;
        m_pending_tcsr |= TCSR_TOF;
    }
    check_irq2();
    set_timer_event();
}

void M6801_HOT hd63701_cpu::take_irq2(uint16_t vector)
{
    m_wai_state &= ~M6800_SLP;
    if (!(CC & 0x10))
        enter_interrupt("IRQ2", vector);
}

// MAME's m6801u4 check_irq2: IS3, ICI (with ICF2), OCI (with OCF2 and OCF3,
// enabled in TCR2), TOI, SCI
/* --- pico-namcos1: the loop detector (see hd63701.h) ------------------------- */

void M6801_HOT hd63701_cpu::track_read(uint16_t addr, const uint8_t *p)
{
    if (!p)
    {
        if (!stable || !stable(ctx, addr))
            m_track_bad = 1;
        return;
    }
    const uint32_t a = (uint32_t)(p + (addr & 0xff) - arena);
    const uint32_t pg = a >> 8;
    if (pg >= arena_pages)
        return; /* ROM */
    for (int i = 0; i < m_ntrack; i++)
        if (m_track_page[i] == pg && m_track_off[i] == (uint8_t)a)
            return;
    if (m_ntrack < 16)
    {
        m_track_page[m_ntrack] = (uint16_t)pg;
        m_track_off[m_ntrack++] = (uint8_t)a;
        watch[pg] |= (uint8_t)(0x10 << self);
    }
    else
        m_track_bad = 1;
}

void M6801_HOT hd63701_cpu::track_stop()
{
    if (watch)
        for (int i = 0; i < m_ntrack; i++)
            watch[m_track_page[i]] &= (uint8_t)~(0x10 << self);
    m_ntrack = 0;
    m_track = 0;
}

void M6801_HOT hd63701_cpu::track_start()
{
    track_stop();
    m_track = 1, m_track_bad = 0, m_track_dirty = 0;
}

/* an interrupt the MCU takes at its next instruction */
bool M6801_HOT hd63701_cpu::irq_pending() const
{
    if (m_nmi_pending)
        return true;
    if (CC & 0x10)
        return false;
    return m_irq_state != CLEAR_LINE || (m_tcsr & (TCSR_EICI | TCSR_ICF)) == (TCSR_EICI | TCSR_ICF) ||
           (m_tcsr & (TCSR_EOCI | TCSR_OCF)) == (TCSR_EOCI | TCSR_OCF) ||
           (m_tcsr & (TCSR_ETOI | TCSR_TOF)) == (TCSR_ETOI | TCSR_TOF) ||
           (m_p3csr & (P3CSR_IS3_ENABLE | P3CSR_IS3_FLAG)) == (P3CSR_IS3_ENABLE | P3CSR_IS3_FLAG);
}

/* after a backward jump or branch */
void M6801_HOT hd63701_cpu::spin_check()
{
#if NS1_NO_SPIN
    return;
#endif
    if (irq_pending())
    {
        m_spin.valid = 0;
        return;
    }
    const uint32_t now = m_time_base - (uint32_t)m_icount;
    if (m_spin.valid && (m_spin.pc != m_pc.w.l ||
                         (turn_clean() && m_spin.writes == m_writes &&
                          (m_spin.x != m_x.w.l || m_spin.d != m_d.w.l || m_spin.sp != m_s.w.l || m_spin.cc != m_cc))))
    {
        /* another backward jump of the turn, or this one with other
         * registers and nothing written (the scheduler passes it once a task,
         * the task's address in X: a turn is the round of all tasks): counted */
        if (++m_spin.others < 250)
            return;
        m_spin.valid = 0;
    }
    if (m_spin.valid && turn_clean() && m_spin.writes == m_writes && m_spin.x == m_x.w.l && m_spin.sp == m_s.w.l &&
        m_spin.d == m_d.w.l && m_spin.cc == m_cc)
    {
        const int32_t period = (int32_t)(now - m_spin.time);
        const int32_t to_event = (int32_t)(m_timer_next - m_ctd);
        if (period > 0)
        {
            int32_t turns = (m_icount - 1) / period;
            if (to_event <= 0)
                turns = 0;
            else if (turns > (to_event - 1) / period)
                turns = (to_event - 1) / period;
            if (turns > 0)
            {
                increment_counter(turns * period);
                skipped += (uint32_t)(turns * period);
            }
            if (m_track && !m_track_bad && to_event > period)
            {
                /* set aside up to a turn before the next timer event */
                m_park = 1;
                m_park_writes = m_writes;
                m_park_cycles = (int32_t)(m_timer_next - m_ctd) - period;
                m_npark = m_ntrack;
                for (int i = 0; i < m_ntrack; i++)
                    m_park_page[i] = m_track_page[i], m_park_off[i] = m_track_off[i];
            }
        }
        m_spin.valid = 0;
        track_stop();
        return;
    }
    m_spin.valid = 1;
    m_spin.others = 0;
    m_spin.pc = m_pc.w.l;
    m_spin.x = m_x.w.l;
    m_spin.sp = m_s.w.l;
    m_spin.d = m_d.w.l;
    m_spin.cc = m_cc;
    m_spin.writes = m_writes;
    m_spin.time = now;
    m_spin.run = m_run_id;
    track_start();
}

void M6801_HOT hd63701_cpu::check_irq2()
{
    if ((m_p3csr & (P3CSR_IS3_ENABLE | P3CSR_IS3_FLAG)) == (P3CSR_IS3_ENABLE | P3CSR_IS3_FLAG))
        take_irq2(0xfff8);
    else if ((m_tcsr & (TCSR_EICI | TCSR_ICF)) == (TCSR_EICI | TCSR_ICF) || (m_tcr2 & m_tsr & TSR_ICF2))
        take_irq2(0xfff6);
    else if ((m_tcsr & (TCSR_EOCI | TCSR_OCF)) == (TCSR_EOCI | TCSR_OCF) || (m_tcr2 & m_tsr & (TSR_OCF2 | TSR_OCF3)))
        take_irq2(0xfff4);
    else if ((m_tcsr & (TCSR_ETOI | TCSR_TOF)) == (TCSR_ETOI | TCSR_TOF))
        take_irq2(0xfff2);
    else if ((m_trcsr & (TRCSR_RIE | TRCSR_RDRF)) == (TRCSR_RIE | TRCSR_RDRF) ||
             (m_trcsr & (TRCSR_RIE | TRCSR_ORFE)) == (TRCSR_RIE | TRCSR_ORFE) ||
             (m_trcsr & (TRCSR_TIE | TRCSR_TDRE)) == (TRCSR_TIE | TRCSR_TDRE))
        take_irq2(0xfff0);
}

void M6801_HOT hd63701_cpu::is3_pulse()
{
    m_p3csr |= P3CSR_IS3_FLAG;
    check_irq2();
}

uint32_t M6801_HOT hd63701_cpu::RM16(uint32_t Addr)
{
    uint32_t result = RM(Addr) << 8;
    return result | RM((Addr + 1) & 0xffff);
}

void M6801_HOT hd63701_cpu::WM16(uint32_t Addr, PAIR *p)
{
    WM(Addr, p->b.h);
    WM((Addr + 1) & 0xffff, p->b.l);
}

/* IRQ enter */
void M6801_HOT hd63701_cpu::enter_interrupt(const char *message, uint16_t irq_vector)
{
    (void)message;
    m_park = 0; /* it leaves the loop */
    m_spin.valid = 0;
    int cycles_to_eat = 0;

    if (m_wai_state & M6800_WAI)
    {
        cycles_to_eat = 4;
        m_wai_state &= ~M6800_WAI;
    }
    else
    {
        PUSHWORD(pPC);
        PUSHWORD(pX);
        PUSHBYTE(A);
        PUSHBYTE(B);
        PUSHBYTE(CC);
        cycles_to_eat = 12;
    }
    SEI;
    PCD = RM16(irq_vector);

    increment_counter(cycles_to_eat);
}

/* check the IRQ lines for pending interrupts */
void M6801_HOT hd63701_cpu::check_irq_lines()
{
    if (m_nmi_pending)
    {
        m_wai_state &= ~M6800_SLP;
        m_nmi_pending = false;
        enter_interrupt("NMI", 0xfffc);
    }
    else if (m_irq_state != CLEAR_LINE)
    {
        /* standard IRQ */
        m_wai_state &= ~M6800_SLP;
        if (!(CC & 0x10))
            enter_interrupt("IRQ1", 0xfff8);
    }
    else
        check_irq2();
}

/* include the opcode functions: 6800ops.hxx defines its handlers as members
 * of m6800_cpu_device */
#define m6800_cpu_device M6801_HOT hd63701_cpu
#include "6800ops.hxx"
#undef m6800_cpu_device
#include "hd63701_tables.h"

/* ---------------------------------------------------------------------------
 * Life cycle
 * ------------------------------------------------------------------------ */

void hd63701_cpu::start()
{
    m_ppc.d = 0;
    m_pc.d = 0;
    m_s.d = 0;
    m_x.d = 0;
    m_d.d = 0;
    m_ea.d = 0;
    m_cc = 0;
    m_wai_state = 0;
    m_nmi_state = 0;
    m_nmi_pending = 0;
    m_irq_state = 0;
    m_icount = 0;
    for (int i = 0; i < (int)sizeof(m_iram); i++)
        m_iram[i] = 0;
}

void hd63701_cpu::reset()
{
    m_cc = 0xc0;
    SEI; /* IRQ disabled */
    PCD = RM16(0xfffe);

    m_wai_state = 0;
    m_nmi_state = 0;
    m_nmi_pending = 0;
    for (int p = 0; p < 8; p++)
        m_port_ddr[p] = m_port_data[p] = 0;
    // MAME's device_reset of the 6801
    m_tcsr = 0;
    m_pending_tcsr = 0;
    m_ctd = 0;
    m_ocr = 0xffff;
    m_icr = 0;
    m_ocd = 0xffff;
    m_tod = 0xffff;
    m_ocr2 = m_ocr3 = 0xffff;
    m_oc2d = m_oc3d = 0xffff;
    m_tcr2 = m_tsr = m_pending_tsr = 0;
    set_timer_event();
    m_p3csr = 0;
    m_p3csr_is3_flag_read = 0;
    m_trcsr = TRCSR_TDRE; // MAME's reset: the transmit register empty
    m_rmcr = 0;
}

void M6801_HOT hd63701_cpu::set_input(int irqline, int state)
{
    switch (irqline)
    {
    case INPUT_LINE_NMI:
        if (!m_nmi_state && state != CLEAR_LINE)
            m_nmi_pending = true;
        m_nmi_state = state;
        break;

    default:
        m_irq_state = state;
        break;
    }
}

void M6801_HOT hd63701_cpu::execute_one()
{
    pPPC = pPC;
    uint8_t ireg = M_RDOP(PCD);
    PC++;
#include "hd63701_switch.h"
    increment_counter(cycles_tab[ireg]);
#if NS1_MCU_SPIN
    if (m_pc.w.l < m_ppc.w.l)
        spin_check(); /* a jump or branch backward */
#endif
#if NS1_Z80_COUNT
    insns++;
#endif
    /* A jump or branch to itself waits for an interrupt: the whole turns that
     * still fit in the slice, and end before the next timer event, pass at
     * once, so the slice ends at the cycle it would have. */
#if !NS1_NO_SPIN
    if (m_pc.w.l == m_ppc.w.l)
    {
        const int period = cycles_tab[ireg];
        int turns = (m_icount - 1) / period;
        const int32_t to_event = (int32_t)(m_timer_next - m_ctd);
        if (to_event <= 0)
            turns = 0;
        else if (turns > (to_event - 1) / period)
            turns = (to_event - 1) / period;
        if (turns > 0)
        {
            increment_counter(turns * period);
            skipped += (uint32_t)(turns * period);
        }
    }
#endif
    if ((int32_t)(m_ctd - m_timer_next) >= 0)
    {
#if NS1_Z80_COUNT
        timer_events++;
#endif
        check_timer_event();
    }
}

void M6801_HOT hd63701_cpu::run(int cycles)
{
    m_icount += cycles;
    m_time_base += (uint32_t)cycles;
    m_run_id++;
    m_park = 0;
    check_irq_lines();
    while (m_icount > 0)
    {
        if (m_wai_state & (M6800_WAI | M6800_SLP))
        {
            eat_cycles();
            if ((int32_t)(m_ctd - m_timer_next) >= 0)
                check_timer_event();
        }
        else
            execute_one();
    }
}

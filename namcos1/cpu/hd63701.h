// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Hitachi HD63701V0, the MCU of Namco System 1, after MAME's
 * src/devices/cpu/m6800 (m6800.cpp, m6801.cpp, 6800ops.hxx; license
 * BSD-3-Clause, copyright-holders Aaron Giles), outside MAME's device
 * framework. From pico-bublbobl's MC6801U4 core (itself from pico-ddragon's
 * HD63701 core).
 *
 * The instructions are MAME's 6800ops.hxx, unchanged, with the HD63701's
 * opcode and cycle tables (hd63701_tables.h: MAME's hd63701_insn and
 * cycles_63701). The chip in single-chip mode as MAME's hd63701v0 maps it
 * (hd6801_mem): the 6801's internal registers at 0000-0014 (the data
 * direction and data registers of ports 1-4, the timer, port 3's control and
 * status register), 128 bytes of RAM at 0080-00ff and the 4 KB ROM at
 * f000-ffff; 0015-007f are outside the chip. The timer is MAME's: the
 * free-running counter, the output compare and the overflow, with their
 * interrupts after IRQ1. The serial interface has its registers only:
 * nothing is sent or received.
 *
 * An instruction that jumps to itself spins until the end of the slice or
 * the next timer event: its whole turns before then pass at once.
 */
#ifndef NS1_HD63701_H
#define NS1_HD63701_H

#include <stdint.h>

/* the opcode handlers: called from the switch in execute_one, one copy each
 * (inlined into the switch they would also stay as the table's) */
#define M6801_OP __attribute__((noinline))

#ifndef NS1_MCU_SPIN
#define NS1_MCU_SPIN 0
#endif

#ifndef CLEAR_LINE
#define CLEAR_LINE 0
#define ASSERT_LINE 1
#endif
#ifndef INPUT_LINE_NMI
#define INPUT_LINE_NMI 32
#endif

class hd63701_cpu
{
public:
    // MAME's PAIR, little-endian host
    union PAIR
    {
        struct
        {
            uint8_t l, h, h2, h3;
        } b;
        struct
        {
            uint16_t l, h;
        } w;
        uint32_t d;
    };

    // Memory outside the chip: 256-byte pages read and written straight, or
    // through the callbacks. The chip's own RAM, registers and ROM come first.
    const uint8_t *rd[256];
    uint8_t *wr[256];
    uint8_t (*read)(void *ctx, uint16_t addr);
    void (*write)(void *ctx, uint16_t addr, uint8_t data);
    // a write to port n (1..4): the pins (inputs high)
    void (*port_w)(void *ctx, int port, uint8_t data);
    // a read of port n (1..4): the pins that are inputs (NULL: high)
    uint8_t (*port_r)(void *ctx, int port);
    void *ctx;
    const uint8_t *rom; // the 4 KB internal ROM (f000-ffff)
    /* pico-namcos1: the memory the CPUs share and its watched pages, as
     * m6809_mem's (a write there calls wake() before it is made) */
    const uint8_t *arena = nullptr;
    uint32_t arena_pages = 0;
    uint8_t *watch = nullptr;
    void (*wake)(void *ctx, uint32_t page, uint32_t offset) = nullptr;
    /* a read through the callback whose value cannot change within a frame
     * (the inputs, the DIP switches) */
    int (*stable)(void *ctx, uint16_t addr) = nullptr;
    int self = 3; /* its bit in watch */

    /* pico-namcos1: the loop detector (built with NS1_MCU_SPIN=1), as the
     * 6809's (m6809.h) with the MCU's own: a turn may pass other backward
     * jumps (its task scheduler jumps to each task and back); the state is
     * kept at the first and compared when the CPU is back there, the others
     * only counted. A turn that changed nothing (no write that changed
     * memory, a register or an event) and leaves the registers as they were
     * is a wait: its whole turns pass at once up to the end of the slice and
     * the next timer event, and the board may set the MCU aside (m_park) up
     * to that event. Off by default: in the six games the timer interrupt
     * (every 256 cycles) always comes before a turn of the task loop ends, so
     * it finds nothing to skip and only costs a check at every backward
     * jump. The spin_break() calls and change counts stay: they are cheap. */
    uint32_t m_writes = 0;
    void spin_break() { m_writes++; }
    uint32_t m_time_base = 0, m_run_id = 0;
    uint8_t m_park = 0, m_npark = 0;
    uint16_t m_park_page[16];
    uint8_t m_park_off[16];
    int32_t m_park_cycles = 0; /* to the next timer event */
    uint32_t m_park_writes = 0;
    uint8_t m_track = 0, m_track_bad = 0, m_track_dirty = 0, m_ntrack = 0;
    uint16_t m_track_page[16];
    uint8_t m_track_off[16];
    void track_written(uint32_t pg, uint32_t off)
    {
        for (int i = 0; i < m_ntrack; i++)
            if (m_track_page[i] == pg && m_track_off[i] == (uint8_t)off)
                m_track_dirty = 1;
    }

    int m_icount = 0;

    void start();
    void reset();
    void set_input(int irqline, int state);
    void run(int cycles);
    // port 3's strobe input: sets the IS3 flag (an interrupt when enabled)
    void is3_pulse();
    uint16_t pc() const { return m_pc.w.l; }
    // the host harness: the internal registers the program wrote and read
    // (a bit per register, 0000-001f)
    uint32_t reg_written = 0, reg_read = 0;
    uint32_t insns = 0, skipped = 0, timer_events = 0; // host harness (NS1_Z80_COUNT)

private:
    struct
    {
        uint16_t pc, x, sp, d;
        uint8_t cc, valid, others;
        uint32_t writes, time, run;
    } m_spin = {};
    void track_read(uint16_t addr, const uint8_t *p);
    void track_start();
    void track_stop();
    bool turn_clean() const
    {
        return m_spin.run == m_run_id || (m_track && !m_track_bad && !m_track_dirty && watch);
    }
    bool irq_pending() const;
    void spin_check();
    typedef void (hd63701_cpu::*op_func)();

    enum
    {
        M6800_WAI = 8,   // set when WAI is waiting for an interrupt
        M6800_SLP = 0x10 // HD63701 only
    };

    PAIR m_ppc; // Previous program counter
    PAIR m_pc;  // Program counter
    PAIR m_s;   // Stack pointer
    PAIR m_x;   // Index register
    PAIR m_d;   // Accumulators
    PAIR m_ea;  // effective address (temporary variable)
    uint8_t m_cc;          // Condition codes
    uint8_t m_wai_state;   // WAI opcode state (or sleep opcode state)
    uint8_t m_nmi_state;   // NMI line state
    uint8_t m_nmi_pending; // NMI pending
    uint8_t m_irq_state;   // IRQ1 line state

    uint8_t m_iram[0x100]; // 0000-00ff: the RAM at 0040-00ff, the rest unused
    uint8_t m_port_ddr[8], m_port_data[8];

    // the timer: the counter as 32 bits (its low half is the register), the
    // next compare and overflow points, the next event of the two
    uint32_t m_ctd, m_ocd, m_tod, m_timer_next;
    uint16_t m_ocr, m_icr;
    uint8_t m_tcsr, m_pending_tcsr;
    uint8_t m_p3csr, m_p3csr_is3_flag_read;
    // the 6801U4's second and third output compares, TCR2 and TSR
    uint32_t m_oc2d, m_oc3d;
    uint16_t m_ocr2, m_ocr3;
    uint8_t m_tcr2, m_tsr, m_pending_tsr;
    // the serial interface's control register (no transfers)
    uint8_t m_trcsr, m_rmcr;
    void set_timer_event()
    {
        uint32_t n = m_ocd < m_tod ? m_ocd : m_tod;
        if (m_oc2d < n)
            n = m_oc2d;
        if (m_oc3d < n)
            n = m_oc3d;
        m_timer_next = n;
    }
    void modified_counters();
    void check_timer_event();
    void check_irq2();
    void take_irq2(uint16_t vector);

    static const uint8_t flags8i[256];
    static const uint8_t flags8d[256];
    static const uint8_t cycles_tab[256];
    static const op_func insn_tab[256];

    /* a read: inline only from a page in rd[] (the internal ROM is in it,
     * set by the board); the rest out of line */
    uint8_t RM_slow(uint32_t addr);
    inline __attribute__((always_inline)) uint8_t RM(uint32_t addr)
    {
        const uint8_t *p = rd[(addr >> 8) & 0xff];
#if NS1_MCU_SPIN
        if (p && !m_track)
#else
        if (__builtin_expect(p != nullptr, 1))
#endif
            return p[addr & 0xff];
        return RM_slow(addr);
    }
    void WM(uint32_t addr, uint8_t value);
    uint8_t io_r(uint16_t reg);
    void io_w(uint16_t reg, uint8_t data);
    uint32_t RM16(uint32_t Addr);
    void WM16(uint32_t Addr, PAIR *p);
    void enter_interrupt(const char *message, uint16_t irq_vector);
    void check_irq_lines();
    void increment_counter(int amount)
    {
        m_icount -= amount;
        m_ctd += (uint32_t)amount;
    }
    // WAI: the cycles pass up to the end of the slice or the next timer event
    void eat_cycles()
    {
        if (m_icount > 0)
        {
            int n = m_icount;
            if ((int32_t)(m_timer_next - m_ctd) < n)
                n = (int32_t)(m_timer_next - m_ctd) > 0 ? (int)(m_timer_next - m_ctd) : 1;
            increment_counter(n);
        }
    }
    void take_trap() { enter_interrupt("TRAP", 0xffee); }
    void logerror(...) {}
    void execute_one();

    M6801_OP void aba();
    M6801_OP void abx();
    M6801_OP void adca_di();
    M6801_OP void adca_ex();
    M6801_OP void adca_im();
    M6801_OP void adca_ix();
    M6801_OP void adcb_di();
    M6801_OP void adcb_ex();
    M6801_OP void adcb_im();
    M6801_OP void adcb_ix();
    void adcx_im();
    M6801_OP void adda_di();
    M6801_OP void adda_ex();
    M6801_OP void adda_im();
    M6801_OP void adda_ix();
    M6801_OP void addb_di();
    M6801_OP void addb_ex();
    M6801_OP void addb_im();
    M6801_OP void addb_ix();
    M6801_OP void addd_di();
    M6801_OP void addd_ex();
    M6801_OP void addd_im();
    M6801_OP void addd_ix();
    void addx_ex();
    M6801_OP void aim_di();
    M6801_OP void aim_ix();
    M6801_OP void anda_di();
    M6801_OP void anda_ex();
    M6801_OP void anda_im();
    M6801_OP void anda_ix();
    M6801_OP void andb_di();
    M6801_OP void andb_ex();
    M6801_OP void andb_im();
    M6801_OP void andb_ix();
    M6801_OP void asl_ex();
    M6801_OP void asl_ix();
    M6801_OP void asla();
    M6801_OP void aslb();
    M6801_OP void asld();
    M6801_OP void asr_ex();
    M6801_OP void asr_ix();
    M6801_OP void asra();
    M6801_OP void asrb();
    M6801_OP void bcc();
    M6801_OP void bcs();
    M6801_OP void beq();
    M6801_OP void bge();
    M6801_OP void bgt();
    M6801_OP void bhi();
    M6801_OP void bita_di();
    M6801_OP void bita_ex();
    M6801_OP void bita_im();
    M6801_OP void bita_ix();
    M6801_OP void bitb_di();
    M6801_OP void bitb_ex();
    M6801_OP void bitb_im();
    M6801_OP void bitb_ix();
    M6801_OP void ble();
    M6801_OP void bls();
    M6801_OP void blt();
    M6801_OP void bmi();
    M6801_OP void bne();
    M6801_OP void bpl();
    M6801_OP void bra();
    M6801_OP void brn();
    M6801_OP void bsr();
    void btst_ix();
    M6801_OP void bvc();
    M6801_OP void bvs();
    M6801_OP void cba();
    M6801_OP void clc();
    M6801_OP void cli();
    M6801_OP void clr_ex();
    M6801_OP void clr_ix();
    M6801_OP void clra();
    M6801_OP void clrb();
    M6801_OP void clv();
    M6801_OP void cmpa_di();
    M6801_OP void cmpa_ex();
    M6801_OP void cmpa_im();
    M6801_OP void cmpa_ix();
    M6801_OP void cmpb_di();
    M6801_OP void cmpb_ex();
    M6801_OP void cmpb_im();
    M6801_OP void cmpb_ix();
    void cmpx_di();
    void cmpx_ex();
    void cmpx_im();
    void cmpx_ix();
    M6801_OP void com_ex();
    M6801_OP void com_ix();
    M6801_OP void coma();
    M6801_OP void comb();
    M6801_OP void cpx_di();
    M6801_OP void cpx_ex();
    M6801_OP void cpx_im();
    M6801_OP void cpx_ix();
    M6801_OP void daa();
    M6801_OP void dec_ex();
    M6801_OP void dec_ix();
    M6801_OP void deca();
    M6801_OP void decb();
    M6801_OP void des();
    M6801_OP void dex();
    M6801_OP void eim_di();
    M6801_OP void eim_ix();
    M6801_OP void eora_di();
    M6801_OP void eora_ex();
    M6801_OP void eora_im();
    M6801_OP void eora_ix();
    M6801_OP void eorb_di();
    M6801_OP void eorb_ex();
    M6801_OP void eorb_im();
    M6801_OP void eorb_ix();
    void illegl1();
    void illegl2();
    void illegl3();
    M6801_OP void inc_ex();
    M6801_OP void inc_ix();
    M6801_OP void inca();
    M6801_OP void incb();
    M6801_OP void ins();
    M6801_OP void inx();
    M6801_OP void jmp_ex();
    M6801_OP void jmp_ix();
    M6801_OP void jsr_di();
    M6801_OP void jsr_ex();
    M6801_OP void jsr_ix();
    M6801_OP void lda_di();
    M6801_OP void lda_ex();
    M6801_OP void lda_im();
    M6801_OP void lda_ix();
    M6801_OP void ldb_di();
    M6801_OP void ldb_ex();
    M6801_OP void ldb_im();
    M6801_OP void ldb_ix();
    M6801_OP void ldd_di();
    M6801_OP void ldd_ex();
    M6801_OP void ldd_im();
    M6801_OP void ldd_ix();
    M6801_OP void lds_di();
    M6801_OP void lds_ex();
    M6801_OP void lds_im();
    M6801_OP void lds_ix();
    M6801_OP void ldx_di();
    M6801_OP void ldx_ex();
    M6801_OP void ldx_im();
    M6801_OP void ldx_ix();
    M6801_OP void lsr_ex();
    M6801_OP void lsr_ix();
    M6801_OP void lsra();
    M6801_OP void lsrb();
    M6801_OP void lsrd();
    M6801_OP void mul();
    M6801_OP void neg_ex();
    M6801_OP void neg_ix();
    M6801_OP void nega();
    M6801_OP void negb();
    M6801_OP void nop();
    M6801_OP void oim_di();
    M6801_OP void oim_ix();
    M6801_OP void ora_di();
    M6801_OP void ora_ex();
    M6801_OP void ora_im();
    M6801_OP void ora_ix();
    M6801_OP void orb_di();
    M6801_OP void orb_ex();
    M6801_OP void orb_im();
    M6801_OP void orb_ix();
    M6801_OP void psha();
    M6801_OP void pshb();
    M6801_OP void pshx();
    M6801_OP void pula();
    M6801_OP void pulb();
    M6801_OP void pulx();
    M6801_OP void rol_ex();
    M6801_OP void rol_ix();
    M6801_OP void rola();
    M6801_OP void rolb();
    M6801_OP void ror_ex();
    M6801_OP void ror_ix();
    M6801_OP void rora();
    M6801_OP void rorb();
    M6801_OP void rti();
    M6801_OP void rts();
    M6801_OP void sba();
    M6801_OP void sbca_di();
    M6801_OP void sbca_ex();
    M6801_OP void sbca_im();
    M6801_OP void sbca_ix();
    M6801_OP void sbcb_di();
    M6801_OP void sbcb_ex();
    M6801_OP void sbcb_im();
    M6801_OP void sbcb_ix();
    M6801_OP void sec();
    M6801_OP void sei();
    M6801_OP void sev();
    M6801_OP void slp();
    M6801_OP void sta_di();
    M6801_OP void sta_ex();
    void sta_im();
    M6801_OP void sta_ix();
    M6801_OP void stb_di();
    M6801_OP void stb_ex();
    void stb_im();
    M6801_OP void stb_ix();
    M6801_OP void std_di();
    M6801_OP void std_ex();
    void std_im();
    M6801_OP void std_ix();
    M6801_OP void sts_di();
    M6801_OP void sts_ex();
    void sts_im();
    M6801_OP void sts_ix();
    M6801_OP void stx_di();
    M6801_OP void stx_ex();
    void stx_im();
    M6801_OP void stx_ix();
    void stx_nsc();
    M6801_OP void suba_di();
    M6801_OP void suba_ex();
    M6801_OP void suba_im();
    M6801_OP void suba_ix();
    M6801_OP void subb_di();
    M6801_OP void subb_ex();
    M6801_OP void subb_im();
    M6801_OP void subb_ix();
    M6801_OP void subd_di();
    M6801_OP void subd_ex();
    M6801_OP void subd_im();
    M6801_OP void subd_ix();
    M6801_OP void swi();
    M6801_OP void tab();
    M6801_OP void tap();
    M6801_OP void tba();
    M6801_OP void tim_di();
    M6801_OP void tim_ix();
    M6801_OP void tpa();
    M6801_OP void trap();
    M6801_OP void tst_ex();
    M6801_OP void tst_ix();
    M6801_OP void tsta();
    M6801_OP void tstb();
    M6801_OP void tsx();
    M6801_OP void txs();
    M6801_OP void undoc1();
    M6801_OP void undoc2();
    M6801_OP void wai();
    M6801_OP void xgdx();
};

#endif

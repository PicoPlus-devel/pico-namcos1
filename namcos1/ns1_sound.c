/*
 * The sound of a frame, from its events (ns1.cpp): the YM2151, the CUS30 and
 * the MCU's two DACs, after MAME's namcos1.cpp machine config (each routed at
 * 0.50 to both sides), devices/sound/namco.cpp (license BSD-3-Clause,
 * copyright-holders Nicola Salmoria, Aaron Giles: namco_cus30_device) and
 * namcos1.cpp's dac_gain_w. On the board this runs on core 1, a frame after
 * the CPUs made the events.
 *
 * The CUS30: eight voices playing 32-sample waveforms of 4 bits from its own
 * RAM (two samples a byte, the high nibble first), at MAME's internal rate of
 * 192 kHz (its 12 kHz clock doubled four times, 19 fractional bits of
 * position), here stepped once per output sample by the same distance; a
 * voice can be noise instead (bit 7 of the voice before it), MAME's LFSR
 * stepped every ninth internal sample. MAME's output is the sum of
 * (sample - 8) x volume / 1024 a side.
 */
#include <string.h>
#include "ns1.h"
#include "ns1_internal.h"
#include "ns1_port.h"
#include "ym2151.h"

#define YM_CLOCK 3579545
#define CUS30_RATE 192000
#define CUS30_FRAC 19

/* the mix, Q8: MAME's 0.50 a chip, and a master volume */
#define CHIP_GAIN_Q8 128
#define MASTER_Q8 256

int ns1_snd_mask = 7; /* the host harness: bit 0 the YM2151, 1 the CUS30, 2 the DACs */

typedef struct
{
    uint8_t vol[2];
    uint8_t wave; /* the waveform: 0-15 */
    uint8_t noise;
    uint32_t freq;  /* 20 bits */
    uint64_t pos;   /* the waveform position, CUS30_FRAC + 16 fractional bits */
    uint64_t step;  /* a sample's advance */
    uint32_t noise_seed, noise_acc;
    uint8_t noise_state;
    int noise_hold;
    uint32_t noise_counter;
} voice_t;

static struct
{
    ym2151_t ym;
    int rate;
    uint32_t ratio_q16; /* internal samples a sample, Q16 */
    uint8_t regs[0x140];
    voice_t v[8];
    int dac[2];   /* -128..127 */
    int gain4[2]; /* (gain + 1): 1..4 quarters */
    int16_t *out;
    int pos, n;
} snd;

static void voice_regs(int ch)
{
    voice_t *v = &snd.v[ch];
    const uint8_t *r = snd.regs + 0x100 + ch * 8;
    v->vol[0] = r[0] & 15;
    v->wave = (r[1] >> 4) & 15;
    v->freq = (uint32_t)(r[1] & 15) << 16 | (uint32_t)r[2] << 8 | r[3];
    v->vol[1] = r[4] & 15;
    v->step = (uint64_t)v->freq * snd.ratio_q16;
    /* noise for this voice: bit 7 of the one before's right volume */
    v->noise = (snd.regs[0x100 + ((ch + 7) & 7) * 8 + 4] >> 7) & 1;
}

void ns1_sound_reset(void)
{
    ym2151_reset(&snd.ym);
    memset(snd.regs, 0, sizeof(snd.regs));
    memset(snd.v, 0, sizeof(snd.v));
    for (int ch = 0; ch < 8; ch++)
    {
        snd.v[ch].noise_seed = 1;
        voice_regs(ch);
    }
    snd.dac[0] = snd.dac[1] = 0;
    snd.gain4[0] = snd.gain4[1] = 1;
}

void ns1_sound_init(int rate)
{
    snd.rate = rate;
    snd.ratio_q16 = (uint32_t)(((uint64_t)CUS30_RATE << 16) / (uint32_t)rate);
    ym2151_init(&snd.ym, YM_CLOCK, (uint32_t)rate);
    ns1_sound_reset();
}

static inline int16_t NS1_HOT(clamp16)(int32_t v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

/* the CUS30's waveform sample at position p of waveform w: -8..7 */
static inline int NS1_HOT(wave_at)(int w, uint32_t p)
{
    const uint32_t i = (uint32_t)w * 32 + (p & 31);
    const uint8_t b = snd.regs[(i >> 1) & 0xff];
    return ((i & 1) ? b & 15 : b >> 4) - 8;
}

#define MAX_CHUNK 64

static void NS1_HOT(render_upto)(int upto)
{
    if (upto > snd.n)
        upto = snd.n;
    while (snd.pos < upto)
    {
        int n = upto - snd.pos;
        if (n > MAX_CHUNK)
            n = MAX_CHUNK;
        int32_t yl[MAX_CHUNK], yr[MAX_CHUNK], cl[MAX_CHUNK], cr[MAX_CHUNK];
        for (int i = 0; i < n; i++)
            yl[i] = yr[i] = cl[i] = cr[i] = 0;
        ym2151_render(&snd.ym, yl, yr, n);
        /* the CUS30, in MAME's units x 32 (its 1/1024 at full scale) */
        for (int ch = 0; ch < 8; ch++)
        {
            voice_t *v = &snd.v[ch];
            const int lv = v->vol[0], rv = v->vol[1];
            if (v->noise)
            {
                if (!lv && !rv)
                    continue;
                const int ln = 7 * (lv >> 1) * 32, rn = 7 * (rv >> 1) * 32;
                const uint32_t delta = (v->freq & 0xff) << 4;
                for (int i = 0; i < n; i++)
                {
                    cl[i] += v->noise_state ? ln : -ln;
                    cr[i] += v->noise_state ? rn : -rn;
                    /* the internal samples of this output sample */
                    v->noise_acc += snd.ratio_q16;
                    while (v->noise_acc >= 0x10000)
                    {
                        v->noise_acc -= 0x10000;
                        if (v->noise_hold)
                        {
                            v->noise_hold--;
                            continue;
                        }
                        v->noise_hold = 1 << (CUS30_FRAC - 16);
                        v->noise_counter += delta;
                        int cnt = (int)(v->noise_counter >> 12);
                        v->noise_counter &= (1u << 12) - 1;
                        for (; cnt > 0; cnt--)
                        {
                            if ((v->noise_seed + 1) & 2)
                                v->noise_state ^= 1;
                            if (v->noise_seed & 1)
                                v->noise_seed ^= 0x28000;
                            v->noise_seed >>= 1;
                        }
                    }
                }
            }
            else
            {
                if (!lv && !rv)
                {
                    v->pos += v->step * (uint64_t)n;
                    continue;
                }
                for (int i = 0; i < n; i++)
                {
                    const int s = wave_at(v->wave, (uint32_t)(v->pos >> (CUS30_FRAC + 16)));
                    cl[i] += s * lv * 32;
                    cr[i] += s * rv * 32;
                    v->pos += v->step;
                }
            }
        }
        /* the DACs: their value held, (v - 128) / 128 x their gain */
        const int32_t dac = (ns1_snd_mask & 4)
                                ? (snd.dac[0] * snd.gain4[0] + snd.dac[1] * snd.gain4[1]) * 64 /* x 256 / 4 */
                                : 0;
        const int gy = (ns1_snd_mask & 1) ? CHIP_GAIN_Q8 : 0, gc = (ns1_snd_mask & 2) ? CHIP_GAIN_Q8 : 0;
        int16_t *out = snd.out + 2 * snd.pos;
        for (int i = 0; i < n; i++)
        {
            const int32_t l = (yl[i] * gy + cl[i] * gc + dac * CHIP_GAIN_Q8) >> 8;
            const int32_t r = (yr[i] * gy + cr[i] * gc + dac * CHIP_GAIN_Q8) >> 8;
            out[2 * i] = clamp16((l * MASTER_Q8) >> 8);
            out[2 * i + 1] = clamp16((r * MASTER_Q8) >> 8);
        }
        snd.pos += n;
    }
}

void NS1_HOT(ns1_sound_frame)(const ns1_event_t *events, int nevents, int16_t *audio, int n)
{
    NS1_PROF_START(t_snd);
    snd.out = audio;
    snd.pos = 0;
    snd.n = n;
    for (int k = 0; k < nevents; k++)
    {
        const ns1_event_t e = events[k];
        const uint32_t what = NS1_EV_WHAT(e);
        const uint8_t value = NS1_EV_VALUE(e);
        render_upto((int)((NS1_EV_CYCLE(e) * (uint32_t)n) / NS1_FRAME_CYCLES));
        if (what < NS1_EV_CUS30_END)
        {
            snd.regs[what] = value;
            if (what >= 0x100)
            {
                const int ch = (int)(what - 0x100) >> 3;
                voice_regs(ch);
                if ((what & 7) == 4)
                    voice_regs((ch + 1) & 7); /* the next voice's noise switch */
            }
            continue;
        }
        switch (what)
        {
        case NS1_EV_YM_ADDR:
            ym2151_write(&snd.ym, 0, value);
            break;
        case NS1_EV_YM_DATA:
            ym2151_write(&snd.ym, 1, value);
            break;
        case NS1_EV_DAC0:
        case NS1_EV_DAC1:
            snd.dac[what - NS1_EV_DAC0] = (int)value - 128;
            break;
        case NS1_EV_DAC_GAIN:
            /* dac_gain_w: DAC0 from bits 0 and 2, DAC1 from bits 3 and 4 */
            snd.gain4[0] = ((value >> 2 & 1) << 1 | (value & 1)) + 1;
            snd.gain4[1] = ((value >> 4 & 1) << 1 | (value >> 3 & 1)) + 1;
            break;
        default:
            break;
        }
    }
    render_upto(n);
    NS1_PROF_ADD(5, t_snd);
}

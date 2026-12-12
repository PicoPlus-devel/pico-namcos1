/*
 * The controllers onto the cabinet; see ns1_input.h. From pico-toaplan's
 * tp_input.c (after pico-robocop2's, pico-salamander's and pico-1943's).
 */
#include "ns1_input.h"

#include "ns1.h"

/* A coin switch is a pulse: held this many frames. */
#define COIN_FRAMES 6

void ns1_pads_reset(ns1_pads_t *s)
{
    s->prev = s->prev2 = ~0u;
    s->select_used = s->select2_used = 1;
    s->coin = s->coin2 = 0;
    s->wait_release = 1;
}

uint32_t ns1_pads_roles(uint32_t pad, int snes_layout)
{
    if (snes_layout)
        return pad;
    uint32_t r = pad & ~(uint32_t)(NS1_PAD_A | NS1_PAD_B | NS1_PAD_Y);
    if (pad & NS1_PAD_B)
        r |= NS1_PAD_Y;
    if (pad & NS1_PAD_A)
        r |= NS1_PAD_B;
    if (pad & NS1_PAD_Y)
        r |= NS1_PAD_A;
    return r;
}

/* One player's buttons by role (ns1_pads_roles()) to the cabinet's: button 1
 * on Y and A, button 2 on B and X, button 3 on the shoulder buttons. */
static uint32_t player(uint32_t pad, int rapid, int rapid_phase)
{
    uint32_t in = 0;
    if (pad & NS1_PAD_RIGHT)
        in |= NS1_IN_RIGHT;
    if (pad & NS1_PAD_LEFT)
        in |= NS1_IN_LEFT;
    if (pad & NS1_PAD_DOWN)
        in |= NS1_IN_DOWN;
    if (pad & NS1_PAD_UP)
        in |= NS1_IN_UP;
    if (((pad & NS1_PAD_Y) && (!rapid || rapid_phase)) || (pad & NS1_PAD_A))
        in |= NS1_IN_B1;
    if (pad & (NS1_PAD_B | NS1_PAD_X))
        in |= NS1_IN_B2;
    if (pad & (NS1_PAD_L | NS1_PAD_R))
        in |= NS1_IN_B3;
    return in;
}

uint32_t ns1_pads_map(ns1_pads_t *s, uint32_t p1, uint32_t p2, uint32_t g1, uint32_t g2, int rapid, int *settings,
                      int *fps)
{
    const uint32_t combo = NS1_PAD_SELECT | NS1_PAD_START;
    const uint32_t pushed = p1 & ~s->prev;
    s->frame++;
    *settings = (p1 & combo) == combo && (s->prev & combo) != combo;
    *fps = (p1 & NS1_PAD_START) && (pushed & NS1_PAD_A);

    if (p1 & NS1_PAD_SELECT)
    {
        if (p1 & ~(uint32_t)NS1_PAD_SELECT)
            s->select_used = 1;
    }
    else if (s->prev & NS1_PAD_SELECT)
    {
        if (!s->select_used)
            s->coin = COIN_FRAMES;
        s->select_used = 0;
    }
    if (pushed & NS1_PAD_COIN)
        s->coin = COIN_FRAMES;
    /* the second controller's SELECT: a coin in the second slot */
    if (p2 & NS1_PAD_SELECT)
    {
        if (p2 & ~(uint32_t)NS1_PAD_SELECT)
            s->select2_used = 1;
    }
    else if (s->prev2 & NS1_PAD_SELECT)
    {
        if (!s->select2_used)
            s->coin2 = COIN_FRAMES;
        s->select2_used = 0;
    }
    s->prev = p1;
    s->prev2 = p2;

    if (s->wait_release)
    {
        s->wait_release = (p1 | p2) != 0;
        s->coin = s->coin2 = 0;
        return 0;
    }

    uint32_t in = 0;
    if (s->coin > 0)
    {
        s->coin--;
        in |= NS1_IN_COIN1;
    }
    if (s->coin2 > 0)
    {
        s->coin2--;
        in |= NS1_IN_COIN2;
    }
    if (p1 & NS1_PAD_SELECT)
        return in; /* a modifier combination, not game input */
    if (p2 & NS1_PAD_SELECT)
        p2 = g2 = 0; /* the same on the second controller */

    const int rapid_phase = (s->frame & 4) != 0;
    if ((p1 & NS1_PAD_START) && !(p1 & NS1_PAD_A))
        in |= NS1_IN_START1;
    if ((p2 & NS1_PAD_START) || (p1 & NS1_PAD_START2))
        in |= NS1_IN_START2;
    /* while START is held, A toggles the frame rate: the face buttons, which
     * may play A on another role, do not play */
    if (p1 & NS1_PAD_START)
        g1 &= ~(uint32_t)(NS1_PAD_A | NS1_PAD_B | NS1_PAD_X | NS1_PAD_Y);
    in |= player(g1, rapid, rapid_phase);
    in |= NS1_IN_P2(player(g2, rapid, rapid_phase));
    return in;
}

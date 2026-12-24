/* h1 - the shared effects: TONE (one knob, low-pass below the middle and high-pass above),
 * ECHO (tempo-synced ping-pong, run at half rate so 1.5 s fits in 64 KB) and SPACE (a small
 * comb/all-pass reverb). The four knobs of the FX page are all there is.
 * OM-1 0.07: every instrument has its own TONE and its own amounts of ECHO and SPACE, whichever is in hand. There is
 * one echo and one room for all of them, so ECHO has one TIME (synth.c, fx_mix). */
#include "internal.h"
#include "dsp.h"

#define ECHO_N 32768u
static int16_t echo_buf[ECHO_N] H1_POOL;
static uint32_t echo_w;
static f32 echo_t = 4000.0f, echo_lp, echo_ol, echo_or;
static f32 fb_s, room_s, ewet_s;

#define NCOMB 4
#define NAP 2
static const uint16_t COMB_LEN[NCOMB] = {1116, 1188, 1277, 1356};
static const uint16_t AP_LEN[NAP] = {556, 441};
#define STEREO_SPREAD 23
#define REV_TOTAL ((1116 + 1188 + 1277 + 1356) * 2 + NCOMB * STEREO_SPREAD + (556 + 441) * 2 + NAP * STEREO_SPREAD)
static f32 rev_buf[REV_TOTAL] H1_POOL;
static f32 *comb_b[2][NCOMB], *ap_b[2][NAP];
static uint16_t comb_n[2][NCOMB], ap_n[2][NAP], comb_i[2][NCOMB], ap_i[2][NAP];
static f32 comb_f[2][NCOMB];

/* What an instrument sends (OM-1 0.07): its own TONE, then its own amounts into the one ECHO and the one SPACE there are */
static struct { f32 tone[2][2], send, wet; } bus[NINST];
static f32 e_in[CTRL / 2], r_in[CTRL];           /* this block's sends, of every instrument that sounds */
static f32 e_dc, r_dc;                           /* (what is below hearing in them, taken off as synth.c takes it off the mix) */
static uint32_t rev_left;                        /* blocks SPACE still has to run: it is left alone once its tail is over */
static f32 SRf = 44100.0f;

f32 fx_wet(int space);
void fx_init(f32 sr)
{
    f32 *p = rev_buf;
    int c, i;
    SRf = sr;
    for (c = 0; c < 2; c++) {
        for (i = 0; i < NCOMB; i++) {
            comb_b[c][i] = p;
            comb_n[c][i] = (uint16_t)(COMB_LEN[i] + c * STEREO_SPREAD);
            p += comb_n[c][i];
        }
        for (i = 0; i < NAP; i++) {
            ap_b[c][i] = p;
            ap_n[c][i] = (uint16_t)(AP_LEN[i] + c * STEREO_SPREAD);
            p += ap_n[c][i];
        }
    }
}

/* The read position is worked out in whole samples first and only the fraction is a float:
 * echo_w counts up for as long as the unit is on, and (f32)echo_w - delay lost the fraction
 * after about 13 minutes, then whole samples, so the echo went grainy until a restart. */
static inline f32 echo_read(f32 delay)
{
    int32_t d = ifloor(delay);
    f32 fr = 1.0f - (delay - (f32)d), a, b;
    uint32_t i = echo_w - (uint32_t)d - 1u;      /* pos = echo_w - delay = i + fr */
    a = (f32)echo_buf[i & (ECHO_N - 1u)];
    b = (f32)echo_buf[(i + 1u) & (ECHO_N - 1u)];
    return (a + (b - a) * fr) * (1.0f / 32768.0f);
}

/* An instrument's block on its way into the mix, in place: TONE, and what it sends. fresh: it was silent, so its
 * amounts start where they stand. */
void fx_bus(int inst, f32 *l, f32 *r, const uint8_t fx[4], int fresh)
{
    f32 t = (f32)fx[3] * 0.01f, k, x, a, da;
    f32 (*s)[2] = bus[inst].tone;
    int n, mode = t < 0.47f ? 1 : t > 0.53f ? 2 : 0;

    if (fresh)
        s[0][0] = s[0][1] = s[1][0] = s[1][1] = 0.0f;
    if (mode) {
        k = mode == 1 ? onepole_k(1.0f / (H1_TAU * 180.0f * exp2fx(t / 0.47f * 6.7f)), SRf)
                      : onepole_k(1.0f / (H1_TAU * 20.0f * exp2fx((t - 0.53f) / 0.47f * 7.2f)), SRf);
        for (n = 0; n < CTRL; n++) {
            f32 p = l[n], q = r[n];
            s[0][0] += (p - s[0][0]) * k;
            s[0][1] += (s[0][0] - s[0][1]) * k;
            s[1][0] += (q - s[1][0]) * k;
            s[1][1] += (s[1][0] - s[1][1]) * k;
            l[n] = mode == 1 ? s[0][1] : p - s[0][1];
            r[n] = mode == 1 ? s[1][1] : q - s[1][1];
        }
    } else {
        s[0][0] = s[0][1] = l[CTRL - 1];
        s[1][0] = s[1][1] = r[CTRL - 1];
    }

    x = (f32)fx[0] * 0.0085f;                    /* ECHO: the send, eased over about 2 ms */
    a = fresh ? x : bus[inst].send;
    da = (x - a) * (0.276f / (f32)(CTRL / 2));
    if (a > 1.0e-5f || x > 0.0f)
        for (n = 0; n < CTRL; n += 2) {
            a += da;
            e_in[n >> 1] += (l[n] + r[n] + l[n + 1] + r[n + 1]) * 0.25f * a;
        }
    else
        a = 0.0f;
    bus[inst].send = a;

    x = fx_wet(fx[2]);                           /* SPACE: the same, slower */
    a = fresh ? x : bus[inst].wet;
    da = (x - a) * (0.062f / (f32)CTRL);
    if (a > 1.0e-5f || x > 0.0f)
        for (n = 0; n < CTRL; n++) {
            a += da;
            r_in[n] += (l[n] + r[n]) * 0.03f * a;
        }
    else
        a = 0.0f;
    bus[inst].wet = a;
}

f32 fx_wet(int space)
{
    f32 x = (f32)space * 0.01f;
    return x * (0.25f + 0.55f * x);
}

/* ECHO and SPACE over the whole mix, once a block: echo, space 0..1 how long they ring, time ECHO's note, ewet how
 * much of the echo goes into SPACE */
void fx_run(f32 *l, f32 *r, f32 echo, int time, f32 space, f32 ewet, f32 bpm)
{
    static const f32 DIV[8] = {0.125f, 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};   /* in beats */
    f32 fb, tgt, room, sum = 0.0f, dk = H1_TAU * 18.0f / SRf;
    int n, c, i;

    fb = echo > 0.0f ? 0.22f + 0.56f * echo : 0.0f;
    tgt = DIV[time & 7] * 60.0f / bpm * SRf * 0.5f;
    while (tgt > 15800.0f)
        tgt *= 0.5f;
    if (tgt < 24.0f)
        tgt = 24.0f;
    for (n = 0; n < CTRL; n += 2) {
        f32 in = e_in[n >> 1], tl, tr, w;
        e_in[n >> 1] = 0.0f;
        e_dc += 2.0f * dk * (in - e_dc);
        if (absf(e_dc) < 1.0e-12f) e_dc = 0.0f;
        in -= e_dc;
        fb_s += (fb - fb_s) * 0.02f;
        echo_t += (tgt - echo_t) * 0.0012f;
        tl = echo_read(echo_t);
        tr = echo_read(echo_t * 2.0f);
        echo_lp += (tr * fb_s - echo_lp) * 0.42f;
        w = softclip(in + echo_lp) * 32767.0f;
        echo_buf[echo_w & (ECHO_N - 1u)] = (int16_t)w;
        echo_w++;
        ewet_s += (ewet - ewet_s) * 0.004f;
        {
            f32 l0 = (echo_ol + tl) * 0.5f, r0 = (echo_or + tr) * 0.5f, g = 0.03f * ewet_s;
            l[n] += l0;
            r[n] += r0;
            l[n + 1] += tl;
            r[n + 1] += tr;
            r_in[n] += (l0 + r0) * g;
            r_in[n + 1] += (tl + tr) * g;
        }
        echo_ol = tl;
        echo_or = tr;
    }

    for (n = 0; n < CTRL; n++) {
        f32 in = r_in[n];
        r_dc += dk * (in - r_dc);
        if (absf(r_dc) < 1.0e-12f) r_dc = 0.0f;
        r_in[n] = in - r_dc;
        sum += absf(r_in[n]);
    }
    if (sum > 1.0e-6f)
        rev_left = (uint32_t)(SRf * 12.0f / (f32)CTRL);
    else if (rev_left)
        rev_left--;
    room = 0.74f + 0.235f * space;
    if (!rev_left) {
        for (n = 0; n < CTRL; n++)
            r_in[n] = 0.0f;
        return;
    }
    for (n = 0; n < CTRL; n++) {
        f32 in = r_in[n] + 1e-18f, o[2];
        r_in[n] = 0.0f;
        room_s += (room - room_s) * 0.002f;
        for (c = 0; c < 2; c++) {
            f32 acc = 0.0f;
            for (i = 0; i < NCOMB; i++) {
                f32 *b = comb_b[c][i];
                uint16_t k = comb_i[c][i];
                f32 y = b[k];
                comb_f[c][i] = y * 0.68f + comb_f[c][i] * 0.32f;
                b[k] = in + comb_f[c][i] * room_s;
                if (++k >= comb_n[c][i]) k = 0;
                comb_i[c][i] = k;
                acc += y;
            }
            for (i = 0; i < NAP; i++) {
                f32 *b = ap_b[c][i];
                uint16_t k = ap_i[c][i];
                f32 y = b[k];
                b[k] = acc + y * 0.5f;
                acc = y - acc;
                if (++k >= ap_n[c][i]) k = 0;
                ap_i[c][i] = k;
            }
            o[c] = acc;
        }
        l[n] += o[0] * 2.2f;
        r[n] += o[1] * 2.2f;
    }
}

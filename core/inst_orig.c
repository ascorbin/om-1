/* OM-1 - ORIG: the FM-1 as it came. Six sine operators wired by the DX7's algorithms, playing voices of the
 * FM-1's own factory bank (core/orig_voices.h says which, and which three were made for OM-1).
 *
 *   K1 BRIGHT  how hard the operators modulate: the middle is the voice as it is made
 *   K2 LENGTH  how long it rings: the middle as it is made
 *   K3 VIBE    vibrato on the voices that are held, tremolo on those that are struck
 *   K4 CHORUS  the eighties: two slow copies, one to each side
 *
 * The picture is the FM-1 itself in the round (solid.h), its keys going down as they are played, its knobs where the
 * hand has them and the sound on its display. Each voice makes something else of it: rings of sound round it, a
 * loudspeaker, a horn, bells behind it, bars and mallets, a harmonica's holes, a lid that jumps off its strings, a
 * harp's arm, breath that goes up.
 *
 * The envelopes, the levels' scaling and the algorithm table follow Google's music-synthesizer-for-android (msfa)
 * and its version in Dexed, Copyright 2012 Google Inc., 2017 Pascal Gauthier, Apache License 2.0: here written anew
 * for floats and h1's 32-frame blocks. */
#include "internal.h"
#include "dsp.h"
#include "orig_voices.h"
#include "solid.h"

/* ---- sound ------------------------------------------------------------------------------ */
typedef struct DxOp {
    f32 ph, rat;                 /* the phase, in turns; the frequency against the note's */
    f32 lev, to, inc;            /* the envelope, in doublings; where it is going, and how fast (a block) */
    f32 gain;                    /* the gain the last block ended on */
    int32_t hold;                /* samples a stage that goes nowhere still waits */
    int16_t out;                 /* the level it plays at: output level, key scaling, velocity (256 a doubling) */
    uint8_t rs, ix;              /* the key's rate scaling; the stage, 0..3, 4: at its end */
} DxOp;
typedef struct DxVoice { DxOp op[6]; f32 fb0, fb1, low, pit; uint8_t voice, off, pix; } DxVoice;   /* pit: the pitch envelope, in octaves; pix: its stage */
static DxVoice dx[NVOICE];
#define OV(a) ((uint32_t)(a) < NALGO ? (a) : 0)   /* a voice for each algorithm, all nine */

#define V_ALG 110
/* in bus << 4 | out bus (0: the output), 4: added to what is there, 0xC0: the operator that feeds back */
static const uint8_t ALG[32][6] = {              /* operator 6 first */
    {0xc1,0x11,0x11,0x14,0x01,0x14}, {0x01,0x11,0x11,0x14,0xc1,0x14}, {0xc1,0x11,0x14,0x01,0x11,0x14}, {0xc1,0x11,0x94,0x01,0x11,0x14},
    {0xc1,0x14,0x01,0x14,0x01,0x14}, {0xc1,0x94,0x01,0x14,0x01,0x14}, {0xc1,0x11,0x05,0x14,0x01,0x14}, {0x01,0x11,0xc5,0x14,0x01,0x14},
    {0x01,0x11,0x05,0x14,0xc1,0x14}, {0x01,0x05,0x14,0xc1,0x11,0x14}, {0xc1,0x05,0x14,0x01,0x11,0x14}, {0x01,0x05,0x05,0x14,0xc1,0x14},
    {0xc1,0x05,0x05,0x14,0x01,0x14}, {0xc1,0x05,0x11,0x14,0x01,0x14}, {0x01,0x05,0x11,0x14,0xc1,0x14}, {0xc1,0x11,0x02,0x25,0x05,0x14},
    {0x01,0x11,0x02,0x25,0xc5,0x14}, {0x01,0x11,0x11,0xc5,0x05,0x14}, {0xc1,0x14,0x14,0x01,0x11,0x14}, {0x01,0x05,0x14,0xc1,0x14,0x14},
    {0x01,0x14,0x14,0xc1,0x14,0x14}, {0xc1,0x14,0x14,0x14,0x01,0x14}, {0xc1,0x14,0x14,0x01,0x14,0x04}, {0xc1,0x14,0x14,0x14,0x04,0x04},
    {0xc1,0x14,0x14,0x04,0x04,0x04}, {0xc1,0x05,0x14,0x01,0x14,0x04}, {0x01,0x05,0x14,0xc1,0x14,0x04}, {0x04,0xc1,0x11,0x14,0x01,0x14},
    {0xc1,0x14,0x01,0x14,0x04,0x04}, {0x04,0xc1,0x11,0x14,0x04,0x04}, {0xc1,0x14,0x04,0x04,0x04,0x04}, {0xc4,0x04,0x04,0x04,0x04,0x04},
};
static const uint8_t LOW_LEV[20] = {0, 5, 9, 13, 17, 20, 23, 25, 27, 29, 31, 33, 35, 37, 39, 41, 42, 43, 45, 46};
static const uint8_t VEL_LEV[64] = {
    0, 70, 86, 97, 106, 114, 121, 126, 132, 138, 142, 148, 152, 156, 160, 163, 166, 170, 173, 174, 178, 181, 184, 186, 189, 190, 194, 196, 198, 200, 202, 205,
    206, 209, 211, 214, 216, 218, 220, 222, 224, 225, 227, 229, 230, 232, 233, 235, 237, 238, 240, 241, 242, 243, 244, 246, 246, 248, 249, 250, 251, 252, 253, 254};
static const uint8_t EXP_LEV[33] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 14, 16, 19, 23, 27, 33, 39, 47, 56, 66, 80, 94, 110, 126, 142, 158, 174, 190, 206, 222, 238, 250};
/* how long a stage whose level does not move lasts, in samples / 4, by its rate (Dexed's measurements) */
static const uint32_t HOLD[77] = {
    441000, 441000, 352800, 352800, 297675, 253575, 248062, 220500, 176400, 176400, 146081, 126787, 125685, 110250, 104737, 88200, 77175, 71662, 63393, 55125,
    55125, 44100, 36382, 36382, 31421, 27562, 27562, 22050, 22050, 18742, 15435, 15435, 13781, 12127, 11025, 9371, 7827, 7717, 6890, 6890, 5512, 4630, 4410,
    3858, 3528, 3307, 2756, 2315, 2315, 1929, 1653, 1653, 1378, 1378, 1102, 992, 992, 859, 716, 672, 562, 496, 474, 452, 352, 341, 308, 286, 231, 209, 209, 176,
    143, 143, 132, 110, 110};

static int lev_of(int x) { return x >= 20 ? 28 + x : LOW_LEV[x]; }
static int is_carrier(const uint8_t *a, int k) { return (a[k] & 3) == 0; }

static SMALL int key_scale(int note, const uint8_t *p)   /* an operator's keyboard level scaling */
{
    int off = note - p[8] - 17, left = off < 0, depth = left ? p[9] : p[10], curve = left ? p[11] & 3 : p[11] >> 2 & 3;
    int g = left ? (1 - off) / 3 : (off + 1) / 3, s;
    if (curve == 0 || curve == 3)
        s = g * depth * 329 >> 12;
    else
        s = EXP_LEV[imin(g, 32)] * depth * 329 >> 15;
    return curve < 2 ? -s : s;
}

static SMALL void op_stage(DxOp *o, const uint8_t *p, int ix)
{
    int l, q;
    o->ix = (uint8_t)ix;
    if (ix > 3)
        return;
    l = ((lev_of(p[4 + ix]) >> 1) << 6) + o->out - 4256;
    o->to = (f32)imax(l, 16) * (1.0f / 256.0f);
    q = imin((p[ix] * 41 >> 6) + o->rs, 63);
    /* (doublings a block of CTRL frames) */
    o->inc = (f32)((4 + (q & 3)) << (q >> 2)) * ((f32)CTRL * 4.0f / 16777216.0f);
    o->hold = 0;
    if (o->to == o->lev || (ix == 0 && p[4] == 0)) {
        q = imin(p[ix] + o->rs, 99);
        o->hold = q < 77 ? (int32_t)HOLD[q] * 4 : 20 * (99 - q);
        if (q < 77 && ix == 0 && p[4] == 0)
            o->hold /= 20;
    }
}

static struct {
    int algo;
    f32 bright, dec, vib, trem, chor, lfo, pmd, amd;
} G;
static f32 lfo_ph, cho_ph;
/* the LFO's speed, in hundredths of a hertz (Dexed's table, measured on a DX7). Until 0.07 a formula stood here that was
 * six times too slow at the usual speeds: VOICE 5's vibrato is 6 Hz. */
static const uint16_t LFO_HZ[100] = {
    6, 13, 31, 44, 62, 75, 94, 113, 125, 144, 156, 175, 188, 206, 225, 237, 256, 269, 287, 300,
    319, 337, 350, 368, 381, 400, 419, 431, 450, 462, 481, 493, 512, 532, 543, 562, 575, 595, 606, 625,
    643, 656, 675, 687, 705, 725, 738, 756, 769, 788, 799, 818, 837, 850, 869, 881, 899, 912, 930, 950,
    961, 980, 995, 1012, 1125, 1138, 1256, 1368, 1390, 1509, 1637, 1664, 1787, 1919, 1943, 2083, 2103, 2250, 2400, 2426,
    2575, 2717, 2758, 2905, 3069, 3119, 3266, 3432, 3467, 3642, 3820, 3855, 4039, 4075, 4263, 4433, 4488, 4677, 4859, 4926};
static f32 lfo_hz(int s) { return (f32)LFO_HZ[iclamp(s, 0, 99)] * 0.01f; }
/* and how long a note waits for it, and how long it takes to come in (msfa's), 0..1 at age s */
static f32 lfo_late(int d, f32 age)
{
    int a = 99 - d;
    if (d <= 0)
        return 1.0f;
    a = (16 + (a & 15)) << (1 + (a >> 4));
    return sat((age - 85.25f / (f32)a) * (f32)imax(a & 0xFF80, 128) * (1.0f / 85.25f));
}

/* struck or held: which kind of VIBE suits it */
static const uint8_t HELD[NALGO] = {0, 0, 1, 0, 0, 1, 0, 0, 1};

static void orig_block(const Blk *b)
{
    const uint8_t *p = ORIG_VOICE[OV(b->algo)];
    f32 x = b->k[0] * 2.0f - 1.0f, v = b->k[2];
    int held = HELD[OV(b->algo)];
    G.algo = OV(b->algo);
    G.bright = x < 0.0f ? x * 5.0f : x * 1.5f;           /* doublings: up a little, down to nearly sines */
    if (absf(x) < 0.011f) G.bright = 0.0f;
    x = b->k[1] * 2.0f - 1.0f;
    G.dec = absf(x) < 0.011f ? 1.0f : exp2fx(-x * 3.0f);
    /* (a voice with a vibrato or tremolo of its own keeps its speed; VIBE brings one to the others) */
    lfo_ph = fractf(lfo_ph + (v > 0.01f && !p[114] && !p[115] ? 4.6f + 1.4f * v : lfo_hz(p[112])) * b->step);
    G.lfo = tsin(lfo_ph);
    {
        static const uint8_t PMS[8] = {0, 10, 20, 33, 55, 92, 153, 255};
        G.pmd = (f32)p[114] * (1.0f / 99.0f) * (f32)PMS[p[116] >> 4 & 7] * (1.0f / 255.0f) + (held ? v * v * 0.05f : 0.0f);
        G.amd = (f32)p[115] * (0.6f / 99.0f);
        G.trem = held ? v * 0.25f : v * 0.8f;
    }
    G.chor = b->k[3];
}

/* the pitch envelope: a level's place in octaves, a rate's octaves a second (msfa's tables, by straight pieces) */
static SMALL f32 peg_lev(int l)
{
    static const uint8_t X[9] = {0, 3, 7, 12, 17, 82, 88, 95, 99};
    static const int16_t Y[9] = {-128, -95, -61, -43, -33, 32, 43, 82, 127};
    int i = 0;
    while (i < 7 && l > X[i + 1])
        i++;
    return ((f32)Y[i] + (f32)((Y[i + 1] - Y[i]) * (l - X[i])) / (f32)(X[i + 1] - X[i])) * (1.0f / 32.0f);
}
static f32 peg_rate(int r) { return (r < 27 ? 1.0f + 0.53f * (f32)r : 15.0f * exp2fx((f32)(r - 27) * 0.0575f)) * (1.0f / 21.3f); }

static void orig_note(Voice *v, const Blk *b)
{
    DxVoice *d = &dx[v->idx & (NVOICE - 1)];
    const uint8_t *p = ORIG_VOICE[OV(b->algo)], *a = ALG[p[V_ALG] & 31];
    int k, note = iclamp(v->note + p[117] - 24, 0, 127), vel = VEL_LEV[v->vel >> 1] - 239;
    f32 lf = ((f32)note - 69.0f) * (1.0f / 12.0f) + 8.7813597f, det = 0.0209f / 7.0f * exp2fx(-0.396f * 1.442695f * lf) * lf;
    d->voice = (uint8_t)(OV(b->algo));
    d->off = 0;
    d->fb0 = d->fb1 = d->low = 0.0f;
    d->pit = peg_lev(ORIG_VOICE[OV(b->algo)][109]);
    d->pix = 0;
    for (k = 0; k < 6; k++, p += 17) {
        DxOp *o = &d->op[k];
        int s = p[13] >> 2 & 7, r = iclamp(note / 3 - 7, 0, 31), c = p[15] >> 1 & 31;
        int out = imin(127, lev_of(p[14]) + key_scale(note, p)) * 32;
        if (!is_carrier(a, k))                   /* (a carrier's loudness by velocity is h1's own: Voice.vamp) */
            out += ((s * vel + 7) >> 3) * 16;
        o->out = (int16_t)imax(out, 0);
        o->rs = (uint8_t)((p[12] & 7) * r >> 3);
        if (p[15] & 1)                           /* a fixed frequency, in Hz: kept negative */
            o->rat = -exp2fx(3.3219281f * ((f32)(c & 3) + (f32)p[16] * 0.01f));
        else
            o->rat = (c ? (f32)c : 0.5f) * (1.0f + 0.01f * (f32)p[16]) * exp2fx(det * (f32)((p[12] >> 3 & 15) - 7));
        o->ph = 0.0f;
        o->lev = 0.0f;
        o->gain = 0.0f;
        op_stage(o, p, 0);
    }
}

/* the table's sine without tsin's floor: x in table steps, never below 0 (the bias) */
#define SIN_BIAS (64.0f * (f32)SIN_N)
static inline f32 qsin(f32 x)
{
    int32_t i = (int32_t)x;
    f32 fr = x - (f32)i;
    i &= SIN_N - 1;
    return sin_tab[i] + (sin_tab[i + 1] - sin_tab[i]) * fr;
}

static void orig_render(Voice *v, const Blk *b, f32 *out, int n)
{
    DxVoice *d = &dx[v->idx & (NVOICE - 1)];
    const uint8_t *p = ORIG_VOICE[d->voice], *a = ALG[p[V_ALG] & 31];
    f32 bus[2][CTRL], *dst[3], late = lfo_late(p[113], v->age), f, fbk, alive = 0.0f, tr;
    int has = 1, k, i, fb = p[111] & 7;          /* has: which buses hold anything (the output starts cleared) */

    dst[0] = out; dst[1] = bus[0]; dst[2] = bus[1];
    for (i = 0; i < n; i++)
        out[i] = 0.0f;
    if (!v->gate && !d->off) {
        d->off = 1;
        for (k = 0; k < 6; k++)
            op_stage(&d->op[k], p + 17 * k, 3);
        d->pix = 3;
    }
    if (d->pix < 3 || (d->pix == 3 && d->off)) {
        f32 to = peg_lev(p[106 + d->pix]), go = peg_rate(p[102 + d->pix]) * (f32)n * b->isr;
        if (absf(to - d->pit) <= go) {
            d->pit = to;
            d->pix++;
        } else
            d->pit += to > d->pit ? go : -go;
    }
    f = mtof(v->pitch + b->bend + (f32)p[117] - 24.0f) * exp2fx(G.pmd * G.lfo * late + d->pit) * b->isr;
    fbk = fb ? exp2fx((f32)(fb - 9)) : 0.0f;
    tr = G.trem * (0.5f - 0.5f * G.lfo) * late;

    for (k = 0; k < 6; k++, p += 17) {
        DxOp *o = &d->op[k];
        int fl = a[k], in = fl >> 4 & 3, ob = fl & 3, add = fl & 4;
        f32 g0 = o->gain, g1, dg, inc, ph = o->ph, x0, *z = dst[ob], L;
        const f32 *m = in ? dst[in] : 0;

        if (o->hold > 0) {                       /* the envelope */
            o->hold -= (int32_t)((f32)n * G.dec + 0.5f);
            if (o->hold <= 0)
                op_stage(o, p, o->ix + 1);
        }
        if (o->hold <= 0 && o->ix < 4 && (o->ix < 3 || d->off)) {
            if (o->to > o->lev) {
                if (o->lev < 6.703125f) o->lev = 6.703125f;
                o->lev += (f32)(int32_t)(17.0f - o->lev) * o->inc;
                if (o->lev >= o->to) {
                    o->lev = o->to;
                    op_stage(o, p, o->ix + 1);
                }
            } else {
                o->lev -= o->inc * G.dec;
                if (o->lev <= o->to) {
                    o->lev = o->to;
                    op_stage(o, p, o->ix + 1);
                }
            }
        }
        L = o->lev;
        if (is_carrier(a, k)) {
            L -= tr + ((p[13] & 3) ? G.amd * (0.5f - 0.5f * G.lfo) * late : 0.0f);
            if (o->lev > alive) alive = o->lev;
        } else
            L = minf(L + G.bright, 15.2f);
        g1 = o->lev < 0.5f ? 0.0f : exp2fx(L - 14.0f);   /* (in turns, for a modulator) */
        o->gain = g1;
        inc = o->rat < 0.0f ? -o->rat * b->isr : f * o->rat;
        o->ph = fractf(ph + inc * (f32)n);
        if (inc > 0.47f)                         /* (past what the rate holds: left out) */
            g0 = g1 = 0.0f;
        if (g0 < 6.0e-5f && g1 < 6.0e-5f) {
            if (!add)
                has &= ~(1 << ob);
            continue;
        }
        if (!(has >> ob & 1))
            add = 0;
        dg = (g1 - g0) * (1.0f / (f32)n);
        x0 = ph * (f32)SIN_N + SIN_BIAS;
        inc *= (f32)SIN_N;
        if (m && (has >> in & 1)) {
            if (add)
                for (i = 0; i < n; i++) { g0 += dg; z[i] += qsin(x0 + m[i] * (f32)SIN_N) * g0; x0 += inc; }
            else
                for (i = 0; i < n; i++) { g0 += dg; z[i] = qsin(x0 + m[i] * (f32)SIN_N) * g0; x0 += inc; }
        } else if ((fl & 0xC0) == 0xC0 && fb) {
            f32 y0 = d->fb0, y1 = d->fb1, y;
            for (i = 0; i < n; i++) {
                g0 += dg;
                y = qsin(x0 + (y0 + y1) * fbk * (f32)SIN_N) * g0;
                y0 = y1; y1 = y;
                z[i] = add ? z[i] + y : y;
                x0 += inc;
            }
            d->fb0 = y0; d->fb1 = y1;
        } else {
            if (add)
                for (i = 0; i < n; i++) { g0 += dg; z[i] += qsin(x0) * g0; x0 += inc; }
            else
                for (i = 0; i < n; i++) { g0 += dg; z[i] = qsin(x0) * g0; x0 += inc; }
        }
        has |= 1 << ob;
    }
    if (d->voice == 8) {                         /* VOICE 5 beats against itself at a few hertz: not heard, only loud */
        f32 low = d->low;
        for (i = 0; i < n; i++) {
            low += (out[i] - low) * 0.006f;
            out[i] -= low;
        }
        d->low = low;
    }
    if (d->off && alive < 3.0f && v->stage == 4)
        v->env = 0.0f;                           /* every carrier has died away: the voice is free (synth.c) */
}

/* CHORUS: the sum, delayed by a few ms that drift, a copy to each side */
#define CHO_N 512
static int16_t cho[CHO_N] H1_POOL;
static uint32_t cho_w;
static void orig_post(const Blk *b, f32 *l, f32 *r, int n)
{
    f32 wet = G.chor * 0.75f, dry = 1.0f - 0.25f * G.chor, t0, t1, lf;
    int i;
    (void)b;
    cho_ph = fractf(cho_ph + 0.55f * (f32)n * b->isr);
    lf = tsin(cho_ph);
    t0 = 240.0f + 150.0f * lf;
    t1 = 240.0f - 150.0f * lf;
    for (i = 0; i < n; i++, cho_w++) {
        f32 x = clampf((l[i] + r[i]) * 8192.0f, -32000.0f, 32000.0f), a, c;
        int k;
        cho[cho_w & (CHO_N - 1)] = (int16_t)x;
        if (wet <= 0.0f)
            continue;
        k = (int)t0;
        a = (f32)cho[(cho_w - (uint32_t)k) & (CHO_N - 1)];
        a += ((f32)cho[(cho_w - (uint32_t)k - 1u) & (CHO_N - 1)] - a) * (t0 - (f32)k);
        k = (int)t1;
        c = (f32)cho[(cho_w - (uint32_t)k) & (CHO_N - 1)];
        c += ((f32)cho[(cho_w - (uint32_t)k - 1u) & (CHO_N - 1)] - c) * (t1 - (f32)k);
        l[i] = l[i] * dry + a * (wet * (1.0f / 16384.0f));
        r[i] = r[i] * dry + c * (wet * (1.0f / 16384.0f));
    }
}

/* ---- picture ---------------------------------------------------------------------------- */
static f32 kd[13], o_ring[5], o_hit, o_amp, o_clk, o_tap, mal_x[2], mal_h[2];
static uint32_t seen_o;
#define BLACKS 0x54Au                            /* C# D# F# G# A# */
#define BLK(i) ((int)(BLACKS >> (i) & 1u))

static f32 scope_at(const Vis *vis, int i)       /* the sound, -1..1, 34 points of it across the display */
{
    return vis->scope ? clampf(vis->scope[(vis->scope_pos + i * 14) & (SCOPE_N - 1)] * 2.9f, -1.0f, 1.0f) : 0.0f;
}

static APART void o_screen(const Vis *vis, f32 x, f32 z, f32 w, f32 h)
{
    P2 o = {0.0f, 0.0f};
    int i;
    sd_rrect(x, z, w, h, 6.0f, 2);
    sd_ext(0.0f, 1.5f, 0.0f, 0.0f, 2.0f, 1.0f);
    for (i = 0; i < 24; i++) {
        P2 p = sd_pt(x - w * 0.42f + (f32)i * w * (0.84f / 23.0f), 1.5f, z - scope_at(vis, i) * h * 0.33f);
        if (i)
            g_line(o.x, o.y, p.x, p.y, 2.1f, 1.0f);
        o = p;
    }
}

static APART void o_knob(const Vis *vis, int i, f32 x, f32 z, f32 r, f32 top)
{
    f32 t = (vis->k[i] - 0.5f) * 0.75f, s = SN(t), c = CS(t);
    sd_circ(x, z, r, 12);
    sd_ext(0.0f, 10.0f, 0.05f, top + 0.1f, 2.0f, 1.0f);
    sd_line(x + s * 1.5f, 10.0f, z - c * 1.5f, x + s * r * 0.88f, 10.0f, z - c * r * 0.88f, 2.6f, 1.0f);
}

static f32 key_x(int i)
{
    int w = 0, k;
    for (k = 0; k < i; k++)
        w += !BLK(k);
    return -65.5f + ((f32)w - (BLK(i) ? 0.5f : 0.0f)) * 18.7f;
}

static APART void o_keys(f32 side)
{
    int row, i;
    for (row = 0; row < 2; row++)
        for (i = 0; i < 13; i++) {
            int b = BLK(i);
            f32 d = kd[i];
            if (b != (row == 0))
                continue;
            sd_rrect(key_x(i), b ? 8.5f : 31.5f, b ? 12.5f : 14.5f, b ? 17.0f : 23.0f, b ? 6.2f : 7.0f, 3);
            sd_ext(0.0f, 4.5f * (1.0f - d) + 0.4f, side, b ? 0.10f + 0.81f * d : 0.30f + 0.63f * d, 1.7f, 1.0f);
        }
}

static APART void o_name(f32 x)                  /* "OM-1", lying on the case */
{
    static const uint8_t S[15][4] = {            /* (in twentieths) */
        {3, 0, 11, 0}, {11, 0, 14, 4}, {14, 4, 14, 16}, {14, 16, 11, 20}, {11, 20, 3, 20}, {3, 20, 0, 16}, {0, 16, 0, 4}, {0, 4, 3, 0},
        {20, 20, 20, 0}, {20, 0, 28, 11}, {28, 11, 36, 0}, {36, 0, 36, 20}, {43, 10, 52, 10}, {58, 4, 63, 0}, {63, 0, 63, 20}};
    int i;
    for (i = 0; i < 15; i++)
        sd_line(x + (f32)S[i][0] * 0.32f, 0.0f, -7.2f + (f32)S[i][1] * 0.32f, x + (f32)S[i][2] * 0.32f, 0.0f,
                -7.2f + (f32)S[i][3] * 0.32f, 1.7f, 1.0f);
}

/* the plain layout: the display, four knobs in a row, three buttons and the name */
static APART void o_top(const Vis *vis, int screen)
{
    int i;
    if (screen)
        o_screen(vis, -49.0f, -23.0f, 38.0f, 36.0f);
    for (i = 0; i < 4; i++)
        o_knob(vis, i, -6.0f + (f32)i * 22.0f, -32.0f, 7.6f, 0.0f);
    for (i = 0; i < 3; i++) {
        sd_rrect(-4.0f + (f32)i * 20.0f, -11.0f, 14.0f, 8.0f, 3.0f, 2);
        sd_ext(0.0f, 2.0f, 0.05f, 0.06f + (i ? 0.0f : 0.7f * o_tap), 1.4f, 0.9f);
    }
    o_name(55.0f);
}

/* a wave that runs up from the case: ring k's outline at y, wider and thinner as it goes */
static APART void o_wave(f32 x, f32 z, f32 r0, f32 grow, f32 rise, f32 y, f32 w)
{
    int k;
    for (k = 0; k < 5; k++)
        if (o_ring[k] > 0.05f) {
            f32 u = 1.0f - o_ring[k];
            sd_circ(x, z, r0 + u * grow, 24);
            sd_loop(y + u * rise, w * o_ring[k], 0.75f * o_ring[k]);
        }
}

#define O_LIFT 14.0f
enum { EPIANO, BASS1, BRASS1, TUBES, MARIMBA1, HARMONICA1, CLAV1, HARP1, VOICE5 };

static APART void o_clav(void)                   /* the case opened: its floor and the strings in it */
{
    int i, k;
    sd_rrect(0.0f, 0.0f, 161.5f, 100.0f, 17.0f, 4);
    sd_ext(-24.0f, -14.0f, 0.14f, 0.04f, 2.6f, 1.0f);
    for (i = 0; i < 13; i++) {
        f32 x = key_x(i), d = kd[i], w = d * 2.6f;
        P2 o = sd_pt(x, -13.0f, -42.0f);
        int n = d > 0.05f ? 8 : 1;               /* (one at rest is a straight line) */
        for (k = 1; k <= n; k++) {
            f32 u = (f32)k / (f32)n;
            P2 p = sd_pt(x + w * SN(u * 1.5f + o_clk * 9.0f + (f32)i * 0.16f) * SN(u * 0.5f), -13.0f, -42.0f + u * 84.0f);
            g_line(o.x, o.y, p.x, p.y, 1.2f + d, 0.45f + 0.55f * d);
            o = p;
        }
    }
    sd.yo = 8.0f + 17.0f * minf(1.2f, o_hit);
    sd_rrect(0.0f, 0.0f, 161.5f, 100.0f, 17.0f, 4);
    sd_ext(-6.0f, 0.0f, 0.14f, 0.0f, 2.6f, 1.0f);
}

static APART void o_harmonica(void)              /* two rows of holes along the front, and the breath from them */
{
    int r, i, k;
    for (r = 0; r < 2; r++)
        for (i = 0; i < 8; i++) {
            static const uint8_t W[8] = {0, 2, 4, 5, 7, 9, 11, 12};
            f32 x = -59.5f + (f32)i * 17.0f, y = -10.0f - (f32)r * 12.0f, d = kd[W[i]], q[8];
            static const int8_t C[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
            if (r && i < 7 && BLK(W[i] + 1))
                d = maxf(d, kd[W[i] + 1]);
            for (k = 0; k < 4; k++) {
                P2 p = sd_pt(x + 5.5f * (f32)C[k][0], y + 3.8f * (f32)C[k][1], 50.0f);
                q[2 * k] = p.x;
                q[2 * k + 1] = p.y;
            }
            g_mode(G_PAINT);
            g_fill(q, 4, 0.95f * d);
            g_mode(G_MAX);
            g_poly(q, 4, 1, 1.6f, 1.0f);
            if (d > 0.1f)
                for (k = 0; k < 3; k++) {
                    f32 u = fractf((f32)k * 0.33f + o_clk * 1.6f + (f32)i * 0.21f);
                    sd_line(x + (f32)(k - 1) * 3.0f, y, 60.0f + u * 20.0f, x + (f32)(k - 1) * 7.0f, y - 2.0f, 72.0f + u * 34.0f, 1.6f, d * (1.0f - u));
                }
        }
}

static APART void o_horn(void)                   /* a bell that opens out of the panel */
{
    P2 a[2][8];
    f32 y = 0.0f, r = 0.0f, fl = 17.0f * (1.0f + 0.25f * o_hit);
    int k, s;
    for (k = 0; k <= 7; k++) {
        f32 u = (f32)k * (1.0f / 7.0f);
        r = 5.0f + fl * u * u * u + 2.0f * u;
        y = u * 42.0f;
        a[0][k] = sd_pt(50.0f + sd.m[0][0] * r, y, -22.0f + sd.m[0][2] * r);
        a[1][k] = sd_pt(50.0f - sd.m[0][0] * r, y, -22.0f - sd.m[0][2] * r);
        if (k < 7) {                             /* (its bands, bottom to top, each hiding the one under it) */
            sd_circ(50.0f, -22.0f, r, 10);
            sd_ext(y, y + 6.0f, 0.10f + 0.05f * (f32)(k & 1), 0.05f, 1.6f, k ? 0.0f : 1.0f);
        }
    }
    for (s = 0; s < 2; s++)
        for (k = 0; k < 7; k++)
            g_line(a[s][k].x, a[s][k].y, a[s][k + 1].x, a[s][k + 1].y, 2.2f, 1.0f);
    sd_circ(50.0f, -22.0f, r, 20);
    sd_ext(y, y, 0.0f, 0.03f + 0.5f * o_hit, 2.6f, 1.0f);
    sd_circ(50.0f, -22.0f, r * 0.45f, 14);
    sd_ext(y - 3.0f, y - 3.0f, 0.0f, 0.0f, 1.5f, 0.8f);
}

static APART void o_marimba(f32 dt)
{
    int row, i, k, n = 0, tgt[2] = {-1, -1};
    for (row = 0; row < 2; row++)
        for (i = 0; i < 13; i++) {
            int b = BLK(i);
            f32 x = key_x(i), d = kd[i], l = (b ? 22.0f : 36.0f) - (f32)i * 0.9f, up = 2.0f * (1.0f - d);
            if (b != (row == 0))
                continue;
            sd_rrect(x, b ? -4.0f : 28.0f - (f32)i * 0.2f, b ? 12.0f : 15.5f, l, 3.0f, 1);
            sd_ext(1.5f + up, 5.0f + up, 0.0f, (b ? 0.10f : 0.28f) + 0.65f * d, 1.7f, 1.0f);
            if (!b) {
                P2 p = sd_pt(x, 5.0f + up, 28.0f + l * 0.33f);
                g_disc(p.x, p.y, 1.2f, 1.0f);
            }
        }
    for (i = 0; i < 13 && n < 2; i++)
        if (kd[i] > 0.3f)
            tgt[n++] = i;
    for (k = 0; k < 2; k++) {                    /* two mallets, over to what is struck */
        f32 z = tgt[k] >= 0 && BLK(tgt[k]) ? -2.0f : 26.0f, out = k ? 14.0f : -14.0f;
        P2 p;
        if (tgt[k] >= 0) {
            mal_x[k] = to_ease(mal_x[k], key_x(tgt[k]), 30.0f, dt);
            mal_h[k] = to_ease(mal_h[k], 9.0f, 40.0f, dt);
        } else
            mal_h[k] = to_ease(mal_h[k], 30.0f, 10.0f, dt);
        sd_line(mal_x[k], mal_h[k], z, mal_x[k] * 1.1f + out, mal_h[k] + 34.0f, z + 52.0f, 2.6f, 1.0f);
        p = sd_pt(mal_x[k], mal_h[k], z);
        g_mode(G_PAINT);
        g_disc(p.x, p.y, 6.0f, 0.55f);
        g_mode(G_MAX);
        g_ring(p.x, p.y, 6.0f, 2.0f, 1.0f);
    }
}

static f32 arm(f32 u) { return 86.0f - 46.0f * u + 10.0f * SN(u * 0.9f); }
static APART void o_harp(void)                   /* the arm, and a string to it from every key */
{
    P2 o = {0.0f, 0.0f};
    int i, k;
    for (i = 0; i <= 12; i++) {
        f32 u = (f32)i * (1.0f / 12.0f);
        P2 p = sd_pt(-72.0f + u * 144.0f, arm(u), -6.0f);
        if (i)
            g_line(o.x, o.y, p.x, p.y, 4.4f, 1.0f);
        o = p;
    }
    sd_line(-72.0f, 0.0f, -6.0f, -72.0f, 86.0f, -6.0f, 4.4f, 1.0f);
    sd_line(72.0f, 0.0f, -6.0f, 72.0f, arm(1.0f), -6.0f, 2.4f, 1.0f);
    for (i = 0; i < 13; i++) {
        f32 x = key_x(i), top = arm((x + 72.0f) * (1.0f / 144.0f)), d = kd[i];
        int n = d > 0.05f ? 8 : 1;
        o = sd_pt(x, 1.0f, -2.0f);
        for (k = 1; k <= n; k++) {
            f32 u = (f32)k / (f32)n;
            P2 p = sd_pt(x + 3.4f * d * SN(u * 0.5f) * SN(o_clk * 8.0f + (f32)i * 0.37f + u), 1.0f + (top - 1.0f) * u, -2.0f - 4.0f * u);
            g_line(o.x, o.y, p.x, p.y, 1.1f + 1.2f * d, 0.5f + 0.5f * d);
            o = p;
        }
    }
}

/* VOICE 5: breath. From every key that is held a sheaf of fine lines goes up like warm air: it sways, opens the
 * higher it gets, and is lost at the top */
static APART void o_breath(void)
{
    int i, j, k, held = 0, ns;
    for (i = 0; i < 13; i++)
        held += kd[i] > 0.05f;
    ns = held > 5 ? 3 : held > 3 ? 4 : 6;        /* (fewer lines each when there are many) */
    for (i = 0; i < 13; i++) {
        f32 d = kd[i], x = key_x(i), z = BLK(i) ? 6.0f : 28.0f, h = (116.0f - 2.0f * (f32)i) * smooth01(d);
        f32 ph = o_clk * 0.22f + (f32)i * 0.19f, sway = 9.0f + 9.0f * o_amp;
        if (d <= 0.05f)
            continue;
        for (j = 0; j < ns; j++) {
            f32 s = ((f32)j + 0.5f) / (f32)ns * 2.0f - 1.0f, own = (f32)j * 0.11f;
            P2 o = sd_pt(x + s * 3.0f, 4.0f, z);
            for (k = 1; k <= 11; k++) {
                f32 u = (f32)k * (1.0f / 11.0f), open = s * (3.0f + 15.0f * u * u);
                P2 p = sd_pt(x + open + sway * u * SN(ph - 0.55f * u) + 4.0f * u * SN(ph * 2.0f + own - 1.1f * u), 4.0f + h * u, z - 14.0f * u);
                f32 pulse = 0.65f + 0.35f * SN(o_clk * 1.3f - u * 1.6f + own);     /* (brighter places travel up it) */
                g_line(o.x, o.y, p.x, p.y, 2.2f - 1.0f * u, minf(1.0f, 1.3f * d * (1.0f - u * u * u) * pulse));
                o = p;
            }
        }
    }
}

static SMALL void orig_draw(const Vis *vis)
{
    f32 dt = vis->dt, s5, s10, hit = 0.0f, side, tp;
    int i, k, v = iclamp(vis->algo, 0, 8), down[13] = {0};
    if (vis->fresh) {
        seen_o = vis->notes;
        for (i = 0; i < 13; i++) kd[i] = 0.0f;
        for (i = 0; i < 5; i++) o_ring[i] = 0.0f;
        o_hit = o_amp = o_clk = o_tap = 0.0f;
        mal_x[0] = -20.0f; mal_x[1] = 30.0f;
        mal_h[0] = mal_h[1] = 30.0f;
    }
    o_clk += dt;
    if (o_clk > 1000.0f) o_clk -= 1000.0f;       /* (the sways' whole periods) */
    if (vis->notes != seen_o) {
        seen_o = vis->notes;
        hit = 1.0f;
        for (k = 0; k < 5; k++)
            if (o_ring[k] <= 0.0f || k == 4) {
                o_ring[k] = 1.0f;
                break;
            }
    }
    for (k = 0; k < 5; k++)
        o_ring[k] = maxf(0.0f, o_ring[k] - dt * 0.9f);
    o_hit = maxf(hit, o_hit * exp2fx(-6.5f * dt));
    o_amp = to_ease(o_amp, sat(vis->level * 2.4f), 16.0f, dt);
    o_tap = to_ease(o_tap, vis->beat < 0.4f ? 1.0f : 0.0f, 20.0f, dt);
    for (i = 0; i < NVOICE; i++)                 /* the keys held, folded into the one octave there is */
        if (vis->v[i].on && vis->v[i].gate) {
            k = vis->v[i].note % 24;
            down[k > 12 ? k - 12 : k] = 1;
        }
    for (i = 0; i < 13; i++)
        kd[i] = to_ease(kd[i], (f32)down[i], down[i] ? 42.0f : (v == TUBES || v == HARP1 || v == VOICE5 ? 5.5f : 26.0f), dt);

    s5 = SN(o_clk * 0.2f);
    s10 = SN(o_clk * 0.1f);
#define T(rad) ((rad) * (1.0f / H1_TAU))
    switch (v) {
    default: sd_cam(T(-0.42f + 0.06f * s5), T(0.74f), 0.0f, 470.0f, 120.0f, 108.0f); break;
    case BASS1: sd_cam(T(0.07f * s10), T(0.76f), 0.0f, 340.0f, 120.0f, 122.0f + 5.0f * o_hit); sd.s[1] = 1.0f - 0.3f * o_hit; break;
    case BRASS1: sd_cam(T(0.6f * s10 + 0.15f), T(0.70f), 0.0f, 470.0f, 118.0f, 128.0f); break;
    case TUBES: sd_cam(T(-0.30f + 0.10f * s5), T(0.52f), 0.0f, 480.0f, 120.0f, 142.0f); break;
    case MARIMBA1: sd_cam(T(0.30f + 0.10f * s5), T(0.86f), 0.0f, 430.0f, 120.0f, 108.0f); break;
    case HARMONICA1: sd_cam(T(0.40f * s5), T(0.42f), T(0.05f * s5), 400.0f, 120.0f, 112.0f); break;
    case CLAV1: sd_cam(T(-0.38f + 0.08f * s10), T(0.62f), 0.0f, 470.0f, 120.0f, 122.0f); break;
    case HARP1: sd_cam(T(0.34f + 0.10f * s10), T(0.44f), 0.0f, 480.0f, 120.0f, 150.0f); break;
    case VOICE5: sd_cam(T(-0.24f + 0.12f * s10), T(0.50f), T(0.03f * s5), 480.0f, 120.0f, 158.0f); break;
    }
#undef T
    sd.cy -= O_LIFT;                             /* (0.07: all of them a little higher) */
    side = v == BRASS1 || v == HARP1 || v == TUBES || v == VOICE5 ? 0.17f : 0.0f;
    tp = v == BRASS1 ? 0.08f : 0.0f;
    if (v == EPIANO)
        for (k = 0; k < 5; k++)
            if (o_ring[k] > 0.05f) {
                f32 u = 1.0f - o_ring[k];
                sd_rrect(0.0f, 0.0f, 170.0f + u * 90.0f, 108.0f + u * 90.0f, 20.0f + u * 30.0f, 4);
                sd_loop(-22.0f, 1.0f + 3.0f * o_ring[k], 0.8f * o_ring[k]);
            }
    if (v == CLAV1)
        o_clav();
    else {
        sd_rrect(0.0f, 0.0f, 161.5f, 100.0f, 17.0f, 5);
        sd_ext(v == HARMONICA1 ? -32.0f : -22.0f, 0.0f, side, tp, 2.8f, 1.0f);
        if (tp <= 0.0f) {
            sd_rrect(0.0f, 0.0f, 153.0f, 91.5f, 13.0f, 3);
            sd_loop(0.1f, 1.0f, 0.35f);
        }
    }
    switch (v) {
    default: o_top(vis, 1); break;
    case BASS1:                                  /* a loudspeaker for a display */
        for (k = 0; k < 4; k++) {
            f32 y = k ? 2.0f + o_hit * ((f32)k * 2.6f + 3.0f) : 0.0f;
            sd_circ(-47.0f, -22.0f, 24.0f - (f32)k * 5.6f + (k ? o_hit * 1.5f : 0.0f), k < 2 ? 22 : 14);
            sd_ext(y, y, 0.0f, k == 3 ? 0.7f : 0.08f + 0.1f * (f32)k, k ? 1.6f : 2.4f, 1.0f);
        }
        o_wave(-47.0f, -22.0f, 24.0f, 70.0f, 46.0f, 20.0f, 2.2f);
        o_top(vis, 0);
        break;
    case BRASS1:
        o_screen(vis, -45.0f, -24.0f, 46.0f, 36.0f);
        for (i = 0; i < 4; i++)
            o_knob(vis, i, i & 1 ? 12.0f : -6.0f, i & 2 ? -14.0f : -34.0f, 6.6f, tp);
        o_horn();
        break;
    case TUBES:
        for (i = 0; i < 13; i++) {               /* (each a six-sided bar: at this size it is round) */
            f32 d = kd[i];
            sd_circ(-69.0f + (f32)i * 11.5f, -41.0f, 3.9f, 6);
            sd_ext(6.0f - 3.0f * d, 74.0f - (f32)i * 3.1f + 4.0f * d, 0.10f + 0.8f * d, 0.2f + 0.8f * d, 1.5f, 1.0f);
        }
        o_screen(vis, -50.0f, -19.0f, 34.0f, 26.0f);
        for (i = 0; i < 4; i++)
            o_knob(vis, i, -14.0f + (f32)i * 20.0f, -20.0f, 6.6f, 0.0f);
        break;
    case MARIMBA1:
        o_screen(vis, -49.0f, -27.0f, 36.0f, 30.0f);
        for (i = 0; i < 4; i++)
            o_knob(vis, i, -6.0f + (f32)i * 22.0f, -33.0f, 7.0f, 0.0f);
        break;
    case HARMONICA1: o_harmonica(); o_top(vis, 1); break;
    case HARP1:
        o_screen(vis, -52.0f, -24.0f, 32.0f, 30.0f);
        for (i = 0; i < 4; i++)
            o_knob(vis, i, -20.0f + (f32)i * 19.0f, -34.0f, 6.2f, 0.0f);
        break;
    case VOICE5:
        o_screen(vis, -50.0f, -21.0f, 34.0f, 28.0f);
        for (i = 0; i < 4; i++)
            o_knob(vis, i, -14.0f + (f32)i * 20.0f, -22.0f, 6.6f, 0.0f);
        break;
    }
    if (v == MARIMBA1)
        o_marimba(dt);
    else
        o_keys(side);
    if (v == HARP1)
        o_harp();
    if (v == VOICE5)
        o_breath();
}

const InstDef inst_orig = {
    "ORIG",
    {176, 180, 186},
    {"BRIGHT", "LENGTH", "VIBE", "CHORUS"},
    {"E.PIANO 1", "BASS 1", "BRASS 1", "TUB BELLS", "MARIMBA", "HARMONICA", "CLAV 1", "HARP 1", "VOICE 5"},
    {{50, 50, 0, 0}, 0, {0, 50, 100, 72}, {0, 55, 0, 0}, {0, 3, 0, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.1f,
    orig_block, orig_note, orig_render, orig_post, orig_draw,
};

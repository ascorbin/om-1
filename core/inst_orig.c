/* OM-1 - ORIG: the FM-1 as it came. Six sine operators wired by the DX7's algorithms, playing voices of the
 * FM-1's own factory bank (core/orig_voices.h says which, and which three were made for OM-1).
 *
 *   K1 BRIGHT  how hard the operators modulate: the middle is the voice as it is made
 *   K2 LENGTH  how long it rings: the middle as it is made
 *   K3 VIBE    vibrato on the voices that are held, tremolo on those that are struck
 *   K4 CHORUS  the eighties: two slow copies, one to each side
 *
 * The picture is a small keyboard in cavalier projection: its front face as it is, its depth at 45 degrees. The
 * keys go down as they are played, its four knobs stand where the FM-1's do, and its screen shows the sound.
 *
 * The envelopes, the levels' scaling and the algorithm table follow Google's music-synthesizer-for-android (msfa)
 * and its version in Dexed, Copyright 2012 Google Inc., 2017 Pascal Gauthier, Apache License 2.0: here written anew
 * for floats and h1's 32-frame blocks. */
#include "internal.h"
#include "dsp.h"
#include "orig_voices.h"

/* ---- sound ------------------------------------------------------------------------------ */
typedef struct DxOp {
    f32 ph, rat;                 /* the phase, in turns; the frequency against the note's */
    f32 lev, to, inc;            /* the envelope, in doublings; where it is going, and how fast (a block) */
    f32 gain;                    /* the gain the last block ended on */
    int32_t hold;                /* samples a stage that goes nowhere still waits */
    int16_t out;                 /* the level it plays at: output level, key scaling, velocity (256 a doubling) */
    uint8_t rs, ix;              /* the key's rate scaling; the stage, 0..3, 4: at its end */
} DxOp;
typedef struct DxVoice { DxOp op[6]; f32 fb0, fb1; uint8_t voice, off; } DxVoice;
static DxVoice dx[NVOICE];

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
static f32 lfo_hz(int s) { return s < 1 ? 0.0625f : 0.17f * exp2fx((f32)s * (1.0f / 15.0f)); }   /* (35: a shade under 1, 99: 16) */

/* struck or held: which kind of VIBE suits it */
static const uint8_t HELD[NALGO] = {0, 0, 1, 0, 0, 1, 0, 0, 0};

static void orig_block(const Blk *b)
{
    const uint8_t *p = ORIG_VOICE[b->algo & 7];
    f32 x = b->k[0] * 2.0f - 1.0f, v = b->k[2];
    int held = HELD[b->algo & 7];
    G.algo = b->algo & 7;
    G.bright = x < 0.0f ? x * 5.0f : x * 1.5f;           /* doublings: up a little, down to nearly sines */
    if (absf(x) < 0.011f) G.bright = 0.0f;
    x = b->k[1] * 2.0f - 1.0f;
    G.dec = absf(x) < 0.011f ? 1.0f : exp2fx(-x * 3.0f);
    lfo_ph = fractf(lfo_ph + (v > 0.01f ? 4.6f + 1.4f * v : lfo_hz(p[112])) * b->step);
    G.lfo = tsin(lfo_ph);
    {
        static const uint8_t PMS[8] = {0, 10, 20, 33, 55, 92, 153, 255};
        G.pmd = (f32)p[114] * (1.0f / 99.0f) * (f32)PMS[p[116] >> 4 & 7] * (1.0f / 255.0f) + (held ? v * v * 0.05f : 0.0f);
        G.amd = (f32)p[115] * (0.6f / 99.0f);
        G.trem = held ? v * 0.25f : v * 0.8f;
    }
    G.chor = b->k[3];
}

static void orig_note(Voice *v, const Blk *b)
{
    DxVoice *d = &dx[v->idx & (NVOICE - 1)];
    const uint8_t *p = ORIG_VOICE[b->algo & 7], *a = ALG[p[V_ALG] & 31];
    int k, note = iclamp(v->note + p[117] - 24, 0, 127), vel = VEL_LEV[v->vel >> 1] - 239;
    f32 lf = ((f32)note - 69.0f) * (1.0f / 12.0f) + 8.7813597f, det = 0.0209f / 7.0f * exp2fx(-0.396f * 1.442695f * lf) * lf;
    d->voice = (uint8_t)(b->algo & 7);
    d->off = 0;
    d->fb0 = d->fb1 = 0.0f;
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
    f32 bus[2][CTRL], *dst[3], late = sat((v->age - (f32)p[113] * 0.012f) * 3.0f), f, fbk, alive = 0.0f, tr;
    int has = 1, k, i, fb = p[111] & 7;          /* has: which buses hold anything (the output starts cleared) */

    dst[0] = out; dst[1] = bus[0]; dst[2] = bus[1];
    for (i = 0; i < n; i++)
        out[i] = 0.0f;
    if (!v->gate && !d->off) {
        d->off = 1;
        for (k = 0; k < 6; k++)
            op_stage(&d->op[k], p + 17 * k, 3);
    }
    f = mtof(v->pitch + b->bend + (f32)p[117] - 24.0f) * exp2fx(G.pmd * G.lfo * late) * b->isr;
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
#define KX 20.0f                                 /* the keyboard's near left corner on the screen */
#define KY 162.0f
#define KW 9.0f                                  /* a white key: wide, long, and its front's height */
#define KL 46.0f
#define KH 9.0f
#define NW 16
static const int8_t WHITE_OF[27] = {0, -1, 1, -2, 2, -3, 3, 4, -5, 5, -6, 6, 7, -8, 8, -9, 9, -10, 10, 11, -12, 12, -13, 13, 14, -15, 15};
                                                 /* F3 up: a white key's place, or minus the place left of a black one, + 1 */
static f32 kd[27], kdv[27], hit_o, bob, bobv;
static uint32_t seen_o;

/* x along the front, y up, z away: cavalier, the depth going off at 45 degrees */
static f32 px(f32 x, f32 z) { return KX + x + z * 0.62f; }
static f32 py(f32 y, f32 z) { return KY + bob - y - z * 0.62f; }

static APART void quad(const f32 *q, f32 fill, f32 w, f32 a)
{
    g_mode(G_PAINT);
    g_fill(q, 4, fill);
    g_poly(q, 4, 1, w, a);
    g_mode(G_MAX);
}
static APART void q_front(f32 x, f32 y, f32 z, f32 w, f32 h, f32 fill, f32 lw, f32 a)
{
    f32 q[8] = {px(x, z), py(y, z), px(x + w, z), py(y, z), px(x + w, z), py(y + h, z), px(x, z), py(y + h, z)};
    quad(q, fill, lw, a);
}
/* a top that may slope: y0 at its near edge, y1 at its far one */
static APART void q_top(f32 x, f32 y0, f32 z0, f32 w, f32 y1, f32 z1, f32 fill, f32 lw, f32 a)
{
    f32 q[8] = {px(x, z0), py(y0, z0), px(x + w, z0), py(y0, z0), px(x + w, z1), py(y1, z1), px(x, z1), py(y1, z1)};
    quad(q, fill, lw, a);
}
static APART void q_side(f32 x, f32 z0, f32 z1, f32 y0, f32 yn, f32 yf, f32 fill, f32 lw, f32 a)
{
    f32 q[8] = {px(x, z0), py(y0, z0), px(x, z1), py(y0, z1), px(x, z1), py(yf, z1), px(x, z0), py(yn, z0)};
    quad(q, fill, lw, a);
}

static SMALL void orig_draw(const Vis *vis)
{
    f32 dt = vis->dt, w = KW * (f32)NW, want[27] = {0}, zb = KL + 4.0f, zp = zb + 42.0f, hp = 24.0f;
    int i, k;
    if (vis->fresh) {
        seen_o = vis->notes;
        for (i = 0; i < 27; i++)
            kd[i] = kdv[i] = 0.0f;
        hit_o = bob = bobv = 0.0f;
    }
    if (vis->notes != seen_o) {
        seen_o = vis->notes;
        hit_o = 1.0f;
        bobv += 26.0f;
    }
    hit_o = maxf(0.0f, hit_o - dt * 2.5f);
    spring_z(&bob, &bobv, 0.0f, 24.0f, 0.35f, dt);
    for (i = 0; i < NVOICE; i++)                 /* the keys held, folded into the two octaves there are */
        if (vis->v[i].on && vis->v[i].gate) {
            k = vis->v[i].note - 53;
            while (k < 0) k += 12;
            while (k > 26) k -= 12;
            want[k] = 1.0f;
        }
    for (i = 0; i < 27; i++)
        spring_z(&kd[i], &kdv[i], want[i], 42.0f, 0.75f, dt);

    g_line(px(24.0f, 12.0f), py(-14.0f, 12.0f), px(w - 24.0f, 12.0f), py(-46.0f, 12.0f) - bob, 2.4f, 0.6f);   /* the stand */
    g_line(px(w - 24.0f, 12.0f), py(-14.0f, 12.0f), px(24.0f, 12.0f), py(-46.0f, 12.0f) - bob, 2.4f, 0.6f);

    /* the case: its panel behind the keys, sloping up to the back, then its right side and its front */
    q_front(-6.0f, KH, zb, w + 12.0f, hp - KH, 0.0f, 1.6f, 0.7f);
    q_top(-6.0f, hp, zb, w + 12.0f, hp + 5.0f, zp, 0.05f, 2.2f, 1.0f);
    q_side(w + 6.0f, zb, zp, -12.0f, hp, hp + 5.0f, 0.0f, 2.2f, 1.0f);
    q_side(w + 6.0f, 0.0f, zb, -12.0f, KH - 1.0f, KH - 1.0f, 0.0f, 2.2f, 1.0f);

    {   /* on the panel: a screen with the sound going by, and the four knobs */
        f32 z0 = zb + 9.0f, z1 = zp - 8.0f, lx = 0.0f, ly = 0.0f;
        q_top(4.0f, hp + 1.2f, z0, 52.0f, hp + 4.0f, z1, 0.0f, 1.4f, 0.8f);
        for (i = 0; i <= 24; i++) {
            f32 s = vis->scope ? vis->scope[(vis->scope_pos + i * 14) & (SCOPE_N - 1)] : 0.0f, z = zb + 21.0f + clampf(s * 26.0f, -9.0f, 9.0f);
            f32 x = px(7.0f + (f32)i * 1.95f, z), y = py(hp + 2.6f, z);
            if (i)
                g_line(lx, ly, x, y, 1.5f, 1.0f);
            lx = x; ly = y;
        }
        for (i = 0; i < 4; i++) {
            f32 cx = px(72.0f + (f32)i * 19.0f, zb + 21.0f), cy = py(hp + 3.0f, zb + 21.0f), t = 0.375f + 0.75f * vis->k[i];
            g_mode(G_PAINT);
            g_ellipse(cx, cy, 8.0f, 6.0f, 0.0f, 0.0f);
            g_ellipse(cx, cy, 8.0f, 6.0f, 1.5f, 0.8f);
            g_mode(G_MAX);
            g_ellipse(cx, cy - 4.0f, 6.0f, 4.4f, 1.8f, 1.0f);
            g_line(cx, cy - 4.0f, cx + 6.0f * cos_turns(t), cy - 4.0f + 4.4f * sin_turns(t), 1.8f, 1.0f);
        }
    }

    /* the white keys, left to right: each stands before the right side of the one on its left */
    for (i = 0; i < 27; i++) {
        f32 x, d;
        if (WHITE_OF[i] < 0)
            continue;
        x = (f32)WHITE_OF[i] * KW;
        d = clampf(kd[i], -0.1f, 1.2f);
        q_side(x + KW, 0.0f, KL, -2.0f, KH - 6.0f * d, KH, 0.0f, 1.2f, 0.55f);
        q_top(x, KH - 6.0f * d, 0.0f, KW, KH, KL, 0.8f * sat(d), 1.4f, 0.9f);
        q_front(x, -2.0f, 0.0f, KW, KH + 2.0f - 6.0f * d, 0.55f * sat(d), 1.4f, 0.9f);
    }
    for (i = 0; i < 27; i++) {                   /* and the black ones on them */
        f32 x, d, z0 = 18.0f, h = 6.0f;
        if (WHITE_OF[i] >= 0)
            continue;
        x = (f32)(-WHITE_OF[i]) * KW - 2.7f;
        d = clampf(kd[i], -0.1f, 1.2f);
        q_side(x + 5.4f, z0, KL, KH - 1.0f, KH + h - 5.0f * d, KH + h, 0.0f, 1.2f, 0.8f);
        q_top(x, KH + h - 5.0f * d, z0, 5.4f, KH + h, KL, 0.16f + 0.84f * sat(d), 1.3f, 1.0f);
        q_front(x, KH - 1.0f, z0, 5.4f, h + 1.0f - 5.0f * d, 0.16f + 0.6f * sat(d), 1.3f, 1.0f);
    }
    q_front(-6.0f, -12.0f, 0.0f, w + 12.0f, 11.0f, 0.06f + 0.12f * hit_o, 2.2f, 1.0f);   /* the case's front, under them */
    g_text(px(2.0f, 0.0f), py(-3.6f, 0.0f), "OM-1", 5.6f, 1.2f, 1.0f, 0);
}

const InstDef inst_orig = {
    "ORIG",
    {176, 180, 186},
    {"BRIGHT", "LENGTH", "VIBE", "CHORUS"},
    {"E.PIANO 1", "BASS 1", "BRASS 1", "TUB BELLS", "MARIMBA", "HARMONICA", "CLAV 1", "HARP 1"},
    {{50, 50, 0, 25}, 0, {0, 50, 100, 72}, {0, 55, 0, 0}, {8, 3, 18, 50}, {0, 3, 1, 60}, {0, 0, 0}},
    0.1f,
    orig_block, orig_note, orig_render, orig_post, orig_draw,
};

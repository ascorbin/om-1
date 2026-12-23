/* OM-1 - ACID: the little silver box's bass line. One oscillator, a four-pole low-pass that sings, an envelope
 * that opens it, and an accent: a key struck hard (past 100) opens the filter further and faster and rings more.
 * A note played while another is still held slides to its pitch.
 *
 *   K1 CUTOFF  where the filter stands        how wide the slice of lemon is cut
 *   K2 RESO    how much it sings              the juice in the segments
 *   K3 ENVMOD  how far a note opens it        how much it drips
 *   K4 DECAY   how long it takes to close     how long the picture stays broken
 *
 * The picture is a slice of lemon, turning with the tempo. It drips, and each note breaks it as a video breaks
 * when a key frame is lost: blocks of the last picture are kept and pushed along by a motion that is no longer
 * theirs, so they smear (the real thing: they are read back from the picture the panel has, h1_panel). */
#include "internal.h"
#include "dsp.h"

/* ---- sound ------------------------------------------------------------------------------ */
enum { CLASSIC, SQUARE, GLIDE, SCREAM, RUBBER, TWIN, DEEP, BUBBLE };
static struct {
    int algo;
    f32 cut, res, env, drate, drive, post, step, slide;
} A;
static f32 bub_ph, bub_v = 0.5f, acid_last = 48.0f;
static uint32_t bub_rng = 0xAC1DAC1Du;

static void acid_block(const Blk *b)
{
    A.algo = b->algo;
    A.cut = 55.0f * exp2fx(b->k[0] * 5.6f);
    A.res = 4.15f * (1.0f - (1.0f - b->k[1]) * (1.0f - b->k[1]));
    A.env = 5.0f * b->k[2];
    A.drate = 1.0f / (0.035f * exp2fx(b->k[3] * 5.8f));  /* 35 ms .. 2 s */
    A.drive = 1.0f;
    A.post = 1.0f;
    if (b->algo == SCREAM) { A.drive = 2.6f; A.post = 5.0f; A.res *= 1.04f; }
    if (b->algo == TWIN) A.drive = 1.4f;
    if (b->algo == DEEP) A.res *= 0.8f;
    A.slide = onepole_k(b->algo == GLIDE ? 0.075f : 0.028f, b->sr / (f32)CTRL);
    bub_ph += b->bpm * (4.0f / 60.0f) * b->step;         /* BUBBLE: the filter jumps on every sixteenth */
    if (bub_ph >= 1.0f) {
        bub_ph = fractf(bub_ph);
        bub_v = rng_f(&bub_rng);
    }
}

/* s: 0..3 the filter's poles, 4 the pitch, 5 the filter envelope, 6 the accent, 7 the last cutoff, 8 the DC trap */
static void acid_note(Voice *v, const Blk *b)
{
    int i, legato = b->algo == GLIDE;
    for (i = 0; i < NVOICE; i++)                 /* another of ACID's notes still held: slide from the last one */
        if (&voices[i] != v && voices[i].stage && voices[i].gate && PART_INST(voices[i].part) == PART_INST(v->part))
            legato = 1;
    if (v->env < 0.001f) {
        for (i = 0; i < 4; i++) v->s[i] = 0.0f;
        v->s[7] = 0.0f;
        v->s[8] = 0.0f;
        v->ph[0] = v->ph[1] = v->ph[2] = 0.0f;
    }
    v->s[4] = legato ? acid_last : v->pitch;
    v->s[5] = 1.0f;
    v->s[6] = sat(((f32)v->vel - 90.0f) * (1.0f / 37.0f));
    acid_last = v->target;
}

static void acid_render(Voice *v, const Blk *b, f32 *out, int n)
{
    int algo = A.algo, i;
    f32 dt = (f32)n * b->isr, acc = v->s[6], pitch, d, d2, e, oct, fc, g, g1, dg, k = minf(A.res * (0.88f + 0.12f * acc), 4.3f);
    f32 pa = v->ph[0], pb = v->ph[1], pc = v->ph[2], s1 = v->s[0], s2 = v->s[1], s3 = v->s[2], s4 = v->s[3], dc = v->s[8];
    f32 comp = 1.0f + 0.45f * k, lvl;

    v->s[4] += (v->pitch - v->s[4]) * A.slide;
    pitch = v->s[4] + b->bend - 12.0f;
    d = minf(mtof(pitch) * b->isr, 0.3f);
    d2 = d * 1.007f;
    v->s[5] *= exp2fx(-1.4427f * A.drate * (1.0f + 1.5f * acc) * dt);
    e = v->s[5];
    if (algo == RUBBER)                          /* it opens after the note, and closes: wow */
        e = sat(v->age * 14.0f) * e * 1.25f;
    oct = A.env * (0.75f + 0.45f * acc) * e + 0.5f * acc + (pitch - 36.0f) * (1.0f / 40.0f);
    if (algo == BUBBLE)
        oct += (bub_v - 0.35f) * 3.2f;
    fc = clampf(A.cut * exp2fx(oct), 30.0f, 14000.0f);
    g1 = tanfx(H1_PI * fc * b->isr);
    g = v->s[7] > 0.0f ? v->s[7] : g1;           /* (eased across the block: no zip) */
    v->s[7] = g1;
    dg = (g1 - g) * (1.0f / (f32)n);
    lvl = 0.9f / (A.post > 1.0f ? 1.25f : 1.0f);

    for (i = 0; i < n; i++) {
        f32 x, G, S, u, y1, y2, y3, y4, q, h;
        switch (algo) {
        default: x = saw_bl(pa, d); break;
        case SQUARE: case RUBBER: x = 0.8f * pulse_bl(pa, d, 0.48f); break;
        case TWIN: x = 0.6f * (saw_bl(pa, d) + saw_bl(pb, d2)); break;
        case DEEP: x = 0.6f * saw_bl(pa, d) + 0.6f * pulse_bl(pc, d * 0.5f, 0.5f); break;
        }
        x *= A.drive;
        /* the ladder, its feedback worked out for this sample and then bent, so it sings and never runs away */
        g += dg;
        h = 1.0f / (1.0f + g);
        G = g * h;
        S = ((s1 * G + s2) * G + s3) * G + s4;
        u = softclip((x * comp - k * S * h) / (1.0f + k * G * G * G * G) * 0.5f) * 2.0f;
        q = (u - s1) * G; y1 = q + s1; s1 = y1 + q;
        q = (y1 - s2) * G; y2 = q + s2; s2 = y2 + q;
        q = (y2 - s3) * G; y3 = q + s3; s3 = y3 + q;
        q = (y3 - s4) * G; y4 = q + s4; s4 = y4 + q;
        if (A.post > 1.0f)
            y4 = softclip(y4 * A.post);
        dc += (y4 - dc) * 0.0009f;
        out[i] = (y4 - dc) * lvl;
        pa += d; if (pa >= 1.0f) pa -= 1.0f;
        pb += d2; if (pb >= 1.0f) pb -= 1.0f;
        pc += d * 0.5f; if (pc >= 1.0f) pc -= 1.0f;
    }
    v->ph[0] = pa; v->ph[1] = pb; v->ph[2] = pc;
    v->s[0] = s1; v->s[1] = s2; v->s[2] = s3; v->s[3] = s4; v->s[8] = dc;
}

/* ---- picture ---------------------------------------------------------------------------- */
#define NSEG 10
#define NDROP 7
#define NRIND 56
#define NMOSH 26
#define LX 120.0f
#define LY 104.0f
typedef struct Drop { f32 x, y, vy, r, t; uint8_t st; } Drop;    /* st 0 none, 1 hanging, 2 falling, 3 splashed */
static Drop drop[NDROP];
static struct { int16_t x, y; int8_t mx, my; uint8_t w, h; } mosh[NMOSH];
static f32 turn, turnv, squash, squashv, mosh_t, mosh_next, tear_t, lvl_s, drip_t;
static int mosh_n;
static uint32_t seen_a;

static APART void drip(uint32_t *rng, f32 size, f32 rad)
{
    int i;
    for (i = 0; i < NDROP; i++)
        if (!drop[i].st) {
            f32 a = 0.25f + 0.13f * rng_s(rng);  /* somewhere along the underside */
            drop[i].x = LX + cos_turns(a) * rad;
            drop[i].y = LY + sin_turns(a) * rad;
            drop[i].vy = 0.0f;
            drop[i].r = size * (0.75f + 0.5f * rng_f(rng));
            drop[i].t = 0.0f;
            drop[i].st = 1;
            return;
        }
}

static APART void draw_drops(f32 dt)
{
    int i;
    for (i = 0; i < NDROP; i++) {
        Drop *d = &drop[i];
        f32 r = d->r;
        if (d->st == 1) {                        /* it gathers, hangs, and its neck gets long */
            f32 u = d->t / 0.55f, y = d->y + 2.0f + 11.0f * u * u;
            g_beam(d->x, d->y - 1.0f, d->x, y, r * (1.5f - 0.9f * sat(u)), r * 1.5f * sat(u * 1.6f), 1.0f, 1.0f, 0.0f);
            g_disc(d->x, y, r * sat(u * 1.5f), 1.0f);
            d->t += dt;
            if (u >= 1.0f) {
                d->st = 2;
                d->y = y;
                d->vy = 20.0f;
            }
        } else if (d->st == 2) {
            f32 tail = minf(4.0f + d->vy * 0.055f, 26.0f);
            d->vy += 620.0f * dt;
            d->y += d->vy * dt;
            g_beam(d->x, d->y - tail, d->x, d->y, 0.6f, r * 1.7f, 0.5f, 1.0f, 0.0f);
            g_disc(d->x, d->y, r, 1.0f);
            if (d->y > 226.0f) {
                d->st = 3;
                d->t = 0.0f;
            }
        } else if (d->st == 3) {                 /* a ring on the floor, and what jumps up */
            f32 u = d->t / 0.5f, a = 1.0f - sat(u), w = 5.0f + 26.0f * ease_out(u) * (0.6f + 0.1f * r), hop = 60.0f * u * (1.0f - u) * 1.3f;
            g_ellipse(d->x, 228.0f, w, w * 0.24f, 2.0f, a);
            g_disc(d->x - 11.0f * u - 2.0f, 226.0f - hop, 1.8f, a);
            g_disc(d->x + 13.0f * u + 2.0f, 226.0f - hop * 0.7f, 1.5f, a);
            d->t += dt;
            if (u >= 1.0f)
                d->st = 0;
        }
    }
}

static APART void mosh_start(uint32_t *rng, f32 much, f32 life)
{
    int i, bx = (int)(rng_f(rng) * 9.0f) - 4, by = (int)(rng_f(rng) * 7.0f) - 2;   /* where most of it is going */
    mosh_n = imin(NMOSH, 6 + (int)(much * 20.0f));
    mosh_t = life;
    for (i = 0; i < mosh_n; i++) {
        int w = 16 << (int)(rng_f(rng) * 2.4f), h = 8 << (int)(rng_f(rng) * 2.2f);
        w = imin(w, 48);
        mosh[i].w = (uint8_t)w;
        mosh[i].h = (uint8_t)h;
        mosh[i].x = (int16_t)(((int)(rng_f(rng) * (f32)(FB_W - w))) & ~7);
        mosh[i].y = (int16_t)(20 + (((int)(rng_f(rng) * (f32)(FB_H - 20 - h))) & ~7));
        mosh[i].mx = (int8_t)(bx + (int)(rng_f(rng) * 5.0f) - 2);
        mosh[i].my = (int8_t)(by + (int)(rng_f(rng) * 3.0f) - 1);
    }
}

/* blocks of the picture before this one, moved by their vectors, over this one: frame after frame they smear */
static APART void mosh_draw(void)
{
    const uint8_t *was = h1_panel();
    int i, x, y;
    for (i = 0; i < mosh_n; i++) {
        int w = mosh[i].w, h = mosh[i].h;
        G_POLL();
        for (y = 0; y < h; y++) {
            int dy = mosh[i].y + y, sy = iclamp(dy - mosh[i].my, 0, FB_H - 1);
            uint8_t *d = g_fb + dy * FB_W + mosh[i].x;
            const uint8_t *s = was + sy * FB_W;
            for (x = 0; x < w; x++)
                d[x] = s[iclamp(mosh[i].x + x - mosh[i].mx, 0, FB_W - 1)];
        }
    }
}

/* a band of rows slid sideways */
static APART void tear(int y0, int h, int dx)
{
    int x, y;
    for (y = iclamp(y0, 0, FB_H); y < iclamp(y0 + h, 0, FB_H); y++) {
        uint8_t *r = g_fb + y * FB_W;
        if (dx > 0)
            for (x = FB_W - 1; x >= 0; x--) r[x] = x >= dx ? r[x - dx] : 0;
        else
            for (x = 0; x < FB_W; x++) r[x] = x - dx < FB_W ? r[x - dx] : 0;
    }
}

static SMALL void acid_draw(const Vis *vis)
{
    f32 dt = vis->dt, cut = vis->k[0], res = vis->k[1], R, lit[NSEG] = {0}, algo_in = smooth01(vis->algo_t), sx, sy;
    int i, j, nj;
    if (vis->fresh) {
        seen_a = vis->notes;
        for (i = 0; i < NDROP; i++)
            drop[i].st = 0;
        turnv = squash = squashv = mosh_t = tear_t = lvl_s = 0.0f;
        mosh_next = 1.5f;
        drip_t = 0.4f;
    }
    lvl_s += (minf(1.0f, vis->level * 3.0f) - lvl_s) * minf(1.0f, dt * 9.0f);
    R = 62.0f + 18.0f * cut;

    if (vis->notes != seen_a) {                  /* a note: a kick, a drop, a break */
        f32 hard = 0.0f;
        seen_a = vis->notes;
        for (i = 0; i < NVOICE; i++)
            if (vis->v[i].on && vis->v[i].age < 0.1f)
                hard = maxf(hard, (f32)vis->v[i].vel * (1.0f / 127.0f));
        turnv += 0.25f + 0.35f * hard;
        squashv += 3.2f * hard;
        drip(vis->rng, 2.6f + 3.4f * vis->k[2], R);
        mosh_start(vis->rng, hard * hard, 0.10f + 0.12f * hard + 0.5f * vis->k[3] * hard);
        if (hard > 0.75f)
            tear_t = 0.09f;
    }
    mosh_next -= dt;                             /* and now and then by itself */
    if (mosh_next < 0.0f) {
        mosh_next = 2.2f + 4.0f * rng_f(vis->rng);
        mosh_start(vis->rng, 0.25f, 0.22f);
        tear_t = 0.05f;
    }
    drip_t -= dt * (0.5f + 1.6f * vis->k[2]);
    if (drip_t < 0.0f) {
        drip_t = 0.7f + 0.9f * rng_f(vis->rng);
        drip(vis->rng, 2.4f + 2.0f * vis->k[2], R);
    }
    turnv -= turnv * minf(1.0f, dt * 3.5f);
    turn = fractf(turn + dt * (0.055f + turnv));
    spring_z(&squash, &squashv, 0.0f, 26.0f, 0.25f, dt);
    sx = 1.0f + 0.12f * squash;
    sy = 1.0f - 0.12f * squash;

    for (i = 0; i < NVOICE; i++)                 /* the segment of a note's pitch fills with light */
        if (vis->v[i].on) {
            j = (int)(vis->v[i].pitch + 120.5f) % NSEG;
            lit[j] = maxf(lit[j], vis->v[i].env * (vis->v[i].gate ? 1.0f : 0.5f));
        }

    draw_drops(dt);
    /* the slice: rind, pith, segments */
    for (j = 0; j < 2; j++) {                    /* (as polygons: g_ellipse asks every pixel, and this is two big ones) */
        f32 q[2 * NRIND], r = j ? R - 7.0f : R;
        for (i = 0; i < NRIND; i++) {
            q[2 * i] = LX + cos_turns((f32)i / (f32)NRIND) * r * sx;
            q[2 * i + 1] = LY + sin_turns((f32)i / (f32)NRIND) * r * sy;
        }
        g_poly(q, NRIND, 1, j ? 1.2f : 5.0f, j ? 0.45f : 1.0f);
    }
    nj = 1 + (int)(res * 3.99f);
    for (i = 0; i < NSEG; i++) {
        f32 c = turn + ((f32)i + 0.5f) / (f32)NSEG, half = 0.5f / (f32)NSEG, ro = R - 11.0f, ri = 9.0f, q[14];
        /* a wedge with its two outer corners cut */
        static const f32 SHAPE[7][2] = {{0.0f, 0.0f}, {-0.70f, 0.55f}, {-0.76f, 0.90f}, {-0.50f, 1.0f}, {0.50f, 1.0f}, {0.76f, 0.90f}, {0.70f, 0.55f}};
        f32 grow = (0.35f + 0.65f * algo_in) * (1.0f + 0.05f * lit[i]);
        for (j = 0; j < 7; j++) {
            f32 a = c + half * SHAPE[j][0], r = ri + (ro - ri) * SHAPE[j][1] * grow;
            q[2 * j] = LX + cos_turns(a) * r * sx;
            q[2 * j + 1] = LY + sin_turns(a) * r * sy;
        }
        g_fill(q, 7, 0.16f + 0.55f * lit[i]);
        g_poly(q, 7, 1, 1.9f, 0.95f);
        for (j = 0; j < nj; j++) {               /* the juice sacs: short strokes that point at the middle */
            f32 u = fractf((f32)j * 0.618f + (f32)i * 0.37f), a = c + half * 1.1f * (u - 0.5f), r = ri + (ro - ri) * (0.45f + 0.42f * fractf((f32)j * 0.381f + 0.2f)) * grow;
            f32 l = 5.0f + 5.0f * res + 4.0f * lvl_s, ca = cos_turns(a), sa = sin_turns(a);
            g_line(LX + ca * r * sx, LY + sa * r * sy, LX + ca * (r - l) * sx, LY + sa * (r - l) * sy, 1.9f, 0.7f);
        }
        if ((i * 7 & 3) == 1) {                  /* a pip */
            f32 ca = cos_turns(c), sa = sin_turns(c), r = ri + 13.0f;
            g_mode(G_PAINT);
            g_beam(LX + ca * (r - 5.0f), LY + sa * (r - 5.0f), LX + ca * (r + 5.0f), LY + sa * (r + 5.0f), 1.5f, 7.0f, 1.0f, 1.0f, 0.0f);
            g_beam(LX + ca * (r - 2.0f), LY + sa * (r - 2.0f), LX + ca * (r + 4.0f), LY + sa * (r + 4.0f), 0.6f, 3.2f, 0.0f, 0.0f, 0.0f);
            g_mode(G_MAX);
        }
    }
    g_disc(LX, LY, 3.0f, 1.0f);

    if (mosh_t > 0.0f) {
        mosh_t -= dt;
        mosh_draw();
    }
    if (tear_t > 0.0f) {
        tear_t -= dt;
        for (i = 0; i < 3; i++)
            tear(24 + (int)(rng_f(vis->rng) * 190.0f), 5 + (int)(rng_f(vis->rng) * 16.0f), (int)(rng_s(vis->rng) * 34.0f));
    }
}

const InstDef inst_acid = {
    "ACID",
    {190, 255, 24},
    {"CUTOFF", "RESO", "ENVMOD", "DECAY"},
    {"CLASSIC", "SQUARE", "GLIDE", "SCREAM", "RUBBER", "TWIN", "DEEP", "BUBBLE"},
    {{32, 68, 55, 40}, 0, {0, 62, 55, 14}, {0, 55, 0, 0}, {14, 4, 6, 50}, {0, 3, 2, 45}, {0, 0, 0}},
    0.3f,
    acid_block, acid_note, acid_render, 0, acid_draw,
};

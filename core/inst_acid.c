/* OM-1 - ACID: the little silver box's bass line. One oscillator, a four-pole low-pass that sings, an envelope
 * that opens it, and an accent: a key struck hard (past 100) opens the filter further and faster and rings more.
 * A note played while another is still held slides to its pitch.
 *
 *   K1 CUTOFF  where the filter stands
 *   K2 RESO    how much it sings
 *   K3 ENVMOD  how far a note opens it        how hard it knocks the lemon
 *   K4 DECAY   how long it takes to close     how long the picture stays broken
 *
 * The picture is a lemon that turns evenly round its upright axis; each algorithm cuts it another way and puts
 * something else round it (ice, stars, rays, balls), and what drips from it differs too. A note knocks it over a
 * little and breaks it as a video breaks when a key frame is lost: blocks of the last picture are kept and pushed
 * along by a motion that is no longer theirs, so they smear (the real thing: they are read back from the picture
 * the panel has, h1_panel). */
#include "internal.h"
#include "dsp.h"
#include "solid.h"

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
#define NDROP 18
#define NRAY 20
#define NMOSH 18
/* what falls (or, in BUBBLE, rises). st 0 none, 1 hanging, 2 on its way, 3 landed */
typedef struct Drop { f32 x, y, vx, vy, r, t, q; uint8_t st; } Drop;
static Drop drop[NDROP];
static struct { int16_t x, y; int8_t mx, my; uint8_t w, h; } mosh[NMOSH];
static f32 yaw, px, pv, rl, rv, opn, ov, sq, sv, spin, a_clk, drip_t, mosh_t, tear_t;
static f32 lit[NSEG], orb[6], ray[NRAY];
static int mosh_n, a_algo;
static uint32_t seen_a;

/* ---- the lemon ---- */

/* a cut face of radius R at z: the rind's edge, the white under it, and ten segments with their pulp */
static APART void lem_face(f32 R, f32 z)
{
    static const f32 SH[7][2] = {{0.0f, 0.0f}, {-0.70f, 0.55f}, {-0.76f, 0.90f}, {-0.5f, 1.0f}, {0.5f, 1.0f}, {0.76f, 0.9f}, {0.7f, 0.55f}};
    f32 q[64], fw = absf(sd.m[2][2]);
    int n = 30, i, j, k;
    for (k = 0; k < 2; k++) {
        f32 r = k ? R - 7.0f : R;
        for (i = 0; i < n; i++) {
            P2 p = sd_pt(r * CS((f32)i / (f32)n), r * SN((f32)i / (f32)n), z);
            q[2 * i] = p.x;
            q[2 * i + 1] = p.y;
        }
        if (!k) {
            g_mode(G_PAINT);
            sd_fill(q, n, 0.04f);
            g_mode(G_MAX);
        }
        g_poly(q, n, 1, k ? 1.1f : R > 40.0f ? 4.2f : 3.0f, k ? 0.45f : 1.0f);
    }
    for (i = 0; i < NSEG; i++) {
        f32 c = spin + ((f32)i + 0.5f) * 0.1f, r0 = R * (7.0f / 76.0f);
        for (j = 0; j < 7; j++) {
            f32 a = c + 0.05f * SH[j][0], r = r0 + (R - 11.0f - r0) * SH[j][1];
            P2 p = sd_pt(CS(a) * r, SN(a) * r, z);
            q[2 * j] = p.x;
            q[2 * j + 1] = p.y;
        }
        g_fill(q, 7, 0.10f + 0.16f * fw + 0.6f * lit[i]);
        g_poly(q, 7, 1, 1.7f, 0.95f);
        if (R > 40.0f && fw > 0.4f)
            for (j = 0; j < 2; j++) {
                f32 u = fractf((f32)j * 0.618f + (f32)i * 0.37f), a = c + 0.055f * (u - 0.5f), r = R * (0.45f + 0.33f * fractf((f32)j * 0.381f + 0.2f));
                sd_line(CS(a) * r, SN(a) * r, z, CS(a) * (r - 7.0f), SN(a) * (r - 7.0f), z, 1.6f, 0.7f);
            }
    }
}

/* a round slice: T thick, its middle at z0. The rind between the two faces, then the face that looks here */
static APART void lem_slice(f32 R, f32 z0, f32 T)
{
    enum { N = 32 };
    P2 f[N], b[N], *o;
    uint32_t v = 0;
    int i, front;
    for (i = 0; i < N; i++) {
        f32 c = CS((f32)i / (f32)N) * R, s = SN((f32)i / (f32)N) * R;
        f[i] = sd_pt(c, s, z0 + T * 0.5f);
        b[i] = sd_pt(c, s, z0 - T * 0.5f);
    }
    g_mode(G_PAINT);
    for (i = 0; i < N; i++) {
        int j = (i + 1) & (N - 1);
        if (sd_area(f[i], b[i], b[j]) < 0.0f) {
            v |= 1u << i;
            sd_quad(f[i], b[i], b[j], f[j], 0.5f);
        }
    }
    front = sd_area(f[0], f[N / 3], f[2 * N / 3]) < 0.0f;
    o = front ? b : f;
    for (i = 0; i < N; i++) {
        int j = (i + 1) & (N - 1), h = (i + N - 1) & (N - 1);
        if (v >> i & 1u) {
            f32 dx = b[i].x - f[i].x, dy = b[i].y - f[i].y, k = 0.3f + 0.1f * (f32)(i * 7 % 5);
            g_line(o[i].x, o[i].y, o[j].x, o[j].y, 3.0f, 1.0f);
            if ((i & 1) && dx * dx + dy * dy > 16.0f)
                g_disc(f[i].x + dx * k, f[i].y + dy * k, 1.2f, 0.0f);   /* its pores */
        }
        if ((v >> i ^ v >> h) & 1u)
            g_line(f[i].x, f[i].y, b[i].x, b[i].y, 3.0f, 1.0f);
    }
    g_mode(G_MAX);
    lem_face(R, z0 + (front ? 0.5f : -0.5f) * T);
}

/* half a lemon: its cut face at zc, and the skin behind it down to the nipple */
#define DN 18
#define DM 8
static APART void dome_ring(f32 R, f32 L, f32 zc, int m, P2 *o)
{
    static const f32 E[3][2] = {{0.27f, 1.03f}, {0.18f, 1.20f}, {0.05f, 1.27f}};
    f32 w = (f32)m * 0.15f, r = m <= 5 ? R * sqrtfx(1.0f - w * w * 1.44f) : R * E[m - 6][0], z = zc - L * (m <= 5 ? w * 1.2f : E[m - 6][1]);
    int i;
    for (i = 0; i < DN; i++)
        o[i] = sd_pt(r * CS((f32)i / (f32)DN), r * SN((f32)i / (f32)DN), z);
}
static APART void lem_half(f32 R, f32 L, f32 zc)
{
    P2 g[DM + 1][DN];
    uint32_t v[DM];
    int m, i, k;
    for (m = 0; m <= DM; m++)
        dome_ring(R, L, zc, m, g[m]);
    g_mode(G_PAINT);
    for (m = 0; m < DM; m++) {
        v[m] = 0;
        for (i = 0; i < DN; i++) {
            int j = i + 1 < DN ? i + 1 : 0;
            P2 p[4];
            f32 q[8], mx, my;
            if (sd_area(g[m][i], g[m + 1][i], g[m + 1][j]) + sd_area(g[m][i], g[m + 1][j], g[m][j]) >= 0.0f)
                continue;
            v[m] |= 1u << i;
            p[0] = g[m][i]; p[1] = g[m + 1][i]; p[2] = g[m + 1][j]; p[3] = g[m][j];
            mx = (p[0].x + p[1].x + p[2].x + p[3].x) * 0.25f;
            my = (p[0].y + p[1].y + p[2].y + p[3].y) * 0.25f;
            for (k = 0; k < 4; k++) {            /* (a little over its edge, so no seam shows) */
                f32 dx = p[k].x - mx, dy = p[k].y - my, l = 0.9f / (sqrtfx(dx * dx + dy * dy) + 0.01f);
                q[2 * k] = p[k].x + dx * l;
                q[2 * k + 1] = p[k].y + dy * l;
            }
            g_fill(q, 4, 0.21f + 0.176f * maxf(0.0f, SN(((f32)i + 0.5f) * (1.0f / (f32)DN))) + (m > 5 ? 0.12f : 0.0f));
        }
    }
    for (m = 0; m < DM; m++)
        for (i = 0; i < DN; i++) {
            int j = i + 1 < DN ? i + 1 : 0, h = i ? i - 1 : DN - 1;
            if (!(v[m] >> i & 1u))
                continue;
            if (!(v[m] >> j & 1u))
                g_line(g[m][j].x, g[m][j].y, g[m + 1][j].x, g[m + 1][j].y, 2.6f, 1.0f);
            if (!(v[m] >> h & 1u))
                g_line(g[m][i].x, g[m][i].y, g[m + 1][i].x, g[m + 1][i].y, 2.6f, 1.0f);
            if (m + 1 < DM && !(v[m + 1] >> i & 1u))
                g_line(g[m + 1][i].x, g[m + 1][i].y, g[m + 1][j].x, g[m + 1][j].y, 2.6f, 1.0f);
            if (!m || !(v[m - 1] >> i & 1u))
                g_line(g[m][i].x, g[m][i].y, g[m][j].x, g[m][j].y, m ? 2.6f : 3.4f, 1.0f);
            if (m < 5 && ((i * 5 + m * 3) & 3) < 2 && absf(sd_area(g[m][i], g[m + 1][i], g[m + 1][j])) > 45.0f)
                g_disc((g[m][i].x + g[m + 1][j].x) * 0.5f, (g[m][i].y + g[m + 1][j].y) * 0.5f, 1.2f, 0.85f);
        }
    g_mode(G_MAX);
    if (sd_area(sd_pt(R, 0.0f, zc), sd_pt(-R * 0.5f, R * 0.87f, zc), sd_pt(-R * 0.5f, -R * 0.87f, zc)) < 0.0f)
        lem_face(R, zc);
}

/* ---- what goes round it ---- */
static APART void ice(f32 s)
{
    static const uint8_t F[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    P2 p[8];
    f32 q[8];
    int i, f;
    for (i = 0; i < 8; i++)
        p[i] = sd_pt(i & 1 ? s : -s, i & 2 ? s : -s, i & 4 ? s : -s);
    for (f = 0; f < 6; f++) {
        P2 a = p[F[f][0]], b = p[F[f][1]], c = p[F[f][2]], d = p[F[f][3]];
        f32 mx = (a.x + c.x) * 0.5f, my = (a.y + c.y) * 0.5f;
        if (sd_area(a, b, c) >= 0.0f)
            continue;
        g_mode(G_PAINT);
        sd_quad(a, b, c, d, 0.10f + 0.05f * (f32)(f >> 1));
        g_mode(G_MAX);
        q[0] = a.x; q[1] = a.y; q[2] = b.x; q[3] = b.y; q[4] = c.x; q[5] = c.y; q[6] = d.x; q[7] = d.y;
        g_poly(q, 4, 1, 1.9f, 1.0f);
        g_line(a.x + (mx - a.x) * 0.35f, a.y + (my - a.y) * 0.35f, b.x + (mx - b.x) * 0.35f, b.y + (my - b.y) * 0.35f, 1.2f, 0.55f);
    }
}

static APART void ball(f32 r, f32 sp, f32 l)
{
    P2 p = sd_pt(0.0f, 0.0f, 0.0f), o = p;
    f32 k = sd.foc / (sd.foc - sd.t[2]), R = r * k, b0 = CS(sp), s0 = SN(sp);
    int i, had = 0;
    g_mode(G_PAINT);
    g_disc(p.x, p.y, R, 0.12f + 0.6f * l);
    g_mode(G_MAX);
    g_ring(p.x, p.y, R, 2.0f, 1.0f);
    for (i = 0; i <= 12; i++) {                  /* one seam round it, the half that looks here */
        f32 c = CS((f32)i * (1.0f / 12.0f)), s = SN((f32)i * (1.0f / 12.0f)), x = r * c * b0, y = r * s, z = r * c * s0;
        P2 q = sd_pt(x, y, z);
        int near = sd.m[2][0] * x + sd.m[2][1] * y + sd.m[2][2] * z > 0.0f;
        if (had && near)
            g_line(o.x, o.y, q.x, q.y, 1.2f, 0.6f);
        o = q;
        had = near;
    }
    g_disc(p.x - R * 0.35f, p.y - R * 0.4f, R * 0.16f, 1.0f);
}

static APART void star(f32 r, f32 l)
{
    P2 p[10], c = sd_pt(0.0f, 0.0f, sd.m[2][2] > 0.0f ? r * 0.35f : -r * 0.35f);
    int i;
    for (i = 0; i < 10; i++) {
        f32 a = (f32)i * 0.1f + 0.25f, q = i & 1 ? r * 0.45f : r;
        p[i] = sd_pt(CS(a) * q, SN(a) * q, 0.0f);
    }
    g_mode(G_PAINT);
    for (i = 0; i < 10; i++) {
        P2 b = p[i < 9 ? i + 1 : 0];
        f32 q[6];
        q[0] = p[i].x; q[1] = p[i].y; q[2] = b.x; q[3] = b.y; q[4] = c.x; q[5] = c.y;
        g_fill(q, 3, (i & 1 ? 0.22f : 0.5f) + 0.4f * l);
    }
    g_mode(G_MAX);
    for (i = 0; i < 10; i++) {
        P2 b = p[i < 9 ? i + 1 : 0];
        g_line(p[i].x, p[i].y, b.x, b.y, 1.7f, 1.0f);
        if (!(i & 1))
            g_line(p[i].x, p[i].y, c.x, c.y, 1.0f, 0.7f);
    }
}

/* ---- the drops ---- */
static APART void drip(uint32_t *rng, f32 x, f32 y, f32 vx, f32 vy, f32 r, int s)
{
    int i;
    for (i = 0; i < NDROP; i++)
        if (!drop[i].st) {
            Drop *d = &drop[i];
            d->x = x; d->y = y; d->vx = vx; d->vy = vy; d->r = r; d->t = 0.0f;
            d->q = rng_f(rng);
            d->st = (uint8_t)s;
            return;
        }
}

static APART void splash(const Drop *d, f32 big)
{
    f32 u = d->t / (0.5f * big), a = 1.0f - sat(u), w = 5.0f + 23.0f * big * (1.0f - (1.0f - u) * (1.0f - u)), h = 78.0f * u * (1.0f - u);
    if (a <= 0.0f)
        return;
    g_ellipse(d->x, 228.0f, w, w * 0.24f, 2.0f, a);
    g_disc(d->x - 11.0f * u - 2.0f, 226.0f - h, 1.8f * big, a);
    g_disc(d->x + 13.0f * u + 2.0f, 226.0f - h * 0.7f, 1.5f * big, a);
}

static APART void draw_drops(int v, uint32_t *rng, f32 dt)
{
    int i, j;
    for (i = 0; i < NDROP; i++) {
        Drop *d = &drop[i];
        if (!d->st)
            continue;
        d->t += dt;
        if (d->x < -30.0f || d->x > 270.0f || d->t > 12.0f) {
            d->st = 0;
            continue;
        }
        switch (v) {
        case SQUARE:                             /* ice: it tumbles, and breaks in two where it lands */
            d->vy += 560.0f * dt;
            d->y += d->vy * dt;
            d->x += d->vx * dt;
            sd_free(d->q + d->t * 0.8f, d->q + d->t * 1.1f, d->x, d->y);
            ice(d->r);
            if (d->y > 222.0f) {
                f32 x = d->x, r = d->r * 0.6f, vy = d->vy;
                d->st = 0;
                if (d->r > 4.0f) {
                    drip(rng, x, 220.0f, -40.0f - 30.0f * rng_f(rng), -vy * 0.38f, r, 2);
                    drip(rng, x, 220.0f, 40.0f + 30.0f * rng_f(rng), -vy * 0.45f, r, 2);
                }
            }
            break;
        case GLIDE: {                            /* a shooting star */
            f32 r = d->r * (1.3f + 0.5f * SN(d->t * 3.5f)), s = r * 0.42f;
            d->vy += 240.0f * dt;
            d->x += d->vx * dt;
            d->y += d->vy * dt;
            g_beam(d->x - d->vx * 0.16f, d->y - d->vy * 0.16f, d->x, d->y, 0.4f, d->r, 0.1f, 0.9f, 0.0f);
            g_line(d->x - r * 1.2f, d->y, d->x + r * 1.2f, d->y, 1.3f, 1.0f);
            g_line(d->x, d->y - r * 1.2f, d->x, d->y + r * 1.2f, 1.3f, 1.0f);
            g_line(d->x - s, d->y - s, d->x + s, d->y + s, 1.3f, 1.0f);
            g_line(d->x - s, d->y + s, d->x + s, d->y - s, 1.3f, 1.0f);
            if (d->y > 240.0f)
                d->st = 0;
            break;
        }
        case RUBBER: {                           /* it bounces, a little less each time */
            f32 s = 0.0f;
            d->vy += 700.0f * dt;
            d->y += d->vy * dt;
            d->x += d->vx * dt;
            if (d->y > 222.0f && d->vy > 0.0f) {
                if (d->vy < 105.0f)
                    d->st = 0;
                d->vy *= -0.66f;
                d->y = 222.0f;
                d->r *= 0.9f;
                d->q = 2.0f;                     /* (2 and down: how flat it is) */
            } else if (d->q > 1.0f) {
                s = (d->q - 1.0f) * 0.7f;
                d->q -= dt * 8.0f;
            }
            g_ellipse(d->x, d->y + s * 3.0f, d->r * (1.0f + s), d->r * (1.0f - s * 0.7f) * (1.0f + minf(0.5f, absf(d->vy) * 0.001f)), 0.0f, 1.0f);
            break;
        }
        case BUBBLE: {                           /* it rises, and bursts at the top */
            f32 x = d->x + 5.0f * SN(d->t * 0.48f + d->q);
            if (d->st == 2) {
                d->vy -= 30.0f * dt;
                d->y += d->vy * dt;
                g_ring(x, d->y, d->r, 1.6f, 1.0f);
                g_disc(x - d->r * 0.35f, d->y - d->r * 0.35f, maxf(0.8f, d->r * 0.18f), 1.0f);
                if (d->y < 12.0f + d->q * 36.0f) {
                    d->st = 3;
                    d->t = 0.0f;
                }
            } else {
                f32 u = d->t / 0.18f;
                if (u >= 1.0f) {
                    d->st = 0;
                    break;
                }
                for (j = 0; j < 6; j++) {
                    f32 c = CS((f32)j * (1.0f / 6.0f)) * d->r, s = SN((f32)j * (1.0f / 6.0f)) * d->r;
                    g_line(x + c * (1.0f + u * 0.4f), d->y + s * (1.0f + u * 0.4f), x + c * (1.3f + u), d->y + s * (1.3f + u), 1.5f, 1.0f - u);
                }
            }
            break;
        }
        case DEEP:                               /* syrup: its thread gets longer and longer */
            if (d->st == 1) {
                f32 l, y, th;
                d->vy = minf(d->vy + 70.0f * dt, 90.0f);
                l = d->t * d->vy * 0.75f;
                y = d->y + l;
                th = maxf(1.1f, d->r * (1.1f - l * (1.0f / 130.0f)));
                g_beam(d->x, d->y - 2.0f, d->x, y, d->r * 1.7f, th, 1.0f, 1.0f, 0.0f);
                g_beam(d->x, y - 12.0f, d->x, y, th, d->r * 1.8f, 1.0f, 1.0f, 0.0f);
                g_disc(d->x, y, d->r, 1.0f);
                if (y > 222.0f) {
                    d->st = 3;
                    d->t = 0.0f;
                }
            } else {
                f32 u = d->t / 1.1f, w = d->r * 3.0f * (1.0f - u) + 4.0f;
                if (u >= 1.0f) {
                    d->st = 0;
                    break;
                }
                if (u < 0.4f)
                    g_line(d->x, d->y + 150.0f * u, d->x, 226.0f, 1.3f * (1.0f - u * 2.0f), 1.0f);
                splash(d, 1.5f);
                g_ellipse(d->x, 227.0f, w, w * 0.25f, 0.0f, 0.9f * (1.0f - u));
            }
            break;
        default:                                 /* juice: it gathers, hangs, falls and splashes */
            if (d->st == 1) {
                f32 u = d->t * 2.0f, y = d->y + 10.0f * u * u;
                g_beam(d->x, d->y - 1.0f, d->x, y, d->r * (1.5f - 0.9f * sat(u)), d->r * 1.4f * sat(u * 1.6f), 1.0f, 1.0f, 0.0f);
                g_disc(d->x, y, d->r * sat(u * 1.5f), 1.0f);
                if (u >= 1.0f) {
                    d->st = 2;
                    d->y = y;
                    d->vy = 20.0f;
                }
            } else if (d->st == 2) {
                f32 sp, tl;
                d->vy += 620.0f * dt;
                d->y += d->vy * dt;
                d->x += d->vx * dt;
                sp = sqrtfx(d->vx * d->vx + d->vy * d->vy) + 1.0f;
                tl = minf(26.0f, 4.0f + sp * 0.055f) / sp;
                g_beam(d->x - d->vx * tl, d->y - d->vy * tl, d->x, d->y, 0.6f, d->r * 1.7f, 0.5f, 1.0f, 0.0f);
                g_disc(d->x, d->y, d->r, 1.0f);
                if (d->y > 226.0f) {
                    d->st = 3;
                    d->t = 0.0f;
                }
            } else {
                splash(d, 1.0f);
                if (d->t > 0.5f)
                    d->st = 0;
            }
        }
    }
}

/* ---- the broken picture ----
 * Blocks of the last picture kept, each pushed along by a motion that is no longer its own: read back from what
 * the panel has (h1_panel), so what a block showed smears on until the break is over. */
static APART void mosh_go(uint32_t *rng, int n, f32 life)
{
    int i, bx = (int)(rng_f(rng) * 9.0f) - 4, by = (int)(rng_f(rng) * 7.0f) - 2;
    mosh_n = imin(n, NMOSH);
    mosh_t = life;
    tear_t = 0.08f;
    for (i = 0; i < mosh_n; i++) {
        int w = imin(16 << (int)(rng_f(rng) * 2.3f), 48), h = 8 << (int)(rng_f(rng) * 2.2f);
        mosh[i].w = (uint8_t)w;
        mosh[i].h = (uint8_t)h;
        mosh[i].x = (int16_t)((int)(rng_f(rng) * (f32)(240 - w)) & ~7);
        mosh[i].y = (int16_t)(20 + ((int)(rng_f(rng) * (f32)(190 - h)) & ~7));
        mosh[i].mx = (int8_t)(bx + (int)(rng_f(rng) * 5.0f) - 2);
        mosh[i].my = (int8_t)(by + (int)(rng_f(rng) * 3.0f) - 1);
    }
}

static void mosh_draw(uint32_t *rng, f32 dt)
{
    const uint8_t *was = h1_panel();
    int i, x, y;
    if (mosh_t > 0.0f) {
        mosh_t -= dt;
        for (i = 0; i < mosh_n; i++) {
            int x0 = imax(mosh[i].x, mosh[i].mx), x1 = imin(mosh[i].x + mosh[i].w, 240 + imin(mosh[i].mx, 0));
            G_POLL();
            for (y = mosh[i].y; y < mosh[i].y + mosh[i].h; y++) {
                int sy = y - mosh[i].my;
                uint8_t *d = &g_fb[y * FB_W];
                const uint8_t *s = &was[sy * FB_W - mosh[i].mx];
                if (y > 239 || sy < 0 || sy > 239)
                    continue;
                for (x = x0; x < x1; x++)
                    d[x] = s[x];
            }
        }
    }
    if (tear_t > 0.0f) {                         /* and three bands torn aside, for a moment */
        tear_t -= dt;
        for (i = 0; i < 3; i++) {
            int y0 = 24 + (int)(rng_f(rng) * 180.0f), y1 = imin(y0 + 5 + (int)(rng_f(rng) * 14.0f), 239), d = (int)(rng_s(rng) * 30.0f);
            for (y = y0; y < y1; y++) {
                uint8_t *r = &g_fb[y * FB_W];
                if (d >= 0) {
                    for (x = 239; x >= d; x--) r[x] = r[x - d];
                    for (; x >= 0; x--) r[x] = 0;
                } else {
                    for (x = 0; x < 240 + d; x++) r[x] = r[x - d];
                    for (; x < 240; x++) r[x] = 0;
                }
            }
        }
    }
}

/* ---- the scene ---- */
static APART void scene(int v)
{
    struct { f32 z; uint8_t t, i; } it[8], w;
    f32 ox[6], oy[6], oz[6], R = v == SCREAM ? 52.0f : v == CLASSIC ? 74.0f : v == TWIN ? 46.0f : 56.0f, gap = 34.0f + 70.0f * opn;
    int n = 0, m = v == SQUARE ? 5 : v == BUBBLE || v == GLIDE ? 6 : 0, i, k;
    sd_cam(yaw, 0.027f + px, rl, 520.0f, 120.0f, v == DEEP ? 98.0f : 104.0f);
    for (i = 0; i < m; i++) {
        f32 a = (f32)i / (f32)m, r = (v == BUBBLE ? 82.0f : 84.0f) + 6.0f * orb[i];
        ox[i] = r * CS(a);
        oz[i] = r * SN(a);
        oy[i] = (v == SQUARE ? 16.0f : v == BUBBLE ? 34.0f : 26.0f) * SN(a * 2.0f + a_clk * 0.2f + (f32)i * 0.16f) + 10.0f * orb[i];
        it[n].z = sd_turn(ox[i], oy[i], oz[i]).z;
        it[n].t = 1;
        it[n++].i = (uint8_t)i;
    }
    for (i = 0; i < (v == DEEP ? 3 : v == TWIN ? 2 : 1); i++) {
        it[n].z = v == TWIN ? sd_turn(i ? -44.0f : 44.0f, 0.0f, 0.0f).z : v == DEEP ? sd_turn(0.0f, 0.0f, (f32)(i - 1) * gap).z : 0.0f;
        it[n].t = 0;
        it[n++].i = (uint8_t)i;
    }
    if (v == SCREAM)
        for (i = 0; i < NRAY; i++) {
            f32 a = spin + ((f32)i + 0.5f) * (1.0f / (f32)NRAY), r0 = R + 8.0f, r1 = r0 + (i & 1 ? 10.0f : 18.0f) + 34.0f * ray[i];
            P2 p = sd_pt(CS(a) * r0, SN(a) * r0, 0.0f), q = sd_pt(CS(a) * r1, SN(a) * r1, 0.0f);
            g_beam(p.x, p.y, q.x, q.y, 4.6f, 1.2f, 1.0f, 0.55f, 0.0f);
        }
    for (i = 1; i < n; i++)                      /* far to near */
        for (k = i; k && it[k].z < it[k - 1].z; k--) {
            w = it[k];
            it[k] = it[k - 1];
            it[k - 1] = w;
        }
    for (k = 0; k < n; k++) {
        i = it[k].i;
        if (it[k].t) {
            f32 a = a_clk * 0.13f + (f32)i * 0.16f;
            sd_obj(ox[i], oy[i], oz[i], v == BUBBLE ? 0.0f : a, v == SQUARE ? a_clk * 0.1f + (f32)i * 0.27f : 0.0f);
            if (v == SQUARE) ice(12.5f + 3.0f * orb[i]);
            else if (v == BUBBLE) ball((f32)(6 + i * 5 % 7) + 4.0f * orb[i], a_clk * 0.25f + (f32)i * 0.16f, orb[i]);
            else star((f32)(12 + i % 3 * 2) + 5.0f * orb[i], orb[i]);
            continue;
        }
        switch (v) {
        case TWIN: sd_obj(i ? -44.0f : 44.0f, 0.0f, 0.0f, i ? 0.125f : -0.125f, 0.0f); lem_slice(R, 0.0f, 11.0f); break;
        case DEEP: sd_obj(0.0f, 0.0f, 0.0f, 0.0f, 0.0f); lem_slice(i == 1 ? 62.0f : 47.0f, (f32)(i - 1) * gap, 12.0f); break;
        case GLIDE: case RUBBER:
            sd_obj(0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
            sd.s[0] = sd.s[2] = 1.0f + 0.22f * sq;
            sd.s[1] = 1.0f - 0.26f * sq;
            if (v == GLIDE) lem_half(48.0f, 58.0f, 26.0f);
            else lem_half(60.0f, 70.0f, 30.0f);
            break;
        default: sd_obj(0.0f, 0.0f, 0.0f, 0.0f, 0.0f); lem_slice(R, 0.0f, v == CLASSIC ? 16.0f : 13.0f); break;
        }
    }
    sd_home();
}

static SMALL void acid_draw(const Vis *vis)
{
    static const uint8_t UNDER[8] = {178, 158, 158, 156, 168, 148, 160, 158}, NBLOCK[8] = {14, 10, 10, 18, 8, 12, 10, 8};
    uint32_t *rng = vis->rng;
    f32 dt = vis->dt, fw, by, q;
    int v = vis->algo & 7, i, k;
    if (vis->fresh || v != a_algo) {
        for (i = 0; i < NDROP; i++) drop[i].st = 0;
        if (vis->fresh) {
            for (i = 0; i < NSEG; i++) lit[i] = 0.0f;
            for (i = 0; i < 6; i++) orb[i] = 0.0f;
            for (i = 0; i < NRAY; i++) ray[i] = 0.0f;
            yaw = 0.08f;
            px = pv = rl = rv = opn = ov = sq = sv = spin = a_clk = mosh_t = tear_t = 0.0f;
            seen_a = vis->notes;
        } else
            mosh_go(rng, NMOSH, 0.25f);          /* (one lemon breaks into the next) */
        a_algo = v;
        drip_t = 0.8f;
    }
    fw = absf(CS(yaw));                          /* how much of the face looks here */
    by = (f32)UNDER[v];
    if (vis->notes != seen_a) {                  /* a note: a kick, a segment lit, something falls, the picture breaks */
        f32 g = 0.45f + 0.75f * vis->k[2];
        seen_a = vis->notes;
        pv += (rng_f(rng) > 0.5f ? 0.51f : -0.51f) * g;
        rv += (rng_f(rng) > 0.5f ? 0.41f : -0.41f) * g;
        ov = minf(ov + 3.2f * g, 6.0f);
        sv = minf(sv + (v == RUBBER ? 15.0f : 3.0f) * g, 24.0f);
        lit[(uint32_t)(vis->last_pitch * 3.0f) % NSEG] = 1.0f;
        orb[seen_a % 6u] = 1.0f;
        for (i = 0; i < NRAY; i++)
            ray[i] = maxf(ray[i], g * (0.5f + 0.5f * rng_f(rng)));
        mosh_go(rng, NBLOCK[v], (v == RUBBER || v == BUBBLE ? 0.06f : 0.10f) + 0.30f * vis->k[3] * vis->k[3] + 0.06f);
#define RF rng_f(rng)
#define RS (rng_f(rng) - 0.5f)
        switch (v) {
        default: drip(rng, 120.0f + RS * 50.0f * fw, by, 0.0f, 0.0f, 4.4f, 1); break;
        case SQUARE: drip(rng, 70.0f + 100.0f * RF, 150.0f, 30.0f * RS, 0.0f, 8.5f, 2); break;
        case GLIDE:
            for (k = 0; k < 2; k++)
                drip(rng, 60.0f + 120.0f * RF, 150.0f, 60.0f * RS, 20.0f, 3.4f, 2);
            break;
        case SCREAM:
            for (k = 0; k < 7; k++) {
                q = ((f32)k + RF) * (1.0f / 7.0f);
                drip(rng, 120.0f + CS(q) * 56.0f * fw, 104.0f + SN(q) * 56.0f, CS(q) * 190.0f * (fw * 0.7f + 0.3f), SN(q) * 190.0f - 70.0f, 2.0f + 1.6f * RF, 2);
            }
            break;
        case RUBBER: drip(rng, 100.0f + 40.0f * RF, by, 50.0f * RS, 0.0f, 6.0f, 2); break;
        case TWIN: drip(rng, 76.0f, by, 0.0f, 0.0f, 3.8f, 1); drip(rng, 164.0f, by, 0.0f, 0.0f, 3.8f, 1); break;
        case DEEP: drip(rng, 120.0f + RS * 70.0f * (1.0f - fw * 0.5f), by, 0.0f, 10.0f, 4.6f, 1); break;
        case BUBBLE:
            for (k = 0; k < 3; k++)
                drip(rng, 40.0f + 160.0f * RF, 232.0f + 10.0f * RF, 0.0f, -40.0f - 30.0f * RF, 3.0f + 6.0f * RF, 2);
            break;
        }
    }
    drip_t -= dt;                                /* and now and then one of its own accord */
    if (drip_t <= 0.0f) {
        drip_t = 1.1f + 1.2f * RF;
        switch (v) {
        case CLASSIC: case SCREAM: drip(rng, 120.0f + RS * 40.0f * fw, by, 0.0f, 0.0f, 3.1f, 1); break;
        case SQUARE: drip(rng, 120.0f, 166.0f, 0.0f, 0.0f, 6.0f, 2); break;
        case BUBBLE: drip(rng, 50.0f + 140.0f * RF, 240.0f, 0.0f, -45.0f, 4.0f + 3.0f * RF, 2); break;
        default: break;
        }
    }
    q = exp2fx(-3.14f * dt);
    for (i = 0; i < NSEG; i++) lit[i] *= q;
    for (i = 0; i < 6; i++) orb[i] *= q;
    q = exp2fx(-4.56f * dt);
    for (i = 0; i < NRAY; i++) ray[i] *= q;
    a_clk += dt;
    if (a_clk > 1000.0f) a_clk -= 1000.0f;
    yaw = fractf(yaw + dt * 0.2f);               /* an even turn: once round in five seconds */
    spin = fractf(spin + dt * 0.032f);
    spring_z(&px, &pv, 0.0f, 7.4f, 0.40f, dt);
    spring_z(&rl, &rv, 0.0f, 7.4f, 0.40f, dt);
    spring_z(&opn, &ov, 0.0f, 7.7f, 0.45f, dt);
    spring_z(&sq, &sv, 0.0f, 16.0f, 0.28f, dt);
    px = clampf(px, -0.1f, 0.1f);
    rl = clampf(rl, -0.1f, 0.1f);
    sq = clampf(sq, -1.0f, 1.0f);
    if (v != BUBBLE) draw_drops(v, rng, dt);
    scene(v);
    if (v == BUBBLE) draw_drops(v, rng, dt);
    mosh_draw(rng, dt);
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

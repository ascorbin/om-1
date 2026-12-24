/* OM-1 - small solid things: see solid.h. */
#include "solid.h"

Solid sd;

static SMALL void mul(f32 o[3][3], f32 a[3][3], f32 b[3][3])
{
    f32 r[3][3];
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            o[i][j] = r[i][j];
}
/* a turn by `a` that mixes axis i into axis j */
static SMALL void rot(f32 m[3][3], int i, int j, f32 a)
{
    f32 c = CS(a), s = SN(a);
    int k, l;
    for (k = 0; k < 3; k++)
        for (l = 0; l < 3; l++)
            m[k][l] = k == l ? 1.0f : 0.0f;
    m[i][i] = m[j][j] = c;
    m[i][j] = -s;
    m[j][i] = s;
}

SMALL void sd_home(void)
{
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++)
            sd.m[i][j] = sd.c[i][j];
        sd.t[i] = 0.0f;
        sd.s[i] = 1.0f;
    }
    sd.yo = 0.0f;
}

SMALL void sd_cam(f32 yaw, f32 pitch, f32 roll, f32 foc, f32 cx, f32 cy)
{
    f32 a[3][3];
    rot(sd.c, 2, 0, yaw);
    rot(a, 1, 2, pitch);
    mul(sd.c, a, sd.c);
    rot(a, 0, 1, roll);
    mul(sd.c, a, sd.c);
    sd.foc = foc;
    sd.cx = cx;
    sd.cy = cy;
    sd_home();
}

SMALL V3 sd_turn(f32 x, f32 y, f32 z)
{
    V3 r;
    r.x = sd.c[0][0] * x + sd.c[0][1] * y + sd.c[0][2] * z;
    r.y = sd.c[1][0] * x + sd.c[1][1] * y + sd.c[1][2] * z;
    r.z = sd.c[2][0] * x + sd.c[2][1] * y + sd.c[2][2] * z;
    return r;
}

static SMALL void spin(f32 o[3][3], f32 a, f32 b)
{
    f32 q[3][3];
    rot(o, 2, 0, a);
    rot(q, 1, 2, b);
    mul(o, o, q);
}

SMALL void sd_obj(f32 x, f32 y, f32 z, f32 a, f32 b)
{
    f32 p[3][3];
    V3 t = sd_turn(x, y, z);
    sd.t[0] = t.x;
    sd.t[1] = t.y;
    sd.t[2] = t.z;
    spin(p, a, b);
    mul(sd.m, sd.c, p);
}

SMALL void sd_free(f32 a, f32 b, f32 cx, f32 cy)
{
    sd_home();
    spin(sd.m, a, b);
    sd.cx = cx;
    sd.cy = cy;
}

P2 sd_pt(f32 x, f32 y, f32 z)
{
    f32 k, X, Y;
    P2 p;
    x *= sd.s[0];
    y = (y + sd.yo) * sd.s[1];
    z *= sd.s[2];
    X = sd.m[0][0] * x + sd.m[0][1] * y + sd.m[0][2] * z + sd.t[0];
    Y = sd.m[1][0] * x + sd.m[1][1] * y + sd.m[1][2] * z + sd.t[1];
    k = sd.foc / (sd.foc - (sd.m[2][0] * x + sd.m[2][1] * y + sd.m[2][2] * z + sd.t[2]));
    p.x = sd.cx + X * k;
    p.y = sd.cy - Y * k;
    return p;
}

/* a fan of pieces g_fill takes (eight corners each), their seams closed with a line */
SMALL void sd_fill(const f32 *q, int n, f32 a)
{
    f32 k[16];
    int i = 1, j, m;
    if (n <= 8) {
        g_fill(q, n, a);
        return;
    }
    while (i < n - 1) {
        k[0] = q[0];
        k[1] = q[1];
        for (m = 1, j = i; j < n && m < 8; j++, m++) {
            k[2 * m] = q[2 * j];
            k[2 * m + 1] = q[2 * j + 1];
        }
        g_fill(k, m, a);
        if (j < n)
            g_line(q[0], q[1], q[2 * j - 2], q[2 * j - 1], 1.4f, a);
        i = j - 1;
    }
}

SMALL void sd_quad(P2 a, P2 b, P2 c, P2 d, f32 a1)
{
    f32 q[8];
    q[0] = a.x; q[1] = a.y; q[2] = b.x; q[3] = b.y; q[4] = c.x; q[5] = c.y; q[6] = d.x; q[7] = d.y;
    g_fill(q, 4, a1);
}

SMALL void sd_rrect(f32 cx, f32 cz, f32 w, f32 h, f32 r, int seg)
{
    int c, i;
    sd.np = 0;
    for (c = 0; c < 4; c++)
        for (i = 0; i <= seg; i++) {
            f32 a = ((f32)c + (f32)i / (f32)seg) * 0.25f;
            sd.qx[sd.np] = cx + (c == 0 || c == 3 ? 1.0f : -1.0f) * (w * 0.5f - r) + CS(a) * r;
            sd.qz[sd.np++] = cz + (c < 2 ? 1.0f : -1.0f) * (h * 0.5f - r) + SN(a) * r;
        }
}

SMALL void sd_circ(f32 cx, f32 cz, f32 r, int n)
{
    int i;
    sd.np = n;
    for (i = 0; i < n; i++) {
        f32 a = (f32)i / (f32)n;
        sd.qx[i] = cx + r * CS(a);
        sd.qz[i] = cz + r * SN(a);
    }
}

SMALL void sd_loop(f32 y, f32 lw, f32 a)
{
    f32 q[80];
    int i;
    for (i = 0; i < sd.np; i++) {
        P2 p = sd_pt(sd.qx[i], y, sd.qz[i]);
        q[2 * i] = p.x;
        q[2 * i + 1] = p.y;
    }
    g_poly(q, sd.np, 1, lw, a);
}

SMALL void sd_ext(f32 y0, f32 y1, f32 side, f32 top, f32 lw, f32 a)
{
    f32 q[80];
    P2 *t = (P2 *)q, b[40];
    uint8_t f[40];
    int i, n = sd.np;
    for (i = 0; i < n; i++)
        t[i] = sd_pt(sd.qx[i], y1, sd.qz[i]);
    g_mode(G_PAINT);
    if (y1 - y0 > 0.01f) {
        for (i = 0; i < n; i++)
            b[i] = sd_pt(sd.qx[i], y0, sd.qz[i]);
        for (i = 0; i < n; i++) {
            int j = i + 1 < n ? i + 1 : 0;
            f[i] = sd_area(t[i], b[i], b[j]) > 0.0f;
            if (f[i])
                sd_quad(t[i], b[i], b[j], t[j], side);
        }
        if (a > 0.0f)
            for (i = 0; i < n; i++) {
                int j = i + 1 < n ? i + 1 : 0, h = i ? i - 1 : n - 1;
                if (f[i])
                    g_line(b[i].x, b[i].y, b[j].x, b[j].y, lw, a);
                if (f[i] != f[h])
                    g_line(t[i].x, t[i].y, b[i].x, b[i].y, lw, a);
            }
    }
    sd_fill(q, n, top);
    if (a > 0.0f)
        g_poly(q, n, 1, lw, a);
    g_mode(G_MAX);
}

SMALL void sd_line(f32 x0, f32 y0, f32 z0, f32 x1, f32 y1, f32 z1, f32 w, f32 a)
{
    P2 p = sd_pt(x0, y0, z0), q = sd_pt(x1, y1, z1);
    g_line(p.x, p.y, q.x, q.y, w, a);
}

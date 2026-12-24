/* OM-1 - small solid things for ORIG's and ACID's pictures: a camera, one object in it, and prisms, lines and
 * filled outlines drawn through it. Main loop only (the drawing); one set of state, set up anew every frame. */
#pragma once
#include "internal.h"
#include "gfx.h"

typedef struct V3 { f32 x, y, z; } V3;
typedef struct P2 { f32 x, y; } P2;
typedef struct Solid {
    f32 c[3][3];                 /* the scene's turn */
    f32 m[3][3], t[3];           /* the object's turn in it, and where it stands */
    f32 s[3], yo;                /* its stretch, and how far it is lifted */
    f32 foc, cx, cy;
    int np;                      /* the outline ext() pulls up: x and z */
    f32 qx[40], qz[40];
} Solid;
extern Solid sd;

#define SN(turns) sin_turns(turns)
#define CS(turns) cos_turns(turns)

void sd_cam(f32 yaw, f32 pitch, f32 roll, f32 foc, f32 cx, f32 cy);     /* angles in turns */
void sd_obj(f32 x, f32 y, f32 z, f32 a, f32 b);                         /* turned by a about y, then b about x */
void sd_home(void);                                                     /* the scene itself is the object again */
void sd_free(f32 a, f32 b, f32 cx, f32 cy);                             /* an object of its own, away from the scene */
V3 sd_turn(f32 x, f32 y, f32 z);                                        /* a point of the scene, turned */
P2 sd_pt(f32 x, f32 y, f32 z);                                          /* a point of the object, on the screen */
static inline f32 sd_area(P2 a, P2 b, P2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
void sd_fill(const f32 *q, int n, f32 a);                               /* g_fill for any number of corners */
void sd_quad(P2 a, P2 b, P2 c, P2 d, f32 a1);
void sd_rrect(f32 cx, f32 cz, f32 w, f32 h, f32 r, int seg);            /* outlines for sd_ext, up to 40 corners */
void sd_circ(f32 cx, f32 cz, f32 r, int n);
void sd_ext(f32 y0, f32 y1, f32 side, f32 top, f32 lw, f32 a);          /* the outline pulled from y0 up to y1 */
void sd_loop(f32 y, f32 lw, f32 a);                                     /* the outline alone, at y */
void sd_line(f32 x0, f32 y0, f32 z0, f32 x1, f32 y1, f32 z1, f32 w, f32 a);
static inline f32 to_ease(f32 x, f32 to, f32 rate, f32 dt) { return to + (x - to) * exp2fx(-rate * dt); }   /* rate: halvings a second */

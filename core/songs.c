/* OM-1 - SONGS: see songs.h. The core knows which slot is in hand and which is asked for; the port keeps the records
 * (h1.h, h1_slot_*): it waits for the sound to end, writes what is in hand away if it changed, reads the other in.
 *
 *   ALGORITHM  the slot, 1 to 8 (it changes a moment after the knob stops; the first eight white keys pick at once)
 *   K1 TEMPO   K2 SWING   K3 BARS   K4 CLICK
 *   PLAY, REC  the sequencer, as everywhere. REC held, then tapped: the song is cleared
 *   SAVE       writes the song in hand to its slot now (it is written whenever the slot is left, too)
 *   EDIT held, and a white key: copies the song in hand into that slot, if it is empty, and goes there
 *
 * The picture is a cassette for the slot in hand, its reels turning as the song plays and the notes drawn on its tape,
 * and the eight of them small under it. */
#include "songs.h"
#include "gfx.h"

int songs_on;
const uint8_t SONG_INK[3] = {255, 92, 64};
const uint8_t SONG_KEY[NSLOTS] = {0, 2, 4, 6, 7, 9, 11, 12};
static const char *const O_BARS8[] = {"1", "2", "4", "8", "16", "32", "64", "128"};
static const char *const O_CLK[] = {"REC", "ON", "OFF"};
const ParamDef song_params[4] = {{"TEMPO", PK_INT, 240, 40, 0, 0}, {"SWING", PK_PCT, 100, 0, 0, 0},
                                 {"BARS", PK_ENUM, 7, 0, 0, O_BARS8}, {"CLICK", PK_ENUM, 2, 0, 0, O_CLK}};
uint8_t *song_value(int i) { return i < 2 ? &st.glo[i] : &st.seq[i == 2 ? 1 : 5]; }

static uint8_t meta[NSLOTS][H1_SLOT_META];       /* what the port found in each (h1_slot_told); [0] 0: empty */
static uint8_t live[H1_SLOT_META];               /* the same of the song in hand, as it is now */
static uint32_t live_gen = 0xFFFFFFFFu;
static int live_wait;
static int want;                                 /* the slot turned to */
static f32 rest;                                 /* seconds the knob has stood on it */
enum { ASK_NONE, ASK_GO, ASK_COPY, ASK_SAVE };
static int ask, again, clearing;                 /* again: it was playing, so the next one plays */
static f32 slide, slidev, reel, ask_t;

SMALL void songs_init(void)
{
    want = song_slot;
    ask = again = clearing = 0;
    live_gen = 0xFFFFFFFFu;
    slide = slidev = 0.0f;
}

int songs_at(void) { return want; }
int songs_busy(void) { return ask != ASK_NONE || clearing; }

static int running(void)
{
    SeqInfo q;
    eng_seq_info(&q);
    return q.playing || q.loop_state == LOOP_PLAY || q.loop_state == LOOP_DUB;
}

static APART void go(int what)
{
    if (ask || clearing)
        return;
    again = running() && what != ASK_SAVE;
    ask = what;
    ask_t = 0.0f;
    eng_post(EV_HALT, 0);
}

SMALL void songs_up(int on)
{
    if (!on && want != song_slot && !ask)        /* left while it was still being turned: that is the one */
        go(ASK_GO);
    songs_on = on;
    if (on)
        eng_post(EV_UNLATCH, 0);
}

SMALL void songs_pick(int s, int now)
{
    if (songs_busy() || s < 0 || s >= NSLOTS)
        return;
    if (s != want) {
        slide = s > want ? 1.0f : -1.0f;
        slidev = 0.0f;
    }
    want = s;
    rest = now ? 9.0f : 0.0f;
}
void songs_turn(int d) { songs_pick(((want + d) % NSLOTS + NSLOTS) % NSLOTS, 0); }

SMALL int songs_key(int key, int copy)
{
    int i;
    for (i = 0; i < NSLOTS && SONG_KEY[i] != key; i++)
        ;
    if (i >= NSLOTS || songs_busy())
        return 0;
    if (!copy)
        songs_pick(i, 1);
    else if (i == song_slot)
        ;
    else if (meta[i][0])
        h1_toast(live[0] ? "SLOT NOT EMPTY" : "NOTHING TO COPY");
    else if (!live[0])
        h1_toast("NOTHING TO COPY");
    else {
        songs_pick(i, 1);
        go(ASK_COPY);
    }
    return 1;
}

void songs_save(void)
{
    if (want == song_slot)
        go(ASK_SAVE);
}
void songs_clear(void)
{
    if (songs_busy())
        return;
    clearing = 1;
    eng_post(EV_HALT, 0);
}

/* ---- the port's side (h1.h) ---- */
int h1_slot(void) { return song_slot; }
int h1_slot_ask(int *copy)
{
    *copy = ask == ASK_COPY;
    if (eng_queued())                            /* (the engine has not stopped yet) */
        return -1;
    return ask == ASK_NONE ? -1 : ask == ASK_SAVE ? song_slot : want;
}

SMALL void h1_slot_told(int slot, const uint8_t *m)
{
    int i;
    if (slot >= 0 && slot < NSLOTS)
        for (i = 0; i < (int)H1_SLOT_META; i++)
            meta[slot][i] = m ? m[i] : 0;
}

SMALL void h1_slot_done(int ok)
{
    int saved = ask == ASK_SAVE, copied = ask == ASK_COPY;
    ask = ASK_NONE;
    if (!ok) {
        want = song_slot;
        h1_toast("NOT SAVED");
    } else if (saved || copied)
        h1_toast(saved ? "SONG SAVED" : "SONG COPIED");
    live_gen = 0xFFFFFFFFu;
    if (again && ok)
        eng_post(EV_PLAY, 0);
    again = 0;
}

/* what there is to say of the song in hand: [0] 1 it holds something, [1] tempo, [2] BARS, [3] METER, [4] LOOP or
 * STEP, [5..6] how many notes, [8..23] how many of them in each sixteenth of it, 0..255 of the fullest */
SMALL void h1_slot_meta(uint8_t m[H1_SLOT_META])
{
    uint16_t n[16];
    int i, most = 1, all = eng_song_shape(n);
    for (i = 0; i < (int)H1_SLOT_META; i++)
        m[i] = 0;
    m[0] = all > 0;
    m[1] = st.glo[0];
    m[2] = st.seq[1];
    m[3] = st.seq[2];
    m[4] = st.seq[0];
    m[5] = (uint8_t)all;
    m[6] = (uint8_t)(all >> 8);
    for (i = 0; i < 16; i++)
        most = imax(most, n[i]);
    for (i = 0; i < 16; i++)
        m[8 + i] = (uint8_t)(n[i] * 255 / most);
}

SMALL void songs_frame(f32 dt)
{
    if (clearing) {
        SeqInfo q;
        eng_seq_info(&q);
        if (eng_loop_quiet() && !q.playing && !eng_queued()) {
            song_blank();
            clearing = 0;
            live_gen = 0xFFFFFFFFu;
            h1_toast("SONG CLEARED");
        }
    }
    if (ask && (ask_t += dt) > 20.0f)            /* (no port that keeps songs, or one that has lost its way) */
        h1_slot_done(0);
    if (!songs_on)
        return;
    rest += dt;
    if (want != song_slot && rest > 0.55f && !ask)
        go(ASK_GO);
    if (++live_wait >= 12 || live_gen == 0xFFFFFFFFu) {
        live_wait = 0;
        live_gen = 0;
        h1_slot_meta(live);
    }
}

uint32_t songs_leds(int blink)
{
    uint32_t m = 0;
    int i;
    for (i = 0; i < NSLOTS; i++)
        if (i == want ? blink : i == song_slot ? live[0] : meta[i][0])
            m |= 1u << SONG_KEY[i];
    return m;
}

/* ---- picture ---- */
static APART char *put_n(char *d, int v)
{
    char b[8];
    int n = 0;
    do {
        b[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v && n < 7);
    while (n)
        *d++ = b[--n];
    *d = 0;
    return d;
}
static APART char *put_t(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

static APART void frame(f32 x, f32 y, f32 w, f32 h, f32 r, f32 lw, f32 fill, f32 a)   /* a box with its corners cut */
{
    f32 q[16];
    q[0] = x + r; q[1] = y; q[2] = x + w - r; q[3] = y; q[4] = x + w; q[5] = y + r; q[6] = x + w; q[7] = y + h - r;
    q[8] = x + w - r; q[9] = y + h; q[10] = x + r; q[11] = y + h; q[12] = x; q[13] = y + h - r; q[14] = x; q[15] = y + r;
    g_mode(G_PAINT);
    g_fill(q, 8, fill);
    g_mode(G_MAX);
    g_poly(q, 8, 1, lw, a);
}

static APART void spool(f32 x, f32 y, f32 r, f32 full, f32 t, f32 a)
{
    int i;
    if (full > 0.0f)
        g_ring(x, y, r + 1.0f + 5.0f * full, 2.0f + 10.0f * full, 0.32f * a);   /* the tape on it */
    g_mode(G_PAINT);
    g_disc(x, y, r, 0.0f);
    g_mode(G_MAX);
    g_ring(x, y, r, 2.2f, a);
    for (i = 0; i < 6; i++) {
        f32 c = cos_turns(t + (f32)i * (1.0f / 6.0f)), s = sin_turns(t + (f32)i * (1.0f / 6.0f));
        g_line(x + c * r * 0.55f, y + s * r * 0.55f, x + c * r * 0.86f, y + s * r * 0.86f, 2.2f, a);
    }
}

static APART void cassette(const uint8_t *m, int slot, f32 dx, f32 at, int rolling)
{
    char b[24], *d;
    f32 x = 40.0f + dx, y = 9.0f, t = rolling ? at : 0.0f;
    int i;
    g_origin(dx, 0.0f);
    x -= dx;
    frame(x, y, 160.0f, 100.0f, 7.0f, 3.0f, 0.03f, 1.0f);
    frame(x + 10.0f, y + 8.0f, 140.0f, 62.0f, 5.0f, 1.4f, 0.10f, 0.8f);         /* its label */
    put_n(put_t(b, "SONG "), slot + 1);
    g_text(x + 18.0f, y + 15.0f, b, 13.0f, 2.1f, 1.0f, 0);
    if (m[0]) {
        put_t(put_n(b, m[1]), " BPM");
        g_text(x + 142.0f, y + 18.5f, b, 8.0f, 1.3f, 0.85f, 2);
    } else
        g_text(x + 142.0f, y + 18.5f, "EMPTY", 8.0f, 1.3f, 0.6f, 2);
    frame(x + 17.0f, y + 35.0f, 126.0f, 30.0f, 13.0f, 1.8f, 0.0f, 1.0f);        /* the window */
    spool(x + 35.0f, y + 50.0f, 9.0f, m[0] ? 1.0f - t : 0.0f, reel, 1.0f);
    spool(x + 125.0f, y + 50.0f, 9.0f, m[0] ? t : 0.0f, reel, 1.0f);
    for (i = 0; i < 16; i++) {                                                  /* the notes, along the tape */
        f32 h = m[0] ? (f32)m[8 + i] * (18.0f / 255.0f) : 0.0f, now = t * 16.0f - (f32)i;
        g_rect(x + 54.0f + (f32)i * 3.3f, y + 60.0f - h - (h > 0.0f ? 1.5f : 0.0f), 2.2f, 1.5f + h, rolling && now >= 0.0f && now < 1.0f ? 1.0f : 0.55f);
    }
    if (m[0]) {
        int bars = m[4] == SEQ_STEP ? 0 : 1 << (m[2] & 7);
        d = put_t(put_n(b, m[5] | m[6] << 8), " NOTES");
        if (bars)
            put_t(put_n(put_t(d, "  "), bars), bars > 1 ? " BARS" : " BAR");
        else
            put_t(d, "  STEPS");
        g_text(x + 80.0f, y + 84.0f, b, 7.5f, 1.2f, 0.9f, 1);
    }
    g_line(x + 18.0f, y + 98.0f, x + 25.0f, y + 77.0f, 2.0f, 0.9f);             /* the thick lower edge */
    g_line(x + 25.0f, y + 77.0f, x + 135.0f, y + 77.0f, 2.0f, 0.9f);
    g_line(x + 135.0f, y + 77.0f, x + 142.0f, y + 98.0f, 2.0f, 0.9f);
    for (i = 0; i < 4; i++)
        g_disc(x + (i & 1 ? 153.0f : 7.0f), y + (i & 2 ? 93.0f : 6.5f), 1.8f, 0.7f);
    g_origin(0.0f, 0.0f);
}

SMALL void songs_draw(const Vis *vis, const SeqInfo *q)
{
    static f32 shown[4];
    char b[12];
    f32 at = q->mode == SEQ_STEP ? (q->nsteps > 0 ? (f32)q->at / (f32)q->nsteps : 0.0f) : q->loop_pos, dx, a;
    int i, roll = running(), here = want == song_slot;
    reel = fractf(reel + vis->dt * (songs_busy() ? 2.2f : roll ? 0.45f : 0.0f));
    spring(&slide, &slidev, 0.0f, 16.0f, vis->dt);
    dx = slide * 240.0f;
    cassette(here ? live : meta[want], want, dx, sat(at), roll && here);
    a = fractf(vis->t * 1.6f) < 0.5f ? 1.0f : 0.35f;
    if (songs_busy())
        g_text(120.0f, 113.0f, clearing ? "CLEARING" : ask == ASK_SAVE || ask == ASK_COPY ? "SAVING" : "CHANGING TAPE", 7.0f, 1.1f, a, 1);
    for (i = 0; i < NSLOTS; i++) {               /* all eight */
        const uint8_t *m = i == song_slot ? live : meta[i];
        f32 x = 9.0f + (f32)(i & 3) * 56.5f, y = 124.0f + (f32)(i >> 2) * 37.0f, k = i == want ? 1.0f : m[0] ? 0.75f : 0.33f;
        frame(x, y, 52.0f, 31.0f, 3.5f, i == want ? 3.0f : 1.4f, i == want ? 0.20f : 0.0f, k);
        put_n(b, i + 1);
        g_text(x + 6.0f, y + 5.0f, b, 9.0f, 1.5f, k, 0);
        if (m[0]) {
            int j;
            for (j = 0; j < 2; j++) {
                g_ring(x + 14.0f + (f32)j * 24.0f, y + 21.0f, 4.6f, 1.5f, k);
                g_disc(x + 14.0f + (f32)j * 24.0f, y + 21.0f, 1.3f, k);
            }
            g_line(x + 18.0f, y + 16.6f, x + 34.0f, y + 16.6f, 1.2f, k);
            put_n(b, m[1]);
            g_text(x + 46.0f, y + 5.0f, b, 7.0f, 1.1f, k, 2);
        } else
            g_line(x + 18.0f, y + 21.0f, x + 34.0f, y + 21.0f, 1.2f, k);
        if (i == song_slot && roll)
            g_disc(x + 26.0f, y + 21.0f, 2.4f, a);
    }
    for (i = 0; i < 4; i++) {                    /* what the knobs do here */
        const ParamDef *p = &song_params[i];
        f32 cx = 35.0f + (f32)i * 56.5f, v = (f32)(*song_value(i) - p->min) / (f32)(p->max - p->min);
        shown[i] += (v - shown[i]) * minf(1.0f, vis->dt * 18.0f);
        if (p->kind == PK_ENUM)
            put_t(b, p->opts[iclamp(*song_value(i), 0, p->max)]);
        else
            put_n(b, *song_value(i));
        g_text(cx, 203.0f, b, 11.0f, 1.7f, 1.0f, 1);
        g_text(cx, 218.0f, p->name, 6.5f, 1.0f, 0.6f, 1);
        g_line(cx - 22.0f, 229.0f, cx + 22.0f, 229.0f, 1.4f, 0.3f);
        g_line(cx - 22.0f, 229.0f, cx - 22.0f + 44.0f * sat(shown[i]), 229.0f, 3.0f, 1.0f);
    }
}

/* OM-1 0.06: what is recorded stays. The loop and the steps are one piece that PLAY runs together, whichever is showing;
 * a second sound of an instrument written over the first leaves it; a firm press of REC clears nothing; and with LAYERS off
 * a take over a stopped loop joins it. Then 40 random sessions in which nothing recorded may go missing. The core alone. */
#include <stdio.h>
#include <string.h>
#include "../core/internal.h"

static int checks, fails;
#define CHECK(ok, what) do { checks++; if (!(ok)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)
static uint32_t now_ms, rs;
static uint8_t heard[256];                       /* by part: the sequencer played it */
static int rnd(int n) { return (int)(rng_next(&rs) % (uint32_t)n); }
static void go(int ms)
{
    static int32_t b[2 * 32];
    static uint32_t due;
    uint32_t end = now_ms + (uint32_t)ms;
    int v;
    while (now_ms < end) {
        for (due += 16 * 441; due >= 320; due -= 320) {
            h1_render(b, 32);
            for (v = 0; v < NVOICE; v++)
                if (voices[v].stage && voices[v].seq) heard[voices[v].part] = 1;
        }
        now_ms += 16;
        h1_frame(now_ms);
    }
}
static void tap(int b, int ms) { h1_button(b, 1); go(ms); h1_button(b, 0); go(40); }
static void key(int k, int ms) { h1_key(k, 1); go(ms); h1_key(k, 0); go(40); }
static void to(int inst, int algo) { h1_control_set(H1_ENC_PRESET, inst); h1_control_set(H1_ENC_ALGO, algo); go(500); }
static int listen(int ms) { int i, n = 0; go(900); memset(heard, 0, sizeof heard); go(ms); for (i = 0; i < 256; i++) n += heard[i]; return n; }
static int notes(int part)                       /* recorded on it, in the loop and in the steps */
{
    uint32_t n;
    const uint8_t *p = h1_loop(&n);
    int i, j, ne = p[6] | p[7] << 8, c = 0;
    for (i = 0; i < ne; i++) c += (p[12 + 8 * i + 3] & 1) && p[12 + 8 * i + 4] == part;
    for (i = 0; i < NSTEP; i++) for (j = 0; j < NSNOTE; j++) c += st.steps[i][j] && st.step_part[i][j] == part;
    return c;
}
static f32 phase(void)                           /* how far the pattern is from the loop's place, in ticks */
{
    SeqInfo q;
    f32 bar = (f32)seq_bar_ticks(), len = bar * (f32)(1 << st.seq[1]), a, b;
    eng_seq_info(&q);
    a = q.loop_pos * len; a -= bar * (f32)ifloor(a / bar);
    b = (f32)(q.at * seq_grid_ticks()); b -= bar * (f32)ifloor(b / bar);
    a -= b;
    if (a < -bar * 0.5f) a += bar;
    return a;
}

int main(void)
{
    SeqInfo q;
    int i, k, a, b, c, d;
    h1_init(44100);
    st.glo[0] = 160;
    st.seq[1] = 0;
    go(100);
    /* two layers in the steps, two sounds of ORIG on the same ones, and a third in the loop */
    a = PART(14, 0); b = PART(14, 1); c = PART(10, 0); d = PART(9, 2);
    to(14, 0);
    tap(H1_BTN_SEQ, 700);
    tap(H1_BTN_REC, 60);
    for (i = 0; i < 4; i++) key(i, 80);
    to(14, 1);
    h1_encoder(H1_ENC_SELECT, -1); go(200); h1_encoder(H1_ENC_SELECT, -1); go(200); h1_encoder(H1_ENC_SELECT, -1); go(200); h1_encoder(H1_ENC_SELECT, -1); go(200);
    for (i = 0; i < 4; i++) key(7 + i, 80);
    tap(H1_BTN_REC, 60);
    CHECK(notes(a) == 4 && notes(b) == 4 && st.steps[0][1], "a second sound of ORIG on the same steps leaves the first");
    tap(H1_BTN_PLAY, 60);
    CHECK(listen(2000) == 2, "both play");
    tap(H1_BTN_SEQ, 700);
    eng_seq_info(&q);
    CHECK(q.mode == SEQ_LOOP && q.running, "to LOOP: it plays on");
    CHECK(listen(2000) == 2 && heard[a] && heard[b], "and both are still heard");
    to(10, 0);
    tap(H1_BTN_REC, 60);                         /* the third, in the loop, over them */
    go(700);
    key(5, 100); go(200); key(7, 100);
    for (i = 0, eng_seq_info(&q); i < 400 && q.loop_state == LOOP_REC; i++) { go(16); eng_seq_info(&q); }
    CHECK(q.loop_state == LOOP_PLAY && notes(c) == 2, "a take beside the running pattern, as long as its bars");
    CHECK(listen(3500) == 3 && heard[a] && heard[b] && heard[c], "after the third layer the first two are there");
    eng_seq_info(&q);
    CHECK(phase() > -8.0f && phase() < (f32)seq_grid_ticks() + 8.0f, "the loop and the pattern on the same bar");
    go(60000);
    CHECK(phase() > -8.0f && phase() < (f32)seq_grid_ticks() + 8.0f, "and a minute on");
    tap(H1_BTN_SEQ, 700);
    CHECK(listen(3500) == 3, "back to STEP: all three");
    tap(H1_BTN_PLAY, 60);
    eng_seq_info(&q);
    CHECK(!q.running, "PLAY stops the lot");
    go(9000);                                    /* (KNOT rings on) */
    CHECK(listen(2000) == 0, "and it is quiet");
    tap(H1_BTN_PLAY, 60);
    CHECK(listen(3500) == 3, "and starts the lot, from STEP");
    tap(H1_BTN_PLAY, 60);
    tap(H1_BTN_SEQ, 700);
    tap(H1_BTN_PLAY, 60);
    CHECK(listen(3500) == 3, "and from LOOP");

    /* a firm press of REC over the playing loop: a take, not a clear */
    tap(H1_BTN_REC, 1200);
    CHECK(notes(c) == 2, "REC pressed for 1.2 s clears nothing");
    eng_seq_info(&q);
    CHECK(q.loop_state == LOOP_DUB, "and begins the take");
    tap(H1_BTN_REC, 60);
    tap(H1_BTN_REC, 1900);
    CHECK(notes(c) == 0 && notes(a) == 4 && notes(b) == 4, "held on it clears the sound in hand, and that alone");
    go(300);
    to(9, 2);
    tap(H1_BTN_REC, 60); go(500); key(2, 90); go(300); tap(H1_BTN_REC, 60);
    to(9, 3);
    go(600); tap(H1_BTN_REC, 60); go(500); key(4, 90); go(300); tap(H1_BTN_REC, 60);
    CHECK(notes(d) == 1 && notes(PART(9, 3)) == 1, "two sounds of one instrument, two takes");
    go(700);
    tap(H1_BTN_REC, 1900);
    CHECK(notes(d) == 1 && notes(PART(9, 3)) == 0, "cleared one by one");

    /* LAYERS off, the loop stopped: a take joins it */
    tap(H1_BTN_PLAY, 60);
    h1_button(H1_BTN_SEQ, 1); go(48); h1_button(H1_BTN_REC, 1); go(48); h1_button(H1_BTN_REC, 0); h1_button(H1_BTN_SEQ, 0); go(64);
    CHECK(!h1_layers(), "LAYERS off");
    tap(H1_BTN_REC, 60); go(700); key(6, 90); go(200); tap(H1_BTN_REC, 60);
    CHECK(notes(d) == 1, "nothing of the loop is lost");
    /* all of it, asked */
    go(700);
    h1_button(H1_BTN_SEQ, 1); go(48); h1_button(H1_BTN_REC, 1); go(48); h1_button(H1_BTN_REC, 0); h1_button(H1_BTN_SEQ, 0); go(64);
    tap(H1_BTN_REC, 3500); tap(H1_BTN_REC, 60);
    for (i = c = 0; i < 256; i++) c += notes(i);
    CHECK(c == 0, "TAP REC: CLEAR ALL clears the loop and the steps");

    /* random sessions: short and firm presses, everything but a clear; no part ever has fewer notes than before */
    for (k = 1; k <= 40; k++) {
        static int had[256];
        int s;
        rs = (uint32_t)k * 7919u;
        h1_init(44100);
        st.glo[0] = 200;
        st.seq[1] = (uint8_t)rnd(3);
        memset(had, 0, sizeof had);
        go(60);
        for (s = 0; s < 40; s++) {
            int op = rnd(11), part = PART(st.inst, st.ip[st.inst].algo), lost = 0;
            switch (op) {
            case 0: tap(H1_BTN_REC, 60 + rnd(1300)); break;
            case 1: case 2: key(rnd(27), 60 + rnd(150)); break;
            case 3: to(rnd(NINST), rnd(8)); break;
            case 4: tap(H1_BTN_SEQ, 700); break;
            case 5: tap(H1_BTN_PLAY, 60); break;
            case 6: st.seq[1] = (uint8_t)rnd(4); break;
            case 7: tap(H1_BTN_HOME, 900); tap(H1_BTN_HOME, 900); break;
            case 8: go(rnd(2500)); break;
            case 9: h1_encoder(H1_ENC_SELECT, 1 - 2 * rnd(2)); go(40); break;
            default: h1_button(H1_BTN_SEQ, 1); go(48); h1_button(H1_BTN_REC, 1); go(48); h1_button(H1_BTN_REC, 0); h1_button(H1_BTN_SEQ, 0); go(64); break;
            }
            for (i = 1; i < 256; i++) {
                int n = notes(i);
                if (n < had[i] && !(i == part && st.seq[0] == SEQ_STEP) && !(st.seq[0] == SEQ_STEP && !st.seq[6]))
                    lost = i;                    /* (a step written anew with the same sound is meant) */
                had[i] = n;
            }
            if (lost) { printf("session %d, op %d of kind %d: part %d lost notes\n", k, s, op, lost); break; }
        }
        CHECK(s == 40, "nothing recorded goes missing");
    }
    printf("one piece: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

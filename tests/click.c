/* OM-1 0.05: REC and the metronome. CLICK REC knocks from the moment a take is armed to the moment it ends, evenly, and
 * not once more; REC acts as it goes down, however long it is held. The core alone. Run by tests/run_tests.sh. */
#include <stdio.h>
#include <string.h>
#include "../core/internal.h"

static int checks, fails;
#define CHECK(ok, what) do { checks++; if (!(ok)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)
static uint32_t now_ms, frames, clicks, last, gap_min, gap_max;   /* gaps between knocks, in samples */

static void go(int ms)
{
    static int32_t b[2 * 32];
    static uint32_t due;
    uint32_t end = now_ms + (uint32_t)ms;
    while (now_ms < end) {
        due += 16 * 441;                         /* (tenths of a sample) */
        while (due >= 320) {
            h1_render(b, 32);
            due -= 320;
            frames += 32;
            if (eng_click_n != clicks) {
                uint32_t g = frames - last;
                if (eng_click_n != clicks + 1) { checks++; fails++; printf("FAIL two knocks in a block\n"); }
                clicks = eng_click_n;
                if (last && g < gap_min) gap_min = g;
                if (last && g > gap_max) gap_max = g;
                last = frames;
            }
        }
        now_ms += 16;
        h1_frame(now_ms);
    }
}
static uint32_t count(int ms) { uint32_t c = clicks; go(ms); return clicks - c; }
static void gaps(void) { gap_min = 0xFFFFFFFFu; gap_max = 0; last = 0; }
static void rec(int ms) { h1_button(H1_BTN_REC, 1); go(ms); h1_button(H1_BTN_REC, 0); go(32); }
static void tap(int b) { h1_button(b, 1); go(64); h1_button(b, 0); go(32); }
static void key(int k, int ms) { h1_key(k, 1); go(ms); h1_key(k, 0); }
static int state(void) { SeqInfo q; eng_seq_info(&q); return q.mode == SEQ_STEP ? (q.playing ? 20 : 10) + q.write : q.loop_state; }
static int events(void) { uint32_t n; const uint8_t *p = h1_loop(&n); return p[6] | p[7] << 8; }

int main(void)
{
    /* at 120 a beat is 22,050 samples: half a second */
    uint32_t c;
    int i;
    for (i = 0; i < 3; i++) {                    /* a short press, a firm one of 0.65 s, and one that was a hold once */
        static const int HOW[3] = {60, 640, 60};
        h1_init(44100);
        st.glo[0] = 120;
        h1_control_set(H1_ENC_PRESET, 10);
        go(500);
        CHECK(count(1500) == 0, "CLICK REC: nothing before REC");
        h1_button(H1_BTN_REC, 1);
        go(32);
        CHECK(state() == LOOP_ARMED, "REC arms as it goes down");
        CHECK(clicks > 0, "and the click is there at once");
        go(HOW[i]);
        h1_button(H1_BTN_REC, 0);
        gaps();
        CHECK(count(2000) == 4, "it goes on while the take waits");
        key(5, 100);
        CHECK(state() == LOOP_REC, "a key starts the take");
        go(1000);
        CHECK(gap_min > 22050 - 40 && gap_max < 22050 + 40, "the click even, right through the start");
        h1_button(H1_BTN_REC, 1);                /* stopped, and the finger stays for a second and a half */
        go(32);
        CHECK(state() == LOOP_PLAY, "REC stops the take as it goes down");
        CHECK(count(i == 2 ? 1500 : 200) == 0, "and the click with it");
        h1_button(H1_BTN_REC, 0);
        CHECK(count(3000) == 0 && state() == LOOP_PLAY && events() == 2, "for good, and nothing is cleared");
    }

    /* a take over a stopped loop: the click goes on evenly through its start too */
    tap(H1_BTN_PLAY);
    CHECK(state() == LOOP_IDLE, "stopped");
    rec(60);
    CHECK(state() == LOOP_ARMED, "armed again");
    gaps();
    go(1100);
    key(9, 100);
    CHECK(state() == LOOP_DUB, "a key joins the loop");
    go(1500);
    CHECK(gap_min > 22050 - 40 && gap_max < 22050 + 40, "with the click even");
    c = (uint32_t)events();
    rec(900);
    CHECK(state() == LOOP_PLAY && (uint32_t)events() == c && count(2500) == 0, "a long press ends it, clears nothing, and the click is over");

    /* a take that fills its bars: it closes by itself, and REC meant for it a moment late is not a new take */
    h1_init(44100);
    st.glo[0] = 120;
    h1_control_set(H1_ENC_PRESET, 10);
    st.seq[1] = 0;                               /* one bar: two seconds */
    go(400);
    rec(60);
    key(5, 100);
    for (i = 0; i < 200 && state() == LOOP_REC; i++)
        go(16);
    CHECK(state() == LOOP_PLAY, "its bar full, the take closes");
    c = clicks;
    go(250);
    rec(60);
    CHECK(state() == LOOP_PLAY, "REC a moment after it closed is for the take that is over");
    CHECK(count(4500) == 0 && clicks == c, "and there is no knock after the last bar");
    rec(60);
    go(400);
    rec(60);
    go(100);
    CHECK(state() == LOOP_PLAY, "a take ended by hand");
    rec(60);
    CHECK(state() == LOOP_DUB, "and the next one begun at once");
    go(300);
    rec(60);
    go(700);
    rec(60);
    CHECK(state() == LOOP_DUB, "later, REC adds to the loop");
    CHECK(count(2100) >= 4, "with the click");
    rec(60);
    CHECK(state() == LOOP_PLAY && count(1500) == 0, "and stops");

    /* holding REC from rest still clears, and arms nothing */
    tap(H1_BTN_PLAY);
    h1_button(H1_BTN_REC, 1); go(1800);
    CHECK(events() == 0 && state() == LOOP_EMPTY, "REC held clears what the instrument played");
    h1_button(H1_BTN_REC, 0);
    CHECK(count(1500) == 0 && state() == LOOP_EMPTY, "and leaves nothing armed");
    /* REC and SEQ together: LAYERS, whichever is first */
    c = st.seq[6];
    h1_button(H1_BTN_REC, 1); go(48); h1_button(H1_BTN_SEQ, 1); go(48); h1_button(H1_BTN_REC, 0); h1_button(H1_BTN_SEQ, 0); go(64);
    CHECK(st.seq[6] != c && state() == LOOP_EMPTY, "REC then SEQ: LAYERS, and nothing armed");
    h1_button(H1_BTN_SEQ, 1); go(48); h1_button(H1_BTN_REC, 1); go(48); h1_button(H1_BTN_REC, 0); h1_button(H1_BTN_SEQ, 0); go(64);
    CHECK(st.seq[6] == c && state() == LOOP_EMPTY, "SEQ then REC the same");
    /* armed, and off again */
    rec(60); go(600); rec(60);
    CHECK(state() == LOOP_EMPTY && count(1500) == 0, "REC twice: nothing armed, no click");

    /* steps: CLICK REC while WRITE is on and the pattern runs */
    h1_button(H1_BTN_SEQ, 1); go(700); h1_button(H1_BTN_SEQ, 0); go(64);
    tap(H1_BTN_PLAY);
    CHECK(state() == 20 && count(1500) == 0, "steps play without a click");
    rec(60);
    CHECK(state() == 21 && count(2000) >= 3, "WRITE on: the click");
    rec(60);
    CHECK(state() == 20 && count(2000) == 0, "WRITE off: none");
    /* SELECT walks the steps while WRITE is on, wherever one is */
    {
        SeqInfo q;
        static const int PG[3] = {H1_BTN_HOME, H1_BTN_ENV, H1_BTN_SEQ};
        int bpm = st.glo[0], at;
        rec(60);
        for (i = 0; i < 4; i++) {
            if (i < 3) tap(PG[i]);
            else h1_control_set(H1_ENC_PRESET, NINST);
            go(300);
            eng_seq_info(&q);
            at = q.cursor;
            h1_encoder(H1_ENC_SELECT, 1); go(64); h1_encoder(H1_ENC_SELECT, 1); go(64); h1_encoder(H1_ENC_SELECT, 1); go(64); h1_encoder(H1_ENC_SELECT, -1); go(64);
            eng_seq_info(&q);
            CHECK(q.cursor == (at + 2) % q.nsteps && st.glo[0] == bpm, "SELECT moves the step cursor: home, a page, SEQ, SONGS; playing");
        }
        h1_control_set(H1_ENC_PRESET, 10); go(300);
        tap(H1_BTN_PLAY);
        eng_seq_info(&q);
        at = q.cursor;
        h1_encoder(H1_ENC_SELECT, 1); go(64);
        eng_seq_info(&q);
        CHECK(!q.playing && q.cursor == (at + 1) % q.nsteps, "and standing still");
        rec(60);
        h1_encoder(H1_ENC_SELECT, 1); go(64);
        eng_seq_info(&q);
        CHECK(!q.write && q.cursor == (at + 1) % q.nsteps && st.glo[0] == bpm + 1, "WRITE off: the tempo again");
        tap(H1_BTN_PLAY);
    }
    /* and the other two settings */
    st.seq[5] = CLICK_ON;
    CHECK(count(2000) >= 3, "CLICK ON: while the pattern plays");
    tap(H1_BTN_PLAY);
    CHECK(state() == 10 && count(3000) == 0, "and not once it is stopped");
    rec(60);
    CHECK(count(2000) == 0, "nor while steps are written standing still");
    rec(60);
    h1_button(H1_BTN_SEQ, 1); go(700); h1_button(H1_BTN_SEQ, 0); go(64);
    CHECK(state() == LOOP_EMPTY && count(3000) == 0, "nor on an empty loop");
    rec(60); key(5, 100); go(900); rec(60);
    CHECK(state() == LOOP_PLAY && count(2000) >= 3, "but as the loop plays");
    tap(H1_BTN_PLAY);
    CHECK(state() == LOOP_IDLE && count(3000) == 0, "until it is stopped");
    h1_control_set(H1_ENC_PRESET, NINST); go(300);
    CHECK(count(3000) == 0, "SONGS up, nothing playing: none either");
    h1_control_set(H1_ENC_PRESET, 10);
    st.seq[5] = CLICK_OFF;
    rec(60);
    CHECK(count(2000) == 0, "CLICK OFF never");
    printf("click: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

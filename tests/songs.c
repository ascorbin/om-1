/* OM-1 0.03: SONGS, and a state of 0.02 (version 10, with BARD and PLUNK) read into version 11. The core alone, with a
 * port that keeps its eight records in memory. Run by tests/run_tests.sh. */
#include <stdio.h>
#include <string.h>
#include "../core/songs.h"

static int checks, fails;
#define CHECK(ok, what) do { checks++; if (!(ok)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)

static uint8_t rec[8][H1_REC_MAX], tmp[H1_REC_MAX];
static uint32_t rec_n[8];
static int broken, writes;
static uint32_t now_ms;
static double loud;

static void put(int s)
{
    uint8_t m[H1_SLOT_META];
    uint32_t n = h1_rec_size(), at;
    if (h1_rec_empty()) {
        rec_n[s] = 0;
        h1_slot_told(s, 0);
        return;
    }
    for (at = 0; at < n; at += 256)
        h1_rec_read(at, tmp + at, n - at < 256 ? n - at : 256);
    if (n == rec_n[s] && !memcmp(tmp, rec[s], n))
        return;
    writes++;
    memcpy(rec[s], tmp, n);
    rec_n[s] = n;
    h1_slot_meta(m);
    h1_slot_told(s, m);
}
static void port(void)
{
    int copy, s = h1_slot_ask(&copy);
    if (s < 0 || !h1_loop_quiet())
        return;
    if (broken) {
        h1_slot_done(0);
        return;
    }
    put(h1_slot());
    if (copy) {
        h1_slot_take(s);
        put(s);
    } else if (s != h1_slot())
        h1_rec_load(rec_n[s] ? rec[s] : 0, rec_n[s], s);
    h1_slot_done(1);
}
static void go(int ms)
{
    static int32_t b[2 * 735];
    uint32_t end = now_ms + (uint32_t)ms;
    while (now_ms < end) {
        int i;
        h1_render(b, 735);
        for (i = 0; i < 2 * 735; i++)
            if (b[i] > loud || -b[i] > loud)
                loud = b[i] < 0 ? -b[i] : b[i];
        now_ms += 16;
        h1_frame(now_ms);
        port();
    }
}
static void tap(int b) { h1_button(b, 1); go(40); h1_button(b, 0); go(40); }
static void note(int k, int ms) { h1_key(k, 1); go(ms); h1_key(k, 0); go(60); }
static void take(int k, int n)                   /* a loop: n notes from key k up */
{
    int i;
    tap(H1_BTN_REC);
    for (i = 0; i < n; i++)
        note(k + i, 120);
    tap(H1_BTN_REC);
    go(200);
    tap(H1_BTN_PLAY);                            /* (it plays on: stopped) */
    go(60);
}
static int events(void)
{
    uint32_t n;
    const uint8_t *p = h1_loop(&n);
    return p[6] | p[7] << 8;
}
static int first_note(void)
{
    uint32_t n;
    const uint8_t *p = h1_loop(&n);
    return events() ? p[12 + 2] : -1;
}

int main(void)
{
    int i, a, n1, n3, tempo;
    h1_init(44100);
    go(100);

    /* ---- the place ---- */
    h1_encoder(H1_ENC_PRESET, -1);
    CHECK(h1_songs() && h1_instrument() == 0, "PRESETS back from the first instrument is SONGS");
    CHECK(h1_control(H1_ENC_PRESET, 0, 0, 0, 0) == NINST, "after the last instrument");
    go(2500);
    loud = 0;
    for (i = 14; i < H1_NKEYS; i++)
        note(i, 40);
    h1_midi(0x90, 60, 100); go(200); h1_midi(0x80, 60, 0);
    CHECK(loud < 100 && h1_voices_active() == 0, "no key makes a sound there, nor a note over MIDI");
    h1_encoder(H1_ENC_PRESET, 1);
    CHECK(!h1_songs() && h1_instrument() == 0, "PRESETS on goes to the first instrument");
    loud = 0;
    note(5, 200);
    CHECK(loud > 10000, "which sounds");
    h1_encoder(H1_ENC_PRESET, NINST);
    CHECK(h1_songs(), "and all the way round");

    /* ---- HOME held ---- */
    h1_control_set(H1_ENC_PRESET, 7);
    h1_button(H1_BTN_ENV, 1); go(40); h1_button(H1_BTN_ENV, 0); go(40);
    h1_button(H1_BTN_HOME, 1); go(900);
    CHECK(h1_songs() && h1_page() == 0, "HOME held is SONGS, from a page too");
    h1_button(H1_BTN_HOME, 0); go(100);
    CHECK(h1_songs(), "and let go it stays");
    h1_button(H1_BTN_HOME, 1); go(900); h1_button(H1_BTN_HOME, 0); go(100);
    CHECK(!h1_songs() && h1_instrument() == 7, "held again: the instrument that was in hand");
    h1_midi(0x90, 60, 100); go(100);
    CHECK(h1_voices_active() == 1, "a note hangs");
    h1_button(H1_BTN_HOME, 1); go(2200); h1_button(H1_BTN_HOME, 0); go(3000);
    CHECK(h1_voices_active() == 0, "HOME held two seconds lets it go");

    /* ---- two songs ---- */
    h1_control_set(H1_ENC_PRESET, 4);
    h1_encoder(H1_ENC_ALGO, 3);
    h1_control_set(H1_ENC_K1, 91);
    go(100);
    take(0, 4);
    n1 = events();
    CHECK(n1 == 8, "a take of four notes");
    h1_control_set(H1_ENC_PRESET, NINST);
    CHECK(h1_slot() == 0, "it is of the first slot");
    go(300);
    h1_encoder(H1_ENC_K1, 1);                    /* K1: the tempo */
    CHECK(st.glo[0] == 113 || st.glo[0] == 118, "K1 is TEMPO there");
    h1_control_set(H1_ENC_K1, 133);
    tempo = st.glo[0];
    CHECK(tempo == 133, "set");
    h1_encoder(H1_ENC_ALGO, 1);
    h1_encoder(H1_ENC_ALGO, 1);
    go(200);
    CHECK(h1_slot() == 0 && songs_at() == 2, "ALGORITHM shows the third, and waits a moment");
    go(1000);
    CHECK(h1_slot() == 2 && events() == 0, "then it is in hand, empty");
    CHECK(rec_n[0] > 0 && rec_n[1] == 0 && writes == 1, "the first is put away, once, and the one passed over is not touched");
    h1_control_set(H1_ENC_PRESET, 8);
    h1_control_set(H1_ENC_K1, 12);
    take(7, 6);
    n3 = events();
    h1_control_set(H1_ENC_PRESET, NINST);
    h1_control_set(H1_ENC_K1, 90);
    note(SONG_KEY[0], 60);                       /* the first white key: back to the first song */
    go(500);
    CHECK(h1_slot() == 0 && events() == n1 && first_note() == 53, "a white key picks: the first song is back");
    CHECK(st.glo[0] == 133 && h1_instrument() == 4 && h1_algorithm() == 3 && st.knob[4][3][0] == 91, "with its tempo, its instrument and its knobs");
    note(SONG_KEY[2], 60);
    go(500);
    CHECK(h1_slot() == 2 && events() == n3 && first_note() == 60 && st.glo[0] == 90 && h1_instrument() == 8 && st.knob[8][0][0] == 12,
          "and the third with its own");
    a = writes;
    note(SONG_KEY[0], 60); go(400); note(SONG_KEY[2], 60); go(400);
    CHECK(writes == a, "a song not changed is not written again");

    /* ---- playing on through a change ---- */
    tap(H1_BTN_PLAY);
    go(300);
    CHECK(!h1_loop_quiet(), "PLAY plays the song from SONGS");
    loud = 0; go(500);
    CHECK(loud > 10000, "heard");
    note(SONG_KEY[0], 60);
    go(700);
    CHECK(h1_slot() == 0 && !h1_loop_quiet(), "a song picked while one plays goes on playing");
    loud = 0; go(600);
    CHECK(loud > 10000, "heard");
    tap(H1_BTN_PLAY);
    go(200);
    CHECK(h1_loop_quiet(), "PLAY stops it");

    /* ---- left while the knob had only just stopped ---- */
    h1_encoder(H1_ENC_ALGO, 2);
    h1_encoder(H1_ENC_PRESET, 1);
    go(300);
    CHECK(!h1_songs() && h1_instrument() == 0 && h1_slot() == 2 && events() == n3, "leaving at once takes the one shown, and the instrument turned to");
    h1_encoder(H1_ENC_PRESET, -1);
    go(100);

    /* ---- a copy ---- */
    h1_button(H1_BTN_EDIT, 1); go(40);
    note(SONG_KEY[0], 40);
    CHECK(h1_slot() == 2, "no copy over a song");
    note(SONG_KEY[5], 40); go(200);
    h1_button(H1_BTN_EDIT, 0); go(200);
    CHECK(h1_slot() == 5 && rec_n[5] == rec_n[2] && events() == n3, "EDIT and a key: a copy in an empty slot, in hand");

    /* ---- clearing ---- */
    h1_button(H1_BTN_REC, 1); go(1800); h1_button(H1_BTN_REC, 0); go(100);
    CHECK(events() == n3, "REC held asks first");
    tap(H1_BTN_REC); go(200);
    CHECK(events() == 0 && h1_rec_empty(), "and tapped again clears the song");
    note(SONG_KEY[2], 60); go(400);
    CHECK(rec_n[5] == 0 && events() == n3, "its slot is empty after, the one it was copied from is not");

    /* ---- steps ---- */
    note(SONG_KEY[7], 60); go(400);
    h1_encoder(H1_ENC_PRESET, 3);
    h1_button(H1_BTN_SEQ, 1); go(700); h1_button(H1_BTN_SEQ, 0); go(60);
    tap(H1_BTN_REC);
    note(3, 60); note(6, 60);
    tap(H1_BTN_REC);
    CHECK(st.seq[0] == SEQ_STEP && st.steps[0][0] && st.steps[1][0], "two steps written");
    h1_control_set(H1_ENC_PRESET, NINST);
    note(SONG_KEY[2], 60); go(400);
    CHECK(st.seq[0] == SEQ_LOOP && !st.steps[0][0], "a loop song after a step song");
    note(SONG_KEY[7], 60); go(400);
    CHECK(st.seq[0] == SEQ_STEP && st.steps[0][0] && st.steps[1][0] && !events(), "and the steps are there again");

    /* ---- a port that cannot write, and none at all ---- */
    broken = 1;
    note(SONG_KEY[1], 60); go(400);
    CHECK(h1_slot() == 7 && st.steps[0][0] && songs_at() == 7, "a song that could not be put away stays in hand");
    broken = 0;

    /* ---- the slot goes with the loop's record (the ring) ---- */
    note(SONG_KEY[2], 60); go(400);
    {
        static uint8_t ring[H1_LOOP_MAX + H1_SONG_MAX];
        uint32_t n, k;
        const void *q;
        CHECK(h1_loop_dirty(), "a song brought in is news to the ring");
        q = h1_loop(&n);
        memcpy(ring, q, n);
        q = h1_song(&k);
        memcpy(ring + n, q, k);
        h1_loop_saved();
        CHECK(!h1_loop_dirty(), "saved");
        h1_init(44100);
        CHECK(h1_loop_load(ring, n + k) == 0 && h1_slot() == 2 && events() == n3, "after a power-off it is still the third");
        /* bytes that are no record */
        for (i = 0; i < 200; i++) {
            uint32_t j, z = 7u + (uint32_t)i;
            memcpy(tmp, rec[0], rec_n[0]);
            for (j = 0; j < 40; j++)
                tmp[rng_next(&z) % rec_n[0]] = (uint8_t)rng_next(&z);
            h1_rec_load(tmp, rec_n[0], 0);
            if (i % 20 == 0) {
                h1_button(H1_BTN_PLAY, 1);
                go(60);
                h1_button(H1_BTN_PLAY, 0);
                go(60);
            }
        }
        CHECK(h1_instrument() < NINST, "a spoilt record does no harm");
    }

    /* ---- 0.02's state: BARD (12) out, PLUNK (15) last ---- */
    {
        static uint8_t b10[sizeof(H1State)];
        static uint8_t loop[12 + 8 * 4 + H1_SONG_MAX];
        H1State *o = (H1State *)(void *)b10;
        uint32_t n, k;
        h1_init(44100);
        memcpy(b10, &st, sizeof st);
        o->version = 10;
        o->ninst = 18;
        for (i = 0; i < 18; i++) {
            o->ip[i].algo = (uint8_t)(i % 8);
            o->ip[i].fx[0] = (uint8_t)i;
            o->ink[i][0] = (uint8_t)(100 + i);
            for (a = 0; a < NALGO; a++)
                o->knob[i][a][2] = (uint8_t)(i * 5 + a);
        }
        o->inst = 16;
        for (i = 0; i < 18; i++) {
            o->steps[i][0] = 60;
            o->step_part[i][0] = PART(i, 3);
        }
        h1_init(44100);
        CHECK(h1_state_load(b10, sizeof b10) == 0, "a version 10 state loads");
        CHECK(h1_instrument() == 14 && !strcmp(h1_instrument_name(14), "ORIG"), "ORIG was in hand and is");
        for (i = 0; i < 17; i++) {
            static const uint8_t OLD[17] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 16, 17, 15};
            int q = OLD[i];
            CHECK(st.ip[i].fx[0] == q && st.ip[i].algo == q % 8 && st.ink[i][0] == 100 + q && st.knob[i][8][2] == q * 5 + 8, "each with its own");
            CHECK(st.step_part[q][0] == PART(i, 3), "and what was played on it");
        }
        CHECK(st.step_part[12][0] == PART(8, 3) && st.step_part[15][0] == PART(16, 3), "BARD's notes on TWANG, PLUNK's on PLUNK");
        /* 0.03's state: sixteen instruments, and PLUNK as new after them */
        h1_init(44100);
        memcpy(b10, &st, sizeof st);
        o->ninst = 16;
        o->ip[15].fx[0] = 44;
        memset(&o->ip[16], 0xEE, sizeof o->ip[16]);
        memset(o->knob[16], 0, sizeof o->knob[16]);
        CHECK(h1_state_load(b10, sizeof b10) == 0 && st.ip[15].fx[0] == 44 && !memcmp(&st.ip[16], &insts[16]->def, sizeof st.ip[16]) &&
              !memcmp(st.knob[16][3], insts[16]->def.knob0, 4), "0.03's state: PLUNK is new, the rest as it was");
        /* and 0.03's song: its settings are of sixteen */
        {
            uint32_t len = h1_rec_size(), at = len - 16 - 17 * (sizeof(InstParams) + NALGO * 4), m = 16 * sizeof(InstParams);
            st.ip[15].fx[0] = 55; st.knob[15][8][3] = 66; st.ip[16].fx[0] = 11;
            h1_rec_size();
            h1_rec_read(0, tmp, len);
            tmp[at + 4] = 16;
            memmove(tmp + at + 16 + m, tmp + at + 16 + m + sizeof(InstParams), 16 * NALGO * 4);
            st.ip[15].fx[0] = st.knob[15][8][3] = 0; st.ip[16].fx[0] = 22;
            h1_rec_load(tmp, len - sizeof(InstParams) - NALGO * 4, 0);
            CHECK(st.ip[15].fx[0] == 55 && st.knob[15][8][3] == 66 && st.ip[16].fx[0] == 22, "0.03's song loads, and leaves PLUNK alone");
        }
        /* a loop of 0.02 */
        h1_init(44100);
        memcpy(loop, h1_loop(&n), 12);
        loop[4] = 2; loop[5] = 0; loop[6] = 4; loop[7] = 0;
        for (i = 0; i < 4; i++) {
            uint8_t *e = loop + 12 + 8 * i;
            e[0] = (uint8_t)(i * 10); e[2] = 60; e[3] = !(i & 1); e[4] = i < 2 ? PART(12, 1) : PART(17, 2); e[5] = 0; e[6] = 100; e[7] = 0;
        }
        {
            const void *q = h1_song(&k);
            memcpy(loop + 44, q, k);
        }
        CHECK(h1_loop_load(loop, 44 + k) == 0 && events() == 4 && h1_slot() == 0, "0.02's loop loads, as the first song");
        {
            const uint8_t *p = h1_loop(&n);
            CHECK(p[4] == 3 && p[12 + 4] == PART(8, 1) && p[12 + 16 + 4] == PART(15, 2), "its notes on what there is now");
        }
    }
    printf("songs: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

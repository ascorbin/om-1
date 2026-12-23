/* OM-1 0.02: ORIG and ACID, and a state of version 9 (h1 0.4, OM-1 0.01) read into version 10.
 *   cc core/*.c tests/om2.c -o build/om2 && build/om2 [a version 9 state saved by OM-1 0.01] */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "../core/internal.h"
static int checks, fails;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)
static uint32_t ms;
static int32_t buf[512];
static double e, peak;
static void go(int msec)
{
    int n = msec / 6 + 1, i;
    e = peak = 0;
    while (n--) {
        h1_render(buf, 256);
        for (i = 0; i < 512; i++) {
            double x = buf[i] / 8388608.0;
            e += x * x;
            if (fabs(x) > peak) peak = fabs(x);
        }
        ms += 6;
        if (!(n & 3)) h1_frame(ms);
    }
}
static void to(int inst, int algo)
{
    h1_encoder(H1_ENC_PRESET, inst - h1_instrument());
    h1_encoder(H1_ENC_ALGO, algo - h1_algorithm());
    go(60);
}
enum { ORIG = 16, ACID = 17 };

int main(int argc, char **argv)
{
    int i, a, k, v, inst;
    static uint8_t b9[sizeof(H1V9)];
    CHECK(NINST == 18 && !strcmp(insts[ORIG]->name, "ORIG") && !strcmp(insts[ACID]->name, "ACID"), "the two new ones, last");
    CHECK(PART_INST(PART(17, 8)) == 17 && PART_ALGO(PART(17, 8)) == 8 && 1 + 17 * NALGO + 8 <= 255, "a part still fits a byte");
    for (inst = ORIG; inst <= ACID; inst++)
        for (a = 0; a < 8; a++) {
            h1_init(44100);
            to(inst, a);
            h1_key_vel(7, 1, 100);
            go(200);
            CHECK(e > 1e-3, "it sounds");
            h1_key_vel(7, 0, 0);
            go(9000);
            CHECK(!h1_voices_active(), "and its voice is free again");
            for (v = 0; v < 3; v++)              /* the knobs at their ends, the keyboard at its ends, eight at once */
                for (k = 0; k < 16; k++) {
                    for (i = 0; i < 4; i++) h1_midi(0xB0, (uint8_t)(20 + i), k >> i & 1 ? 127 : 0);
                    for (i = 0; i < 8; i++) h1_midi(0x90, (uint8_t)(v == 0 ? i * 3 : v == 1 ? 48 + i * 5 : 127 - i * 3), (uint8_t)(1 + i * 18));
                    go(90);
                    CHECK(peak < 1.0 && peak == peak, "within bounds");
                    for (i = 0; i < 8; i++) h1_midi(0x80, (uint8_t)(v == 0 ? i * 3 : v == 1 ? 48 + i * 5 : 127 - i * 3), 0);
                    go(20);
                }
        }
    /* ACID slides only from a note still held */
    h1_init(44100);
    to(ACID, 0);
    h1_key(0, 1); go(200); h1_key(12, 1); go(6);
    for (i = v = 0; i < NVOICE; i++)
        v |= voices[i].stage && voices[i].note == 65 && voices[i].s[4] < 64.0f;
    CHECK(v, "a note over a held one slides");
    h1_key(0, 0); h1_key(12, 0); go(2500);
    h1_key(0, 1); go(6);
    for (i = v = 0; i < NVOICE; i++)
        v |= voices[i].stage && voices[i].note == 53 && fabsf(voices[i].s[4] - 53.0f) < 0.01f;
    CHECK(v, "one by itself starts on its pitch");
    h1_key(0, 0);

    /* version 9 into version 10 */
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        CHECK(f && fread(b9, 1, sizeof b9, f) == sizeof b9, "the file is a version 9 state");
        if (f) fclose(f);
    } else {
        H1V9 *o = (H1V9 *)(void *)b9;
        h1_init(44100);
        memcpy(b9, &st, offsetof(H1V9, ip));
        memcpy(o->ip, st.ip, sizeof o->ip);
        memcpy(o->ink, st.ink, sizeof o->ink);
        memcpy(o->knob, st.knob, sizeof o->knob);
        o->version = 9; o->ninst = 16; o->inst = 9;
        o->ip[9].algo = 8; o->knob[9][8][1] = 77; o->ip[15].fx[0] = 33; o->rsv[2] = 9 << 4; o->rsv[3] = TRANS_MID + 4 + 3;
        o->steps[63][7] = 61; o->step_part[63][7] = PART(15, 7); o->step_vel[63][7] = 44; o->step_lay[63][7] = 16;
        o->layer[15].part = PART(15, 7); o->layer[15].knob[3] = 12;
    }
    h1_init(44100);
    CHECK(h1_state_load(b9, sizeof b9) == 0, "a version 9 state loads");
    CHECK(h1_instrument() == 9 && h1_algorithm() == 8 && st.knob[9][8][1] == 77 && st.ip[15].fx[0] == 33, "instrument, algorithm, knobs, pages");
    CHECK(opt[OPT_KEYVEL] == KV_HARD && opt[OPT_TRANS] == TRANS_MID + 3, "KEY VEL and TRANSP");
    if (argc < 2)
        CHECK(st.steps[63][7] == 61 && st.step_part[63][7] == PART(15, 7) && st.step_vel[63][7] == 44 && st.step_lay[63][7] == 16 &&
              st.layer[15].part == PART(15, 7) && st.layer[15].knob[3] == 12, "the steps and the layers, to the last");
    CHECK(st.version == H1_VERSION && st.ninst == NINST && !memcmp(st.knob[ORIG][3], insts[ORIG]->def.knob0, 4) &&
          st.ink[ACID][1] == insts[ACID]->ink[1], "ORIG and ACID as new");
    printf("om2: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

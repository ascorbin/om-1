/* OM-1 0.07: every instrument's own effects, whichever is in hand while a song plays; ALL RESET; a new cassette.
 * The core alone. Run by tests/run_tests.sh. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../core/songs.h"

static int checks, fails;
#define CHECK(ok, what) do { checks++; if (!(ok)) { fails++; printf("FAIL line %d: %s\n", __LINE__, what); } } while (0)
enum { COZY = 0, KOI = 2, PIP = 5, URCHIN = 7 };
#define SEC 60
static uint32_t now_ms;
static int32_t b[2 * 735];
static float *keep;
static long keep_n;
static void go(int ms)
{
    uint32_t end = now_ms + (uint32_t)ms;
    while (now_ms < end) {
        int i;
        h1_render(b, 735);
        for (i = 0; keep && i < 2 * 735; i++)
            keep[keep_n++] = (float)b[i];
        now_ms += 16;
        h1_frame(now_ms);
    }
}
static void tap(int k) { h1_button(k, 1); go(40); h1_button(k, 0); go(40); }
static void inst(int i) { h1_encoder(H1_ENC_PRESET, i - h1_instrument()); go(500); }
static void take(int k)
{
    int i;
    tap(H1_BTN_REC);
    for (i = 0; i < 6; i++) { h1_key(k + i, 1); go(150); h1_key(k + i, 0); go(90); }
    tap(H1_BTN_REC);
    go(200);
}
#define LEN (2 * 735 * SEC * 8)
static float *A, *B;                             /* (shared: each run is a process of its own, from the same start) */
static uint8_t rec[H1_REC_MAX];
static uint32_t rec_n;

/* the recorded song from its start with an instrument in hand whose own effects are these; dry: URCHIN's off */
static double play(int hand, int echo, int time, int space, int tone, int dry, float *out)
{
    double e = 0.0;
    long i;
    int pid = fork(), was;
    if (pid) {
        waitpid(pid, &was, 0);
        for (i = 0; i < LEN; i++) e += (double)out[i] * out[i];
        return e;
    }
    h1_rec_load(rec, rec_n, 0);
    st.inst = 0;
    go(300);
    inst(hand);
    st.ip[hand].fx[0] = (uint8_t)echo; st.ip[hand].fx[1] = (uint8_t)time;
    if (dry) st.ip[URCHIN].fx[0] = st.ip[URCHIN].fx[2] = 0;
    st.ip[hand].fx[2] = (uint8_t)space; st.ip[hand].fx[3] = (uint8_t)tone;
    go(6000);
    keep = out; keep_n = 0;
    h1_button(H1_BTN_PLAY, 1); go(40); h1_button(H1_BTN_PLAY, 0);
    go(6000);
    fflush(stdout);
    _exit(0);
}
static double differ(long n)
{
    double d = 0.0;
    long i;
    for (i = 0; i < n; i++) d += ((double)A[i] - B[i]) * ((double)A[i] - B[i]);
    return d;
}

int main(void)
{
    double e, d;
    uint32_t at;
    int i;
    A = mmap(0, 2 * LEN * sizeof *A, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    B = A + LEN;
    h1_init(44100);
    go(4500);
    CHECK(opt[OPT_KEYVEL] == KV_127, "KEY VEL starts on 127");
    inst(URCHIN);
    st.ip[URCHIN].fx[0] = 60; st.ip[URCHIN].fx[2] = 40;
    take(4);
    inst(KOI);
    st.ip[KOI].fx[0] = 0; st.ip[KOI].fx[2] = 80;
    take(7);
    tap(H1_BTN_PLAY);
    go(500);
    CHECK(eng_layer_count() == 2, "two layers, of two instruments");
    rec_n = h1_rec_size();
    for (at = 0; at < rec_n; at += 256) h1_rec_read(at, rec + at, rec_n - at < 256 ? rec_n - at : 256);

    /* the same song with PIP in hand, its effects off and then all the way up: nothing of it is heard */
    e = play(PIP, 0, 3, 0, 50, 0, A);
    CHECK(e > 1e9, "the song sounds");
    play(PIP, 100, 7, 100, 5, 0, B);
    d = differ(LEN);
    CHECK(d == 0.0, "the effects of the instrument in hand are not the song's");
    if (d) printf("  difference %.3g of %.3g\n", d, e);

    /* and the ones of an instrument that is recorded are: with URCHIN dry it is another sound */
    play(PIP, 0, 3, 0, 50, 1, B);
    d = differ(LEN);
    CHECK(d > e * 1e-3, "a recorded instrument's own effects are heard");

    /* TIME: one for all that is recorded */
    inst(PIP);
    tap(H1_BTN_FX);
    i = st.ip[PIP].fx[1];
    h1_encoder(H1_ENC_K2, i < 4 ? 1 : -1); go(200);
    CHECK(st.ip[PIP].fx[1] != i && st.ip[URCHIN].fx[1] == st.ip[PIP].fx[1] && st.ip[KOI].fx[1] == st.ip[PIP].fx[1], "TIME is set for every recorded instrument");
    CHECK(st.ip[COZY].fx[1] == insts[COZY]->def.fx[1], "and for no other");
    tap(H1_BTN_HOME);

    /* ALL RESET: SAVE held four seconds */
    for (i = 0; i < NINST; i++) { st.ip[i].algo = 3; st.ip[i].arp[0] = 2; st.ip[i].arp[2] = 3; st.ip[i].fx[0] = 77; st.ip[i].fx[3] = 11; st.knob[i][3][1] = 99; st.ip[i].mix[0] = 40; }
    opt[OPT_KEYVEL] = KV_TOUCH; opt[OPT_FX] = 1; opt[OPT_TRANS] = 3; opt[OPT_MAXVOL] = 4; opt_pack();
    st.glo[0] = 180; st.keys[1] = 3;
    i = eng_loop_used();
    h1_button(H1_BTN_SAVE, 1); go(4600); h1_button(H1_BTN_SAVE, 0); go(200);
    {
        int k, ok = 1, kn = 1;
        for (k = 0; k < NINST; k++) {
            ok &= !memcmp(&st.ip[k], &insts[k]->def, sizeof(InstParams));
            kn &= st.knob[k][3][1] == insts[k]->def.knob0[1];
        }
        CHECK(ok, "ALL RESET: every instrument's algorithm, FX, ENV, LFO, ARP and volume");
        CHECK(kn, "and every algorithm's knobs");
    }
    CHECK(opt[OPT_KEYVEL] == KV_127 && !opt[OPT_FX] && opt[OPT_TRANS] == TRANS_MID && opt[OPT_MAXVOL] == 4, "KEY VEL 127, FX EACH, no transpose; MAX VOL stays");
    opt[OPT_KEYVEL] = 0; opt_unpack();
    CHECK(opt[OPT_KEYVEL] == KV_127, "and it is saved");
    CHECK(st.glo[0] == 112 && !st.keys[1], "tempo and keys");
    CHECK(eng_loop_used() == i && i > 0, "what is recorded stays");

    /* a new cassette: everything as it came, but the box's own settings; a recorded one brings its own back */
    for (i = 0; i < NINST; i++) { st.ip[i].fx[0] = 77; st.ip[i].algo = 2; st.knob[i][2][0] = 3; }
    st.glo[0] = 200; st.glo[3] = 60; st.seq[1] = 4; st.octave = 1;
    opt[OPT_KEYVEL] = KV_HARD; opt_pack();
    h1_rec_load(0, 0, 5); go(300);
    {
        int k, ok = 1;
        for (k = 0; k < NINST; k++) ok &= !memcmp(&st.ip[k], &insts[k]->def, sizeof(InstParams)) && st.knob[k][2][0] == insts[k]->def.knob0[0];
        CHECK(ok, "a new cassette: every instrument as it came");
    }
    CHECK(st.glo[0] == 112 && st.seq[1] == 1 && !st.octave && !eng_loop_used(), "tempo, bars and octave too, and nothing on it");
    CHECK(st.glo[3] == 60 && opt[OPT_KEYVEL] == KV_HARD, "BRIGHT and KEY VEL are the box's");
    h1_rec_load(rec, rec_n, 0); go(300);
    CHECK(st.ip[URCHIN].fx[0] == 60 && st.ip[KOI].fx[2] == 80 && eng_loop_used() > 0, "a recorded cassette brings its own");
    /* KEYS leaves the drums alone, and nothing else */
    st.keys[0] = 2; st.keys[1] = 1;
    {
        static const int DRUMS[3] = {INST_BONK, INST_TILT, INST_PLUNK};
        int k, n, ok = 1, other = 0;
        for (k = 0; k < NINST; k++) {
            int drum = k == DRUMS[0] || k == DRUMS[1] || k == DRUMS[2], moved = 0;
            st.inst = (uint8_t)k;
            for (n = 53; n < 77; n++) moved += scale_snap(n) != n;
            if (drum) ok &= !moved; else other += moved > 0;
        }
        CHECK(ok && other == NINST - 3, "root and scale: every instrument but the drums");
        st.inst = INST_BONK; opt[OPT_LEDS] = 2;
        CHECK((h1_key_leds() | eng_sounding_lo()) == (1u << H1_NKEYS) - 1u, "LEDS SCALE: every drum lit");
        opt[OPT_LEDS] = 0;
    }
    CHECK(insts[INST_BONK] == &inst_bonk && insts[INST_TILT] == &inst_tilt && insts[INST_PLUNK] == &inst_plunk && insts[INST_ORIG] == &inst_orig, "their places");
    CHECK(!insts[INST_ORIG]->def.fx[0] && !insts[INST_ORIG]->def.fx[2] && !insts[INST_ORIG]->def.knob0[3], "ORIG starts dry");
    printf("fxsong: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}

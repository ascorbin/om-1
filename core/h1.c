/* h1 - the public calls that are not the UI's or the engine's own: start-up and saved state. */
#include "internal.h"
#include "songs.h"

void knobs_default(int inst, int algo)
{
    int a, k;
    for (a = 0; a < NALGO; a++)
        if (algo < 0 || a == algo)
            for (k = 0; k < 4; k++)
                KNOBS(inst, a)[k] = insts[inst]->def.knob0[k];
}

static void inst_default(int i)
{
    st.ip[i] = insts[i]->def;
    knobs_default(i, -1);
    st.ink[i][0] = insts[i]->ink[0];
    st.ink[i][1] = insts[i]->ink[1];
    st.ink[i][2] = insts[i]->ink[2];
}

/* Every instrument as it came: its algorithm, its knobs, FX, ENV, LFO, ARP and volume; and the keys and the tempo.
 * For a new song (h1_rec_load) and ALL RESET (ui.c). What is recorded is left alone. */
SMALL void settings_default(void)
{
    int i;
    for (i = 0; i < NINST; i++) {
        st.ip[i] = insts[i]->def;
        knobs_default(i, -1);
    }
    for (i = 0; i < 4; i++)
        st.keys[i] = 0;
    st.glo[0] = 112;
    st.glo[1] = 0;
    st.octave = 0;
}

static void defaults(void)
{
    int i;
    uint8_t *p = (uint8_t *)&st;
    for (i = 0; i < (int)sizeof st; i++)
        p[i] = 0;
    st.magic = H1_MAGIC;
    st.version = H1_VERSION;
    st.glo[0] = 112;                             /* tempo */
    st.glo[2] = 50;                              /* tune: centre */
    st.glo[3] = 100;                             /* bright */
    st.seq[1] = 1;                               /* 2 bars */
    st.seq[3] = 1;                               /* the loop snaps to 1/16 */
    st.seq[4] = 1;                               /* steps of 1/16 */
    st.seq[6] = 1;                               /* LAYERS: record, change instrument, record over it */
    st.ninst = NINST;
    for (i = 0; i < NINST; i++)
        inst_default(i);
}

uint8_t opt[NOPT];
static const uint8_t OPT_MAX[NOPT] = {16, 2, 1, 1, 1, 1, 2, 2, 1, 8, NKV - 1, 24};
const uint8_t KEYVEL[NKV] = {0, 0, 0, 127, 112, 96, 80, 64, 48, 32};
static const uint8_t KV_LOAD[NKV + 1] = {KV_127, KV_112, KV_96, KV_80, KV_64, KV_48, KV_32, KV_127, KV_SOFT, KV_HARD, KV_TOUCH};
static const uint8_t KV_SAVE[NKV] = {8, 10, 9, 0, 1, 2, 3, 4, 5, 6};   /* (the other way) */

/* rsv[0]: the channel (0 all, 1..16), PEDAL << 5, WHEEL << 6, LEDS << 7. rsv[1]: BEND, ANIM << 2, EGGS << 3,
 * SCREEN << 4, FX << 6, LEDS' SCALE << 7 (0.4.0). rsv[2]: MAXVOL, KEYVEL << 4. rsv[3]: TRANS + 4 (0.4.0; never
 * 0, so an older state's 0 reads as no transpose). */
static uint32_t song_saved, song_given;       /* the song's hash as saved, and as last given (h1_song) */
static uint32_t song_hash(void);

SMALL void opt_unpack(void)
{
    int i;
    opt[OPT_CHAN] = st.rsv[0] & 31u;
    opt[OPT_PEDAL] = st.rsv[0] >> 5 & 1u;
    opt[OPT_WHEEL] = st.rsv[0] >> 6 & 1u;
    opt[OPT_LEDS] = st.rsv[0] >> 7 & 1u;
    opt[OPT_BEND] = st.rsv[1] & 3u;
    opt[OPT_ANIM] = st.rsv[1] >> 2 & 1u;
    opt[OPT_EGGS] = st.rsv[1] >> 3 & 1u;
    opt[OPT_SCREEN] = st.rsv[1] >> 4 & 3u;
    opt[OPT_FX] = st.rsv[1] >> 6 & 1u;
    if (st.rsv[1] >> 7)
        opt[OPT_LEDS] = 2;
    opt[OPT_MAXVOL] = st.rsv[2] & 15u;
    opt[OPT_KEYVEL] = (st.rsv[2] >> 4) <= NKV ? KV_LOAD[st.rsv[2] >> 4] : KV_127;
    opt[OPT_TRANS] = st.rsv[3] ? (uint8_t)((st.rsv[3] & 31u) - 4u) : TRANS_MID;
    for (i = 0; i < NOPT; i++)
        if (opt[i] > OPT_MAX[i])
            opt[i] = i == OPT_TRANS ? TRANS_MID : 0;
    opt_pack();
}

SMALL void opt_pack(void)
{
    st.rsv[0] = (uint8_t)(opt[OPT_CHAN] | opt[OPT_PEDAL] << 5 | opt[OPT_WHEEL] << 6 | (opt[OPT_LEDS] == 1) << 7);
    st.rsv[1] = (uint8_t)(opt[OPT_BEND] | opt[OPT_ANIM] << 2 | opt[OPT_EGGS] << 3 | opt[OPT_SCREEN] << 4
                          | opt[OPT_FX] << 6 | (opt[OPT_LEDS] == 2) << 7);
    st.rsv[2] = (uint8_t)(opt[OPT_MAXVOL] | KV_SAVE[opt[OPT_KEYVEL] < NKV ? opt[OPT_KEYVEL] : KV_127] << 4);
    st.rsv[3] = (uint8_t)(opt[OPT_TRANS] + 4u);  /* (4..28: never 0, so 0 is an older state's "none") */
}

SMALL void h1_init(uint32_t sample_rate)
{
    defaults();
    opt_unpack();
    eng_init(sample_rate);
    ui_init();
    song_saved = song_hash();
}

void h1_frame(uint32_t now_ms) { ui_frame(now_ms); }
void h1_render(int32_t *lr, uint32_t n) { eng_render(lr, n); }
void h1_stems(int16_t *(*get)(uint32_t off, uint32_t *run), uint32_t stride) { eng_stems(get, stride); }

const void *h1_state(uint32_t *size)
{
    if (size)
        *size = (uint32_t)sizeof st;
    return &st;
}

/* Take a saved blob. Call it right after h1_init, before the audio starts. Anything that does not
 * look like a state of this version or of one it can read (4, 5, 6, 8, 9 and 10) is refused, and every value is clamped to
 * its range.
 *
 * The blob is bytes at any address: it is copied out a byte at a time and nothing is read from it as
 * a word. (A byte buffer may sit at an odd address, and the FM-1's CPU stops on a word read from one:
 * reading the magic straight out of the blob kept the first h1 from starting once it had saved.) */
typedef char v4_is_664_bytes[H1_VERSION_4_SIZE == 664u ? 1 : -1];   /* what the FM-1s out there hold: these */
typedef char v5_is_920_bytes[H1_VERSION_5_SIZE == 920u ? 1 : -1];   /* must not move with the layout */
typedef char v6_is_1880_bytes[H1_VERSION_6_SIZE == 1880u ? 1 : -1];
typedef char v8_is_3160_bytes[H1_VERSION_8_SIZE == 3160u ? 1 : -1];
typedef char v9_is_3344_bytes[H1_VERSION_9_SIZE == 3344u ? 1 : -1];
typedef char v9_head_is_the_same[offsetof(H1V9, ip) == offsetof(H1State, ip) ? 1 : -1];
typedef char old_head_is_the_same[offsetof(H1Old, ip) == offsetof(H1State, ip) ? 1 : -1];
typedef char parts_of_v10_fit[1 + H1_V10_NINST * NALGO <= 255 && PART(NINST - 1, 8) == 1 + 16 * 9 + 8 ? 1 : -1];
typedef char the_slots_hold_the_instruments[NINST <= NSLOT && NSLOT * NALGO < 255 ? 1 : -1];
typedef char meta_holds_the_layers[H1_META_N == 6 + 3 * NLAYER ? 1 : -1];
typedef char v11_fits_a_store_object[sizeof(H1State) <= 3840u ? 1 : -1];
static void bytes(void *to, const uint8_t *from, uint32_t n)
{
    uint8_t *d = (uint8_t *)to;
    while (n--)
        *d++ = *from++;
}

/* the song's part of the state (the sequencer's settings, the steps, the layers) brought into range: after the
 * state, and after a loop's record that carries them (h1_loop_load) */
SMALL static void song_tidy(void)
{
    uint32_t n;
    int i, j;
    st.seq[0] &= 1;
    if (st.seq[1] > 7) st.seq[1] = 1;              /* bars: 1 to 128 (0.2.2 had 1 to 8) */
    if (st.seq[3] > 2) st.seq[3] = 1;
    if (st.seq[4] > 2) st.seq[4] = 1;
    if (st.seq[5] > 2) st.seq[5] = CLICK_REC;
    st.seq[6] &= 1;
    for (i = 0; i < NSTEP; i++)
        for (j = 0; j < NSNOTE; j++) {
            if (st.steps[i][j] > 128) st.steps[i][j] = 0;
            if (st.step_vel[i][j] > 127) st.step_vel[i][j] = 127;
            if (st.step_lay[i][j] > NLAYER) st.step_lay[i][j] = 0;
            if (!part_ok(st.step_part[i][j])) st.step_part[i][j] = 0;
        }
    for (i = 0; i < NLAYER; i++) {
        Layer *l = &st.layer[i];
        if (!part_ok(l->part)) {
            uint8_t *p = (uint8_t *)l;
            for (n = 0; n < sizeof *l; n++)
                p[n] = 0;
            continue;
        }
        l->open = 0;
        if (l->rsv[0] > 100) l->rsv[0] = 0;      /* how far the layer is turned down */
        l->rsv[1] &= LAY_MUTE | LAY_SOLO;
        for (j = 0; j < 4; j++) {
            if (l->knob[j] > 100) l->knob[j] = 100;
            if (l->env[j] > 100) l->env[j] = 100;
            l->lfo[j] = (uint8_t)iclamp(l->lfo[j], page_param(PG_LFO, j)->min, page_param(PG_LFO, j)->max);
        }
    }
    songp.on &= 1;                               /* SONG's parts */
    if (songp.n > NSONG) songp.n = 0;
    if (!songp.n) songp.on = 0;
}

/* the slots version 10 had, by what stands in them now */
static const uint8_t OLD_OF[NINST] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 16, 17, 15};
/* and where each of its instruments went. What was recorded on BARD, which is gone, goes on sounding on
 * TWANG (both plucked and bowed recordings). PLUNK is the last now. */
static const uint8_t NEW_OF[H1_V10_NINST] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 8, 12, 13, 16, 14, 15};
SMALL uint8_t part_v10(uint32_t p)
{
    p -= 1u;
    if (p >= H1_V10_NINST * NALGO)
        return 0;
    p = PART(NEW_OF[p / NALGO], p % NALGO);
    return part_ok(p) ? (uint8_t)p : 0;
}

static SMALL void parts_v10(void)                /* the steps' and the layers', in place */
{
    int i, j;
    for (i = 0; i < NSTEP; i++)
        for (j = 0; j < NSNOTE; j++)
            st.step_part[i][j] = part_v10(st.step_part[i][j]);
    for (i = 0; i < NLAYER; i++)
        st.layer[i].part = part_v10(st.layer[i].part);
}

/* every instrument's settings brought into range */
static SMALL void insts_tidy(void)
{
    int i, j, a, pg;
    for (i = 0; i < NINST; i++) {
        uint8_t keep = st.inst;
        st.inst = (uint8_t)i;
        for (j = 0; j < 4; j++) {
            if (st.ip[i].knob0[j] > 100) st.ip[i].knob0[j] = 100;
            for (a = 0; a < NALGO; a++)
                if (KNOBS(i, a)[j] > 100) KNOBS(i, a)[j] = 100;
        }
        if (st.ip[i].algo >= NALGOS(i)) st.ip[i].algo = 0;
        if (st.ip[i].mix[IP_CUT] > 100) st.ip[i].mix[IP_CUT] = 0;           /* (not a volume: full, rather than an instrument gone quiet) */
        for (pg = 1; pg < NPAGE; pg++)
            for (j = 0; j < 4; j++) {
                uint8_t *v = page_value(pg, j);
                *v = (uint8_t)iclamp(*v, page_param(pg, j)->min, page_param(pg, j)->max);
            }
        st.inst = keep;
    }
}

SMALL int h1_state_load(const void *blob, uint32_t size)
{
    const uint8_t *b = (const uint8_t *)blob;
    uint8_t *d = (uint8_t *)&st;
    uint32_t magic = 0, was, n, as_new = 0;
    int i, j, a, had;
    if (!blob)
        return -1;
    was = size == sizeof st ? H1_VERSION : size == H1_VERSION_9_SIZE ? 9u : size == H1_VERSION_8_SIZE ? 8u : size == H1_VERSION_6_SIZE ? 6u
        : size == H1_VERSION_5_SIZE ? 5u : size == H1_VERSION_4_SIZE ? 4u : 0u;
    if (!was)
        return -1;
    for (n = 0; n < 4u; n++)
        ((uint8_t *)&magic)[n] = b[n];
    if (was == H1_VERSION && b[offsetof(H1State, version)] == 10u)
        was = 10u;                               /* (the same tables, two more instruments in them) */
    if (magic != H1_MAGIC || b[offsetof(H1State, version)] != was)
        return -1;                               /* (refused: nothing has been touched) */
    if (was == H1_VERSION) {
        bytes(d, b, (uint32_t)sizeof st);
        had = st.ninst < NINST ? st.ninst : NINST;
    } else if (was == 10u) {
        bytes(d, b, (uint32_t)sizeof st);
        had = st.ninst < H1_V10_NINST ? st.ninst : H1_V10_NINST;
    } else if (was == 9u) {                      /* the same, table by table, into the longer ones */
        for (n = 0; n < sizeof st; n++)
            d[n] = 0;
        bytes(d, b, (uint32_t)offsetof(H1V9, ip));
        bytes(st.ip, b + offsetof(H1V9, ip), H1_V9_NSLOT * (uint32_t)sizeof(InstParams));
        bytes(st.ink, b + offsetof(H1V9, ink), H1_V9_NSLOT * 3u);
        st.ninst = b[offsetof(H1V9, ninst)];
        bytes(st.rsv, b + offsetof(H1V9, rsv), (uint32_t)sizeof st.rsv);
        bytes(st.steps, b + offsetof(H1V9, steps), (uint32_t)sizeof st.steps);
        bytes(st.step_part, b + offsetof(H1V9, step_part), (uint32_t)sizeof st.step_part);
        bytes(st.knob, b + offsetof(H1V9, knob), H1_V9_NSLOT * NALGO * 4u);
        bytes(st.step_vel, b + offsetof(H1V9, step_vel), (uint32_t)sizeof st.step_vel);
        bytes(st.step_lay, b + offsetof(H1V9, step_lay), (uint32_t)sizeof st.step_lay);
        bytes(st.layer, b + offsetof(H1V9, layer), (uint32_t)sizeof st.layer);
        had = st.ninst < H1_V9_NSLOT ? st.ninst : H1_V9_NSLOT;
    } else {
        /* An older state, of fourteen instruments of eight algorithms: each of its tables goes to the start
         * of this one's, and its parts are counted now. Before version 8 a step's notes have no velocity
         * (they play at full, as they did) and no layer (they follow their part, as they did), and LAYERS
         * comes on: recording over a loop on another instrument is what h1 does now. Before version 6 a
         * step held four notes, with in version 5 the part of each after all the notes, and an
         * instrument's algorithms shared four knobs, so every algorithm starts from where those stood and
         * nothing sounds different after the update. The ninth algorithm (HOOVER) starts as new. */
        const uint8_t *notes = b + offsetof(H1Old, steps);
        for (n = 0; n < sizeof st; n++)
            d[n] = 0;
        bytes(d, b, (uint32_t)offsetof(H1Old, ip));
        bytes(st.ip, b + offsetof(H1Old, ip), H1_OLD_NINST * (uint32_t)sizeof(InstParams));
        bytes(st.ink, b + offsetof(H1Old, ink), H1_OLD_NINST * 3u);
        if (was >= 6u) {
            bytes(st.steps, notes, (uint32_t)sizeof st.steps);
            bytes(st.step_part, b + offsetof(H1Old, step_part), (uint32_t)sizeof st.step_part);
            for (i = 0; i < (int)H1_OLD_NINST; i++)
                for (a = 0; a < (int)H1_OLD_NALGO; a++)
                    bytes(st.knob[i][a], b + offsetof(H1Old, knob) + ((uint32_t)i * H1_OLD_NALGO + (uint32_t)a) * 4u, 4u);
        } else {
            const uint8_t *parts = was >= 5u ? notes + NSTEP * H1_OLD_SNOTE : 0;
            for (i = 0; i < NSTEP; i++)
                for (j = 0; j < NSNOTE; j++) {
                    st.steps[i][j] = j < (int)H1_OLD_SNOTE ? notes[(uint32_t)i * H1_OLD_SNOTE + (uint32_t)j] : 0;
                    st.step_part[i][j] = parts && j < (int)H1_OLD_SNOTE ? parts[(uint32_t)i * H1_OLD_SNOTE + (uint32_t)j] : 0;
                }
            for (i = 0; i < (int)H1_OLD_NINST; i++)
                for (a = 0; a < (int)H1_OLD_NALGO; a++)
                    for (j = 0; j < 4; j++)
                        st.knob[i][a][j] = st.ip[i].knob0[j];
        }
        if (was >= 8u) {
            bytes(st.step_vel, b + offsetof(H1Old, step_vel), (uint32_t)sizeof st.step_vel);
            bytes(st.step_lay, b + offsetof(H1Old, step_lay), (uint32_t)sizeof st.step_lay);
            bytes(st.layer, b + offsetof(H1Old, layer), (uint32_t)sizeof st.layer);
        } else
            st.seq[6] = 1;
        for (i = 0; i < NSTEP; i++)
            for (j = 0; j < NSNOTE; j++)
                st.step_part[i][j] = PART_V8(st.step_part[i][j]);
        for (i = 0; i < NLAYER; i++)
            st.layer[i].part = PART_V8(st.layer[i].part);
        had = (int)H1_OLD_NINST;
    }
    if (was != H1_VERSION) {                     /* BARD out, those after it up, PLUNK last */
        int q;
        for (q = 0; q < NINST; q++) {
            int o;
            i = q == 15 ? 16 : q == 16 ? 15 : q;   /* (in place: PLUNK is taken before ACID goes where it stood) */
            o = OLD_OF[i];
            if (o >= had) {
                as_new |= 1u << i;
                continue;
            }
            st.ip[i] = st.ip[o];
            for (n = 0; n < 3u; n++)
                st.ink[i][n] = st.ink[o][n];
            for (a = 0; a < NALGO; a++)
                for (j = 0; j < 4; j++)
                    st.knob[i][a][j] = st.knob[o][a][j];
            if (was <= 8u)
                for (a = (int)H1_OLD_NALGO; a < NALGO; a++)
                    knobs_default(i, a);
        }
        st.inst = st.inst < H1_V10_NINST ? NEW_OF[st.inst] : 0;
        parts_v10();
        had = NINST;
    }
    for (i = 0; i < NSLOT; i++) {                /* instruments that came after the state was saved: as new */
        if (i < had && !(as_new >> i & 1u))
            continue;
        uint8_t *p = (uint8_t *)&st.ip[i];
        for (n = 0; n < sizeof st.ip[i]; n++)
            p[n] = 0;
        for (n = 0; n < 3u; n++)
            st.ink[i][n] = 0;
        for (a = 0; a < NALGO; a++)
            for (j = 0; j < 4; j++)
                st.knob[i][a][j] = 0;
        if (i < NINST)
            inst_default(i);
    }
    opt_unpack();                                /* (0.3.0 and before kept zeros there: every setting as it was) */
    st.ninst = NINST;
    st.version = H1_VERSION;
    if (st.inst >= NINST) st.inst = 0;
    st.octave = (int8_t)iclamp(st.octave, -2, 2);
    st.hud &= 1;
    insts_tidy();
    song_tidy();
    eng_init(0);
    ui_init();
    song_saved = song_hash();                    /* (the state has it: no record needed until it moves) */
    return 0;
}

int h1_instrument(void) { return st.inst; }
void h1_slot_take(int slot)
{
    song_slot = (uint8_t)(slot & 7);
    ui_loaded();
}
int h1_songs(void) { return songs_on; }
const char *h1_instrument_name(int i) { return i >= 0 && i < NINST ? insts[i]->name : ""; }
int h1_algorithm(void) { return st.ip[st.inst].algo; }
int h1_page(void) { return ui_page(); }
int h1_layers(void) { return st.seq[6] == 1; }
int h1_instrument_volume(int inst) { return inst >= 0 && inst < NINST ? INST_VOL(inst) : 0; }
void h1_two_cores(int (*run)(void (*fn)(uint32_t), uint32_t arg), int (*wait)(void)) { eng_two_cores(run, wait); }
int h1_instrument_count(void) { return NINST; }
const char *h1_knob_name(int inst, int k) { return inst >= 0 && inst < NINST && k >= 0 && k < 4 ? insts[inst]->knob[k] : ""; }
const char *h1_algo_name(int inst, int a) { return inst >= 0 && inst < NINST && a >= 0 && a < NALGOS(inst) ? insts[inst]->algo[a] : ""; }
uint32_t h1_voices_active(void) { return eng_voices(); }
int h1_silent(void) { return eng_silent(); }
void h1_load(int pct) { eng_load(pct); }
int h1_screen(void) { return opt[OPT_SCREEN]; }
int h1_midi_channel(void) { return opt[OPT_CHAN]; }
int h1_volume_cap(void) { return 1000 - 100 * opt[OPT_MAXVOL]; }

void h1_ink(int inst, uint8_t rgb[3])
{
    int i;
    for (i = 0; i < 3; i++)
        rgb[i] = inst >= 0 && inst < NINST ? st.ink[inst][i] : 255;
}

void h1_set_ink(int inst, uint8_t r, uint8_t g, uint8_t b)
{
    if (inst < 0 || inst >= NINST)
        return;
    st.ink[inst][0] = r;
    st.ink[inst][1] = g;
    st.ink[inst][2] = b;
}

/* ---- the loop, saved apart (h1.h) ---------------------------------------------------------------- */
static uint32_t loop_saved_gen, loop_given_gen;

/* The song (0.3.3): what goes with the loop besides its notes, the sequencer's settings, the steps and the
 * layers, saved with it in its record (h1_song). The state holds them too, but the state is saved only once
 * nothing sounds, so a pattern or a layer made while the loop played was lost at a power-off (#39, #71). */
#define SONG_MAGIC 0x47533148u                   /* "H1SG" */
static const struct { uint8_t *p; uint16_t n; } song_parts[] = {
    {st.seq, sizeof st.seq}, {&st.steps[0][0], sizeof st.steps}, {&st.step_part[0][0], sizeof st.step_part},
    {&st.step_vel[0][0], sizeof st.step_vel}, {&st.step_lay[0][0], sizeof st.step_lay},
    {(uint8_t *)st.layer, sizeof st.layer},
    {(uint8_t *)&songp, sizeof songp},           /* (0.4.0: SONG's parts; a 0.3.3 record ends before them) */
};
#define SONG_N0 (4u + sizeof st.seq + 4u * sizeof st.steps + sizeof st.layer)
#define SONG_N (SONG_N0 + sizeof songp)
typedef char song_is_h1s[SONG_N == H1_SONG_MAX && sizeof songp == 36u ? 1 : -1];

static uint32_t song_hash(void)                  /* FNV-1a: it moves when any of it does */
{
    uint32_t h = 2166136261u, i, k;
    for (i = 0; i < sizeof song_parts / sizeof song_parts[0]; i++)
        for (k = 0; k < song_parts[i].n; k++)
            h = (h ^ song_parts[i].p[k]) * 16777619u;
    return (h ^ song_slot) * 16777619u;          /* (and which slot it is of) */
}

const void *h1_song(uint32_t *size)
{
    static uint8_t b[SONG_N];
    uint32_t i, at = 4;
    b[0] = (uint8_t)SONG_MAGIC; b[1] = (uint8_t)(SONG_MAGIC >> 8); b[2] = (uint8_t)(SONG_MAGIC >> 16); b[3] = (uint8_t)(SONG_MAGIC >> 24);
    for (i = 0; i < sizeof song_parts / sizeof song_parts[0]; at += song_parts[i].n, i++)
        bytes(b + at, song_parts[i].p, song_parts[i].n);
    *size = SONG_N;
    return b;
}

const void *h1_loop(uint32_t *size)
{
    uint32_t n;
    const void *p;
    loop_given_gen = eng_loop_gen();
    song_given = song_hash();
    p = eng_loop_blob(&n);
    if (size)
        *size = n;
    return p;
}

SMALL const void *h1_loop_export(uint32_t *size, uint8_t meta[H1_META_N])
{
    uint32_t n;
    const void *p = eng_loop_blob(&n);
    int i;
    meta[0] = 1;
    meta[1] = st.glo[0];
    meta[2] = st.seq[2];
    meta[3] = st.seq[1];
    meta[4] = st.glo[1];
    meta[5] = NINST;
    for (i = 0; i < NLAYER; i++) {
        meta[6 + i] = st.layer[i].part;
        meta[22 + i] = st.layer[i].rsv[0];
        meta[38 + i] = st.layer[i].rsv[1];
    }
    if (size)
        *size = n;
    return p;
}

int h1_loop_load(const void *blob, uint32_t size)
{
    const uint8_t *b = (const uint8_t *)blob;
    uint32_t at = size >= 12u ? 12u + 8u * ((uint32_t)b[6] | (uint32_t)b[7] << 8) : size, i;
    int r;
    uint32_t np = sizeof song_parts / sizeof song_parts[0];
    songp.on = songp.n = 0;
    songp.known = 0;
    if (size >= at + SONG_N0 && b[at] == (uint8_t)SONG_MAGIC && b[at + 1] == (uint8_t)(SONG_MAGIC >> 8)
        && b[at + 2] == (uint8_t)(SONG_MAGIC >> 16) && b[at + 3] == (uint8_t)(SONG_MAGIC >> 24)) {
        if (size < at + SONG_N)
            np--;                                /* (0.3.3's: no parts) */
        for (at += 4u, i = 0; i < np; at += song_parts[i].n, i++)
            bytes(song_parts[i].p, b + at, song_parts[i].n);
        if (size >= 12u && b[4] < 3)             /* (one of before 0.03, its parts counted with BARD and PLUNK) */
            parts_v10();
        song_tidy();                             /* (the record's song before its notes: they name its layers) */
    }
    r = eng_loop_load(b, size);
    loop_saved_gen = eng_loop_gen();
    song_saved = song_hash();
    return r;
}

/* ---- a whole recording, for a slot of SONGS (songs.c): the loop, the song, and then what they sound like: the
 * instruments' settings, the tempo and the keys. (BRIGHT and TUNE are the box's, not a song's.) --------------- */
uint8_t song_slot;
#define TONE_MAGIC 0x54314D4Fu                   /* "OM1T" */
#define TONE_HEAD 16u
#define TONE_N (TONE_HEAD + NINST * (uint32_t)sizeof(InstParams) + NINST * NALGO * 4u)
typedef char a_record_fits[H1_LOOP_MAX + H1_SONG_MAX + TONE_N <= H1_REC_MAX ? 1 : -1];
static struct { const uint8_t *p; uint32_t n; } rec[5];
static uint8_t tone_head[TONE_HEAD];
static SMALL void wr_tone(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        tone_head[i] = (uint8_t)(TONE_MAGIC >> (8 * i));
        tone_head[8 + i] = st.keys[i];
    }
    tone_head[4] = NINST;
    tone_head[5] = st.inst;
    tone_head[6] = (uint8_t)st.octave;
    tone_head[12] = st.glo[0];
    tone_head[13] = st.glo[1];
}

SMALL uint32_t h1_rec_size(void)
{
    uint32_t i, all = 0;
    rec[0].p = eng_loop_blob(&rec[0].n);
    rec[1].p = (const uint8_t *)h1_song(&rec[1].n);
    wr_tone();
    rec[2].p = tone_head;
    rec[2].n = TONE_HEAD;
    rec[3].p = (const uint8_t *)st.ip;
    rec[3].n = NINST * (uint32_t)sizeof(InstParams);
    rec[4].p = &st.knob[0][0][0];
    rec[4].n = NINST * NALGO * 4u;
    for (i = 0; i < 5u; i++)
        all += rec[i].n;
    return all;
}

void h1_rec_read(uint32_t at, uint8_t *to, uint32_t n)
{
    uint32_t i = 0;
    while (n) {
        while (i < 5u && at >= rec[i].n)
            at -= rec[i++].n;
        *to++ = i < 5u ? rec[i].p[at++] : 0u;
        n--;
    }
}

int h1_rec_empty(void)
{
    uint16_t n[16];
    return !eng_song_shape(n);
}

SMALL void song_blank(void)
{
    uint32_t i, k;
    uint8_t none[12];
    eng_hold(1);
    for (i = 1; i < sizeof song_parts / sizeof song_parts[0]; i++)   /* (all but the sequencer's settings) */
        for (k = 0; k < song_parts[i].n; k++)
            song_parts[i].p[k] = 0;
    bytes(none, (const uint8_t *)eng_loop_blob(&k), 12u);
    none[6] = none[7] = 0;                       /* (the loop there is, with no events in it) */
    eng_loop_load(none, 12);
    eng_hold(0);
}

SMALL int h1_rec_load(const uint8_t *b, uint32_t n, int slot)
{
    uint32_t at, k;
    int r = 0, was = st.inst;
    if (!b) {                                    /* a new cassette: nothing on it, and everything as it came (0.07) */
        song_blank();
        settings_default();
        st.seq[1] = st.seq[3] = st.seq[4] = 1;   /* (2 bars, 1/16, 1/16, 4/4) */
        st.seq[2] = 0;
        eng_post(EV_UNLATCH, 0);
    } else {
        eng_hold(1);
        r = h1_loop_load(b, n);
        at = 12u + 8u * ((uint32_t)b[6] | (uint32_t)b[7] << 8) + SONG_N;
        if (!r && n >= at + TONE_HEAD && b[at] == (uint8_t)TONE_MAGIC && b[at + 1] == (uint8_t)(TONE_MAGIC >> 8)
            && b[at + 2] == (uint8_t)(TONE_MAGIC >> 16) && b[at + 3] == (uint8_t)(TONE_MAGIC >> 24) && b[at + 4] <= NINST
            && n >= at + TONE_HEAD + b[at + 4] * ((uint32_t)sizeof(InstParams) + NALGO * 4u)) {
            const uint8_t *t = b + at;       /* (0.03 kept sixteen: those after them stay as they are) */
            uint32_t ni = t[4];
            if (songs_on)                        /* (left already for another instrument: that one stays) */
                st.inst = t[5] < NINST ? t[5] : 0;
            st.octave = (int8_t)iclamp((int8_t)t[6], -2, 2);
            for (k = 0; k < 4u; k++)
                st.keys[k] = t[8 + k];
            st.glo[0] = t[12];
            st.glo[1] = t[13];
            bytes(st.ip, t + TONE_HEAD, ni * (uint32_t)sizeof(InstParams));
            bytes(st.knob, t + TONE_HEAD + ni * sizeof(InstParams), ni * NALGO * 4u);
            insts_tidy();
        }
        eng_hold(0);
        if (st.inst != was)
            eng_post(EV_INST, st.inst);
        eng_post(EV_UNLATCH, 0);
    }
    song_slot = (uint8_t)(slot & 7);
    song_saved = ~song_hash();                   /* (the ring has the last one: this one is news to it) */
    ui_loaded();
    return r;
}

uint32_t h1_loop_gen(void) { return eng_loop_gen(); }
int h1_loop_room(void) { return (NLEV - eng_loop_used()) / 2; }
int h1_loop_quiet(void) { return eng_loop_quiet(); }
int h1_loop_dirty(void) { return (eng_loop_gen() != loop_saved_gen || song_hash() != song_saved) && !eng_loop_taking(); }
void h1_loop_saved(void) { loop_saved_gen = loop_given_gen; song_saved = song_given; }
void h1_midi_out(void (*fn)(uint8_t status, uint8_t d1, uint8_t d2)) { eng_midi_fn = fn; }

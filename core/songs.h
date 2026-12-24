/* OM-1 - SONGS: eight places, each of which keeps a whole recording. It stands among the instruments (PRESETS, after
 * the last one), makes no sound, and leaves the instrument that was in hand as it was. */
#pragma once
#include "internal.h"

#define NSLOTS H1_NSLOTS
#define PG_SONGS NPAGE                           /* its four knobs, as a page of their own (ui.c, page_param) */
extern const ParamDef song_params[4];
uint8_t *song_value(int i);
extern int songs_on;                             /* SONGS is up */
extern const uint8_t SONG_INK[3];
extern const uint8_t SONG_KEY[NSLOTS];           /* the white keys that pick */
void songs_init(void);
void songs_up(int on);
void songs_turn(int d);                          /* ALGORITHM */
int songs_key(int key, int copy);                /* a key; copy: EDIT is down */
void songs_pick(int slot, int now);
int songs_at(void);                              /* the slot shown: the one in hand, or the one being turned to */
void songs_save(void);
void songs_clear(void);
int songs_busy(void);                            /* a song is on its way in or out: hands off */
void songs_frame(f32 dt);                        /* every frame, shown or not */
void songs_draw(const Vis *vis, const SeqInfo *q);
uint32_t songs_leds(int blink);

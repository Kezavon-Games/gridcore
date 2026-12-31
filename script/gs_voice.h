/* The pilots' talk: which speech events a change of the board fires.
 *
 * The events, their odds and their casts are those of the game's
 * personalities/dialogs.lua (VE_Info). When the ENGINE fires them comes from
 * the recorder's log of TriggerVoiceEvent beside the states before and after
 * it (300 logs, docs/research/visual-backlog.md "speech events").
 * No text here: a line is found by the caller. Presentation only. */
#ifndef GS_VOICE_H
#define GS_VOICE_H

#include "gc_state.h"

#define GS_VOICE_PAWNS GC_PAWN_MAX

/* what the detector needs of a board (a copy of the whole state is too slow for each frame) */
typedef struct {
    int16_t turn, power, n;
    struct {
        int32_t id;
        uint32_t flags;
        int16_t health;
        int8_t team, x, y;
        char type[GC_TYPE_LEN];
    } p[GS_VOICE_PAWNS];
    struct {
        uint16_t flags;
        int8_t terrain, health, pad; /* pad: a teleporter, 1 on */
    } t[GC_BOARD_MAX * GC_BOARD_MAX];
    int8_t w, h;
} GsVoiceSnap;

#define GS_VOICE_CEO 2000 /* PAWN_ID_CEO */
typedef struct {
    char id[40];
    int who; /* the pawn that speaks first; -1: any (the game picks); GS_VOICE_CEO */
} GsVoiceEv;

typedef struct {
    int attacker;        /* the mech that acts now, -1: the enemy phase or the environment */
    const char *mission; /* the live mission's ID ("Mission_Train"), "" unknown */
    int env;             /* 1: the environment acts (not a Vek) */
} GsVoiceCtx;

typedef struct {
    const char *id;
    int odds;                 /* percent */
    const char *main, *other; /* the entries (one is picked); both NULL: the event's own name */
    int dialog;               /* 1: a Dialog: both lines, one after the other */
} GsVoiceRow;

/* The event's row; an event that is not in the game's list has 100 % and its own name. */
GsVoiceRow gs_voice_row(const char *id);

void gs_voice_snap(GsVoiceSnap *s, const GcState *st);
int gs_voice_same(const GsVoiceSnap *s, const GcState *st);

/* The events between two boards, the most important first; at most CAP. A
 * change that is no play (a reset, an undo, a new battle) gives none. */
int gs_voice_events(const GsVoiceSnap *a, const GsVoiceSnap *b, const GsVoiceCtx *cx, GsVoiceEv *out, int cap);

#endif

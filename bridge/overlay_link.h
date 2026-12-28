/* What the bridge hands to the Nearest Chests overlay (overlay/). Plain layouts, shared by both sides. */
#ifndef LINK_NOTES_OVERLAY_LINK_H
#define LINK_NOTES_OVERLAY_LINK_H

/* Live position: one UDP datagram per update to 127.0.0.1. Never leaves the console. */
#define LN_POS_PORT  8768u
#define LN_POS_MAGIC 0x50534e4cu /* "LNSP" */

/* Rewritten after each game save. The header goes in last, so a partial file fails the checksum. */
#define LN_STATE_PATH    "/kaihen/config/link-notes-state.bin"
#define LN_STATE_MAGIC   0x54534e4cu /* "LNST" */
#define LN_STATE_VERSION 4u
#define LN_MAX_FLAGS     64u
#define LN_MAX_GUIDS     65536u
#define LN_MAX_NEEDS     8u
#define LN_MAX_CHESTS    1024u
#define LN_MAX_QUESTS    320u
#define LN_MAX_WATCH     512u /* quests, then the on/off flags their places depend on */
#define LN_MAX_KOROKS    1024u

/* About once a second, same port: the game's flags right now. Needs no save. */
#define LN_LIVE_MAGIC 0x564c4e4cu /* "LNLV" */

/* How far every quest is, on the same port: when that changes, and every few seconds. */
#define LN_QUEST_MAGIC 0x4c514e4cu /* "LNQL" */
#define LN_UNKNOWN     0xffffffffu /* this flag could not be read: keep what the save said */

/* Which koroks were found, in the same way. */
#define LN_KOROK_MAGIC 0x4c4b4e4cu /* "LNKL" */

/* What the player follows, shared by the overlay and the phone app: the bridge passes it on. Every
 * change gets a higher number, odd ones from the overlay and even ones from the app, so the newest
 * one counts on both. The bridge sends its copy every few seconds; an overlay with a newer one
 * answers with that, and with the same cookie: nobody on the network can know it. */
#define LN_CHOICE_MAGIC 0x48434e4cu /* "LNCH" */
#define LN_MAX_SKIPS    64u

enum { LnLayer_Surface = 0, LnLayer_Sky = 1, LnLayer_Depths = 2 };

typedef struct {
    unsigned int magic;
    unsigned int seq;
    unsigned int pos[3];   /* float bits: x (east), y (up), z (south) */
    unsigned int front[3]; /* float bits */
    unsigned int layer;    /* LnLayer_* */
} LnPosPacket;

typedef struct {
    unsigned int magic;
    unsigned int table_id;               /* both sides must be built from the same chest list */
    unsigned int progress[LN_MAX_NEEDS]; /* current value of each quest flag chests wait for */
    unsigned int opened[LN_MAX_CHESTS / 32u];
} LnLivePacket;

/* Sent up to value[count]. */
typedef struct {
    unsigned int magic;
    unsigned int table_id;             /* both sides must be built from the same quest list */
    unsigned int count;
    unsigned int value[LN_MAX_WATCH]; /* name hash of the step each quest is on, 0 = not in this game; then the on/off flags */
} LnQuestPacket;

typedef struct {
    unsigned int magic;
    unsigned int table_id;                   /* both sides must be built from the same korok list */
    unsigned int found[LN_MAX_KOROKS / 32u];
} LnKorokPacket;

/* Sent up to skip[count]. */
typedef struct {
    unsigned int magic;
    unsigned int cookie;
    unsigned int rev;   /* 0 = nothing was chosen yet */
    unsigned int goal;  /* flag of the quest to follow, 0 = none */
    unsigned int only;  /* without a quest: 0 the closest of `kinds`, 1-5 one kind of chest, 6 all chests, 7 koroks, 8 Addison's signs, 9 voice memories */
    unsigned int kinds; /* bits: quests, koroks, outfits, weapons, old maps, Sage's Wills, other chests, Addison's signs, voice memories */
    unsigned int count;
    unsigned int skip[LN_MAX_SKIPS][2]; /* 64-bit keys of skipped targets, high word first; the oldest one first */
} LnChoicePacket;
#define LN_CHOICE_SIZE(count) (28u + 8u * (count))
#define LN_CHOICE_ONLYS 10u
#define LN_CHOICE_KINDS 0x1ffu

/* A whole packet with values that make sense. */
static inline int ln_choice_ok(const LnChoicePacket *p, long long size) {
    return size >= 28 && p->magic == LN_CHOICE_MAGIC && p->count <= LN_MAX_SKIPS && size == (long long)LN_CHOICE_SIZE(p->count) &&
           p->only < LN_CHOICE_ONLYS && p->kinds <= LN_CHOICE_KINDS;
}

/* Which Voice Memories were heard, shared by the overlay and the phone app like LnChoicePacket. */
#define LN_MAX_VOICES  256u
#define LN_VOICE_WORDS (LN_MAX_VOICES / 32u)
#define LN_VOICE_MAGIC 0x4d564e4cu /* "LNVM" */

typedef struct {
    unsigned int magic;
    unsigned int cookie;
    unsigned int rev;                    /* 0 = none; even = phone, odd = overlay */
    unsigned int heard[LN_VOICE_WORDS];  /* bit i = voice memory i heard (0..239) */
} LnVoicePacket;

static inline int ln_voice_ok(const LnVoicePacket *p, long long size) {
    return size == (long long)sizeof(LnVoicePacket) && p->magic == LN_VOICE_MAGIC;
}

typedef struct { unsigned int flag, value; } LnProgress;

/* Followed by guid_count unsigned 64-bit actor hashes, then quest_count values: the step each quest
 * is on (0 = not in the save), then the on/off flags that the quests' places depend on,
 * then one bit for each of korok_count koroks, in whole words: found. */
typedef struct {
    unsigned int magic;
    unsigned int version;
    unsigned int slot;     /* 0 = Save Slot 1, 1 = Save Slot 2 */
    unsigned int file;     /* slot_0N */
    unsigned int playtime;
    unsigned int has_pos;
    unsigned int pos[3];   /* float bits, where the game was saved */
    unsigned int flag_count;
    unsigned int guid_count;
    unsigned int checksum; /* FNV-1a over the GUID words, the quest values and korok bits, then the header words with checksum = 0 */
    unsigned int flags[LN_MAX_FLAGS]; /* mod flags found in the save */
    LnProgress progress[LN_MAX_NEEDS]; /* quest flags chests wait for, 0 = not in the save */
    unsigned int quest_table_id;
    unsigned int quest_count;
    unsigned int korok_table_id;
    unsigned int korok_count;
} LnStateHeader;

#define LN_FNV_START 0x811c9dc5u
static inline unsigned int ln_fnv(unsigned int h, const void *data, unsigned int bytes) {
    const unsigned int *w = (const unsigned int *)data;
    for (unsigned int i = 0; i < bytes / 4u; i++) h = (h ^ w[i]) * 0x01000193u;
    return h;
}

#endif

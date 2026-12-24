/* What the bridge hands to the Nearest Chests overlay (overlay/). Plain layouts, shared by both sides. */
#ifndef LINK_NOTES_OVERLAY_LINK_H
#define LINK_NOTES_OVERLAY_LINK_H

/* Live position: one UDP datagram per update to 127.0.0.1. Never leaves the console. */
#define LN_POS_PORT  8768u
#define LN_POS_MAGIC 0x50534e4cu /* "LNSP" */

/* Rewritten after each game save. The header goes in last, so a partial file fails the checksum. */
#define LN_STATE_PATH    "/kaihen/config/link-notes-state.bin"
#define LN_STATE_MAGIC   0x54534e4cu /* "LNST" */
#define LN_STATE_VERSION 2u
#define LN_MAX_FLAGS     64u
#define LN_MAX_GUIDS     65536u
#define LN_MAX_NEEDS     8u
#define LN_MAX_CHESTS    1024u

/* About once a second, same port: the game's flags right now. Needs no save. */
#define LN_LIVE_MAGIC 0x564c4e4cu /* "LNLV" */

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

typedef struct { unsigned int flag, value; } LnProgress;

/* Followed by guid_count unsigned 64-bit actor hashes. */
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
    unsigned int checksum; /* FNV-1a over the GUID words, then the header words with checksum = 0 */
    unsigned int flags[LN_MAX_FLAGS]; /* mod flags found in the save */
    LnProgress progress[LN_MAX_NEEDS]; /* quest flags chests wait for, 0 = not in the save */
} LnStateHeader;

#define LN_FNV_START 0x811c9dc5u
static inline unsigned int ln_fnv(unsigned int h, const void *data, unsigned int bytes) {
    const unsigned int *w = (const unsigned int *)data;
    for (unsigned int i = 0; i < bytes / 4u; i++) h = (h ^ w[i]) * 0x01000193u;
    return h;
}

#endif

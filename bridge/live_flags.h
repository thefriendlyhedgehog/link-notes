/* Reads the game's own save flags from memory: which chests are open and how far a quest is,
 * without waiting for a save. Only reads. Works on the one game build whose layout is known
 * (LN_GAME_BUILD); on any other the overlay goes by the last save. No console code here, so
 * overlay/tests runs it on a PC. The includer provides is_readable(). */
#ifndef LINK_NOTES_LIVE_FLAGS_H
#define LINK_NOTES_LIVE_FLAGS_H

/* main of the Switch 2 Edition, first 8 bytes of its build id and where it sits in memory. */
#define LN_GAME_BUILD     0x9029fff85243c86full
#define LN_GAME_BUILD_AT  0x36a37a0u
#define LN_GAME_FLAGS_PTR 0x3aa31a8u /* address of the variable that points to the flag manager */

/* Flag manager fields. */
#define LN_ENUM_COUNT  0x250u /* 0x38-byte entries, value (a name hash) at 0x1c */
#define LN_ENUM_LIST   0x258u
#define LN_ENUM_INDEX  0x260u /* hash table of {name hash, entry number}, 0 = free */
#define LN_ENUM_SLOTS  0x26cu
#define LN_KEYED_COUNT 0xc58u /* {u64 key, u32, u8 value} sorted by key: chests, enemies, ... */
#define LN_KEYED_LIST  0xc60u

typedef struct { u64 key; u32 save; u8 value, state[3]; } LnKeyedFlag;

static inline u32 ln_u32(u64 at) { return *(const volatile u32 *)(uintptr_t)at; }
static inline u64 ln_u64(u64 at) { return *(const volatile u64 *)(uintptr_t)at; }

/* The flag manager, or 0 while there is none or the game build is not the known one. */
static u64 ln_flag_manager(u64 main_base) {
    if (!is_readable(main_base + LN_GAME_BUILD_AT, 8) || ln_u64(main_base + LN_GAME_BUILD_AT) != LN_GAME_BUILD) return 0;
    if (!is_readable(main_base + LN_GAME_FLAGS_PTR, 8)) return 0;
    const u64 var = ln_u64(main_base + LN_GAME_FLAGS_PTR);
    if (!var || !is_readable(var, 8)) return 0;
    const u64 mgr = ln_u64(var);
    return mgr && is_readable(mgr, LN_KEYED_LIST + 8u) ? mgr : 0;
}

/* Sets bit i of `opened` for every open chest i. Returns 0 if the list is missing or a chest is
 * not in it (a mod that is not installed): then *found says how many were. */
static int ln_read_opened(u64 mgr, const u64 *guids, u32 count, u32 *opened, u32 *found) {
    *found = 0;
    const u32 n = ln_u32(mgr + LN_KEYED_COUNT);
    const u64 at = ln_u64(mgr + LN_KEYED_LIST);
    if (!at || n < 2u || n > 0x100000u) return 0;
    if (!is_readable(at, sizeof(LnKeyedFlag)) || !is_readable(at + (n - 1u) * sizeof(LnKeyedFlag), sizeof(LnKeyedFlag))) return 0;
    const volatile LnKeyedFlag *list = (const volatile LnKeyedFlag *)(uintptr_t)at;
    for (u32 i = 0; i < (count + 31u) / 32u; i++) opened[i] = 0;
    static u32 place[LN_MAX_CHESTS]; /* where each chest was last time; it rarely moves */
    for (u32 i = 0; i < count && i < LN_MAX_CHESTS; i++) {
        u32 lo = place[i], hi = n;
        if (lo < n && list[lo].key == guids[i]) hi = lo;
        else lo = 0;
        while (lo < hi) {
            const u32 mid = lo + (hi - lo) / 2u;
            if (list[mid].key < guids[i]) lo = mid + 1u;
            else hi = mid;
        }
        if (lo == n || list[lo].key != guids[i]) continue;
        place[i] = lo;
        ++*found;
        if (list[lo].value & 1u) opened[i / 32u] |= 1u << (i % 32u);
    }
    return *found != 0;
}

/* Current value of a quest-progress flag, or 0. */
static u32 ln_read_progress(u64 mgr, u32 flag) {
    const u32 count = ln_u32(mgr + LN_ENUM_COUNT), slots = ln_u32(mgr + LN_ENUM_SLOTS);
    const u64 list = ln_u64(mgr + LN_ENUM_LIST), index = ln_u64(mgr + LN_ENUM_INDEX);
    if (!flag || !list || !index || !slots || slots > 0x100000u || count > 0x100000u) return 0;
    for (u32 i = 0, s = flag % slots; i < slots; i++, s = s + 1u < slots ? s + 1u : 0u) {
        const u64 slot = index + s * 8ull;
        if (!is_readable(slot, 8)) return 0;
        const u32 key = ln_u32(slot), entry = ln_u32(slot + 4u);
        if (!key) return 0;
        if (key != flag) continue;
        const u64 value = list + entry * 0x38ull + 0x1cu;
        return entry < count && is_readable(value, 4) ? ln_u32(value) : 0;
    }
    return 0;
}

/* The same for many flags at once: the game's lists are checked once, not per flag, so all quests
 * together cost two memory queries and a few thousand reads. Returns how many the game has. */
static u32 ln_read_quests(u64 mgr, const u32 *flags, u32 n, u32 *out) {
    const u32 count = ln_u32(mgr + LN_ENUM_COUNT), slots = ln_u32(mgr + LN_ENUM_SLOTS);
    const u64 list = ln_u64(mgr + LN_ENUM_LIST), index = ln_u64(mgr + LN_ENUM_INDEX);
    u32 found = 0;
    for (u32 q = 0; q < n; q++) out[q] = 0;
    if (!list || !index || !slots || !count || slots > 0x100000u || count > 0x100000u) return 0;
    if (!is_readable(index, slots * 8ull) || !is_readable(list, count * 0x38ull)) return 0;
    for (u32 q = 0; q < n; q++) {
        for (u32 i = 0, s = flags[q] % slots; i < slots; i++, s = s + 1u < slots ? s + 1u : 0u) {
            const u32 key = ln_u32(index + s * 8ull);
            if (!key) break;
            if (key != flags[q]) continue;
            const u32 entry = ln_u32(index + s * 8ull + 4u);
            if (entry < count) out[q] = ln_u32(list + entry * 0x38ull + 0x1cu);
            break;
        }
        found += out[q] != 0;
    }
    return found;
}

#endif

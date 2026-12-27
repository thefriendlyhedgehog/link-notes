package com.linknotes.local;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

public final class SaveParser {
    private static final int HEADER_MAGIC = 0x01020304;
    private static final int TABLE_START = 0x28;
    private static final int SAVE_TYPE_HASH = 0xA3DB7114;
    private static final int PLAYTIME_HASH = 0xE573F564;

    private static final int STATUS_CLEAR = 1654019904;
    private static final int STATUS_OPEN = 404286466;
    private static final int STATUS_ENTER = 2121473774;

    private static final int SAVE_POS_HASH = mmh3("PlayerStatus.SavePos", 0);
    private static final int RUPEE_HASH = mmh3("Pouch.Rupee", 0);

    private static final String[] CATEGORY_ORDER = {
            "shrine", "lightroot", "hidden_korok", "carry_korok", "bubbul",
            "cave", "well", "chasm", "skyview_tower", "location",
            "sages_will", "old_map", "addison_sign", "dragon_tear", "great_fairy",
            "schema_stone", "yiga_schematic", "hinox", "talus", "molduga",
            "flux_construct", "frox", "gleeok"
    };

    private static final Map<String, String> CATEGORY_LABELS = new HashMap<>();
    private static final Set<String> MAP_CATS = new HashSet<>();

    static {
        CATEGORY_LABELS.put("shrine", "Shrines");
        CATEGORY_LABELS.put("lightroot", "Lightroots");
        CATEGORY_LABELS.put("hidden_korok", "Koroks (Hidden)");
        CATEGORY_LABELS.put("carry_korok", "Korok Friends");
        CATEGORY_LABELS.put("bubbul", "Bubbulfrogs");
        CATEGORY_LABELS.put("cave", "Caves");
        CATEGORY_LABELS.put("well", "Wells");
        CATEGORY_LABELS.put("chasm", "Chasms");
        CATEGORY_LABELS.put("skyview_tower", "Skyview Towers");
        CATEGORY_LABELS.put("location", "Named Locations");
        CATEGORY_LABELS.put("sages_will", "Sage's Wills");
        CATEGORY_LABELS.put("old_map", "Old Maps");
        CATEGORY_LABELS.put("addison_sign", "Addison Signs");
        CATEGORY_LABELS.put("dragon_tear", "Dragon's Tears");
        CATEGORY_LABELS.put("great_fairy", "Fairy Fountains");
        CATEGORY_LABELS.put("schema_stone", "Schema Stones");
        CATEGORY_LABELS.put("yiga_schematic", "Yiga Schematics");
        CATEGORY_LABELS.put("hinox", "Hinox & Stalnox");
        CATEGORY_LABELS.put("talus", "Stone Talus");
        CATEGORY_LABELS.put("molduga", "Molduga");
        CATEGORY_LABELS.put("flux_construct", "Flux Construct");
        CATEGORY_LABELS.put("frox", "Frox");
        CATEGORY_LABELS.put("gleeok", "Gleeok");

        String[] mc = {"shrine", "lightroot", "hidden_korok", "carry_korok",
                "cave", "well", "chasm", "skyview_tower", "location", "dragon_tear", "great_fairy"};
        for (String c : mc) MAP_CATS.add(c);
    }

    public static int mmh3(String text, int seed) {
        byte[] key = text.getBytes(StandardCharsets.UTF_8);
        int h = seed;
        final int c1 = 0xCC9E2D51;
        final int c2 = 0x1B873593;
        int n = key.length / 4;
        for (int i = 0; i < n; i++) {
            int off = i * 4;
            int k = (key[off] & 0xFF)
                    | ((key[off + 1] & 0xFF) << 8)
                    | ((key[off + 2] & 0xFF) << 16)
                    | ((key[off + 3] & 0xFF) << 24);
            k *= c1;
            k = Integer.rotateLeft(k, 15);
            k *= c2;
            h ^= k;
            h = Integer.rotateLeft(h, 13);
            h = h * 5 + 0xE6546B64;
        }
        int tailOff = n * 4;
        int tailLen = key.length - tailOff;
        int k = 0;
        if (tailLen >= 3) k ^= (key[tailOff + 2] & 0xFF) << 16;
        if (tailLen >= 2) k ^= (key[tailOff + 1] & 0xFF) << 8;
        if (tailLen >= 1) {
            k ^= (key[tailOff] & 0xFF);
            k *= c1;
            k = Integer.rotateLeft(k, 15);
            k *= c2;
            h ^= k;
        }
        h ^= key.length;
        h ^= (h >>> 16);
        h *= 0x85EBCA6B;
        h ^= (h >>> 13);
        h *= 0xC2B2AE35;
        h ^= (h >>> 16);
        return h;
    }

    private static int readU32LE(byte[] buf, int off) {
        return (buf[off] & 0xFF)
                | ((buf[off + 1] & 0xFF) << 8)
                | ((buf[off + 2] & 0xFF) << 16)
                | ((buf[off + 3] & 0xFF) << 24);
    }

    private static long readU64LE(byte[] buf, int off) {
        long lo = readU32LE(buf, off) & 0xFFFFFFFFL;
        long hi = readU32LE(buf, off + 4) & 0xFFFFFFFFL;
        return lo | (hi << 32);
    }

    private static final class ExtractedSave {
        final byte[] buf;
        final String entryName;
        ExtractedSave(byte[] buf, String entryName) {
            this.buf = buf;
            this.entryName = entryName;
        }
    }

    private static ExtractedSave extractProgressSav(byte[] raw) throws Exception {
        if (raw.length >= 4 && readU32LE(raw, 0) == HEADER_MAGIC) {
            return new ExtractedSave(raw, "progress.sav");
        }
        if (raw.length >= 2 && raw[0] == 'P' && raw[1] == 'K') {
            Pattern slotPat = Pattern.compile("slot_(\\d+)/progress\\.sav$", Pattern.CASE_INSENSITIVE);
            byte[] bestBytes = null;
            String bestName = null;
            int bestScore = -2;
            try (ZipInputStream zis = new ZipInputStream(new ByteArrayInputStream(raw))) {
                ZipEntry ze;
                while ((ze = zis.getNextEntry()) != null) {
                    if (ze.isDirectory()) continue;
                    String name = ze.getName().replace('\\', '/');
                    if (!name.toLowerCase().endsWith("progress.sav")) continue;
                    ByteArrayOutputStream baos = new ByteArrayOutputStream();
                    byte[] tmp = new byte[16384];
                    int r;
                    while ((r = zis.read(tmp)) > 0) baos.write(tmp, 0, r);
                    byte[] data = baos.toByteArray();
                    Matcher m = slotPat.matcher(name);
                    int score = m.find() ? ("00".equals(m.group(1)) ? 1 : 0) : -1;
                    if (bestBytes == null || score > bestScore || (score == bestScore && data.length > bestBytes.length)) {
                        bestBytes = data;
                        bestName = name;
                        bestScore = score;
                    }
                }
            }
            if (bestBytes != null) return new ExtractedSave(bestBytes, bestName);
            throw new IllegalArgumentException("ZIP archive does not contain progress.sav");
        }
        throw new IllegalArgumentException("Unsupported file format: expected progress.sav or JKSV .zip");
    }

    private static String medalTier(double pct) {
        if (pct >= 100.0) return "master";
        if (pct >= 75.0) return "gold";
        if (pct >= 40.0) return "silver";
        if (pct > 0.0) return "bronze";
        return "none";
    }

    /** Surface places go from -105 to 749 m; the Depths start at -132 m (same limits as the bridge). */
    static String layerAt(double y) { return y >= 750 ? "sky" : (y < -118 ? "depths" : "surface"); }

    private static double round1(double v) { return Math.round(v * 10.0) / 10.0; }
    private static double round2(double v) { return Math.round(v * 100.0) / 100.0; }

    private static JSONArray buildMedals(Map<String, int[]> cats, int korokSeeds, int korokTotal) throws Exception {
        String[][] specs = {
                {"shrine", "Shrine Conqueror", "Clear all 152 Shrines of Light"},
                {"lightroot", "Master of the Depths", "Activate all 120 Lightroots"},
                {"korok_seeds", "Korok Benefactor", "Collect all 1,000 Korok Seeds"},
                {"bubbul", "Koltin's Patron", "Claim all 147 Bubbul Gems"},
                {"cave", "Spelunker of Hyrule", "Discover all Cave Entrances"},
                {"well", "Well Explorer", "Visit all 59 Wells"},
                {"addison_sign", "President's Supporter", "Help Addison with all 81 Signs"},
                {"sages_will", "Wisdom of the Sages", "Collect all 20 Sage's Wills"},
                {"old_map", "Treasure Seeker", "Find all 31 Old Maps"},
                {"skyview_tower", "Skywatcher", "Activate all 15 Skyview Towers"},
                {"dragon_tear", "Keeper of Memories", "Witness all 12 Dragon's Tears"},
                {"monster_medals", "Monster Hunter", "Defeat Overworld Bosses"},
        };
        String[] bossKeys = {"hinox", "talus", "molduga", "flux_construct", "frox", "gleeok"};
        JSONArray medals = new JSONArray();
        for (String[] sp : specs) {
            int cur = 0, tot = 0;
            if ("korok_seeds".equals(sp[0])) {
                cur = korokSeeds;
                tot = korokTotal;
            } else if ("monster_medals".equals(sp[0])) {
                for (String bk : bossKeys) {
                    int[] b = cats.get(bk);
                    if (b != null) { cur += b[0]; tot += b[2]; }
                }
            } else {
                int[] b = cats.get(sp[0]);
                if (b != null) { cur = b[0]; tot = b[2]; }
            }
            double pct = tot > 0 ? round1(cur * 100.0 / tot) : 0.0;
            JSONObject m = new JSONObject();
            m.put("id", sp[0]);
            m.put("title", sp[1]);
            m.put("description", sp[2]);
            m.put("done", cur);
            m.put("total", tot);
            m.put("percent", pct);
            m.put("tier", medalTier(pct));
            medals.put(m);
        }
        return medals;
    }

    /** GUIDs are unsigned 64-bit strings; JSONObject.getLong would round them through a double. */
    private static long parseGuid(JSONObject it) throws Exception {
        return Long.parseUnsignedLong(it.getString("guid"));
    }

    /**
     * Per-mod status for the optional overlay (mods.json). A mod counts as installed when the save
     * holds a flag only that mod registers, or a chest that only exists with it was opened. Kept
     * apart from base-game categories so stock completion never changes.
     */
    private static JSONArray evaluateMods(JSONObject overlay, Map<Integer, Integer> table,
                                          Set<Long> guids, JSONArray doneIds) throws Exception {
        JSONArray out = new JSONArray();
        JSONArray mods = overlay == null ? null : overlay.optJSONArray("mods");
        JSONArray chests = overlay == null ? null : overlay.optJSONArray("items");
        if (mods == null || chests == null) return out;
        Map<String, JSONObject> status = new HashMap<>();
        for (int i = 0; i < mods.length(); i++) {
            JSONObject m = mods.getJSONObject(i);
            JSONArray flags = m.getJSONArray("flags");
            boolean detected = false;
            for (int j = 0; j < flags.length() && !detected; j++) {
                detected = table.containsKey((int) flags.getLong(j));
            }
            JSONObject st = new JSONObject();
            st.put("id", m.getString("id"));
            st.put("name", m.getString("name"));
            st.put("detected", detected);
            st.put("done", 0);
            st.put("total", 0);
            status.put(m.getString("id"), st);
            out.put(st);
        }
        for (int i = 0; i < chests.length(); i++) {
            JSONObject it = chests.getJSONObject(i);
            JSONObject st = status.get(it.getString("mod"));
            st.put("total", st.getInt("total") + 1);
            if (guids.contains(parseGuid(it))) {
                st.put("done", st.getInt("done") + 1);
                doneIds.put(it.getString("id"));
                if (it.optBoolean("added", false)) st.put("detected", true);
            }
        }
        return out;
    }

    /** Base-game items an installed mod put in another chest: item id -> the guid that counts now. */
    private static Map<String, Long> movedGuids(JSONObject overlay, JSONArray mods) throws Exception {
        Map<String, Long> out = new HashMap<>();
        Set<String> on = new HashSet<>();
        for (int i = 0; i < mods.length(); i++) {
            JSONObject m = mods.getJSONObject(i);
            if (m.optBoolean("detected", false)) on.add(m.getString("id"));
        }
        JSONArray moved = overlay == null ? null : overlay.optJSONArray("moved");
        for (int i = 0; moved != null && i < moved.length(); i++) {
            JSONObject m = moved.getJSONObject(i);
            if (on.contains(m.getString("mod"))) out.put(m.getString("id"), parseGuid(m));
        }
        return out;
    }

    /** Mod chests that a quest has yet to make appear. */
    private static JSONArray laterChests(JSONObject overlay, Map<Integer, Integer> table, Set<Long> guids) throws Exception {
        JSONArray out = new JSONArray();
        JSONArray chests = overlay == null ? null : overlay.optJSONArray("items");
        for (int i = 0; chests != null && i < chests.length(); i++) {
            JSONObject it = chests.getJSONObject(i);
            JSONObject need = it.optJSONObject("need");
            if (need == null || guids.contains(parseGuid(it))) continue;
            Integer now = table.get((int) need.getLong("flag"));
            JSONArray values = need.getJSONArray("values");
            boolean there = false;
            for (int j = 0; j < values.length() && now != null; j++) there |= now == (int) values.getLong(j);
            if (!there) out.put(it.getString("id"));
        }
        return out;
    }

    private static final int QUEST_NOT_READY = mmh3("NotReady", 0), QUEST_READY = mmh3("Ready", 0), QUEST_COMPLETE = mmh3("Complete", 0);

    /** A condition from quests.json, in postfix order: a flag is on, a flag has one of some values, not, and, or. */
    private static boolean holds(JSONArray rule, Map<Integer, Integer> table) throws Exception {
        java.util.ArrayDeque<Boolean> stack = new java.util.ArrayDeque<>();
        for (int i = 0; i < rule.length(); i++) {
            JSONArray test = rule.optJSONArray(i);
            if (test == null) {
                boolean b = stack.pop();
                String op = rule.getString(i);
                if ("not".equals(op)) stack.push(!b);
                else if ("and".equals(op)) stack.push(stack.pop() & b);
                else stack.push(stack.pop() | b);
                continue;
            }
            Integer now = table.get((int) test.getLong(1));
            boolean yes = false;
            if ("on".equals(test.getString(0))) {
                yes = now != null && now != 0;
            } else {
                JSONArray values = test.getJSONArray(2);
                for (int j = 0; j < values.length() && now != null; j++) yes |= now == (int) values.getLong(j);
            }
            stack.push(yes);
        }
        return stack.pop();
    }

    /**
     * Quests that were started, with the places their current step leads to, and how many this game has.
     * A quest that an installed mod renamed has that name here, as in the game.
     */
    private static JSONObject questLog(JSONArray quests, Map<Integer, Integer> table, JSONArray mods) throws Exception {
        Map<String, Integer> flagOf = new HashMap<>();
        for (int i = 0; quests != null && i < quests.length(); i++) {
            flagOf.put(quests.getJSONObject(i).getString("id"), (int) quests.getJSONObject(i).getLong("flag"));
        }
        int total = 0;
        JSONArray started = new JSONArray(), ready = new JSONArray();
        for (int i = 0; quests != null && i < quests.length(); i++) {
            JSONObject q = quests.getJSONObject(i);
            Integer now = table.get((int) q.getLong("flag"));
            if (now == null) continue; // a mod's quest, and this save does not have the mod
            total++;
            if (now == QUEST_NOT_READY) continue;
            JSONObject entry = new JSONObject();
            for (String k : new String[] {"id", "name", "kind", "mod"}) if (q.has(k)) entry.put(k, q.getString(k));
            JSONObject names = q.optJSONObject("names");
            for (int j = mods.length() - 1; names != null && j >= 0; j--) { // the first listed mod wins
                JSONObject m = mods.getJSONObject(j);
                if (m.getBoolean("detected") && names.has(m.getString("id"))) entry.put("name", names.getString(m.getString("id")));
            }
            entry.put("flag", q.getLong("flag"));
            if (now == QUEST_READY) { // everything it waits for has happened: it can be started
                JSONObject start = q.getJSONObject("start");
                entry.put("done", false);
                entry.put("start", true);
                entry.put("now", now & 0xFFFFFFFFL);
                entry.put("who", start.optString("who", ""));
                entry.put("at", start.getJSONArray("at"));
                ready.put(entry);
                continue;
            }
            boolean done = now == QUEST_COMPLETE;
            entry.put("now", now & 0xFFFFFFFFL);
            JSONArray at = new JSONArray();
            JSONArray targets = done ? null : q.getJSONObject("steps").optJSONArray(Long.toString(now & 0xFFFFFFFFL));
            for (int j = 0; targets != null && j < targets.length(); j++) {
                JSONObject t = targets.getJSONObject(j);
                if (t.has("off") && holds(t.getJSONArray("off"), table)) continue;
                JSONObject place = new JSONObject();
                for (String k : new String[] {"x", "y", "z", "layer", "name", "when"}) if (t.has(k)) place.put(k, t.get(k));
                at.put(place);
            }
            entry.put("done", done);
            JSONArray order = q.getJSONArray("order");
            int step = done ? order.length() : 0; // from 1; 0 for a step this list does not have
            for (int j = 0; j < order.length() && step == 0; j++) if ((int) order.getLong(j) == now) step = j + 1;
            entry.put("of", order.length());
            entry.put("step", step);
            // Something to do one by one, in any order: what is left is where the quest leads.
            JSONObject parts = q.optJSONObject("parts");
            if (parts != null && !done && step >= parts.getInt("first") && step <= parts.getInt("last")) {
                JSONArray all = parts.getJSONArray("all"), list = new JSONArray(), left = new JSONArray();
                for (int j = 0; j < all.length(); j++) {
                    JSONObject p = all.getJSONObject(j);
                    Integer on = table.get(p.has("quest") ? flagOf.get(p.getString("quest")) : (Integer) (int) p.getLong("flag"));
                    boolean had = on != null && (p.has("quest") ? on == QUEST_COMPLETE : on != 0);
                    JSONObject one = new JSONObject();
                    one.put("name", p.getString("name"));
                    one.put("done", had);
                    list.put(one);
                    if (had) continue;
                    JSONObject place = new JSONObject();
                    for (String k : new String[] {"x", "y", "z", "layer", "name", "when", "quest"}) if (p.has(k)) place.put(k, p.get(k));
                    left.put(place);
                }
                entry.put("parts", list);
                if (left.length() > 0) at = left;
            }
            entry.put("at", at);
            started.put(entry);
        }
        JSONObject out = new JSONObject();
        out.put("total", total);
        out.put("started", started);
        out.put("ready", ready);
        return out;
    }

    private static String stampIcon(int hash) {
        switch (hash) {
            case 0xB3005873: return "sword";
            case 0x9F0D8121: return "pot";
            case 0x0A8749F6: return "face";
            case 0x57BD0C79: return "diamond";
            case 0xC6AA2E79: return "heart";
            case 0x55511229: return "star";
            case 0x0AEDDE59: return "chest";
            case 0x3028107D: return "skull";
            case 0x51B0BED0: return "leaf";
            case 0x8093120E: return "crystal";
            default: return null;
        }
    }

    /** Stamps on the in-game map: parallel arrays of icon, position and layer (see save_parser.py). */
    private static JSONArray mapStamps(byte[] buf, Map<Integer, Integer> table) throws Exception {
        JSONArray out = new JSONArray();
        int types = table.getOrDefault(0x14D7F4C4, 0);
        int pos = table.getOrDefault(0xF24FC2E7, 0);
        int layers = table.getOrDefault(0xD2025694, 0);
        for (int off : new int[]{types, pos, layers}) if (off <= 0 || off > buf.length - 4) return out;
        int count = readU32LE(buf, types);
        if (count < 0 || count > 1000 || readU32LE(buf, pos) < count || readU32LE(buf, layers) < count) return out;
        if (types + 4 + count * 4 > buf.length || pos + 4 + count * 8 > buf.length || layers + 4 + count * 4 > buf.length) return out;
        for (int i = 0; i < count; i++) {
            String icon = stampIcon(readU32LE(buf, types + 4 + i * 4));
            int l = readU32LE(buf, layers + 4 + i * 4);
            String layer = l == 0xB1085C38 ? "sky" : l == 0x24950135 ? "surface" : l == 0xF0235D8D ? "depths" : null;
            float x = Float.intBitsToFloat(readU32LE(buf, pos + 4 + i * 8));
            float z = Float.intBitsToFloat(readU32LE(buf, pos + 8 + i * 8));
            if (icon == null || layer == null || !(Math.abs(x) < 20000) || !(Math.abs(z) < 20000)) continue;
            JSONObject o = new JSONObject();
            o.put("icon", icon);
            o.put("x", round1(x));
            o.put("z", round1(z));
            o.put("layer", layer);
            out.put(o);
        }
        return out;
    }

    public static JSONObject emptySummary(JSONArray items, JSONObject overlay) throws Exception {
        Map<String, int[]> cats = new LinkedHashMap<>();
        int korokTotal = 0;
        for (int i = 0; i < items.length(); i++) {
            JSONObject it = items.getJSONObject(i);
            String cat = it.getString("cat");
            int[] b = cats.computeIfAbsent(cat, k -> new int[3]);
            b[2]++;
            int w = it.optInt("seeds", "hidden_korok".equals(cat) ? 1 : ("carry_korok".equals(cat) ? 2 : 0));
            korokTotal += w;
        }
        int mapTotal = 0, allTotal = 0;
        for (Map.Entry<String, int[]> e : cats.entrySet()) {
            allTotal += e.getValue()[2];
            if (MAP_CATS.contains(e.getKey())) mapTotal += e.getValue()[2];
        }
        JSONObject stats = new JSONObject();
        stats.put("version_id", 0);
        stats.put("playtime_sec", 0);
        stats.put("rupees", 0);
        stats.put("korok_seeds", 0);
        stats.put("korok_seeds_total", korokTotal);
        stats.put("map_done", 0);
        stats.put("map_total", mapTotal);
        stats.put("map_percent", 0.0);
        stats.put("all_done", 0);
        stats.put("all_total", allTotal);
        stats.put("all_percent", 0.0);

        JSONObject ordered = new JSONObject();
        for (String cat : CATEGORY_ORDER) {
            int[] b = cats.get(cat);
            if (b != null) {
                JSONObject o = new JSONObject();
                o.put("label", CATEGORY_LABELS.getOrDefault(cat, cat));
                o.put("done", 0);
                o.put("discovered", 0);
                o.put("total", b[2]);
                o.put("percent", 0.0);
                ordered.put(cat, o);
            }
        }
        JSONObject res = new JSONObject();
        res.put("loaded", false);
        res.put("source_entry", JSONObject.NULL);
        res.put("player", JSONObject.NULL);
        res.put("stats", stats);
        res.put("categories", ordered);
        res.put("medals", buildMedals(cats, 0, korokTotal));
        res.put("mods", evaluateMods(overlay, new HashMap<>(), new HashSet<>(), new JSONArray()));
        res.put("done_ids", new JSONArray());
        res.put("quests", questLog(null, new HashMap<>(), new JSONArray()));
        res.put("discovered_ids", new JSONArray());
        return res;
    }

    public static JSONObject parseSaveBytes(byte[] rawBytes, JSONArray items, JSONObject overlay, JSONArray quests) throws Exception {
        ExtractedSave ex = extractProgressSav(rawBytes);
        byte[] buf = ex.buf;
        if (buf.length < TABLE_START + 8 || readU32LE(buf, 0) != HEADER_MAGIC) {
            throw new IllegalArgumentException("Not a valid TotK progress.sav");
        }
        Map<Integer, Integer> table = new HashMap<>(65536);
        Integer guidOffset = null;
        int end = buf.length - 8;
        for (int off = TABLE_START; off <= end; off += 8) {
            int h = readU32LE(buf, off);
            int v = readU32LE(buf, off + 4);
            if (h == SAVE_TYPE_HASH) {
                guidOffset = v;
                break;
            }
            if (!table.containsKey(h)) table.put(h, v);
        }
        if (guidOffset == null) throw new IllegalArgumentException("SaveTypeHash terminator not found");

        Set<Long> guids = new HashSet<>();
        if (guidOffset != 0) {
            boolean complete = false;
            for (int off = guidOffset; off > 0 && off <= buf.length - 8 && !complete; off += 8) {
                long g = readU64LE(buf, off);
                if (g == 0L) complete = true;
                else guids.add(g);
            }
            if (!complete) throw new IllegalArgumentException("This save file is incomplete");
        }

        JSONArray doneIds = new JSONArray();
        JSONArray discIds = new JSONArray();
        Map<String, int[]> cats = new LinkedHashMap<>();
        int korokSeeds = 0, korokTotal = 0;
        JSONArray modDone = new JSONArray();
        JSONArray mods = evaluateMods(overlay, table, guids, modDone);
        Map<String, Long> moved = movedGuids(overlay, mods);

        for (int i = 0; i < items.length(); i++) {
            JSONObject it = items.getJSONObject(i);
            String cat = it.getString("cat");
            int[] b = cats.computeIfAbsent(cat, k -> new int[3]); // [done, disc, total]
            b[2]++;
            int w = it.optInt("seeds", "hidden_korok".equals(cat) ? 1 : ("carry_korok".equals(cat) ? 2 : 0));
            korokTotal += w;

            String rule = it.optString("rule", "nonzero");
            boolean isDone = false;
            boolean isDisc = false;
            if ("guid".equals(rule)) {
                Long now = moved.get(it.getString("id"));
                isDone = guids.contains(now != null ? now : (Long) parseGuid(it));
                if (!isDone && !it.isNull("fallback_hash")) {
                    int fh = (int) it.getLong("fallback_hash");
                    isDone = table.getOrDefault(fh, 0) != 0;
                }
            } else if ("all_nonzero".equals(rule)) {
                JSONArray hs = it.optJSONArray("hashes");
                if (hs != null && hs.length() > 0) {
                    isDone = true;
                    for (int j = 0; j < hs.length(); j++) {
                        int h = (int) hs.getLong(j);
                        if (table.getOrDefault(h, 0) == 0) { isDone = false; break; }
                    }
                }
            } else {
                int h = (int) it.getLong("hash");
                Integer st = table.get(h);
                if (st != null) {
                    if ("clear".equals(rule)) {
                        isDone = (st == STATUS_CLEAR);
                        isDisc = (st == STATUS_OPEN || st == STATUS_ENTER);
                    } else if ("open".equals(rule)) {
                        isDone = (st == STATUS_OPEN);
                    } else {
                        isDone = (st != 0);
                    }
                }
            }

            if (isDone) {
                b[0]++;
                doneIds.put(it.getString("id"));
                korokSeeds += w;
            } else if (isDisc) {
                b[1]++;
                discIds.put(it.getString("id"));
            }
        }

        int mapDone = 0, mapTotal = 0, allDone = 0, allTotal = 0;
        for (Map.Entry<String, int[]> e : cats.entrySet()) {
            allDone += e.getValue()[0];
            allTotal += e.getValue()[2];
            if (MAP_CATS.contains(e.getKey())) {
                mapDone += e.getValue()[0];
                mapTotal += e.getValue()[2];
            }
        }

        int versionId = readU32LE(buf, 4);
        long playtime = table.getOrDefault(PLAYTIME_HASH, 0) & 0xFFFFFFFFL;
        long rupees = table.getOrDefault(RUPEE_HASH, 0) & 0xFFFFFFFFL;

        JSONObject stats = new JSONObject();
        stats.put("version_id", versionId);
        stats.put("playtime_sec", playtime);
        stats.put("rupees", rupees);
        stats.put("korok_seeds", korokSeeds);
        stats.put("korok_seeds_total", korokTotal);
        stats.put("map_done", mapDone);
        stats.put("map_total", mapTotal);
        stats.put("map_percent", mapTotal > 0 ? round2(mapDone * 100.0 / mapTotal) : 0.0);
        stats.put("all_done", allDone);
        stats.put("all_total", allTotal);
        stats.put("all_percent", allTotal > 0 ? round2(allDone * 100.0 / allTotal) : 0.0);

        JSONObject ordered = new JSONObject();
        for (String cat : CATEGORY_ORDER) {
            int[] b = cats.get(cat);
            if (b != null) {
                JSONObject o = new JSONObject();
                o.put("label", CATEGORY_LABELS.getOrDefault(cat, cat));
                o.put("done", b[0]);
                o.put("discovered", b[1]);
                o.put("total", b[2]);
                o.put("percent", b[2] > 0 ? round1(b[0] * 100.0 / b[2]) : 0.0);
                ordered.put(cat, o);
            }
        }

        Object playerObj = JSONObject.NULL;
        Integer posOff = table.get(SAVE_POS_HASH);
        if (posOff != null && posOff > 0 && posOff <= buf.length - 12) {
            ByteBuffer bb = ByteBuffer.wrap(buf, posOff, 12).order(ByteOrder.LITTLE_ENDIAN);
            float x = bb.getFloat(), y = bb.getFloat(), z = bb.getFloat();
            if (Math.abs(x) < 20000 && Math.abs(y) < 20000 && Math.abs(z) < 20000
                    && !(x == 0f && y == 0f && z == 0f)) {
                JSONObject po = new JSONObject();
                po.put("x", round1(x));
                po.put("y", round1(y));
                po.put("z", round1(z));
                po.put("layer", layerAt(y));
                playerObj = po;
            }
        }

        JSONObject res = new JSONObject();
        res.put("loaded", true);
        res.put("source_entry", ex.entryName);
        res.put("player", playerObj);
        res.put("stats", stats);
        res.put("categories", ordered);
        res.put("medals", buildMedals(cats, korokSeeds, korokTotal));
        for (int i = 0; i < modDone.length(); i++) doneIds.put(modDone.get(i));
        res.put("mods", mods);
        res.put("done_ids", doneIds);
        res.put("later_ids", laterChests(overlay, table, guids));
        res.put("stamps", mapStamps(buf, table));
        res.put("quests", questLog(quests, table, mods));
        res.put("discovered_ids", discIds);
        return res;
    }
}

package com.linknotes.local;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/**
 * What the player follows, shared with the overlay on the Switch (LnChoicePacket in bridge/overlay_link.h).
 * Every change gets a higher number, even ones from here and odd ones from the Switch: the newest counts on both.
 * Same rules as class Choice in server/server.py.
 */
final class Choice {
    static final int MAX_SKIPS = 64;
    private static final long U32 = 0xFFFFFFFFL;

    private long rev, goal, only, kinds = 511;
    private List<String> skips = new ArrayList<>();
    private long answeredMs;

    static Choice from(JSONObject o) {
        Choice c = new Choice();
        try {
            if (o != null) {
                int v = o.optInt("v", 1);
                c.set(o, o.optLong("rev", 0));
                if (v < 2) c.kinds |= 128; // from before Addison's signs had a switch: they start switched on
                if (v < 3) c.kinds |= 256; // from before Voice Memories had a switch: they start switched on
            }
        } catch (JSONException ignored) {}
        return c;
    }

    /** Takes the fields that `o` has. Nothing changes when one of them makes no sense. */
    private void set(JSONObject o, long newRev) throws JSONException {
        long g = number(o, "goal", goal, U32), n = number(o, "only", only, 9), k = number(o, "kinds", kinds, 511);
        List<String> s = skips;
        if (o.has("skips")) {
            JSONArray a = o.getJSONArray("skips");
            s = new ArrayList<>();
            for (int i = Math.max(0, a.length() - MAX_SKIPS); i < a.length(); i++) {
                String key = a.getString(i);
                if (!key.matches("[0-9a-f]{16}")) throw new JSONException("not a key");
                s.add(key);
            }
        }
        if (newRev < 0 || newRev > U32) throw new JSONException("bad number");
        rev = newRev;
        goal = g;
        only = n;
        kinds = k;
        skips = s;
    }

    private static long number(JSONObject o, String key, long old, long max) throws JSONException {
        if (!o.has(key)) return old;
        long v = o.getLong(key);
        if (v < 0 || v > max) throw new JSONException("bad " + key);
        return v;
    }

    /**
     * A change made in the app: whole fields, or one step that leaves the rest as it is here, where the Switch
     * may have changed it since the app looked. `skip` is one key, `unskip` a quest's flag in hex (all its
     * places), `on` and `off` are bits of `kinds`.
     */
    boolean change(JSONObject o) throws JSONException {
        String before = body();
        if (o.has("skip") || o.has("unskip")) {
            String gone = o.has("unskip") ? o.getString("unskip") : null;
            if (o.has("skips") || (gone != null && !gone.matches("[0-9a-f]{8}"))) throw new JSONException("bad skip");
            List<String> s = new ArrayList<>();
            for (String key : skips) if (gone == null || !key.startsWith(gone)) s.add(key);
            if (o.has("skip") && !s.contains(o.getString("skip"))) s.add(o.getString("skip"));
            o.put("skips", new JSONArray(s));
        }
        if (o.has("on") || o.has("off")) {
            long on = number(o, "on", 0, U32), off = number(o, "off", 0, U32);
            if (o.has("kinds")) throw new JSONException("bad kinds");
            o.put("kinds", (kinds | on) & ~off);
        }
        set(o, rev);
        if (before.equals(body())) return false;
        rev += rev % 2 == 0 ? 2 : 1;
        return true;
    }

    /** The Switch's copy. True when it is newer and was taken. */
    boolean take(JSONObject o) throws JSONException {
        long theirs = o.optLong("rev", 0);
        if (theirs <= rev) return false;
        set(o, theirs);
        return true;
    }

    /** What to answer when the Switch says which number it has, or null. At most once a second. */
    String answer(long theirs, String token, long nowMs) {
        long since = nowMs - answeredMs; // below 0 when the phone's clock was set back
        if (theirs == rev || (since >= 0 && since < 1000)) return null;
        answeredMs = nowMs;
        if (theirs > rev) return "LNWANT\ntoken=" + token + "\n";
        return "LNCHOICE\ntoken=" + token + "\nrev=" + Long.toHexString(rev) + "\n" + body();
    }

    private String body() {
        return "goal=" + Long.toHexString(goal) + "\nonly=" + Long.toHexString(only) + "\nkinds=" + Long.toHexString(kinds)
                + "\nskips=" + String.join(",", skips) + "\n";
    }

    long rev() { return rev; }

    JSONObject json() throws JSONException {
        return new JSONObject().put("rev", rev).put("goal", goal).put("only", only).put("kinds", kinds).put("skips", new JSONArray(skips));
    }
}

package com.linknotes.local;

import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Voice Memories state, Switch 2 sync protocol, streaming .zip pack importer,
 * and offline downloader. Exact protocol parity with server/voices.py.
 */
final class VoiceState {
    private static final String TAG = "LinkNotesVoices";
    static final int VOICE_WORDS = 8; // 256 bits
    static final long MAX_IMPORT_BYTES = 512L * 1024L * 1024L;
    static final long MAX_ENTRY_BYTES = 25L * 1024L * 1024L;
    static final long MAX_PORTRAIT_BYTES = 2L * 1024L * 1024L;
    static final String DEFAULT_PATTERN = "{id}.mp3";
    private static final long U32 = 0xFFFFFFFFL;

    static final Map<String, String> AUDIO_EXTS = new LinkedHashMap<>();
    static final Map<String, String> PORTRAIT_EXTS = new LinkedHashMap<>();
    static final Map<String, String> PORTRAIT_SPEAKER_ALIAS = new HashMap<>();
    static {
        AUDIO_EXTS.put(".mp3", "audio/mpeg");
        AUDIO_EXTS.put(".opus", "audio/ogg");
        AUDIO_EXTS.put(".ogg", "audio/ogg");
        AUDIO_EXTS.put(".m4a", "audio/mp4");
        AUDIO_EXTS.put(".wav", "audio/wav");
        AUDIO_EXTS.put(".webm", "audio/webm");
        PORTRAIT_EXTS.put(".png", "image/png");
        PORTRAIT_EXTS.put(".jpg", "image/jpeg");
        PORTRAIT_EXTS.put(".jpeg", "image/jpeg");
        PORTRAIT_EXTS.put(".webp", "image/webp");
        PORTRAIT_SPEAKER_ALIAS.put("rauru", "rauru");
        PORTRAIT_SPEAKER_ALIAS.put("zelda", "zelda");
        PORTRAIT_SPEAKER_ALIAS.put("princess_zelda", "zelda");
        PORTRAIT_SPEAKER_ALIAS.put("princess zelda", "zelda");
        PORTRAIT_SPEAKER_ALIAS.put("kohga", "kohga");
        PORTRAIT_SPEAKER_ALIAS.put("master_kohga", "kohga");
        PORTRAIT_SPEAKER_ALIAS.put("master kohga", "kohga");
    }

    private static final Map<String, Integer> SPEAKER_MAX = new HashMap<>();
    private static final Map<String, String> FOLDER_ALIAS = new HashMap<>();
    static {
        SPEAKER_MAX.put("rauru", 35);
        SPEAKER_MAX.put("zelda", 150);
        SPEAKER_MAX.put("kohga", 55);
        FOLDER_ALIAS.put("rauru", "rauru");
        FOLDER_ALIAS.put("sky", "rauru");
        FOLDER_ALIAS.put("zelda", "zelda");
        FOLDER_ALIAS.put("princess_zelda", "zelda");
        FOLDER_ALIAS.put("princess zelda", "zelda");
        FOLDER_ALIAS.put("surface", "zelda");
        FOLDER_ALIAS.put("kohga", "kohga");
        FOLDER_ALIAS.put("master_kohga", "kohga");
        FOLDER_ALIAS.put("master kohga", "kohga");
        FOLDER_ALIAS.put("depths", "kohga");
    }

    private static final Pattern CANON_RE = Pattern.compile("(?:^|[^a-z])(rauru|zelda|kohga)[_-]?(\\d{1,3})(?:[^0-9]|$)");
    private static final Pattern NUM_RE = Pattern.compile("(\\d{1,3})");
    private static final Pattern HEX64 = Pattern.compile("[0-9a-f]{64}");

    private final Object lock = new Object();
    private final JSONArray voices;
    private final Map<String, JSONObject> byId = new HashMap<>();
    private final Set<String> validIds = new HashSet<>();
    private final File storageDir;
    private final File audioDir;
    private final File portraitsDir;
    private final File stateFile;
    private final File packFile;

    private long rev = 0;
    private final long[] heard = new long[VOICE_WORDS];
    private long answeredMs = 0;
    private String baseUrl = "";
    private String pattern = DEFAULT_PATTERN;
    private boolean autoPlay = true;
    private boolean replayHeard = false;
    private String packName = "";
    private String packLang = "";
    private final Map<String, String> captions = new HashMap<>();

    private boolean dlRunning = false;
    private String dlPhase = "idle";
    private int dlDone = 0, dlTotal = 0, dlDownloaded = 0, dlSkipped = 0, dlFailed = 0;
    private long dlBytesDone = 0, dlBytesTotal = 0;
    private String dlError = "";
    private volatile boolean dlCancel = false;

    VoiceState(JSONArray voicesArray, File storageDir) {
        this.voices = voicesArray != null ? voicesArray : new JSONArray();
        this.storageDir = storageDir;
        this.audioDir = new File(storageDir, "audio");
        this.portraitsDir = new File(storageDir, "portraits");
        this.stateFile = new File(storageDir, "voices_state.json");
        this.packFile = new File(storageDir, "pack.json");
        this.audioDir.mkdirs();
        this.portraitsDir.mkdirs();
        for (int i = 0; i < this.voices.length(); i++) {
            JSONObject v = this.voices.optJSONObject(i);
            if (v != null) {
                String id = v.optString("id", "");
                if (!id.isEmpty()) {
                    byId.put(id, v);
                    validIds.add(id);
                }
            }
        }
        load();
    }

    private void load() {
        try {
            if (stateFile.isFile()) {
                JSONObject o = new JSONObject(readUtf8(stateFile));
                long r = o.optLong("rev", 0);
                String hh = o.optString("heard_hex", "");
                if (r >= 0 && r <= U32 && HEX64.matcher(hh).matches()) {
                    rev = r;
                    for (int i = 0; i < VOICE_WORDS; i++) {
                        heard[i] = Long.parseLong(hh.substring(i * 8, (i + 1) * 8), 16);
                    }
                }
                baseUrl = o.optString("base_url", "");
                String p = o.optString("pattern", DEFAULT_PATTERN);
                pattern = p.isEmpty() ? DEFAULT_PATTERN : p;
                autoPlay = o.optBoolean("auto_play", true);
                replayHeard = o.optBoolean("replay_heard", false);
            }
        } catch (Exception e) {
            Log.w(TAG, "voices_state.json load failed", e);
        }
        try {
            if (packFile.isFile()) {
                JSONObject o = new JSONObject(readUtf8(packFile));
                packName = o.optString("name", "");
                packLang = o.optString("lang", "");
                JSONObject c = o.optJSONObject("captions");
                if (c != null) {
                    Iterator<String> it = c.keys();
                    while (it.hasNext()) {
                        String k = it.next();
                        if (validIds.contains(k)) captions.put(k, c.optString(k, ""));
                    }
                }
            }
        } catch (Exception e) {
            Log.w(TAG, "pack.json load failed", e);
        }
    }

    private String heardHexLocked() {
        StringBuilder sb = new StringBuilder(64);
        for (int i = 0; i < VOICE_WORDS; i++) {
            sb.append(String.format(Locale.US, "%08x", heard[i] & U32));
        }
        return sb.toString();
    }

    private JSONArray heardIdsLocked() {
        JSONArray a = new JSONArray();
        for (int i = 0; i < voices.length(); i++) {
            JSONObject v = voices.optJSONObject(i);
            if (v == null) continue;
            int idx = v.optInt("index", -1);
            if (idx >= 0 && idx < VOICE_WORDS * 32 && ((heard[idx / 32] >> (idx % 32)) & 1L) != 0) {
                a.put(v.optString("id"));
            }
        }
        return a;
    }

    private void saveStateLocked() {
        try {
            JSONObject o = new JSONObject()
                    .put("rev", rev)
                    .put("heard_hex", heardHexLocked())
                    .put("base_url", baseUrl)
                    .put("pattern", pattern)
                    .put("auto_play", autoPlay)
                    .put("replay_heard", replayHeard);
            writeAtomic(stateFile, o.toString().getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.e(TAG, "saveState failed", e);
        }
    }

    private void savePackLocked() {
        try {
            JSONObject caps = new JSONObject();
            for (Map.Entry<String, String> e : captions.entrySet()) caps.put(e.getKey(), e.getValue());
            JSONObject o = new JSONObject()
                    .put("name", packName)
                    .put("lang", packLang)
                    .put("captions", caps);
            writeAtomic(packFile, o.toString().getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.e(TAG, "savePack failed", e);
        }
    }

    long rev() {
        synchronized (lock) { return rev; }
    }

    JSONObject setHeard(List<String> ids, boolean val, boolean reset) throws JSONException {
        synchronized (lock) {
            long[] before = heard.clone();
            if (reset) {
                for (int i = 0; i < VOICE_WORDS; i++) heard[i] = 0;
            } else if (ids != null) {
                for (String id : ids) {
                    JSONObject v = byId.get(id);
                    if (v == null) continue;
                    int idx = v.optInt("index", -1);
                    if (idx < 0 || idx >= VOICE_WORDS * 32) continue;
                    if (val) heard[idx / 32] |= (1L << (idx % 32));
                    else heard[idx / 32] &= ~(1L << (idx % 32));
                }
            }
            boolean changed = false;
            for (int i = 0; i < VOICE_WORDS; i++) if (heard[i] != before[i]) changed = true;
            if (changed) {
                rev += (rev % 2 == 0) ? 2 : 1;
                saveStateLocked();
            }
            return new JSONObject().put("rev", rev).put("heard", heardIdsLocked());
        }
    }

    boolean take(JSONObject o) {
        long theirs = o.optLong("rev", 0);
        String hh = o.optString("heard", "");
        if (!HEX64.matcher(hh).matches()) return false;
        synchronized (lock) {
            if (theirs <= rev || theirs > U32) return false;
            for (int i = 0; i < VOICE_WORDS; i++) {
                heard[i] = Long.parseLong(hh.substring(i * 8, (i + 1) * 8), 16);
            }
            rev = theirs;
            saveStateLocked();
            return true;
        }
    }

    String answer(long theirs, String token, long nowMs) {
        synchronized (lock) {
            long since = nowMs - answeredMs;
            if (theirs == rev || (since >= 0 && since < 1000)) return null;
            answeredMs = nowMs;
            if (theirs > rev) return "LNVWANT\ntoken=" + token + "\n";
            return "LNVOICE\ntoken=" + token + "\nrev=" + Long.toHexString(rev) + "\nheard=" + heardHexLocked() + "\n";
        }
    }

    JSONObject setConfig(JSONObject o) throws JSONException {
        synchronized (lock) {
            if (o.has("base_url")) {
                baseUrl = validateUrl(o.optString("base_url", ""));
            }
            if (o.has("pattern")) {
                String p = o.optString("pattern", "").trim();
                pattern = p.isEmpty() ? DEFAULT_PATTERN : p;
            }
            if (o.has("auto_play")) autoPlay = o.optBoolean("auto_play", true);
            if (o.has("replay_heard")) replayHeard = o.optBoolean("replay_heard", false);
            saveStateLocked();
            return new JSONObject()
                    .put("base_url", baseUrl)
                    .put("pattern", pattern)
                    .put("auto_play", autoPlay)
                    .put("replay_heard", replayHeard);
        }
    }

    static String validateUrl(String raw) throws JSONException {
        String u = raw == null ? "" : raw.trim();
        if (u.isEmpty()) return "";
        String low = u.toLowerCase(Locale.US);
        if (!low.startsWith("http://") && !low.startsWith("https://")) {
            throw new JSONException("URL must start with http:// or https://");
        }
        return u;
    }

    Map<String, String> localFiles() {
        Map<String, String> out = new HashMap<>();
        File[] list = audioDir.listFiles();
        if (list == null) return out;
        for (File f : list) {
            if (!f.isFile()) continue;
            String name = f.getName();
            int dot = name.lastIndexOf('.');
            if (dot <= 0) continue;
            String id = name.substring(0, dot);
            String ext = name.substring(dot).toLowerCase(Locale.US);
            if (AUDIO_EXTS.containsKey(ext) && validIds.contains(id)) {
                out.put(id, ext);
            }
        }
        return out;
    }

    File audioFile(String id, String[] mimeOut) {
        if (!validIds.contains(id)) return null;
        for (Map.Entry<String, String> e : AUDIO_EXTS.entrySet()) {
            File f = new File(audioDir, id + e.getKey());
            if (f.isFile()) {
                if (mimeOut != null && mimeOut.length > 0) mimeOut[0] = e.getValue();
                return f;
            }
        }
        return null;
    }

    private void storeAudioFile(String id, String ext, File tmp) {
        for (String oldExt : AUDIO_EXTS.keySet()) {
            if (!oldExt.equals(ext)) new File(audioDir, id + oldExt).delete();
        }
        File dest = new File(audioDir, id + ext);
        if (dest.exists()) dest.delete();
        if (!tmp.renameTo(dest)) {
            throw new RuntimeException("Failed to move audio file into place");
        }
    }

    JSONArray portraitsAvailable() {
        JSONArray arr = new JSONArray();
        for (String sp : new String[]{"rauru", "zelda", "kohga"}) {
            if (portraitFile(sp, null) != null) arr.put(sp);
        }
        return arr;
    }

    File portraitFile(String speaker, String[] mimeOut) {
        String key = speaker == null ? "" : speaker.trim().toLowerCase(Locale.US);
        String sp = PORTRAIT_SPEAKER_ALIAS.get(key);
        if (sp == null) return null;
        for (Map.Entry<String, String> e : PORTRAIT_EXTS.entrySet()) {
            File f = new File(portraitsDir, sp + e.getKey());
            if (f.isFile()) {
                if (mimeOut != null && mimeOut.length > 0) mimeOut[0] = e.getValue();
                return f;
            }
        }
        return null;
    }

    private void storePortraitFile(String speaker, String ext, File tmp) {
        for (String oldExt : PORTRAIT_EXTS.keySet()) {
            if (!oldExt.equals(ext)) new File(portraitsDir, speaker + oldExt).delete();
        }
        portraitsDir.mkdirs();
        File dest = new File(portraitsDir, speaker + ext);
        if (dest.exists()) dest.delete();
        if (!tmp.renameTo(dest)) {
            throw new RuntimeException("Failed to move portrait file into place");
        }
    }

    private String[] resolvePortraitSpeaker(String relPath, Map<String, String> manifestPortraitsRev) {
        String norm = normRel(relPath);
        if (norm.isEmpty() || norm.contains("__MACOSX/")) return null;
        int slash = norm.lastIndexOf('/');
        String name = slash >= 0 ? norm.substring(slash + 1) : norm;
        if (name.startsWith(".")) return null;
        int dot = name.lastIndexOf('.');
        if (dot <= 0) return null;
        String stem = name.substring(0, dot).toLowerCase(Locale.US).trim();
        String ext = name.substring(dot).toLowerCase(Locale.US);
        if (!PORTRAIT_EXTS.containsKey(ext)) return null;
        if (manifestPortraitsRev != null) {
            String mapped = manifestPortraitsRev.get(norm.toLowerCase(Locale.US));
            if (mapped == null) mapped = manifestPortraitsRev.get(name.toLowerCase(Locale.US));
            if (mapped != null && SPEAKER_MAX.containsKey(mapped)) return new String[]{mapped, ext};
        }
        String sp = PORTRAIT_SPEAKER_ALIAS.get(stem);
        if (sp != null) {
            if (slash < 0) return new String[]{sp, ext};
            String[] folders = norm.substring(0, slash).toLowerCase(Locale.US).split("/");
            for (String f : folders) {
                if ("portraits".equals(f) || "portrait".equals(f) || "avatars".equals(f) || "speakers".equals(f)) {
                    return new String[]{sp, ext};
                }
            }
        }
        return null;
    }

    JSONObject snapshot() throws JSONException {
        Map<String, String> local = localFiles();
        JSONObject localJson = new JSONObject();
        for (Map.Entry<String, String> e : local.entrySet()) localJson.put(e.getKey(), e.getValue());
        JSONArray ports = portraitsAvailable();
        synchronized (lock) {
            JSONObject caps = new JSONObject();
            for (Map.Entry<String, String> e : captions.entrySet()) caps.put(e.getKey(), e.getValue());
            JSONObject pack = new JSONObject()
                    .put("name", packName)
                    .put("lang", packLang)
                    .put("base_url", baseUrl)
                    .put("pattern", pattern)
                    .put("auto_play", autoPlay)
                    .put("replay_heard", replayHeard);
            return new JSONObject()
                    .put("voices", voices)
                    .put("rev", rev)
                    .put("heard", heardIdsLocked())
                    .put("local", localJson)
                    .put("portraits", ports)
                    .put("captions", caps)
                    .put("pack", pack)
                    .put("download", downloadStatusLocked());
        }
    }

    private JSONObject downloadStatusLocked() throws JSONException {
        return new JSONObject()
                .put("running", dlRunning)
                .put("phase", dlPhase)
                .put("done", dlDone)
                .put("total", dlTotal)
                .put("downloaded", dlDownloaded)
                .put("skipped", dlSkipped)
                .put("failed", dlFailed)
                .put("bytes_done", dlBytesDone)
                .put("bytes_total", dlBytesTotal)
                .put("error", dlError);
    }

    JSONObject downloadStatus() throws JSONException {
        synchronized (lock) { return downloadStatusLocked(); }
    }

    JSONObject removePack() throws JSONException {
        synchronized (lock) {
            File[] list = audioDir.listFiles();
            if (list != null) for (File f : list) if (f.isFile()) f.delete();
            File[] plist = portraitsDir.listFiles();
            if (plist != null) for (File f : plist) if (f.isFile()) f.delete();
            packName = "";
            packLang = "";
            captions.clear();
            packFile.delete();
            return new JSONObject().put("ok", true).put("local_count", 0);
        }
    }

    private static String normRel(String p) {
        String s = p.replace('\\', '/');
        while (s.startsWith("./")) s = s.substring(2);
        while (s.startsWith("/")) s = s.substring(1);
        while (s.endsWith("/")) s = s.substring(0, s.length() - 1);
        return s;
    }

    private static boolean isSafeRel(String p) {
        String s = p.replace('\\', '/');
        if (s.startsWith("/") || s.indexOf('\0') >= 0) return false;
        String[] parts = s.split("/");
        for (String part : parts) if ("..".equals(part)) return false;
        return true;
    }

    private static String canonicalFromSpeaker(String sp, int num) {
        Integer max = SPEAKER_MAX.get(sp);
        if (max == null || num < 1 || num > max) return null;
        return String.format(Locale.US, "%s_%03d", sp, num);
    }

    private static String canonicalFromSeq(int num) {
        if (num >= 1 && num <= 35) return String.format(Locale.US, "rauru_%03d", num);
        if (num >= 36 && num <= 185) return String.format(Locale.US, "zelda_%03d", num - 35);
        if (num >= 186 && num <= 240) return String.format(Locale.US, "kohga_%03d", num - 185);
        return null;
    }

    private String[] resolveVoiceId(String relPath, Map<String, String> manifestRev) {
        String norm = normRel(relPath);
        if (norm.isEmpty() || norm.contains("__MACOSX/")) return null;
        int slash = norm.lastIndexOf('/');
        String name = slash >= 0 ? norm.substring(slash + 1) : norm;
        if (name.startsWith(".")) return null;
        int dot = name.lastIndexOf('.');
        if (dot <= 0) return null;
        String stem = name.substring(0, dot).toLowerCase(Locale.US);
        String ext = name.substring(dot).toLowerCase(Locale.US);
        if (!AUDIO_EXTS.containsKey(ext)) return null;

        if (manifestRev != null) {
            String mapped = manifestRev.get(norm.toLowerCase(Locale.US));
            if (mapped == null) mapped = manifestRev.get(name.toLowerCase(Locale.US));
            if (mapped != null && validIds.contains(mapped)) return new String[]{mapped, ext};
        }

        Matcher cm = CANON_RE.matcher(stem);
        if (cm.find()) {
            String vid = canonicalFromSpeaker(cm.group(1), Integer.parseInt(cm.group(2)));
            if (vid != null && validIds.contains(vid)) return new String[]{vid, ext};
        }

        if (slash >= 0) {
            String[] folders = norm.substring(0, slash).toLowerCase(Locale.US).split("/");
            for (int i = folders.length - 1; i >= 0; i--) {
                String sp = FOLDER_ALIAS.get(folders[i]);
                if (sp != null) {
                    Matcher nm = NUM_RE.matcher(stem);
                    if (nm.find()) {
                        String vid = canonicalFromSpeaker(sp, Integer.parseInt(nm.group(1)));
                        if (vid != null && validIds.contains(vid)) return new String[]{vid, ext};
                    }
                    break;
                }
            }
        }

        if (stem.matches("\\d{1,3}")) {
            String vid = canonicalFromSeq(Integer.parseInt(stem));
            if (vid != null && validIds.contains(vid)) return new String[]{vid, ext};
        }
        return null;
    }

    private String formatPattern(String pat, JSONObject voice) {
        String p = (pat == null || pat.trim().isEmpty()) ? DEFAULT_PATTERN : pat.trim();
        String spLabel = voice.optString("speaker", "Rauru");
        String sp = "Zelda".equals(spLabel) ? "zelda" : "Master Kohga".equals(spLabel) ? "kohga" : "rauru";
        int num = voice.optInt("num", 1);
        int idx1 = voice.optInt("index", 0) + 1;
        return p.replace("{id}", voice.optString("id"))
                .replace("{speaker}", sp)
                .replace("{num3}", String.format(Locale.US, "%03d", num))
                .replace("{num}", String.valueOf(num))
                .replace("{index1_3}", String.format(Locale.US, "%03d", idx1))
                .replace("{index1}", String.valueOf(idx1));
    }

    JSONObject importFile(String filename, File tmpFile) throws Exception {
        String low = (filename == null ? "" : filename).toLowerCase(Locale.US);
        boolean isZip = low.endsWith(".zip") || looksLikeZip(tmpFile);
        if (isZip) return importZip(tmpFile);
        String norm = normRel(filename == null ? "" : filename);
        String base = norm.contains("/") ? norm.substring(norm.lastIndexOf('/') + 1).toLowerCase(Locale.US) : norm.toLowerCase(Locale.US);
        if ("captions.json".equals(base) || "manifest.json".equals(base)) {
            JSONObject obj = new JSONObject(readUtf8(tmpFile));
            JSONObject capsSrc = "manifest.json".equals(base) ? obj.optJSONObject("captions") : obj;
            int added = 0;
            synchronized (lock) {
                if ("manifest.json".equals(base)) {
                    String n = obj.optString("name", "");
                    String l = obj.optString("lang", "");
                    if (!n.isEmpty()) packName = n;
                    if (!l.isEmpty()) packLang = l;
                }
                if (capsSrc != null) {
                    Iterator<String> it = capsSrc.keys();
                    while (it.hasNext()) {
                        String k = it.next();
                        if (validIds.contains(k)) {
                            captions.put(k, capsSrc.optString(k, ""));
                            added++;
                        }
                    }
                }
                savePackLocked();
            }
            return new JSONObject().put("imported", 0).put("skipped", 0).put("rejected", 0).put("captions", added).put("local_count", localFiles().size());
        }
        String[] pres = resolvePortraitSpeaker(filename, null);
        if (pres != null) {
            if (tmpFile.length() > MAX_PORTRAIT_BYTES) throw new JSONException("Portrait image exceeds 2 MB limit");
            File tmpPort = new File(portraitsDir, pres[0] + pres[1] + ".tmp");
            try (FileInputStream in = new FileInputStream(tmpFile); FileOutputStream out = new FileOutputStream(tmpPort)) {
                copyStream(in, out, MAX_PORTRAIT_BYTES);
            }
            storePortraitFile(pres[0], pres[1], tmpPort);
            return new JSONObject().put("imported", 0).put("skipped", 0).put("rejected", 0).put("captions", 0).put("portraits", 1).put("speaker", pres[0]).put("local_count", localFiles().size());
        }
        String[] res = resolveVoiceId(filename, null);
        if (res == null) throw new JSONException("Could not match filename to a Voice Memory: " + filename);
        File tmpAudio = new File(audioDir, res[0] + res[1] + ".tmp");
        try (FileInputStream in = new FileInputStream(tmpFile); FileOutputStream out = new FileOutputStream(tmpAudio)) {
            copyStream(in, out, MAX_ENTRY_BYTES);
        }
        storeAudioFile(res[0], res[1], tmpAudio);
        return new JSONObject().put("imported", 1).put("skipped", 0).put("rejected", 0).put("captions", 0).put("id", res[0]).put("local_count", localFiles().size());
    }

    private JSONObject importZip(File zipFile) throws Exception {
        int imported = 0, skipped = 0, rejected = 0, portraitsAdded = 0;
        String newName = "", newLang = "";
        Map<String, String> manifestRev = new HashMap<>();
        Map<String, String> manifestPortraitsRev = new HashMap<>();
        Map<String, String> newCaps = new HashMap<>();

        try (ZipFile zf = new ZipFile(zipFile)) {
            // Pass 1: manifest.json / captions.json
            Enumeration<? extends ZipEntry> e1 = zf.entries();
            while (e1.hasMoreElements()) {
                ZipEntry ze = e1.nextElement();
                if (ze.isDirectory()) continue;
                if (!isSafeRel(ze.getName())) { rejected++; continue; }
                String norm = normRel(ze.getName());
                if (norm.contains("__MACOSX/")) continue;
                String base = (norm.contains("/") ? norm.substring(norm.lastIndexOf('/') + 1) : norm).toLowerCase(Locale.US);
                if (base.startsWith(".") || ze.getSize() > 2 * 1024 * 1024) continue;
                if ("manifest.json".equals(base)) {
                    try (InputStream is = zf.getInputStream(ze)) {
                        JSONObject m = new JSONObject(readUtf8Stream(is, 2 * 1024 * 1024));
                        String mn = m.optString("name", "");
                        String ml = m.optString("lang", "");
                        if (!mn.isEmpty()) newName = mn;
                        if (!ml.isEmpty()) newLang = ml;
                        JSONObject files = m.optJSONObject("files");
                        if (files != null) {
                            Iterator<String> it = files.keys();
                            while (it.hasNext()) {
                                String vid = it.next();
                                if (validIds.contains(vid)) {
                                    String rn = normRel(files.optString(vid, "")).toLowerCase(Locale.US);
                                    manifestRev.put(rn, vid);
                                    int sl = rn.lastIndexOf('/');
                                    manifestRev.put(sl >= 0 ? rn.substring(sl + 1) : rn, vid);
                                }
                            }
                        }
                        JSONObject c = m.optJSONObject("captions");
                        if (c != null) {
                            Iterator<String> it = c.keys();
                            while (it.hasNext()) {
                                String vid = it.next();
                                if (validIds.contains(vid)) newCaps.put(vid, c.optString(vid, ""));
                            }
                        }
                        JSONObject pmap = m.optJSONObject("portraits");
                        if (pmap != null) {
                            Iterator<String> it = pmap.keys();
                            while (it.hasNext()) {
                                String spKey = it.next();
                                String canonSp = PORTRAIT_SPEAKER_ALIAS.get(spKey.trim().toLowerCase(Locale.US));
                                if (canonSp != null) {
                                    String rn = normRel(pmap.optString(spKey, "")).toLowerCase(Locale.US);
                                    manifestPortraitsRev.put(rn, canonSp);
                                    int sl = rn.lastIndexOf('/');
                                    manifestPortraitsRev.put(sl >= 0 ? rn.substring(sl + 1) : rn, canonSp);
                                }
                            }
                        }
                    } catch (Exception ignored) {}
                } else if ("captions.json".equals(base)) {
                    try (InputStream is = zf.getInputStream(ze)) {
                        JSONObject c = new JSONObject(readUtf8Stream(is, 2 * 1024 * 1024));
                        Iterator<String> it = c.keys();
                        while (it.hasNext()) {
                            String vid = it.next();
                            if (validIds.contains(vid)) newCaps.put(vid, c.optString(vid, ""));
                        }
                    } catch (Exception ignored) {}
                }
            }

            // Pass 2: audio clips and optional speaker portraits
            Enumeration<? extends ZipEntry> e2 = zf.entries();
            while (e2.hasMoreElements()) {
                ZipEntry ze = e2.nextElement();
                if (ze.isDirectory() || !isSafeRel(ze.getName())) continue;
                String norm = normRel(ze.getName());
                String base = (norm.contains("/") ? norm.substring(norm.lastIndexOf('/') + 1) : norm).toLowerCase(Locale.US);
                if ("manifest.json".equals(base) || "captions.json".equals(base)) continue;
                String[] pres = resolvePortraitSpeaker(ze.getName(), manifestPortraitsRev);
                if (pres != null) {
                    if (ze.getSize() > MAX_PORTRAIT_BYTES) { skipped++; continue; }
                    File tmpP = new File(portraitsDir, pres[0] + pres[1] + ".tmp");
                    try (InputStream is = zf.getInputStream(ze); FileOutputStream out = new FileOutputStream(tmpP)) {
                        long n = copyStream(is, out, MAX_PORTRAIT_BYTES);
                        if (n == 0) { tmpP.delete(); skipped++; continue; }
                    } catch (Exception ex) {
                        tmpP.delete();
                        skipped++;
                        continue;
                    }
                    storePortraitFile(pres[0], pres[1], tmpP);
                    portraitsAdded++;
                    continue;
                }
                String[] res = resolveVoiceId(ze.getName(), manifestRev);
                if (res == null) { skipped++; continue; }
                File tmp = new File(audioDir, res[0] + res[1] + ".tmp");
                try (InputStream is = zf.getInputStream(ze); FileOutputStream out = new FileOutputStream(tmp)) {
                    long n = copyStream(is, out, MAX_ENTRY_BYTES);
                    if (n == 0) { tmp.delete(); skipped++; continue; }
                } catch (Exception ex) {
                    tmp.delete();
                    skipped++;
                    continue;
                }
                storeAudioFile(res[0], res[1], tmp);
                imported++;
            }
        }

        synchronized (lock) {
            if (!newName.isEmpty()) packName = newName;
            if (!newLang.isEmpty()) packLang = newLang;
            if (!newCaps.isEmpty()) captions.putAll(newCaps);
            if (!newName.isEmpty() || !newLang.isEmpty() || !newCaps.isEmpty()) savePackLocked();
        }
        return new JSONObject()
                .put("imported", imported)
                .put("skipped", skipped)
                .put("rejected", rejected)
                .put("captions", newCaps.size())
                .put("portraits", portraitsAdded)
                .put("local_count", localFiles().size());
    }

    JSONObject startDownload(String urlOverride) throws JSONException {
        final String url;
        final String pat;
        synchronized (lock) {
            if (dlRunning) return downloadStatusLocked();
            url = validateUrl(urlOverride != null ? urlOverride : baseUrl);
            if (url.isEmpty()) throw new JSONException("No Pack URL configured");
            if (urlOverride != null) {
                baseUrl = url;
                saveStateLocked();
            }
            pat = pattern;
            dlCancel = false;
            dlRunning = true;
            dlPhase = "starting";
            dlDone = dlTotal = dlDownloaded = dlSkipped = dlFailed = 0;
            dlBytesDone = dlBytesTotal = 0;
            dlError = "";
        }
        new Thread(() -> downloadWorker(url, pat), "voice-dl").start();
        return downloadStatus();
    }

    JSONObject cancelDownload() throws JSONException {
        dlCancel = true;
        return downloadStatus();
    }

    private void downloadWorker(String url, String pat) {
        try {
            String lowPath = url.split("\\?", 2)[0].toLowerCase(Locale.US);
            if (lowPath.endsWith(".zip")) {
                downloadZip(url);
                return;
            }
            String manifestUrl = lowPath.endsWith(".json") ? url : (url.replaceAll("/+$", "") + "/manifest.json");
            String base = lowPath.endsWith(".json") ? url.substring(0, url.lastIndexOf('/') + 1) : (url.replaceAll("/+$", "") + "/");
            JSONObject manifest = null;
            try {
                HttpURLConnection conn = (HttpURLConnection) new URL(manifestUrl).openConnection();
                conn.setRequestProperty("User-Agent", "LinkNotes/1.6");
                conn.setConnectTimeout(15000);
                conn.setReadTimeout(20000);
                if (conn.getResponseCode() == 200) {
                    String ct = String.valueOf(conn.getContentType()).toLowerCase(Locale.US);
                    if (ct.contains("zip")) {
                        conn.disconnect();
                        downloadZip(manifestUrl);
                        return;
                    }
                    try (InputStream is = conn.getInputStream()) {
                        JSONObject parsed = new JSONObject(readUtf8Stream(is, 2 * 1024 * 1024));
                        if (parsed.optJSONObject("files") != null) manifest = parsed;
                    }
                }
                conn.disconnect();
            } catch (Exception ignored) {}

            List<String[]> items = new ArrayList<>();
            if (manifest != null) {
                synchronized (lock) {
                    String mn = manifest.optString("name", "");
                    String ml = manifest.optString("lang", "");
                    if (!mn.isEmpty()) packName = mn;
                    if (!ml.isEmpty()) packLang = ml;
                    JSONObject c = manifest.optJSONObject("captions");
                    if (c != null) {
                        Iterator<String> it = c.keys();
                        while (it.hasNext()) {
                            String vid = it.next();
                            if (validIds.contains(vid)) captions.put(vid, c.optString(vid, ""));
                        }
                    }
                    savePackLocked();
                }
                JSONObject files = manifest.getJSONObject("files");
                Iterator<String> it = files.keys();
                while (it.hasNext()) {
                    String vid = it.next();
                    if (validIds.contains(vid)) items.add(new String[]{vid, files.optString(vid, "")});
                }
            } else {
                for (int i = 0; i < voices.length(); i++) {
                    JSONObject v = voices.getJSONObject(i);
                    items.add(new String[]{v.optString("id"), formatPattern(pat, v)});
                }
            }

            Map<String, String> local = localFiles();
            synchronized (lock) { dlPhase = "downloading"; dlTotal = items.size(); dlDone = 0; }
            for (int i = 0; i < items.size(); i++) {
                if (dlCancel) {
                    synchronized (lock) { dlRunning = false; dlPhase = "cancelled"; }
                    return;
                }
                String vid = items.get(i)[0];
                String rel = items.get(i)[1];
                if (local.containsKey(vid)) {
                    synchronized (lock) { dlSkipped++; dlDone = i + 1; }
                    continue;
                }
                String targetUrl = (rel.startsWith("http://") || rel.startsWith("https://"))
                        ? rel
                        : base + encodePath(rel.replaceFirst("^/+", ""));
                String cleanRel = rel.split("\\?", 2)[0];
                int dot = cleanRel.lastIndexOf('.');
                String ext = dot >= 0 ? cleanRel.substring(dot).toLowerCase(Locale.US) : ".mp3";
                if (!AUDIO_EXTS.containsKey(ext)) ext = ".mp3";
                File tmp = new File(audioDir, vid + ext + ".tmp");
                HttpURLConnection conn = null;
                try {
                    conn = (HttpURLConnection) new URL(targetUrl).openConnection();
                    conn.setRequestProperty("User-Agent", "LinkNotes/1.6");
                    conn.setConnectTimeout(15000);
                    conn.setReadTimeout(25000);
                    if (conn.getResponseCode() != 200) throw new Exception("HTTP " + conn.getResponseCode());
                    try (InputStream is = conn.getInputStream(); FileOutputStream out = new FileOutputStream(tmp)) {
                        byte[] buf = new byte[32768];
                        long total = 0;
                        int r;
                        while ((r = is.read(buf)) > 0) {
                            if (dlCancel) throw new InterruptedException();
                            total += r;
                            if (total > MAX_ENTRY_BYTES) throw new Exception("file too large");
                            out.write(buf, 0, r);
                        }
                    }
                    storeAudioFile(vid, ext, tmp);
                    synchronized (lock) { dlDownloaded++; dlDone = i + 1; }
                } catch (InterruptedException ie) {
                    tmp.delete();
                    synchronized (lock) { dlRunning = false; dlPhase = "cancelled"; }
                    return;
                } catch (Exception ex) {
                    tmp.delete();
                    synchronized (lock) { dlFailed++; dlDone = i + 1; }
                } finally {
                    if (conn != null) conn.disconnect();
                }
            }
            synchronized (lock) { dlRunning = false; dlPhase = "done"; }
        } catch (Exception e) {
            synchronized (lock) { dlRunning = false; dlPhase = "error"; dlError = e.getMessage() == null ? "Download failed" : e.getMessage(); }
        }
    }

    private void downloadZip(String url) throws Exception {
        File tmpZip = new File(storageDir, "download.zip.tmp");
        HttpURLConnection conn = null;
        try {
            synchronized (lock) { dlPhase = "downloading_zip"; }
            conn = (HttpURLConnection) new URL(url).openConnection();
            conn.setRequestProperty("User-Agent", "LinkNotes/1.6");
            conn.setConnectTimeout(15000);
            conn.setReadTimeout(60000);
            if (conn.getResponseCode() != 200) throw new Exception("HTTP " + conn.getResponseCode());
            long total = conn.getContentLengthLong();
            synchronized (lock) { dlBytesTotal = Math.max(0, total); }
            try (InputStream is = conn.getInputStream(); FileOutputStream out = new FileOutputStream(tmpZip)) {
                byte[] buf = new byte[65536];
                long done = 0;
                int r;
                while ((r = is.read(buf)) > 0) {
                    if (dlCancel) {
                        synchronized (lock) { dlRunning = false; dlPhase = "cancelled"; }
                        return;
                    }
                    done += r;
                    if (done > MAX_IMPORT_BYTES) throw new Exception("Archive exceeds 512 MB limit");
                    out.write(buf, 0, r);
                    synchronized (lock) { dlBytesDone = done; }
                }
            }
            synchronized (lock) { dlPhase = "extracting"; }
            JSONObject res = importZip(tmpZip);
            synchronized (lock) {
                dlRunning = false;
                dlPhase = "done";
                dlDownloaded = res.optInt("imported", 0);
                dlSkipped = res.optInt("skipped", 0);
                dlDone = dlTotal = dlDownloaded;
            }
        } finally {
            if (conn != null) conn.disconnect();
            tmpZip.delete();
        }
    }

    private static String encodePath(String path) throws Exception {
        String[] parts = path.split("/");
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < parts.length; i++) {
            if (i > 0) sb.append('/');
            sb.append(URLEncoder.encode(parts[i], "UTF-8").replace("+", "%20"));
        }
        return sb.toString();
    }

    private static boolean looksLikeZip(File f) {
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] h = new byte[4];
            return in.read(h) == 4 && h[0] == 'P' && h[1] == 'K' && h[2] == 3 && h[3] == 4;
        } catch (Exception e) {
            return false;
        }
    }

    private static long copyStream(InputStream in, FileOutputStream out, long maxBytes) throws Exception {
        byte[] buf = new byte[65536];
        long total = 0;
        int r;
        while ((r = in.read(buf)) > 0) {
            total += r;
            if (total > maxBytes) throw new Exception("Entry exceeds size limit");
            out.write(buf, 0, r);
        }
        return total;
    }

    private static void writeAtomic(File dest, byte[] data) throws Exception {
        dest.getParentFile().mkdirs();
        File tmp = new File(dest.getParentFile(), dest.getName() + ".tmp");
        try (FileOutputStream out = new FileOutputStream(tmp)) { out.write(data); }
        if (!tmp.renameTo(dest)) {
            if (dest.exists()) dest.delete();
            tmp.renameTo(dest);
        }
    }

    private static String readUtf8(File f) throws Exception {
        try (FileInputStream in = new FileInputStream(f)) {
            return readUtf8Stream(in, (int) Math.min(f.length() + 1, 4 * 1024 * 1024));
        }
    }

    private static String readUtf8Stream(InputStream in, int maxBytes) throws Exception {
        byte[] buf = new byte[8192];
        java.io.ByteArrayOutputStream bos = new java.io.ByteArrayOutputStream();
        int total = 0, r;
        while ((r = in.read(buf)) > 0) {
            total += r;
            if (total > maxBytes) throw new Exception("JSON too large");
            bos.write(buf, 0, r);
        }
        return new String(bos.toByteArray(), StandardCharsets.UTF_8);
    }
}

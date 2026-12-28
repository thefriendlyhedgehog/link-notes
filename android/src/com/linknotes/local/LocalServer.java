package com.linknotes.local;

import android.content.Context;
import android.content.res.AssetManager;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.HttpURLConnection;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.InterfaceAddress;
import java.net.NetworkInterface;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URL;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.security.SecureRandom;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TimeZone;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class LocalServer {
    private static final String TAG = "LinkNotesServer";
    public static final int HTTP_PORT = 8765;
    public static final int UDP_PORT = 8766;
    public static final int PAIR_BEACON_PORT = 8767;
    private static final int MAX_BODY = 32 * 1024 * 1024;
    private static final int MAX_BODY_UNPAIRED = 64 * 1024;
    private static final int MAX_DOWNLOAD = 8 * 1024 * 1024;
    private static final int PAIR_ATTEMPTS = 5;

    private final Context ctx;
    private final AssetManager assets;
    private final File dataDir;
    private final File savesDir;
    private final File autobuildsDir;
    private final File photosDir;

    private final Object lock = new Object();
    private byte[] itemsBytes;
    private byte[] modsBytes;
    private JSONObject modsOverlay;
    private JSONArray itemsArray;
    private JSONArray quests = new JSONArray();
    private VoiceState voices;
    private Map<String, String> actorNames = new HashMap<>();

    private JSONObject summary;
    private JSONObject lastSync = new JSONObject();
    private JSONObject live = new JSONObject();
    private JSONArray notes = new JSONArray();
    private JSONArray itembox = new JSONArray();
    private JSONArray autobuilds = new JSONArray();
    private JSONArray photos = new JSONArray();
    private final Map<String, List<String>> pendingWithdrawBatches = new LinkedHashMap<>();

    private String bridgeToken;
    private final Set<String> sessions = new HashSet<>();
    private String pairCode = null;
    private long pairCodeExpiresMs = 0;
    private int pairAttempts = 0;
    private volatile long switchPairExpiresMs = 0;
    private int sharingRev = 1;
    private Choice choice = new Choice(); // guarded by lock

    private volatile boolean running = false;
    private ServerSocket httpSocket;
    private DatagramSocket udpSocket;
    private ExecutorService pool;

    public LocalServer(Context context) {
        this.ctx = context.getApplicationContext();
        this.assets = ctx.getAssets();
        this.dataDir = new File(ctx.getFilesDir(), "data");
        this.savesDir = new File(ctx.getFilesDir(), "saves");
        this.autobuildsDir = new File(dataDir, "autobuilds");
        this.photosDir = new File(dataDir, "photos");
        dataDir.mkdirs();
        savesDir.mkdirs();
        autobuildsDir.mkdirs();
        photosDir.mkdirs();
        initState();
    }

    private void initState() {
        try {
            itemsBytes = readAsset("data/items.json");
            itemsArray = new JSONArray(new String(itemsBytes, StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.e(TAG, "Failed to load items.json", e);
            itemsBytes = "[]".getBytes(StandardCharsets.UTF_8);
            itemsArray = new JSONArray();
        }
        try {
            JSONObject obj = new JSONObject(new String(readAsset("data/actor_names.json"), StandardCharsets.UTF_8));
            java.util.Iterator<String> it = obj.keys();
            while (it.hasNext()) {
                String k = it.next();
                actorNames.put(k, obj.optString(k, k));
            }
        } catch (Exception e) {
            Log.w(TAG, "actor_names.json not loaded", e);
        }
        try {
            modsBytes = readAsset("data/mods.json");
            modsOverlay = new JSONObject(new String(modsBytes, StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.w(TAG, "mods.json not loaded", e);
            modsBytes = "{\"mods\":[],\"items\":[]}".getBytes(StandardCharsets.UTF_8);
            modsOverlay = null;
        }
        try {
            quests = new JSONArray(new String(readAsset("data/quests.json"), StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.w(TAG, "quests.json not loaded", e);
        }
        try {
            JSONArray voicesArr = new JSONArray(new String(readAsset("data/voices.json"), StandardCharsets.UTF_8));
            voices = new VoiceState(voicesArr, new File(dataDir, "voices"));
        } catch (Exception e) {
            Log.w(TAG, "voices.json not loaded", e);
            voices = new VoiceState(new JSONArray(), new File(dataDir, "voices"));
        }

        try {
            loadAuth();
            notes = readJsonArrayFile(new File(dataDir, "notes.json"));
            itembox = readJsonArrayFile(new File(dataDir, "itembox.json"));
            autobuilds = readJsonArrayFile(new File(dataDir, "autobuilds.json"));
            photos = readJsonArrayFile(new File(dataDir, "photos.json"));
            File chosen = new File(dataDir, "choice.json");
            if (chosen.isFile()) choice = Choice.from(new JSONObject(new String(readFileBytes(chosen), StandardCharsets.UTF_8)));

            live.put("active", false);
            live.put("x", 0.0);
            live.put("y", 150.0);
            live.put("z", 0.0);
            live.put("fx", 0.0);
            live.put("fy", 0.0);
            live.put("fz", -1.0);
            live.put("layer", "surface");
            live.put("heading", 0.0);
            live.put("ts", JSONObject.NULL);
            live.put("epoch", 0.0);
            live.put("source", "none");
            live.put("packet_count", 0);
            live.put("last_event", JSONObject.NULL);
            live.put("memory_action", JSONObject.NULL);
            live.put("active_memory_id", JSONObject.NULL);

            lastSync.put("timestamp", JSONObject.NULL);
            lastSync.put("source", JSONObject.NULL);
            lastSync.put("filename", JSONObject.NULL);

            summary = SaveParser.emptySummary(itemsArray, modsOverlay);
            File latestSav = new File(savesDir, "latest_progress.sav");
            if (latestSav.isFile()) {
                try {
                    applySave(readFileBytes(latestSav), "latest_progress.sav", "cached", latestSav.lastModified());
                } catch (Exception e) {
                    Log.w(TAG, "Cached save parse failed", e);
                }
            }
        } catch (Exception e) {
            Log.e(TAG, "initState error", e);
        }
    }

    private void loadAuth() throws Exception {
        File f = new File(dataDir, "auth.json");
        if (f.isFile()) {
            try {
                JSONObject o = new JSONObject(new String(readFileBytes(f), StandardCharsets.UTF_8));
                String t = o.optString("token", "");
                if (t.length() >= 32) {
                    bridgeToken = t;
                    JSONArray arr = o.optJSONArray("sessions");
                    if (arr != null) {
                        for (int i = 0; i < arr.length(); i++) sessions.add(arr.getString(i));
                    }
                    return;
                }
            } catch (Exception ignored) {}
        }
        bridgeToken = randomHex(32);
        saveAuth();
    }

    private void saveAuth() {
        try {
            JSONObject o = new JSONObject();
            o.put("token", bridgeToken);
            JSONArray arr = new JSONArray();
            for (String s : sessions) arr.put(s);
            o.put("sessions", arr);
            writeFileBytes(new File(dataDir, "auth.json"), o.toString(2).getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.e(TAG, "saveAuth failed", e);
        }
    }

    public synchronized void start() {
        if (running) return;
        running = true;
        pool = Executors.newCachedThreadPool();

        pool.execute(() -> keepRunning("UDP", this::runUdpLoop));
        pool.execute(() -> keepRunning("HTTP", this::runHttpLoop));
    }

    public synchronized void stop() {
        running = false;
        try { if (httpSocket != null) httpSocket.close(); } catch (Exception ignored) {}
        try { if (udpSocket != null) udpSocket.close(); } catch (Exception ignored) {}
        if (pool != null) pool.shutdownNow();
    }

    /** Keeps a listener alive: a network change or a busy port must not end it until the app restarts. */
    private void keepRunning(String name, java.util.concurrent.Callable<Void> listener) {
        while (running) {
            try {
                listener.call();
            } catch (Exception e) {
                if (!running) return;
                Log.e(TAG, name + " listener stopped, trying again", e);
            }
            try {
                Thread.sleep(2000);
            } catch (InterruptedException e) {
                return;
            }
        }
    }

    private Void runUdpLoop() throws IOException {
        try (DatagramSocket sock = new DatagramSocket(UDP_PORT)) {
            udpSocket = sock;
            udpSocket.setBroadcast(true);
            byte[] buf = new byte[4096];
            Log.i(TAG, "UDP telemetry listening on :" + UDP_PORT);
            while (running) {
                DatagramPacket pkt = new DatagramPacket(buf, buf.length);
                udpSocket.receive(pkt);
                String msg = new String(pkt.getData(), 0, pkt.getLength(), StandardCharsets.UTF_8).trim();
                try {
                    JSONObject obj = new JSONObject(msg);
                    String ptype = obj.optString("type", "pos");
                    String tok = obj.optString("tok", "");
                    if ("discover".equals(ptype)) {
                        boolean windowOpen = System.currentTimeMillis() < switchPairExpiresMs;
                        boolean knownTok = !tok.isEmpty() && constantTimeEq(tok, bridgeToken);
                        if (windowOpen || knownTok) {
                            String reply = "ZNPAIR\nhost=" + getLanIp()
                                    + "\nport=" + UDP_PORT
                                    + "\nhttp_port=" + HTTP_PORT
                                    + "\ntoken=" + bridgeToken + "\n";
                            byte[] rb = reply.getBytes(StandardCharsets.UTF_8);
                            udpSocket.send(new DatagramPacket(rb, rb.length, pkt.getSocketAddress()));
                            if (windowOpen) switchPairExpiresMs = 0;
                            Log.i(TAG, "Sent ZNPAIR offer to " + pkt.getSocketAddress());
                        }
                        continue;
                    }
                    if (!constantTimeEq(tok, bridgeToken)) continue;
                    if (switchPairExpiresMs > 0) switchPairExpiresMs = 0;
                    if ("choice".equals(ptype)) {
                        synchronized (lock) {
                            if (choice.take(obj)) saveChoice();
                        }
                        continue;
                    }
                    if ("voices".equals(ptype)) {
                        voices.take(obj);
                        continue;
                    }
                    updateLive(obj, true);
                    if (obj.has("ch")) {
                        String answer;
                        synchronized (lock) { answer = choice.answer(obj.getLong("ch"), bridgeToken, System.currentTimeMillis()); }
                        if (answer != null) {
                            byte[] ab = answer.getBytes(StandardCharsets.UTF_8);
                            udpSocket.send(new DatagramPacket(ab, ab.length, pkt.getSocketAddress()));
                        }
                    }
                    if (obj.has("vr")) {
                        String vanswer = voices.answer(obj.getLong("vr"), bridgeToken, System.currentTimeMillis());
                        if (vanswer != null) {
                            byte[] vb = vanswer.getBytes(StandardCharsets.UTF_8);
                            udpSocket.send(new DatagramPacket(vb, vb.length, pkt.getSocketAddress()));
                        }
                    }
                } catch (Exception ignored) {}
            }
        }
        return null;
    }

    private Void runHttpLoop() throws IOException {
        try (ServerSocket sock = new ServerSocket(HTTP_PORT)) {
            httpSocket = sock;
            Log.i(TAG, "HTTP server listening on :" + HTTP_PORT);
            while (running) {
                Socket client = httpSocket.accept();
                pool.execute(() -> handleClient(client));
            }
        }
        return null;
    }

    private void handleClient(Socket sock) {
        try (Socket s = sock) {
            s.setSoTimeout(15000);
            BufferedInputStream in = new BufferedInputStream(s.getInputStream());
            OutputStream out = s.getOutputStream();

            String reqLine = readLine(in);
            if (reqLine == null || reqLine.isEmpty()) return;
            String[] parts = reqLine.split(" ");
            if (parts.length < 2) return;
            String method = parts[0].toUpperCase(Locale.US);
            String rawTarget = parts[1];
            int qIdx = rawTarget.indexOf('?');
            String path = URLDecoder.decode(qIdx >= 0 ? rawTarget.substring(0, qIdx) : rawTarget, "UTF-8");

            Map<String, String> headers = new HashMap<>();
            long contentLen = 0;
            String line;
            while ((line = readLine(in)) != null && !line.isEmpty()) {
                int c = line.indexOf(':');
                if (c > 0) {
                    String k = line.substring(0, c).trim().toLowerCase(Locale.US);
                    String v = line.substring(c + 1).trim();
                    headers.put(k, v);
                    if ("content-length".equals(k)) {
                        try { contentLen = Long.parseLong(v); } catch (NumberFormatException e) { contentLen = -1; }
                    }
                }
            }

            // A web page open in the phone's browser also reaches this server from the phone itself, so
            // being local is not enough: the address must be ours, and the page asking must be ours too.
            String host = headers.getOrDefault("host", "");
            boolean isLocal = s.getInetAddress() != null && s.getInetAddress().isLoopbackAddress() && isLoopbackHost(host);
            String origin = headers.get("origin");
            if (!"GET".equals(method) && origin != null && !origin.replaceFirst("^https?://", "").equalsIgnoreCase(host)) {
                sendJson(out, 403, "{\"error\":\"Request from another site\"}");
                return;
            }
            boolean authed = isLocal || isAuthorized(headers);

            // Stream large Voice Pack uploads directly to a temp file (no full-zip RAM buffering).
            if ("POST".equals(method) && "/api/voices/import".equals(path)) {
                if (!authed) {
                    sendJson(out, 401, "{\"error\":\"Unauthorized\"}");
                    return;
                }
                if (contentLen <= 0 || contentLen > VoiceState.MAX_IMPORT_BYTES) {
                    sendJson(out, contentLen > VoiceState.MAX_IMPORT_BYTES ? 413 : 400,
                            "{\"error\":\"Upload size out of range (max 512 MB)\"}");
                    return;
                }
                String fname = URLDecoder.decode(headers.getOrDefault("x-filename", "pack.zip"), "UTF-8");
                File tmp = File.createTempFile("voice_import_", ".tmp", ctx.getCacheDir());
                try {
                    try (FileOutputStream fos = new FileOutputStream(tmp)) {
                        byte[] buf = new byte[65536];
                        long left = contentLen;
                        while (left > 0) {
                            int want = (int) Math.min(buf.length, left);
                            int r = in.read(buf, 0, want);
                            if (r <= 0) throw new IOException("Upload was cut off");
                            fos.write(buf, 0, r);
                            left -= r;
                        }
                    }
                    JSONObject res = voices.importFile(fname, tmp);
                    sendJson(out, 200, res.toString());
                } catch (Exception e) {
                    JSONObject err = new JSONObject();
                    err.put("error", e.getMessage() == null ? "Import failed" : e.getMessage());
                    sendJson(out, 400, err.toString());
                } finally {
                    tmp.delete();
                }
                return;
            }

            if (contentLen < 0 || contentLen > (authed ? MAX_BODY : MAX_BODY_UNPAIRED)) {
                if (authed) sendJson(out, 413, "{\"error\":\"Upload is too large\"}");
                else sendJson(out, 401, "{\"error\":\"Unauthorized\"}");
                return;
            }
            byte[] body = readExact(in, (int) contentLen);
            if (body == null) { // the sender stopped halfway, for example when the game closes its save
                sendJson(out, 400, "{\"error\":\"Upload was cut off\"}");
                return;
            }

            if ("OPTIONS".equals(method)) {
                sendResponse(out, 204, "text/plain", new byte[0], null);
                return;
            }

            try {
                if ("GET".equals(method)) {
                    handleGet(path, headers, authed, isLocal, out);
                } else if ("POST".equals(method)) {
                    handlePost(path, headers, body, authed, isLocal, out);
                } else if ("DELETE".equals(method)) {
                    handleDelete(path, authed, out);
                } else {
                    sendJson(out, 405, "{\"error\":\"Method not allowed\"}");
                }
            } catch (org.json.JSONException e) {
                sendJson(out, 400, "{\"error\":\"Invalid request\"}");
            }
        } catch (Exception e) {
            Log.d(TAG, "Client error: " + e.getMessage());
        }
    }

    private static boolean isLoopbackHost(String host) {
        String name = host.toLowerCase(Locale.US).replaceFirst(":\\d+$", "");
        return "127.0.0.1".equals(name) || "localhost".equals(name) || "[::1]".equals(name);
    }

    private boolean isAuthorized(Map<String, String> headers) {
        String htok = headers.get("x-bridge-token");
        if (htok != null && constantTimeEq(htok, bridgeToken)) return true;
        String cookie = headers.get("cookie");
        if (cookie != null) {
            for (String part : cookie.split(";")) {
                String p = part.trim();
                if (p.startsWith("zn_session=")) {
                    String val = p.substring("zn_session=".length()).trim();
                    synchronized (lock) {
                        if (sessions.contains(val)) return true;
                    }
                }
            }
        }
        return false;
    }

    private void handleGet(String path, Map<String, String> headers, boolean authed, boolean isLocal, OutputStream out) throws Exception {
        if (path.startsWith("/api/")) {
            if (!authed) {
                sendJson(out, 401, "{\"error\":\"Unauthorized — pair this device first\"}");
                return;
            }
            if ("/api/items".equals(path)) {
                sendResponse(out, 200, "application/json; charset=utf-8", itemsBytes, null);
                return;
            }
            if ("/api/actor-names".equals(path)) {
                sendJson(out, 200, new JSONObject(currentActorNames()).toString());
                return;
            }
            if ("/api/mods".equals(path)) {
                sendResponse(out, 200, "application/json; charset=utf-8", modsBytes, null);
                return;
            }
            if ("/api/state".equals(path)) {
                sendJson(out, 200, buildStateJson(isLocal).toString());
                return;
            }
            if ("/api/live".equals(path)) {
                JSONObject lv;
                synchronized (lock) {
                    lv = new JSONObject(live.toString());
                    lv.put("save_ts", lastSync.opt("timestamp"));
                    lv.put("sharing_rev", sharingRev);
                    lv.put("choice_rev", choice.rev());
                    lv.put("voice_rev", voices.rev());
                    long remMs = switchPairExpiresMs - System.currentTimeMillis();
                    lv.put("pair_window_sec", remMs > 0 ? (int) ((remMs + 999) / 1000) : 0);
                }
                sendJson(out, 200, lv.toString());
                return;
            }
            if ("/api/choice".equals(path)) {
                String json;
                synchronized (lock) { json = choice.json().toString(); }
                sendJson(out, 200, json);
                return;
            }
            if ("/api/notes".equals(path)) {
                String json;
                synchronized (lock) { json = notes.toString(); }
                sendJson(out, 200, json);
                return;
            }
            if ("/api/voices".equals(path)) {
                sendJson(out, 200, voices.snapshot().toString());
                return;
            }
            if ("/api/voices/download-status".equals(path)) {
                sendJson(out, 200, voices.downloadStatus().toString());
                return;
            }
            if (path.startsWith("/api/voices/audio/")) {
                String id = sanitizeId(path.substring("/api/voices/audio/".length()));
                String[] mime = new String[1];
                File af = voices.ensureAudioFile(id, mime);
                if (af == null || !af.isFile()) {
                    sendJson(out, 404, "{\"error\":\"Audio not found\"}");
                    return;
                }
                sendAudioRange(out, af, mime[0], headers.get("range"));
                return;
            }
            if (path.startsWith("/api/voices/portrait/")) {
                String sp = sanitizeId(path.substring("/api/voices/portrait/".length()));
                String[] mime = new String[1];
                File pf = voices.portraitFile(sp, mime);
                if (pf == null || !pf.isFile()) {
                    sendJson(out, 404, "{\"error\":\"Portrait not found\"}");
                    return;
                }
                sendResponse(out, 200, mime[0], readFileBytes(pf), null);
                return;
            }
            if (path.startsWith("/api/notes/") && path.endsWith("/audio")) {
                String id = sanitizeId(path.substring("/api/notes/".length(), path.length() - "/audio".length()));
                String ctype = null;
                synchronized (lock) {
                    for (int i = 0; i < notes.length(); i++) {
                        JSONObject n = notes.getJSONObject(i);
                        if (id.equals(n.optString("id"))) ctype = n.optString("audio", null);
                    }
                }
                File clip = new File(new File(dataDir, "notes_audio"), id);
                if (ctype != null && clip.isFile()) sendResponse(out, 200, ctype, readFileBytes(clip), null);
                else sendJson(out, 404, "{\"error\":\"Recording not found\"}");
                return;
            }
            if ("/api/itembox".equals(path)) {
                JSONArray enriched = new JSONArray();
                synchronized (lock) {
                    for (int i = 0; i < itembox.length(); i++) {
                        enriched.put(enrichItem(itembox.getJSONObject(i)));
                    }
                }
                sendJson(out, 200, enriched.toString());
                return;
            }
            if ("/api/autobuilds".equals(path)) {
                String json;
                synchronized (lock) { json = autobuilds.toString(); }
                sendJson(out, 200, json);
                return;
            }
            if ("/api/photos".equals(path)) {
                String json;
                synchronized (lock) { json = photos.toString(); }
                sendJson(out, 200, json);
                return;
            }
            if (path.startsWith("/api/autobuilds/") && path.endsWith("/thumb")) {
                String id = sanitizeId(path.substring("/api/autobuilds/".length(), path.length() - "/thumb".length()));
                File fp = new File(autobuildsDir, id + ".png");
                File fj = new File(autobuildsDir, id + ".jpg");
                if (fp.isFile()) sendResponse(out, 200, "image/png", readFileBytes(fp), null);
                else if (fj.isFile()) sendResponse(out, 200, "image/jpeg", readFileBytes(fj), null);
                else sendJson(out, 404, "{\"error\":\"Thumbnail not found\"}");
                return;
            }
            if (path.startsWith("/api/photos/") && path.endsWith("/image")) {
                String id = path.substring("/api/photos/".length(), path.length() - "/image".length());
                String sid = sanitizeId(id);
                File fj = new File(photosDir, sid + ".jpg");
                File fp = new File(photosDir, sid + ".png");
                if (fj.isFile()) sendResponse(out, 200, "image/jpeg", readFileBytes(fj), null);
                else if (fp.isFile()) sendResponse(out, 200, "image/png", readFileBytes(fp), null);
                else sendJson(out, 404, "{\"error\":\"Photo not found\"}");
                return;
            }
            if ("/api/bridge/status".equals(path)) {
                boolean hasWithdraw = false;
                synchronized (lock) {
                    for (int i = 0; i < itembox.length(); i++) {
                        if (itembox.getJSONObject(i).optBoolean("will_withdraw", false)) {
                            hasWithdraw = true;
                            break;
                        }
                    }
                }
                sendText(out, 200, hasWithdraw ? "1\n" : "0\n");
                return;
            }
            if ("/api/bridge/itembox/withdraw".equals(path)) {
                sendText(out, 200, bridgeItemboxWithdrawTsv());
                return;
            }
            if ("/api/bridge/combine/list".equals(path)) {
                StringBuilder sb = new StringBuilder();
                synchronized (lock) {
                    for (int i = 0; i < autobuilds.length(); i++) {
                        JSONObject ab = autobuilds.getJSONObject(i);
                        String id = sanitizeId(ab.optString("id", ""));
                        if (ab.optBoolean("will_receive", false) && !id.isEmpty()
                                && new File(autobuildsDir, id + ".bin").isFile()) {
                            sb.append(id).append('\n');
                        }
                    }
                }
                sendText(out, 200, sb.toString());
                return;
            }
            if (path.startsWith("/api/bridge/combine/get/")) {
                String id = sanitizeId(path.substring("/api/bridge/combine/get/".length()));
                byte[] resp = bridgeCombineGetBlob(id);
                if (resp == null) {
                    sendJson(out, 404, "{\"error\":\"Blueprint blob not found\"}");
                    return;
                }
                sendResponse(out, 200, "application/octet-stream", resp, null);
                return;
            }
            sendJson(out, 404, "{\"error\":\"Not found\"}");
            return;
        }

        // Static assets from assets/public/
        String rel = "/".equals(path) ? "index.html" : path.replaceFirst("^/+", "");
        if (rel.contains("..")) {
            sendJson(out, 403, "{\"error\":\"Forbidden\"}");
            return;
        }
        try {
            byte[] content = readAsset("public/" + rel);
            sendResponse(out, 200, guessMime(rel), content, null);
        } catch (IOException e) {
            sendJson(out, 404, "{\"error\":\"Not found\"}");
        }
    }

    private void handlePost(String path, Map<String, String> headers, byte[] body,
                            boolean authed, boolean isLocal, OutputStream out) throws Exception {
        if ("/api/pair".equals(path)) {
            JSONObject req = new JSONObject(new String(body, StandardCharsets.UTF_8));
            String code = req.optString("code", "").replaceAll("[\\s-]", "");
            synchronized (lock) {
                if (pairCode != null && (System.currentTimeMillis() >= pairCodeExpiresMs || pairAttempts >= PAIR_ATTEMPTS)) pairCode = null;
                pairAttempts++;
                if (pairCode != null && constantTimeEq(pairCode, code)) {
                    String sess = randomHex(24);
                    sessions.add(sess);
                    pairCode = null;
                    saveAuth();
                    Map<String, String> extra = new HashMap<>();
                    extra.put("Set-Cookie", "zn_session=" + sess + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=31536000");
                    sendResponse(out, 200, "application/json; charset=utf-8", "{\"ok\":true}".getBytes(StandardCharsets.UTF_8), extra);
                    return;
                }
            }
            sendJson(out, 401, "{\"error\":\"Invalid or expired pairing code\"}");
            return;
        }

        if (path.startsWith("/api/") && !authed) {
            sendJson(out, 401, "{\"error\":\"Unauthorized\"}");
            return;
        }

        if ("/api/bridge/pair-window".equals(path)) {
            switchPairExpiresMs = System.currentTimeMillis() + 60_000L;
            startPairBeacon();
            JSONObject res = new JSONObject();
            res.put("active", true);
            res.put("expires_in", 60);
            res.put("lan_ip", getLanIp());
            res.put("udp_port", UDP_PORT);
            sendJson(out, 200, res.toString());
            return;
        }

        if ("/api/pair-code".equals(path)) {
            synchronized (lock) {
                int c = 100000 + new SecureRandom().nextInt(900000);
                pairCode = String.valueOf(c);
                pairCodeExpiresMs = System.currentTimeMillis() + 300_000L;
                pairAttempts = 0;
                JSONObject res = new JSONObject();
                res.put("code", pairCode);
                res.put("formatted", pairCode.substring(0, 3) + "-" + pairCode.substring(3));
                res.put("expires_in", 300);
                sendJson(out, 200, res.toString());
            }
            return;
        }

        if ("/api/live".equals(path)) {
            JSONObject payload = body.length > 0 ? new JSONObject(new String(body, StandardCharsets.UTF_8)) : new JSONObject();
            JSONObject lv = updateLive(payload, false);
            sendJson(out, 200, lv.toString());
            return;
        }

        if ("/api/choice".equals(path)) {
            String json;
            try {
                synchronized (lock) {
                    if (choice.change(new JSONObject(new String(body, StandardCharsets.UTF_8)))) saveChoice();
                    json = choice.json().toString();
                }
            } catch (org.json.JSONException e) {
                sendJson(out, 400, "{\"error\":\"Invalid choice\"}");
                return;
            }
            sendJson(out, 200, json);
            return;
        }

        if ("/api/voices/heard".equals(path)) {
            try {
                JSONObject req = body.length > 0 ? new JSONObject(new String(body, StandardCharsets.UTF_8)) : new JSONObject();
                JSONObject res;
                if (req.optBoolean("reset", false)) {
                    res = voices.setHeard(null, false, true);
                } else {
                    List<String> ids = new ArrayList<>();
                    JSONArray arr = req.optJSONArray("ids");
                    if (arr != null) {
                        for (int i = 0; i < arr.length(); i++) ids.add(arr.optString(i, ""));
                    } else if (req.has("id")) {
                        ids.add(req.optString("id", ""));
                    }
                    res = voices.setHeard(ids, req.optBoolean("heard", true), false);
                }
                sendJson(out, 200, res.toString());
            } catch (Exception e) {
                sendJson(out, 400, "{\"error\":\"Invalid voice heard payload\"}");
            }
            return;
        }

        if ("/api/voices/config".equals(path)) {
            try {
                JSONObject req = body.length > 0 ? new JSONObject(new String(body, StandardCharsets.UTF_8)) : new JSONObject();
                sendJson(out, 200, voices.setConfig(req).toString());
            } catch (Exception e) {
                JSONObject err = new JSONObject();
                err.put("error", e.getMessage() == null ? "Invalid config" : e.getMessage());
                sendJson(out, 400, err.toString());
            }
            return;
        }

        if ("/api/voices/download".equals(path)) {
            try {
                JSONObject req = body.length > 0 ? new JSONObject(new String(body, StandardCharsets.UTF_8)) : new JSONObject();
                String urlOv = req.has("url") && !req.isNull("url") ? req.optString("url", "") : null;
                sendJson(out, 200, voices.startDownload(urlOv).toString());
            } catch (Exception e) {
                JSONObject err = new JSONObject();
                err.put("error", e.getMessage() == null ? "Invalid download request" : e.getMessage());
                sendJson(out, 400, err.toString());
            }
            return;
        }

        if ("/api/upload".equals(path)) {
            String fname = headers.getOrDefault("x-filename", "progress.sav");
            try {
                applySave(body, fname, "upload", 0);
                sendJson(out, 200, buildStateJson(isLocal).toString());
            } catch (Exception e) {
                JSONObject err = new JSONObject();
                err.put("error", e.getMessage());
                sendJson(out, 400, err.toString());
            }
            return;
        }

        if ("/api/notes".equals(path)) {
            JSONObject req = new JSONObject(new String(body, StandardCharsets.UTF_8));
            JSONObject rec = new JSONObject();
            rec.put("id", uuid12());
            rec.put("title", req.optString("title", "Note"));
            rec.put("body", req.optString("body", ""));
            rec.put("tag", req.optString("tag", "Reminder"));
            rec.put("x", req.optDouble("x", 0.0));
            rec.put("y", req.optDouble("y", 150.0));
            rec.put("z", req.optDouble("z", 0.0));
            String layer = req.optString("layer", "surface");
            rec.put("layer", "sky".equals(layer) || "depths".equals(layer) ? layer : "surface");
            rec.put("created_at", nowIso());
            String stamp = req.optString("stamp", "");
            if (!stamp.isEmpty()) rec.put("stamp", stamp.substring(0, Math.min(64, stamp.length())));
            String audio = req.optString("audio", "");
            if (!audio.isEmpty()) {
                String ctype = req.optString("audio_type", "").split(";")[0].trim().toLowerCase(Locale.US);
                byte[] clip = new byte[0];
                try { clip = android.util.Base64.decode(audio, android.util.Base64.DEFAULT); } catch (IllegalArgumentException ignored) {}
                boolean known = "audio/webm".equals(ctype) || "audio/ogg".equals(ctype) || "audio/mp4".equals(ctype);
                if (!known || clip.length == 0 || clip.length > 8 * 1024 * 1024) {
                    sendJson(out, 400, "{\"error\":\"Unsupported voice recording\"}");
                    return;
                }
                File dir = new File(dataDir, "notes_audio");
                dir.mkdirs();
                try (java.io.FileOutputStream f = new java.io.FileOutputStream(new File(dir, rec.getString("id")))) {
                    f.write(clip);
                }
                rec.put("audio", ctype);
                rec.put("audio_ms", Math.max(0, req.optInt("audio_ms", 0)));
            }
            synchronized (lock) {
                notes = prepend(notes, rec);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "notes.json"), notes);
            }
            sendJson(out, 200, rec.toString());
            return;
        }

        if ("/api/itembox".equals(path)) {
            JSONObject req = new JSONObject(new String(body, StandardCharsets.UTF_8));
            String rawName = req.optString("name", "").trim();
            String itemId = req.optString("item_id", rawName).trim();
            String attachedId = req.optString("attached_id", req.optString("attached", "")).trim();
            JSONObject rec = new JSONObject();
            rec.put("id", uuid12());
            rec.put("item_id", itemId);
            rec.put("name", displayName(rawName.isEmpty() ? itemId : rawName));
            rec.put("category", req.optString("category", inferCategory(itemId)));
            rec.put("qty", Math.max(1, req.optInt("qty", 1)));
            rec.put("attached_id", attachedId);
            rec.put("attached_name", attachedId.isEmpty() ? "" : displayName(attachedId));
            rec.put("bonus", req.optString("bonus", ""));
            rec.put("will_withdraw", false);
            rec.put("source", "manual");
            rec.put("created_at", nowIso());
            synchronized (lock) {
                itembox = prepend(itembox, rec);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "itembox.json"), itembox);
            }
            sendJson(out, 200, enrichItem(rec).toString());
            return;
        }

        if (path.startsWith("/api/itembox/") && (path.endsWith("/toggle-withdraw") || path.endsWith("/toggle"))) {
            int endIdx = path.endsWith("/toggle-withdraw") ? path.length() - "/toggle-withdraw".length() : path.length() - "/toggle".length();
            String id = path.substring("/api/itembox/".length(), endIdx);
            synchronized (lock) {
                for (int i = 0; i < itembox.length(); i++) {
                    JSONObject it = itembox.getJSONObject(i);
                    if (id.equals(it.optString("id"))) {
                        it.put("will_withdraw", !it.optBoolean("will_withdraw", false));
                        sharingRev++;
                        writeJsonArrayFile(new File(dataDir, "itembox.json"), itembox);
                        sendJson(out, 200, enrichItem(it).toString());
                        return;
                    }
                }
            }
            sendJson(out, 404, "{\"error\":\"Item not found\"}");
            return;
        }

        if ("/api/autobuilds/import-hyruleworks".equals(path)) {
            JSONObject req = new JSONObject(new String(body, StandardCharsets.UTF_8));
            String urlOrId = req.optString("url", "").trim();
            if (urlOrId.isEmpty()) {
                sendJson(out, 400, "{\"error\":\"Enter a HyruleWorks URL or build ID\"}");
                return;
            }
            try {
                JSONObject rec = importHyruleWorks(urlOrId);
                sendJson(out, 200, rec.toString());
            } catch (Exception ex) {
                sendJson(out, 400, new JSONObject().put("error", ex.getMessage() != null ? ex.getMessage() : "Import failed").toString());
            }
            return;
        }

        if ("/api/autobuilds".equals(path)) {
            JSONObject req = new JSONObject(new String(body, StandardCharsets.UTF_8));
            JSONObject rec = new JSONObject();
            rec.put("id", uuid12());
            rec.put("name", req.optString("name", "Autobuild"));
            rec.put("cost", req.optInt("cost", 0));
            rec.put("notes", req.optString("notes", ""));
            rec.put("parts", req.optString("parts", ""));
            rec.put("will_receive", false);
            rec.put("has_blob", false);
            rec.put("has_thumb", false);
            rec.put("source", "manual");
            rec.put("created_at", nowIso());
            synchronized (lock) {
                autobuilds = prepend(autobuilds, rec);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "autobuilds.json"), autobuilds);
            }
            sendJson(out, 200, rec.toString());
            return;
        }

        if (path.startsWith("/api/autobuilds/") && (path.endsWith("/toggle-receive") || path.endsWith("/toggle"))) {
            int endIdx = path.endsWith("/toggle-receive") ? path.length() - "/toggle-receive".length() : path.length() - "/toggle".length();
            String id = path.substring("/api/autobuilds/".length(), endIdx);
            synchronized (lock) {
                for (int i = 0; i < autobuilds.length(); i++) {
                    JSONObject ab = autobuilds.getJSONObject(i);
                    if (id.equals(ab.optString("id"))) {
                        ab.put("will_receive", !ab.optBoolean("will_receive", false));
                        sharingRev++;
                        writeJsonArrayFile(new File(dataDir, "autobuilds.json"), autobuilds);
                        sendJson(out, 200, ab.toString());
                        return;
                    }
                }
            }
            sendJson(out, 404, "{\"error\":\"Autobuild not found\"}");
            return;
        }

        if ("/api/bridge/itembox/insert".equals(path)) {
            int count = bridgeItemboxInsertTsv(new String(body, StandardCharsets.UTF_8));
            sendText(out, 200, "OK " + count + "\n");
            return;
        }

        if ("/api/bridge/itembox/ack".equals(path)) {
            bridgeItemboxAck(new String(body, StandardCharsets.UTF_8));
            sendText(out, 200, "OK\n");
            return;
        }

        if ("/api/bridge/combine/create".equals(path)) {
            String id = bridgeCombineCreate(body);
            if (id != null) sendText(out, 200, "OK " + id + "\n");
            else sendJson(out, 400, "{\"error\":\"Invalid ZCMB payload\"}");
            return;
        }

        if ("/api/bridge/combine/ack".equals(path)) {
            String cid = sanitizeId(new String(body, StandardCharsets.UTF_8).trim());
            synchronized (lock) {
                for (int i = 0; i < autobuilds.length(); i++) {
                    JSONObject ab = autobuilds.getJSONObject(i);
                    if (cid.equals(ab.optString("id"))) {
                        ab.put("will_receive", false);
                        sharingRev++;
                        writeJsonArrayFile(new File(dataDir, "autobuilds.json"), autobuilds);
                        break;
                    }
                }
            }
            sendText(out, 200, "OK\n");
            return;
        }

        if ("/api/bridge/photo/create".equals(path)) {
            String id = bridgePhotoCreate(body);
            if (id != null) sendText(out, 200, "OK " + id + "\n");
            else sendJson(out, 400, "{\"error\":\"Invalid ZPHO payload\"}");
            return;
        }

        if ("/api/sync-ftp".equals(path)) {
            sendJson(out, 400, "{\"error\":\"Use Switch 2 live bridge auto-sync or Upload Save File on Android\"}");
            return;
        }

        sendJson(out, 404, "{\"error\":\"Not found\"}");
    }

    private void handleDelete(String path, boolean authed, OutputStream out) throws Exception {
        if (!authed) {
            sendJson(out, 401, "{\"error\":\"Unauthorized\"}");
            return;
        }
        if (path.startsWith("/api/notes/")) {
            String id = path.substring("/api/notes/".length());
            synchronized (lock) {
                notes = removeById(notes, id);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "notes.json"), notes);
            }
            new File(new File(dataDir, "notes_audio"), sanitizeId(id)).delete();
            sendJson(out, 200, "{\"ok\":true}");
            return;
        }
        if (path.startsWith("/api/itembox/")) {
            String id = path.substring("/api/itembox/".length());
            synchronized (lock) {
                itembox = removeById(itembox, id);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "itembox.json"), itembox);
            }
            sendJson(out, 200, "{\"ok\":true}");
            return;
        }
        if (path.startsWith("/api/autobuilds/")) {
            String id = sanitizeId(path.substring("/api/autobuilds/".length()));
            synchronized (lock) {
                autobuilds = removeById(autobuilds, id);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "autobuilds.json"), autobuilds);
            }
            new File(autobuildsDir, id + ".bin").delete();
            new File(autobuildsDir, id + ".jpg").delete();
            new File(autobuildsDir, id + ".png").delete();
            sendJson(out, 200, "{\"ok\":true}");
            return;
        }
        if ("/api/voices/download".equals(path)) {
            sendJson(out, 200, voices.cancelDownload().toString());
            return;
        }
        if ("/api/voices/pack".equals(path)) {
            sendJson(out, 200, voices.removePack().toString());
            return;
        }
        if (path.startsWith("/api/photos/")) {
            String id = sanitizeId(path.substring("/api/photos/".length()));
            synchronized (lock) {
                photos = removeById(photos, id);
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "photos.json"), photos);
            }
            new File(photosDir, id + ".jpg").delete();
            new File(photosDir, id + ".png").delete();
            sendJson(out, 200, "{\"ok\":true}");
            return;
        }
        sendJson(out, 404, "{\"error\":\"Not found\"}");
    }

    private void saveChoice() throws Exception {
        writeFileBytes(new File(dataDir, "choice.json"), choice.json().put("v", 3).toString().getBytes(StandardCharsets.UTF_8));
    }

    private void sendAudioRange(OutputStream out, File af, String mime, String rangeHdr) throws IOException {
        long size = af.length();
        long start = 0, end = Math.max(0, size - 1);
        int status = 200;
        if (rangeHdr != null && rangeHdr.startsWith("bytes=")) {
            String spec = rangeHdr.substring(6).split(",", 2)[0].trim();
            int dash = spec.indexOf('-');
            if (dash < 0) {
                sendRangeNotSatisfiable(out, size);
                return;
            }
            String s1 = spec.substring(0, dash).trim();
            String s2 = spec.substring(dash + 1).trim();
            try {
                if (!s1.isEmpty()) {
                    start = Long.parseLong(s1);
                    end = s2.isEmpty() ? size - 1 : Long.parseLong(s2);
                } else if (!s2.isEmpty()) {
                    long suffix = Long.parseLong(s2);
                    start = Math.max(0, size - suffix);
                    end = size - 1;
                } else {
                    sendRangeNotSatisfiable(out, size);
                    return;
                }
            } catch (NumberFormatException e) {
                sendRangeNotSatisfiable(out, size);
                return;
            }
            if (start < 0 || start >= size || end < start) {
                sendRangeNotSatisfiable(out, size);
                return;
            }
            end = Math.min(end, size - 1);
            status = 206;
        }
        long length = size == 0 ? 0 : (end - start + 1);
        StringBuilder sb = new StringBuilder();
        sb.append("HTTP/1.1 ").append(status).append(status == 206 ? " Partial Content\r\n" : " OK\r\n");
        sb.append("Content-Type: ").append(mime).append("\r\n");
        sb.append("Accept-Ranges: bytes\r\n");
        sb.append("Cache-Control: no-store\r\n");
        if (status == 206) sb.append("Content-Range: bytes ").append(start).append("-").append(end).append("/").append(size).append("\r\n");
        sb.append("Content-Length: ").append(length).append("\r\n");
        sb.append("Connection: close\r\n\r\n");
        out.write(sb.toString().getBytes(StandardCharsets.US_ASCII));
        try (FileInputStream fis = new FileInputStream(af)) {
            if (start > 0) {
                long skipped = 0;
                while (skipped < start) {
                    long s = fis.skip(start - skipped);
                    if (s <= 0) break;
                    skipped += s;
                }
            }
            byte[] buf = new byte[65536];
            long left = length;
            while (left > 0) {
                int r = fis.read(buf, 0, (int) Math.min(buf.length, left));
                if (r <= 0) break;
                out.write(buf, 0, r);
                left -= r;
            }
        }
        out.flush();
    }

    private void sendRangeNotSatisfiable(OutputStream out, long size) throws IOException {
        String hdr = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + size + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        out.write(hdr.getBytes(StandardCharsets.US_ASCII));
        out.flush();
    }

    private JSONObject updateLive(JSONObject payload, boolean fromUdp) throws Exception {
        String now = nowIso();
        double epoch = System.currentTimeMillis() / 1000.0;
        String ptype = payload.optString("type", "pos");
        synchronized (lock) {
            if ("memory".equals(ptype) || (fromUdp && ("flags".equals(ptype) || "save_flags".equals(ptype) || "ugc".equals(ptype)))) {
                if (fromUdp) live.put("packet_count", live.optInt("packet_count", 0) + 1);
                live.put("ts", now);
                live.put("epoch", epoch);
                if ("memory".equals(ptype)) {
                    String action = payload.optString("action", "").trim().toLowerCase(Locale.US);
                    int mid = payload.optInt("memory_id", -1);
                    if (!"play".equals(action) && !"stop".equals(action)) {
                        action = mid >= 0 ? "play" : "stop";
                    }
                    live.put("memory_action", action);
                    if ("play".equals(action) && mid >= 0) live.put("active_memory_id", mid);
                    else live.put("active_memory_id", JSONObject.NULL);
                    live.put("last_event", "memory:" + action);
                } else {
                    live.put("last_event", ptype);
                }
                return fromUdp ? null : new JSONObject(live.toString());
            }

            double x = payload.optDouble("x", live.optDouble("x", 0.0));
            double y = payload.optDouble("y", live.optDouble("y", 150.0));
            double z = payload.optDouble("z", live.optDouble("z", 0.0));
            double fx = payload.optDouble("fx", live.optDouble("fx", 0.0));
            double fy = payload.optDouble("fy", live.optDouble("fy", 0.0));
            double fz = payload.optDouble("fz", live.optDouble("fz", -1.0));
            if (!Double.isFinite(x + y + z + fx + fy + fz)) throw new org.json.JSONException("not a number");
            String layer = payload.optString("layer", "");
            if (!"sky".equals(layer) && !"surface".equals(layer) && !"depths".equals(layer)) {
                layer = SaveParser.layerAt(y);
            }
            double heading;
            if (payload.has("heading") && !fromUdp) {
                heading = ((payload.optDouble("heading", 0.0) % 360.0) + 360.0) % 360.0;
            } else if (fx != 0.0 || fz != 0.0) {
                heading = (Math.toDegrees(Math.atan2(fx, -fz)) + 360.0) % 360.0;
            } else {
                heading = live.optDouble("heading", 0.0);
            }
            live.put("active", payload.optBoolean("active", true));
            live.put("x", Math.round(x * 100.0) / 100.0);
            live.put("y", Math.round(y * 100.0) / 100.0);
            live.put("z", Math.round(z * 100.0) / 100.0);
            live.put("fx", Math.round(fx * 1000.0) / 1000.0);
            live.put("fy", Math.round(fy * 1000.0) / 1000.0);
            live.put("fz", Math.round(fz * 1000.0) / 1000.0);
            live.put("layer", layer);
            live.put("heading", Math.round(heading * 10.0) / 10.0);
            live.put("ts", now);
            live.put("epoch", epoch);
            live.put("source", fromUdp ? "switch2_udp" : payload.optString("source", "manual"));
            if (fromUdp) live.put("packet_count", live.optInt("packet_count", 0) + 1);
            if (fromUdp) live.put("last_event", ptype);
            return fromUdp ? null : new JSONObject(live.toString());
        }
    }

    /** storedAt: when the save was stored, or 0 for a new one, which is kept for the next start. */
    private void applySave(byte[] rawBytes, String filename, String source, long storedAt) throws Exception {
        JSONObject parsed = SaveParser.parseSaveBytes(rawBytes, itemsArray, modsOverlay, quests);
        if (storedAt == 0) writeFileBytes(new File(savesDir, "latest_progress.sav"), rawBytes);
        synchronized (lock) {
            summary = parsed;
            lastSync.put("timestamp", storedAt == 0 ? nowIso() : iso(new Date(storedAt)));
            lastSync.put("source", source);
            lastSync.put("filename", filename);
            if (!live.optBoolean("active", false) && !parsed.isNull("player")) {
                JSONObject p = parsed.getJSONObject("player");
                live.put("x", p.optDouble("x", 0.0));
                live.put("y", p.optDouble("y", 150.0));
                live.put("z", p.optDouble("z", 0.0));
                live.put("layer", p.optString("layer", "surface"));
                live.put("source", "save_pos");
            }
        }
    }

    private JSONObject buildStateJson(boolean includeToken) throws Exception {
        synchronized (lock) {
            JSONObject st = new JSONObject(summary.toString());
            st.put("last_sync", new JSONObject(lastSync.toString()));
            st.put("live", new JSONObject(live.toString()));
            st.put("lan_ip", getLanIp());
            st.put("udp_port", UDP_PORT);
            st.put("http_port", HTTP_PORT);
            if (includeToken) st.put("bridge_token", bridgeToken);
            return st;
        }
    }

    private int bridgeItemboxInsertTsv(String text) throws Exception {
        String now = nowIso();
        synchronized (lock) {
            for (String line : text.split("\n")) {
                String t = line.trim();
                if (t.isEmpty()) continue;
                String[] p = line.split("\t", -1);
                String itemId = p.length > 0 ? p[0].trim() : "";
                if (itemId.isEmpty()) continue;
                String attachedId = p.length > 1 ? p[1].trim() : "";
                int curDur = parseIntSafe(p.length > 2 ? p[2] : "", -1);
                int maxDur = parseIntSafe(p.length > 3 ? p[3] : "", -1);
                String exType = p.length > 4 ? p[4].trim() : "";
                int exVal = parseIntSafe(p.length > 5 ? p[5] : "", 0);
                int exLife = parseIntSafe(p.length > 6 ? p[6] : "", 0);
                boolean hasEx = p.length > 7 && ("1".equals(p[7].trim()) || "true".equalsIgnoreCase(p[7].trim()));

                JSONObject rec = new JSONObject();
                rec.put("id", uuid12());
                rec.put("item_id", itemId);
                rec.put("name", displayName(itemId));
                rec.put("category", inferCategory(itemId));
                rec.put("qty", 1);
                rec.put("attached_id", attachedId);
                rec.put("attached_name", attachedId.isEmpty() ? "" : displayName(attachedId));
                rec.put("cur_durability", curDur);
                rec.put("max_durability", maxDur);
                rec.put("ex_effect_type", exType);
                rec.put("ex_effect_value", exVal);
                rec.put("record_extra_life", exLife);
                rec.put("has_record_extra_life", hasEx);
                rec.put("bonus", exType.isEmpty() ? "" : (exType + " +" + exVal));
                rec.put("will_withdraw", false);
                rec.put("source", "game");
                rec.put("created_at", now);
                itembox.put(rec);
            }
            sharingRev++;
            writeJsonArrayFile(new File(dataDir, "itembox.json"), itembox);
            return itembox.length();
        }
    }

    private String bridgeItemboxWithdrawTsv() throws Exception {
        synchronized (lock) {
            List<JSONObject> sel = new ArrayList<>();
            List<String> ids = new ArrayList<>();
            for (int i = 0; i < itembox.length() && sel.size() < 10; i++) {
                JSONObject it = itembox.getJSONObject(i);
                if (it.optBoolean("will_withdraw", false)) {
                    sel.add(it);
                    ids.add(it.optString("id", ""));
                }
            }
            String batchId = uuid12();
            pendingWithdrawBatches.put(batchId, ids);
            while (pendingWithdrawBatches.size() > 16) {
                String oldest = pendingWithdrawBatches.keySet().iterator().next();
                pendingWithdrawBatches.remove(oldest);
            }
            StringBuilder sb = new StringBuilder();
            sb.append("BATCH ").append(batchId).append(" 0\n");
            for (JSONObject it : sel) {
                sb.append(it.optString("item_id", it.optString("name", ""))).append('\t')
                  .append(it.optString("attached_id", "")).append('\t')
                  .append(it.optInt("cur_durability", -1)).append('\t')
                  .append(it.optInt("max_durability", -1)).append('\t')
                  .append(it.optString("ex_effect_type", "")).append('\t')
                  .append(it.optInt("ex_effect_value", 0)).append('\t')
                  .append(it.optInt("record_extra_life", 0)).append('\t')
                  .append(it.optBoolean("has_record_extra_life", false) ? "1" : "0").append('\n');
            }
            return sb.toString();
        }
    }

    private void bridgeItemboxAck(String batchId) throws Exception {
        String bid = batchId.trim();
        synchronized (lock) {
            List<String> ids = pendingWithdrawBatches.remove(bid);
            if (ids != null && !ids.isEmpty()) {
                Set<String> set = new HashSet<>(ids);
                JSONArray next = new JSONArray();
                for (int i = 0; i < itembox.length(); i++) {
                    JSONObject it = itembox.getJSONObject(i);
                    if (!set.contains(it.optString("id"))) next.put(it);
                }
                itembox = next;
                sharingRev++;
                writeJsonArrayFile(new File(dataDir, "itembox.json"), itembox);
            }
        }
    }

    private String bridgeCombineCreate(byte[] body) throws Exception {
        if (body.length < 40 || body[0] != 'Z' || body[1] != 'C' || body[2] != 'M' || body[3] != 'B') return null;
        int bodySize = u32le(body, 4);
        int thumbSize = u32le(body, 8);
        if (bodySize <= 0 || thumbSize < 0 || 40L + bodySize + thumbSize > body.length) return null;

        int cpx = u32le(body, 16), cpy = u32le(body, 20), cpz = u32le(body, 24);
        int cax = u32le(body, 28), cay = u32le(body, 32), caz = u32le(body, 36);

        String id = uuid12();
        byte[] blob = new byte[bodySize];
        System.arraycopy(body, 40, blob, 0, bodySize);
        writeFileBytes(new File(autobuildsDir, id + ".bin"), blob);

        boolean hasThumb = false;
        String thumbExt = "";
        if (thumbSize > 0) {
            byte[] thumb = new byte[thumbSize];
            System.arraycopy(body, 40 + bodySize, thumb, 0, thumbSize);
            boolean isPng = thumbSize >= 4 && (thumb[0] & 0xFF) == 0x89 && thumb[1] == 'P' && thumb[2] == 'N' && thumb[3] == 'G';
            thumbExt = isPng ? "png" : "jpg";
            writeFileBytes(new File(autobuildsDir, id + "." + thumbExt), thumb);
            hasThumb = true;
        }
        synchronized (lock) {
            int num = autobuilds.length() + 1;
            JSONObject rec = new JSONObject();
            rec.put("id", id);
            rec.put("name", "Autobuild #" + num);
            rec.put("parts", "Binary blueprint (" + bodySize + " B)");
            rec.put("cost", 0);
            rec.put("notes", "");
            rec.put("body_size", bodySize);
            rec.put("has_blob", true);
            rec.put("has_thumb", hasThumb);
            rec.put("thumb_ext", thumbExt);
            JSONArray cpos = new JSONArray();
            cpos.put(cpx & 0xFFFFFFFFL); cpos.put(cpy & 0xFFFFFFFFL); cpos.put(cpz & 0xFFFFFFFFL);
            JSONArray cat = new JSONArray();
            cat.put(cax & 0xFFFFFFFFL); cat.put(cay & 0xFFFFFFFFL); cat.put(caz & 0xFFFFFFFFL);
            rec.put("camera_pos_u32", cpos);
            rec.put("camera_at_u32", cat);
            rec.put("will_receive", false);
            rec.put("source", "game");
            rec.put("created_at", nowIso());
            autobuilds = prepend(autobuilds, rec);
            sharingRev++;
            writeJsonArrayFile(new File(dataDir, "autobuilds.json"), autobuilds);
        }
        return id;
    }

    private byte[] httpGetBytes(String urlStr) throws IOException {
        HttpURLConnection conn = (HttpURLConnection) new URL(urlStr).openConnection();
        conn.setConnectTimeout(10000);
        conn.setReadTimeout(15000);
        conn.setInstanceFollowRedirects(true);
        conn.setRequestProperty("User-Agent", "LinkNotes/1.1");
        int code = conn.getResponseCode();
        if (code < 200 || code >= 300) {
            throw new IOException("HTTP " + code + " fetching " + urlStr);
        }
        try (InputStream is = conn.getInputStream()) {
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = is.read(buf)) > 0) {
                baos.write(buf, 0, n);
                if (baos.size() > MAX_DOWNLOAD) throw new IOException("That download is too large");
            }
            return baos.toByteArray();
        } finally {
            conn.disconnect();
        }
    }

    private JSONObject importHyruleWorks(String urlOrId) throws Exception {
        String pageUrl = urlOrId;
        if (urlOrId.matches("\\d+")) {
            pageUrl = "https://www.hyruleworks.com/builds/" + urlOrId;
        } else if (!urlOrId.startsWith("http://") && !urlOrId.startsWith("https://")) {
            pageUrl = "https://" + urlOrId;
        }

        String caiUrl = pageUrl.toLowerCase().contains(".cai") ? pageUrl : null;
        String buildName = "HyruleWorks Build";
        if (caiUrl == null) {
            String html = new String(httpGetBytes(pageUrl), StandardCharsets.UTF_8);
            Matcher tm = Pattern.compile("<title[^>]*>(.*?)(?:\\s*\\||</title>)", Pattern.CASE_INSENSITIVE | Pattern.DOTALL).matcher(html);
            if (tm.find()) {
                String t = tm.group(1).replaceAll("\\s+", " ").trim();
                if (!t.isEmpty()) buildName = t;
            }
            Matcher cm = Pattern.compile("https://[^\\s\"'<>\\\\]+\\.cai").matcher(html);
            if (!cm.find()) {
                throw new IOException("No .cai blueprint found on that HyruleWorks page");
            }
            caiUrl = cm.group(0);
        }

        byte[] raw = httpGetBytes(caiUrl);
        if (raw.length < 6688 || raw[0] != 'C' || raw[1] != 'm' || raw[2] != 'b' || raw[3] != 'A' || raw[4] != 'c' || raw[5] != 't') {
            throw new IOException("Downloaded file is not a valid CmbAct .cai (" + raw.length + " B)");
        }

        byte[] bodyBytes = new byte[6688];
        System.arraycopy(raw, 0, bodyBytes, 0, 6688);
        JSONArray camPos = new JSONArray();
        JSONArray camAt = new JSONArray();
        if (raw.length >= 6712) {
            for (int i = 0; i < 3; i++) {
                int o = 6688 + i * 4;
                camPos.put((raw[o] & 0xFFL) | ((raw[o+1] & 0xFFL) << 8) | ((raw[o+2] & 0xFFL) << 16) | ((raw[o+3] & 0xFFL) << 24));
            }
            for (int i = 0; i < 3; i++) {
                int o = 6700 + i * 4;
                camAt.put((raw[o] & 0xFFL) | ((raw[o+1] & 0xFFL) << 8) | ((raw[o+2] & 0xFFL) << 16) | ((raw[o+3] & 0xFFL) << 24));
            }
        } else {
            for (int i = 0; i < 3; i++) { camPos.put(0); camAt.put(0); }
        }

        int actorCount = raw[9] & 0xFF;
        String rid = uuid12();
        autobuildsDir.mkdirs();
        writeFileBytes(new File(autobuildsDir, rid + ".bin"), bodyBytes);

        JSONObject rec = new JSONObject();
        rec.put("id", rid);
        rec.put("name", buildName);
        rec.put("parts", "HyruleWorks (" + actorCount + " parts, 6688 B)");
        rec.put("cost", actorCount * 3);
        rec.put("notes", pageUrl);
        rec.put("body_size", 6688);
        rec.put("has_blob", true);
        rec.put("has_thumb", false);
        rec.put("thumb_ext", "");
        rec.put("camera_pos_u32", camPos);
        rec.put("camera_at_u32", camAt);
        rec.put("will_receive", true);
        rec.put("source", "hyruleworks");
        rec.put("created_at", nowIso());

        synchronized (lock) {
            autobuilds = prepend(autobuilds, rec);
            sharingRev++;
            writeJsonArrayFile(new File(dataDir, "autobuilds.json"), autobuilds);
        }
        return rec;
    }

    private byte[] bridgeCombineGetBlob(String id) throws Exception {
        File f = new File(autobuildsDir, id + ".bin");
        if (!f.isFile()) return null;
        int[] cpos = {0, 0, 0};
        int[] cat = {0, 0, 0};
        synchronized (lock) {
            for (int i = 0; i < autobuilds.length(); i++) {
                JSONObject ab = autobuilds.getJSONObject(i);
                if (id.equals(ab.optString("id"))) {
                    JSONArray p = ab.optJSONArray("camera_pos_u32");
                    JSONArray a = ab.optJSONArray("camera_at_u32");
                    if (p != null && p.length() >= 3) {
                        cpos[0] = (int) p.optLong(0); cpos[1] = (int) p.optLong(1); cpos[2] = (int) p.optLong(2);
                    }
                    if (a != null && a.length() >= 3) {
                        cat[0] = (int) a.optLong(0); cat[1] = (int) a.optLong(1); cat[2] = (int) a.optLong(2);
                    }
                    break;
                }
            }
        }
        byte[] bodyBytes = readFileBytes(f);
        byte[] out = new byte[32 + bodyBytes.length];
        out[0] = 'Z'; out[1] = 'C'; out[2] = 'M'; out[3] = 'B';
        putU32le(out, 4, bodyBytes.length);
        putU32le(out, 8, cpos[0]); putU32le(out, 12, cpos[1]); putU32le(out, 16, cpos[2]);
        putU32le(out, 20, cat[0]); putU32le(out, 24, cat[1]); putU32le(out, 28, cat[2]);
        System.arraycopy(bodyBytes, 0, out, 32, bodyBytes.length);
        return out;
    }

    private static void putU32le(byte[] b, int off, int v) {
        b[off] = (byte) (v & 0xFF);
        b[off + 1] = (byte) ((v >>> 8) & 0xFF);
        b[off + 2] = (byte) ((v >>> 16) & 0xFF);
        b[off + 3] = (byte) ((v >>> 24) & 0xFF);
    }

    private String bridgePhotoCreate(byte[] body) throws Exception {
        if (body.length < 20 || body[0] != 'Z' || body[1] != 'P' || body[2] != 'H' || body[3] != 'O') return null;
        int imgLen = u32le(body, 4);
        int width = u32le(body, 8);
        int height = u32le(body, 12);
        int capturedOffset = u32le(body, 16);
        if (imgLen <= 0 || 20L + imgLen > body.length) return null;
        byte[] img = new byte[imgLen];
        System.arraycopy(body, 20, img, 0, imgLen);
        boolean isPng = imgLen >= 4 && (img[0] & 0xFF) == 0x89 && img[1] == 'P' && img[2] == 'N' && img[3] == 'G';
        String ext = isPng ? "png" : "jpg";
        String id = uuid12();
        writeFileBytes(new File(photosDir, id + "." + ext), img);
        synchronized (lock) {
            int num = photos.length() + 1;
            JSONObject rec = new JSONObject();
            rec.put("id", id);
            rec.put("name", "Photo #" + num);
            rec.put("width", width);
            rec.put("height", height);
            rec.put("image_size", imgLen);
            rec.put("captured_offset", capturedOffset);
            rec.put("ext", ext);
            rec.put("source", "game");
            rec.put("created_at", nowIso());
            photos = prepend(photos, rec);
            sharingRev++;
            writeJsonArrayFile(new File(dataDir, "photos.json"), photos);
        }
        return id;
    }

    private JSONObject enrichItem(JSONObject it) throws Exception {
        JSONObject out = new JSONObject(it.toString());
        String iid = out.optString("item_id", "");
        if (!iid.isEmpty() && (out.optString("name", "").isEmpty() || iid.equals(out.optString("name", "")))) {
            out.put("name", displayName(iid));
        }
        String aid = out.optString("attached_id", "");
        if (!aid.isEmpty() && out.optString("attached_name", "").isEmpty()) {
            out.put("attached_name", displayName(aid));
        }
        return out;
    }

    /** Item-name tables of overlay mods, first listed first; only those detected in the save if asked. */
    private java.util.List<JSONObject> modNames(boolean detectedOnly) {
        java.util.List<JSONObject> out = new java.util.ArrayList<>();
        JSONArray mods = modsOverlay == null ? null : modsOverlay.optJSONArray("mods");
        JSONArray status;
        synchronized (lock) {
            status = summary == null ? null : summary.optJSONArray("mods");
        }
        if (mods == null || status == null) return out;
        for (int i = 0; i < mods.length(); i++) {
            JSONObject names = mods.optJSONObject(i).optJSONObject("names");
            JSONObject st = status.optJSONObject(i); // same order as the overlay
            if (names != null && (!detectedOnly || (st != null && st.optBoolean("detected", false)))) out.add(names);
        }
        return out;
    }

    private Map<String, String> currentActorNames() {
        Map<String, String> all = new HashMap<>(actorNames);
        java.util.List<JSONObject> tables = modNames(true);
        for (int i = tables.size() - 1; i >= 0; i--) { // first listed mod wins
            java.util.Iterator<String> it = tables.get(i).keys();
            while (it.hasNext()) {
                String k = it.next();
                all.put(k, tables.get(i).optString(k, k));
            }
        }
        return all;
    }

    private String displayName(String id) {
        for (JSONObject t : modNames(true)) if (t.has(id)) return t.optString(id, id);
        if (actorNames.containsKey(id)) return actorNames.get(id);
        for (JSONObject t : modNames(false)) if (t.has(id)) return t.optString(id, id);
        return id;
    }

    private static String inferCategory(String id) {
        if (id.startsWith("Weapon_Bow")) return "Bow";
        if (id.startsWith("Weapon_Shield")) return "Shield";
        if (id.startsWith("Weapon_")) return "Weapon";
        if (id.startsWith("Armor_")) return "Armor";
        return "Material";
    }

    private static int u32le(byte[] b, int off) {
        return (b[off] & 0xFF) | ((b[off + 1] & 0xFF) << 8) | ((b[off + 2] & 0xFF) << 16) | ((b[off + 3] & 0xFF) << 24);
    }

    private static int parseIntSafe(String s, int def) {
        try { return Integer.parseInt(s.trim()); } catch (Exception e) { return def; }
    }

    private static String sanitizeId(String id) {
        return id.replaceAll("[^a-zA-Z0-9_-]", "");
    }

    private static String uuid12() {
        return UUID.randomUUID().toString().replace("-", "").substring(0, 12);
    }

    private static String randomHex(int numBytes) {
        byte[] b = new byte[numBytes];
        new SecureRandom().nextBytes(b);
        StringBuilder sb = new StringBuilder(numBytes * 2);
        for (byte x : b) sb.append(String.format("%02x", x & 0xFF));
        return sb.toString();
    }

    private static boolean constantTimeEq(String a, String b) {
        if (a == null || b == null || a.length() != b.length()) return false;
        int diff = 0;
        for (int i = 0; i < a.length(); i++) diff |= a.charAt(i) ^ b.charAt(i);
        return diff == 0;
    }

    private static String nowIso() {
        return iso(new Date());
    }

    private static String iso(Date when) {
        SimpleDateFormat sdf = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.US);
        sdf.setTimeZone(TimeZone.getTimeZone("UTC"));
        return sdf.format(when);
    }

    private void startPairBeacon() {
        if (pool == null) return;
        pool.execute(() -> {
            try (DatagramSocket bs = new DatagramSocket()) {
                bs.setBroadcast(true);
                while (running && System.currentTimeMillis() < switchPairExpiresMs) {
                    String ip = getLanIp();
                    String payload = "ZNPAIR\nhost=" + ip
                            + "\nport=" + UDP_PORT
                            + "\nhttp_port=" + HTTP_PORT
                            + "\ntoken=" + bridgeToken + "\n";
                    byte[] data = payload.getBytes(StandardCharsets.UTF_8);
                    for (InetAddress bcast : getBroadcastAddresses()) {
                        try {
                            bs.send(new DatagramPacket(data, data.length, bcast, PAIR_BEACON_PORT));
                        } catch (Exception ignored) {}
                    }
                    try {
                        bs.send(new DatagramPacket(data, data.length, InetAddress.getByName("255.255.255.255"), PAIR_BEACON_PORT));
                    } catch (Exception ignored) {}
                    Thread.sleep(1000);
                }
            } catch (Exception e) {
                Log.d(TAG, "Pair beacon stopped: " + e.getMessage());
            }
        });
    }

    private static List<InetAddress> getBroadcastAddresses() {
        List<InetAddress> out = new ArrayList<>();
        try {
            Enumeration<NetworkInterface> ifaces = NetworkInterface.getNetworkInterfaces();
            while (ifaces != null && ifaces.hasMoreElements()) {
                NetworkInterface ni = ifaces.nextElement();
                if (!ni.isUp() || ni.isLoopback()) continue;
                for (InterfaceAddress ia : ni.getInterfaceAddresses()) {
                    InetAddress b = ia.getBroadcast();
                    if (b instanceof Inet4Address) out.add(b);
                }
            }
        } catch (Exception ignored) {}
        return out;
    }

    public static String getLanIp() {
        try {
            Enumeration<NetworkInterface> ifaces = NetworkInterface.getNetworkInterfaces();
            while (ifaces != null && ifaces.hasMoreElements()) {
                NetworkInterface ni = ifaces.nextElement();
                if (!ni.isUp() || ni.isLoopback()) continue;
                Enumeration<InetAddress> addrs = ni.getInetAddresses();
                while (addrs.hasMoreElements()) {
                    InetAddress addr = addrs.nextElement();
                    if (addr instanceof Inet4Address && !addr.isLoopbackAddress()) {
                        return addr.getHostAddress();
                    }
                }
            }
        } catch (Exception ignored) {}
        return "127.0.0.1";
    }

    private static JSONArray prepend(JSONArray arr, JSONObject item) throws Exception {
        JSONArray next = new JSONArray();
        next.put(item);
        for (int i = 0; i < arr.length(); i++) next.put(arr.get(i));
        return next;
    }

    private static JSONArray removeById(JSONArray arr, String id) throws Exception {
        JSONArray next = new JSONArray();
        for (int i = 0; i < arr.length(); i++) {
            JSONObject o = arr.getJSONObject(i);
            if (!id.equals(o.optString("id"))) next.put(o);
        }
        return next;
    }

    private byte[] readAsset(String path) throws IOException {
        try (InputStream is = assets.open(path)) {
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int r;
            while ((r = is.read(buf)) > 0) baos.write(buf, 0, r);
            return baos.toByteArray();
        }
    }

    private static byte[] readFileBytes(File f) throws IOException {
        try (FileInputStream fis = new FileInputStream(f)) {
            ByteArrayOutputStream baos = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int r;
            while ((r = fis.read(buf)) > 0) baos.write(buf, 0, r);
            return baos.toByteArray();
        }
    }

    private static void writeFileBytes(File f, byte[] data) throws IOException {
        File p = f.getParentFile();
        if (p != null) p.mkdirs();
        // Written next to it and swapped in, so that a full disk or a stopped app cannot leave half a file.
        File tmp = File.createTempFile(f.getName(), ".tmp", p);
        try {
            try (FileOutputStream fos = new FileOutputStream(tmp)) {
                fos.write(data);
                fos.getFD().sync();
            }
            if (!tmp.renameTo(f)) throw new IOException("Could not replace " + f.getName());
        } finally {
            tmp.delete();
        }
    }

    private static JSONArray readJsonArrayFile(File f) {
        if (!f.isFile()) return new JSONArray();
        try {
            return new JSONArray(new String(readFileBytes(f), StandardCharsets.UTF_8));
        } catch (Exception e) {
            // Keep the unreadable file: the next change would otherwise overwrite it with an empty list.
            Log.e(TAG, "Unreadable " + f.getName(), e);
            f.renameTo(new File(f.getPath() + ".bad"));
            return new JSONArray();
        }
    }

    private static void writeJsonArrayFile(File f, JSONArray arr) {
        try {
            writeFileBytes(f, arr.toString().getBytes(StandardCharsets.UTF_8));
        } catch (Exception e) {
            Log.e(TAG, "Could not store " + f.getName(), e);
        }
    }

    private static String readLine(InputStream in) throws IOException {
        ByteArrayOutputStream baos = new ByteArrayOutputStream();
        int b;
        while ((b = in.read()) != -1) {
            if (b == '\n') break;
            if (b != '\r') baos.write(b);
            if (baos.size() > 16384) throw new IOException("Header too long");
        }
        if (b == -1 && baos.size() == 0) return null;
        return new String(baos.toByteArray(), StandardCharsets.UTF_8);
    }

    /** Null if the sender stops before everything has arrived. */
    private static byte[] readExact(InputStream in, int len) throws IOException {
        byte[] buf = new byte[len];
        int off = 0;
        while (off < len) {
            int r = in.read(buf, off, len - off);
            if (r < 0) return null;
            off += r;
        }
        return buf;
    }

    private static void sendJson(OutputStream out, int code, String json) throws IOException {
        sendResponse(out, code, "application/json; charset=utf-8", json.getBytes(StandardCharsets.UTF_8), null);
    }

    private static void sendText(OutputStream out, int code, String text) throws IOException {
        sendResponse(out, code, "text/plain; charset=utf-8", text.getBytes(StandardCharsets.UTF_8), null);
    }

    private static void sendResponse(OutputStream out, int code, String ctype, byte[] body, Map<String, String> extra) throws IOException {
        StringBuilder sb = new StringBuilder();
        sb.append("HTTP/1.1 ").append(code).append(code == 200 ? " OK" : " Status").append("\r\n");
        sb.append("Content-Type: ").append(ctype).append("\r\n");
        sb.append("Content-Length: ").append(body.length).append("\r\n");
        sb.append("Cache-Control: no-store\r\n");
        sb.append("Connection: close\r\n");
        if (extra != null) {
            for (Map.Entry<String, String> e : extra.entrySet()) {
                sb.append(e.getKey()).append(": ").append(e.getValue()).append("\r\n");
            }
        }
        sb.append("\r\n");
        out.write(sb.toString().getBytes(StandardCharsets.UTF_8));
        if (body.length > 0) out.write(body);
        out.flush();
    }

    private static String guessMime(String path) {
        if (path.endsWith(".html")) return "text/html; charset=utf-8";
        if (path.endsWith(".css")) return "text/css; charset=utf-8";
        if (path.endsWith(".js")) return "application/javascript; charset=utf-8";
        if (path.endsWith(".json")) return "application/json; charset=utf-8";
        if (path.endsWith(".svg")) return "image/svg+xml";
        if (path.endsWith(".png")) return "image/png";
        if (path.endsWith(".jpg") || path.endsWith(".jpeg")) return "image/jpeg";
        if (path.endsWith(".webp")) return "image/webp";
        return "application/octet-stream";
    }
}

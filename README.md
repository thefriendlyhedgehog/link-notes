# Link Notes

A **100% local, offline-capable companion app & Switch 2 bridge** for *The Legend of Zelda: Tears of the Kingdom — Nintendo Switch 2 Edition*.

Link Notes unlocks TOTK's in-game **ZELDA NOTES** menu over your local Wi-Fi without requiring a Nintendo Account sign-in or cloud servers, and pairs directly with a standalone Android app (no PC required) or an optional local Python server.

## Screenshots

| Home Launcher | Live Map & GPS | Play Data & Medals | Zero-Config Pairing |
| :---: | :---: | :---: | :---: |
| <img src="docs/screenshots/home.png" alt="Link Notes Home Launcher" width="210" /> | <img src="docs/screenshots/map.png" alt="Live Map and GPS Navigation" width="210" /> | <img src="docs/screenshots/playdata.png" alt="Play Data and Link Notes Medals" width="210" /> | <img src="docs/screenshots/pairing.png" alt="Zero-Config Switch 2 Pairing" width="210" /> |

---

## Features (v1.0.0)

- **Zero-Config LAN Pairing:** Tap *Pair Switch 2* in the app and launch TOTK on the same Wi-Fi. The bridge discovers your phone via UDP `:8767`, exchanges a 256-bit token, writes `SD:/kaihen/config/link-notes.ini`, and auto-recovers if your phone's IP changes later.
- **Live Navigation & Voice GPS:** Real-time Link position (`X, Y, Z`, heading, Sky / Surface / Depths layer) streamed over LAN UDP (`:8766`) onto an interactive map with native Android TTS turn-by-turn guidance (full cardinal directions & elevation).
- **Auto Save Sync & 100% Tracker:** Automatically syncs `progress.sav` whenever TOTK saves to update completion %, shrines, lightroots, koroks, bubbul gems, caves, wells, Addison signs, monsters, and clickable Medals with auto-layering.
- **Item Box (Deposit & Withdraw):** Send weapons, shields, bows, and materials to/from TOTK with 1,496 English item names, plus an optional **Cheater Mode** toggle to withdraw without consuming stock.
- **Autobuild Sharing:** Save, preview thumbnails, and send Autobuild schematics back to TOTK.
- **Photo Studio:** Photos shared from TOTK's in-game album appear automatically and can be opened/saved straight to your Android Gallery.

---

## Quick Start for Testers

> **⚠ 90DNS Warning:** Always verify **90DNS** is active on your Switch 2 Wi-Fi before connecting — without it, the system update supernag will block your Kaihen entry method. See the [NH Switch Guide — Blocking Nintendo](https://nh-server.github.io/switch-guide/extras/blocking_nintendo/).

### 1. Install the Switch 2 Bridge (`subsdk2`)
1. Download `subsdk2` from the [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) page (use `subsdk2-release` for normal play, or `subsdk2` if you want debug logs at `SD:/kaihen/link-notes-bridge.log`).
2. Copy it to your Switch 2 SD card:
   ```
   SD:/kaihen/contents/0400f2c0115b6000/exefs/subsdk2
   ```
   *(If you downloaded `subsdk2-release`, rename it to `subsdk2` on the SD card.)*

### 2. Install the Android Companion App (Standalone — No PC Needed)
1. Download `link-notes-android.apk` from the [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) page and install it on your Android device (Android 8.0+ / API 26+).
2. Open **Link Notes**, confirm 90DNS is active on your Switch 2, and tap **Pair Switch 2 (Zero-Config)**.
3. Launch TOTK on Switch 2 on the same Wi-Fi network. It will pair automatically and save `SD:/kaihen/config/link-notes.ini`.

### Alternative: Run the Local Python Server (PC / Mac / Linux)
If you prefer to host the companion in a desktop or mobile browser instead of using the Android APK:
```bash
cd server
python3 server.py
```
Then open `http://localhost:8765` (or `http://<your-lan-ip>:8765` on your phone).

---

## Repository Layout

| Directory | Description |
| --- | --- |
| `bridge/` | Switch 2 `subsdk2` C/AArch64 bridge (`libPorterDll` hooks, UDP telemetry, HTTP sync, auto-pairing) |
| `server/` | Local Python HTTP/UDP server, save parser, TOTK datasets, and shared web UI (`server/public/`) |
| `android/` | Standalone Android APK (Java + WebView + embedded `LocalServer` + foreground `BridgeService` + TTS) |

---

## How the Switch 2 Bridge Works

The Switch 2 component (`bridge/bridge.c` → `subsdk2`) is a ~28 KB freestanding AArch64 NSO loaded by Kaihen directly into TOTK's process (`0400f2c0115b6000`).

1. **Boot & Offline Unlock (`bridge_init`):**
   - Loads `SD:/kaihen/config/link-notes.ini` (with fallback to legacy `zelda-notes.ini`) and patches `main`'s Global Offset Table (GOT):
     - `nn::account::EnsureNetworkServiceAccountAvailable` → succeeds locally so TOTK unlocks its in-game **ZELDA NOTES** menu without Nintendo Account sign-in.
     - `nn::fs::MountSaveData` → captures the `"save"` mount so the bridge can read `progress.sav` on save events.
     - `nn::ro::LoadModule` → intercepts `libPorterDll` loading and installs the `porter::global::*` hooks.
2. **Redirecting `libPorterDll` Over LAN:**
   - **Environment / Auth:** `Initialize`, `Connect`, `IsAuthorized`, `GetCredentials` succeed offline.
   - **Live Telemetry (UDP `:8766`):** `SendConcierge` streams Link's live `(X, Y, Z)` coordinates, facing vector, and layer (Sky / Surface / Depths).
   - **Save & Flag Sync (HTTP `:8765`):** `SendSaveFlags` and `sync_newest_save_http()` push `progress.sav` and live flag bitfields whenever TOTK saves.
   - **Item Box (HTTP `:8765`):** `InsertItem` / `WithdrawItem` sync items with the local companion.
   - **Autobuild (HTTP `:8765`):** `CreateCombine` / `GetCombine` upload and retrieve schematics + thumbnails.
   - **Photo Studio (HTTP `:8765`):** `CreatePhoto` uploads album photos straight to the companion app.
   - **Voice Memories:** `UpdateVoiceMemory`, `GetVoiceMemoryInfo`, and `ForEachVoiceMemory` are hooked and stubbed for the upcoming Voice Memories update.
3. **Zero-Config LAN Pairing (UDP `:8767`):**
   - If `link-notes.ini` is missing or the saved host IP stops responding, the bridge discovers the companion app via the `ZNPAIR` UDP beacon on `:8767`, exchanges/verifies the 256-bit token, and persists `host`, `port`, `http_port`, and `token` to `SD:/kaihen/config/link-notes.ini`.
4. **Build Variants:**
   - `subsdk2-release` (`-DS2_DEBUG_LOG=0`): silent release build for normal play.
   - `subsdk2` (`-DS2_DEBUG_LOG=1`): writes diagnostic logs to `SD:/kaihen/link-notes-bridge.log`.

---

## Building from Source

### Switch 2 Bridge (`bridge/`)
Requires `aarch64-elf-gcc` and `python3` with `lz4` (`pip install lz4`):
```bash
cd bridge
make
```
Outputs `bridge/dist/subsdk2` (debug logging enabled) and `bridge/dist/subsdk2-release` (silent release build).

### Android APK (`android/`)
Requires Android SDK (`build-tools;34.0.0`, `platforms;android-34`) and JDK 17+:
```bash
cd android
./build.sh
```
Outputs `android/link-notes-android.apk` (bundles the latest `server/public/` UI and `server/data/` datasets automatically).

---

## Roadmap

- Voice Memories playback (`ForEachVoiceMemory` + audio pack / YouTube player)
- Optional local AI TTS addon
- Breath of the Wild Switch 2 Edition support

# Link Notes

A **100% local, offline-capable companion app & Switch 2 bridge** for *The Legend of Zelda: Tears of the Kingdom — Nintendo Switch 2 Edition*.

Link Notes unlocks TOTK's in-game **ZELDA NOTES** menu over your local Wi-Fi without requiring a Nintendo Account sign-in or cloud servers, and pairs directly with a standalone Android app (no PC required) or an optional local Python server.

## Screenshots

### Phone / Cover Screen
| Home Launcher | Live Map & GPS | Play Data & Medals | Zero-Config Pairing |
| :---: | :---: | :---: | :---: |
| <img src="docs/screenshots/home.png" alt="Link Notes Home Launcher" width="210" /> | <img src="docs/screenshots/map.png" alt="Live Map and GPS Navigation" width="210" /> | <img src="docs/screenshots/playdata.png" alt="Play Data and Link Notes Medals" width="210" /> | <img src="docs/screenshots/pairing.png" alt="Zero-Config Switch 2 Pairing" width="210" /> |

### Tablet / Unfolded View
| Live Map & Mod Chests | Filters & Detected Mods |
| :---: | :---: |
| <img src="docs/screenshots/unfolded-map.png" alt="Live map with a mod outfit chest selected" width="420" /> | <img src="docs/screenshots/unfolded-mods.png" alt="Map filters with detected mods" width="420" /> |

| Play Data & Medals | Home Launcher |
| :---: | :---: |
| <img src="docs/screenshots/unfolded-playdata.png" alt="Play data and medals" width="420" /> | <img src="docs/screenshots/unfolded-home.png" alt="Link Notes home launcher, connected to a Switch 2" width="420" /> |

---

## Features (v1.2.0)

- **Zero-Config LAN Pairing:** Tap *Pair Switch 2* in the app and launch TOTK on the same Wi-Fi. The bridge discovers your phone via UDP `:8767`, exchanges a 256-bit token, writes `SD:/kaihen/config/link-notes.ini`, and auto-recovers if your phone's IP changes later.
- **Live Navigation & Voice GPS:** Real-time Link position (`X, Y, Z`, heading, Sky / Surface / Depths layer) streamed over LAN UDP (`:8766`) onto an interactive map with native Android TTS turn-by-turn guidance (full cardinal directions & elevation).
- **Auto Save Sync & 100% Tracker:** Automatically syncs `progress.sav` whenever TOTK saves to update completion %, shrines, lightroots, koroks, bubbul gems, caves, wells, Addison signs, monsters, and clickable Medals with auto-layering.
- **Mod Chests (Optional Overlay):** Shows 282 outfit and treasure chests added or refilled by *Tears of Ecstasy*, *Depths of the Kingdom*, *The Second Quest*, *Weapons of Legend Redux*, and *Legacy Dungeon Items* as regular map items. Each mod turns on by itself when your save contains it; switch it to On or Off under *Filters → Mods*. Base-game completion is never affected.
- **Item Box (Deposit & Withdraw):** Send weapons, shields, bows, and materials to/from TOTK with 1,496 English item names, plus an optional **Cheater Mode** toggle to withdraw without consuming stock.
- **Autobuild Sharing:** Save, preview thumbnails, and send Autobuild schematics back to TOTK.
- **Photo Studio:** Photos shared from TOTK's in-game album appear automatically and can be opened/saved straight to your Android Gallery.

---

## Quick Start for Testers

> **⚠ 90DNS Warning:** Always verify **90DNS** is active on your Switch 2 Wi-Fi before connecting — without it, the system update supernag will block your Kaihen entry method. See the [NH Switch Guide — Blocking Nintendo](https://nh-server.github.io/switch-guide/extras/blocking_nintendo/).

### 1. Install the Switch 2 Bridge (`subsdk2`)
1. Download `subsdk2-release` (or `subsdk2` for debug logs) from the [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) page.
2. Copy it to your Switch 2 SD card as `subsdk2`:
   ```
   SD:/kaihen/contents/0400f2c0115b6000/exefs/subsdk2
   ```

### 2. Install the Android Companion App (Standalone — No PC Needed)
1. Download `link-notes-android.apk` from [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) and install it on Android 8.0+ (API 26+).
2. Open **Link Notes**, confirm 90DNS is active on your Switch 2, and tap **Pair Switch 2 (Zero-Config)**.
3. Launch TOTK on Switch 2 on the same Wi-Fi network — it pairs automatically.

*(Prefer a desktop browser instead? See [Building & Running the Local Server](docs/building.md#local-python-server-server).)*

---

## Documentation

- [Switch 2 Bridge Architecture (`subsdk2`)](docs/switch2-bridge.md) — How `libPorterDll` hooks, offline unlock, LAN telemetry, save sync, and zero-config pairing work.
- [Building from Source](docs/building.md) — Build instructions for `bridge/`, `android/`, and `server/`.

| Directory | Description |
| --- | --- |
| `bridge/` | Switch 2 `subsdk2` C/AArch64 bridge (`libPorterDll` hooks, UDP telemetry, HTTP sync, auto-pairing) |
| `server/` | Local Python HTTP/UDP server, save parser, TOTK datasets, and shared web UI (`server/public/`) |
| `android/` | Standalone Android APK (Java + WebView + embedded `LocalServer` + foreground `BridgeService` + TTS) |

---

## Roadmap

- Voice Memories playback (`ForEachVoiceMemory` + audio pack / YouTube player)
- Optional local AI TTS addon *(currently uses native phone TTS)*
- *Breath of the Wild* (Switch 2 Edition) & *Ocarina of Time* support

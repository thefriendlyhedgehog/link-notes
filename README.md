# Link Notes

A **100% local, offline-capable companion app & Switch 2 bridge** for *The Legend of Zelda: Tears of the Kingdom — Nintendo Switch 2 Edition*.

Link Notes unlocks TOTK's in-game **ZELDA NOTES** menu over your local Wi-Fi without requiring a Nintendo Account sign-in or cloud servers, and pairs directly with a standalone Android app (no PC required) or an optional local Python server.

## Screenshots

### Phone / Cover Screen
| Home & Next Stop | Quests | Quest Page |
| :---: | :---: | :---: |
| <img src="docs/screenshots/home.png" alt="Home screen with the card of what is being followed" width="210" /> | <img src="docs/screenshots/quests.png" alt="Quests page with What's Closest and its switches" width="210" /> | <img src="docs/screenshots/quest-page.png" alt="A quest with the step it is on and who is left to visit" width="210" /> |

| Live Map & GPS | Play Data & Medals | Zero-Config Pairing |
| :---: | :---: | :---: |
| <img src="docs/screenshots/map.png" alt="Live Map and GPS Navigation" width="210" /> | <img src="docs/screenshots/playdata.png" alt="Play Data and Link Notes Medals" width="210" /> | <img src="docs/screenshots/pairing.png" alt="Zero-Config Switch 2 Pairing" width="210" /> |

### Tablet / Unfolded View
| Home & Next Stop | Quests |
| :---: | :---: |
| <img src="docs/screenshots/unfolded-home.png" alt="Link Notes home launcher with the card of what is being followed" width="420" /> | <img src="docs/screenshots/unfolded-quests.png" alt="Quests page with What's Closest and its switches" width="420" /> |

| Quest Page | Live Map & Mod Chests |
| :---: | :---: |
| <img src="docs/screenshots/unfolded-quest-page.png" alt="A quest with the step it is on and who is left to visit" width="420" /> | <img src="docs/screenshots/unfolded-map.png" alt="Map with a mod treasure chest selected" width="420" /> |

| Filters & Detected Mods | Play Data & Medals |
| :---: | :---: |
| <img src="docs/screenshots/unfolded-mods.png" alt="Map filters with detected mods" width="420" /> | <img src="docs/screenshots/unfolded-playdata.png" alt="Play data and medals" width="420" /> |

---

## Features (v1.4.0)

- **Zero-Config LAN Pairing:** Tap *Pair Switch 2* in the app and launch TOTK on the same Wi-Fi. The bridge discovers your phone via UDP `:8767`, exchanges a 256-bit token, writes `SD:/kaihen/config/link-notes.ini`, and auto-recovers if your phone's IP changes later.
- **Live Navigation & Voice GPS:** Real-time Link position (`X, Y, Z`, heading, Sky / Surface / Depths layer) streamed over LAN UDP (`:8766`) onto an interactive map with native Android TTS turn-by-turn guidance (full cardinal directions & elevation).
- **Auto Save Sync & 100% Tracker:** Automatically syncs `progress.sav` whenever TOTK saves to update completion %, shrines, lightroots, koroks, bubbul gems, caves, wells, Addison signs, monsters, and clickable Medals with auto-layering.
- **Quests:** Lists the quests you have started and finished, read from your save. For a quest under way it shows where the current step leads, puts it on the map and navigates there; after your next save it moves on by itself. Quests added by *Depths of the Kingdom*, *Legacy Dungeon Items* and *The Depths of History* show up when your save has them, and quests renamed by *Tears of Ecstasy* or *The Second Quest* have the name you see in the game. Some steps have no fixed place.
- **Quest Page:** Tap a quest to see the step you are on, what to do, where it is and what you have done; later steps stay hidden until you ask. When a quest has several things to do in any order, it lists what is left and where: people, monsters or places. Includes step-by-step written help for every quest.
- **Quests You Can Start:** Choose *Can Start Now* on the Quests page to see every quest the game would let you begin, closest first, with who gives it and where they usually are.
- **Follow One Goal:** Follow a quest or *What's Closest*, with a switch for each kind: quests, koroks, outfits, weapons, Old Maps, Sage's Wills, other chests and Addison's signs. *Skip* goes on to the next one. What you follow, switch off or skip is the same in the overlay on the Switch: the newest change counts on both. A card on Home and above the Checklist always shows the next stop, and the navigation moves on to the next one by itself until you stop it.
- **Mod Chests (Optional Overlay):** Shows 282 outfit and treasure chests added or refilled by *Tears of Ecstasy*, *Depths of the Kingdom*, *The Second Quest*, *Weapons of Legend Redux*, and *Legacy Dungeon Items* as regular map items. Each mod turns on by itself when your save contains it; switch it to On or Off under *Filters → Mods*. Mod chests are never added to base-game completion. *The Second Quest* also moves the 31 Old Maps and 14 of the Sage's Wills to other chests; when your save contains it, the app shows and counts them at their new places.
- **Spoiler-Free Map:** Covers the parts you haven't revealed, as in the game: clouds over the Surface and Sky until you activate that region's Skyview Tower, and darkness in the Depths until you light the nearby Lightroot. Item names stay hidden too.
- **Map Notes with Voice:** Pin your own notes anywhere, with an optional voice recording (up to 2 minutes) and a small map picture of the spot. Recordings stay on your device.
- **Item Box (Deposit & Withdraw):** Send weapons, shields, bows, and materials to/from TOTK with 1,496 English item names, plus an optional **Cheater Mode** toggle to withdraw without consuming stock.
- **Autobuild Sharing:** Save, preview thumbnails, and send Autobuild schematics back to TOTK.
- **Photo Studio:** Photos shared from TOTK's in-game album appear automatically and can be opened/saved straight to your Android Gallery.

---

## Quick Start for Testers

### Before you start
Link Notes doesn't set up homebrew for you. You need to do these steps yourself first, using the official guides:

1. **Read the [Switch 2 Guide](https://switch2.cfw.guide/) before you touch the console**, including its [Get Started](https://switch2.cfw.guide/get-started/) page. It covers supported firmware (23.0.1), the entry-point games and the real risk of bricking your console.
2. **Block Nintendo's servers.** If your console reaches them, Nintendo can block the entry-point games and you lose homebrew. The guide's safest option is an [isolated 90DNS network on a Pico W](https://switch2.cfw.guide/using-90dns-on-pico-w/). [90DNS](https://gitlab.com/a/90dns) on your normal Wi-Fi also works, but some internet providers bypass it. Your phone and console must be on the same network for Link Notes to connect.
3. **Install and start Kaihen** by following the [guide](https://switch2.cfw.guide/). Only download it from the [official Kaihen releases](https://github.com/ouncebrew/kaihen/releases/latest), as fake copies are going around. Kaihen has to be started again after every console restart. See [Using Kaihen](https://switch2.cfw.guide/using-kaihen/).
4. **Have *Tears of the Kingdom – Nintendo Switch 2 Edition*** installed and starting normally.

### 1. Install the Switch 2 Bridge (`subsdk2`)
1. Download `subsdk2` from the [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) page.
2. Copy it to your Switch 2 SD card (no renaming needed):
   ```
   SD:/kaihen/contents/0400f2c0115b6000/exefs/subsdk2
   ```

### 2. Install the Android Companion App (Standalone — No PC Needed)
1. Download `link-notes-android.apk` from [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) and install it on Android 8.0+ (API 26+).
2. Open **Link Notes**, check that Nintendo's servers are still blocked on your Switch 2, and tap **Pair Switch 2 (Zero-Config)**.
3. Launch TOTK on Switch 2 on the same Wi-Fi network — it pairs automatically.

*(Prefer a desktop browser instead? See [Building & Running the Local Server](docs/building.md#local-python-server-server).)*

### 3. Link Notes Overlay (Optional)
An on-screen GPS to quests, koroks, Addison's signs and chests, on the Switch 2 itself. The app works without it. Ultrahand lists it as **Link Notes - Ovl**; up to 0.4.7 it was called Nearest Chests.

**You need the Switch 2 version of Ultrahand.** The downloads on Ultrahand's Releases page are for the original Switch and don't work on Switch 2. For now the Switch 2 version is only available as source, so you have to build it yourself:

| Needed | Tested with | Where |
| --- | --- | --- |
| Ultrahand Overlay (the menu) | 2.7.0 development version, commit `a9a035c` | [`nx2-develop` branch](https://github.com/ppkantorski/Ultrahand-Overlay/tree/nx2-develop) |
| nx-ovlloader (starts overlays) | 2.0.4, Switch 2 build | [`nx2-develop` branch](https://github.com/ppkantorski/nx-ovlloader/tree/nx2-develop#switch-2-kaihen), with install steps |

Both are built with `make ounce` and need [ounce-devkit](https://github.com/ouncebrew/ounce-devkit). Newer versions may work but haven't been tested.

Then copy `nearest-chests.ovl` from the [Releases](https://github.com/thefriendlyhedgehog/link-notes/releases) page to `SD:/switch/.overlays/` and run Ultrahand Reload. Always update the overlay and the bridge together. More in the [overlay's README](overlay/README.md).

### 4. Mods (Optional)
Link Notes works without any mods. If you use one of these, its chests appear on the map by themselves. Get each mod from its own page and follow its instructions:

| Mod | Where to get it |
| --- | --- |
| Depths of the Kingdom | [GameBanana](https://gamebanana.com/mods/578624) |
| The Second Quest | [GameBanana](https://gamebanana.com/mods/479009) |
| Weapons of Legend Redux | [GameBanana](https://gamebanana.com/mods/632271) |
| Legacy Dungeon Items | [GameBanana](https://gamebanana.com/mods/693923) |
| Zelda Gone Wild: Tears of Ecstasy (adult content, 18+) | [Official site](https://tears-of-ecstasy.github.io/) |

To run several mods together, merge them with [TKMM](https://tkmm.org).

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

- **Voice Memories:** Tracks all 240 *Tears of the Kingdom – Nintendo Switch 2 Edition* Voice Memory locations (35 Rauru in the Sky, 150 Zelda on the Surface, 55 Master Kohga in the Depths), triggers them automatically when Link walks up to a spot, puts them on the map and in *What's Closest*, and syncs heard progress with the Switch 2 overlay. Bring your own recordings via a local `.zip`/audio import or a custom Pack URL (with optional *Download for Offline*); see [`docs/voice-packs.md`](docs/voice-packs.md). No copyrighted audio is included or hosted.
- Optional local AI TTS addon *(currently uses native phone TTS)*
- *Breath of the Wild* (Switch 2 Edition) & *Ocarina of Time* support

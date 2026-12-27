# Switch 2 Bridge Architecture (`subsdk2`)

The Switch 2 component ([`bridge/bridge.c`](../bridge/bridge.c) → `subsdk2`) is a ~28 KB freestanding AArch64 NSO loaded by Kaihen directly into *Tears of the Kingdom — Nintendo Switch 2 Edition* (`0400f2c0115b6000`).

## 1. Boot & Offline Unlock (`bridge_init`)
On launch, `bridge_init()` locates `main` and `sdk` in memory, reads `SD:/kaihen/config/link-notes.ini` (falling back to legacy `zelda-notes.ini` if present), and patches `main`'s Global Offset Table (GOT):

- **`nn::account::EnsureNetworkServiceAccountAvailable`** — returns success immediately so TOTK unlocks its in-game **ZELDA NOTES** menu offline without Nintendo Account sign-in.
- **`nn::fs::MountSaveData`** — captures the `"save"` mount.
- **`nn::fs::Commit`** — the game has finished writing a save. On that same thread the bridge copies `progress.sav` to the SD card (`/kaihen/config/link-notes-save0.bin` or `save1.bin`); a thread of its own sends the copy and tries again until the phone has confirmed it. Without a paired phone nothing is copied. It checks Save Slot 1 (mount root) and Save Slot 2 (`01/`) and syncs the file whose playtime changed last.
- **`nn::ro::LoadModule`** — intercepts the moment TOTK dynamically loads `libPorterDll` (Nintendo's Zelda Notes NRO module) and installs the `porter::global::*` hooks.

## 2. Redirecting `libPorterDll` Over LAN
Once `libPorterDll` loads, all cloud calls are redirected to the local Link Notes companion app (Android or Python server):

| Feature | Hooked Symbols | Transport |
| --- | --- | --- |
| Auth & Session | `Initialize`, `Connect`, `IsAuthorized`, `GetCredentials` | Local (offline) |
| Live Telemetry | `SendConcierge` (Link `X, Y, Z`, heading, Sky / Surface / Depths) | UDP `:8766` |
| Save Sync | `nn::fs::Commit`, `spool_store()`, `spool_step()` (`progress.sav`) | HTTP `:8765` |
| Item Box | `InsertItem`, `WithdrawItem` | HTTP `:8765` |
| Autobuild Sharing | `CreateCombine`, `GetCombine` (schematics + thumbnails) | HTTP `:8765` |
| Photo Studio | `CreatePhoto` (in-game album exports) | HTTP `:8765` |
| Voice Memories | `UpdateVoiceMemory`, `GetVoiceMemoryInfo`, `ForEachVoiceMemory` | Stubbed (upcoming) |

## 3. Zero-Config LAN Pairing (UDP `:8767`)
If `link-notes.ini` is missing or the saved companion IP stops responding:
1. The bridge broadcasts/listens on UDP `:8767` for the companion app's `ZNPAIR` beacon.
2. It exchanges or verifies the 256-bit shared token.
3. It persists `host`, `port`, `http_port`, and `token` directly to `SD:/kaihen/config/link-notes.ini` via Kaihen's SD filesystem service.

## 4. Data for the Overlay
The bridge also feeds the on-console overlay in [`overlay/`](../overlay/README.md), with or without a paired phone:

- each position update goes to `127.0.0.1:8768` as well (`send_pos_overlay`);
- after each game save, `write_overlay_state` writes the opened chests, quest steps, found koroks and mod flags to `SD:/kaihen/config/link-notes-state.bin`;
- about once a second it reads the same things from the running game (`live_flags.h`, only on the game build it knows);
- it passes on what the player follows, switches off or skips between the overlay and the paired phone (`LnChoicePacket`).

The lists of chests, quests and koroks come from `server/data/` at build time. The overlay is built from the same files, so rebuild and replace both when they change.

## 5. Build Variants
- **`subsdk2`** (`-DS2_DEBUG_LOG=0`) — silent build for normal play.
- **`subsdk2-debug`** (`-DS2_DEBUG_LOG=1`) — for troubleshooting only: rename it to `subsdk2` on the SD card and it writes diagnostic logs to `SD:/kaihen/link-notes-bridge.log`.

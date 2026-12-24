# Building Link Notes from Source

## Switch 2 Bridge (`bridge/`)
Requires `aarch64-elf-gcc` and `python3` with `lz4` (`pip install lz4`):

```bash
cd bridge
make
```

Outputs:
- `bridge/dist/subsdk2` — the normal, silent build
- `bridge/dist/subsdk2-debug` — writes logs to `SD:/kaihen/link-notes-bridge.log`; rename it to `subsdk2` on the SD card

## Standalone Android App (`android/`)
Requires Android SDK (`build-tools;34.0.0`, `platforms;android-34`) and JDK 17+:

```bash
cd android
./build.sh
```

Outputs `android/link-notes-android.apk` (automatically bundles the latest `server/public/` web UI and `server/data/` TOTK datasets).

## Local Python Server (`server/`)
No build step required (Python 3.10+ standard library):

```bash
cd server
python3 server.py
```

Open `http://localhost:8765` locally or `http://<your-lan-ip>:8765` from any device on your Wi-Fi.

---

## Mod overlay (`server/data/mods.json`)

Optional data for mod chests and mod item names, kept apart from `items.json`. Both the Python server and the Android app load it and work without it.

- `mods[]`: `id`, `name`, `color`, `flags` (GameData hashes only that mod registers; any of them in `progress.sav` means the mod is installed), and `names` (actor id → item name, used when the mod is detected).
- `items[]`: same shape as `items.json`, plus `mod`, `set` (outfit), `added` (the chest does not exist in the base game), and `note` (story requirement). `guid` is the map actor's unsigned 64-bit hash as a string; it appears in the save once the chest is opened.

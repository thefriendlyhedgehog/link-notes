# Building Link Notes from Source

## Switch 2 Bridge (`bridge/`)
Requires `aarch64-elf-gcc` and `python3` with `lz4` (`pip install lz4`):

```bash
cd bridge
make
```

Outputs:
- `bridge/dist/subsdk2` — debug build (writes logs to `SD:/kaihen/link-notes-bridge.log`)
- `bridge/dist/subsdk2-release` — silent release build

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

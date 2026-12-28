# Voice Memory Packs

Link Notes tracks all **240** *Tears of the Kingdom — Nintendo Switch 2 Edition* Voice Memory locations (35 Rauru in the Sky, 150 Zelda on the Surface, 55 Master Kohga in the Depths), triggers them live when Link walks up to a spot, and syncs heard progress with the Switch 2 overlay.

Link Notes **does not include or host** any Voice Memory recordings or dialogue transcripts. You supply your own audio pack locally or from a URL you enter.

## Supported Formats

`.mp3`, `.opus`, `.ogg`, `.m4a`, `.wav`, `.webm`

## Filename Matching

Files can be at the root of a `.zip` or inside subfolders. Hidden files and `__MACOSX/` entries are ignored. Matching is case-insensitive:

1. **Manifest mapping** (highest priority): if `manifest.json` contains a `files` object mapping canonical IDs to relative paths inside the zip/folder.
2. **Canonical ID**: `rauru_001.mp3`, `zelda_042.opus`, `kohga_012.m4a` (underscores and hyphens optional; `1..35` for Rauru, `1..150` for Zelda, `1..55` for Kohga).
3. **Speaker folder + number**: `rauru/001.mp3`, `zelda/042.opus`, `kohga/012.mp3`. Folder aliases `princess_zelda/`, `master_kohga/`, `sky/`, `surface/`, and `depths/` are also recognized.
4. **Sequential number (`001`–`240`)**: `001..035` = Rauru, `036..185` = Zelda, `186..240` = Master Kohga.

## Optional Metadata

### `manifest.json`
```json
{
  "name": "My TOTK Voice Pack",
  "lang": "en",
  "files": {
    "rauru_001": "rauru/001.opus",
    "zelda_001": "zelda/001.opus"
  },
  "captions": {
    "rauru_001": "Optional caption text shown in the player."
  }
}
```

### `captions.json`
A standalone JSON object mapping canonical IDs to caption text:
```json
{
  "rauru_001": "Optional caption text shown in the player."
}
```

**Caption TTS (Beta):** Link Notes can read imported captions aloud using your device's built-in TTS engine—either automatically as a fallback when no audio clip is loaded, or always when enabled under **Voice Pack Setup**—using the pack's `"lang"` field or the selected **TTS Language (Beta)**. It reads captions as-written without translating text.

### Optional Speaker Portraits
Packs can include custom speaker portraits (`.png`, `.jpg`, `.jpeg`, `.webp`, up to 2 MB each) shown in the player card and list rows. When omitted, Link Notes falls back to built-in original SVG emblems.

- Place images at `portraits/rauru.png`, `portraits/zelda.png`, or `portraits/kohga.png` (or at the zip root with the same speaker names; `princess_zelda` and `master_kohga` aliases are also recognized), or
- Add a `"portraits"` object in `manifest.json`:
```json
"portraits": {
  "rauru": "portraits/rauru.png",
  "zelda": "portraits/zelda.png",
  "kohga": "portraits/kohga.png"
}
```

## Importing a Pack

Open **Voice Memories → Voice Pack Setup** in the app:

- **Import `.zip` / Audio Files:** Upload a `.zip` archive (streamed directly to disk, up to 512 MB) or select individual audio files and `captions.json`. Plays completely offline.
- **Custom Pack URL:** Enter an `http://` or `https://` URL pointing to:
  - a `.zip` archive (direct links on HTTP Range-capable hosts index immediately for on-demand streaming and lazily cache each clip locally on first play; hosts without Range fall back to offline download, and redirects / extensionless zip links are handled automatically),
  - a `manifest.json` file, or
  - a base folder URL (e.g. `https://example.com/totk-voices/`).
- **Filename Pattern** (optional, default `{id}.mp3`): Used when streaming or downloading from a base URL without a `manifest.json`. Supported placeholders:
  - `{id}` — `rauru_001`, `zelda_001`, `kohga_001`
  - `{speaker}` — `rauru`, `zelda`, `kohga`
  - `{num}` / `{num3}` — speaker-local number (`1` / `001`)
  - `{index1}` / `{index1_3}` — overall number (`1`–`240` / `001`–`240`)
- **Download for Offline:** Fetches the pack onto the device so playback works on isolated networks (such as 90DNS). Files already on the device are skipped.

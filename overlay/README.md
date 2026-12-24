# Nearest Chests (Ultrahand overlay, Switch 2)

Lists the 15 nearest unopened chests in TOTK with name, distance and compass direction. No phone needed.

- **Start GPS** closes the menu and leaves a small panel in a screen corner while you play: an arrow, the chest's name, distance and height. The Ultrahand combo returns to the list.
- **A on a chest** shows its details; *Guide me here* points the GPS at that chest instead of the nearest one.
- **Settings**: only the layer you are on or all layers (Sky, Surface, Depths), arrow turns with Link or north is up, and the screen corner. Saved in `SD:/config/nearest-chests/config.ini`.

**Shown:** the mod chests in `server/data/mods.json`, for mods found in your save, plus the base-game chests that hold Old Maps and Sage's Wills. The dataset has no list of the other base-game chests.

## How it gets its data

| Data | Route |
| --- | --- |
| Link's position | The bridge sends a small UDP packet to `127.0.0.1:8768` about 5 times a second. |
| Opened chests, mod flags, saved position | After a game save, the bridge writes `SD:/kaihen/config/link-notes-state.bin` (a few KB, with a checksum). |

Without position packets, the list uses the place where you last saved. A chest leaves the list after the next game save. Both formats are in `bridge/overlay_link.h`.

## Build

Needs a Linux box with podman and the `ounce-devkit` image, and Switch 2 copies of libultrahand and libkaihen:

```bash
BUILD_HOST=user@host LIBULTRAHAND=/path/to/libultrahand LIBKAIHEN=/path/to/libkaihen overlay/build.sh
```

The result is `overlay/out/switch/.overlays/nearest-chests.ovl`. The overlay also needs the bridge from this branch (`make -C bridge`).

## Test on a PC

Runs the bridge's own state writer and the overlay's list code on real saves, and compares them with `save_parser.py`:

```bash
python3 overlay/tests/test_overlay.py /path/to/jksv-backups
```

## Install

1. Back up `SD:/kaihen/contents/0400f2c0115b6000/exefs/subsdk2`, then replace it with `bridge/dist/subsdk2-release`, renamed to `subsdk2`.
2. Copy `nearest-chests.ovl` to `SD:/switch/.overlays/`. Nothing goes in `/kaihen/plugins`.
3. Start TOTK, load your save and save once.
4. Open Ultrahand and start **Nearest Chests**. The first time, run Ultrahand Reload so that it is listed.

To undo, delete the `.ovl` and put the old `subsdk2` back.

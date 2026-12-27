# Link Notes overlay (Ultrahand, Switch 2)

Leads you to the next step of a TOTK quest, or to the nearest unopened chests. No phone needed. Called Nearest Chests up to 0.4.7; the file is still `nearest-chests.ovl`.

- **Quests** lists the quests under way and the 15 closest ones that can be started. Each has the step it is on, what to do now, where that is, and what is left when there are several things to do in any order.
- **Start GPS** with nothing picked leads to whatever is closest: a step of a quest under way, a chest, a korok or one of Addison's signs. The first screen lists the closest of them. *What to lead to* turns each kind on or off for this: quests, koroks, Addison's signs and every section of chests.
- **Koroks** lists the closest ones not found yet, hidden ones and the ones who want to reach a friend. A found korok leaves the list about a second later.
- **Addison Signs** lists the closest signs still to hold up. A finished one leaves the list about a second later.
- **Skip** in the menu leaves out what the GPS led to last and goes on to the next. A skipped quest place counts again on the quest's next step; *Bring back skipped* undoes all of them.
- Chests are sorted into **Outfits, Weapons & Shields, Old Maps, Sage's Wills** and **Other Chests**, each with how many are left. *Follow the closest* leads from one to the next within that section only.
- **Follow with the GPS** keeps leading to that quest until you stop it, also after a restart. It goes on to the next step about a second after the game does. Steps without a fixed place say so.
- One goal at a time: picking a chest stops following the quest.

- **Start GPS** closes the menu and leaves a small panel in a screen corner while you play: an arrow, the chest's name, distance and height. The Ultrahand combo returns to the list.
- **A on a chest** shows its details; *Guide me here* points the GPS at that chest instead of the nearest one.
- An opened chest leaves the list about a second later; no save needed.
- For a chest in a cave or well, the GPS first leads to the **way in**, then to the chest once Link is inside.
- The GPS shows the distance on the map and, next to it, how far up or down to go.
- The GPS closes by itself when the game is closed. It stays while the HOME menu is open.
- Chests that only appear after a quest are kept apart under **Not there yet** until your story gets there, and the GPS skips them.
- **Settings**: only the layer you are on or all layers (Sky, Surface, Depths), arrow turns with Link or north is up, the screen corner, and the arrow's style (Link, Zonai, Sheikah) and color. Saved in `SD:/config/nearest-chests/config.ini`.

**Shown:** the mod chests in `server/data/mods.json`, for mods found in your save, plus the chests that hold Old Maps and Sage's Wills (at their new places when a mod in your save moved them). The dataset has no list of the other base-game chests.

## How it gets its data

| Data | Route |
| --- | --- |
| Link's position | The bridge sends a small UDP packet to `127.0.0.1:8768` up to 20 times a second. |
| Opened chests, quests, koroks, mod flags, saved position | After a game save, the bridge writes `SD:/kaihen/config/link-notes-state.bin` (a few KB, with a checksum). |

Without position packets, the list uses the place where you last saved. About once a second the bridge also reads the running game's own flags (`bridge/live_flags.h`): which of the listed chests are open how far every quest is and which koroks were found. It only reads, and only on the game build it knows (Tears of the Kingdom - Nintendo Switch 2 Edition, build `6fc84352f8ff2990`). On any other build the list updates when the game saves. Both formats are in `bridge/overlay_link.h`.

## Build

Needs a Linux box with podman and the `ounce-devkit` image, and Switch 2 copies of libultrahand and libkaihen:

```bash
BUILD_HOST=user@host LIBULTRAHAND=/path/to/libultrahand LIBKAIHEN=/path/to/libkaihen overlay/build.sh
```

The result is `overlay/out/switch/.overlays/nearest-chests.ovl`. The overlay also needs the bridge from this branch (`make -C bridge`).

## Test on a PC

Runs the bridge's own state writer and the overlay's list code on real saves, and compares chests, quests and koroks with `save_parser.py`:

```bash
python3 overlay/tests/test_overlay.py /path/to/jksv-backups
```

## Install

**You need the Switch 2 version of Ultrahand.** The downloads on Ultrahand's Releases page are for the original Switch and don't work on Switch 2. For now the Switch 2 version is only available as source, so you have to build it yourself:

| Needed | Tested with | Where |
| --- | --- | --- |
| Ultrahand Overlay (the menu) | 2.7.0 development version, commit `a9a035c` | [`nx2-develop` branch](https://github.com/ppkantorski/Ultrahand-Overlay/tree/nx2-develop) |
| nx-ovlloader (starts overlays) | 2.0.4, Switch 2 build | [`nx2-develop` branch](https://github.com/ppkantorski/nx-ovlloader/tree/nx2-develop#switch-2-kaihen), with install steps |

Both are built with `make ounce` and need [ounce-devkit](https://github.com/ouncebrew/ounce-devkit). Newer versions may work but haven't been tested.

1. Back up `SD:/kaihen/contents/0400f2c0115b6000/exefs/subsdk2`, then replace it with `bridge/dist/subsdk2`.
2. Copy `nearest-chests.ovl` to `SD:/switch/.overlays/`. Nothing goes in `/kaihen/plugins`.
3. Start TOTK, load your save and save once.
4. Open Ultrahand and start **Link Notes - Ovl**. The first time, run Ultrahand Reload so that it is listed.

To undo, delete the `.ovl` and put the old `subsdk2` back.

## Shared with the phone app

The followed quest or section, *What to lead to* and the skipped targets are the same in the Link Notes app. Each change has a number (`LnChoicePacket` in `bridge/overlay_link.h`); the bridge puts its number in the position packets, and the choices themselves are sent only when the numbers differ. `bridge/tests/test_choice.py` runs all three sides together. The overlay and the bridge must be from the same version; the overlay says so when the running bridge has other lists (`overlay/source/lists.hpp`).

#!/bin/bash
# Builds the Nearest Chests overlay on a Linux box with podman and the ounce-devkit image.
#   BUILD_HOST=user@host LIBULTRAHAND=/path/to/libultrahand LIBKAIHEN=/path/to/libkaihen overlay/build.sh
# Result: overlay/out/switch/.overlays/nearest-chests.ovl
set -euo pipefail
cd "$(dirname "$0")"
H=${BUILD_HOST:?set BUILD_HOST to the build box, as user@host}
LIB=${LIBULTRAHAND:-../../ultrahand-update-20261222/src/Ultrahand-Overlay/lib/libultrahand}
KAIHEN=${LIBKAIHEN:-../../ultrahand-update-20261222/src/libkaihen}
[ -f "$KAIHEN/Makefile" ] || { echo "no libkaihen at $KAIHEN" >&2; exit 1; }
[ -f "$LIB/ultrahand_switch2.mk" ] || { echo "no Switch 2 libultrahand at $LIB" >&2; exit 1; }

python3 tools/build_chests.py --bin data/chests.bin
python3 tools/build_quests.py --bin data/quests.bin
python3 tools/build_koroks.py --bin data/koroks.bin
python3 tools/build_voices.py --bin data/voices.bin
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/lib/libultrahand" "$stage/link"
cp -R Makefile source data "$stage/"
cp ../bridge/overlay_link.h "$stage/link/"
cp -R "$LIB"/*.mk "$LIB/common" "$LIB/libultra" "$LIB/libtesla" "$stage/lib/libultrahand/"
cp -R "$KAIHEN" "$stage/libkaihen"

COPYFILE_DISABLE=1 tar -C "$stage" -cf - . | ssh -o ConnectTimeout=8 "$H" \
  'rm -rf ~/nearest-chests-build && mkdir ~/nearest-chests-build && tar -xmf - -C ~/nearest-chests-build'
ssh "$H" bash -s <<'R'
cd ~/nearest-chests-build
podman run --rm -i -v "$PWD:/work:Z" -w /work ounce-devkit sh -c "make -C libkaihen install && make ounce" >build.log 2>&1 || {
  grep -nE "error|undefined" build.log | head -30; tail -5 build.log; exit 1; }
grep -E "source/.*warning" build.log || true
R
rm -rf out
ssh "$H" 'cd ~/nearest-chests-build && tar -cf - out' | tar -xf -
f=out/switch/.overlays/nearest-chests.ovl
[ "$(tail -c 5 "$f")" = ULTR2 ] || { echo "$f has no Switch 2 signature" >&2; exit 1; }
ls -l "$f"; shasum -a 256 "$f"

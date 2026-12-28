#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
SDK="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
BT="$SDK/build-tools/34.0.0"
ANDROID_JAR="$SDK/platforms/android-34/android.jar"
JAVA_HOME="${JAVA_HOME:-/Library/Java/JavaVirtualMachines/zulu-17.jdk/Contents/Home}"
export PATH="$JAVA_HOME/bin:$PATH"

BUILD="$ROOT/build"
rm -rf "$BUILD"
mkdir -p "$BUILD/gen" "$BUILD/obj" "$BUILD/dex" "$BUILD/assets/public" "$BUILD/assets/data"

# Bundle latest web UI + TOTK datasets
cp -R "$ROOT/../server/public/." "$BUILD/assets/public/"
cp "$ROOT/../server/data/items.json" "$BUILD/assets/data/"
cp "$ROOT/../server/data/actor_names.json" "$BUILD/assets/data/"
cp "$ROOT/../server/data/mods.json" "$BUILD/assets/data/"
cp "$ROOT/../server/data/quests.json" "$BUILD/assets/data/"
cp "$ROOT/../server/data/voices.json" "$BUILD/assets/data/"

# Compile resources
"$BT/aapt2" compile --dir "$ROOT/res" -o "$BUILD/res.zip"
"$BT/aapt2" link \
  -o "$BUILD/unsigned.apk" \
  -I "$ANDROID_JAR" \
  --manifest "$ROOT/AndroidManifest.xml" \
  --java "$BUILD/gen" \
  -A "$BUILD/assets" \
  "$BUILD/res.zip"

# Compile Java sources
find "$ROOT/src" "$BUILD/gen" -name "*.java" > "$BUILD/sources.txt"
javac --release 11 -classpath "$ANDROID_JAR" -d "$BUILD/obj" @"$BUILD/sources.txt"

# Convert to DEX
"$BT/d8" --min-api 26 --lib "$ANDROID_JAR" --output "$BUILD/dex" $(find "$BUILD/obj" -name "*.class")

# Package classes.dex into APK
(cd "$BUILD/dex" && zip -q -u "$BUILD/unsigned.apk" classes.dex)

# Align & sign with local debug keystore
"$BT/zipalign" -f 4 "$BUILD/unsigned.apk" "$BUILD/aligned.apk"
KS="$ROOT/debug.keystore"
if [ ! -f "$KS" ]; then
  keytool -genkeypair -v -keystore "$KS" -storepass android -alias linknotes \
    -keypass android -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=LinkNotes,O=Local,C=US" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android \
  --out "$ROOT/link-notes-android.apk" "$BUILD/aligned.apk"

ls -lh "$ROOT/link-notes-android.apk"

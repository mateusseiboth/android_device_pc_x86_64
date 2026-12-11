#!/bin/bash
# Fetch the screen reader (BackTalk) and the speech engine (eSpeak NG) of the microG edition into
# vendor/pc-a11y-local.
#   device/pc/pc_x86_64/a11y/fetch_a11y.sh
# Nothing here is committed: the APKs live in vendor/pc-a11y-local, outside every git repository.
# Needs curl, sha256sum and unzip. Run it before the build. Offline: with both verified APKs in place nothing is
# downloaded. The APKs keep their upstream signatures (the build does not re-sign them).
# PC_A11Y_DIR changes the output folder, PC_A11Y_CACHE the folder of the downloads.
# The checks pin size and sha256: a mirror, a proxy or a replaced release cannot change what the image gets.
# BackTalk's "dev" release is a rolling tag: when upstream replaces it the check fails on purpose, and the
# pin below is updated after looking at the new build.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
TOP=$(cd "$HERE/../../../.." && pwd)
OUT=${PC_A11Y_DIR:-$TOP/vendor/pc-a11y-local}
CACHE=${PC_A11Y_CACHE:-${XDG_CACHE_HOME:-$HOME/.cache}/pc-a11y}

# BackTalk (fyi.quin.backtalk), versionCode 70000535: upstream's rolling "dev" pre-release
# (github.com/trypsynth/backtalk, backtalk-nogms.apk of 2026-10-02), kept as is on our SourceForge so
# the pinned file stays downloadable after upstream replaces that tag.
BACKTALK_URL=https://downloads.sourceforge.net/project/capivaos/a11y/backtalk-nogms-20261002.apk
BACKTALK_SHA256=49460aa46a677fb9ceef8e99d738054400a5961123a7743a1a4d5d479fb90b79

# eSpeak NG (com.reecedunn.espeak) 1.52.0, versionCode 22.
ESPEAK_URL=https://github.com/espeak-ng/espeak-ng/releases/download/1.52.0/espeak-1.52.0-signed.apk
ESPEAK_SHA256=741b46abf84d843f9b0cce80136f60ffee9b9fe591601b9701aa2a9ff99c9ddf

say() { echo "a11y: $*"; }

isVerified() { # file sha256
    [ -f "$1" ] || return 1
    echo "$2  $1" | sha256sum -c --quiet 2>/dev/null
}

fetchApk() { # name url sha256
    local dest="$OUT/$1.apk"
    isVerified "$dest" "$3" && return 0
    mkdir -p "$CACHE"
    local part="$CACHE/$1.apk"
    isVerified "$part" "$3" || {
        say "downloading $1"
        curl -sSfL --proto '=https' -C - -o "$part" "$2"
        echo "$3  $part" | sha256sum -c --quiet
    }
    cp -f "$part" "$dest.tmp" && mv -f "$dest.tmp" "$dest"
}

# eSpeak NG's manifest has extractNativeLibs=true, and android_app_import never unpacks JNI libraries: without
# product/app/PcEspeak/lib/x86_64/libttsespeak.so the service dies with UnsatisfiedLinkError and the voice stays
# mute. a11y.mk copies this file there.
extractEspeakLib() {
    local dest="$OUT/libttsespeak-x86_64.so"
    [ "$dest" -nt "$OUT/espeak.apk" ] && return 0
    unzip -p "$OUT/espeak.apk" lib/x86_64/libttsespeak.so > "$dest.tmp"
    mv -f "$dest.tmp" "$dest"
}

writeModule() {
    cat > "$OUT/Android.bp" <<BP
// Written by device/pc/pc_x86_64/a11y/fetch_a11y.sh; local only, never committed.
// preprocessed: the APKs are kept byte for byte, with their upstream signatures.
android_app_import {
    name: "PcBackTalk",
    apk: "backtalk.apk",
    preprocessed: true,
    product_specific: true,
    privileged: false,
    // The <uses-library> tags of its manifest, all optional (the check compares them with the build).
    optional_uses_libs: [
        "com.google.android.wearable",
        "wear-sdk",
        "androidx.window.extensions",
        "androidx.window.sidecar",
    ],
}

android_app_import {
    name: "PcEspeak",
    apk: "espeak.apk",
    preprocessed: true,
    // Its manifest has extractNativeLibs=true, so its JNI libraries stay compressed: the preprocessed check wants
    // them stored.
    skip_preprocessed_apk_checks: true,
    product_specific: true,
    privileged: false,
}
BP
    cp "$HERE/NOTICE.md" "$OUT/NOTICE.md"
}

mkdir -p "$OUT"
fetchApk backtalk "$BACKTALK_URL" "$BACKTALK_SHA256"
fetchApk espeak "$ESPEAK_URL" "$ESPEAK_SHA256"
extractEspeakLib
writeModule
say "ready: $OUT (BackTalk dev 70000535, eSpeak NG 1.52.0)"

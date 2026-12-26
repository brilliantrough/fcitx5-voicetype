#!/bin/sh
# Never point these input gestures at a desktop bus or a production microphone.
set -efu
cd "$(dirname "$0")/../.."
work=$(mktemp -d /tmp/voicetype.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/config/fcitx5/conf" "$work/data/fcitx5/addon"
# The test module must never fall back to a system libvoicetype.so.
awk '/^Library=/ { $0 = "Library=libvtfixture" } { print }' linux/fcitx5/voicetype.conf \
    > "$work/data/fcitx5/addon/voicetype.conf"
case "$#:$*" in
    0:) core=tests/linux/fixture.cpp ;;
    1:--core)
        cargo rustc --offline --locked --lib --crate-type cdylib --message-format=json-render-diagnostics \
            -- --cfg voicetype_fixture > "$work/artifacts"
        core="$work/libvoice_type_core.so"
        /usr/bin/python3 -I -c '
import json, shutil, sys
source, = (path for msg in map(json.loads, sys.stdin)
           if msg["reason"] == "compiler-artifact" and msg["target"]["name"] == "voice_type_core"
           for path in msg["filenames"] if path.endswith(".so"))
shutil.copyfile(source, sys.argv[1])' "$core" < "$work/artifacts"
        if ! nm -D --defined-only "$core" | grep -q ' VT_OFFLINE_FIXTURE$'; then
            echo 'Refusing input: not an offline Rust fixture' >&2
            exit 1
        fi ;;
    *) echo 'Usage: scripts/check-input [--core]' >&2; exit 2 ;;
esac
flags=$(pkg-config --cflags --libs Fcitx5Core)
# pkg-config returns multiple compiler arguments; pathname expansion is off.
# shellcheck disable=SC2086
c++ -std=c++20 -Wall -Wextra -Werror -fPIC -shared -fvisibility=hidden -Wl,-z,defs -Iinclude linux/fcitx5/voicetype.cpp "$core" \
    $flags -Wl,-rpath,"$work" -o "$work/libvtfixture.so"
addons=$(pkg-config --variable=libdir Fcitx5Core)/fcitx5
ln -s "$addons/libdbus.so" "$addons/libdbusfrontend.so" "$work/"
env -i PATH=/usr/bin:/bin HOME="$work" XDG_RUNTIME_DIR="$work" ALSA_CONFIG_PATH=/dev/null \
    XDG_CONFIG_HOME="$work/config" XDG_CONFIG_DIRS="$work/config" \
    XDG_DATA_HOME="$work/data" FCITX_ADDON_DIRS="$work" \
    timeout 30 dbus-run-session -- /usr/bin/python3 -B tests/linux/check_input.py "$@"

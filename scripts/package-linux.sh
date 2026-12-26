#!/bin/sh
# Package prebuilt Ubuntu/Kubuntu 26.04 Linux x86_64 binaries + offline installer into dist/.
set -eu
cd "$(dirname "$0")/.."

SKIP_BUILD=0
VERSION=""
while [ $# -gt 0 ]; do
    case "$1" in
        --skip-build) SKIP_BUILD=1; shift ;;
        --version)
            [ $# -ge 2 ] || { echo "Missing value for --version" >&2; exit 2; }
            VERSION="$2"; shift 2 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done

if [ -z "$VERSION" ]; then
    VERSION=$(sed -n 's/^version = "\([^"]*\)"/\1/p' Cargo.toml | head -n 1)
fi
if [ -z "$VERSION" ]; then
    echo "Could not determine version from Cargo.toml" >&2
    exit 1
fi

if [ "$SKIP_BUILD" -eq 0 ]; then
    unset CARGO_BUILD_TARGET
    export CARGO_NET_OFFLINE=true
    cmake -B build/check -G Ninja -DCMAKE_BUILD_TYPE=Release -DVOICETYPE_BAR=ON \
        -DCMAKE_CXX_FLAGS='-Wall -Wextra -Werror'
    cmake --build build/check --target voicetype voicetype-bar
fi

for f in build/check/libvoicetype.so build/check/voicetype-bar linux/fcitx5/voicetype.conf linux/packaging/voicetype-bar.service scripts/install; do
    if [ ! -f "$f" ]; then
        echo "Missing required release input: $f" >&2
        exit 1
    fi
done

NAME="voicetype-v${VERSION}-linux-x86_64-ubuntu2604"
STAGE="build/linux-stage/${NAME}"
rm -rf build/linux-stage
mkdir -p "$STAGE" dist

cp build/check/libvoicetype.so "$STAGE/libvoicetype.so"
cp build/check/voicetype-bar "$STAGE/voicetype-bar"
cp linux/fcitx5/voicetype.conf "$STAGE/voicetype.conf"
cp linux/packaging/voicetype-bar.service "$STAGE/voicetype-bar.service"
cp scripts/install "$STAGE/install"
chmod 0644 "$STAGE/libvoicetype.so" "$STAGE/voicetype.conf" "$STAGE/voicetype-bar.service"
chmod 0755 "$STAGE/voicetype-bar" "$STAGE/install"

ARCHIVE="dist/${NAME}.tar.gz"
rm -f "$ARCHIVE"
tar --owner=0 --group=0 --numeric-owner -czf "$ARCHIVE" -C build/linux-stage "$NAME"
rm -rf build/linux-stage

(
    cd dist
    rm -f SHA256SUMS.txt
    sha256sum "${NAME}.tar.gz" > SHA256SUMS.txt
)
ls -lh "$ARCHIVE"
cat dist/SHA256SUMS.txt

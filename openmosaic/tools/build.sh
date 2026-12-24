#!/bin/sh
# Builds the firmware: dist/OpenMOSAIC-firmware.itb. Needs git, git-lfs, Docker.
# The first run gets the vendor SDK (about 1.5 GB) into .sdk/.
#   SDK_URL=...   take the SDK from somewhere else, e.g. a local clone
set -e
SDK_URL=${SDK_URL:-https://github.com/artinchip/luban-lite.git}
SDK_COMMIT=77fbe30dd2de366fae702ece84e1694153d94591            # v1.0.3
GCC=Xuantie-900-gcc-elf-newlib-x86_64-V2.6.1-20220906.tar.gz    # in Git LFS
NAME=d13x_demo88-nor_rt-thread_openmosaic
LIMIT=753664                    # impulse responses follow in the flash, om_flash.h

OM=$(cd "$(dirname "$0")/.." && pwd); ROOT=$(dirname "$OM"); SDK=$ROOT/.sdk; P=$OM/sdk-patches
KEEP=${KEEP:-$HOME/.cache/openmosaic}

if [ "$(git -C "$SDK" rev-parse --verify -q HEAD 2>/dev/null)" != "$SDK_COMMIT" ] || [ "$(git -C "$SDK" rev-parse --show-toplevel)" != "$SDK" ]; then
    mkdir -p "$SDK"; git -C "$SDK" init -q
    git -C "$SDK" remote remove origin 2>/dev/null || true; git -C "$SDK" remote add origin "$SDK_URL"
    GIT_LFS_SKIP_SMUDGE=1; export GIT_LFS_SKIP_SMUDGE
    git -C "$SDK" fetch -q --depth 1 origin "$SDK_COMMIT"
    git -C "$SDK" checkout -q -f FETCH_HEAD
fi
T=$SDK/tools/toolchain/$GCC
SUM=$(git -C "$SDK" show "HEAD:tools/toolchain/$GCC" | sed -n 's/^oid sha256://p')
sum() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
if [ "$(sum "$T")" != "$SUM" ]; then
    if [ ! -f "$KEEP/$GCC" ]; then
        (cd "$SDK" && git lfs pull origin --include="tools/toolchain/$GCC")
        mkdir -p "$KEEP"; cp "$T" "$KEEP/$GCC"
    fi
    cp "$KEEP/$GCC" "$T"
    [ "$(sum "$T")" = "$SUM" ] || { echo "the compiler archive is damaged: delete $KEEP" >&2; exit 1; }
fi

# our changes to the SDK, always from a clean state
git -C "$SDK" checkout -q -f HEAD -- $(sed -n 's|^diff --git a/.* b/||p' "$P/luban-lite.patch")
git -C "$SDK" apply --whitespace=nowarn "$P/luban-lite.patch"
cp "$P/panel_dbi_st7789.c" "$SDK/bsp/artinchip/drv/display/panel/"
cp "$P/${NAME}_defconfig" "$SDK/target/configs/"
mkdir -p "$SDK/application/rt-thread/openmosaic"

docker build -q --platform linux/amd64 -t openmosaic-build "$OM/docker" >/dev/null
rm -f "$SDK/output/$NAME/images/d13x_os.itb"
docker run --rm --platform linux/amd64 -v "$SDK":/sdk -v "$OM":/sdk/application/rt-thread/openmosaic:ro openmosaic-build \
    sh -c "scons --apply-def=${NAME}_defconfig && scons -j\$(nproc)"

I=$SDK/output/$NAME/images/d13x_os.itb; N=$(($(wc -c < "$I")))
[ "$N" -le "$LIMIT" ] || { echo "$N bytes: more than $LIMIT, would overwrite the impulse responses" >&2; exit 1; }
mkdir -p "$ROOT/dist"; cp "$I" "$ROOT/dist/OpenMOSAIC-firmware.itb"
echo "dist/OpenMOSAIC-firmware.itb, $N bytes ($((N * 100 / LIMIT))% of the space)"

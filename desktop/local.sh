#!/bin/sh
# Use only the pre-existing project toolchain; never bootstrap or download anything.
set -eu
cd "$(dirname "$0")/.."
base="$PWD/build/rust"
export RUSTUP_HOME="$base/rustup" CARGO_HOME="$base/cargo" CARGO_TARGET_DIR="$base/target"
export TMPDIR="$base/tmp" CARGO_NET_OFFLINE=true RUSTUP_NO_UPDATE_CHECK=1
bin="$RUSTUP_HOME/toolchains/stable-aarch64-apple-darwin/bin"
if [ ! -x "$bin/rustc" ] || [ ! -x "$bin/cargo" ]; then
    echo "Missing project toolchain. For an existing system Rust, use cargo --offline from desktop/." >&2
    exit 1
fi
mkdir -p "$TMPDIR"
export PATH="$bin:$PATH"
cd desktop
exec "$bin/cargo" "$@"

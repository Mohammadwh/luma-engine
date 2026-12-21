#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${LUMA_BUILD_DIR:-$root/build-session}"
mkdir -p "$build"
build="$(cd "$build" && pwd)"
stage="$build/stage"
jobs="${LUMA_JOBS:-4}"
cmake -S "$root/desktop" -B "$build/client" -G Ninja \
  -DCMAKE_INSTALL_PREFIX="$stage" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build "$build/client" --parallel "$jobs"
dbus-run-session -- env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ctest --test-dir "$build/client" --output-on-failure
export CARGO_TARGET_DIR="$build/rust"
cargo build --locked --manifest-path "$root/compositor/Cargo.toml" --release -j "$jobs"
cmake --install "$build/client"
install -Dm755 "$build/rust/release/luma-compositor" "$stage/bin/luma-compositor"
if git -C "$root" rev-parse --verify HEAD 2>/dev/null > "$stage/REVISION.tmp"; then
    mv "$stage/REVISION.tmp" "$stage/REVISION"
else
    rm -f "$stage/REVISION.tmp"
fi
echo "Built Luma Eclipse in $stage"

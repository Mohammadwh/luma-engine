#!/usr/bin/env bash
# Optional asset build, not a runtime dependency. Run from any directory.
# Requires a C++17 compiler and FFmpeg with libx264 and libwebp.
set -euo pipefail
export LC_ALL=C
root=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
out=$root/desktop/motion
mkdir -p "$out"
work=$(mktemp -d "$out/.login-motion.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
"${CXX:-c++}" -std=c++17 -O3 -o "$work/render" "$root/scripts/LoginMotion.cpp"
ff=(ffmpeg -nostdin -loglevel error -filter_threads 2)
for theme in eclipse-night blue-bloom; do
    case "$theme" in
      eclipse-night) source=login-eclipse.jpg ;;
      blue-bloom)    source=login-bloom.jpg ;;
    esac
    echo "Rendering $theme"
    "${ff[@]}" -i "$root/desktop/$source" -vf scale=1920:1080:flags=lanczos -pix_fmt rgb24 -f rawvideo - |
        "$work/render" "$theme" |
        "${ff[@]}" -f rawvideo -pixel_format rgb24 -video_size 1920x1080 -framerate 24 -i - \
            -an -vf scale=out_color_matrix=bt709 -pix_fmt yuv420p -color_primaries bt709 \
            -colorspace bt709 -color_trc bt709 -c:v libx264 -preset veryfast -threads 3 \
            -crf 16 -g 96 -movflags +faststart "$work/$theme.mp4"
    "${ff[@]}" -i "$work/$theme.mp4" -frames:v 1 -vf scale=640:360:flags=lanczos \
        -c:v libwebp -quality 91 "$work/$theme.webp"
done
for file in "$work"/*.{mp4,webp}; do
    mv -f -- "$file" "$out/"
done

#!/usr/bin/env bash
# Render the desktop sets from the original JPG files, with no network calls.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
src=${1:?Pass the directory containing img20–23.jpg and img28–35.jpg}
out=${2:-"$here/../desktop/motion"}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
g++ -std=c++17 -O3 -march=native -fopenmp "$here/WinMotion.cpp" -o "$work/render"
export OMP_NUM_THREADS=${OMP_NUM_THREADS:-3}
sets=([0]=glow [2]=sunrise [3]=flow)
for i in {20..23} {28..35}; do
    stem=win-${sets[(i-20)/4]}-$((1+i%4))
    echo "$stem"
    magick "$src/img$i.jpg" -resize '1920x1080^' -gravity center -extent 1920x1080 -depth 8 rgb:- |
        "$work/render" "$i" |
        ffmpeg -hide_banner -loglevel error -threads 2 -f rawvideo -pix_fmt rgb24 -s 1920x1080 -framerate 24 -i - \
            -an -filter_threads 2 -pix_fmt yuv420p -c:v libx264 -crf 19 -preset veryfast -threads 4 -movflags +faststart -y "$work/loop.mp4"
    ffmpeg -hide_banner -loglevel error -i "$work/loop.mp4" -frames:v 1 -vf scale=480:270 -quality 91 -y "$work/poster.webp"
    mv "$work/loop.mp4" "$out/$stem.mp4"
    mv "$work/poster.webp" "$out/$stem.webp"
done

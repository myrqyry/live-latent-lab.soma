#!/usr/bin/env bash
# Actual local encoder/demuxer qualification; optional real OBS clip pair.
set -euo pipefail
exe="$(realpath "${1:?built soma-highlight-montage-test}")"
work="$(mktemp -d /tmp/soma-highlight-montage.XXXXXX)"
trap 'rm -rf -- "$work"' EXIT
make_clip(){
 ffmpeg -nostdin -v error -f lavfi -i "color=c=$2:s=$3:r=30" -f lavfi -i anullsrc=r=48000:cl=stereo \
   -t "$4" -c:v libx264 -pix_fmt yuv420p -g 30 -threads 1 -c:a aac "$1"
}
if [[ $# == 3 ]]; then
 a="$(realpath "$2")"; b="$(realpath "$3")"
else
 a="$work/a.mkv"; b="$work/b.mkv"
 make_clip "$a" red 320x240 1.5
 make_clip "$b" green 320x240 2.5
fi
make_clip "$work/mismatch.mkv" blue 160x120 1
"$exe" "$a" "$b" "$work/mismatch.mkv"

#!/bin/bash
# Records the player for the cards of the film: record.sh BLEEP MEDIA_DIR [name...]
# MEDIA_DIR has film.mkv, 1khz.mp3 and photo.jpg. The keys and their times are those of cards.blood.
set -eu
here=$(cd "$(dirname "$0")" && pwd); bleep=$1; media=$(cd "$2" && pwd); shift 2
[ $# -gt 0 ] || set -- film song photo hands speed typed blocks
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
cd "$media"
# rec NAME SECONDS SKIP KEYS -- FILE : a window of 90x24; the first SKIP seconds are cut off
rec() {
  local name=$1 secs=$2 skip=$3 keys=$4 file=$5 grid=${6:-90x24} cell=${7:-17x36} mode=${8:-}
  uv run -q --with pyte --with numpy --with pillow python "$here/record.py" $mode "$tmp/$name.mp4" "$grid" "$cell" \
    "$here/assets/IBMPlexMono-Medium.ttf" "$secs" "$keys" -- "$bleep" "$file"
  ffmpeg -v error -y -ss "$skip" -i "$tmp/$name.mp4" -c:v libx264 -crf 17 -preset slow -pix_fmt yuv420p -g 30 -an "$here/assets/rec/$name.mp4"
}
# Half a beat is 0.24 s. With a run-up the card starts 2.5 s after the player does.
half() { awk "BEGIN { printf \"%.3f\", 2.5 + 0.24 * $1 }"; }
strokes() { local s=""; while [ $# -gt 0 ]; do s="$s $(half "$1"):$2"; shift 2; done; echo "$s"; }
typed() { awk -v text="$1" -v from="$2" -v to="$3" 'BEGIN {
  each = ((to - from) * 0.24 - 0.11) / length(text)
  for (i = 0; i < length(text); i++) { c = substr(text, i + 1, 1); if (c == " ") c = "space"; printf " %.3f:%s", 2.5 + from * 0.24 + i * each, c }
  printf " %.3f:enter", 2.5 + to * 0.24 }'; }
for name in "$@"; do case $name in
  film) rec film 3.6 0 "" film.mkv ;;
  song) rec song 3 0 "" 1khz.mp3 ;;
  photo) rec photo 3 0 "1.3:+ 1.4:+ 1.5:+" photo.jpg ;;
  hands) rec hands 7 2.1 "0.6:3 0.65:0 0.7:%$(strokes 4 l 5 l 6 h 7 l 8 j 9 j 10 j 11 k 12 k 13 k 14 l)" film.mkv ;;
  speed) rec speed 7 2.1 "0.6:1 0.65:8 0.7:%$(strokes 2 [ 3 [ 4 [ 8 ] 9 ] 10 ] 11 ] 12 ] 13 ] 14 ])" film.mkv ;;
  typed) rec typed 7 2.1 "$(typed ':50%' 5 8)$(typed ':speed 2' 9 12)$(typed ':subtitles off' 12 15)" film.mkv ;;
  blocks) rec blocks 5 2.0 "0.6:3 0.65:0 0.7:%" film.mkv 120x34 16x32 --blocks ;;
esac; done

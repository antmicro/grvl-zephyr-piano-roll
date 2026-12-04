#!/usr/bin/env bash
# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Records a demo video of the desktop preview, fully headless: the app runs on
# a virtual X server (Xvfb), choreography.py clicks around, the screen is
# captured with ffmpeg and the sound with SDL's "disk" audio driver, then both
# are aligned (av_sync.py) and muxed into an MP4.
#
# Usage: record_demo.sh [-o <output.mp4>] [--keep]
#   -o      output file (default: piano-roll/docs/piano-roll-demo.mp4)
#   --keep  keep the intermediate files (raw audio, lossless-ish capture)
#
# Requires: xvfb-run, xdotool, ffmpeg (with x11grab, libx264), python3 + numpy,
# and what the desktop build needs (cmake, ninja, SDL2).

set -euo pipefail

DEMO_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)
DESKTOP_DIR=$(dirname -- "$DEMO_DIR")
BUILD_DIR="$DESKTOP_DIR/build"
BIN="$BUILD_DIR/piano_roll"

WIDTH=640
HEIGHT=480
FPS=30
FADE_S=0.6

# Inner part, runs inside xvfb-run (see below)
if [[ "${1:-}" == "--inner" ]]; then
	WORK="$2"
	xdotool mousemove 320 300

	PIANO_ROLL_DRAW_CURSOR=1 SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE="$WORK/audio.raw" \
		"$BIN" > "$WORK/app.log" 2>&1 &
	APP=$!
	sleep 1.5
	if ! kill -0 "$APP" 2>/dev/null; then
		cat "$WORK/app.log" >&2
		echo "record_demo: the app exited early" >&2
		exit 1
	fi

	ffmpeg -loglevel error -y -f x11grab -draw_mouse 0 -framerate "$FPS" \
		-video_size "${WIDTH}x${HEIGHT}" -i "$DISPLAY" \
		-c:v libx264 -preset veryfast -crf 16 -pix_fmt yuv420p "$WORK/capture.mkv" &
	FF=$!
	T0=$(date +%s.%N)
	A0=$(stat -c %s "$WORK/audio.raw")

	python3 -I "$DEMO_DIR/choreography.py"

	T1=$(date +%s.%N)
	A1=$(stat -c %s "$WORK/audio.raw")
	kill -INT "$FF"
	wait "$FF" || true
	kill "$APP"
	wait "$APP" 2>/dev/null || true

	# 48 kHz, 2 channels, 2 bytes per sample
	python3 -c "print($T1 - $T0, ($A1 - $A0) / 192000)" > "$WORK/timing"
	exit 0
fi

OUT="$(dirname -- "$DESKTOP_DIR")/docs/piano-roll-demo.mp4"
KEEP=0
while [[ $# -gt 0 ]]; do
	case "$1" in
	-o) OUT="$2"; shift 2 ;;
	--keep) KEEP=1; shift ;;
	-h|--help) sed -n '3,17p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
	*) echo "record_demo: unknown argument '$1'" >&2; exit 1 ;;
	esac
done

for tool in xvfb-run xdotool ffmpeg ffprobe python3 cmake ninja; do
	command -v "$tool" >/dev/null || { echo "record_demo: '$tool' is required" >&2; exit 1; }
done
python3 -c "import numpy" 2>/dev/null || { echo "record_demo: python3 numpy is required" >&2; exit 1; }

echo "== Building the desktop preview"
if [[ ! -f "$BUILD_DIR/build.ninja" ]]; then
	cmake -S "$DESKTOP_DIR" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo > /dev/null
fi
ninja -C "$BUILD_DIR" > /dev/null

WORK=$(mktemp -d -t piano-roll-demo.XXXXXX)
if [[ $KEEP == 0 ]]; then
	trap 'rm -rf "$WORK"' EXIT
fi

echo "== Recording (takes about 35 s)"
xvfb-run -a -s "-screen 0 ${WIDTH}x${HEIGHT}x24" "${BASH_SOURCE[0]}" --inner "$WORK"

echo "== Aligning audio and video"
read -r WALL_S AUDIO_S < "$WORK/timing"
read -r SPEED TRIM < <(python3 -I "$DEMO_DIR/av_sync.py" measure \
	"$WORK/capture.mkv" "$WORK/audio.raw" "$WALL_S" "$AUDIO_S")

DUR=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$WORK/capture.mkv")
FADE_OUT=$(python3 -c "print(max(0, $DUR - $FADE_S))")

echo "== Encoding $OUT"
mkdir -p "$(dirname -- "$OUT")"
ffmpeg -v error -y -i "$WORK/capture.mkv" -f s16le -ar 48000 -ac 2 -i "$WORK/audio.raw" \
	-filter_complex "[0:v]fade=t=in:st=0:d=0.4,fade=t=out:st=$FADE_OUT:d=$FADE_S[v];
			 [1:a]atempo=$SPEED,atrim=start=$TRIM,asetpts=PTS-STARTPTS,afade=t=out:st=$FADE_OUT:d=$FADE_S[a]" \
	-map "[v]" -map "[a]" -c:v libx264 -preset slow -crf 18 -pix_fmt yuv420p \
	-c:a aac -b:a 192k -shortest -movflags +faststart "$OUT"

echo "== Checking sync"
python3 -I "$DEMO_DIR/av_sync.py" verify "$OUT"

[[ $KEEP == 1 ]] && echo "Intermediate files kept in $WORK"
echo "Done: $OUT ($(du -h "$OUT" | cut -f1), ${DUR%.*} s)"

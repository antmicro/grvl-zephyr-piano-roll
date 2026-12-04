#!/usr/bin/env python3
# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Audio/video alignment for record_demo.sh.
#
#   av_sync.py measure <video.mkv> <audio.raw> <wall_s> <audio_s>
#       prints "<atempo speed> <audio trim start [s]>" for the mux step
#   av_sync.py verify <final.mp4>
#       prints the residual offsets, exits with 1 if they exceed the limit
#
# The audio comes from SDL's "disk" driver (S16LE, 48 kHz, stereo), which
# does not run exactly in real time and starts before the screen capture.
# Video events are found by sampling single pixels:
#  - the C4 key turning green (first live note) gives a coarse offset,
#  - the playhead entering step 0 (one per sequencer loop) refines it.

import subprocess
import sys

import numpy as np

RATE = 48000
FPS = 30
# Keep in sync with app/src/layout.h
ROLL_X, ROLL_Y, KEYS_W, CELL_H, ROWS = 28, 72, 56, 13, 24
C4_KEY_PIXEL = (ROLL_X + 20, ROLL_Y + (ROWS - 1 - 12) * CELL_H + CELL_H // 2)
# An (empty) top-row cell of step 0, lighter when the playhead is there
PLAYHEAD_PIXEL = (ROLL_X + KEYS_W + 6, ROLL_Y + CELL_H // 2)
MAX_RESIDUAL_MS = 40


def pixel_track(video, xy):
    """RGB value of one pixel (well, a 2x2 block: 4:2:0 chroma) in every frame"""
    x, y = xy[0] & ~1, xy[1] & ~1
    res = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", video, "-vf", f"crop=2:2:{x}:{y}",
         "-f", "rawvideo", "-pix_fmt", "rgb24", "-"],
        capture_output=True)
    if res.returncode != 0:
        sys.exit(f"av_sync: ffmpeg failed: {res.stderr.decode().strip()}")
    return np.frombuffer(res.stdout, np.uint8).reshape(-1, 2, 2, 3)[:, 0, 0].astype(int)


def first_live_note_time(video):
    px = pixel_track(video, C4_KEY_PIXEL)
    green = (px[:, 1] > 150) & (px[:, 0] < 90)
    if not green.any():
        sys.exit("av_sync: the C4 key never lights up, see choreography.py")
    return int(np.argmax(green)) / FPS


def loop_start_times(video):
    lit = pixel_track(video, PLAYHEAD_PIXEL)[:, 1] > 32
    return [i / FPS for i in range(1, len(lit)) if lit[i] and not lit[i - 1]]


def envelope(samples):
    w = RATE // 200  # 5 ms
    return np.sqrt(np.convolve(samples ** 2, np.ones(w) / w, "same"))


def onset_near(env, t, window=0.15):
    """Time of the steepest rise of the envelope within +-window of t"""
    i0 = max(0, int((t - window) * RATE))
    i1 = min(len(env) - 1, int((t + window) * RATE))
    return (i0 + int(np.argmax(np.diff(env[i0:i1])))) / RATE


def measure(video, raw, wall_s, audio_s):
    audio = np.fromfile(raw, dtype="<i2")[0::2].astype(float)
    env = envelope(audio)
    stretch = wall_s / audio_s  # audio time * stretch = wall time

    coarse = first_live_note_time(video) - np.argmax(np.abs(audio) > 300) / RATE * stretch

    shifts = []
    for tv in loop_start_times(video):
        ta = onset_near(env, (tv - coarse) / stretch)
        shifts.append(tv - ta * stretch)

    if len(shifts) < 2:
        sys.exit("av_sync: fewer than two sequencer loops found, see choreography.py")

    shift = float(np.median(shifts))
    print(f"av_sync: drift {100 * (stretch - 1):+.2f}%, coarse offset {coarse:+.3f}s, "
          f"refined {shift:+.3f}s from {len(shifts)} loops", file=sys.stderr)
    # The mux step slows the audio down by `stretch` and drops what was
    # recorded before the screen capture started.
    print(f"{1 / stretch:.6f} {-shift:.4f}")


def verify(mp4):
    pcm = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", mp4, "-f", "s16le", "-ac", "1", "-ar", str(RATE), "-"],
        capture_output=True, check=True).stdout
    env = envelope(np.frombuffer(pcm, "<i2").astype(float))
    residuals = [1000 * (onset_near(env, tv) - tv) for tv in loop_start_times(mp4)]

    print("av_sync: audio-video at loop starts: " +
          ", ".join(f"{r:+.0f} ms" for r in residuals), file=sys.stderr)
    if not residuals or max(abs(r) for r in residuals) > MAX_RESIDUAL_MS:
        sys.exit(f"av_sync: sync check failed (limit {MAX_RESIDUAL_MS} ms)")


if __name__ == "__main__":
    if len(sys.argv) == 6 and sys.argv[1] == "measure":
        measure(sys.argv[2], sys.argv[3], float(sys.argv[4]), float(sys.argv[5]))
    elif len(sys.argv) == 3 and sys.argv[1] == "verify":
        verify(sys.argv[2])
    else:
        sys.exit(__doc__ or "usage: av_sync.py measure|verify ...")

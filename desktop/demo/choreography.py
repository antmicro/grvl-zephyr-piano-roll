#!/usr/bin/env python3
# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Scripted mouse input for the demo recording (run by record_demo.sh, needs
# xdotool and a running piano_roll on $DISPLAY).
#
# Story: play live on the keys, draw "Ode to Joy" (Beethoven, public domain)
# with a bass line, slow down to 70 BPM, play three loops, stop.
#
# av_sync.py relies on two things below, keep them if you change the story:
#  - the first sound is the C4 key pressed live (coarse sync),
#  - the sequencer plays at least two loops and the top-row cell of step 0
#    stays empty (the playhead entering step 0 is used for fine sync).

import math
import os
import random
import subprocess
import time

# Geometry, keep in sync with app/src/layout.h
ROLL_X, ROLL_Y, KEYS_W, CELL_W, CELL_H, ROWS = 28, 72, 56, 33, 13, 24
# Buttons, see app/romfs/gui.xml
PLAY_STOP_BUTTON = (85, 432)
BPM_DOWN_BUTTON = (242, 432)
BPM_UP_BUTTON = (362, 432)
START_BPM = 110
BPM_STEP = 5

# Rows (0 = C3)
C3, D3, E3, F3, G3, A3, B3 = 0, 2, 4, 5, 7, 9, 11
C4, D4, E4, F4, G4, A4, B4 = 12, 14, 16, 17, 19, 21, 23

pos = [320, 300]

# Same "performance" on every run unless asked otherwise
rng = random.Random(int(os.environ.get("DEMO_SEED", "7")))

# Mouse update period while moving (~120 Hz, like a real mouse)
MOVE_TICK_S = 0.008


def xdo(*args):
    subprocess.run(["xdotool", *map(str, args)], check=True)


def jump(x, y):
    xdo("mousemove", round(x), round(y))
    pos[:] = [x, y]


def min_jerk(t):
    """Minimum-jerk position profile, a good model of human pointing moves"""
    return t * t * t * (10 - 15 * t + 6 * t * t)


def _move(x, y, dur, bow):
    """Curved move to (x, y): a quadratic Bezier bent sideways by `bow` px"""
    sx, sy = pos
    dx, dy = x - sx, y - sy
    dist = math.hypot(dx, dy)
    if dist < 1:
        return
    # control point: middle of the segment, pushed along the normal
    cx = sx + dx / 2 - dy / dist * bow
    cy = sy + dy / 2 + dx / dist * bow
    start = time.monotonic()
    while True:
        t = min(1.0, (time.monotonic() - start) / dur)
        s = min_jerk(t)
        px = (1 - s) ** 2 * sx + 2 * (1 - s) * s * cx + s * s * x
        py = (1 - s) ** 2 * sy + 2 * (1 - s) * s * cy + s * s * y
        xdo("mousemove", round(px), round(py))
        if t >= 1.0:
            break
        time.sleep(MOVE_TICK_S)
    pos[:] = [x, y]


def glide(x, y, precision=(3, 2), speed=1.0):
    """
    Move to (x, y) like a person would: duration grows with distance (Fitts's
    law), the path is slightly curved, long moves overshoot a little and get
    corrected, and the final position is not pixel-perfect (+-precision px).
    """
    x += rng.uniform(-precision[0], precision[0])
    y += rng.uniform(-precision[1], precision[1])
    dist = math.hypot(x - pos[0], y - pos[1])
    if dist < 1:
        return

    dur = (0.10 + 0.075 * math.log2(1 + dist / 12)) * rng.uniform(0.9, 1.15) / speed
    bow = rng.uniform(0.04, 0.12) * dist * rng.choice((-1, 1))

    if dist > 120:
        # aim a bit past the target, then a short corrective move back
        over = rng.uniform(4, 9)
        ux, uy = (x - pos[0]) / dist, (y - pos[1]) / dist
        _move(x + ux * over, y + uy * over, dur * 0.85, bow)
        time.sleep(rng.uniform(0.02, 0.05))
        _move(x, y, rng.uniform(0.07, 0.11), 0)
    else:
        _move(x, y, dur, bow)

    # settle before pressing
    time.sleep(rng.uniform(0.03, 0.08))


def click(hold=None):
    xdo("mousedown", 1)
    time.sleep(hold if hold is not None else rng.uniform(0.07, 0.13))
    xdo("mouseup", 1)


def pause(lo, hi):
    time.sleep(rng.uniform(lo, hi))


def cell_xy(step, row):
    return (ROLL_X + KEYS_W + step * CELL_W + CELL_W // 2,
            ROLL_Y + (ROWS - 1 - row) * CELL_H + CELL_H // 2)


def key_xy(row):
    return ROLL_X + 40, ROLL_Y + (ROWS - 1 - row) * CELL_H + CELL_H // 2


def play_key(row, hold):
    glide(*key_xy(row), precision=(6, 2))
    click(hold * rng.uniform(0.9, 1.1))
    pause(0.02, 0.08)


def draw(notes):
    for step, row in notes:
        glide(*cell_xy(step, row))
        click()
        pause(0.04, 0.16)


def set_bpm(bpm):
    button = BPM_DOWN_BUTTON if bpm < START_BPM else BPM_UP_BUTTON
    glide(*button, precision=(4, 4))
    for _ in range(abs(bpm - START_BPM) // BPM_STEP):
        click(rng.uniform(0.06, 0.09))
        pause(0.10, 0.17)


def drift_away(x, y):
    """A lazy move off the grid, not aimed at anything in particular"""
    glide(x, y, precision=(15, 6), speed=0.6)


def main():
    pause(0.7, 0.9)

    # 1. Live play: an arpeggio (starting with C4, see the note at the top),
    #    then a glissando up the whole keyboard
    for row, hold in ((C4, 0.30), (E4, 0.28), (G4, 0.30), (E4, 0.26), (C4, 0.45)):
        play_key(row, hold)
    pause(0.3, 0.45)
    glide(*key_xy(0), precision=(6, 2))
    xdo("mousedown", 1)
    # drag up the keys with a human, slightly uneven speed and a wobbly x
    x0, y0 = pos
    y1 = key_xy(ROWS - 1)[1]
    start, dur = time.monotonic(), rng.uniform(1.0, 1.2)
    while (t := (time.monotonic() - start) / dur) < 1:
        s = min_jerk(t) * 0.7 + t * 0.3
        jump(x0 + 3 * math.sin(t * 7) + rng.uniform(-1, 1), y0 + (y1 - y0) * s)
        time.sleep(MOVE_TICK_S)
    jump(x0, y1)
    pause(0.2, 0.3)
    xdo("mouseup", 1)
    drift_away(150, 250)
    pause(0.5, 0.8)

    # 2. Melody: E E F G | G F E D | C C D E | E D D
    melody = [E4, E4, F4, G4, G4, F4, E4, D4, C4, C4, D4, E4, E4, D4, D4]
    draw(enumerate(melody))

    # a moment to look at it before adding the bass
    drift_away(*cell_xy(9, 6))
    pause(0.5, 0.7)

    # 3. Bass: root and fifth per bar (C | G | C | G)
    draw([(0, C3), (2, G3), (4, G3), (6, D3), (8, C3), (10, G3), (12, G3), (14, B3)])
    pause(0.4, 0.6)

    # 4. Tempo
    bpm = 70
    set_bpm(bpm)
    pause(0.3, 0.5)

    # 5. Play three loops, with the cursor out of the way
    glide(*PLAY_STOP_BUTTON, precision=(10, 4))
    click()
    play_start = time.monotonic()
    pause(0.3, 0.5)
    drift_away(330, 405)
    loops = 3
    loop_s = 16 * 60 / (bpm * 4)

    # 6. Stop right after the last loop has started over (ends on the tonic)
    time.sleep(max(0, play_start + loops * loop_s - 0.55 - time.monotonic()))
    glide(*PLAY_STOP_BUTTON, precision=(10, 4))
    click()
    drift_away(400, 380)
    pause(1.3, 1.6)


if __name__ == "__main__":
    main()

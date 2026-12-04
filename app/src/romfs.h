/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * GUI assets (romfs) compiled into the binary, see scripts/embed_romfs.py.
 */

#ifndef PIANO_ROLL_ROMFS_H
#define PIANO_ROLL_ROMFS_H

/*
 * Makes grvl read the assets from the binary instead of a filesystem. Must be
 * called before anything is loaded; grvl then finds the files by their names
 * only, the directory part of the paths is ignored.
 */
void romfs_register();

#endif /* PIANO_ROLL_ROMFS_H */

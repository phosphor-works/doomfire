<!--
SPDX-FileCopyrightText: 2022-2025 const-void
SPDX-FileCopyrightText: 2026 Phosphor Works Team
SPDX-License-Identifier: GPL-3.0-or-later
-->

# doomfire

The DOOM fire in a terminal, as a load for terminal benchmarks. It is a C port
of [DOOM-fire-zig](https://github.com/const-void/DOOM-fire-zig) by const-void,
which draws the fire of the PlayStation DOOM as Fabien Sanglard describes it in
[How DOOM fire was done](https://fabiensanglard.net/doom_fire_psx/).

The Afterglow benchmark (`tools/bench/terminal_compare.py`) runs it in each
terminal. It needs a C compiler and nothing else: no Zig, no network and no
patch.

```sh
make                 # or: cmake -B build && cmake --build build
./doomfire           # Ctrl+C ends it
DOOMFIRE_SECONDS=15 DOOMFIRE_RESULT=fire.json ./doomfire
```

C17 and POSIX, one source file, no library but libc and libm.

## Environment

| Variable | |
| --- | --- |
| `DOOMFIRE_SECONDS` | Draw for this many seconds, then restore the terminal and end. Without it, the program draws until SIGINT, SIGTERM or SIGHUP. |
| `DOOMFIRE_RESULT` | With `DOOMFIRE_SECONDS`, the JSON file of the run: `{"frames": N, "seconds": S, "cols": C, "rows": R, "bytes_avg": B}` |
| `DOOMFIRE_SEED` | A fixed seed for the random generator, for tests. Else the monotonic clock seeds it. |
| `COLUMNS`, `LINES` | The size when standard output is not a terminal, for a measurement into a file or `/dev/null`. |

## What a frame writes

The program reads the terminal size once at the start. The fire has two rows
of pixels for each terminal row. The bytes are those of DOOM-fire-zig at commit
`eb0631b` with the Zig 0.17 patch of the Afterglow benchmark:

- Start: `ESC[?1049h ESC[?25l ESC[1;1H ESC[48;5;0m ESC[38;5;15m ESC[2J`, then
  `ESC[1;1H ESC[0m ESC[48;5;0m ESC[38;5;15m ESC[2J`.
- Each frame: `ESC[1;1H ESC[48;5;0m ESC[38;5;0m`, then for each terminal row
  each cell as `▀` (U+2580, 3 bytes of UTF-8). The upper pixel is the
  foreground, the lower pixel the background. A cell has `ESC[48;5;Nm` before
  it when its lower color differs from that of the cell before it, and
  `ESC[38;5;Nm` when its upper color differs. The cell before the first cell
  of a frame is the last cell of the frame before it. A `\n` ends each row but
  the last.
- After each frame, a status line: `ESC[38;5;0m` and
  `mem: MIN min / AVG avg / MAX max [ FPS fps ]`, the frame sizes in bytes
  with the last newline, and the frames per second so far.
- End: `ESC[?1049l ESC[?25h \n Complete!\n`. With `DOOMFIRE_SECONDS`, the last
  frame has no status line.

The palette has 26 colors of the 256-color set: 0, 233, 234, 52, 53, 88, 89,
94, 95, 96, 130, 131, 132, 133, 172, 214, 215, 220, 220, 221, 3, 226, 227, 230,
195, 230.

The program builds each frame in one buffer, with the SGR sequences from a
table, and writes it with one `write()`. The status line of a frame goes into
the same `write()` as the next frame. There is no allocation in the frame loop.

## Differences from DOOM-fire-zig

- The random generator is the same: xoshiro256++ with a SplitMix64 seed, the
  `std.Random.DefaultPrng` of Zig, and `intRangeAtMost(u8, 0, 3)` takes the top
  two bits of the low byte of one output. With the same seed, the two programs
  write the same bytes, frame by frame, except for the frames per second in the
  status line. (DOOM-fire-zig keeps its generator in a stack frame that has
  ended. The test build that compared the two put it in a global.)
- DOOM-fire-zig writes each frame and its status line with separate writes,
  and the start sequences with four writes. This program writes each status
  line with the next frame, and the start sequences together. The byte stream
  is the same.
- Without `DOOMFIRE_SECONDS`, DOOM-fire-zig first shows its color tables and
  waits for a key. This program starts the fire at once.
- On SIGINT, SIGTERM and SIGHUP, this program finishes the frame that it
  writes, restores the terminal and ends with the signal. DOOM-fire-zig does
  not restore the terminal.
- When standard output has no size, DOOM-fire-zig ends with status 0. This
  program reads `COLUMNS` and `LINES`, and else ends with status 1.

## Speed

On a Ryzen 9 9950X3D, in 3-second runs:

| Output | Size | doomfire | DOOM-fire-zig |
| --- | --- | --- | --- |
| `/dev/null` | 120x40 | 34,000 fps, 1.6 GB/s | (needs a terminal) |
| `/dev/null` | 240x70 | 14,700 fps, 2.7 GB/s | (needs a terminal) |
| a pty, a Python reader | 120x40 | 5,100 fps, 425 MB/s | 4,100 fps, 345 MB/s |
| a pty, a Python reader | 240x70 | 2,450 fps, 495 MB/s | 1,850 fps, 370 MB/s |

In the pty, the program uses 0.03 ms of user CPU time for each frame of 120x40,
and DOOM-fire-zig 0.08 ms. The kernel's pty and the reader set the rate.

## License

GPL-3.0-or-later, as DOOM-fire-zig. See `LICENSE`.

Copyright 2022-2025 const-void (DOOM-fire-zig).
Copyright 2026 Phosphor Works Team (the C port).

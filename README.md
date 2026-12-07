<!--
SPDX-FileCopyrightText: GARDENA GmbH

SPDX-License-Identifier: GPL-2.0-or-later
-->

# sim3u-flasher

Bit-banged SWD flasher for the Silicon Labs SiM3U167, driven from a Linux
host's GPIO. Built for GARDENA smart gateways (MT7688) and AT91SAM9X5-based
hosts.

## Build

```
make
```

Cross-compile with `CROSS_COMPILE=<prefix>- make`.

## Usage

```
sim3u-flasher --soc NAME --swclk PIN --swdio PIN [options] <firmware.bin>
```

| Option | Effect |
|--------|--------|
| `--soc NAME` | host SoC: `mt7688` or `at91sam9x5` |
| `--swclk PIN` | SWCLK pin, e.g. `PC12` or `36` |
| `--swdio PIN` | SWDIO pin, e.g. `PC11` or `29` |
| `-e` | erase only, do not write |
| `-v` | verify only, do not write |
| `-n` | skip verify after write |
| `-k` | keep CPU halted after done |
| `-d` | debug: dump IDCODE and exit |

`--soc`, `--swclk` and `--swdio` are required. Pins are given as `PC12`,
`pioC12` or as a Linux GPIO number. `-e` and `-v` are mutually exclusive.

## Environment

| Variable | Meaning |
|----------|---------|
| `SWD_DELAY=N` | extra dummy register reads per clock half-period (default 0) |

## Code style

| Target | Effect |
|--------|--------|
| `make format` | reformat the sources in place |
| `make format-check` | fail if anything is misformatted, changing nothing |
| `make lint` | run clang-tidy |
| `make check` | both checks, without writing (this is what CI runs) |

Config is picked up automatically from `.clang-format` and `.clang-tidy`
in this directory.

## Tests

`make test` runs the flasher against a fake SWD target, with no
hardware attached.

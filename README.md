# Anti-Virus for the Datafrog SF3500

A port of **Anti-Virus**, Todd Cope's (T^3 Software, 2006) free take on *Dr. Mario*, to the Datafrog SF3500 running
TreeFrogUI.

**You bring the game's files.** This repository holds only the port. The game's data, music and game logic source are Todd
Cope's and are not in it.

## Install

1. Copy the port to the card so that you have `roms/ports/Anti-Virus.sh` and `roms/ports/antivirus/`.
2. From [the Anti-Virus page](https://www.t3-i.com/scripts/pages/project.php?id=anti-virus), download **Anti-Virus v1.0
   Linux** and, for music, **Anti-Virus Soundtrack (Ogg Vorbis)**.
3. Copy into `roms/ports/antivirus/gamedata/`:

| File | Comes from | |
|---|---|---|
| `antivirus.dat` | `antivirus/` in `anti-virus-1.0-linux.zip` | required |
| `01 - Chill Remix.ogg` | the soundtrack zip | music |
| `02 - Level Complete.ogg` | the soundtrack zip | music |

Without `antivirus.dat` the port says what is missing and exits.

## Playing

Match four or more of one colour, across or down, to clear viruses. Clear them all to finish the level; there are 20.

| Button | In the game | In the menus |
|---|---|---|
| D-pad left/right | move | change the option |
| D-pad down, Y | soft drop | down: next option |
| A, R1 | rotate right | A: choose |
| B, L1 | rotate left | |
| START | pause | play |
| SELECT + START | exit | exit |

The title screen has the original game's options: starting level (1 to 20), speed (easy, medium, hard), visual aid, virus
style and music. They are remembered, as is the best score for each speed (`save.txt` in the port folder).

## Building

Needs the Codescape MIPS toolchain set up as a buildroot host directory (`SF3500_TC`), `curl` and `unzip`.

```sh
./fetch_source.sh    # the game logic, from the original Linux release (or pass the zip you already have)
./build.sh           # -> build/antivirus.mipsel
./package.sh         # -> dist/, to copy into the card's roms/ports/
```

Tests: `tests/run_unit_tests.sh <folder with the two .ogg files>` runs on the build machine; `tests/run_qemu_test.sh` runs
the port under `qemu-mipsel-static` with a stand-in driver and a scripted pad (see the script and `tests/pad-*.txt`).

## How it works

The 2006 release is a plugin for a host program of Todd Cope's that is not available. `src/main.c` takes its place, and
`src/mini_allegro.c` and `src/datafile.c` stand in for the parts of Allegro 4 that the game uses, including reading its
datafile. The game logic (`board.c`, `pill.c`, `game.c`, `animate.c`, `control.c`) is compiled unmodified from the original
download. Video, audio and input go through the device's driver and the front-end's shared memory (`src/sf3500/`); no SDL.

## Credits and licences

- **Anti-Virus**: Todd Cope / T^3 Software. No licence is published with it, so none of it is included here. A binary built
  from this repository contains the compiled game logic.
- The port's own code: MIT, see `LICENSE`.
- `src/sf3500/`: display, audio and input code derived from TreeFrogUI's pico286 SF3000 patch.
- `third_party/stb_vorbis.c`: Sean Barrett, public domain or MIT.
- The datafile and grid font reading follow the formats as implemented in [Allegro 4](https://liballeg.org/) (giftware).

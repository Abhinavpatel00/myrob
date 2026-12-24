# PATCH — Procedural Puzzle Game + Visual Turing-Complete Loom

**PATCH** is a cozy patchwork logic-puzzle game and **fully Turing-complete visual programming loom** built in pure C99 on `mugfx` (Vulkan 1.3 + `fg.h` + `platform.h` + SDF `text.h`) and `mu_lib`.

## Run & Verify

```sh
make run              # X11
make WAYLAND=1 run    # Wayland
make test             # ASan+UBSan: 18 core levels, 59-op VM + TM/BB3/Minsky, solver, 1000-seed gen, mu_save
make syntax           # strict C99/C11 -Wall -Wextra -Werror checks
make shot             # headless screenshot -> build/shot.png
./build/app --shot build/quilt.png --mode quilt
./build/app --shot build/book.png --mode book
./build/app --shot build/modes.png --mode modes
./build/app --shot build/loom.png --mode loom
```

## Features Implemented (from `plan.md`)

- **59 Opcodes** (`src/rules.h/.c`): World/Motion (`MOVE`, `BELT`, `SPIKE`, `GOAL`, `DOOR`, `CACHE`, `WAIT`, `SWAP`, `PUSH`, `PULL`, `ROTATE`, `PORTAL`, `PHASE`, `LAUNCH`, `CLONE`, `BURN`, `TOGGLE`, `FREEZE`), Control Flow (`SKIP`, `TWICE`, `NOP`, `JMP`, `IF`, `IFNOT`, `JZ`, `JNZ`, `LOOP`, `ENDLOOP`, `CALL`, `RET`, `HALT`, `LABEL`), ALU (`SET`, `INC`, `DEC`, `ADD`, `SUB`, `CMP`, `AND`, `OR`, `XOR`, `NOT`, `SHL`, `SHR`, `COPY`, `RAND`, `MUL`, `DIVMOD`), Memory/I/O (`READ`, `WRITE`, `TL`, `TR`, `PEEK`, `POKE`, `PUSH R`, `POP R`, `SENSE`, `OUT`, `IN`).
- **8 Condition Tags + Flags**: `IF PLATE`, `IF OPEN`, `IF BOX`, `IF ZERO`, `ONCE`, `AFTER`, `WHILE`, composable `NOT` and `SEALED`.
- **33 Tile Kinds** (`src/board.h/.c`) backed by 128-bit bitboards (`12×8` max): core tiles, portals, ice, one-way gates, springs, keys/locks, toggle spikes/doors, breakable crates, sticky jam, output lamps, input switches, tape markers, spark fuses, timed doors.
- **Turing-Complete VM** (`src/vm.h/.c`): registers `R0`–`R7`, `Z/N/C` flags, 256-cell fabric tape, room memory array, 16-frame call stack, 32-slot data stack, nested loops, breakpoints, event trace log, deterministic `mu_pcg32` RNG, and unbounded **Theory mode** backed by `mu_bignum` (proven with `Fib(100)`, Binary-Inc TM, Unary→Binary TM, 3-state Busy Beaver, Minsky Multiply & Collatz!).
- **8 Puzzle Families** (`src/puzzles.h/.c`): Route, Program, Computation/I/O, Logic/Circuit (exhaustive truth table), Debug, Optimize, Multi-room Quilt, Sandbox ("The Loom"), plus shareable `PATCH-XXXX-XXXX` seed codes and program export/import.
- **Solver & 1,000-Seed Generator** (`src/solver.h/.c`, `src/gen.h/.c`): route BFS using `mu_swiss_map` + `mu_frame_arena` (zero per-node `malloc`), bounded program synthesizer, 3-tier free hints (Nudge / Insight / Reveal), Endless Quilt, Daily Pattern (`mu_daily_seed.h`), Remix mutators, Challenge Gauntlets, and background prefetch thread.
- **10 Biome Chapters & Persistence** (`src/chapters.h/.c`, `src/progress.h/.c`): 10 Handmade Plush Cosmos palettes, Okabe-Ito colorblind mode (`mu_color.h`), Pip mascot with 6 unlockable outfits, Logic Garden blooms, achievements, versioned CRC32C atomic save/load (`mu_save.h`), and forgiving daily streaks (`mu_retention.h`).
- **Adaptive Cozy Audio** (`src/sfx.h/.c`): runtime-loaded ALSA multi-voice synth with marimba/kalimba opcode blips, foley for portals/springs/keys/burn/toggle, and 3-layer adaptive pentatonic background music per biome.

## Controls

- `WASD` / Arrows — Move Pip
- Drag / Click patches — Swap, reorder, or open Patch Config popover
- `Tab` + `Q`/`E` — Keyboard reorder; `O`/`G`/`P`/`V`/`X`/`J` — Configure selected patch
- `Z` / `Backspace` Undo · `Y` Redo · `R` Reset · `H` Cycle 3-tier Hint
- `F1`–`F7` or Top-Bar Tabs — `PLAY`, `QUILT`, `BOOK`, `MODES`, `LOOM`, `EDIT`, `OPTS`
- `M` Toggle audio · `1`–`9`, `0` Load level · `Esc` Quit

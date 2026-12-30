# Native at the edges

A port whose game code still drives a register-level model of the board is mostly an emulator. The plan for each edge
(the board model stays as the reference build, and a check runs both side by side every frame):

- **Video: done** (port/gpu.cpp, port/shaders/list.frag). VRAM is a texture on the GPU and the software blitter
  draws nothing. The game's interface to the screen was already a list (uploads of pictures into VRAM, draws of
  rectangles from VRAM with a flip, a tint and one of 64 blends, a move of the screen's window), so the list is the
  native interface: the blitter's parser hands each draw on with its clipping done (`NativeList`), and the time the
  board's blitter would have taken stays modelled, because the games wait on it and their slowdown depends on it.
  - A draw blends with what is under it, in order, so the draws are not rasterized one by one. The CPU bins a run of
    draws into 16 x 16 pixel tiles over the area they cover; one pass draws that area, and for each pixel the shader
    walks its tile's draws in the game's order, doing the board's own 5-bit integer sums on the pixel as it goes.
    That is exact, keeps overlap and order, needs no reading of the target being drawn, and works on every SDL_GPU
    backend. A pass reads VRAM as it was before it, so a draw that reads what an earlier one wrote goes in a later
    pass: each draw takes the earliest pass that allows (`Gpu::Schedule`, by cells of 16 x 16), so a frame has as many
    passes as its longest chain of such reads, not as many as the times the list turns to them (most games 1 or 2). A
    pass over small areas is drawn into a texture of their size and copied into VRAM: a phone's tile-based GPU goes over
    every tile of a pass's target, and VRAM's 8192 x 4096 for each of Muchi Muchi Pork's passes held a Pixel 9 to 42-58
    frames a second (then 60).
  - **Places apart.** Pork makes its zoomed pictures (and Deathsmiles those of its choice screens and scene changes) in
    the same few places of VRAM, one after another: each waited for the place, not for anything drawn there. A draw that
    covers all that is under it and would wait only for its place is given another, in rows under VRAM's own in the same
    textures, and the draws after it read it there; what is still kept at the end of the list is copied to its place in
    VRAM. In Pork's stage 1, 12,000 frames: 117 passes a frame on average before the slowdown and 171 in it (505 at most),
    now 11 and 14 (102). A Mali-G925 phone fell to 31-51 frames a second there, waiting on the GPU, on top of the board's
    own slowdown, which is the same as it was, frame for frame. `SPELUNK_GPU_NO_ROOM=1`: without it.
  - The screen is drawn straight from VRAM at the scroll position, turned and scaled by the shader.
  - Save states bring VRAM back from the GPU and send it again; run-ahead keeps the areas written in a second
    texture and copies them back.
  - **The check** (`tools/check_video.sh`, `--check-video`): the software blitter run beside the GPU, the screen
    compared every frame and all of VRAM at the end. All five games: 0 pixels differ over 7000 frames each (boot,
    attract, a stage). `--software` shows the software blitter's picture through SDL's renderer.
  - To come on top of it: a sharper or smoother scaling shader as a choice, the hit boxes and readouts drawn by the
    GPU, and (later) taking the draws from the game's own sprite routines instead of the list in RAM.
- **Video on Cave's 68000 board: done** (port/gpu68k.cpp, port/shaders/sprites68k.*, compose68k.frag). The board's
  interface to the screen is a sprite list, tile layers with their registers, and a palette, so those are what the
  video model hands on (`NativeFrame68k`, machine/cave_video.h), at the moments the board uses them: the sprites as
  the chip latches its list at the vertical blank's interrupt (read from the list on the CPU as the chip reads it:
  its order, its time limit, the screen's flips), the layers and the palette as the picture is made 90 microseconds
  later.
  - The sprites are drawn as quads in the list's order into a 16-bit buffer of the chip's kind: where two overlap the
    GPU writes the later last, as the chip does. Each pixel finds the sprite's pixel that lands on it with the
    chip's own steps (256ths of a pixel apart: its zoom), the last of them that is not 0.
  - One pass then makes the picture: for each pixel the layers' tiles (each layer's scroll, line scroll and row
    select, flips), the frontmost by priority, the sprite buffer's pixel over it unless the tile's priority is
    above, the colour from the palette.
  - The GPU keeps nothing of a frame but its picture, so save states, run-ahead and the training tools need nothing
    of it put back: the board is put back and its picture drawn again.
  - **The check**: `--check-video` (and tools/check_video.sh) runs the software model beside it and compares the
    pictures every frame: DoDonPachi, 0 pixels differ over 7,000 frames (boot, attract, stage 1, up to 473 sprites)
    and over 8,000 begun at stage 4 with run-ahead and the readouts on. Zoomed sprites (none in DoDonPachi) and
    flipped screens are drawn by the same steps: their start in 256ths of a pixel, as the software model places them;
    tools/check_video.sh on all seven 68000 games, 7,000 frames each, every frame equal.
  - Both boards' renderers share port/gpu_base.*: the device, the window, presenting with the overlay, the menu's
    picture, window shots.
- **Loading.** The games read the NAND a page at a time through the CPU's DMA and unpack into RAM. The loader's
  routines are taken at their entry and served from the player's file directly.
- **Sound.** The game's calls into its sound code (start this sequence, stop, volume) are taken at the game's own
  routines and mixed natively; the YMZ770 model stays as the reference.
- **Input and saves.** The port read at the game's input routine; the EEPROM (settings, scores) and the NAND's
  written blocks kept in the player's data folder as plain files.
- **The CV1000's code: all translated in play.** The SH-3 code is translated from recordings of the blocks the games
  ran (tools/translate.sh); what no recording had was left to the block interpreter. Two things were missed:
  - The boot code in the program flash (U4) that copies the program into RAM (about 756,000 runs of one block, the
    0.7% of the check's run): the recorder and the dispatcher took only RAM. Blocks in the flash are now recorded and
    translated too (runtime/dispatch.cpp: `SH3::IsFlash`, looked at once against the flash, which never changes).
  - The later stages, the attract's demos of them, continues, game over, name entry, two players and the test menu:
    the recordings were of a coin, Start and stage 1 (the 2026-11-10 additions) or of one long run. `tools/explore.sh`
    runs the game on its translated code in all those ways side by side (`--auto` made-up play, and through the
    training facts with the headless runner's new `--features`: a game begun at each stage, out of harm with bombs
    held, then on through the stages after it), recording only what the interpreter still had to run (and four
    steps of what it leads to), then translates and builds. `MEASURE=1 tools/explore.sh ROMS 40000` gives the share
    still interpreted over a run of made-up play out of harm (a seed no recording used) and over the check's run.
  - What it did (2026-11-11; blocks interpreted over 40,000 frames of made-up play out of harm, seed 99, which no
    recording used; the check's run, 6,000 frames: about 83,000 before in each game, the boot copy, 0 after in all 14):

    | Game | Before | After | | Game | Before | After |
    |---|---|---|---|---|---|---|
    | akatana | 1,071,199 (0.05%) | 2,940 | | futaribl | 25,522,086 (1.5%) | 9,705 |
    | ddpdfk | 3,264,698 (0.2%) | 8,447 | | ibara | 4,499,856 (0.2%) | 5,081 |
    | ddpsdoj | 50,468,493 (2.5%) | 1,800 | | ibarablk | 460,836 (0.03%) | 966 |
    | deathsml | 75,091,891 (5.2%) | 0 | | mmpork | 572,610 (0.03%) | 160 |
    | dfkbl | 97,978,642 (5.2%) | 1,716 | | mushisam | 2,098,332 (0.2%) | 2,471 |
    | dsmbl | 82,739,016 (5.6%) | 0 | | pinkswts | 307,539 (0.01%) | 17 |
    | espgal2 | 25,190,666 (1.3%) | 166 | | futari15 | 57,293,702 (4.1%) | 70 |

    Every one under one block in 100,000 (of 1.1 to 2.3 billion). What is left is code no run has reached yet (a mode
    or ship a run did not pick, Futari Black Label's needed a third round): another `AGAIN=N tools/explore.sh ROMS
    40000 1` finds it.
  - The five sets added after it had not been measured, and four of them had one recording of a coin and stage 1. Explored on
    2026-12-30, blocks interpreted in the same long run: ddpdfk10 3, futari10 2, futariblj 29, matsuri15 0, pinkswtssc 1,044, of 1.4
    to 3.8 billion. All 19 were measured again then: at most 0.001%, none in the check's run, and each the same as on the
    interpreter, with the slowdown worked out and without.
  - A translation made before 2026-12-22 has not the board's timing as it is now, and the oldest have none, so they do not keep the
    board's speed. `tools/check_gen.sh` names such a game; `GAME=... STATIC=4 FOUND=1 tools/translate.sh ROMS 0` makes it again.
  - **The SH-2 games** (Psikyo's boards and Kaneko's; their one CPU) are translated the same way, but had been recorded only over a
    few runs and never measured. `tools/explore.sh` does them too now (2026-12-30; 20,000 frames of seed 99's play before,
    40,000 after; "check" is the check's run):

    | Game | Before | Before, check | After | After, check |
    |---|---|---|---|---|
    | s1945ii | 2.9% | 44.8% | 0 | 2 blocks |
    | s1945iii | 23.2% | 74.1% | 0 | 114 (0.0003%) |
    | dragnblz | 89.0% | 83.2% | 0 | 3 |
    | gunbird2 | 0.9% | 0.01% | 1 block | 5 |
    | soldivid | 0.2% | 0 | 0 | 0 |
    | sbomber | 1.4% | 0.0001% | 0 | 0 |
    | cyvern | 1.6% | 0.2% | 60 blocks | 1 |
    | sengekis | 0.6% | 0.06% | 0 | 0 |

    Before: the recordings there were (Cyvern and Sengeki Striker: one of 9,000 frames, theirs being lost). Each game is the same as
    on the interpreter over the check's 6,000 frames, with the slowdown worked out and without.
  - The interpreter stays for what is new (code loaded over other code differs from what was recorded) and as the
    reference: `tools/check.sh` compares the two every frame.
- **The PGM's Z80: translated** (tools/z80/recompz80.py and z80.py, from cps2recomp; runtime/recomp_z80.cpp,
  runtime/native_z80.h). The sound driver is not in a ROM: the 68000 copies it into the Z80's 64 KB of RAM at boot.
  `tools/translatez80.sh` runs the game, takes the Z80's RAM once the driver is there (work/<id>/z80.bin), and
  translates everything fixed jumps reach from the reset, 38h, the NMI's 66h and the places runs saw it reach by
  computed jumps (work/<id>/entries_z80.txt; returns from interrupts are not noted: they go back to any instruction).
  - The translation keeps the bytes it was made from, and the board counts, at every write into the Z80's RAM (the
    Z80's own and the 68000's), how many of those bytes the RAM does not hold (`Z80::codeDiffers`; counted afresh at
    a reset and a loaded state). Translated code runs only while that is 0, and stops after the instruction whose
    write made it more: another driver is simply interpreted.
  - It does exactly what the interpreter does, cycle for cycle, so the default needs no reference mode of its own:
    the time is looked at after every instruction (the board runs the Z80 256 cycles at a go), and translated code
    goes back to the run loop (which takes interrupts as `Z80::Step` does) after each instruction that can change
    whether one is taken: EI, the returns, HALT, and IN/OUT (the ICS2115 raises and drops its interrupt as it is
    read and written). `--z80 interpreter` in the headless runner runs the interpreter alone.
  - **The check** (`tools/checkz80.sh`): a run on the interpreter and one on translated code give the same hash of
    the board after every frame (with the Z80's RAM and registers) and the same sound, sample for sample. All four
    games, 7,000 frames of their recipes; DoDonPachi Dai-Ou-Jou and Ketsui also 20,000 frames of made-up play.
  - **Every instruction is a place the code can be entered at** (`--every`). The board runs the Z80 in short slices, and a slice ends
    at any instruction: while the code could only be entered at a block's start, the interpreter went on to the next one (8.4% of
    Battle Garegga's cycles). It makes a game's test program 2.5 to 6% larger and changes nothing in its speed. IN, OUT and the
    block I/O are translated too, and leave for the run loop after them. The time the Z80 takes to accept an interrupt, with no instruction in it, is counted apart. Under 0.12% of the cycles were interpreted with it, in all 21
    games with a Z80 of their own set (6,000 frames of made-up play each), and each is equal to the interpreter.
  - **The program there before the game's.** DoDonPachi II's Z80 runs the BIOS's for 5 to 13 seconds: a second set of code (`kZ80Before`),
    made from the RAM at frame 60 where game.cfg has a `z80_driver_frame`. The one the RAM holds is the one that runs.
  - **Mazinger Z's and Air Gallet's Z80** (docs/CAVE68K.md) run the same way. Their drivers are in a ROM: 16 KB that
    are always there and the rest a 16 KB bank at a time. `tools/translatez80.sh` translates the 16 KB (`--limit
    4000`: all the code is there, the banks hold the music), from the Z80's 64 KB as it sees them; code in a bank
    would be left to the interpreter, but no game on any board was seen to run any. Mazinger Z 2,251 instructions in 69 routines, Air Gallet 1,547 in 39;
    `tools/checkz80.sh`: both equal to the interpreter over 7,000 frames of their recipes, every frame's hash and the
    sound sample for sample.
- **The 68000's last stretch before each interrupt: translated** where that is sure to change nothing (tools/m68k/recomp.py `surely`,
  runtime/recomp68k.cpp `Tables::Sure`). An interrupt is taken after a given instruction (docs/SLOWDOWN.md), and translated code looks at
  the time only where a block starts, so the interpreter did the 2,048 cycles before each one (8,192 on the PGM): 1 to 4% of a game.
  - The translator notes the most time each block can take and all it reads and writes. In the stretch a block runs translated if it
    must end before the interrupt and touches nothing but work RAM and the program: translated code reaches those without the board, so
    nothing in it can hold the CPU or move an interrupt's line.
  - Any other block there is done an instruction at a time, and so are the last few instructions before an interrupt and the rest of
    the block it came back to: each is translated by itself too (`M68K::OneKnown`). What an instruction does is written once, for the
    interpreter and for this (machine/m68k_execute.h): the interpreter takes its words from the bus, the translated one has them as
    constants, and the compiler leaves what that one instruction does. So its clocks, the time of each access and the point where it
    looks at the interrupt lines are the interpreter's own.
  - Only the instructions a game was seen at there are made this way, with the rest of their blocks (2,764 of Gunfront's 65,609): the
    runs that look for places to translate from note them in work/<id>/entries.txt, with 80000000 added. One met later is interpreted.
  - `tests/m68k_native_test.sh` runs 3,100 forms of instruction both ways from made-up registers and memory, and compares all
    the CPU holds after them and every access with its time (no game needed; CI runs it).
  - Mazinger Z runs code in its second ROM too (D00000; docs/CAVE68K.md). The program the headless runner writes has that ROM at its
    place after zeros, and the translator takes it from there by the places runs reached; no guesses are made in it.
  - In the check, a computed jump ends the block: one to a place in the middle of another block, met there for the first time, was
    taken for a difference (Bakraid).
  - Blocks are cut to about 200 cycles for it (`--cut`), which makes the code about 2% larger.
  - The check build (`tools/check68k.sh`) does the same blocks beside the interpreter and stops if one takes longer than was said,
    passes the interrupt, or reaches anything but work RAM and the program.
- **The same as the interpreter at every frame, not only at every block.** A block that runs on past a point where the board brings
  something up to date can see it a few instructions early or late. So a board stops the CPU exactly wherever that can matter: at an
  interrupt known in advance, at one due soon after (docs/SETA.md), and while a sound CPU may be about to raise one (docs/TOAPLAN2.md).
  A write that can raise an interrupt while it lasts ends its block (game.cfg's `block_ends`).
- **The V30 of Seibu's boards: translated** (tools/v30/recompv30.py and v30.py; runtime/recomp_v30.cpp, runtime/native_v30.h).
  `tools/translatev30.sh` takes the program from the player's set, runs the game to find what only computed jumps lead to
  (work/<id>/entries_v30.txt), and translates everything fixed jumps reach from there; the tables of a switch are read.
  - **The clocks are the interpreter's.** An instruction's operands and its clocks (machine/v30_times.h) are constants in the
    translated code; the queue, the bus, the flags and the ALU are the same functions the interpreter calls
    (machine/v30_core.h). So its bytes are taken, and its reads and writes made, on the clocks they were.
  - **It can be entered and left at every instruction.** The time is looked at after each, so Raiden's two CPUs stay in step
    access by access, and an interrupt comes between the same two instructions. A repeated string instruction stopped part of
    the way is gone on with as in the interpreter.
  - It runs only for the program it was made from (a checksum), in the segment and the bank it was made for. A bank changed
    makes it leave after that instruction.
  - A game's hooks need no new translation: the stretch of code around one is left to the interpreter, which looks for hooks.
  - The interpreter also has PREPARE with a level, the packed decimal strings, the bit fields, BOUND, LOCK and the coprocessor's
    codes, and code in RAM.
  - **The checks.** `tests/v30_native_test.sh` needs no game: every form of instruction from made-up registers, memory and
    queues, 264,000 runs, translated beside interpreted, with the same registers, queue, clocks and accesses. `tools/checkv30.sh`
    plays a game both ways: the same hash every frame, the same sound and the same state at the end, and the share of each CPU's
    instructions that ran translated, which fails under 99.5%.
  - The sound Z80 of these boards is translated by the same script, with `--every` (it can be entered at every
    instruction: it is run in short slices).
- **The V25 of Toaplan's boards: translated** (tools/v25/recompv25.py, runtime/native_v25.h, runtime/recomp_v25.cpp), by
  `tools/translatev25.sh`, in the same way as the V30.
  - **What an instruction does is written once**, in the interpreter (machine/v25_core.h). The translated code is that text made with
    the instruction's bytes as constants. The translator only knows how long an instruction is and where it goes on to.
  - The scrambled opcodes (V-Five, FixEight, Dogyuun) are put through the chip's table as the code is made.
  - The program is in the RAM the 68000 fills, not in a ROM. The code carries the bytes it was made from and runs only while the RAM
    holds just those: each write to one of them, by either CPU, is looked at.
  - Interrupts, the timers and a register bank switch come between the same two instructions: the time is looked at after each, and
    whatever touches the chip's registers, the interrupts' flag or the PS ends the run there.
  - The code that was in that RAM before the game's program (a short one as the board starts, in V-Five and FixEight) is a second set,
    made from the bytes noted as it ran.
  - The interpreter also has LOCK, the two instructions that change the secure mode, and the trap flag's steps.
  - **The checks.** `tests/v25_native_test.sh` needs no game: every form of instruction from made-up registers, memory, timers and
    interrupts, 659,000 runs, translated beside interpreted. `tools/checkv25.sh` plays a game both ways, as `tools/checkv30.sh` does.
- **The ARM7 in DoDonPachi II's IGS027A: translated** (tools/arm/recomparm.py, runtime/native_arm.h, runtime/recomp_arm.cpp), by
  `tools/translatearm.sh`, in the same way as the V30.
  - What an instruction does is written once, in the interpreter (machine/arm7_core.h). The translated code is that text made with
    the instruction as a constant. The translator only knows where an instruction goes on to.
  - The cartridge's ROM is read through a table the ARM fills as it starts. The code carries the bytes it was made from, each ROM's
    apart, and a ROM's code runs only while it reads as those.
  - The time is looked at after every instruction, and a branch backwards is looked at for a loop that only waits, as the interpreter
    does (docs/PGM.md): the waits are counted alike.
  - **The checks.** `tests/arm_native_test.sh` needs no game: every form of instruction, ARM and Thumb, from made-up registers of
    every mode, memory and interrupt lines, translated beside interpreted. `tools/checkarm.sh` plays the game both ways, as
    `tools/checkv30.sh` does.
- **The V60 and the ST010 of Seta's SSV board: translated** (tools/v60/recompv60.py and v60.py, runtime/native_v60.h,
  runtime/recomp_v60.cpp; tools/upd96050/recompdsp.py, runtime/native_dsp.h, runtime/recomp_dsp.cpp), by `tools/translatev60.sh`, in the
  same way as the V30.
  - The V60's tables of routines (`jsr [table[r1]]`, or an address loaded from a table a little before `jsr [r2]`) are read as far
    as they hold places of code, and what looks like a routine's address among the constants and in any table is followed too
    (tools/routine_guesses.py; a wrong guess only makes code that never runs). From the reset address alone that finds all of Storm Blade's
    code that made-up play had reached and 97% of Twin Eagle II's. The rest is found by running the game (work/<id>/entries_v60.txt). The ST010's program needs only its first address.
  - The operands' addressing modes and an instruction's length are worked out when the code is made. The values and the flags are the
    interpreter's (third_party/v60), its two oddities with them: MULUX widens its first operand with the sign, and one way of writing
    through an indexed pointer does not scale the index.
  - The interpreter also has the V60's tasks, traps, I/O space, strings, bit fields, decimal and floating-point instructions.
  - **The checks.** `tests/v60_native_test.sh` and `tests/dsp_native_test.sh` need no game: every form of the V60's instructions, 720,000
    runs, and 390,000 of made-up ST010 code, translated beside interpreted. `tools/checkv60.sh` plays a game both ways, as
    `tools/checkv30.sh` does.
- **The 386 of Seibu's SPI board: translated** (tools/i386/recompi386.py and i386.py, runtime/native_i386.h, runtime/recomp_i386.cpp), by
  `tools/translatei386.sh`, in the same way as the V30.
  - The code is made for a 386 in protected mode with flat segments from 0 on, as these games set it up. With any other the interpreter
    runs. An access past a segment's end, which the chip refuses with a fault, is simply made.
  - The switches' tables are read, and routines are looked for among the constants and in tables, as in the V60's program. The rest is found
    by running the game (work/<id>/entries_i386.txt).
  - The program's checksum leaves out its last four bytes, the region, which a setting changes: one translation plays all of them.
  - The sound Z80's program is what the 386 sends it, and is translated by the same script.
  - **The checks.** `tests/i386_native_test.sh` needs no game: every form of instruction, translated beside interpreted.
    `tools/checki386.sh` plays a game both ways, as `tools/checkv30.sh` does.
  - Raiden Fighters, Raiden Fighters 2, Raiden Fighters Jet and both versions of Viper Phase 1 (2026-12-29): 99.97% or more of the 386's
    instructions translated, in attract, in 30,000 frames of made-up play and from three later stages each, and each run equal to the
    interpreter: every frame, the sound, and the state at the end. The three Raiden Fighters games also run a routine from work RAM
    (36F80, 100 bytes), which is translated too.

# Pink Sweets: Ibara Sorekara: progress

Set: MAME's `pinkswts` (2006/04/06 MASTER VER....), CV1000-B. See games/mushisam/PROGRESS.md for the board's state, which is shared.

## State

Added 2026-11-10: boots, attract, a game started and played by a script, with free play (the credits byte is in
src/pinkswts.h). Code translated from one recording of the first stage; later stages run partly interpreted until they are
recorded too.

## Training

The practice point with replay, rewind, fast forward and the input display every game has (docs/TRAINING.md). Out of harm, ships that never run out, start at stage, straight to the boss (src/pinkswts.h: Ibara's script engine). Out of harm held at 59 (was 164, which kept a lost ship from coming back). Added 2026-11-12: hit boxes (the ship's, the bullets', the bodies': read at the entry of the collision pass's first test, 0x0C076AE0, from its own lists; the owners' flags 0x80000000/0x40000000 turn the boxes' offsets) and, standing for the bombs, the Rose Cracker kept charged (the game has no bombs: its gauge, record +0x286, full at 128, is held there and every press of the shot releases one). Button 2 is not a bomb (it only marks the record; the game is a 2-button game, A+B for speed). See src/pinkswts.h.

## Japhei Label

Added 2026-12-22 (src/japhei.cpp, the Game page's Japhei Label, off unless chosen): Japhei's arrangement, from the source of
their own port, as hooks. Theirs: what it changes, the numbers, most of the places, the counter and the title's lettering. Changed
here: the pieces are counted where an item is taken (the routine of its kind, given the player); Japhei's port counts them
at 0x0C0820B0, which is an item gone off the screen, and takes the player from 0x0C3AE11C, which is the attract show's
flag. The attract show is left as it is, and the bombs are kept in the board's own memory (0x0C04E000, unused), so
rewind, run-ahead and online play have them. The numbers Japhei's port lets a player change are its defaults here.

Checked: off, 12,000 frames of made-up play by two are the same as before it; on, interpreted and translated code agree,
and tools/check_tools.sh and tools/check_online.sh (60 ms, 2% lost) pass with it on.

## Not checked by a person

Everything: nobody has played it or listened to it.

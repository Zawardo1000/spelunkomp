// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Pink Sweets: Ibara Sorekara: where things are in the game's memory, with what each was found from.
#pragma once

#include <cstdint>

namespace spelunk::pinkswts {

// The credits (a byte; found as the one byte of RAM that counts three coins in: 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x0C4164B0u;
// The main loop's wait for the next frame (where the CPU is at the end of every frame)
constexpr uint32_t kIdleLoop = 0x0C05176Au;

// Ibara's engine (games/ibara/src/ibara.h says what each is); its places found 2026-11-11 by the same routines' code.

// --- Player 1's record (0x2B8 bytes; found by RAM dumps as a ship idles and is lost, then the code using them) ---
constexpr uint32_t kShipRecord = 0x0C49C5DCu;
constexpr uint32_t kShips = 0x0C49C857u; // the ships left (a byte, record +0x27B)
// Out of harm while flown, the frames counted to 60 while lost (a byte, record +0x28F): held at 59, both at once
// (Ibara's kSafeFrames; the first finding held it at a value the count to 60 never meets, so a ship lost at that moment
// never came back)
constexpr uint32_t kSafeFrames = 0x0C49C86Bu;
constexpr uint32_t kSafeFramesHeld = 59;
// The game has no bombs: its Rose Cracker (released by the shot button while its gauge is full, the gauge filling while
// the ship does not shoot) stands for them. The gauge is a byte (record +0x286), full at 128: the shot's routine
// (0x0C07AA00) releases a Rose Cracker (0x0C0984B0) when the shot is pressed with it at exactly 128. Found 2026-11-12
// from the shot's code; tried: held at 128, every tap of the shot releases one ("Bomber!")
constexpr uint32_t kRoseCracker = 0x0C49C862u;
constexpr uint32_t kRoseCrackerFull = 128;

// --- The game's script (as Ibara's: found 2026-11-11 from the stage's writers) ---
// Command 2's routine begins a stage: kScript then points at its argument, the stage script's number (it goes to
// 0x0C3B64A6). A real game's script is a list of these commands (six bytes each), the stage scripts in the order
// 1, 6, 2, 3, 4, 5, 7; kFirstStage is where the first one's argument is. The attract show's demonstration plays a stage without it
// (seven stages: begun at the 2nd to 7th they are Ocean, Ruins, Waterway, Desert, Clouds and Hall, as the game
// names them)
constexpr uint32_t kBeginStage = 0x0C0798B0u;
constexpr uint32_t kScript = 0x0C4ABEDCu;
constexpr uint32_t kFirstStage = 0x0C13102Au;
constexpr int kBeginStageSize = 6;
// Where a real game's script is while a stage plays (a long: just past that stage's "begin stage", its argument at
// kFirstStage + 6 * the stage; 0 through the attract show and between games; found 2026-12-22 by RAM dumps, as Muchi
// Muchi Pork's)
constexpr uint32_t kScriptPlace = 0x0C5C00F0u;
// The sound chip's sequences a boss comes on to: 22 as it arrives and 23 its theme in stages 1, 2 and 6, 24 and 25 in stages 3 to 5 (found by listing the
// sequences started through a game played with the ship out of harm; each stage has its own pair besides, from 0/1)
constexpr int kBossTunes[] = {22, 23, 24, 25};

// --- What hits the ship (found 2026-11-12 from the collision pass, 0x0C070AFC: its tests of the ship against the
// enemies' bodies, 0x0C076AE0, and the bullets, 0x0C076E50; read by their code, not from Ibara's, whose differ) ---
// Every box is a half-size about a point: four 32-bit words (16.16), across (with flags in its top four bits) and up,
// then where it is from its owner's position; a list of them ends with a word 0. A box hits another when they overlap:
// |x - x'| < w + w', |y - y'| < h + h'. An owner's flags (the top two bits of a word of its own) turn its boxes: 0x80000000
// the offset across is taken away, 0x40000000 the one up (both: both).
// Positions are 16.16: x across the board, y down it in a field wider than the screen, shown from kCamera on (16.16;
// the word Ibara's ship setup clears first, 0x0C063460, as Ibara's clears its camera).
constexpr uint32_t kCamera = 0x0C5BFF8Cu;
// The ship's boxes: the table at kShipBoxes by the record's +8 (32 bytes an entry; its word at +4 a table by +12, 16
// bytes an entry, whose first word is a table by +16, 8 bytes an entry: the owner's flags, then the list); its position
// at record +24, +28. A box with flag 0x20000000 is the graze box (a bullet there scores); the others are the ship's hit
// box. The ship is tested against the bodies while record +0 has 0x08000000 (one player a frame, by the frame's low
// bit), against the bullets while it has 0x04000000
constexpr uint32_t kShipBoxes = 0x0C107F0Cu;
constexpr uint32_t kRecordSize = 0x2B8;
// Touch movement 1:1 (as Ibara's: ibara.h; found 2026-12-21 from the stick's routines, 0x0C07A470 to the right and
// 0x0C07A530 to the left, the camera's writers, and those up and down): the ship's place is record +24 (up) and +28
// (across in the field), 16.16, its lean (1 to 9; 0 as it flies in, 0x10 on as it is hit, 0x20 lost) +12. Its up is
// kept within 24 to 296; its across, and the camera with it, as Ibara's: the same edges and the same two points
constexpr uint32_t kShipLean = kShipRecord + 12;
// A byte that is 1 while the attract show's How to Play steers the ship itself (0 in a game; the ship's code reads it,
// 0x0C07EBB0: found by comparing RAM across the How to Play against play)
constexpr uint32_t kHowToPlay = 0x0C3B298Cu;
constexpr float kShipUp[2] = {24.0f, 296.0f}, kOnScreen[2] = {16.0f, 224.0f};
constexpr int32_t kLeftmost[2] = {368 << 16, 352 << 16}, kRightmost[2] = {656 << 16, 432 << 16}; // (the ship's across, the camera)
constexpr int32_t kCameraEdges[2] = {352 << 16, 432 << 16};
// Once a frame, both players' ships having taken their steps, each of which moves the camera, and before they are drawn:
// the players' part, 0x0C07ADF0, has returned
constexpr uint32_t kBothMoved = 0x0C071FB2u;
// The bullets: a list of pointers from the word at kBulletsFrom up to the word at kBulletsTo, made for the pass; a
// bullet is tested while its +0 has 0x00800000; its box list at +32, its flags at +36, its position at +48, +52
constexpr uint32_t kBulletsFrom = 0x0C106BF8u, kBulletsTo = 0x0C5C178Cu;
// The enemies whose bodies are tested: a list of 8-byte entries (the enemy's address at +4) from the word at
// kEnemiesFrom up to the word at kEnemiesTo, tested while +0 has 0x00800000 and the byte at +0xC4 is not below the one
// at +0xC6; its box list at +28, its flags at +32, its position at +44, +48 (every box of an enemy takes the ship)
constexpr uint32_t kEnemiesFrom = 0x0C106BF4u, kEnemiesTo = 0x0C5C3790u;
// The pass's first test (the bodies'): the boxes are read as it is entered, as the game tests them
constexpr uint32_t kHitTest = 0x0C076AE0u;

// --- What the shots hit (found 2026-11-12 from the two tests the pass makes before kHitTest: 0x0C075BA0, the shots,
// and 0x0C076150, the other shots; each tests every box of a shot against every box of each enemy of the bodies' list
// whose +0 has kShootable, with the same byte test as the bodies') ---
// An enemy the shots hurt whose body never hits the ship has kShootable and not 0x00800000: a ground one
constexpr uint32_t kShootable = 0x00200000u;
// A shot: a record of kShotSize bytes, tested while +0 has 0x08000000; its boxes from the table at kShotBoxes by +4
// (32 bytes an entry; its word at +4 a table by +8, 16 bytes an entry, whose first word is a table by +12, 8 bytes an
// entry: the owner's flags, then the list), as the ship's; its position at +20, +24
constexpr uint32_t kShotBoxes = 0x0C10816Cu;
constexpr uint32_t kShotSize = 0x84;
// The shots: each player's (while the word at kShotsOn + 2 * player is not 0; all while the word at kShotsAll is not
// 0) from kShots + player * kShotsApart, so many as the word at kShotCount says
constexpr uint32_t kShotsAll = 0x0C49C2C2u, kShotsOn = 0x0C42379Au;
constexpr uint32_t kShots = 0x0C4A3ACCu, kShotsApart = 0x4200, kShotCount = 0x0C3AD0E0u;
// The other shots: the set (bank) chosen by the word at kOtherBank (32 bits) plus one, its low bit; tested while the
// word at kOtherOn + 2 * bank is not 0: so many groups as the word at kOtherGroups, each so many shots as the word at
// kOtherCount, from kOther + bank * 0xC60 + group * 0x420
constexpr uint32_t kOtherBank = 0x0C3B0F24u, kOtherOn = 0x0C4240B6u, kOtherGroups = 0x0C4240BAu, kOtherCount = 0x0C3B298Eu;
constexpr uint32_t kOther = 0x0C3B108Cu, kOtherBankApart = 0xC60, kOtherGroupApart = 0x420;

// --- What the gadgets read (port/gadgets.h). From Olifante's MAME layout for the game (v0.9, linked from
// epozzobon.it/re), checked 2026-11-27 against RAM dumps here at frames 3,500 and 5,000 of a game: the score 38,100 as
// the picture showed it, the rank, the zan counter, the drop and the medal all moving as play went on ---
// Player 1's score (a long), and player 1's record (its first long's top bit set while a player flies it)
constexpr uint32_t kScore1 = 0x0C49C874u, kPlayer1 = 0x0C49C5DCu;
// The rank (a long, counted DOWN as it rises: the layout shows 1 - rank / 0x1000000; 19% to 20% over those frames)
constexpr uint32_t kRank = 0x0C453AB0u;
// The zan counter (the layout's: the word at kZan less the word at kZanLess; 78 then 132)
constexpr uint32_t kZan = 0x0C4A3AB6u, kZanLess = 0x0C3AE102u;
// The next drop (a byte: its place in the game's round of eight, bullet, rose, double, rose, triple, rose, option,
// rose); the shot and option power-ups dropped (bytes)
constexpr uint32_t kNextDrop = 0x0C4240A4u, kShotsDropped = 0x0C5C16F8u, kOptionsDropped = 0x0C5C16F9u;
// The next medal's worth (a byte: 0 to 8 for 100 to 900, 9 to 18 for 1,000 to 10,000)
constexpr uint32_t kNextMedal = 0x0C5C0162u;
// The enemies (256 records of 204 bytes): a long of flags (top bit: in use; 0x4000: not hittable), its kind (a long at
// +4), its part (+8), its life (a word at +68), its phase (a byte at +184). The bosses' kinds and the part whose life
// counts are the layout's table (game.cpp's BossLife)
constexpr uint32_t kEnemies = 0x0C416968u;
constexpr int kEnemyCount = 256, kEnemySize = 204, kEnemyKind = 4, kEnemyPart = 8, kEnemyLife = 68, kEnemyPhase = 184;

// --- What the Japhei Label changes (japhei.cpp). The rank's, the damage's, the carriers', the Rose Cracker's, the
// ship's and the title's places are Japhei's, from their own port; each a routine's entry or a place a jump goes to,
// where a hook can be. Read again here 2026-12-22 in the program as it is in RAM ---
//
// Raises the rank by R4 (takes it from kRank, which counts down); kRank's value at the easiest setting
constexpr uint32_t kRaiseRank = 0x0C0781A0u, kRankEasiest = 0x00F80000u;
// Hurts an enemy: R7 the damage (a signed word)
constexpr uint32_t kHurtEnemy = 0x0C084F10u;
// The item maker's test for an extend: the Zan counter (kZan less kZanLess) over kExtendZan goes on to kExtendDue (the
// rank's part of the test), else to kNoExtend, the counter in R2
constexpr uint32_t kExtendDue = 0x0C082ADEu, kNoExtend = 0x0C082AF0u, kExtendZan = 2500;
// An item carrier shot down (0x0C086BC0), back from its number from 0 to 5 (R0): 4 and 5 leave no item
constexpr uint32_t kCarrierRoll = 0x0C086BF6u;
// An item taken by the player in R4, a routine for each kind (a table of 32 bytes a kind at 0x0C1087F4, its word at
// +16; kind 3, 0x0C084700, is the extend). (0x0C082060, whose end at 0x0C0820B0 Japhei's port took for this, is an
// item gone off the screen: it is what puts the medals back to 100)
constexpr uint32_t kTakeShot = 0x0C082C60u, kTakeOption = 0x0C083060u, kTakeMedal = 0x0C082F10u,
                   kTakeRose = 0x0C0847B0u;
// A player (R9) given a new game's ships, or a continue's; not the attract show's
constexpr uint32_t kPlayerBegins = 0x0C07F7F0u;
// A ship lost and counted, by the player in R8
constexpr uint32_t kShipLost = 0x0C07EB90u;
// The ship hit; the ship's update, each frame; and what releases a Rose Cracker: the player in R4
constexpr uint32_t kShipHit = 0x0C080DD0u, kShipUpdate = 0x0C080BA0u, kFireRoseCracker = 0x0C0984B0u;
// Bits of a player's record's first long: a ship in play; and that ship hit and falling (180 frames, then it is
// counted)
constexpr uint32_t kInPlay = 0x40000000u, kFalling = 0x20000000u;
// Bytes that are not 0 while the attract show's demonstration plays, and while the choice of ship shows one flying
constexpr uint32_t kAttract = 0x0C3AE11Cu, kShow = 0x0C3B298Cu;
// What is on the screen (bytes): 09 11 here and 07 five on, the title
constexpr uint32_t kScreen = 0x0C453606u;
// Memory the game leaves alone (from 0x0C04A000 to 0x0C051000: only the boot's clearing writes there, in made-up play
// by two players, the attract show and the test menu): where the bombs are kept
constexpr uint32_t kJaphei = 0x0C04E000u;

} // namespace spelunk::pinkswts

// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// DoDonPachi Dai-Ou-Jou Black Label (ddpdojblk): what is where in its memory, with how each was found.
// (Found 2026-11-11. Black Label runs from the B half of the program, 200000 on: its code is Dai-Ou-Jou's (ddpdoj.h,
// where each place is described) moved by about 100000, and its work RAM partly moved; each place below was found
// by the same code in this half, and checked by RAM dumps of headless runs: ships lost, a bomb used, a run with the
// safe time held through three stages.)
#pragma once

#include <cstdint>

namespace spelunk::ddpdojblk {

// The credits, a byte of work RAM (found 2026-11-11: three coins, the byte that went 0, 1, 2, 3)
constexpr uint32_t kCredits = 0x80395A;

// --- A game's beginning (Dai-Ou-Jou's 15B892, 15E88E) ---
// A real game is begun at 25CA78 by making the game's task (kind 0x0A) and putting its stage, 0, in its word at +4
// (25CA82); here, just after, a0 is the task. (The attract show's demonstration makes its task at 25C5E2, from a table
// of its own; 25CEA2 is a third way in, not taken by a game begun with player 1's Start.)
constexpr uint32_t kNewGame = 0x25CA88;
constexpr int kTaskStage = 4;
// The routine that sets the stage being played (d0): at a game's beginning and at each stage's start after a boss
constexpr uint32_t kSetStage = 0x25FD0C;
constexpr uint32_t kStage = 0x813092; // the stage, from 0 (a word)

// While a stage's boss is on (a word: 0 through the stage and its mid-bosses; set from its warning to the stage's
// end; bits 3 and 4 of the high byte set as the boss is beaten, 242958)
constexpr uint32_t kBossOn = 0x8130F8;
// The boss's health, read through the pointer the boss script publishes (0x81B62A, a long: 0x813842 while a boss is
// on, 0 after): the main HP at 0x813842 (a long; full 0x16C00 in stage 0, -1 as a signed long when the phase ends) and
// its two part HP longs at 0x813846 / 0x81384A (initial new 0xA000, old 0x9000; -1 when gone). The pointer is checked
// before the HP, as later tasks reuse the record at 0x813842. (Found 2026-11-26; the main HP verified in stage 0.)
constexpr uint32_t kBossHp = 0x813842, kBossHpPart1 = 0x813846, kBossHpPart2 = 0x81384A;
constexpr uint32_t kBossHpPointer = 0x81B62A;

// What the game is doing (a word, found 2026-11-27 by RAM logs of a whole round: the boot, the title, a ship chosen, a
// game played to its end, the continue, the logos and the attract show): 0x0A while a stage is played, 9 as a ship is
// chosen and for a frame at a ship lost, 0 on the title, the logos and the continue. The attract show's demonstration
// plays as a game does (0x0A), with its inputs read from a table whose place is kept here (a long, set at 25C5D6: not 0
// only then). The enemies' records a demonstration or a game leaves are not cleared until the next begins
constexpr uint32_t kMode = 0x80E3CA;
constexpr int kModePlayed = 0x0A;
constexpr uint32_t kDemoInputs = 0x812E98;
// The select screen's choices (verified on the screen and in RAM, old and new): ship type raw 0 = TYPE-A, 2 =
// TYPE-B; doll (shot type) raw 2 = Shotia, 4 = Leinyan, 6 = Exy; 0xFF while player 2 is not in the game. Player 1's
// words at 813084 / 813088, player 2's at 813086 / 81308A
constexpr uint32_t kShipType1 = 0x813084, kShipType2 = 0x813086, kDollType1 = 0x813088, kDollType2 = 0x81308A;

// --- Player 1's record ---
// The ships left besides the one flown (the low byte of the word at 8130BE: 2 for a new game, 0xFF while no game is
// played)
constexpr uint32_t kShips = 0x8130BF;
// The bombs left, and what they are filled to at a new ship (bytes)
constexpr uint32_t kBombs = 0x81040A;
constexpr uint32_t kBombStock = 0x81040B;
// The ship's record (player 2's at 810448): flown while its first word is negative. The byte at +0x3E is the frames
// left out of harm (0xF0 as a ship comes back, 2493F2; counted down at 249536; 0xFF held at a bomb, 242938)
constexpr uint32_t kShip1 = 0x8103E6, kShip2 = 0x810448;
constexpr uint32_t kSafeFrames = kShip1 + 0x3E;

// --- What hits the ship (the game's own test: 244D62 for a ship at a4; Dai-Ou-Jou's 1440A2) ---
// As in Dai-Ou-Jou: positions in 64ths of the board's pixels, a record's position at +2 and +4 and its box about it
// (+0x12 left, +0x10 right, +0x16 up, +0x14 down; both ends in it)
constexpr int kX = 2, kY = 4, kBoxRight = 0x10, kBoxLeft = 0x12, kBoxDown = 0x14, kBoxUp = 0x16;
// Where the game's steering takes player 1's ship (the middle of its box, in the board's pixels: across its 448, down
// its 224): measured with the finger followed to each corner, 2026-12-19
constexpr float kShipAcross[2] = {31.0f, 403.0f}, kShipDown[2] = {12.0f, 212.0f};
// The bullets (2459D0): records of 0x40 bytes, each a point that hits when inside the ship's box and its first byte
// has none of the bits 0x51; 70 tested, more while the words from 81B414 are set in turn: 110, 160, 190, 210
constexpr uint32_t kBullets = 0x817F8C;
constexpr int kBulletSize = 0x40;
constexpr uint32_t kMoreBullets = 0x81B414;
constexpr int kBulletCounts[5] = {70, 110, 160, 190, 210};
// The enemies whose bodies hit the ship (244E5C): records of 0x20 bytes; as many tested as the words at 815E9E and
// 815EA0 add up to; one hits when its first word has bit 0 and the boxes meet (moved by 0x2800, left edge below 0xF800)
constexpr uint32_t kEnemies = 0x81459C;
constexpr int kEnemySize = 0x20;
constexpr uint32_t kEnemyCount1 = 0x815E9E, kEnemyCount2 = 0x815EA0;

// --- What the player's shots hurt (the same routine after the ship's test, 244EE0 on; Dai-Ou-Jou's 144220) ---
// As in Dai-Ou-Jou (ddpdoj.h, where each is described): the enemies in two groups, 100 from kEnemies, then the
// ground's 50 from here; a shot hurts those with bit 13 (0x2000); those without bit 0 are drawn as the ground's
constexpr uint32_t kGroundEnemies = 0x81521C;
constexpr int kAirSlots = 100, kGroundSlots = 50;
constexpr int kShootable = 0x2000;
constexpr int kAirMoved = 0x2800, kAirOnScreen = 0x9700, kGroundMoved = 0x1800, kGroundOnScreen = 0x8800;
// The shots (a0 at 28B6B8): 36 records of 0x30 bytes for each player, their boxes as Dai-Ou-Jou's
constexpr uint32_t kShots1 = 0x810572, kShots2 = 0x810C32;
constexpr int kShotSlots = 36, kShotSize = 0x30;
constexpr int kShotRight = 0x10, kShotWidth = 0x12, kShotDown = 0x14, kShotHalfHeight = 0x16, kShotPower = 0x18;
// The laser's three records (a2, a3 the aura, a1 the beam at 28B6B8), tested while the ship's byte at +0x3F is not 0
constexpr uint32_t kLaserOther1 = 0x811802, kLaserOther2 = 0x811E02;
constexpr uint32_t kLaserAura1 = 0x811892, kLaserAura2 = 0x811E92;
constexpr uint32_t kLaser1 = 0x811EF2, kLaser2 = 0x811F12;
constexpr int kShipLaserOn = 0x3F;
constexpr int kLaserLength = 6, kLaserDown = 8, kLaserUp = 0xA, kLaserEnd = 0x10;
// Per-hit laser damage (words): the beam's current damage at +0x0E (its base at +0x1C; new default 0x96 = 150, old
// 0x94 = 148), the aura's at +0x18, and the third "other" record's at +0x18. The three passes can hit the same enemy
// in one frame. Verified by the damage writes 2454EE (beam), 245300 (aura) and 245250 (other) (old aura 1449F2)
constexpr int kLaserBeamDamage = 0x0E, kLaserBeamBase = 0x1C, kLaserAuraDamage = 0x18, kLaserOtherDamage = 0x18;

// The hidden bees (found 2026-11-26: the laser held on one from a player's save, 2767E6 run with a6 the bee): an
// enemy's record each (in kEnemies' 100, or the ground's), put there by the stage as the scroll comes to it, its
// picture (the long at +0xA) the bee's, 1BCA80 (1BCA34 while it flickers under the laser). Its position as an enemy's.
// The laser's hit lets the bee go (27F92A: into ten records of 0x2C bytes from 817DC6) and clears the record
constexpr int kPicture = 0xA;
constexpr uint32_t kBeePicture = 0x1BCA80, kBeePictureLit = 0x1BCA34;

// --- Player 1's scoring (found 2026-11-26 from headless runs' RAM logs, each against the picture: the hit counter
// read off the screen frame by frame, the hyper items picked up and used; the code that caps the gauge at 2875E2) ---
// The chain: the hits now, in BCD (a word: 0x24 for 24 hits), counted up a kill at a time and set to 0 as the next
// chain begins; and its gauge, a word counted down a frame at a time from 0x38 (a kill with the shot refills it to the
// top; with the laser, part way), the chain broken at 0
constexpr uint32_t kChain = 0x81B5DA;
constexpr uint32_t kChainGauge = 0x81B5C0;
constexpr int kChainGaugeFull = 0x38;
// The most hits in one chain this game (BCD, a word)
constexpr uint32_t kChainBest = 0x81B632;
// Player 1's score (a long word in BCD, in tens: 0x00041624 for 416,240; found 2026-11-27 by the score shown, and
// counting up with it)
constexpr uint32_t kScore1 = 0x81B440;
// Player 2's score, and the total-score peak before the HIT reset (long words in BCD, in tens as kScore1: the larger
// of the two players' scores, rising only, equal to player 1's in a one-player game; not player 2's score's copy)
constexpr uint32_t kScore2 = 0x81B444, kScoreBest = 0x81B448;
// The hyper gauge (a word): filled by kills, chains and bees, a hyper item let go when it reaches kHyperFull (the
// game holds it there, 287686, and sets it to 0 as the item comes)
constexpr uint32_t kHyperGauge = 0x81B64A;
constexpr int kHyperFull = 0x95F;
// The hyper items held (a byte, up to 5; all used at once by the bomb button)
constexpr uint32_t kHyperStock = 0x81B65D;
// The hyper rank (a word): raised by each hyper's level as it begins, and cut to a quarter when a ship is lost (the
// loss's routine, 24A006). It speeds the enemies' bullets
constexpr uint32_t kHyperRank = 0x81B646;
// What the ranks make of the enemies' fire (found 2026-11-27 in the code that works them out each frame, and its
// numbers watched through a hyper): the game rank (a word, 2608D2), the stage's own start (a table's byte for the
// difficulty) and one more each 256 frames played, and while a hyper is on the hyper rank 16 times over; 240 at most
// (255 in a hyper), set outright in the second loop. The bullets' speed (a word, 252BD0): from a table by the higher
// of the players' hyper ranks (a quarter of it while no hyper is on), and more at some bosses; 8 at most (15 in the
// second loop)
constexpr uint32_t kGameRank = 0x81309E, kBulletSpeed = 0x812950;
// A byte that is 1 while a hyper is on
constexpr uint32_t kHyperOn = 0x81B659;
// The level of the hyper on now (a byte: the items used for it; 0 again as it ends)
constexpr uint32_t kHyperLevel = 0x81B655;
// Time Remain: the time the hyper has left (a word, from kHyperFull down to 0)
constexpr uint32_t kHyperLeft = 0x81B642;

// The bees taken in this stage (a word: the bee's routine, 27FBF4, counts it up and gives the tenth its bonus; a
// stage's start and a ship lost, 27F898, set it to 0, so ten means ten without a ship lost), and the stages whose
// ten were all taken, four for each (a word: 27FC0C; the bee's value is read from a table by it)
constexpr uint32_t kBees = 0x817F80;
constexpr uint32_t kBeeStages = 0x817F82;
// The drop pools the hidden bees go into (records of 0x2C bytes; the word at +0x00 has bit 15 active, bit 12 eaten by
// player 1, bit 11 eaten by player 2, bit 7 held back from dispatch): pool A at 8171BE (70 slots, both versions) and
// pool B at 817DC6 (10 slots, new only; old always 0)
constexpr uint32_t kDropPoolA = 0x8171BE, kDropPoolB = 0x817DC6;
constexpr int kDropPoolASlots = 70, kDropPoolBSlots = 10, kDropSize = 0x2C;
constexpr int kDropActive = 0x8000, kDropEatenP1 = 0x1000, kDropEatenP2 = 0x0800, kDropNoDispatch = 0x0080;
// The second-loop test at the end of the first loop (2901E0..2902C0; old 18ECEA..18ED8E is the same): it runs only
// while kLoop2Scene is not 3, kLoop2Lock is 0 and kLoop2Gate is 0, and tests one side: player 1 while kShipsP1 (the word
// at 8130BE; 0xFFFF while no one plays as player 1) is not negative, else player 2. It writes 1 to kLoop2Flag1 /
// kLoop2Flag2 when continued == 0 and (shipsLost == 0 or bombsUsed == 0) (29029C), and carries (goes on to the second
// loop) when continued == 0 and (kBeeStages >= 12 or shipsLost <= 2 or bombsUsed <= 3) (2902A0/2A8/2B0). Old also
// reloads the bombs from the table at 2551FA on success; new does not. Player 1's counters here, player 2's after them
constexpr uint32_t kShipsLost = 0x812938, kShipsLost2 = 0x81293A, kBombsUsed = 0x812940, kBombsUsed2 = 0x812942;
constexpr uint32_t kContinued = 0x81B49A, kContinued2 = 0x81B49E, kShipsP1 = 0x8130BE;
constexpr uint32_t kLoop2Scene = 0x813090, kLoop2Lock = 0x813098, kLoop2Gate = 0x80393A;
constexpr uint32_t kLoop2Flag1 = 0x812948, kLoop2Flag2 = 0x81294A;
constexpr int kLoop2BeeStagesMin = 12, kLoop2ShipsLostMax = 2, kLoop2BombsUsedMax = 3;

// A word negative while player 1's ship is flown (its stage is set before the ship is chosen: Begin at the stage
// presses the shot on until it is)
constexpr uint32_t kShipFlown = 0x8103E6;
} // namespace spelunk::ddpdojblk

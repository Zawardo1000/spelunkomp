// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Battle Garegga (bgaregga, Raizing / Eighting, 1996): what is where in its memory, with how each was found.
// (Found 2026-12-16 by RAM dumps of headless runs, the interpreter's watch on the bytes that changed, and the code
// that reads each.)
#pragma once

#include <cstdint>

namespace spelunk::bgaregga {

// The credits, a byte of work RAM (found 2026-12-15: three coins at the title, the byte that went 1, 2, 3; 10CA33
// follows it)
constexpr uint32_t kCredits = 0x1000AC;

// --- Each player's record (0xF8 bytes: player 1's at 101598, player 2's at 101690; 0034C6 clears both) ---
constexpr uint32_t kPlayer1 = 0x101598, kPlayer2 = 0x101690;
// The bombs (two counts, 029494 spends them): full bombs in stock at +0xEA (0 to 4) and the gauge at +0xEC, the
// pieces of one more (0 to 40, 0x28: drawn as the strip of ticks under the picture, 0094E0). A new game has none in
// stock and the gauge at 20 (00101E). A bomb fires one from stock unless the gauge is full or the stock empty; then it
// fires the gauge as it is, its pieces the bomb's strength, and empties it. A bomb item fills the gauge a piece at a
// time, and a full gauge goes into the stock (028FDE). The byte after each count (+0xEB, +0xED) is set when it changes,
// for the strip and the stock's picture to be drawn again
constexpr uint32_t kBombStock = kPlayer1 + 0xEA, kBombStockDrawn = kPlayer1 + 0xEB;
constexpr uint32_t kBombGauge = kPlayer1 + 0xEC, kBombGaugeDrawn = kPlayer1 + 0xED;
constexpr int kBombStockMost = 4, kBombGaugeFull = 0x28;
// The ships in stock besides the one flown (+0xEE: set from the board's Lives setting at a new game, 000F90; a ship
// lost takes one, 028DD4, unless there are 6 or more, the setting's Infinite; at 0 the next ship lost ends the game,
// 028E20)
constexpr uint32_t kShips = kPlayer1 + 0xEE;
// The score, a long in points (+0xD4: found 2026-12-21, the long of a game played that held the score shown; 0 from
// a new game, and kept through the continue offer)
constexpr uint32_t kScore = kPlayer1 + 0xD4;
// The frames the ship is still out of harm for (+0xF0: 0xF0 as a new ship comes in, 000EA2, less one a frame, 028A1E;
// 0xFF from a hit until the next ship, not counted). The hit test passes the ship by while it is not 0 (028ECC); while
// it counts, its bit 1 picks the ship's look, the blink (028A34: 0 the ship's own). Found: the record's bytes read
// every five frames through a ship lost
constexpr uint32_t kSafeFrames = kPlayer1 + 0xF0;
constexpr uint8_t kSafeHit = 0xFF;

// --- The stages ---
// The game is run by a script of its own (each command a word, 00E6F8 reads them: the script's place kept in RAM,
// kMainScript, a5 while a command runs), one script from the first stage to the last. Each stage begins with command
// 0824 and the stage's number (a word: 1 to 7): its handler (00EA18, entered with a5 at the number) loads the stage's
// map (00DA76; its number kept in kMap) and goes on from there, to the stage's tune (command 0858), its enemies and its
// boss. A stage's start a little later (command at 00ED60) adds one to kStage, the stage being played (1 for the
// first; 0x8F in the attract show's demonstration), and shows its number and name. Found: a long game played with the
// board's Lives at Infinite, the two bytes read every 200 frames; the commands by the script's bytes at each a5 there
constexpr uint32_t kMapCommand = 0x00EA18, kStageStart = 0x00ED60, kMainScript = 0x10A6BC;
constexpr uint32_t kStage = 0x10A6B3, kMap = 0x10A6B4;
// The game's mode (Harder, Extended, Special, Direct: the codes entered at the title), a byte before kStage
constexpr uint32_t kMode = 0x10A6B2;
constexpr int kStages = 7;
// Where each stage's command 0824 is in the script (its handler is entered with a5 2 past it)
constexpr uint32_t kStageScript[kStages] = {0x0533DE, 0x053EB6, 0x05484E, 0x0559E2, 0x055E06, 0x0575DC, 0x059CD8};

// --- The hidden ships (Gain, Chitta, Miyamoto and Bornnam, from Mahou Daisakusen) ---
// The title's code (a coin in, then up, up, down, down, left, right, left, right, A, B, C) is matched as Start is
// pressed (00F850: the last inputs, 10008E, against the code at 0100EE), and leaves this byte 0xFF; the title clears
// it (00F79A). The select screen alone reads it (0519EA, 051A92): the second row of ships. Found 2026-12-17: RAM on
// the select screen with the code entered and without
constexpr uint32_t kHiddenShips = 0x10A6A7;

// --- The rank ---
// A long, lower as the game gets harder (found 2026-12-17: the long that fell every frame of a game, faster with the
// shot held, and came back up as a ship was lost). Each new game starts it at kRankEasiest (0xF00000 at power on;
// 00F070 takes it nearer the floor after each game played, the board getting harder from one to the next); play pushes
// it down (005430: kept between the two), never below kRankFloor (set from 10C9C6 at a new game, 000C0C: 0x200000 on a
// new board). Bullets' speeds are made from its high word (00BBBA)
constexpr uint32_t kRank = 0x10C9D2, kRankFloor = 0x10C9DA, kRankEasiest = 0xF00000;

// --- The items' cycle ---
// Some enemies, destroyed, count kItemKills (their ends call 02C43A: 02E6DC, 02E712, 02E748, 02C614); each fifth leaves an item and
// starts the count again. Which item is the cycle's: kItemNext is moved on one (02C47C) and the item is kItemCycle's
// byte there, the table's first again at its end (0xFF). The items by their codes, as the ship picks them up (028F0E):
// 0 a piece of shot power (028F30), 2 a whole level of it (02904E), 8 an option (0290E8), 0x0A a medal (029254, its
// worth in 109CB8); the cycle is 0, A, 0, A, 8 four times, then 0, A, 0, A, 2. Both counts are cleared at power on only
// (000C6E), so a game goes on from the last game's place. Found 2026-12-17: the bytes that moved as items came out of
// a stage played through, the code that reads them
constexpr uint32_t kItemKills = 0x109CB4, kItemNext = 0x109CB5, kItemCycle = 0x02C4B0;
constexpr int kItemKillsEach = 5, kItemCycleMost = 32;

// --- The music ---
// The tune asked for last (002D12 sends a tune's number to the Z80 and keeps it here). A stage's boss is on while
// its tune plays: 0x0A, or 0x0B for the bosses of stages 3, 5 and 6 (a stage's own tune is its number plus 2, 0xF2 the
// music faded). Found: the byte read every 200 frames through a long game, the stages' bosses on the pictures
constexpr uint32_t kTune = 0x10A690;
constexpr uint8_t kBossTune = 0x0A, kBigBossTune = 0x0B;

// --- What hits what (the game's own tests, 00B28C: each frame half of them, by the frame count's low bit) ---
// Positions are words in 128ths of a pixel: "along" up the stage (0 at the picture's bottom; the board's picture,
// before it is turned, has it from its left) and "across" it (from the left, as the cabinet's player sees it). The
// field is wider than the picture: the view's place across it is kView (the second scroll layer's, 0x1000C8 is
// taken from the across positions before an object is drawn, 004B08), so an object's pixel across the picture is
// (across - view) / 128.
// A box is four words: its half size along, its centre's offset along from the object's position, its half size
// across, its offset across. Two boxes meet when their centres are less than the sum of their half sizes apart on
// both (a compare as unsigned: 00B3D4).
constexpr uint32_t kView = 0x1000C8;
// The ship (player 1's record): its position along at +0x2C and across at +0x7E; its box, found by two indexes into
// tables (+0xA: a long, the table; +0x14 and +0x16: the indexes, its look's), as 00B784 finds it
constexpr int kShipAlong = 0x2C, kShipAcross = 0x7E, kShipBoxes = 0x0A, kShipLook1 = 0x14, kShipLook2 = 0x16;

// --- Touch movement 1:1 ---
// The ship's task (029582) runs by the word at +0x14: 0 to 8 the ship flown, its lean (028814 steps it; 4 level), then
// its own steering (02962C: 028890 across, 028982 along); 0x0E as its special weapon goes off, steered by the same two and
// not leaned (029666); 0x0C as a new ship flies in by itself, 0x12 as one is lost.
// Along, the stick steps the position by the word at +0xD0 and keeps it within 0x800 to 0x8E00 (028982). Across it
// steps it by the word at +0xD2 and the view with it the same way by that times 0x50 / 0x130 (kept within 0 to 0x2800),
// keeping the ship within 0x400 to 0x7380 of the view (028890: the view is not moved so far that the other player's
// ship would leave the picture). The player's is in a stage: kStage 1 on (0 through the choice of ship, the attract show's
// too, which flies a ship in player 1's record; 0x8F through its demonstration)
constexpr int kShipFlownMost = 8, kShipSpecial = 0x0E;
constexpr int kAlongSpeed = 0xD0, kAcrossSpeed = 0xD2;
constexpr int kEdgesAlong[2] = {0x800, 0x8E00}, kEdgesInView[2] = {0x400, 0x7380};
constexpr int32_t kViewEdges[2] = {0, 0x2800};
// The view's whole pixels, which the sprites are drawn less (0039EC). The game sets it once the ships have taken their steps
// and been drawn (0036CC), so a ship is drawn with the frame before's
constexpr uint32_t kViewDrawn = 0x1000CC;
// Once both players' ships have taken their steps (0036A6), just before kViewDrawn is set
constexpr uint32_t kBothMoved = 0x0036BA;
constexpr int kWholePixels = 0xFF80;
constexpr int kViewSpeedTimes = 0x50, kViewSpeedOver = 0x130;
constexpr uint8_t kStageDemonstration = 0x80;
// The enemies: 0x70-byte records from 1047C8, as many as kEnemyCount says, plus one. Flags in their first byte: bit 3
// hits the ship (00B7B4), bit 1 is hurt by the shots (00B3AC; bit 0 by the bomb, 00B544); the second byte's bit 6
// takes it out of the tests, and so does +0x24 below +0x6C. Their boxes are a chain at +0x1A (a long: boxes of five
// words, the fifth's place the next box's, the chain ending where a half size along is 0), at the position +0x2A
// along and +0x2C across
constexpr uint32_t kEnemies = 0x1047C8, kEnemyCount = 0x101594;
constexpr int kEnemySize = 0x70, kBoxes = 0x1A, kEnemyAlong = 0x2A, kEnemyAcross = 0x2C;
constexpr int kEnemyShown = 0x24, kEnemyFrom = 0x6C;
constexpr uint8_t kHitsShip = 0x08, kShotsHurt = 0x02, kNotTested = 0x40;
// The enemies' bullets: 0x3C-byte records from 106AC8, kBulletCount of them plus one; bit 3 of the first byte while
// one hits the ship (00B89A); one box at +0x1A, the position as an enemy's (bit 0: the bomb clears it, 00B6C0)
constexpr uint32_t kBullets = 0x106AC8, kBulletCount = 0x101596;
constexpr int kBulletSize = 0x3C;
// The bullets' sprites (the "Bullet colour" feature: machine/gp9001.h's bulletTiles), known by their first tile: the
// colour line is no help, shared with sparks and medals and moved for some enemies. A bullet's record has at +0x06 (a
// long) its set of pictures: word offsets from the set to its tables (the first offset also the end of the list), each
// table word offsets from itself to the sprites of a picture's frames, 0 at its end; and at +0x0E the sprite drawn now
// (its attributes, bit 15 set, then its tile: 0E0432 holds 800E 4748). Found 2026-12-17: every bullet's set through
// runs of all seven stages (3,634 bullets), all five sets' 217 sprites drawn from the ROM and looked at: needles, darts,
// orbs and fireballs, small rockets. The big missiles of some enemies are in those enemies' own sets: kMissileTables
constexpr uint32_t kBulletSets[] = {0x0DFC9A, 0x0E1C5A, 0x0E29EA, 0x0E377A, 0x0E450A};
// The missiles, in the sets of the enemies that fire them, with their pictures: only the tables of each a missile was
// seen drawn from (+0x0A: 32 frames, its directions, and its smoke and flame) in runs of every stage and every boss
// (the first stage's boss's at 0D5032)
constexpr uint32_t kMissileTables[] = {0x0C1400, 0x0C1442, 0x0C1484, 0x0C14C6, 0x0C1508, 0x0C154A, 0x0C158C,
                                       0x0C73BE, 0x0C7400, 0x0C7442, 0x0C7484, 0x0C74C6, 0x0C7508, 0x0C754A,
                                       0x0C86CA, 0x0C870C, 0x0CEBF0, 0x0CEC32, 0x0D5032, 0x0D5074};
// Player 1's shots (00B2B8: kShotCount of them plus one, 0x34 bytes each from 1018C8) and its options' (00B30A: from
// 101F48, kOptionCount groups plus one, 0xD0 bytes apart, of kOptionShots shots plus one, 0x34 bytes each): bit 3 of
// the first byte while one is in flight; one box at +0x1A, the position +0x26 along and +0x28 across (00B378). Found:
// the records read with the shot held. (Player 1's bomb is the 0x2E-byte records from 1025C8, 00B4A8, not drawn)
constexpr uint32_t kShots = 0x1018C8, kShotCount = 0x10CA3A, kOptions = 0x101F48, kOptionCount = 0x10CA38, kOptionShots = 0x10CA3C;
constexpr int kShotSize = 0x34, kOptionGroup = 0xD0, kShotAlong = 0x26, kShotAcross = 0x28;
constexpr uint8_t kShotOn = 0x08;

} // namespace spelunk::bgaregga

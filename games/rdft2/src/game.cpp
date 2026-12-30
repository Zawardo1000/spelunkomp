// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden Fighters 2: its places and its stages, for what the Raiden Fighters games share (runtime/raiden_fighters.h).
#include "../../../runtime/raiden_fighters.h"
#include "rdft2.h"

namespace spelunk {

namespace {
using namespace rdft2;

constexpr fighters::Places kPlaces{
    .flags = kFlags,
    .newGame = kNewGame,
    .collisions = kCollisions,
    .following = kFollowing,
    .cameraWent = kCameraWent,
    .shipFlying = kShipFlying,
    .shipSteered = kShipSteered,
    .groupCounts = kGroupCounts,
    .groupLists = kGroupLists,
    .groups = 11,
    .scroll = kScroll,
    .cameraEdges = {kCameraEdges[0], kCameraEdges[1]},
    .attractStep = kAttractStep,
    .music = kMusic,
    .player1 = kPlayer1,
    .playerSize = kPlayerSize,
    .state = kStateOffset,
    .ships = kShipsOffset,
    .bombs = kBombsOffset,
    .shipObject = kShipObjectOffset,
    .score = kScoreOffset,
    .stick = kStickOffset,
    .stunned = kStunnedOffset,
    .charge = kChargeOffset,
    .bossMusic = [](uint8_t music) { return music == kBossMusic1 || music == kBossMusic2; },
    // (some ships fly in group 11, not 2: the code just before kShipFlying picks it by the ship's kind)
    .shipGroup = [](const Board &board, uint32_t record) -> uint8_t { return board.ram[record + kShipKindOffset] == 8 ? 11 : 2; },
};

// At kNewGame the stage is chosen from where it will be played in the order: the stage's place and the loop are put as
// the game itself would have them, and the stage's number as the next stage's code makes it from them
bool ToStage(Board &board, int stage) {
    const int index = stage % kStagesPerLoop, loop = stage / kStagesPerLoop;
    const uint32_t row = board.ram[kChoice] & 7;
    board.ram[kStageIndex] = static_cast<uint8_t>(index);
    board.ram[kLoop] = static_cast<uint8_t>(loop);
    board.ram[kStageId] = board.program[kStageOrder - 0x200000 + row * 8 + static_cast<uint32_t>(index)];
    return true;
}
int StageNow(const Board &board) {
    const int stage = board.ram[kStageIndex], loop = board.ram[kLoop];
    return stage < kStagesPerLoop && loop < 2 ? loop * kStagesPerLoop + stage : -1;
}

} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        std::vector<std::string> stages;
        for (int loop = 1; loop <= 2; loop++) {
            for (int stage = 1; stage <= kStagesPerLoop; stage++) {
                stages.push_back(loop == 1 ? "Stage " + std::to_string(stage) : "2nd loop, stage " + std::to_string(stage));
            }
        }
        return fighters::MakeGame<kPlaces>(std::move(stages), ToStage, StageNow);
    }();
    return game;
}

} // namespace spelunk

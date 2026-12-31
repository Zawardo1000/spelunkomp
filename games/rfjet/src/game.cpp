// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
// Raiden Fighters Jet: its places and its stages, for what the Raiden Fighters games share (runtime/raiden_fighters.h).
#include "../../../runtime/raiden_fighters.h"
#include "rfjet.h"

namespace spelunk {

namespace {
using namespace rfjet;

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
    .bossMusic = [](uint8_t music) { return music == kBossMusic; },
    // (some ships fly in group 11, not 2: the code just before kShipFlying picks it by the ship's kind)
    .shipGroup = [](const Board &board, uint32_t record) -> uint8_t { return board.ram[record + kShipKindOffset] == 8 || board.ram[record + kShipKindOffset] == 10 ? 11 : 2; },
};

// At kNewGame the level is chosen on a course that has it (the first of the three that does: they part after Level 05,
// and by how the player does), with its place on the course: the game goes on from there as from its own
bool ToStage(Board &board, int stage) {
    const int level = stage % kLevels + 1, loop = stage / kLevels;
    for (uint32_t course = 0; course < kCourses; course++) {
        for (uint32_t index = 0; index < 8; index++) {
            const uint8_t at = board.program[kCourseLevels - 0x200000 + course * 8 + index];
            if (at == 0xFF) {
                break;
            }
            if (at == level) {
                board.ram[kCourse] = static_cast<uint8_t>(course);
                board.ram[kLevelIndex] = static_cast<uint8_t>(index);
                board.ram[kLevel] = at;
                board.ram[kLoop] = static_cast<uint8_t>(loop);
                return true;
            }
        }
    }
    return false;
}
// (the special course's levels are the same ones with bit 4 set)
int StageNow(const Board &board) {
    const int level = board.ram[kLevel] & 0xF, loop = board.ram[kLoop];
    return level >= 1 && level <= kLevels && loop < 2 ? loop * kLevels + level - 1 : -1;
}

} // namespace

const Game &ThisGame() {
    static const Game game = [] {
        std::vector<std::string> stages;
        for (int loop = 1; loop <= 2; loop++) {
            for (const char *name : kLevelNames) {
                stages.push_back(loop == 1 ? std::string(name) : "2nd loop, " + std::string(name));
            }
        }
        return fighters::MakeGame<kPlaces>(std::move(stages), ToStage, StageNow);
    }();
    return game;
}

} // namespace spelunk

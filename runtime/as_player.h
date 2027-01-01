// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp.
//
// What a game knows of player 1's ship, asked of player 2's (online, the one who plays that side by touch: port/main.cpp).
// Each player's part of the board's memory is like the other's, only elsewhere (Game::playersOwn): the two are exchanged
// while the question is asked, what moveShip keeps of each ship with them (Game::shipKept), and put back after it.
#pragma once

#include "game.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace spelunk {

class AsPlayer {
public:
    // Whether there is a player 2's ship to ask of
    static bool Known(int player) {
        return player == 0 || !ThisGame().playersOwn.empty();
    }
    // (what is kept of player 2's ship, player 1's being the game's own: kept and put back with it)
    static std::vector<uint8_t> &Kept() {
        static std::vector<uint8_t> kept;
        return kept;
    }

    // Whose ship is asked of now: 0 or 1 (what a game keeps by the player, but tells only: no part of shipKept)
    static int Now() {
        return s_now;
    }

    AsPlayer(Board &board, int player) : m_board(board), m_second(player == 1 && s_now == 0) {
        Exchange();
        s_now += m_second;
    }
    ~AsPlayer() {
        s_now -= m_second;
        Exchange();
    }
    AsPlayer(const AsPlayer &) = delete;
    AsPlayer &operator=(const AsPlayer &) = delete;

    // The board's memory that is the asked player's own, and what is kept of the ship, put back as they were: for a question that
    // must leave no trace, asked on one side of a match only (Sol Divide's moveShip undoes a step to come even with put false)
    class Untouched {
    public:
        explicit Untouched(Board &board) : m_board(board) {
            for (const Game::Own &own : ThisGame().playersOwn) {
                for (uint32_t i = 0; i < own.bytes; i++) {
                    m_was.push_back(At(own.first + i));
                }
            }
            if (ThisGame().shipKept) {
                Archive write(m_kept, true);
                ThisGame().shipKept(write);
            }
        }
        ~Untouched() {
            size_t next = 0;
            for (const Game::Own &own : ThisGame().playersOwn) {
                for (uint32_t i = 0; i < own.bytes; i++, next++) {
                    if (At(own.first + i) != m_was[next]) {
                        Note(m_board, own.first + i);
                        At(own.first + i) = m_was[next];
                    }
                }
            }
            if (ThisGame().shipKept) {
                Archive read(m_kept, false);
                ThisGame().shipKept(read);
            }
        }
        Untouched(const Untouched &) = delete;
        Untouched &operator=(const Untouched &) = delete;

    private:
        uint8_t &At(uint32_t address) {
            return m_board.ram[address & (m_board.ram.size() - 1)];
        }
        Board &m_board;
        std::vector<uint8_t> m_was, m_kept;
    };

private:
    // (a board that keeps by the pages written, as the CV1000's does, is told)
    template <typename B>
    static void Note(B &board, uint32_t address) {
        if constexpr (requires { board.cpu.NoteRamWrite(address); }) {
            board.cpu.NoteRamWrite(address);
        }
    }
    void Exchange() {
        if (!m_second) {
            return;
        }
        const auto at = [this](uint32_t address) -> uint8_t & {
            Note(m_board, address);
            return m_board.ram[address & (m_board.ram.size() - 1)];
        };
        for (const Game::Own &own : ThisGame().playersOwn) {
            for (uint32_t i = 0; i < own.bytes; i++) {
                std::swap(at(own.first + i), at(own.second + i));
            }
        }
        if (ThisGame().shipKept) {
            std::vector<uint8_t> now;
            Archive write(now, true);
            ThisGame().shipKept(write);
            if (Kept().size() == now.size()) {
                Archive read(Kept(), false);
                ThisGame().shipKept(read);
            }
            Kept() = std::move(now);
        }
    }

    static inline int s_now = 0;
    Board &m_board;
    bool m_second;
};

} // namespace spelunk

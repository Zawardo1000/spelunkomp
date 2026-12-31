// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of spelunkomp; its shape is cps2recomp's.
//
// What spelunkomp tells the launcher the recomp ports share (recomp-common/launcher/src/launcher.h): for each game,
// the words for its ROM set, the check of the player's (read and checked by checksum, as the game does), and what the
// game is started with; and, built as the collection (LAUNCHER_COLLECTION), every game in games/ under one launcher.
#include "launcher.h"
#include "../../assets/icon/icon_png.h"

#include "../../port/bindings.h"
#include "../../port/i18n.h"
#include "../../port/netplay.h"
#include "../../port/replay_file.h"
#include "../../runtime/own_shader.h"
#include "../../runtime/romset.h"

#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <deque>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace {

#ifdef LAUNCHER_COLLECTION
// The replays a game recorded (Capture > Replays: replay1.bin to replay99.bin in its saves folder, and those kept with
// Keep replay in its exports/replays), for the Tools tab
std::vector<launcher::SavedReplay> RecordedReplays(const std::filesystem::path &saves) {
    std::vector<launcher::SavedReplay> list;
    auto add = [&](const std::filesystem::path &path, const std::string &where) {
        port::ReplayFileHead head;
        if (!port::ReadReplayFileHead(path.string(), head)) {
            return;
        }
        launcher::SavedReplay one;
        one.path = path;
        one.when = head.when;
        std::error_code error;
        const auto written = std::filesystem::last_write_time(path, error);
        if (!one.when && !error) {
            // (C++17 has no other way from the file system's clock to the calendar's: recomp-common/scene_page.h)
            one.when = static_cast<long long>(std::time(nullptr)) -
                       std::chrono::duration_cast<std::chrono::seconds>(std::filesystem::file_time_type::clock::now() - written).count();
        }
        const int seconds = static_cast<int>(head.seconds + 0.5);
        char length[16];
        std::snprintf(length, sizeof length, "%d:%02d", seconds / 60, seconds % 60);
        char when[32] = "";
        const std::time_t at = static_cast<std::time_t>(one.when);
        if (const std::tm *local = one.when ? std::localtime(&at) : nullptr) {
            std::strftime(when, sizeof when, "%Y-%m-%d %H:%M", local);
        }
        one.detail = recomp::i18n::TrFormat("{}, {} long", {where, length});
        if (*when) {
            one.detail += std::string(" · ") + when;
        }
        list.push_back(std::move(one));
    };
    std::error_code error;
    for (int slot = 1; slot <= 99; slot++) {
        const std::filesystem::path path = saves / ("replay" + std::to_string(slot) + ".bin");
        if (std::filesystem::is_regular_file(path, error)) {
            add(path, recomp::i18n::TrFormat("Replay slot {}", {std::to_string(slot)}));
        }
    }
    const std::filesystem::path kept = saves / "exports" / "replays";
    if (std::filesystem::is_directory(kept, error)) {
        for (const auto &entry : std::filesystem::directory_iterator(kept, error)) {
            if (entry.is_regular_file(error) && entry.path().extension() == ".bin") {
                add(entry.path(), recomp::i18n::Tr("Kept replay"));
            }
        }
    }
    return list;
}
#endif

// A game's description, from its game.cfg
launcher::Description describe_game(const char *config) {
    port::AddTranslations(); // (the port's words in the player's language, beside recomp-common's)
    auto get = [config](const char *key) { return spelunk::GameConfigValueIn(config, key); };
    // (the words are kept for as long as the launcher runs)
    static std::deque<std::string> words;
    auto keep = [](std::string s) { return words.emplace_back(std::move(s)).c_str(); };
    const std::string set = get("rom_set"), name = get("rom_name"), parents = get("rom_parent");
    // (a split set: its parents' zips beside it, which the game reads too)
    std::string beside;
    {
        std::istringstream names(parents);
        std::string one, list;
        while (names >> one) {
            const std::string either = port::Compose("{}.zip or .7z", {one});
            list = list.empty() ? either : port::Compose("{} and {}", {list, either});
        }
        if (!list.empty()) {
            beside = port::Compose(", with {} beside it if it is a split set", {list});
        }
    }
    // (a set the player makes, as a hack's from its patcher: how, game.cfg's rom_how)
    const std::string how = get("rom_how").empty() ? std::string() : port::Compose(" {}", {get("rom_how")});
    launcher::Description d;
    d.original = "in the arcade";
    d.icon_png = kIconPng; // (assets/icon: the window's, and beside the name in the top bar)
    d.icon_png_size = kIconPngSize;
    // (the launcher shows only what is set before a game starts: port/main.cpp's --list-features marks them; the board's
    // own settings are a card on each game's page, the rest is the in-game menu's)
    d.launcher_features_only = true;
    d.board_category = "Board";
    d.features_name = "Settings";
    d.layout = launcher::Description::Layout::Tabs;
    // (the autofire, set once: the Controllers page's, not the in-game menu's)
    d.controller_features = {"autofire_1", "autofire_2", "autofire_3", "autofire_4", "autofire_5", "autofire_6",
                             "autofire_rapid_pressed", "autofire_rapid_let_go"};
    d.file_heading = "ROM SET";
#ifdef __ANDROID__
    // (Android: the set is copied into the app's folder; the screen's controls have a Menu button, and Back opens it)
    d.file_intro = keep(port::Compose("Choose your own copy of the game: the arcade ROM set {}.zip or .7z ({}){}. Only this version works.{} It "
                                      "is copied into the app's folder.\n\nWhile playing, Back or the screen's Menu button, or Guide (or "
                                      "Start and Select together) on a gamepad, opens the in-game menu.",
                                      {set, name, beside, how}));
    d.file_empty = keep(port::Compose("None chosen. Choose {}.zip or {}.7z.", {set, set}));
#else
    d.file_intro = keep(port::Compose("Choose your own copy of the game: the arcade ROM set {}.zip or .7z ({}){}. Only this version works.{} "
                                      "The files stay where they are: the launcher only reads them.",
                                      {set, name, beside, how}));
    d.file_empty = keep(port::Compose("None chosen. Drop {}.zip or .7z here, or choose it.", {set}));
#endif
    d.file_not_set_up = "The game isn't set up yet. Open the launcher (without --play) once to choose your ROM set.";
    d.file_filter = {"ROM set (zip, 7z)", "zip;7z"};
    d.file_key = "rom";
    // The set's zip (or a folder holding its files). Only ever read.
    d.check = [config, set, name, beside](const std::string &path) {
        launcher::FileCheck check;
        std::error_code error;
        if (path.empty() || !std::filesystem::exists(path, error)) {
            check.message = "It isn't there any more.";
            return check;
        }
        std::string message;
        if (spelunk::CheckSetFor(config, path, message)) {
            check.result = launcher::FileCheck::Result::Good;
            check.message = name;
        } else {
            check.message = port::Compose("Not usable: {}. This port needs the set {} ({}){}. Other versions of the game will not work.",
                                          {message, set, name, beside});
        }
        return check;
    };
    d.check_on_thread = true; // (reading and checking the set takes a moment)
    // (the set's zip or folder; a merged set: the clone's files in its parent's zip)
    d.candidates = [set, parents](const std::filesystem::path &folder) {
        std::vector<std::filesystem::path> places = {folder / (set + ".zip"), folder / (set + ".7z"), folder / set};
        std::istringstream names(parents);
        std::string one;
        while (names >> one) {
            places.push_back(folder / (one + ".zip"));
            places.push_back(folder / (one + ".7z"));
        }
        return places;
    };
    d.arguments = [](const launcher::Launch &launch) {
        std::vector<std::string> args = {"--roms", launch.file, "--settings", (launch.folder / "settings.ini").string(),
                                         "--saves", (launch.folder / "saves").string()};
        if (launch.on("fullscreen")) {
            args.push_back("--fullscreen");
        }
        return args;
    };
    d.saves_folder = true;
    // (online play: port/netplay.h; the introduction service and its lobby are cps2recomp's, shared: online/ there)
    d.online = {"--host", "--join", port::Netplay::kDefaultPort, true,
                "Two players, each on their own machine with the game, play its two-player game together: one hosts and gives "
                "the other the code their game shows; the other joins with it. Each presses Start to come in. The match has "
                "the host's board settings and the Game and Mods pages' features; the training tools are off."};
    d.online.lobby = keep(std::string(port::Netplay::kService) + "/v1/lobby/" + get("id") + "?protocol=" +
                          std::to_string(port::Netplay::kLobbyProtocol));
    d.online.list_argument = "--net-list";
    d.online.name_argument = "--net-name";
    d.online.invite_argument = "--net-invite"; // (a player in the waiting room invited: Collection::room)
    d.online.invite_name_argument = "--net-invite-name";
    d.online.room = keep(std::string(port::Netplay::kService) + "/v1/room");
    d.online.room_protocol = port::Netplay::kLobbyProtocol;
    d.online.game = keep(get("id"));
    d.online.delay_argument = "--net-delay"; // (the host's choice, told to the one joining in the welcome: port/netplay.cpp)
#ifndef __ANDROID__ // (a phone: its one screen, full)
#ifdef LAUNCHER_COLLECTION
    constexpr bool kOneForAll = true;  // (a collection's Full screen is one for every game: Toggle::global)
#else
    constexpr bool kOneForAll = false;  // (a one-game app keeps it where it always had it)
#endif
    d.display = {{"fullscreen", "Full screen", "F11 switches while playing.", false, nullptr, kOneForAll}};  // (a window unless asked)
    // (the Shader's Your own: the player's presets, in the shaders folder every game shares, beside launcher.ini)
    d.own_shaders = {"shader", spelunk::kYourOwnShader};
#endif
    const int rapidButtons = get("rapid_buttons") == "2" ? 2 : 1;
    d.bindings = port::MakeBoundTable(2, get("buttons"), rapidButtons).table;
    d.controls_heading = "WHILE PLAYING";
#ifdef __ANDROID__
    d.controls = {{"Touch", "The game's buttons on the screen, with Coin, Start and Menu (beside the picture held sideways, under it "
                            "held upright); a finger anywhere else moves the ship as it moves (or an on-screen stick: Touch movement). "
                            "A gamepad's use hides them. Back, a gamepad's Guide, or Start and Select "
                            "together: the in-game menu (save states, speed, features, coin, reset, quit; Menu button, above: "
                            "which gamepad buttons). "
                            "Gamepads: the Controllers page says which is which player's; the rest go to players 1 and 2 "
                            "in the order they were connected."}};
#else
    d.controls = {{"Keys", "Esc, F1, a gamepad's Guide, or Start and Select together: the in-game menu (save states, speed, "
                           "features, coin, reset, quit; Menu button, above: which gamepad buttons)   F5 / F9: save and load a state   P: pause   O: a frame on   "
                           "F2: the board's test switch   F3: service   F11: full screen. "
                           "Gamepads: the Controllers page says which is which player's; the rest go to players 1 and 2 "
                           "in the order they were connected."}};
#endif
    return d;
}

} // namespace

const launcher::Description &launcher::describe() {
    static const Description about = describe_game(spelunk::BuiltInGameConfigText());
    return about;
}

#ifdef LAUNCHER_COLLECTION
const launcher::Collection &launcher::describe_collection() {
    static const Collection about = [] {
        port::AddTranslations();
        Collection c;
        c.subtitle = "Cave arcade shooting games, native";
#ifdef __ANDROID__
        // (Android: the sets are chosen with the system's picker and copied into the app's folder: recomp-common's
        // launcher, App::choose_folder)
        c.intro = "Each game needs your own copy of it: its arcade ROM set. Add the sets from your phone or a drive: they are "
                  "copied into the app's folder.\n\n"
                  "While playing, Back or the screen's Menu button, or Guide (or Start and Select together) on a gamepad, opens "
                  "the in-game menu.";
        c.find_title = "Add your sets";
        c.find_detail = "Choose the ROM sets, as many as you like at once, by the set's name (mushisam.zip or mushisam.7z, say). Each goes to its game.";
#else
        c.intro = "Each game needs your own copy of it: its arcade ROM set. Show the launcher the folder you keep them in, or "
                  "drop a set (or the folder) on this window. The sets stay where they are: the launcher only reads them.\n\n"
                  "While playing, Esc or F1 on the keyboard, or Guide (or Start and Select together) on a gamepad, opens the "
                  "in-game menu.";
        c.find_title = "Look in a folder";
        c.find_detail = "Finds each game's ROM set in a folder of them, and in the folders inside it, by the set's name (mushisam.zip or mushisam.7z, say).";
#endif
        static std::deque<std::string> words;
        for (const spelunk::GameEntry &game : spelunk::AllGames()) {
            const char *name = words.emplace_back(spelunk::GameConfigValueIn(game.config, "name")).c_str();
            std::string env = std::string(game.id) + "_HOME";
            for (char &ch : env) {
                ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
            }
            const char *home = words.emplace_back(env).c_str();
            launcher::CollectionGame one{game.id, name, game.id, home, describe_game(game.config), nullptr};
            // (for the Games page's sort and its choice of hardware: when it came out, and the board it ran on)
            const std::string released = spelunk::GameConfigValueIn(game.config, "released");
            one.released = released.empty() ? nullptr : words.emplace_back(released).c_str();
            // (for the Date added sort: the day it went into Spelunkomp)
            const std::string added = spelunk::GameConfigValueIn(game.config, "added");
            one.added = added.empty() ? nullptr : words.emplace_back(added).c_str();
            const std::string hardware = spelunk::GameConfigValueIn(game.config, "hardware");
            // (no hardware line means the CV1000; a board missing here shows its own key rather than a wrong name)
            static const struct { const char *key, *label; } kBoards[] = {
                {"", "CV1000"},
                {"cave68k", "Cave 68000"},
                {"pgm", "IGS PGM"},
                {"toaplan2", "Toaplan 2"},
                {"psikyo", "Psikyo 68EC020"},
                {"psikyosh", "Psikyo SH-2"},
                {"taitof2", "Taito F2"},
                {"seta", "Seta 68000"},
                {"linda", "Face LINDA"},
                {"skns", "Kaneko Super Nova"},
                {"seibuspi", "Seibu SPI"},
                {"seibuv30", "Seibu V30"},
                {"seibucop", "Seibu COP"},
                {"ssv", "Seta SSV"},
            };
            one.hardware = nullptr;
            for (const auto &board : kBoards) {
                if (hardware == board.key) {
                    one.hardware = board.label;
                }
            }
            if (!one.hardware) {
                one.hardware = words.emplace_back(hardware).c_str();
            }
            // (the Screen filter: Tate, the monitor stood on its side, or Yoko, as game.cfg's rotate says)
            const std::string rotate = spelunk::GameConfigValueIn(game.config, "rotate");
            one.orientation = rotate == "90" || rotate == "270" ? "Tate" : "Yoko";
            one.upright_turn = rotate.empty() ? 0 : std::atoi(rotate.c_str());
            // (the Library's grouping: the series it is of (a pill), the game it is another version or a mod of (folded
            // into that game's tile), a mod's maker and the page its patch is had from)
            const auto value = [&](const char *key) -> const char * {
                const std::string text = spelunk::GameConfigValueIn(game.config, key);
                return text.empty() ? nullptr : words.emplace_back(text).c_str();
            };
            one.series = value("series");
            one.version_of = value("version_of");
            one.mod_of = value("mod_of");
            one.mod_author = value("mod_author");
            one.mod_url = value("mod_url");
            one.cover_name = value("cover"); // (its flyers at covers_url, below: Pictures > Cover)
            c.games.push_back(std::move(one));
            // (with_N: the game with some of its features always on, as a mod of its own in its Version list: the same
            // program and set, and a folder of its own)
            for (int n = 1;; n++) {
                const std::string line = spelunk::GameConfigValueIn(game.config, ("with_" + std::to_string(n)).c_str());
                if (line.empty()) {
                    break;
                }
                std::vector<const char *> part;
                std::istringstream parts(line);
                for (std::string text; std::getline(parts, text, '|');) {
                    const size_t from = text.find_first_not_of(' ');
                    part.push_back(words.emplace_back(from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(' ') - from + 1)).c_str());
                }
                if (part.size() != 5) {
                    continue;
                }
                std::string variable = std::string(part[0]) + "_HOME";
                for (char &ch : variable) {
                    ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
                }
                launcher::CollectionGame with = c.games.back();
                with.id = part[0];
                with.name = part[1];
                with.exe = game.id;
                with.home_env = words.emplace_back(variable).c_str();
                with.version_of = nullptr;
                with.mod_of = game.id;
                with.mod_author = part[3];
                with.mod_url = nullptr;
                with.cover_name = nullptr; // (its game's)
                with.released = nullptr;
                with.added = part[4];
                with.description.arguments = [plain = with.description.arguments, features = std::string(part[2])](const launcher::Launch &launch) {
                    std::vector<std::string> args = plain(launch);
                    args.insert(args.end(), {"--features", features});
                    return args;
                };
                c.games.push_back(std::move(with));
            }
        }
        c.bindings = c.games.front().description.bindings;
        c.file_name = "ROM set";
        // (covers, Filter & Sort > Pictures > Cover: each game's flyers, downloaded for the player from the libretro project's
        // thumbnails, by its game.cfg's cover; none is shipped)
        c.covers_url = "https://raw.githubusercontent.com/libretro-thumbnails/MAME/master/Named_Boxarts/";
        c.covers_from = "the libretro project's arcade flyers";
#ifndef __ANDROID__
        c.title_picture = "side-art/title.png"; // (made by Make side art, below: the Library's pictures may be the titles)
        // (the scene diorama, tools/diorama/diorama.html, cps2recomp's: shipped beside the games, opened in the browser)
        c.tools = {{"Scene diorama",
                    "Opens the scenes and clips you save in the games (Game > Scene export) in your browser as 3D cut-outs, to turn, "
                    "pull apart and photograph.",
                    "Open diorama", "diorama.html"},
                   // (side art, every game's at once: port/side_art.h; each game run unseen, --make-side-art-here)
                   {"Side art",
                    "Makes every game's side art (its title, illustrations and the like, for Display > Side art and Export "
                    "pictures) from your ROM sets now, two games at a time, instead of the first time each is played. A game whose "
                    "pictures are made already is passed over. The titles can be the Library's pictures too: Filter & Sort > Pictures > Title "
                    "screen.",
                    "Make side art", nullptr, {"--make-side-art-here"}, 2, 2}};
        // (the Tools tab's list of every game's saved scenes and clips, each opened in the diorama: port/scene.h)
        c.scene_viewer = "diorama.html";
        c.scenes_hint = "Save one in a game: the in-game menu's Capture tab has Save scene and Record clip (or Shift+F12). They open in "
                        "your browser as 3D cut-outs, to turn, pull apart and photograph.";
#endif
        // (the Tools tab's list of every game's replays, each watched in its game: --replay)
        c.replays = RecordedReplays;
        c.replay_argument = "--replay";
        c.preview_argument = "--preview"; // (Big Picture's live picture: port/main.cpp)
        c.clip_argument = "--preview-video"; // (the same as fast as it goes: Tools' Videos for Big Picture)
        c.replays_hint = "Record one in a game: the in-game menu's Capture tab has Record replay (or F8), in 99 replay slots of their own; Keep replay puts one in this list for good.";
        // (online play's lobby, every game's, and the waiting room: the service cps2recomp's ports use too, its lobby
        // and room kept apart by the protocol said, Netplay::kLobbyProtocol)
        static const std::string lobby = std::string(port::Netplay::kService) + "/v1/lobby?protocol=" + std::to_string(port::Netplay::kLobbyProtocol);
        c.lobby = lobby.c_str();
        static const std::string lookup = std::string(port::Netplay::kService) + "/v1/code/";
        c.code_lookup = lookup.c_str();
        static const std::string room = std::string(port::Netplay::kService) + "/v1/room";
        c.room = room.c_str();
        c.room_protocol = port::Netplay::kLobbyProtocol;
        c.online_features = "Online"; // (the ping, the input delay and the names on the screen: port/online.h)
        c.online_intro = "Play a game's two-player mode with someone on another machine: join a match a player is hosting, or host one in "
                         "any of your games for others to join, or invite someone from the waiting room. A game's own page has its Online "
                         "card too, for a match with a code only the people you give it to know.";
        // (where the players talk: the Discord, at the top of the Online page)
        c.community_url = "https://discord.gg/cyVJBEgvbE";
        c.community_title = "Join us on Discord";
        c.community_detail = "Find players for a match, tell us what to fix or add, and hear about new versions first.";
        c.community_button = "Open Discord";
        return c;
    }();
    return about;
}
#endif

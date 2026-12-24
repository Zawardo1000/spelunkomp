#include "../../../runtime/shmup.h"
namespace spelunk {
const Game &ThisGame() {
    static const Game game = [] {
        shmup::Facts f;
        return shmup::MakeGame(0, f);
    }();
    return game;
}
}

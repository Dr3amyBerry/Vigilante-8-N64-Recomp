#pragma once
// The screens where the players choose their car, with the cars of the users after the last one of the game. In both games.

#include <cstdint>

namespace v8::selector {
    int model_player();  // Who is the next model of the menu for, or -1. Asking forgets it.
    int car(int player); // The own car that a player is seeing, or -1
    uint32_t build(uint8_t* rdram, int car, uint64_t model); // Its model. 0 if it can't.
}

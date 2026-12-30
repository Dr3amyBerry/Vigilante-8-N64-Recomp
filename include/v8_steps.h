#pragma once
// Several devices in the same match, for the two games. The whole game, menus included, runs in steps: one each time it reads the
// controllers. With the same seed and the same buttons at each step, two devices compute the same match, as long as nothing depends
// on how fast each one goes. That's why the clock of the game stops counting screen refreshes and moves with the steps.

#include <cstdint>

#include "recomp.h"
#include "v8_net.h"

namespace v8::steps {
    bool active();              // In a match of the network, or in the test of a single device
    bool in_match();            // The next controller read is a step of a match
    uint32_t number();
    const net::Pad& pad(int player); // What this player pressed in this step
    void next(uint8_t* rdram);  // Leaves the buttons of the next step where the game reads them
    gpr wait_tick(uint8_t* rdram); // Instead of the wait for the screen of a match. Returns the steps to compute.
    gpr car(uint8_t* rdram, int player); // 0 if it isn't there
}

int v8_test_number(const char* env, const char* property); // Of a test switch. 0 if it isn't there.
void v8_draw_names(uint8_t* rdram, recomp_context* ctx);   // Of the other players, over their cars

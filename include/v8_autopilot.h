#pragma once
// Test driver shared by Windows (--test-gameplay) and Android (debug.v8.autoplay = 1).

#include <cstdint>

namespace v8 {
    // What to press to play the match: fight, get weapons, repair and do the quest. Returns false if there is nothing to do. In v8_hooks.cpp.
    bool chase_input(uint16_t& buttons, float& stick_x);

    // tick: 1/60 s steps since the game started.
    inline void autopilot(int tick, uint16_t& buttons, float& stick_x) {
        constexpr uint16_t kA = 0x8000, kReverse = 0x0400, kZ = 0x2000, kStart = 0x1000;
        buttons = 0;
        stick_x = 0.0f;
        if (tick < 950) {
            // Controller Pak -> logos -> title -> 1P -> arcade -> car select -> map -> loading.
            if ((tick % 45) >= 20 && (tick % 45) < 26) buttons |= kA;
            if ((tick % 90) >= 60 && (tick % 90) < 66) buttons |= kStart;
            return;
        }
        if (chase_input(buttons, stick_x)) return;
        // Without a rival, stay near the starting area and keep turning. Driving straight ahead only climbs the edge
        // of the arena, away from everything.
        const int t = tick - 950;
        const int phase = t % 720;
        const bool backing = (phase >= 300 && phase < 360) || phase >= 660;
        // Release A now and then: a slow load ends on a "press a button" screen.
        if (backing) buttons |= kReverse;
        else if ((t % 60) < 54) buttons |= kA;
        stick_x = ((phase < 360) != backing) ? 0.85f : -0.85f;
        if ((t % 60) < 40) buttons |= kZ;
    }
}

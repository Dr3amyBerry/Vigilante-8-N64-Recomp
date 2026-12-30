#pragma once
// Moves what the two games draw with rectangles (panels and texts) out of the original 4:3 area, with the extended commands of RT64.
// The game itself doesn't notice. All of them add commands to the drawing list that r19 points to.

#include "recomp.h"

namespace v8::hud {
    constexpr int kNone = 0x800, kRight = 0x400;
    struct Align { int origin, x, y; };

    void command(uint8_t* rdram, recomp_context* ctx, uint32_t w0, uint32_t w1);
    void align(uint8_t* rdram, recomp_context* ctx, const Align& align); // The next rectangles go there
    Align place(float dx, float dy, float scale, int width);
    void begin(uint8_t* rdram, recomp_context* ctx);
    void end(uint8_t* rdram, recomp_context* ctx);
}

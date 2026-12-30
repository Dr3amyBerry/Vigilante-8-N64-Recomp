#include "v8_hud.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

#include "v8_i18n.h"
#include "v8_net.h"
#include "v8_steps.h"

#ifdef V8_SECOND
extern "C" void func_8013AB5C(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_8012F87C(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80130764(uint8_t* rdram, recomp_context* ctx);
#else
extern "C" void func_8012ECD4(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80133FCC(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80134E14(uint8_t* rdram, recomp_context* ctx);
#endif

namespace v8 {
    extern std::atomic<float> g_view_scale; // Width of the picture compared to 4:3
}

namespace v8::hud {
    void command(uint8_t* rdram, recomp_context* ctx, uint32_t w0, uint32_t w1) {
        MEM_W(0, ctx->r19) = w0;
        MEM_W(4, ctx->r19) = w1;
        ctx->r19 = ADD32(ctx->r19, 8);
    }

    void align(uint8_t* rdram, recomp_context* ctx, const Align& align) {
        const uint32_t offset = (uint32_t(align.x & 0xFFFF) << 16) | uint32_t(align.y & 0xFFFF);
        command(rdram, ctx, 0x64000006, (uint32_t(align.origin) << 12) | uint32_t(align.origin));
        command(rdram, ctx, offset, offset);
    }

    // Place of a piece moved dx, dy pixels of a 640x480 screen from where the game draws it.
    // RT64 crops what falls outside of the 4:3 area, but not if it's placed with an origin: a point across the whole
    // screen that the rectangle keeps its distance to. It has to be subtracted from the position.
    Align place(float dx, float dy, float scale, int width) {
        const float unit = width / 640.0f, moved = 0.5f + dx / (640.0f * (scale - 1.0f));
        const int origin = std::clamp(int(std::lround(moved * kRight)), 0, kRight);
        const float rest = dx - (float(origin) / kRight - 0.5f) * 640.0f * (scale - 1.0f);
        return { origin, int(std::lround(rest * unit)) * 4 - (origin * width * 4) / kRight, int(std::lround(dy * unit)) * 4 };
    }

    void begin(uint8_t* rdram, recomp_context* ctx) {
        command(rdram, ctx, 0xE0525464, 0x10000064);
        command(rdram, ctx, 0x64000034, 1);
    }

    void end(uint8_t* rdram, recomp_context* ctx) {
        align(rdram, ctx, { kNone, 0, 0 });
        command(rdram, ctx, 0x64000034, 0);
        command(rdram, ctx, 0xE0525464, 0x20000000);
    }
}

namespace {
    constexpr gpr at(uint32_t address) { return (gpr)(int32_t)address; }

#ifdef V8_SECOND
    constexpr gpr kList = at(0x8019DD5C), kFont = at(0x801982F8), kView = at(0x801F6A00), kWidth = at(0x801F69B4), kHeight = at(0x801F6A20);
    constexpr int kMarks = 4, kDrawn = 0x34, kTall = 0x58; // In a car: its marks, where it's drawn and its height
    constexpr auto transform = func_8013AB5C, text_width = func_8012F87C, print_text = func_80130764;
#else
    constexpr gpr kList = at(0x80190AC4), kFont = at(0x80191188), kView = at(0x80198210), kWidth = at(0x801981C4), kHeight = at(0x80198230);
    constexpr int kMarks = 0, kDrawn = 0x24, kTall = 0x54;
    constexpr auto transform = func_8012ECD4, text_width = func_80133FCC, print_text = func_80134E14;
#endif

    // Only the characters that the font of the game has
    std::string plain_name(int player) {
        std::string text;
        for (const char c : v8::font_text(v8::net::player_name(player))) if (uint8_t(c) >= 0x20 && c != 0x7F && text.size() < 16) text += c;
        if (text.find_first_not_of(' ') == std::string::npos) text = "P" + std::to_string(player + 1);
        return text;
    }

    // Name of the other players above their cars, with the text of the game.
    void draw_names(uint8_t* rdram, recomp_context* ctx) {
        static constexpr uint8_t kColors[4][3] = { { 0x80, 0x68, 0x10 }, { 0x20, 0x78, 0x80 }, { 0x38, 0x80, 0x28 }, { 0x80, 0x40, 0x70 } };
        const gpr font = MEM_W(0, kFont);
        if (static_cast<uint32_t>(font) - 0x80000000u >= 0x7FFF00u) return;
        const float scale = v8::g_view_scale.load(std::memory_order_relaxed);
        const bool wide = scale > 1.01f;
        const int width = MEM_W(0, kWidth), height = MEM_W(0, kHeight);
        const uint32_t color = MEM_W(4, font);
        const int size = MEM_BU(0xB, font), small = std::max(size * 3 / 4, 1);
        if (width <= 0 || height <= 0 || size == 0) return;

        recomp_context call = *ctx;
        call.r29 = ADD32(ctx->r29, -0x80);
        const gpr point = ADD32(call.r29, 0x20), rect = ADD32(call.r29, 0x30), string = ADD32(call.r29, 0x40);
        bool begun = false;
        for (int player = 0; player < v8::net::players(); player++) {
            const gpr car = v8::steps::car(rdram, player);
            if (player == v8::net::local_player() || car == 0 || (MEM_W(kMarks, car) & 0x4000) == 0) continue;
            call.r4 = kView;
            call.r5 = ADD32(car, kDrawn); // Where it's drawn, as in the mark of the target
            call.r6 = point;
            transform(rdram, &call);
            const float x = float(int32_t(MEM_W(0, point))), y = float(int32_t(MEM_W(4, point))) - float(int32_t(MEM_W(kTall, car))), z = float(int32_t(MEM_W(8, point)));
            if (z <= 0.0f) continue;
            // Distance to the center of the screen, in half widths of the original 4:3 picture
            const float across = x / z * (256.0f / 160.0f), down = y / z * (256.0f / 120.0f);
            if (std::abs(across) > scale || down > 1.0f || down < -1.2f) continue;

            const std::string name = plain_name(player);
            for (size_t i = 0; i <= name.size(); i++) MEM_B(i, string) = int8_t(name.c_str()[i]);
            call.r4 = font;
            call.r5 = string;
            text_width(rdram, &call);
            const float half = float(int32_t(call.r2)) * small / 16.0f / width; // Of the 4:3 width
            const float limit = std::max(scale - half * 2.0f - 0.02f, 0.0f), center = std::clamp(across, -limit, limit);

            MEM_B(4, font) = kColors[player & 3][0];
            MEM_B(5, font) = kColors[player & 3][1];
            MEM_B(6, font) = kColors[player & 3][2];
            MEM_B(0xB, font) = int8_t(small);
            const int unit_width = width * 16 / small, tall = height * 16 / small;
            MEM_H(0, rect) = int16_t(wide ? 0 : std::lround(center * unit_width * 0.5f));
            MEM_H(2, rect) = 0;
            MEM_H(4, rect) = int16_t(unit_width);
            MEM_H(6, rect) = int16_t(std::lround((std::max(down, -0.86f) * 0.5f + 0.5f) * tall));
            call.r19 = MEM_W(0, kList);
            if (wide) {
                if (!begun) v8::hud::begin(rdram, &call);
                v8::hud::align(rdram, &call, v8::hud::place(center * 320.0f, 0.0f, scale, width));
                MEM_W(0, kList) = call.r19;
                begun = true;
            }
            call.r4 = font;
            call.r5 = string;
            call.r6 = rect;
            call.r7 = 0x2 | 0x4 | 0x40 | 0x1100; // Centered, above the point, with shadow
            print_text(rdram, &call);
            MEM_W(4, font) = color;
            MEM_B(0xB, font) = int8_t(size);
        }
        if (begun) {
            call.r19 = MEM_W(0, kList);
            v8::hud::end(rdram, &call);
            MEM_W(0, kList) = call.r19;
        }
    }
}

void v8_draw_names(uint8_t* rdram, recomp_context* ctx) { draw_names(rdram, ctx); }

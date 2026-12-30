#include "v8_steps.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include "ultramodern/ultramodern.hpp"
#include "v8_autopilot.h"
#include "v8_hooks.h"

extern "C" void yield_self_1ms(uint8_t* rdram);

namespace {
    constexpr gpr at(uint32_t address) { return (gpr)(int32_t)address; }

#ifdef V8_SECOND
    constexpr gpr kClock = at(0x8018F570), kMatchClock = at(0x8018F0D0), kSeed = at(0x801947B0), kCars = at(0x801F6B70);
    constexpr gpr kMode = at(0x8018F0D9), kDemo = at(0x8019FF98), kSplit = at(0x8018F0D4);
    constexpr gpr kWritten = at(0x8019F760), kRead = at(0x8019FF90), kSamples = at(0x8019FFD8);
    constexpr gpr kView = at(0x801F6A00), kViews = at(0x801F6A58); // Camera of the view being drawn, and the ones of all the players
    // In a car: its marks, which camera it uses, and the cameras
    constexpr int kMarks = 4, kCameraNumber = 0xDD, kCamera = 0xEC, kOtherCamera = 0x100, kOpening = 0x1C;
    constexpr uint32_t kInside = 0x2000000;
    // Sound channels that a car is using, which are different in each device: the engine and the ground
    // (and in the same word, the one that some arenas give it)
    constexpr int kEngineWord = 0x18, kGroundWord = 0xDC;
    constexpr uint32_t kEngineMask = 0x0000FFFF;
#else
    constexpr gpr kClock = at(0x80181740), kMatchClock = at(0x8018152C), kSeed = at(0x801829A0), kCars = at(0x80198370);
    constexpr gpr kMode = at(0x80181561), kDemo = at(0x80191178), kSplit = at(0x80181530);
    constexpr gpr kWritten = at(0x80190281), kRead = at(0x8019116C), kSamples = at(0x801911D8);
    constexpr gpr kView = at(0x80198210), kViews = at(0x80198258);
    constexpr int kMarks = 0, kCameraNumber = 0xD1, kCamera = 0xE0, kOtherCamera = 0xF8, kOpening = 0x8A;
    constexpr uint32_t kInside = 0x1000000;
    constexpr int kEngineWord = 0x04, kGroundWord = 0xD0;
    constexpr uint32_t kEngineMask = 0xFF00FFFF;
#endif

    bool g_match = false;    // The next controller read is a step of a match
    bool g_waited = false;   // The game already waited for the screen since the last read
    uint32_t g_step = 0;
    uint32_t g_print = 2166136261u;
    std::atomic<uint32_t> g_refreshes{ 0 };
    std::atomic<bool> g_catching_up{ false };
    v8::net::Pad g_pads[v8::net::kMaxPlayers];
    int32_t g_seed_before_view = 0;
    uint8_t g_seed_next_before_view = 0;

    // Test switch: a single device that plays alone in steps and prints a fingerprint of the match.
    bool sync_test() {
        static const bool on = v8_test_number("V8_SYNC", "debug.v8.sync") != 0;
        return on;
    }

    void wait_refresh(uint8_t* rdram) {
        if (v8_catching_up()) return;
        static uint32_t last = 0;
        for (int i = 0; i < 40 && g_refreshes.load(std::memory_order_relaxed) == last; i++) yield_self_1ms(rdram);
        last = g_refreshes.load(std::memory_order_relaxed);
    }

    // It can't ask v8_match_running: that looks at the time, and one device may start a bit later than another.
    uint32_t fingerprint(uint8_t* rdram, bool match) {
        uint32_t value = 2166136261u;
        const auto add = [&](uint32_t word) { value = (value ^ word) * 16777619u; };
        add(MEM_W(0, kSeed));
        add(MEM_W(0, kClock));
        if (!match) return value;
        const uint64_t scripts = v8::special::mark();
        add(static_cast<uint32_t>(scripts));
        add(static_cast<uint32_t>(scripts >> 32));
        for (int i = 0; i < 4; i++) {
            const gpr car = v8::steps::car(rdram, i);
            if (car == 0) continue;
            for (int k = 0; k < 0x100; k += 4) {
                // Addresses aren't part of the match: what each device draws also takes memory, so they can be different.
                uint32_t word = static_cast<uint32_t>(MEM_W(k, car));
                // Neither are the sound channels of the engine and of the ground: each device has its own free ones.
                if (k == kEngineWord) word &= kEngineMask;
                if (k == kGroundWord) word &= 0xFFFFFF00u;
                add(word - 0x80000000u < 0x800000u ? 0 : word);
            }
        }
        return value;
    }

    void set_catching_up(uint32_t step, bool behind) {
        if (behind == g_catching_up.exchange(behind)) return;
        ultramodern::set_fast_refresh(behind);
        fprintf(stderr, "[Net] step %u: %s\n", step, behind ? "catching up" : "up to date");
        fflush(stderr);
    }

    void next_step(uint8_t* rdram) {
        const uint32_t step = g_step;
        if (v8::net::active()) {
            while (!v8::net::ready()) yield_self_1ms(rdram);
        }
        if (step == 0) {
            MEM_W(0, kSeed) = sync_test() ? 0x12345678 : v8::net::seed();
            MEM_B(4, kSeed) = 0;
        }
        if (!g_match) {
            if (!g_waited) {
                // A loop that reads the controllers without waiting for the screen would go as fast as each device can.
                wait_refresh(rdram);
                MEM_W(0, kClock) = MEM_W(0, kClock) + 1;
            }
        }
        const bool match = g_match;
        g_match = g_waited = false;
        // First game: 0 quest, 1 arcade, 4 versus, 6 quest for two
        static int mode = -1;
        if (match && MEM_B(0, kMode) != mode) {
            mode = MEM_B(0, kMode);
            fprintf(stderr, "[Net] match in mode %d from step %u\n", mode, step);
            fflush(stderr);
        }

        // Test switch: from this step on (or up to another), without drawing or sound, as fast as it can.
        static const uint32_t fast_from = static_cast<uint32_t>(v8_test_number("V8_FAST", "debug.v8.fast"));
        static const uint32_t fast_to = static_cast<uint32_t>(v8_test_number("V8_FAST_TO", "debug.v8.fast_to"));
        const bool fast = fast_from != 0 && step >= fast_from && (fast_to == 0 || step < fast_to);
        if (sync_test()) {
            set_catching_up(step, fast);
            uint16_t buttons = 0;
            float x = 0.0f;
            v8::autopilot(static_cast<int>(step), buttons, x);
            // With V8_DRIVE=3 it drives straight and turns from time to time, to measure how the cars run. 4: and tries all the buttons.
            static const int straight = v8_test_number("V8_DRIVE", "debug.v8.drive");
            if (straight >= 3 && step >= 950) {
                const uint32_t part = (step - 950) % 480;
                buttons = part % 240 < 234 ? 0x8000 : 0;
                x = part < 60 ? 0.85f : 0.0f;
                constexpr uint16_t kOthers[] = { 0x2000, 0x4000, 0x0010, 0x0002, 0x0004, 0x0001 };
                if (straight == 4 && part % 15 < 5) buttons |= kOthers[part / 15 % 6];
            }
            g_pads[0] = { buttons, static_cast<int8_t>(x * 80.0f), 0 };
        } else {
            // Test switch: this player drives alone during the match, and the menus are left to the real controls.
            // With 2 it also goes through the screens between matches.
            static const int drive = v8_test_number("V8_DRIVE", "debug.v8.drive");
            if (drive && v8_match_running()) {
                uint16_t buttons = 0;
                float x = 0.0f;
                v8::autopilot(950 + static_cast<int>(step), buttons, x);
#ifdef V8_SECOND
                // Test switch: every combo of every weapon that it has, by turns.
                static const int combos = v8_test_number("V8_COMBO", "debug.v8.combo");
                if (combos != 0) {
                    if (step % 360 < 4) buttons |= 0x0001; // Next weapon
                    if (step % 120 == 60) v8_request_combo(1 + static_cast<int>(step) / 120 % 3);
                }
#endif
                v8::net::capture(buttons, x, 0.0f);
            } else if (drive == 2 && step > 1700) {
                v8::net::capture(step % 60 < 6 ? 0x8000 : 0, 0.0f, 0.0f);
            }
            v8::net::push_local(step);
            set_catching_up(step, v8::net::pending(step) > 0 || fast);
            while (!v8::net::read(step, g_pads)) yield_self_1ms(rdram);
        }

        // The game takes one sample out of a ring of 8 that is filled in the background.
        const uint32_t written = MEM_BU(0, kWritten);
        const uint32_t read = MEM_BU(0, kRead);
        const gpr sample = kSamples + (written == read ? read : (read + 1) & 7) * 24;
        const int players = sync_test() ? 1 : v8::net::players();
        for (int i = 0; i < 4; i++) {
            const v8::net::Pad pad = i < players ? g_pads[i] : v8::net::Pad{};
            MEM_H(i * 6, sample) = static_cast<int16_t>(pad.buttons & ~v8::net::Pad::kCombos);
            MEM_B(i * 6 + 2, sample) = pad.x;
            MEM_B(i * 6 + 3, sample) = pad.y;
            MEM_B(i * 6 + 4, sample) = i < players ? 0 : 8;
        }

        // Test switch: writes the state of every step of the first part of the match, to compare two devices word by word.
        static const int trace = v8_test_number("V8_TRACE", "debug.v8.trace"); // 1: 900 steps of the cars. Above: that many.
        static int traced = 0;
        if (trace) {
            fprintf(stderr, "[P] %u m%d %X %X %04X%02X%02X %04X%02X%02X\n", step, match ? 1 : 0, static_cast<uint32_t>(MEM_W(0, kClock)), static_cast<uint32_t>(MEM_W(0, kSeed)),
                    g_pads[0].buttons, uint8_t(g_pads[0].x), uint8_t(g_pads[0].y), g_pads[1].buttons, uint8_t(g_pads[1].x), uint8_t(g_pads[1].y));
        }
        if (trace && v8_match_running() && MEM_W(0, kDemo) == 0 && traced < (trace == 1 ? 900 : trace)) {
            traced++;
            for (int i = 0; i < 2; i++) {
                const gpr car = v8::steps::car(rdram, i);
                if (car == 0) continue;
                char line[700];
                int length = std::snprintf(line, sizeof(line), "[T] %u %d %X", step, i, static_cast<uint32_t>(MEM_W(0, kSeed)));
                for (int k = 0; k < 0x100; k += 4) length += std::snprintf(line + length, sizeof(line) - length, " %X", static_cast<uint32_t>(MEM_W(k, car)));
                fprintf(stderr, "%s\n", line);
            }
        }
        if (step % 60 == 0) {
            const uint32_t value = fingerprint(rdram, match);
            // The cars of the last checks, to find out later what was different.
            static struct { uint32_t step; int32_t words[v8::net::kMaxPlayers][64]; } kept[8] = {};
            auto& state = kept[step / 60 % 8];
            state.step = step;
            for (int i = 0; i < v8::net::kMaxPlayers; i++) {
                const gpr car = v8::steps::car(rdram, i);
                const bool valid = match && car != 0;
                for (int k = 0; k < 64; k++) state.words[i][k] = valid ? MEM_W(k * 4, car) : 0;
            }
            static uint32_t reported = 0;
            static int reports = 0;
            const uint32_t different = v8::net::different_step();
            const auto& bad = kept[different / 60 % 8];
            if (different != reported && bad.step == different && reports < 3) {
                reported = different;
                reports++;
                for (int i = 0; i < v8::net::players(); i++) {
                    char line[700];
                    int length = std::snprintf(line, sizeof(line), "[D] %u %d", different, i);
                    for (int k = 0; k < 64; k++) length += std::snprintf(line + length, sizeof(line) - length, " %X", static_cast<uint32_t>(bad.words[i][k]));
                    fprintf(stderr, "%s\n", line);
                }
            }
            g_print = (g_print ^ value) * 16777619u;
            if (sync_test()) {
                fprintf(stderr, "[Sync] %u clock %d seed %08X total %08X\n", step, static_cast<int>(MEM_W(0, kClock)),
                        static_cast<uint32_t>(MEM_W(0, kSeed)), g_print);
                fflush(stderr);
            } else {
                v8::net::check(step, value);
            }
        }
        g_step++;
    }
}

int v8_test_number(const char* env, const char* property) {
    const char* value = std::getenv(env);
#ifdef __ANDROID__
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get(property, prop) > 0) value = prop;
#else
    (void)property;
#endif
    return value ? static_cast<int>(std::strtol(value, nullptr, 0)) : 0;
}

bool v8_catching_up() {
    return g_catching_up.load(std::memory_order_relaxed);
}

namespace v8::steps {
    bool active() { return sync_test() || net::active(); }
    bool in_match() { return g_match; }
    uint32_t number() { return g_step; }
    const net::Pad& pad(int player) { return g_pads[player]; }
    void next(uint8_t* rdram) { next_step(rdram); }

    gpr car(uint8_t* rdram, int player) {
        const gpr car = MEM_W(player * 4, kCars);
        return static_cast<uint32_t>(car) - 0x80000000u < 0x7FFF00u ? car : 0;
    }

    // Always one step per frame, however long it took.
    gpr wait_tick(uint8_t* rdram) {
        wait_refresh(rdram);
        MEM_W(0, kClock) = MEM_W(0, kMatchClock) + 1;
        g_match = true;
        return 1;
    }
}

#ifdef V8_SECOND
extern "C" void func_80142E24(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_8016AC00(uint8_t* rdram, recomp_context* ctx);
static constexpr auto place_camera = func_80142E24, channels_playing = func_8016AC00;
static constexpr gpr kSong = at(0x801F0010);
#else
extern "C" void func_80138364(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_801619C0(uint8_t* rdram, recomp_context* ctx);
static constexpr auto place_camera = func_80138364, channels_playing = func_801619C0;
static constexpr gpr kSong = at(0x801D3C70);
#endif

extern "C" gpr v8_hook_clock(uint8_t* rdram, gpr next) {
    (void)rdram;
    g_refreshes.fetch_add(1, std::memory_order_relaxed);
    return v8::steps::active() ? SUB32(next, 1) : next;
}

extern "C" void v8_hook_wait_screen(uint8_t* rdram) {
    if (!v8::steps::active()) return;
    MEM_W(0, kClock) = MEM_W(0, kClock) + 1;
    g_waited = true;
}

// A song is loaded over the one that was playing. The game stops it and waits for two screens, so that the sound thread lets it go.
// But a device that is catching up doesn't wait for the screen, and the sound went on reading notes that weren't there anymore.
extern "C" void v8_hook_song_stopped(uint8_t* rdram, recomp_context* ctx) {
    const gpr song = MEM_W(0, kSong);
    for (int i = 0; i < 100 && song != 0; i++) {
        recomp_context call = *ctx;
        call.r4 = song;
        channels_playing(rdram, &call);
        if (call.r2 == 0) return;
        yield_self_1ms(rdram);
    }
}

// The search of the way of the rivals gives up after one frame of real time, so each device would get as far as it can.
// The game also knows how to count turns (it does it in the demos), with this same conversion.
extern "C" void v8_hook_path(recomp_context* ctx) {
    if (!v8::steps::active() || (ctx->r7 & 2) != 0) return;
    ctx->r6 = (gpr)(int32_t)(static_cast<uint32_t>(ctx->r6) >> 11);
    ctx->r7 |= 2;
}

// The tone of each sound changes a bit at random. Each device only plays the ones that are close to its own car, so that can't
// take numbers from the match.
extern "C" void v8_hook_sound_seed(uint8_t* rdram, int begin) {
    static bool kept = false;
    static int32_t seed = 0;
    static int8_t next = 0;
    if (begin) {
        kept = v8::steps::active();
        seed = MEM_W(0, kSeed);
        next = MEM_B(4, kSeed);
    } else if (kept) {
        kept = false;
        MEM_W(0, kSeed) = seed;
        MEM_B(4, kSeed) = next;
    }
}

// The pause menu only listens to the player that opened it.
extern "C" void v8_hook_pause(int player) {
    if (v8::net::active()) v8::net::set_paused(player);
}

// Each device shows one player across the whole screen, instead of splitting it.
extern "C" void v8_hook_views(uint8_t* rdram) {
    if (v8::net::active()) MEM_W(0, kSplit) = 0;
}

extern "C" void v8_hook_view(uint8_t* rdram, recomp_context* ctx) {
    if (!v8::net::active() || v8::net::players() == 0) return;
    const gpr car = MEM_W(v8::net::local_player() * 4, kCars);
    if (car != 0) ctx->r16 = car;
    // Each device draws something different, and that can't change the match.
    g_seed_before_view = MEM_W(0, kSeed);
    g_seed_next_before_view = MEM_BU(4, kSeed);
}

// The automatic aim looks from the camera of each player, and the game only places the ones that it draws.
extern "C" void v8_hook_view_cameras(uint8_t* rdram, recomp_context* ctx) {
    const int players = v8::net::active() ? v8::net::players() : 0, local = v8::net::local_player();
    for (int i = 1; i <= players; i++) {
        const int player = (local + i) % players; // The one on the screen goes last: its camera is the one that stays
        const gpr car = v8::steps::car(rdram, player);
        if (car == 0) continue;
        const gpr camera = MEM_W(kCamera, car);
        recomp_context call = *ctx;
        call.r4 = MEM_BU(kCameraNumber, car) == 2 ? MEM_W(kOtherCamera, car) : camera;
        call.r5 = MEM_H(kOpening, camera);
        place_camera(rdram, &call);
        for (int k = 0; k < 32; k += 4) MEM_W(k + player * 32, kViews) = MEM_W(k, kView);
    }
}

extern "C" void v8_hook_view_end(uint8_t* rdram, recomp_context* ctx) {
    if (!v8::net::active() || v8::net::players() == 0) return;
    v8_draw_names(rdram, ctx);
    MEM_W(0, kSeed) = g_seed_before_view;
    MEM_B(4, kSeed) = static_cast<int8_t>(g_seed_next_before_view);
    // Mark of a car that isn't drawn, as when the camera is inside. With several views the game clears it in all of them.
    for (int player = 0; player < v8::net::players(); player++) {
        const gpr car = v8::steps::car(rdram, player);
        if (car != 0 && (MEM_W(kMarks, car) & kInside) == 0) MEM_W(kMarks, car) = MEM_W(kMarks, car) & ~2;
    }
}

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_syswm.h>
#ifdef _WIN32
#include <DbgHelp.h>
#pragma comment(lib, "Dbghelp.lib")
#endif

#include "librecomp/game.hpp"
#include "librecomp/overlays.hpp"
#include "librecomp/rsp.hpp"
#include "ultramodern/config.hpp"
#include "ultramodern/error_handling.hpp"
#include "ultramodern/events.hpp"
#include "ultramodern/input.hpp"
#include "ultramodern/renderer_context.hpp"
#include "ultramodern/ultramodern.hpp"
#include "v8_autopilot.h"
#include "v8_hooks.h"
#include "v8_i18n.h"
#ifdef _WIN32
#include <io.h>
#include <shellapi.h>
#include "v8_launcher.h"
#include "v8_room.h"
#include "v8_notices.h"
#endif
#include "v8_mods.h"
#include "v8_track.h"
#include "v8_net.h"
#include "v8_save.h"
#include "xxHash/xxh3.h"

void v8_set_initial_resolution(int mode);
extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
RspExitReason n_aspMain_rsp(uint8_t* rdram, uint32_t ucode_addr);

// The same program starts the two games. Each one is built on its own, with its functions and its hooks.
#include "v8_game.h"

namespace v8 {
    bool g_dump_dl_only = false;
    bool g_headless_cpu_test = false;
    bool g_auto_options_test = false;
    bool g_auto_gameplay_test = false;
    bool g_widescreen = true;
    int g_window_width = 0;
    int g_display = 0;
    int g_window_height = 480;
    void register_overlays();
    std::unique_ptr<ultramodern::renderer::RendererContext> create_render_context(
        uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode);
}

// ---------- Audio (SDL2 48 kHz Low-Latency Callback + Smooth Resampling Ring Buffer) ----------
namespace {
    constexpr uint32_t kOutRate = 48000;
    constexpr size_t kRingCapacity = 32768; // stereo frames at game sample rate (~1.4s @ 22050 Hz)

    SDL_AudioDeviceID g_audio_dev = 0;
    uint32_t g_audio_freq = 22050;
    std::mutex g_audio_mutex;

    int16_t g_ring[kRingCapacity * 2] = {};
    size_t g_ring_read = 0;
    size_t g_ring_write = 0;
    size_t g_ring_count = 0;
    double g_resample_pos = 0.0;
    float g_last_l = 0.0f;
    float g_last_r = 0.0f;
    bool g_audio_primed = false;
    uint64_t g_audio_underruns = 0;
    uint64_t g_audio_overflows = 0;

    void SDLCALL audio_sdl_callback(void*, Uint8* stream, int len) {
        auto* out = reinterpret_cast<int16_t*>(stream);
        size_t out_frames = static_cast<size_t>(len) / (2 * sizeof(int16_t));
        std::lock_guard<std::mutex> lock(g_audio_mutex);

        const uint32_t in_rate = (g_audio_freq >= 8000 && g_audio_freq <= 96000) ? g_audio_freq : 22050;
        const double step = static_cast<double>(in_rate) / static_cast<double>(kOutRate);

        // Wait until we have ~25ms of audio before starting playback to avoid startup stutter
        const size_t prime_threshold = (in_rate * 25) / 1000;
        if (!g_audio_primed) {
            if (g_ring_count < prime_threshold) {
                std::memset(stream, 0, static_cast<size_t>(len));
                return;
            }
            g_audio_primed = true;
        }

        bool had_underrun = false;
        for (size_t i = 0; i < out_frames; i++) {
            if (g_ring_count >= 2) {
                size_t idx0 = g_ring_read;
                size_t idx1 = (g_ring_read + 1) % kRingCapacity;
                float frac = static_cast<float>(g_resample_pos);
                float l0 = static_cast<float>(g_ring[idx0 * 2 + 0]);
                float r0 = static_cast<float>(g_ring[idx0 * 2 + 1]);
                float l1 = static_cast<float>(g_ring[idx1 * 2 + 0]);
                float r1 = static_cast<float>(g_ring[idx1 * 2 + 1]);
                g_last_l = l0 + (l1 - l0) * frac;
                g_last_r = r0 + (r1 - r0) * frac;
                out[i * 2 + 0] = static_cast<int16_t>(std::clamp(g_last_l, -32768.0f, 32767.0f));
                out[i * 2 + 1] = static_cast<int16_t>(std::clamp(g_last_r, -32768.0f, 32767.0f));

                g_resample_pos += step;
                while (g_resample_pos >= 1.0 && g_ring_count > 1) {
                    g_resample_pos -= 1.0;
                    g_ring_read = (g_ring_read + 1) % kRingCapacity;
                    g_ring_count--;
                }
            } else {
                // Smoothly decay to silence on underrun (zero clicks/pops!)
                had_underrun = true;
                g_last_l *= 0.96f;
                g_last_r *= 0.96f;
                out[i * 2 + 0] = static_cast<int16_t>(g_last_l);
                out[i * 2 + 1] = static_cast<int16_t>(g_last_r);
            }
        }
        if (had_underrun) {
            g_audio_underruns++;
        }
    }

    void audio_open(uint32_t freq) {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        uint32_t clamped = (freq >= 8000 && freq <= 96000) ? freq : 22050;
        if (g_audio_dev != 0) {
            // Keep the 48 kHz WASAPI device open seamlessly; just update the input sample rate!
            if (g_audio_freq != clamped) {
                g_audio_freq = clamped;
                fprintf(stderr, "[Audio] Updated N64 sample rate -> %u Hz (resampling to %u Hz)\n", g_audio_freq, kOutRate);
                fflush(stderr);
            }
            return;
        }
        g_audio_freq = clamped;
        SDL_AudioSpec want{}, have{};
        want.freq = static_cast<int>(kOutRate);
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 256; // 5.33 ms callback granularity for tight libmus PLL sync
        want.callback = audio_sdl_callback;
        g_audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
        if (g_audio_dev != 0) {
            SDL_PauseAudioDevice(g_audio_dev, 0);
            fprintf(stderr, "[Audio] Opened SDL2 audio @ %d Hz (samples=%u, N64=%u Hz)\n",
                    have.freq, have.samples, g_audio_freq);
        } else {
            fprintf(stderr, "[Audio] Failed to open SDL2 audio: %s\n", SDL_GetError());
        }
        fflush(stderr);
    }

    void audio_set_frequency(uint32_t freq) {
        audio_open(freq);
    }

    void audio_queue_samples(int16_t* samples, size_t sample_count) {
        // For tests: V8_AUDIO=file keeps what the game plays, in stereo and 16 bits.
        static FILE* const kept = std::getenv("V8_AUDIO") ? std::fopen(std::getenv("V8_AUDIO"), "wb") : nullptr;
        if (kept != nullptr && samples != nullptr) {
            for (size_t i = 0; i < sample_count; i++) std::fwrite(&samples[i ^ 1], 2, 1, kept);
            std::fflush(kept);
        }
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        if (g_audio_dev == 0 || !samples || sample_count < 2 || v8_catching_up()) return;
        size_t num_frames = sample_count / 2;

        // If ring buffer ever exceeds 220ms (e.g. window drag/stall), smoothly trim to 60ms without hard-silencing
        const size_t max_frames = (g_audio_freq * 220) / 1000;
        const size_t trim_target = (g_audio_freq * 60) / 1000;
        if (g_ring_count + num_frames > max_frames && g_ring_count > trim_target) {
            size_t drop = g_ring_count - trim_target;
            g_ring_read = (g_ring_read + drop) % kRingCapacity;
            g_ring_count -= drop;
            g_audio_overflows++;
        }

        // Swap stereo pair ordering from N64 32-bit word-swapped RDRAM (R, L -> L, R)
        for (size_t i = 0; i < num_frames; i++) {
            if (g_ring_count >= kRingCapacity) {
                g_ring_read = (g_ring_read + 1) % kRingCapacity;
                g_ring_count--;
            }
            g_ring[g_ring_write * 2 + 0] = samples[i * 2 + 1];
            g_ring[g_ring_write * 2 + 1] = samples[i * 2 + 0];
            g_ring_write = (g_ring_write + 1) % kRingCapacity;
            g_ring_count++;
        }
    }

    size_t audio_get_frames_remaining() {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        if (g_audio_dev == 0) return 0;
        // Maintain a ~45 ms (~2.7 VI frame) anti-underrun safety cushion so libmus PLL locks smoothly
        // around ~55-60 ms total latency with zero pops or sample-count oscillation.
        const size_t cushion_frames = (g_audio_freq * 45) / 1000;
        return (g_ring_count > cushion_frames) ? (g_ring_count - cushion_frames) : 0;
    }
}

namespace v8 {
    void log_audio_stats() {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        double ms = (g_audio_freq > 0) ? (1000.0 * g_ring_count / g_audio_freq) : 0.0;
        fprintf(stderr, "[Audio] buf=%zu frames (%.1f ms @ %u Hz), underruns=%llu, overflows=%llu\n",
                g_ring_count, ms, g_audio_freq,
                (unsigned long long)g_audio_underruns, (unsigned long long)g_audio_overflows);
    }
}

// ---------- Input (SDL2 Keyboard + Gamepad) ----------
namespace {
    // N64 button bitmasks
    constexpr uint16_t N64_C_RIGHT = 0x0001;
    constexpr uint16_t N64_C_LEFT  = 0x0002;
    constexpr uint16_t N64_C_DOWN  = 0x0004;
    constexpr uint16_t N64_C_UP    = 0x0008;
    constexpr uint16_t N64_R       = 0x0010;
    constexpr uint16_t N64_L       = 0x0020;
    constexpr uint16_t N64_D_RIGHT = 0x0100;
    constexpr uint16_t N64_D_LEFT  = 0x0200;
    constexpr uint16_t N64_D_DOWN  = 0x0400;
    constexpr uint16_t N64_D_UP    = 0x0800;
    constexpr uint16_t N64_START   = 0x1000;
    constexpr uint16_t N64_Z       = 0x2000;
    constexpr uint16_t N64_B       = 0x4000;
    constexpr uint16_t N64_A       = 0x8000;

    std::mutex g_input_mutex;
    uint16_t g_p1_buttons = 0;
    float g_p1_x = 0.0f;
    float g_p1_y = 0.0f;
    SDL_GameController* g_pad = nullptr;
    std::atomic<uint32_t> g_typing_until{ 0 };

    // Test input by what is on the screen: V8_INPUT="@STEP/STEP/...". "text<1000,8000" presses those buttons in turn until the text is
    // drawn, and "text>0400,8000:30" waits for the text and then presses them once. A number with w only waits: "w200".
    void scripted_steps(const char* script, uint16_t& buttons) {
        struct Step { std::string text; bool until; std::vector<std::string> keys; };
        static const std::vector<Step> steps = [&] {
            std::vector<Step> list;
            std::stringstream all(script + 1);
            for (std::string one; std::getline(all, one, '/');) {
                const size_t place = one.find_first_of("<>");
                if (place == std::string::npos) continue;
                Step step{ one.substr(0, place), one[place] == '<', {} };
                std::stringstream keys(one.substr(place + 1));
                for (std::string key; std::getline(keys, key, ',');) step.keys.push_back(key);
                list.push_back(step);
            }
            return list;
        }();
        static size_t at = 0, key = 0;
        static int wait = 40, held = 0;
        static unsigned mask = 0;
        buttons = 0;
        if (held > 0) { held--; buttons = uint16_t(mask); return; }
        if (at >= steps.size()) return;
        const Step& step = steps[at];
        const bool seen = step.text.empty() || v8::text_seen(step.text);
        if (step.until && seen) { at++; key = 0; wait = 100; return; }
        if (!step.until && key == 0 && !seen) { wait = 100; return; } // The menus take a while to come in
        if (wait > 0) { wait--; return; }
        if (key >= step.keys.size()) {
            key = 0;
            if (!step.until) { at++; wait = 100; return; }
        }
        if (step.keys.empty()) return;
        const std::string& one = step.keys[key++];
        if (key == 1 && !step.until) v8::forget_texts();
        if (one[0] == 'w') { wait = std::atoi(one.c_str() + 1); return; }
        int length = 6;
        std::sscanf(one.c_str(), "%x:%d", &mask, &length);
        held = length;
        wait = 30;
    }

    // Test input: V8_INPUT="100:8000,300:0100:20" holds each button mask (hexadecimal) from that tick, for 6 ticks unless a length is given.
    bool scripted_input(uint16_t& buttons, float& x, float& y) {
        static const char* script = std::getenv("V8_INPUT");
        if (!script) return false;
        static int tick = 0;
        tick++;
        buttons = 0;
        if (*script == '@') scripted_steps(script, buttons);
        else for (const char* p = script; p && *p; p = std::strchr(p, ','), p = p ? p + 1 : nullptr) {
            int start = 0, length = 6;
            unsigned mask = 0;
            if (std::sscanf(p, "%d:%x:%d", &start, &mask, &length) >= 2 && tick >= start && tick < start + length) buttons |= uint16_t(mask);
        }
        x = (buttons & N64_D_RIGHT) ? 1.0f : (buttons & N64_D_LEFT) ? -1.0f : 0.0f;
        y = (buttons & N64_D_UP) ? 1.0f : (buttons & N64_D_DOWN) ? -1.0f : 0.0f;
        return true;
    }

    void input_poll() {
        {
            std::lock_guard<std::mutex> lock(g_input_mutex);
            if (scripted_input(g_p1_buttons, g_p1_x, g_p1_y)) return;
        }
        if (std::getenv("V8_DEMO_CAPTURE") && !v8::g_auto_gameplay_test) {
            static int tick = 0;
            std::lock_guard<std::mutex> lock(g_input_mutex);
            g_p1_buttons = (++tick >= 20 && tick <= 28) ? N64_A : 0;
            return;
        }
        if (v8::g_auto_gameplay_test) {
            static int poll_tick = 0;
            poll_tick++;
            std::lock_guard<std::mutex> lock(g_input_mutex);
            v8::autopilot(poll_tick, g_p1_buttons, g_p1_x);
            g_p1_y = 0.0f;
            return;
        }
        if (v8::g_auto_options_test) {
            static int poll_tick = 0;
            poll_tick++;
            std::lock_guard<std::mutex> lock(g_input_mutex);
            uint16_t b = 0;
            float y = 0.0f;
            // Automated navigation: Controller Pak (A) -> Logos/Title (START) -> Main Menu -> Move tire DOWN to OPTIONS -> Enter OPTIONS
            if (poll_tick >= 20 && poll_tick < 26) b |= N64_A;
            else if (poll_tick >= 180 && poll_tick < 186) b |= N64_START;
            else if (poll_tick >= 360 && poll_tick < 366) b |= N64_START;
            else if (poll_tick >= 420 && poll_tick < 426) b |= N64_START;
            else if (poll_tick >= 500 && poll_tick < 505) { b |= N64_D_DOWN; y = -1.0f; } // -> 2 PLAYER
            else if (poll_tick >= 560 && poll_tick < 565) { b |= N64_D_DOWN; y = -1.0f; } // -> MULTI PLAYER
            else if (poll_tick >= 620 && poll_tick < 625) { b |= N64_D_DOWN; y = -1.0f; } // -> OPTIONS!
            else if (poll_tick >= 720 && poll_tick < 726) { b |= N64_A; }                 // Enter OPTIONS!
            else if (poll_tick >= 800 && poll_tick < 805) { b |= N64_D_DOWN; y = -1.0f; } // Move inside OPTIONS
            g_p1_buttons = b;
            g_p1_x = 0.0f;
            g_p1_y = y;
            return;
        }
        if (v8::g_headless_cpu_test) {
            static int poll_tick = 0;
            poll_tick++;
            std::lock_guard<std::mutex> lock(g_input_mutex);
            // Periodically pulse A/START to advance through Title -> Main Menu -> Car Select -> Arena in CPU-only test
            bool pulse_a = (poll_tick >= 40) && ((poll_tick % 45) < 5);
            bool pulse_start = (poll_tick >= 80) && ((poll_tick % 90) >= 20) && ((poll_tick % 90) < 25);
            g_p1_buttons = (pulse_a ? N64_A : 0) | (pulse_start ? N64_START : 0);
            g_p1_x = 0.0f;
            g_p1_y = 0.0f;
            return;
        }
        // State updated from SDL event loop on main thread; also read keyboard/controller safely.
        const Uint8* ks = SDL_GetKeyboardState(nullptr);
#ifdef _WIN32
        if (v8::notices::writing() || SDL_GetTicks() < g_typing_until) ks = nullptr;
#endif
        uint16_t btns = 0;
        float sx = 0.0f, sy = 0.0f;
        int combo = 0; // Of the selected weapon: 1, 2 and 3 in the keyboard; the two sticks and BACK in the controller

        if (ks) {
            for (int i = 0; i < 3; i++) if (ks[SDL_SCANCODE_1 + i]) combo = i + 1;
            if (ks[SDL_SCANCODE_LEFT]  || ks[SDL_SCANCODE_A]) sx -= 1.0f;
            if (ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D]) sx += 1.0f;
            if (ks[SDL_SCANCODE_UP]    || ks[SDL_SCANCODE_W]) sy += 1.0f;
            if (ks[SDL_SCANCODE_DOWN]  || ks[SDL_SCANCODE_S]) sy -= 1.0f;

            if (ks[SDL_SCANCODE_RETURN] || ks[SDL_SCANCODE_SPACE]) btns |= N64_START;
            if (ks[SDL_SCANCODE_Z] || ks[SDL_SCANCODE_K])          btns |= N64_A;      // Gas / Confirm
            if (ks[SDL_SCANCODE_X] || ks[SDL_SCANCODE_J])          btns |= N64_B;      // Brake / Reverse / Back
            if (ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT] || ks[SDL_SCANCODE_LCTRL]) btns |= N64_Z; // Fire weapon
            if (ks[SDL_SCANCODE_Q])                                btns |= N64_L;
            if (ks[SDL_SCANCODE_E])                                btns |= N64_R;
            if (ks[SDL_SCANCODE_I])                                btns |= N64_C_UP;
            if (ks[SDL_SCANCODE_M])                                btns |= N64_C_DOWN;
            if (ks[SDL_SCANCODE_U])                                btns |= N64_C_LEFT;
            if (ks[SDL_SCANCODE_O])                                btns |= N64_C_RIGHT;
        }

        if (g_pad && SDL_GameControllerGetAttached(g_pad)) {
            auto axis = [&](SDL_GameControllerAxis a) -> float {
                int16_t v = SDL_GameControllerGetAxis(g_pad, a);
                float f = v / 32767.0f;
                return (std::fabs(f) < 0.15f) ? 0.0f : f;
            };
            float gx = axis(SDL_CONTROLLER_AXIS_LEFTX);
            float gy = -axis(SDL_CONTROLLER_AXIS_LEFTY);
            if (std::fabs(gx) > std::fabs(sx)) sx = gx;
            if (std::fabs(gy) > std::fabs(sy)) sy = gy;

            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_A))             btns |= N64_A;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_B) ||
                SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_X))             btns |= N64_B;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_START))         btns |= N64_START;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER))  btns |= N64_L;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) btns |= N64_R;
            if (SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 8000 ||
                SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 8000) btns |= N64_Z;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP))       btns |= N64_D_UP;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN))     btns |= N64_D_DOWN;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT))     btns |= N64_D_LEFT;
            if (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT))    btns |= N64_D_RIGHT;
            constexpr SDL_GameControllerButton combos[] = { SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_BACK };
            for (int i = 0; i < 3; i++) if (SDL_GameControllerGetButton(g_pad, combos[i])) combo = i + 1;
            float rx = axis(SDL_CONTROLLER_AXIS_RIGHTX);
            float ry = axis(SDL_CONTROLLER_AXIS_RIGHTY);
            if (rx > 0.5f)  btns |= N64_C_RIGHT;
            if (rx < -0.5f) btns |= N64_C_LEFT;
            if (ry > 0.5f)  btns |= N64_C_DOWN;
            if (ry < -0.5f) btns |= N64_C_UP;
        }
        static int held_combo = 0;
        if (combo != held_combo && combo != 0) v8_request_combo(combo);
        held_combo = combo;

        std::lock_guard<std::mutex> lock(g_input_mutex);
        g_p1_buttons = btns;
        g_p1_x = sx;
        g_p1_y = sy;
    }

    bool input_get(int controller_num, uint16_t* buttons, float* x, float* y) {
        *buttons = 0;
        *x = *y = 0.0f;
        // The buttons of the other players come from the network, but the game has to see their controllers.
        // Tests: with V8_PADS=2 there are two controllers, and the second one repeats the buttons of the first. With 2x, left is right.
        static const char* pads = std::getenv("V8_PADS");
        const bool repeated = pads != nullptr && controller_num < pads[0] - '0';
        if (controller_num != 0 && !repeated) return controller_num < v8::net::players();
        std::lock_guard<std::mutex> lock(g_input_mutex);
        *buttons = g_p1_buttons;
        *x = g_p1_x;
        *y = g_p1_y;
        if (repeated && pads[1] == 'x' && (controller_num & 1) != 0) *buttons = (*buttons & ~0x300) | (*buttons & 0x200) >> 1 | (*buttons & 0x100) << 1;
        if (v8::net::active()) v8::net::capture(*buttons, *x, *y);
        return true;
    }

    void input_set_rumble(int controller_num, bool rumble) {
        if (controller_num == 0 && g_pad && SDL_GameControllerGetAttached(g_pad)) {
            SDL_GameControllerRumble(g_pad, rumble ? 0x8000 : 0, rumble ? 0x8000 : 0, 100);
        }
    }

    ultramodern::input::connected_device_info_t input_device_info(int controller_num) {
        if (controller_num == 0) {
            return { ultramodern::input::Device::Controller, ultramodern::input::Pak::RumblePak };
        }
        static const char* pads = std::getenv("V8_PADS");
        if (controller_num < v8::net::players() || (pads != nullptr && controller_num < pads[0] - '0')) return { ultramodern::input::Device::Controller, ultramodern::input::Pak::None };
        return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
    }
}

// ---------- RSP Dispatch ----------
namespace {
    RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
        if (task && task->t.type == M_AUDTASK) {
            return n_aspMain_rsp;
        }
        fprintf(stderr, "[RSP] Unhandled task type=%u ucode=0x%08X\n",
                task ? task->t.type : 0, task ? task->t.ucode : 0);
        fflush(stderr);
        return nullptr;
    }
}

// ---------- Window / GFX Loop ----------
namespace {
    SDL_Window* g_window = nullptr;
    bool g_fullscreen = false;

    void* create_gfx() {
        if (v8::g_dump_dl_only) {
            return nullptr;
        }
        SDL_SetMainReady();
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
            fprintf(stderr, "[SDL] Init failed: %s\n", SDL_GetError());
            std::exit(EXIT_FAILURE);
        }
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (SDL_IsGameController(i)) {
                g_pad = SDL_GameControllerOpen(i);
                if (g_pad) {
                    fprintf(stderr, "[Input] Opened gamepad: %s\n", SDL_GameControllerName(g_pad));
                    break;
                }
            }
        }
        audio_open(32000);
        return nullptr;
    }

    ultramodern::renderer::WindowHandle create_window(void*) {
        if (v8::g_dump_dl_only) {
            ultramodern::renderer::WindowHandle handle{};
            return handle;
        }
        const int display = std::clamp(v8::g_display, 0, std::max(SDL_GetNumVideoDisplays() - 1, 0));
        g_window = SDL_CreateWindow(
            V8_GAME_NAME ": Recompiled (N64)",
            SDL_WINDOWPOS_CENTERED_DISPLAY(display), SDL_WINDOWPOS_CENTERED_DISPLAY(display),
            v8::g_window_width > 0 ? v8::g_window_width : (v8::g_widescreen ? 854 : 640), v8::g_window_height,
            SDL_WINDOW_RESIZABLE | (std::getenv("V8_DEMO_CAPTURE") || std::getenv("V8_HIDDEN") ? SDL_WINDOW_HIDDEN : SDL_WINDOW_SHOWN)
        );
        if (!g_window) {
            fprintf(stderr, "[SDL] CreateWindow failed: %s\n", SDL_GetError());
            std::exit(EXIT_FAILURE);
        }

        ultramodern::renderer::WindowHandle handle{};
#if defined(_WIN32)
        SDL_SysWMinfo wm{};
        SDL_VERSION(&wm.version);
        if (SDL_GetWindowWMInfo(g_window, &wm)) {
            handle.window = wm.info.win.window;
            handle.thread_id = GetCurrentThreadId();
        }
#else
        handle = g_window;
#endif
        return handle;
    }

#ifdef _WIN32
    // In a network match, T starts a message, Enter sends it and Esc cancels it. True if the event was for that.
    bool chat_event(const SDL_Event& ev) {
        namespace chat = v8::notices;
        static uint32_t opened = 0;
        if (!chat::writing()) {
            // When the key is released, so that its letter isn't the first of the message.
            if (ev.type != SDL_KEYUP || ev.key.keysym.sym != SDLK_t || !v8::net::ready()) return false;
            chat::write(true);
            opened = SDL_GetTicks();
            SDL_StartTextInput();
            return true;
        }
        if (ev.type == SDL_TEXTINPUT) {
            // The letter of the key that opened it may arrive a bit later.
            if (SDL_GetTicks() - opened > 80 || SDL_toupper(ev.text.text[0]) != 'T') chat::type(ev.text.text);
            return true;
        }
        if (ev.type == SDL_KEYUP) return true;
        if (ev.type != SDL_KEYDOWN) return false;
        const SDL_Keycode key = ev.key.keysym.sym;
        if (key == SDLK_BACKSPACE) chat::erase();
        else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) chat::send();
        else if (key == SDLK_ESCAPE) chat::write(false);
        g_typing_until = SDL_GetTicks() + 300; // The key that ends the message isn't for the game
        return true;
    }
#endif

    void update_gfx(void*) {
        if (v8::g_dump_dl_only) {
            SDL_Delay(5);
            return;
        }
#ifdef _WIN32
        if (v8::net::active() && g_window) {
            SDL_SysWMinfo wm{};
            SDL_VERSION(&wm.version);
            if (SDL_GetWindowWMInfo(g_window, &wm)) v8::notices::update(wm.info.win.window);
        }
#endif
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
#ifdef _WIN32
            if (chat_event(ev)) continue;
#endif
            switch (ev.type) {
                case SDL_QUIT:
                    ultramodern::quit();
                    break;
                case SDL_KEYDOWN:
                    if (ev.key.keysym.sym == SDLK_F10 && !ev.key.repeat) {
                        auto cfg = ultramodern::renderer::get_graphics_config();
                        const bool classic = cfg.rr_option != ultramodern::renderer::RefreshRate::Original;
                        cfg.rr_option = classic ? ultramodern::renderer::RefreshRate::Original
                                                : ultramodern::renderer::RefreshRate::Manual;
                        ultramodern::renderer::set_graphics_config(cfg);
                        SDL_SetWindowTitle(g_window, classic ? V8_GAME_NAME ": Recompiled (N64) - Classic"
                                                           : V8_GAME_NAME ": Recompiled (N64) - 60 FPS");
                    } else if (ev.key.keysym.sym == SDLK_F11 ||
                        (ev.key.keysym.sym == SDLK_RETURN && (ev.key.keysym.mod & KMOD_ALT))) {
                        g_fullscreen = !g_fullscreen;
                        auto cfg = ultramodern::renderer::get_graphics_config();
                        cfg.wm_option = g_fullscreen
                            ? ultramodern::renderer::WindowMode::Fullscreen
                            : ultramodern::renderer::WindowMode::Windowed;
                        ultramodern::renderer::set_graphics_config(cfg);
                    } else if (ev.key.keysym.sym == SDLK_ESCAPE) {
                        ultramodern::quit();
                    }
                    break;
                case SDL_CONTROLLERDEVICEADDED:
                    if (!g_pad && SDL_IsGameController(ev.cdevice.which)) {
                        g_pad = SDL_GameControllerOpen(ev.cdevice.which);
                    }
                    break;
                case SDL_CONTROLLERDEVICEREMOVED:
                    if (g_pad && ev.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pad))) {
                        SDL_GameControllerClose(g_pad);
                        g_pad = nullptr;
                    }
                    break;
            }
        }
    }

    void on_vi() {}

    void on_gfx_init() {
        fprintf(stderr, "[V8] Graphics initialized, starting " V8_GAME_NAME "!\n");
        fflush(stderr);
        recomp::start_game(V8_U8(V8_GAME_ID), "");
    }

    void show_message_box(const char* msg) {
        fprintf(stderr, "[ERROR] %s\n", msg);
        fflush(stderr);
        if (std::getenv("V8_DEMO_CAPTURE")) return; // Hidden tests: only in the log
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, V8_GAME_NAME ": Recompiled", msg, g_window);
    }

    std::string get_thread_name(const OSThread* t) {
        return "V8Thread_" + std::to_string(t ? t->id : 0);
    }

    // Where the ROMs are usually left
    std::filesystem::path find_file(const std::string& name, const std::string& folder) {
        for (const std::string& path : { name, folder + name, "../" + name, "../" + folder + name, "../../" + folder + name }) {
            if (std::filesystem::exists(path)) return path;
        }
        return {};
    }

    std::filesystem::path find_rom_path(int argc, char** argv) {
        for (int i = 1; i < argc; i++) {
            if (std::strcmp(argv[i], "--api") == 0 || std::strcmp(argv[i], "--size") == 0 || std::strcmp(argv[i], "--display") == 0 || std::strcmp(argv[i], "--detail") == 0) {
                i++;
                continue;
            }
            if (std::strcmp(argv[i], "--dump-dl") == 0 || std::strcmp(argv[i], "--headless-test") == 0 || std::strcmp(argv[i], "--test-options") == 0 || std::strcmp(argv[i], "--test-gameplay") == 0) {
                continue;
            }
            if (argv[i][0] != '-') {
                std::filesystem::path p = argv[i];
#ifdef _WIN32
                // With any letter, and not only the ones of the language of the computer
                int count = 0;
                if (wchar_t** all = CommandLineToArgvW(GetCommandLineW(), &count)) {
                    if (count == argc) p = all[i];
                    LocalFree(all);
                }
#endif
                if (std::filesystem::exists(p)) return p;
            }
        }
        return find_file(V8_GAME_ROM, V8_GAME_FOLDER);
    }

    bool compute_file_xxh3(const std::filesystem::path& path, uint64_t& hash_out) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f) return false;
        auto sz = f.tellg();
        if (sz <= 0) return false;
        f.seekg(0);
        std::vector<uint8_t> buf(static_cast<size_t>(sz));
        if (!f.read(reinterpret_cast<char*>(buf.data()), sz)) return false;
        hash_out = XXH3_64bits(buf.data(), buf.size());
        return true;
    }
}

#ifdef _WIN32
// The two games are programs that go together in the same folder.
static std::filesystem::path program_beside(const wchar_t* name) {
    wchar_t own[1024] = {};
    GetModuleFileNameW(nullptr, own, 1024);
    const std::filesystem::path path = std::filesystem::path(own).parent_path() / name;
    std::error_code error;
    return std::filesystem::exists(path, error) ? path : std::filesystem::path();
}

static bool open_program(const std::filesystem::path& program, const std::wstring& options) {
    std::wstring line = L"\"" + program.wstring() + L"\" " + options;
    STARTUPINFOW start{ sizeof(start) };
    start.dwFlags = STARTF_USESTDHANDLES; // Wherever the messages of this one go
    start.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

static LONG WINAPI v8_crash_handler(EXCEPTION_POINTERS* ep) {
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    void* addr = ep->ExceptionRecord->ExceptionAddress;
    fprintf(stderr, "\n[CRASH] Exception 0x%08lX at %p", code, addr);
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
        fprintf(stderr, " (access %s addr %p)",
                ep->ExceptionRecord->ExceptionInformation[0] ? "WRITE" : "READ",
                (void*)ep->ExceptionRecord->ExceptionInformation[1]);
    }
    fprintf(stderr, "\n");
    HANDLE proc = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    SymInitialize(proc, nullptr, TRUE);
    void* frames[32];
    USHORT n = CaptureStackBackTrace(0, 32, frames, nullptr);
    char sym_buf[sizeof(SYMBOL_INFO) + 256];
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(sym_buf);
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    for (USHORT i = 0; i < n; i++) {
        DWORD64 disp = 0;
        if (SymFromAddr(proc, (DWORD64)frames[i], &disp, sym)) {
            IMAGEHLP_LINE64 line{};
            line.SizeOfStruct = sizeof(line);
            DWORD line_disp = 0;
            if (SymGetLineFromAddr64(proc, (DWORD64)frames[i], &line_disp, &line)) {
                fprintf(stderr, "  #%02u %s+0x%llX (%s:%lu)\n", i, sym->Name, (unsigned long long)disp, line.FileName, line.LineNumber);
            } else {
                fprintf(stderr, "  #%02u %s+0x%llX\n", i, sym->Name, (unsigned long long)disp);
            }
        } else {
            fprintf(stderr, "  #%02u %p\n", i, frames[i]);
        }
    }
    fflush(stderr);
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    SetUnhandledExceptionFilter(v8_crash_handler);
    // There is no console. The messages go to a file, unless they were already sent somewhere.
    const std::filesystem::path log_dir = std::filesystem::current_path() / "v8_userdata";
    std::error_code log_error;
#ifdef V8_SECOND
    // Its launcher is the one of the first game.
    if (const auto first = program_beside(V8_FIRST_PROGRAM); argc == 1 && !first.empty() && open_program(first, L"--second")) return 0;
#endif
    std::filesystem::create_directories(log_dir, log_error);
    FILE* log = nullptr;
    if (_get_osfhandle(_fileno(stderr)) < 0) {
#ifdef V8_SECOND
        const wchar_t* const name = L"log_2nd.txt"; // The launcher may still have the other one open
#else
        const wchar_t* const name = L"log.txt";
#endif
        _wfreopen_s(&log, (log_dir / name).c_str(), L"w", stderr);
    }
#endif
    fprintf(stderr, "=== " V8_GAME_NAME " (USA) N64 Static Recompilation ===\n");
    fflush(stderr);

    std::filesystem::path rom_path = find_rom_path(argc, argv);
#ifdef _WIN32
    // Without options, they are chosen in the launcher.
    v8::launcher::Settings settings;
    const bool second = argc == 2 && std::strcmp(argv[1], "--second") == 0, launcher = argc == 1 || second;
    if (std::getenv("V8_ENGLISH")) v8::set_language(v8::Language::English); // For tests: otherwise it's chosen in the launcher.
    if (launcher) {
        const std::filesystem::path other = program_beside(V8_SECOND_PROGRAM);
#ifdef V8_SECOND
        settings.rom[1] = rom_path;
#else
        settings.rom[0] = rom_path;
        settings.rom[1] = find_file(V8_SECOND_ROM, V8_SECOND_FOLDER);
#endif
        if (!v8::launcher::run(log_dir, other, second, settings)) return 0;
        rom_path = settings.rom[settings.second];
        v8::set_language(settings.spanish ? v8::Language::Spanish : v8::Language::English);
        v8::g_widescreen = settings.widescreen;
        v8::g_display = settings.display;
        const int height = v8::launcher::kWindowHeights[settings.window == v8::launcher::kFullscreen ? 0 : settings.window];
        v8::g_window_height = height;
        v8::g_window_width = settings.widescreen ? (height * 16 + 8) / 9 / 2 * 2 : height * 4 / 3;
#ifndef V8_SECOND
        if (settings.second) {
            if (settings.playing) return 0; // It has been open since the room
            return open_program(other, v8::launcher::second_options(settings)) ? 0 : 1;
        }
#endif
        // The mode is part of the game's state, so it has to be the same for everybody in a network match.
        v8_set_initial_resolution(settings.detail == 0 && !v8::net::active() ? 0 : 2);
    }
#endif
    if (rom_path.empty()) {
        fprintf(stderr, "ERROR: Could not find '" V8_GAME_ROM "'. Pass its path as an argument.\n");
        return 1;
    }
    fprintf(stderr, "[V8] Using ROM: %s\n", rom_path.string().c_str());

    uint64_t rom_hash = 0;
    if (!compute_file_xxh3(rom_path, rom_hash)) {
        fprintf(stderr, "ERROR: Failed to read ROM file.\n");
        return 1;
    }
    fprintf(stderr, "[V8] ROM XXH3-64: 0x%016llX\n", (unsigned long long)rom_hash);
    fflush(stderr);

    std::filesystem::path cfg_dir = std::filesystem::current_path() / "v8_userdata";
    std::filesystem::create_directories(cfg_dir);
    recomp::register_config_path(cfg_dir);
    if (!v8::net::active()) { // The room has already read them
        v8::save::open(cfg_dir);
        v8::mods::offer(cfg_dir);
    }

    v8::register_overlays();

    recomp::GameEntry entry{};
    entry.rom_hash = rom_hash;
    entry.internal_name = "VIGILANTE 8";
    entry.display_name = V8_GAME_NAME " (USA)";
    entry.game_id = V8_U8(V8_GAME_ID);
    entry.mod_game_id = V8_GAME_ID;
    entry.save_type = recomp::SaveType::AllowAll;
    entry.is_enabled = true;
    entry.entrypoint_address = static_cast<gpr>(static_cast<int32_t>(0x80125800));
    entry.entrypoint = recomp_entrypoint;
    recomp::register_game(entry);

    // Ensure the ROM is stored in config_dir for librecomp
    if (!recomp::is_rom_valid(V8_U8(V8_GAME_ID))) {
        auto res = recomp::select_rom(rom_path, V8_U8(V8_GAME_ID));
        if (res != recomp::RomValidationError::Good) {
            fprintf(stderr, "ERROR: select_rom failed (%d)\n", static_cast<int>(res));
            return 1;
        }
    }

    ultramodern::renderer::GraphicsConfig gfx_cfg{};
    gfx_cfg.res_option = ultramodern::renderer::Resolution::Original;
    gfx_cfg.wm_option = ultramodern::renderer::WindowMode::Windowed;
    gfx_cfg.rr_option = ultramodern::renderer::RefreshRate::Manual;
    gfx_cfg.hr_option = ultramodern::renderer::HUDRatioMode::Original;
    gfx_cfg.api_option = ultramodern::renderer::GraphicsApi::Vulkan;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--dump-dl") == 0) {
            v8::g_dump_dl_only = true;
        } else if (std::strcmp(argv[i], "--headless-test") == 0) {
            v8::g_dump_dl_only = true;
            v8::g_headless_cpu_test = true;
        } else if (std::strcmp(argv[i], "--test-options") == 0) {
            v8::g_auto_options_test = true;
        } else if (std::strcmp(argv[i], "--test-gameplay") == 0) {
            v8::g_auto_gameplay_test = true;
        } else if (std::strcmp(argv[i], "--classic") == 0) {
            gfx_cfg.rr_option = ultramodern::renderer::RefreshRate::Original;
        } else if (std::strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            int w = 0, h = 0;
            if (std::sscanf(argv[++i], "%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) {
                v8::g_window_width = w;
                v8::g_window_height = h;
            }
        } else if (std::strcmp(argv[i], "--display") == 0 && i + 1 < argc) {
            v8::g_display = std::atoi(argv[++i]) - 1;
        } else if (std::strcmp(argv[i], "--detail") == 0 && i + 1 < argc) {
            const int detail = std::atoi(argv[++i]); // As in the launcher
            v8_set_initial_resolution(detail == 0 ? 0 : 2);
            if (detail == 2) gfx_cfg.res_option = ultramodern::renderer::Resolution::Original2x;
        } else if (std::strcmp(argv[i], "--fullscreen") == 0) {
            g_fullscreen = true;
            gfx_cfg.wm_option = ultramodern::renderer::WindowMode::Fullscreen;
        } else if (std::strcmp(argv[i], "--english") == 0) {
            v8::set_language(v8::Language::English);
        } else if (std::strcmp(argv[i], "--4:3") == 0) {
            v8::g_widescreen = false;
        } else if (std::strcmp(argv[i], "--api") == 0 && i + 1 < argc) {
            if (std::strcmp(argv[i + 1], "vulkan") == 0) gfx_cfg.api_option = ultramodern::renderer::GraphicsApi::Vulkan;
            else if (std::strcmp(argv[i + 1], "d3d12") == 0) gfx_cfg.api_option = ultramodern::renderer::GraphicsApi::D3D12;
            i++;
        }
    }
#ifdef _WIN32
    if (launcher) {
        if (settings.detail == 2) gfx_cfg.res_option = ultramodern::renderer::Resolution::Original2x;
        if (settings.classic) gfx_cfg.rr_option = ultramodern::renderer::RefreshRate::Original;
        if (settings.window == v8::launcher::kFullscreen) {
            g_fullscreen = true;
            gfx_cfg.wm_option = ultramodern::renderer::WindowMode::Fullscreen;
        }
    }
#endif
    gfx_cfg.msaa_option = ultramodern::renderer::Antialiasing::None;
    gfx_cfg.ar_option = v8::g_widescreen ? ultramodern::renderer::AspectRatio::Expand
                                        : ultramodern::renderer::AspectRatio::Original;
    gfx_cfg.rr_manual_value = 60;
    gfx_cfg.hpfb_option = ultramodern::renderer::HighPrecisionFramebuffer::Off;
    gfx_cfg.ds_option = 1;
    ultramodern::renderer::set_graphics_config(gfx_cfg);

    v8::net::Config net_cfg{};
    if (const char* text = std::getenv("V8_NET"); text && !v8::net::active() && v8::net::parse(text, net_cfg) && !(v8::net::start(net_cfg) && v8::net::wait_ready(120))) {
        fprintf(stderr, "ERROR: could not open the network match.\n");
        return 1;
    }
#if defined(_WIN32) && defined(V8_SECOND)
    // The launcher opened it to keep the room, and the match goes on with the same connection.
    for (int i = 1; i < argc; i++) if (std::strcmp(argv[i], "--room") == 0 && !v8::room::serve()) return 0;
#endif
    if (v8::net::ready()) v8::mods::use(v8::net::items());

    recomp::Configuration cfg{};
    cfg.argc = argc;
    cfg.argv = argv;
    cfg.project_version = recomp::Version(0, 1, 0);
    cfg.rsp_callbacks = {
        .get_rsp_microcode = get_rsp_microcode,
    };
    cfg.renderer_callbacks = {
        .create_render_context = v8::create_render_context,
    };
    cfg.audio_callbacks = {
        .queue_samples = audio_queue_samples,
        .get_frames_remaining = audio_get_frames_remaining,
        .set_frequency = audio_set_frequency,
    };
    cfg.input_callbacks = {
        .poll_input = input_poll,
        .get_input = input_get,
        .set_rumble = input_set_rumble,
        .get_connected_device_info = input_device_info,
    };
    cfg.gfx_callbacks = {
        .create_gfx = create_gfx,
        .create_window = create_window,
        .update_gfx = update_gfx,
    };
    cfg.events_callbacks = {
        .vi_callback = on_vi,
        .gfx_init_callback = on_gfx_init,
    };
    cfg.error_handling_callbacks = {
        .message_box = show_message_box,
    };
    cfg.threads_callbacks = {
        .get_game_thread_name = get_thread_name,
    };

    recomp::start(cfg);
    v8::net::stop();

    if (g_audio_dev != 0) SDL_CloseAudioDevice(g_audio_dev);
    if (g_pad) SDL_GameControllerClose(g_pad);
    if (g_window) SDL_DestroyWindow(g_window);
    SDL_Quit();
    return 0;
}

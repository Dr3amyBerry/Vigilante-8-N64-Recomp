#include "v8_hooks.h"
#include "v8_dlls.h"
#include "v8_i18n.h"
#include "v8_autopilot.h"
#include "v8_net.h"
#if __has_include("v8_combos.h")
#include "v8_combos.h"
#endif
#include "librecomp/overlays.hpp"
#include "ultramodern/ultramodern.hpp"

extern "C" void yield_self_1ms(uint8_t* rdram);
extern "C" void func_801280C0(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80138364(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_8012ECD4(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80133FCC(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80134E14(uint8_t* rdram, recomp_context* ctx);

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <cstring>
#include <string>
#include <unordered_map>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

namespace {
    std::mutex g_dll_mutex;
    // Per-thread pending DLL path between LoadDLL entry (0x80128F5C) and exit (0x80129068)
    thread_local std::string g_pending_dll_path;

    struct LoadedDll {
        uint32_t section_rom;
        uint32_t size;
        std::string name;
    };
    std::unordered_map<uint32_t, LoadedDll> g_loaded_dlls;

    std::string read_n64_cstring(const uint8_t* rdram, uint32_t addr, size_t max_len = 128) {
        std::string out;
        if (addr == 0) return out;
        for (size_t i = 0; i < max_len; i++) {
            uint8_t c = MEM_BU(i, (int64_t)(int32_t)addr);
            if (c == 0) break;
            out.push_back(static_cast<char>(c));
        }
        return out;
    }

    std::string to_upper_ascii(std::string s) {
        for (char& c : s) {
            if (c == '/') c = '\\';
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return s;
    }

    const V8DllSectionInfo* find_dll_info(const std::string& path) {
        std::string norm = to_upper_ascii(path);
        // Strip leading backslash if present
        while (!norm.empty() && norm[0] == '\\') norm.erase(norm.begin());
        for (int i = 0; i < V8_NUM_DLLS; i++) {
            if (to_upper_ascii(v8_dll_sections[i].path) == norm) {
                return &v8_dll_sections[i];
            }
        }
        // Fallback: match by basename
        auto slash = norm.find_last_of('\\');
        std::string base = (slash == std::string::npos) ? norm : norm.substr(slash + 1);
        for (int i = 0; i < V8_NUM_DLLS; i++) {
            std::string p = to_upper_ascii(v8_dll_sections[i].path);
            auto ps = p.find_last_of('\\');
            std::string pb = (ps == std::string::npos) ? p : p.substr(ps + 1);
            if (pb == base) {
                return &v8_dll_sections[i];
            }
        }
        return nullptr;
    }

    // Expansion Pak video mode shown as "Resolution" in the pause menu:
    // 0 = Normal (320 wide), 1 = High (480), 2 = Ultra (640).
    constexpr uint32_t kResolutionAddr = 0x190158u;

    int g_initial_resolution = 2;

    int default_resolution() {
        const char* value = std::getenv("V8_RESOLUTION");
#ifdef __ANDROID__
        char prop[PROP_VALUE_MAX] = {};
        if (__system_property_get("debug.v8.resolution", prop) > 0) value = prop;
#endif
        return (value && value[0] >= '0' && value[0] <= '2') ? value[0] - '0' : g_initial_resolution;
    }

    // The shell resets the mode to Normal every time it starts. Apply our default when an
    // arena loads, and keep whatever the player picked in the pause menu for the next one.
    void sync_resolution(uint8_t* rdram, const std::string& path) {
        static int resolution = default_resolution();
        static bool arena_loaded = false;
        const std::string dll = to_upper_ascii(path);
        uint8_t& mode = rdram[kResolutionAddr ^ 3u];
        if (dll.find("TERRAIN\\") != std::string::npos) {
            mode = static_cast<uint8_t>(resolution);
            arena_loaded = true;
            fprintf(stderr, "[V8] Resolution mode %d\n", resolution);
        } else if (arena_loaded && dll.find("SHELL.DLL") != std::string::npos) {
            if (mode <= 2) resolution = mode;
            arena_loaded = false;
        }
    }
}

// Has to be called before the first arena loads.
void v8_set_initial_resolution(int mode) {
    if (mode >= 0 && mode <= 2) g_initial_resolution = mode;
}

// For tests: V8_ARENA (Windows) or debug.v8.arena (Android) replaces the arena picked in the
// menu. It takes the eight letters of the module, for example DreamLnd.
static std::string test_arena() {
    const char* name = std::getenv("V8_ARENA");
#ifdef __ANDROID__
    char prop[PROP_VALUE_MAX] = {};
    if (__system_property_get("debug.v8.arena", prop) > 0) name = prop;
#endif
    return (name != nullptr && std::strlen(name) == 8) ? name : "";
}

// A quest places targets that only exist in its own arena, so play an arcade match instead.
extern "C" void v8_hook_arena_mode(uint8_t* rdram) {
    constexpr uint32_t kGameModeAddr = 0x181561u; // 0 = quest, 1 = arcade, 6 = two player quest
    if (!test_arena().empty()) rdram[kGameModeAddr ^ 3u] = 1;
}

extern "C" void v8_hook_arena(uint8_t* rdram, recomp_context* ctx) {
    const std::string name = test_arena();
    const uint32_t path = static_cast<uint32_t>(ctx->r4);
    if (name.empty() || to_upper_ascii(read_n64_cstring(rdram, path)).rfind("TERRAIN\\", 0) != 0) return;
    for (size_t i = 0; i < name.size(); i++) MEM_B(8 + i, (int64_t)(int32_t)path) = name[i];
}

extern "C" void v8_hook_load_dll_begin(uint8_t* rdram, recomp_context* ctx) {
    uint32_t path_addr = static_cast<uint32_t>(ctx->r4);
    g_pending_dll_path = read_n64_cstring(rdram, path_addr);
    fprintf(stderr, "[V8] LoadDLL(\"%s\")\n", g_pending_dll_path.c_str());
    sync_resolution(rdram, g_pending_dll_path);
    fflush(stderr);
}

extern "C" void v8_hook_load_dll_end(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    uint32_t base_vram = static_cast<uint32_t>(ctx->r2); // $v0 = loaded base address (or 0 on failure)
    if (base_vram == 0 || g_pending_dll_path.empty()) {
        fprintf(stderr, "[V8] LoadDLL failed or empty path (path=\"%s\", v0=0x%08X)\n",
                g_pending_dll_path.c_str(), base_vram);
        fflush(stderr);
        g_pending_dll_path.clear();
        return;
    }

    const V8DllSectionInfo* info = find_dll_info(g_pending_dll_path);
    if (!info) {
        fprintf(stderr, "[V8] WARNING: Unknown DLL \"%s\" loaded at 0x%08X!\n",
                g_pending_dll_path.c_str(), base_vram);
        fflush(stderr);
        g_pending_dll_path.clear();
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_dll_mutex);
        auto it = g_loaded_dlls.find(base_vram);
        if (it != g_loaded_dlls.end()) {
            unload_overlays(static_cast<int32_t>(base_vram), it->second.size);
            g_loaded_dlls.erase(it);
        }
        load_overlays(info->section_rom, static_cast<int32_t>(base_vram), info->size);
        g_loaded_dlls[base_vram] = LoadedDll{ info->section_rom, info->size, info->name };
    }

    v8::apply_dll_translation(rdram, base_vram, info->size, info->name);

    fprintf(stderr, "[V8] Registered overlay %s (rom=0x%06X, sz=0x%05X) at 0x%08X\n",
            info->name, info->section_rom, info->size, base_vram);
    fflush(stderr);
    g_pending_dll_path.clear();
}

extern "C" void v8_hook_unload_dll(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    uint32_t base_vram = static_cast<uint32_t>(ctx->r4); // $a0 = dll handle
    if (base_vram == 0) return;

    std::lock_guard<std::mutex> lock(g_dll_mutex);
    auto it = g_loaded_dlls.find(base_vram);
    if (it != g_loaded_dlls.end()) {
        fprintf(stderr, "[V8] Unloading overlay %s at 0x%08X (sz=0x%05X)\n",
                it->second.name.c_str(), base_vram, it->second.size);
        fflush(stderr);
        unload_overlays(static_cast<int32_t>(base_vram), it->second.size);
        g_loaded_dlls.erase(it);
    }
}

namespace v8 {
    // Window aspect ratio relative to 4:3. The renderer updates it every frame.
    std::atomic<float> g_view_scale{ 1.0f };
    bool display_depth(int32_t x, int32_t y, uint16_t& depth);
}

extern "C" gpr v8_hook_cull_width(uint8_t* rdram, gpr width) {
    // 0 = one player, 1 = two views on top of each other. The other split modes use
    // narrow views that RT64 doesn't widen.
    const int32_t split = MEM_W(0, (gpr)(int32_t)0x80181530);
    if (split > 1) return width;
    const float scale = v8::g_view_scale.load(std::memory_order_relaxed);
    return (gpr)(int32_t)((int32_t)width * scale);
}

extern "C" gpr v8_hook_flare_x(uint8_t* rdram, gpr x) {
    // The game only accepts 0..W. Shrink the position around the center so that a wide view fits.
    const int32_t center = MEM_W(0, (gpr)(int32_t)0x801982F8);
    const int32_t width = MEM_W(0, (gpr)(int32_t)0x801981C4);
    const int32_t wide = (int32_t)v8_hook_cull_width(rdram, width);
    if (width <= 0 || wide <= width) return x;
    return (gpr)(int32_t)(center + (int64_t)((int32_t)x - center) * width / wide);
}

static int32_t g_flare_x = 0;

extern "C" gpr v8_hook_flare_depth_x(uint8_t* rdram, gpr x) {
    g_flare_x = (int32_t)x;
    // The game's depth buffer only covers the 4:3 area. Beyond it, use the closest column.
    const int32_t center = MEM_W(0, (gpr)(int32_t)0x801982F8);
    const int32_t width = MEM_W(0, (gpr)(int32_t)0x801981C4);
    if (width <= 0) return x;
    return (gpr)(int32_t)std::max(-center, std::min((int32_t)x, width - 1 - center));
}

// The game reads the depth buffer to hide the flares behind objects. When it's not copied to memory, the
// renderer answers for that pixel, including the sides of a wide view.
extern "C" gpr v8_hook_flare_depth(uint8_t* rdram, gpr y, gpr depth) {
    const int32_t px = g_flare_x + MEM_W(0, (gpr)(int32_t)0x801982F8) + MEM_W(0, (gpr)(int32_t)0x80198300);
    const int32_t py = (int32_t)y + MEM_W(0, (gpr)(int32_t)0x801982FC) + MEM_W(0, (gpr)(int32_t)0x80198304);
    uint16_t value = 0;
    return v8::display_depth(px, py, value) ? (gpr)value : depth;
}

// The game picks the terrain cells inside the triangle formed by the camera and two far points,
// stored at sp+0x10 (x, z) and sp+0x18 (x, z). It takes them from one corner of the view per side,
// which leaves gaps when a wide view tilts. Use the most open corner of each side.
extern "C" void v8_hook_terrain_corners(uint8_t* rdram, recomp_context* ctx) {
    const gpr matrix = (gpr)(int32_t)0x80198238;
    const gpr sp = ctx->r29;
    const auto m = [&](int i) { return MEM_H(i * 2, matrix) / 4096.0f; };

    const int32_t width = MEM_W(0, (gpr)(int32_t)0x801981C4);
    const int32_t wide = (int32_t)v8_hook_cull_width(rdram, width);
    const float focal = static_cast<float>(MEM_W(0, (gpr)(int32_t)0x801981C0));
    const float forward = std::hypot(m(2), m(8));
    if (wide <= width || focal <= 0.0f || forward < 0.2f) return;

    const float fx = m(2) / forward;
    const float fz = m(8) / forward;
    const float x = (wide * 0.5f + 16.0f) / focal;
    const float y = MEM_W(0, (gpr)(int32_t)0x80198230) * 0.5f / focal;
    constexpr float kMaxOpening = 3.0f;
    float opening[2] = { 0.0f, 0.0f };   // Tangent of the angle at each side of the heading
    for (int corner = 0; corner < 4; corner++) {
        const float cx = (corner & 1) ? x : -x;
        const float cy = (corner & 2) ? y : -y;
        const float wx = m(0) * cx + m(1) * cy + m(2);
        const float wz = m(6) * cx + m(7) * cy + m(8);
        const float depth = wx * fx + wz * fz;
        const float side = wx * fz - wz * fx;
        const float open = (depth > 0.05f) ? std::fabs(side) / depth : kMaxOpening;
        float& widest = opening[side < 0.0f];
        widest = std::max(widest, std::min(open, kMaxOpening));
    }

    // Keep the depth that the game chose, in cells.
    const auto ahead = [&](int offset) { return MEM_H(offset, sp) * fx + MEM_H(offset + 4, sp) * fz; };
    const float distance = std::max(ahead(0x10), ahead(0x18));
    if (distance <= 0.0f) return;
    for (int point = 0; point < 2; point++) {
        const int offset = 0x10 + point * 8;
        const bool negative = MEM_H(offset, sp) * fz - MEM_H(offset + 4, sp) * fx < 0.0f;
        const float side = (negative ? -opening[1] : opening[0]) * distance;
        MEM_H(offset, sp) = static_cast<int16_t>(std::lround(fx * distance + fz * side));
        MEM_H(offset + 4, sp) = static_cast<int16_t>(std::lround(fz * distance - fx * side));
    }
}

// The sky is one picture repeated sideways. The game draws two copies, just enough to cover a
// 4:3 view at any heading. Add the copies that a wider view needs. Runs at the end of
// func_80141CC0, where $v1 + 0x20 is the end of the display list.
extern "C" void v8_hook_sky_panels(uint8_t* rdram, recomp_context* ctx) {
    const gpr base = (gpr)(int32_t)0x801A8EB0;   // Scale of the picture
    const gpr step = (gpr)(int32_t)0x801D20C8;   // Offset from one copy to the next
    const gpr sp = ctx->r29;

    const int32_t width = MEM_H(0x18, step);
    const float scale = MEM_H(0, base) + MEM_HU(0x20, base) / 65536.0f;
    const float panel = width * scale;
    const float focal = static_cast<float>(MEM_W(0, (gpr)(int32_t)0x801981C0));
    if (panel <= 0.0f || focal <= 0.0f) return;

    // Half of the view at the sky's distance, measured along the picture when the camera rolls.
    const float distance = std::fabs(MEM_W(0x2C, sp) / 65536.0f);
    const float half_width = v8_hook_cull_width(rdram, MEM_W(0, (gpr)(int32_t)0x801981C4)) * 0.5f;
    const float half_height = MEM_W(0, (gpr)(int32_t)0x80198230) * 0.5f;
    const float cos_roll = std::fabs(MEM_H(0x10, sp) / 4096.0f);
    const float sin_roll = std::fabs(MEM_H(0x12, sp) / 4096.0f);
    const float reach = (half_width * cos_roll + half_height * sin_roll) * distance / focal;
    const float heading = MEM_W(0x24, sp) / 65536.0f;

    int current = 1;   // The game leaves the matrix on its second copy
    for (int copy = -3; copy <= 3; copy++) {
        if (copy == 0 || copy == 1) continue;
        if (std::fabs(copy * panel - heading) >= reach + panel * 0.5f) continue;

        recomp_context call = *ctx;
        call.r4 = 0x40;
        func_801280C0(rdram, &call);   // Memory that lives until the frame is drawn
        const gpr matrix = call.r2;
        if (matrix == 0) return;
        for (int i = 0; i < 16; i++) {
            MEM_H(i * 2, matrix) = (i % 5 == 0) ? 1 : 0;
            MEM_H(0x20 + i * 2, matrix) = 0;
        }
        MEM_H(0x18, matrix) = static_cast<int16_t>((copy - current) * width);
        current = copy;

        const gpr list = ctx->r3 + 0x20;
        MEM_W(0x0, list) = 0xDA380001;   // Multiply the matrix
        MEM_W(0x4, list) = (int32_t)matrix;
        MEM_W(0x8, list) = 0xDE000000;   // Draw the picture
        MEM_W(0xC, list) = 0x801D2160;
        ctx->r3 += 0x10;
    }
}

namespace {
    thread_local int g_music_commands = 0;
}

extern "C" void v8_hook_music_begin(void) {
    g_music_commands = 0;
}

extern "C" int v8_hook_music_invalid(uint8_t* rdram, recomp_context* ctx) {
    // A track runs a handful of commands between two notes, out of a table of 45.
    constexpr uint32_t kCommands = 45;
    constexpr int kMaxPerNote = 4096;
    (void)rdram;
    const uint32_t command = static_cast<uint32_t>(ctx->r6) & 0x7F;
    if (command < kCommands && ++g_music_commands < kMaxPerNote) return 0;
    fprintf(stderr, "[V8] Invalid music data (command %u at 0x%08X): track stopped\n",
            command, static_cast<uint32_t>(ctx->r5));
    fflush(stderr);
    return 1;
}

static std::atomic<int64_t> g_match_time{ -1000 };

static int64_t now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static std::atomic<bool> g_catching_up{ false };

bool v8_catching_up() {
    return g_catching_up.load(std::memory_order_relaxed);
}

bool v8_match_running() {
    return (now_ms() - g_match_time.load(std::memory_order_relaxed)) < 250;
}

// ---------- Several devices in the same match ----------
// The whole game, menus included, runs in steps: one each time it reads the controllers. With the same seed and the same
// buttons at each step, two devices compute the same match, as long as nothing depends on how fast each one goes. That's why
// the clock of the game stops counting screen refreshes and moves with the steps.
namespace {
    int test_number(const char* env, const char* property);
    bool g_step_match = false;    // The next controller read is a step of a match
    bool g_step_waited = false;   // The game already waited for the screen since the last read
    uint32_t g_step = 0;
    uint32_t g_step_print = 2166136261u;
    std::atomic<uint32_t> g_refreshes{ 0 };
    v8::net::Pad g_step_pads[v8::net::kMaxPlayers];

    constexpr gpr kClock = (gpr)(int32_t)0x80181740, kMatchClock = (gpr)(int32_t)0x8018152C;
    constexpr gpr kSeed = (gpr)(int32_t)0x801829A0, kCars = (gpr)(int32_t)0x80198370;

    int32_t g_seed_before_view = 0;
    uint8_t g_seed_next_before_view = 0;

    // Test switch: a single device that plays alone in steps and prints a fingerprint of the match.
    bool sync_test() {
        static const bool on = test_number("V8_SYNC", "debug.v8.sync") != 0;
        return on;
    }

    bool in_steps() {
        return sync_test() || v8::net::active();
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
        for (int i = 0; i < 4; i++) {
            const gpr car = MEM_W(i * 4, kCars);
            if (static_cast<uint32_t>(car) - 0x80000000u >= 0x7FFF00u) continue;
            for (int k = 0; k < 0x100; k += 4) {
                // Addresses aren't part of the match: what each device draws also takes memory, so they can be different.
                const uint32_t word = static_cast<uint32_t>(MEM_W(k, car));
                add(word - 0x80000000u < 0x800000u ? 0 : word);
            }
        }
        return value;
    }

    // The test driver goes after the nearest rival, shoots when it's in front and backs up when it's stuck.
    std::atomic<uint32_t> g_chase{ 0 }; // Buttons in the low half, stick from -100 to 100 above, and bit 31 when it's valid

    void chase(uint8_t* rdram, bool match) {
        static float last_x = 0.0f, last_z = 0.0f, side = 1.0f;
        static int steps = 0, backing = 0;
        g_chase = 0;
        const int player = v8::net::active() ? v8::net::local_player() : 0;
        const gpr car = MEM_W(player * 4, kCars);
        const auto valid = [](gpr address) { return static_cast<uint32_t>(address) - 0x80000000u < 0x7FFE00u && (address & 3) == 0; };
        if (!match || MEM_W(0, (gpr)(int32_t)0x80191178) != 0 || !valid(car)) return;

        // Same list and same conditions as the automatic aim of the game (func_801487D0).
        const gpr teams = (gpr)(int32_t)0x801A0570;
        const float x = float(MEM_W(0x24, car)), z = float(MEM_W(0x2C, car));
        float best = 0.0f, dx = 0.0f, dz = 0.0f;
        gpr node = MEM_W(0, (gpr)(int32_t)0x801A03B0);
        for (int i = 0; i < 32 && valid(node) && MEM_W(0, node) != 0; i++, node = MEM_W(0, node)) {
            const gpr other = MEM_W(8, node);
            if (!valid(other) || other == car || MEM_BU(4, other) == 3 || (MEM_W(0, other) & 0x4000) == 0) continue;
            const int id = MEM_H(6, other);
            if (id < 0 && id >= -4 && MEM_B(-1 - id, teams) == MEM_B(player, teams)) continue;
            const float ox = float(MEM_W(0x24, other)) - x, oz = float(MEM_W(0x2C, other)) - z;
            const float distance = std::sqrt(ox * ox + oz * oz);
            if (best == 0.0f || distance < best) { best = distance; dx = ox; dz = oz; }
        }
        if (best <= 0.0f) return;

        // The third column of the matrix of the car points forward.
        const float fx = float(MEM_H(0x14, car)), fz = float(MEM_H(0x20, car));
        const float angle = std::atan2(fz * dx - fx * dz, fx * dx + fz * dz); // Positive: to the right
        uint32_t buttons = 0;
        float stick = std::clamp(angle * 1.6f, -1.0f, 1.0f);
        if (++steps % 60 == 0) {
            const float moved = std::sqrt((x - last_x) * (x - last_x) + (z - last_z) * (z - last_z));
            if (backing == 0 && moved < 60000.0f) {
                backing = 70;
                side = -side;
            }
            last_x = x;
            last_z = z;
        }
        if (backing > 0) {
            backing--;
            buttons |= 0x4000;
            stick = side;
        } else if (std::fabs(angle) > 1.0f && steps % 30 < 10) {
            buttons |= 0x4000; // Turns faster
        } else if (steps % 60 < 56) { // Some loads end on a "press a button" screen
            buttons |= 0x8000;
        }
        if (std::fabs(angle) < 0.35f && steps % 60 < 45) buttons |= 0x2000;
        g_chase = 0x80000000u | uint32_t(int(stick * 100.0f) + 100) << 16 | buttons;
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
        if (!g_step_match) {
            if (!g_step_waited) {
                // A loop that reads the controllers without waiting for the screen would go as fast as each device can.
                wait_refresh(rdram);
                MEM_W(0, kClock) = MEM_W(0, kClock) + 1;
            }
        }
        const bool match = g_step_match;
        g_step_match = g_step_waited = false;
        // 0 quest, 1 arcade, 4 versus, 6 quest for two
        static int mode = -1;
        if (match && MEM_B(0, (gpr)(int32_t)0x80181561) != mode) {
            mode = MEM_B(0, (gpr)(int32_t)0x80181561);
            fprintf(stderr, "[Net] match in mode %d from step %u\n", mode, step);
            fflush(stderr);
        }

        if (sync_test()) {
            uint16_t buttons = 0;
            float x = 0.0f;
            v8::autopilot(static_cast<int>(step), buttons, x);
            g_step_pads[0] = { buttons, static_cast<int8_t>(x * 80.0f), 0 };
        } else {
            // Test switch: this player drives alone during the match, and the menus are left to the real controls.
            static const bool drive = test_number("V8_DRIVE", "debug.v8.drive") != 0;
            if (drive && v8_match_running()) {
                uint16_t buttons = 0;
                float x = 0.0f;
                v8::autopilot(950 + static_cast<int>(step), buttons, x);
                v8::net::capture(buttons, x, 0.0f);
            }
            v8::net::push_local(step);
            const bool behind = v8::net::pending(step) > 0;
            if (behind != g_catching_up.exchange(behind)) {
                ultramodern::set_fast_refresh(behind);
                fprintf(stderr, "[Net] step %u: %s\n", step, behind ? "catching up" : "up to date");
                fflush(stderr);
            }
            while (!v8::net::read(step, g_step_pads)) yield_self_1ms(rdram);
        }

        // The game takes one sample out of a ring of 8 that is filled in the background.
        const uint32_t written = MEM_BU(0, (gpr)(int32_t)0x80190281);
        const uint32_t read = MEM_BU(0, (gpr)(int32_t)0x8019116C);
        const gpr sample = (gpr)(int32_t)(0x801911D8 + (written == read ? read : (read + 1) & 7) * 24);
        const int players = sync_test() ? 1 : v8::net::players();
        for (int i = 0; i < 4; i++) {
            const v8::net::Pad pad = i < players ? g_step_pads[i] : v8::net::Pad{};
            MEM_H(i * 6, sample) = static_cast<int16_t>(pad.buttons & ~(v8::net::Pad::kCombo1 | v8::net::Pad::kCombo2));
            MEM_B(i * 6 + 2, sample) = pad.x;
            MEM_B(i * 6 + 3, sample) = pad.y;
            MEM_B(i * 6 + 4, sample) = i < players ? 0 : 8;
        }

        // Test switch: writes the state of every step of the first part of the match, to compare two devices word by word.
        static const int trace = test_number("V8_TRACE", "debug.v8.trace"); // 1: 900 steps of the cars. Above: that many.
        static int traced = 0;
        if (trace) {
            fprintf(stderr, "[P] %u m%d %X %X %04X%02X%02X %04X%02X%02X\n", step, match ? 1 : 0, static_cast<uint32_t>(MEM_W(0, kClock)), static_cast<uint32_t>(MEM_W(0, kSeed)),
                    g_step_pads[0].buttons, uint8_t(g_step_pads[0].x), uint8_t(g_step_pads[0].y), g_step_pads[1].buttons, uint8_t(g_step_pads[1].x), uint8_t(g_step_pads[1].y));
        }
        if (trace && v8_match_running() && MEM_W(0, (gpr)(int32_t)0x80191178) == 0 && traced < (trace == 1 ? 900 : trace)) {
            traced++;
            for (int i = 0; i < 2; i++) {
                const gpr car = MEM_W(i * 4, kCars);
                if (static_cast<uint32_t>(car) - 0x80000000u >= 0x7FFF00u) continue;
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
                const gpr car = MEM_W(i * 4, kCars);
                const bool valid = match && static_cast<uint32_t>(car) - 0x80000000u < 0x7FFF00u;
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
            g_step_print = (g_step_print ^ value) * 16777619u;
            if (sync_test()) {
                fprintf(stderr, "[Sync] %u clock %d seed %08X total %08X\n", step, static_cast<int>(MEM_W(0, kClock)),
                        static_cast<uint32_t>(MEM_W(0, kSeed)), g_step_print);
                fflush(stderr);
            } else {
                v8::net::check(step, value);
            }
        }
        g_step++;
    }
}

extern "C" gpr v8_hook_clock(uint8_t* rdram, gpr next) {
    (void)rdram;
    g_refreshes.fetch_add(1, std::memory_order_relaxed);
    return in_steps() ? SUB32(next, 1) : next;
}

extern "C" void v8_hook_wait_screen(uint8_t* rdram) {
    if (!in_steps()) return;
    MEM_W(0, kClock) = MEM_W(0, kClock) + 1;
    g_step_waited = true;
}

// The search of the way of the rivals gives up after one frame of real time, so each device would get as far as it can.
// The game also knows how to count turns (it does it in the demos), with this same conversion.
extern "C" void v8_hook_path(recomp_context* ctx) {
    if (!in_steps() || (ctx->r7 & 2) != 0) return;
    ctx->r6 = (gpr)(int32_t)(static_cast<uint32_t>(ctx->r6) >> 11);
    ctx->r7 |= 2;
}

namespace { void draw_names(uint8_t* rdram, recomp_context* ctx); }

// Each device shows one player across the whole screen, instead of splitting it.
extern "C" void v8_hook_views(uint8_t* rdram) {
    if (v8::net::active()) MEM_W(0, (gpr)(int32_t)0x80181530) = 0;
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
        const gpr car = MEM_W(player * 4, kCars);
        if (static_cast<uint32_t>(car) - 0x80000000u >= 0x7FFF00u) continue;
        const gpr camera = MEM_W(0xE0, car);
        recomp_context call = *ctx;
        call.r4 = MEM_BU(0xD1, car) == 2 ? MEM_W(0xF8, car) : camera;
        call.r5 = MEM_H(0x8A, camera);
        func_80138364(rdram, &call);
        for (int k = 0; k < 32; k += 4) MEM_W(k + player * 32, (gpr)(int32_t)0x80198258) = MEM_W(k, (gpr)(int32_t)0x80198210);
    }
}

extern "C" void v8_hook_view_end(uint8_t* rdram, recomp_context* ctx) {
    if (!v8::net::active() || v8::net::players() == 0) return;
    draw_names(rdram, ctx);
    MEM_W(0, kSeed) = g_seed_before_view;
    MEM_B(4, kSeed) = static_cast<int8_t>(g_seed_next_before_view);
    // Mark of a car that isn't drawn, as when the camera is inside. With several views the game clears it in all of them.
    for (int player = 0; player < v8::net::players(); player++) {
        const gpr car = MEM_W(player * 4, kCars);
        if (static_cast<uint32_t>(car) - 0x80000000u < 0x7FFF00u && (MEM_W(0, car) & 0x1000000) == 0) MEM_W(0, car) = MEM_W(0, car) & ~2;
    }
}

extern "C" gpr v8_hook_wait_tick(uint8_t* rdram, gpr elapsed) {
    // The simulation advances once per screen refresh. If none has passed, the game draws the
    // same instant again, which wastes half of the work and overwrites the buffer on screen.
    // Demos have their own wait. The limit avoids hanging if the refresh counter stops.
    if (MEM_W(0, (gpr)(int32_t)0x80191178) != 0) return elapsed;
    g_match_time.store(now_ms(), std::memory_order_relaxed);
    if (in_steps()) {
        // Always one step per frame, however long it took.
        wait_refresh(rdram);
        MEM_W(0, kClock) = MEM_W(0, kMatchClock) + 1;
        g_step_match = true;
        return 1;
    }
    for (int i = 0; elapsed == 0 && i < 20; i++) {
        yield_self_1ms(rdram);
        elapsed = SUB32(MEM_W(0, (gpr)(int32_t)0x80181740), MEM_W(0, (gpr)(int32_t)0x8018152C));
    }
    return elapsed;
}

extern "C" void v8_hook_poll_yield(uint8_t* rdram) {
    // Cooperative preemption point for tight controller-polling spin loops (e.g. L_8050E2CC).
    // If no new controller ring-buffer sample has arrived yet, wait up to 1ms for external
    // VI/SI/AI/SP events so the higher-priority Audio, VI, and Controller threads run smoothly.
    chase(rdram, in_steps() ? g_step_match : v8_match_running());
    if (in_steps()) {
        // Nothing may run between writing the sample and the game reading it: a read of the local controller would slip in.
        ultramodern::check_running_queue(rdram);
        next_step(rdram);
        return;
    }
    uint8_t write_idx = rdram[0x190281u ^ 3u];
    uint8_t read_idx  = rdram[0x19116Cu ^ 3u];
    if (write_idx == read_idx) {
        yield_self_1ms(rdram);
    } else {
        ultramodern::check_running_queue(rdram);
    }
}

bool v8::chase_input(uint16_t& buttons, float& stick_x) {
    const uint32_t value = g_chase;
    if ((value & 0x80000000u) == 0) return false;
    buttons = uint16_t(value);
    stick_x = float(int((value >> 16) & 0xFF) - 100) / 100.0f;
    return true;
}

// ---------- Combo buttons ----------
// The original game fires a combo when the last directions match and the machine gun button is pressed, and it asks the three
// weapons the car carries. Each sequence belongs to a single weapon, so writing the selected weapon's own sequence is enough
// to fire that one and nothing else.
namespace {
    struct WeaponCombos {
        uint32_t handler;
        int32_t sequence[2]; // One direction per hex digit: 1 left, 2 down, 3 right, 4 up.
    };
    // The table is a local file, like the generator. Without it there are no combo buttons.
    constexpr WeaponCombos weapon_combos[] = {
#ifdef V8_COMBOS_TABLE
        V8_COMBOS_TABLE
#endif
        { 0, { 0, 0 } },
    };
    constexpr int num_weapon_combos = static_cast<int>(std::size(weapon_combos)) - 1;
    constexpr int combo_min_ammo = 2;
    constexpr int64_t combo_state_ms = 300;   // The state is stale (menus, pause) after this long without updates.
    constexpr int64_t combo_request_ms = 500; // How long a request waits for the previous shot to reload.

    std::atomic<int> g_combo_state{ 0 };
    std::atomic<int64_t> g_combo_state_time{ 0 };
    std::atomic<int> g_combo_request{ 0 };
    std::atomic<int64_t> g_combo_request_time{ 0 };

    int test_number(const char* env, const char* property) {
        const char* value = std::getenv(env);
#ifdef __ANDROID__
        char prop[PROP_VALUE_MAX] = {};
        if (__system_property_get(property, prop) > 0) value = prop;
#else
        (void)property;
#endif
        return value ? static_cast<int>(std::strtol(value, nullptr, 0)) : 0;
    }
}

int v8_combo_state() {
    if (now_ms() - g_combo_state_time.load(std::memory_order_relaxed) > combo_state_ms) return 0;
    return g_combo_state.load(std::memory_order_relaxed);
}

void v8_request_combo(int combo) {
    if (combo < 1 || combo > 2) return;
    if (v8::net::active()) {
        v8::net::capture_combo(combo); // It comes back to every device as one more button
        return;
    }
    g_combo_request_time.store(now_ms(), std::memory_order_relaxed);
    g_combo_request.store(combo, std::memory_order_release);
}

extern "C" void v8_hook_combo(uint8_t* rdram, recomp_context* ctx) {
    const gpr car = ctx->r19;
    const int player = -1 - MEM_H(6, car); // The rivals of the machine have positive numbers
    const bool net = v8::net::active();
    if (net ? player < 0 || player >= v8::net::players() : player != 0) return;

    const uint32_t slot = MEM_BU(0xB3, car);
    const gpr weapon = slot < 3 ? MEM_W(0x110 + slot * 4, car) : 0;
    int type = 0;
    int ammo = 0;
    if (weapon != 0) {
        const uint32_t handler = static_cast<uint32_t>(MEM_W(0x64, weapon));
        for (int i = 0; i < num_weapon_combos; i++) {
            if (weapon_combos[i].handler == handler) type = i + 1;
        }
        ammo = MEM_HU(0xC, weapon);
    }
    const bool reloading = MEM_HU(0xAE, car) != 0;
    const int64_t now = now_ms();
    if (!net || player == v8::net::local_player()) {
        g_combo_state.store(type == 0 ? 0 : type | (ammo >= combo_min_ammo && !reloading ? 0x100 : 0), std::memory_order_relaxed);
        g_combo_state_time.store(now, std::memory_order_relaxed);
    }
    if (net) {
        // Every device fires it at the same step, so the time is counted in steps.
        static struct { int combo; uint32_t limit; } requests[v8::net::kMaxPlayers];
        auto& request = requests[player];
        const uint16_t buttons = g_step_pads[player].buttons;
        if (buttons & (v8::net::Pad::kCombo1 | v8::net::Pad::kCombo2)) request = { buttons & v8::net::Pad::kCombo1 ? 1 : 2, g_step + 30 };
        if (request.combo == 0) return;
        if (type == 0 || g_step > request.limit) {
            request.combo = 0;
        } else if (!reloading) {
            MEM_W(4, ctx->r23) = weapon_combos[type - 1].sequence[request.combo - 1];
            ctx->r21 |= 0x20000;
            request.combo = 0;
        }
        return;
    }

    // Test switch: 1 fires every combo of every weapon in turn, 2 only the second one.
    static const int test = test_number("V8_COMBO", "debug.v8.combo");
    if (test != 0) {
        static int tick = 0;
        static int fired_ammo = -1;
        if (fired_ammo >= 0) {
            printf("[Combo] ammo %d -> %d, reload %d\n", fired_ammo, ammo, static_cast<int>(MEM_HU(0xAE, car)));
            fflush(stdout);
            fired_ammo = -1;
        }
        const int step = tick++ % 480;
        if (step == 0) ctx->r21 |= 0x80000; // Next weapon
        if ((step == 60 && test == 1) || step == 270) v8_request_combo(step == 60 ? 1 : 2);
        if (g_combo_request.load() != 0 && !reloading) {
            printf("[Combo] slot %u weapon %d combo %d\n", slot, type, g_combo_request.load());
            fired_ammo = ammo;
        }
    }

    const int combo = g_combo_request.load(std::memory_order_acquire);
    if (combo == 0) return;
    if (type == 0 || now - g_combo_request_time.load(std::memory_order_relaxed) > combo_request_ms) {
        g_combo_request.store(0, std::memory_order_relaxed);
        return;
    }
    if (reloading) return;
    g_combo_request.store(0, std::memory_order_relaxed);
    MEM_W(4, ctx->r23) = weapon_combos[type - 1].sequence[combo - 1];
    ctx->r21 |= 0x20000; // Machine gun button just pressed, only for this call
}

extern "C" void v8_hook_start_weapons(uint8_t* rdram, recomp_context* ctx) {
    // Bit 0 is the machine gun, 1 to 5 the weapons above and 6 the special one. The car has room for three besides the gun.
    static const int weapons = test_number("V8_WEAPONS", "debug.v8.weapons");
    if (weapons != 0 && MEM_H(6, ctx->r4) == -1) ctx->r5 = weapons;
}

// The HUD of a single player match, split in pieces that can be placed anywhere on the screen. The game draws them inside of the
// original 4:3 area; RT64 extended commands move the rectangles, so the game itself doesn't notice.
namespace {
    struct HudPiece { int left, top, right, bottom; };
    // Bounds of each piece in a 640x480 screen, as in TouchControlsView.java. Both HUDs of the game, with radar and without it, use the same ones.
    constexpr HudPiece kHudBounds[v8::HUD_PIECES] = { { 56, 38, 168, 152 }, { 208, 36, 356, 108 }, { 496, 38, 580, 142 }, { 56, 396, 150, 444 } };
    struct HudPosition { std::atomic<float> x{ -1.0f }, y{ -1.0f }; };
    HudPosition g_hud_positions[v8::HUD_PIECES];

    // Tests: V8_HUD="x,y;x,y;..." places the pieces, as the settings of the user do
    void hud_test_positions() {
#ifndef __ANDROID__
        const char* text = std::getenv("V8_HUD");
        float x, y;
        int used = 0;
        for (int i = 0; text && i < v8::HUD_PIECES && std::sscanf(text, "%f,%f;%n", &x, &y, &used) == 2; i++, text += used) v8::set_hud_position(i, x, y);
#endif
    }
    constexpr int kHudOriginNone = 0x800, kHudOriginRight = 0x400;
    struct HudAlign { int origin, x, y; };
    HudAlign g_hud_align[v8::HUD_PIECES];
    bool g_hud_active = false;

    void hud_command(uint8_t* rdram, recomp_context* ctx, uint32_t w0, uint32_t w1) {
        MEM_W(0, ctx->r19) = w0;
        MEM_W(4, ctx->r19) = w1;
        ctx->r19 = ADD32(ctx->r19, 8);
    }

    void hud_align(uint8_t* rdram, recomp_context* ctx, const HudAlign& align) {
        const uint32_t offset = (uint32_t(align.x & 0xFFFF) << 16) | uint32_t(align.y & 0xFFFF);
        hud_command(rdram, ctx, 0x64000006, (uint32_t(align.origin) << 12) | uint32_t(align.origin));
        hud_command(rdram, ctx, offset, offset);
    }
}

namespace {
    // Place of a piece moved dx, dy pixels of a 640x480 screen from where the game draws it.
    // RT64 crops what falls outside of the 4:3 area, but not if it's placed with an origin: a point across the whole
    // screen that the rectangle keeps its distance to. It has to be subtracted from the position.
    HudAlign hud_place(float dx, float dy, float scale, int width) {
        const float unit = width / 640.0f, moved = 0.5f + dx / (640.0f * (scale - 1.0f));
        const int origin = std::clamp(int(std::lround(moved * kHudOriginRight)), 0, kHudOriginRight);
        const float rest = dx - (float(origin) / kHudOriginRight - 0.5f) * 640.0f * (scale - 1.0f);
        return { origin, int(std::lround(rest * unit)) * 4 - (origin * width * 4) / kHudOriginRight, int(std::lround(dy * unit)) * 4 };
    }

    void hud_begin(uint8_t* rdram, recomp_context* ctx) {
        hud_command(rdram, ctx, 0xE0525464, 0x10000064);
        hud_command(rdram, ctx, 0x64000034, 1);
    }

    void hud_end(uint8_t* rdram, recomp_context* ctx) {
        hud_align(rdram, ctx, { kHudOriginNone, 0, 0 });
        hud_command(rdram, ctx, 0x64000034, 0);
        hud_command(rdram, ctx, 0xE0525464, 0x20000000);
    }

    // The font of the game only has the characters of English: accents are removed, and the rest is skipped.
    std::string plain_name(int player) {
        static constexpr char kLatin[] = "AAAAAAACEEEEIIIIDNOOOOO OUUUUY  aaaaaaaceeeeiiiidnooooo ouuuuy y"; // U+00C0 to U+00FF
        const std::string name = v8::net::player_name(player);
        std::string text;
        for (size_t i = 0; i < name.size() && text.size() < 16; i++) {
            const uint8_t c = name[i];
            if (c >= 0x20 && c < 0x7F) text += char(c);
            else if (c == 0xC3 && i + 1 < name.size()) text += kLatin[uint8_t(name[++i]) & 0x3F];
        }
        if (text.find_first_not_of(' ') == std::string::npos) text = "P" + std::to_string(player + 1);
        return text;
    }

    // Name of the other players above their cars, with the text of the game.
    void draw_names(uint8_t* rdram, recomp_context* ctx) {
        constexpr gpr kList = (gpr)(int32_t)0x80190AC4, kFont = (gpr)(int32_t)0x80191188, kView = (gpr)(int32_t)0x80198210;
        static constexpr uint8_t kColors[4][3] = { { 0x80, 0x68, 0x10 }, { 0x20, 0x78, 0x80 }, { 0x38, 0x80, 0x28 }, { 0x80, 0x40, 0x70 } };
        const gpr font = MEM_W(0, kFont);
        if (static_cast<uint32_t>(font) - 0x80000000u >= 0x7FFF00u) return;
        const float scale = v8::g_view_scale.load(std::memory_order_relaxed);
        const bool wide = scale > 1.01f;
        const int width = MEM_W(0, (gpr)(int32_t)0x801981C4), height = MEM_W(0, (gpr)(int32_t)0x80198230);
        const uint32_t color = MEM_W(4, font);
        const int size = MEM_BU(0xB, font), small = std::max(size * 3 / 4, 1);
        if (width <= 0 || height <= 0 || size == 0) return;

        recomp_context call = *ctx;
        call.r29 = ADD32(ctx->r29, -0x80);
        const gpr point = ADD32(call.r29, 0x20), rect = ADD32(call.r29, 0x30), string = ADD32(call.r29, 0x40);
        bool begun = false;
        for (int player = 0; player < v8::net::players(); player++) {
            const gpr car = MEM_W(player * 4, kCars);
            if (player == v8::net::local_player() || static_cast<uint32_t>(car) - 0x80000000u >= 0x7FFF00u || (MEM_W(0, car) & 0x4000) == 0) continue;
            call.r4 = kView;
            call.r5 = ADD32(car, 0x24); // Where it's drawn, as in the mark of the target
            call.r6 = point;
            func_8012ECD4(rdram, &call);
            const float x = float(int32_t(MEM_W(0, point))), y = float(int32_t(MEM_W(4, point))) - float(int32_t(MEM_W(0x54, car))), z = float(int32_t(MEM_W(8, point)));
            if (z <= 0.0f) continue;
            // Distance to the center of the screen, in half widths of the original 4:3 picture
            const float across = x / z * (256.0f / 160.0f), down = y / z * (256.0f / 120.0f);
            if (std::abs(across) > scale || down > 1.0f || down < -1.2f) continue;

            const std::string name = plain_name(player);
            for (size_t i = 0; i <= name.size(); i++) MEM_B(i, string) = int8_t(name.c_str()[i]);
            call.r4 = font;
            call.r5 = string;
            func_80133FCC(rdram, &call);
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
                if (!begun) hud_begin(rdram, &call);
                hud_align(rdram, &call, hud_place(center * 320.0f, 0.0f, scale, width));
                MEM_W(0, kList) = call.r19;
                begun = true;
            }
            call.r4 = font;
            call.r5 = string;
            call.r6 = rect;
            call.r7 = 0x2 | 0x4 | 0x40 | 0x1100; // Centered, above the point, with shadow
            func_80134E14(rdram, &call);
            MEM_W(4, font) = color;
            MEM_B(0xB, font) = int8_t(size);
        }
        if (begun) {
            call.r19 = MEM_W(0, kList);
            hud_end(rdram, &call);
            MEM_W(0, kList) = call.r19;
        }
    }
}

void v8::set_hud_position(int piece, float x, float y) {
    if (piece < 0 || piece >= HUD_PIECES) return;
    g_hud_positions[piece].x.store(x, std::memory_order_relaxed);
    g_hud_positions[piece].y.store(y, std::memory_order_relaxed);
}

extern "C" void v8_hook_hud(uint8_t* rdram, recomp_context* ctx, int piece) {
    if (piece == HUD_BEGIN) {
        const int layout = MEM_W(0x6C, ctx->r29);
        const float scale = v8::g_view_scale.load(std::memory_order_relaxed);
        static const bool tested = (hud_test_positions(), true);
        (void)tested;
        // Split screen has its own places for each view: they stay as they are.
        const bool one_player = MEM_W(0, (gpr)(int32_t)0x80181530) == 0;
        g_hud_active = one_player && (layout == 0 || layout == 1) && scale > 1.01f;
        if (!g_hud_active) return;
        // The game draws in 320, 480 or 640 pixels, depending on the resolution picked in the pause menu.
        const int width = MEM_W(0, (gpr)(int32_t)0x801981C4);
        for (int i = 0; i < v8::HUD_PIECES; i++) {
            const HudPiece& bounds = kHudBounds[i];
            const float x = g_hud_positions[i].x.load(std::memory_order_relaxed), y = g_hud_positions[i].y.load(std::memory_order_relaxed);
            const float half = (bounds.right - bounds.left) * 0.5f, tall = (bounds.bottom - bounds.top) * 0.5f;
            const float center = bounds.left + half, middle = bounds.top + tall;
            float dx, dy = 0.0f;
            if (x < 0.0f || y < 0.0f) {
                // Same distance to the border of the screen as in the original
                dx = ((i == v8::HUD_ARMOR) ? 320.0f : -320.0f) * (scale - 1.0f);
            } else {
                const float side = 320.0f * scale;
                dx = std::clamp(320.0f + (x * 2.0f - 1.0f) * side, 320.0f - side + half, 320.0f + side - half) - center;
                dy = std::clamp(y * 480.0f, tall, 480.0f - tall) - middle;
            }
            g_hud_align[i] = hud_place(dx, dy, scale, width);
        }
        hud_begin(rdram, ctx);
        return;
    }
    if (!g_hud_active) return;
    if (piece == HUD_PANEL) {
        // The four backgrounds come from a loop: r10 is the position being read, out of the four that start at r21.
        const uint32_t start = uint32_t(ctx->r19);
        const int panel = int(uint32_t(ctx->r10) - uint32_t(ctx->r21)) / 4;
        static constexpr int kPanels[] = { v8::HUD_ARMOR, v8::HUD_RADAR, v8::HUD_WEAPON, v8::HUD_TARGET };
        piece = kPanels[std::clamp(panel, 0, 3)];
        hud_align(rdram, ctx, g_hud_align[piece]);
        ctx->r6 = ADD32(ctx->r6, uint32_t(ctx->r19) - start);
        return;
    }
    if (piece == HUD_END) {
        hud_end(rdram, ctx);
        g_hud_active = false;
    } else if (piece == HUD_FIXED) {
        hud_align(rdram, ctx, { kHudOriginNone, 0, 0 });
    } else {
        hud_align(rdram, ctx, g_hud_align[piece]);
    }
}

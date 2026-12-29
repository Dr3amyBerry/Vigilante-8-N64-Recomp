// Vigilante 8: 2nd Offense. What the recompiled game needs from the outside, and the parts of the first game that it doesn't have
// yet: network, own cars and tracks, launcher and translation.
#include "v8_hooks.h"
#include "v82_dlls.h"
#include "v8_autopilot.h"
#include "v8_i18n.h"
#include "v8_launcher.h"
#include "v8_mods.h"
#include "v8_net.h"
#include "v8_notices.h"
#include "librecomp/overlays.hpp"
#include "ultramodern/ultramodern.hpp"

extern "C" void yield_self_1ms(uint8_t* rdram);

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

namespace {
    std::mutex g_modules_mutex;
    thread_local std::string g_opening; // Module between the start and the end of the function that loads it
    // The game keeps several modules at once: the arena and the ones of some vehicles.
    std::unordered_map<uint32_t, const V8DllSectionInfo*> g_modules;

    std::string read_text(const uint8_t* rdram, uint32_t address) {
        std::string text;
        for (int i = 0; address != 0 && i < 256; i++) {
            const char c = static_cast<char>(MEM_BU(i, (gpr)(int32_t)address));
            if (c == 0) break;
            text.push_back(c);
        }
        return text;
    }

    const V8DllSectionInfo* find_module(std::string path) {
        for (char& c : path) c = (c == '/') ? '\\' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const size_t slash = path.find_last_of('\\');
        const std::string name = path.substr(slash == std::string::npos ? 0 : slash + 1);
        for (const V8DllSectionInfo& module : v8_dll_sections) {
            const std::string own = module.path;
            if (own.substr(own.find_last_of('\\') + 1) == name) return &module;
        }
        return nullptr;
    }
}

// Resolution that the game uses inside a match: 0 = 320x240, 1 = 480x360, 2 = 640x480 (the last two need the Expansion Pak).
// The menus set it to 0, so ours goes in every time an arena opens. After a match, what the player picked in it stays.
static int g_resolution = 2;

static void sync_resolution(uint8_t* rdram, const std::string& module) {
    static bool in_arena = false;
    static const char* forced = std::getenv("V8_RESOLUTION");
    constexpr gpr kMode = (gpr)(int32_t)0x80197FD9;
    if (forced != nullptr && forced[0] >= '0' && forced[0] <= '2') g_resolution = forced[0] - '0';
    if (module.rfind("LEVELS\\", 0) == 0) {
        MEM_B(0, kMode) = static_cast<int8_t>(g_resolution);
        in_arena = true;
        fprintf(stderr, "[V8] Resolution mode %d\n", g_resolution);
    } else if (in_arena && module == "SHELL\\SHELL.DLL") {
        const int mode = MEM_B(0, kMode);
        if (mode >= 0 && mode <= 2) g_resolution = mode;
        in_arena = false;
    }
}

extern "C" void v8_hook_load_dll_begin(uint8_t* rdram, recomp_context* ctx) {
    g_opening = read_text(rdram, static_cast<uint32_t>(ctx->r4));
    std::string module = g_opening;
    for (char& c : module) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    sync_resolution(rdram, module);
}

// The menus answer with the path of the arena, without extension: the game opens its map and its module with it.
// For tests: V8_ARENA replaces it. It takes the name of the files, for example Bayou.
extern "C" gpr v8_hook_arena_path(uint8_t* rdram, gpr path) {
#ifdef __ANDROID__
    static char chosen[PROP_VALUE_MAX] = {};
    static const char* arena = __system_property_get("debug.v8.arena", chosen) > 0 ? chosen : nullptr;
#else
    static const char* arena = std::getenv("V8_ARENA");
#endif
    std::string name = read_text(rdram, static_cast<uint32_t>(path));
    fprintf(stderr, "[V8] Arena \"%s\"\n", name.c_str());
    const size_t slash = name.find('\\');
    if (arena == nullptr || slash == std::string::npos) return path;
    const size_t dot = name.find('.');
    name = name.substr(0, slash + 1) + arena + (dot == std::string::npos ? "" : name.substr(dot));
    constexpr uint32_t kPath = 0x80FC0000; // Free memory above the 8 MB of the console
    for (size_t i = 0; i <= name.size(); i++) MEM_B(i, (gpr)(int32_t)kPath) = i < name.size() ? name[i] : 0;
    return (gpr)(int32_t)kPath;
}

extern "C" void v8_hook_load_dll_end(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    const uint32_t address = static_cast<uint32_t>(ctx->r2);
    const V8DllSectionInfo* module = find_module(g_opening);
    fprintf(stderr, "[V8] Module \"%s\" at 0x%08X%s\n", g_opening.c_str(), address, module == nullptr ? ": UNKNOWN" : "");
    fflush(stderr);
    if (address == 0 || module == nullptr) return;
    std::lock_guard<std::mutex> lock(g_modules_mutex);
    if (const auto old = g_modules.find(address); old != g_modules.end()) unload_overlays(static_cast<int32_t>(address), old->second->size);
    load_overlays(module->section_rom, static_cast<int32_t>(address), module->size);
    g_modules[address] = module;
}

extern "C" void v8_hook_unload_dll(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    const uint32_t address = static_cast<uint32_t>(ctx->r4);
    std::lock_guard<std::mutex> lock(g_modules_mutex);
    const auto found = g_modules.find(address);
    if (found == g_modules.end()) return;
    fprintf(stderr, "[V8] Module %s closed\n", found->second->name);
    fflush(stderr);
    unload_overlays(static_cast<int32_t>(address), found->second->size);
    g_modules.erase(found);
}

// The game stops for ever here after writing the reason on a debugging screen.
extern "C" void v8_hook_fatal(uint8_t* rdram, recomp_context* ctx) {
    fprintf(stderr, "[V8] FATAL in the game: %s\n", read_text(rdram, static_cast<uint32_t>(ctx->r4)).c_str());
    fflush(stderr);
}

// The game waits here for the next reading of the controllers. Let the other threads run meanwhile.
void v8_save_step(uint8_t* rdram);

extern "C" void v8_hook_poll_yield(uint8_t* rdram) {
    v8_save_step(rdram);
    constexpr gpr kWritten = (gpr)(int32_t)0x8019F760, kRead = (gpr)(int32_t)0x8019FF90;
    if (MEM_BU(0, kWritten) == MEM_BU(0, kRead)) yield_self_1ms(rdram);
    else ultramodern::check_running_queue(rdram);
}

// Same player as in the first game: a song freed while it plays would be read as garbage. End the track instead.
static thread_local int g_music_commands = 0;

extern "C" void v8_hook_music_begin(void) { g_music_commands = 0; }

extern "C" int v8_hook_music_invalid(uint8_t* rdram, recomp_context* ctx) {
    (void)rdram;
    const uint32_t command = static_cast<uint32_t>(ctx->r6) & 0x7F;
    if (command < 45 && ++g_music_commands < 4096) return 0;
    fprintf(stderr, "[V8] Invalid music data (command %u at 0x%08X): track stopped\n", command, static_cast<uint32_t>(ctx->r5));
    fflush(stderr);
    return 1;
}

void v8_set_initial_resolution(int mode) {
    if (mode >= 0 && mode <= 2) g_resolution = mode;
}

bool v8_catching_up() { return false; }

// The combos aren't here yet.
int v8_combo_state() { return 0; }
void v8_request_combo(int) {}

// Same engine as the first game, so these do the same as the ones with the same name in v8_hooks.cpp. Only the addresses change.
namespace {
    constexpr gpr address(uint32_t value) { return static_cast<gpr>(static_cast<int32_t>(value)); }
    constexpr gpr kFocal = address(0x801F69B0), kWidth = address(0x801F69B4), kHeight = address(0x801F6A20);
    constexpr gpr kCenterX = address(0x801F6AF8), kCenterY = address(0x801F6AFC);
    constexpr gpr kLeft = address(0x801F6B00), kTop = address(0x801F6B04);
    constexpr gpr kRefreshes = address(0x8018F570), kClock = address(0x8018F0D0);
    constexpr gpr kDemo = address(0x8019FF98);
    std::atomic<int64_t> g_match_time{ 0 };

    int64_t now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}

namespace v8 {
    std::atomic<float> g_view_scale{ 1.0f }; // Window aspect ratio relative to 4:3. The renderer updates it every frame.
    bool display_depth(int32_t x, int32_t y, uint16_t& depth);
}

bool v8_match_running() { return now_ms() - g_match_time.load(std::memory_order_relaxed) < 500; }

extern "C" gpr v8_hook_cull_width(uint8_t* rdram, gpr width) {
    return (gpr)(int32_t)((int32_t)width * v8::g_view_scale.load(std::memory_order_relaxed));
}

// The terrain keeps the corners of the view, in 1/256 of a cell, in 16 bits.
extern "C" gpr v8_hook_terrain_width(uint8_t* rdram, gpr width, gpr depth) {
    const int64_t wide = (int32_t)v8_hook_cull_width(rdram, width), far_cells = (int32_t)depth;
    if (far_cells <= 0) return width;
    const int64_t most = 2 * (int64_t(32767) * MEM_W(0, kFocal) / (far_cells * 256));
    return (gpr)(int32_t)std::max<int64_t>((int32_t)width, std::min(wide, most));
}

// Far water is a plane whose four corners the game keeps in whole units, rounded down: the edge fell short of the side of the
// picture by several pixels. It also multiplies in 32 bits, which overflows when the camera tilts. This works them out again,
// in 64 bits and a little beyond the sides.
static int32_t g_plane_distance = 0;

extern "C" void v8_hook_plane_begin(gpr distance) {
    g_plane_distance = (int32_t)distance;
}

extern "C" void v8_hook_plane_corners(uint8_t* rdram, recomp_context* ctx) {
    const gpr sp = ctx->r29, camera = address(0x801F6A30);
    const int64_t nx = MEM_H(0x10, sp), ny = MEM_H(0x12, sp), nz = MEM_H(0x14, sp);
    if (nz >= 0xFF1 || (nx == 0 && ny == 0)) return;   // Looking straight at the plane: the game takes the corners of the view
    const bool upright = std::llabs(nx) < std::llabs(ny);
    const int64_t focal = MEM_W(0, kFocal);
    const int64_t side = upright ? (int64_t)(int32_t)v8_hook_cull_width(rdram, MEM_W(0, kWidth)) : (int64_t)MEM_W(0, kHeight);
    for (int corner = 0; corner < 4; corner++) {
        const int64_t scale = corner < 2 ? 3072 : 16384, z = focal * scale - (corner < 2 ? 0x18000 : 0);   // It goes a little under the waves
        const int64_t lateral = (side * scale / 2 * 9 / 8 + 0x20000) * ((corner & 1) ? 1 : -1);
        const int64_t solved = (g_plane_distance * int64_t(4096) - (upright ? nx : ny) * lateral - nz * z) / (upright ? ny : nx);
        const int64_t view[3] = { upright ? lateral : solved, upright ? solved : lateral, z };
        for (int axis = 0; axis < 3; axis += 2) {
            int64_t world = MEM_W(0x14 + axis * 4, camera);
            for (int i = 0; i < 3; i++) world += MEM_H(axis * 6 + i * 2, camera) * view[i] / 4096;
            const int32_t kept = (int32_t)std::max<int64_t>(-0x7FFF0000LL, std::min<int64_t>(0x7FFF0000LL, world));
            const gpr place = 0x28 + corner * 0x10 + axis * 4;
            MEM_W(place, sp) = kept;
        }
    }
}

// Water with waves: a grid of one-unit tiles. The game made at most 31 x 31, counted from one corner of the box around the view, so
// in a wide picture the last ones were missing and the ground showed. It also kept the vertices of every view of a split screen in the
// same place. Here only the tiles inside the view are made, one after another along a longer buffer.
static constexpr uint32_t kWaterVertices = 0x80FC1000;   // Above the 8 MB, free in this game
static constexpr uint32_t kWaterTiles = 4032;       // Two pictures of four views
static constexpr size_t kMostTilesPerView = 960;   // What the game's display list was sized for

namespace {
    struct WaterGrid {
        uint8_t* rdram;
        int32_t time_a, time_b, level;

        int32_t wave(int32_t x, int32_t z, int32_t step, int32_t time) const {
            const gpr table = address(0x80190790);
            return (int32_t)MEM_H(((x * step + time) & 0xFFF) * 4, table) * (int32_t)MEM_H(((z * step + time) & 0xFFF) * 4, table);
        }
        int16_t height(int32_t x, int32_t z) const {
            return (int16_t)(wave(x, z, 0x369, time_a) / 26214 + wave(x, z, 0x5B0, time_b) / 131072);
        }
        bool dry(int32_t x, int32_t z) const {
            if (x < 0 || z < 0 || x >= 2048 || z >= 2048) return false;
            const gpr piece = MEM_W(((z >> 6) << 2) + ((x >> 6) << 7) + 0x80, address(0x801C27B8));
            return piece != 0 && (int32_t)(MEM_HU((z & 63) * 2 + (x & 63) * 128, piece) & 0x7FF) < level;
        }
    };
}

// $s6 is the end of the display list.
extern "C" void v8_hook_water_tiles(uint8_t* rdram, recomp_context* ctx) {
    static uint32_t next = 0;
    const gpr camera = address(0x801F6A30);
    const int32_t surface = MEM_W(0, address(0x801C2720)), time = (int32_t)((uint32_t)MEM_W(0, address(0x8018F0D0)) << 12);
    const WaterGrid grid{ rdram, time / 240, time / 420, surface / 2048 };
    const int32_t last_z = MEM_HU(0, address(0x801C0110));

    float turn[9], eye[3];
    for (int i = 0; i < 9; i++) turn[i] = MEM_H(i * 2, camera) / 4096.0f;
    for (int i = 0; i < 3; i++) eye[i] = MEM_W(0x14 + i * 4, camera) / 65536.0f;
    const float focal = (float)std::max(1, (int)MEM_W(0, kFocal)), far_depth = 3072.0f * focal / 65536.0f;
    const float side = (int32_t)v8_hook_cull_width(rdram, MEM_W(0, kWidth)) * 0.5f / focal, top = MEM_W(0, kHeight) * 0.5f / focal;
    const float across = std::sqrt(1.0f + side * side) * 0.75f, along = std::sqrt(1.0f + top * top) * 0.75f;   // Half a tile, seen from its side
    const float reach = far_depth * std::sqrt(1.0f + side * side + top * top) + 1.0f, down = surface / 65536.0f - eye[1];

    struct Tile { int32_t x, z; float depth; };
    static thread_local std::vector<Tile> tiles;
    tiles.clear();
    const int32_t first_x = (int32_t)std::floor(eye[0] - reach), end_x = (int32_t)std::ceil(eye[0] + reach);
    const int32_t first_z = (int32_t)std::floor(eye[2] - reach), end_z = std::min((int32_t)std::ceil(eye[2] + reach), last_z);
    for (int32_t z = first_z; z < end_z; z++) {
        for (int32_t x = first_x; x < end_x; x++) {
            const float dx = x + 0.5f - eye[0], dz = z + 0.5f - eye[2];
            const float depth = turn[2] * dx + turn[5] * down + turn[8] * dz;
            if (depth < -0.75f || depth > far_depth + 1.5f) continue;
            if (std::fabs(turn[0] * dx + turn[3] * down + turn[6] * dz) > depth * side + across) continue;
            if (std::fabs(turn[1] * dx + turn[4] * down + turn[7] * dz) > depth * top + along) continue;
            if (grid.dry(x, z) && grid.dry(x + 1, z) && grid.dry(x, z + 1) && grid.dry(x + 1, z + 1)) continue;
            tiles.push_back({ x, z, depth });
        }
    }
    if (tiles.size() > kMostTilesPerView) {
        std::nth_element(tiles.begin(), tiles.begin() + kMostTilesPerView, tiles.end(), [](const Tile& a, const Tile& b) { return a.depth < b.depth; });
        tiles.resize(kMostTilesPerView);
    }

    gpr list = ctx->r22;
    for (const Tile& tile : tiles) {
        const gpr vertices = address(kWaterVertices + (next++ % kWaterTiles) * 0x40);
        int32_t around[4][4];   // Height from one tile before to one after, [z][x]
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) around[j][i] = grid.height(tile.x + i - 1, tile.z + j - 1);
        for (int corner = 0; corner < 4; corner++) {
            const int i = 1 + (corner & 1), j = 1 + (corner >> 1);
            const gpr vertex = vertices + corner * 0x10;
            MEM_H(0x0, vertex) = (int16_t)(tile.x + i - 1);
            MEM_H(0x2, vertex) = (int16_t)around[j][i];
            MEM_H(0x4, vertex) = (int16_t)(tile.z + j - 1);
            MEM_H(0x6, vertex) = 0;
            MEM_H(0x8, vertex) = (int16_t)((around[j][i + 1] - around[j][i - 1]) * 4 + 0x1000);   // The slope moves the reflection
            MEM_H(0xA, vertex) = (int16_t)((around[j + 1][i] - around[j - 1][i]) * 4 + 0x1000);
            MEM_W(0xC, vertex) = 0;
        }
        MEM_W(0x0, list) = 0x01004008;
        MEM_W(0x4, list) = (int32_t)vertices;
        MEM_W(0x8, list) = 0x06000204;
        MEM_W(0xC, list) = 0x00060402;
        list += 0x10;
    }
    ctx->r22 = list;
}

extern "C" gpr v8_hook_flare_x(uint8_t* rdram, gpr x) {
    const int32_t center = MEM_W(0, kCenterX), width = MEM_W(0, kWidth);
    const int32_t wide = (int32_t)v8_hook_cull_width(rdram, width);
    if (width <= 0 || wide <= width) return x;
    return (gpr)(int32_t)(center + (int64_t)((int32_t)x - center) * width / wide);
}

static int32_t g_flare_x = 0;

extern "C" gpr v8_hook_flare_depth_x(uint8_t* rdram, gpr x) {
    g_flare_x = (int32_t)x;
    const int32_t center = MEM_W(0, kCenterX), width = MEM_W(0, kWidth);
    if (width <= 0) return x;
    return (gpr)(int32_t)std::max(-center, std::min((int32_t)x, width - 1 - center));
}

extern "C" gpr v8_hook_flare_depth(uint8_t* rdram, gpr y, gpr depth) {
    uint16_t value = 0;
    return v8::display_depth(g_flare_x + MEM_W(0, kCenterX) + MEM_W(0, kLeft), (int32_t)y + MEM_W(0, kCenterY) + MEM_W(0, kTop), value) ? (gpr)value : depth;
}

extern "C" void func_8012B914(uint8_t* rdram, recomp_context* ctx); // Memory that lives until the frame is drawn

// At the end of the function that draws the sky, where $v1 + 0x20 is the end of the display list.
extern "C" void v8_hook_sky_panels(uint8_t* rdram, recomp_context* ctx) {
    const gpr base = address(0x801C26E0);   // Scale of the picture
    const gpr step = address(0x801EB900);   // Offset from one copy to the next
    const gpr sp = ctx->r29;
    const int32_t width = MEM_H(0x18, step);
    const float panel = width * (MEM_H(0, base) + MEM_HU(0x20, base) / 65536.0f);
    const float focal = static_cast<float>(MEM_W(0, kFocal));
    if (panel <= 0.0f || focal <= 0.0f) return;

    const float distance = std::fabs(MEM_W(0x2C, sp) / 65536.0f);
    const float half_width = v8_hook_cull_width(rdram, MEM_W(0, kWidth)) * 0.5f, half_height = MEM_W(0, kHeight) * 0.5f;
    const float cos_roll = std::fabs(MEM_H(0x10, sp) / 4096.0f), sin_roll = std::fabs(MEM_H(0x12, sp) / 4096.0f);
    const float reach = (half_width * cos_roll + half_height * sin_roll) * distance / focal;
    const float heading = MEM_W(0x24, sp) / 65536.0f;

    int current = 1;   // The game leaves the matrix on its second copy
    for (int copy = -3; copy <= 3; copy++) {
        if (copy == 0 || copy == 1 || std::fabs(copy * panel - heading) >= reach + panel * 0.5f) continue;
        recomp_context call = *ctx;
        call.r4 = 0x40;
        func_8012B914(rdram, &call);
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
        MEM_W(0xC, list) = 0x801EB960;
        ctx->r3 += 0x10;
    }
}

// One picture per refresh of the screen. Demos have their own wait.
extern "C" gpr v8_hook_wait_tick(uint8_t* rdram, gpr elapsed) {
    if (MEM_W(0, kDemo) != 0) return elapsed;
    g_match_time.store(now_ms(), std::memory_order_relaxed);
    for (int i = 0; elapsed == 0 && i < 60; i++) {
        yield_self_1ms(rdram);
        elapsed = SUB32(MEM_W(0, kRefreshes), MEM_W(0, kClock));
    }
    return elapsed;
}

namespace v8 {
    bool chase_input(uint16_t&, float&) { return false; }
    void set_hud_position(int, float, float) {}

    namespace mods {
        void use(const std::vector<uint64_t>&) {}
        void offer(const std::filesystem::path&) {}
    }
    namespace net {
        bool parse(const std::string&, Config&) { return false; }
        bool start(const Config&) { return false; }
        bool wait_ready(int) { return false; }
        void stop() {}
        bool active() { return false; }
        bool ready() { return false; }
        int players() { return 1; }
        std::vector<uint64_t> items() { return {}; }
        void capture(uint16_t, float, float) {}
#ifndef _WIN32
        bool search(const std::string&) { return false; }
        bool begin_match() { return false; }
        std::vector<std::string> local_addresses() { return {}; }
        std::string describe() { return {}; }
        std::string describe_match(size_t) { return "-1"; }
        void say(const std::string&) {}
        void set_suspended(bool) {}
#endif
    }
#ifdef _WIN32
    namespace launcher {
        // The real one is in the program of the first game, which opens this one. This is for when it isn't there.
        bool run(const std::filesystem::path&, bool, bool, Settings& settings) {
            settings.second = true;
            settings.spanish = false;
            settings.window = 1;
            return true;
        }
    }
    namespace notices {
        void update(void*) {}
        bool writing() { return false; }
        void write(bool) {}
        void type(const std::string&) {}
        void erase() {}
        void send() {}
    }
#endif
}

// For tests: V8_WIN=2 wins every match. The game checks the cars every few seconds: from that check
// on, it destroys a rival each time and meets the objectives of the quest, so that the whole campaign
// can be seen in a few minutes. V8_WIN=-2 destroys the player instead.
extern "C" void func_8014FF8C(uint8_t* rdram, recomp_context* ctx); // Destroys a car and tells it

extern "C" void v8_hook_match_step(uint8_t* rdram, recomp_context* ctx) {
    static const char* const text = std::getenv("V8_WIN");
    if (text == nullptr) return;
    static const int from = std::atoi(text);
    constexpr gpr kSteps = (gpr)(int32_t)0x801FEF10;   // Checks since the match started
    constexpr gpr kObjects = (gpr)(int32_t)0x801FEBC8;
    constexpr gpr kQuest = (gpr)(int32_t)0x801F6B80;
    const int step = MEM_W(0, kSteps);
    if (step < std::abs(from)) return;
    if (from > 0) {
        MEM_B(0, kQuest) = MEM_B(2, kQuest) & 0x3F; // Objective B: what had to be destroyed
        MEM_B(3, kQuest) = 0;                       // Objective A: how many objects are left
    }
    for (gpr node = MEM_W(0, kObjects); node != 0 && MEM_W(0, node) != 0; node = MEM_W(0, node)) {
        const gpr object = MEM_W(8, node);
        if (MEM_BU(8, object) != 2 || MEM_HU(0x1C, object) == 0) continue; // Only cars that are still running
        if ((MEM_H(0xA, object) < 0) != (from < 0)) continue;              // Players have a negative number
        fprintf(stderr, "[Win] check %d, car %d\n", step, MEM_H(0xA, object));
        recomp_context call = *ctx;
        call.r4 = object;
        func_8014FF8C(rdram, &call);
        break;
    }
}

// The camera never goes below the ground, except when what it looks at is already below it (a tunnel).
// But a wrecked car sinks a little into the ground, and then the camera that circles it at the end of
// the match went under the hills. 0x10000 is one tile of the terrain; the wreck sinks about 0x1200.
extern "C" gpr v8_hook_camera_ground(uint8_t* rdram, gpr camera, gpr target, gpr ground) {
    constexpr uint32_t kCircling = 0x02000000;
    const int64_t depth = (int64_t)(int32_t)target - (int32_t)ground; // Y grows downwards
    const bool sunk = (MEM_W(4, camera) & kCircling) && depth >= 0 && depth < 0x4000;
    return sunk ? (gpr)((int32_t)ground - 1) : target;
}

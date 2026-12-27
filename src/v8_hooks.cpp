#include "v8_hooks.h"
#include "v8_dlls.h"
#include "v8_i18n.h"
#include "librecomp/overlays.hpp"
#include "ultramodern/ultramodern.hpp"

extern "C" void yield_self_1ms(uint8_t* rdram);
extern "C" void func_801280C0(uint8_t* rdram, recomp_context* ctx);

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

extern "C" gpr v8_hook_wait_tick(uint8_t* rdram, gpr elapsed) {
    // The simulation advances once per screen refresh. If none has passed, the game draws the
    // same instant again, which wastes half of the work and overwrites the buffer on screen.
    // Demos have their own wait. The limit avoids hanging if the refresh counter stops.
    if (MEM_W(0, (gpr)(int32_t)0x80191178) != 0) return elapsed;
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
    uint8_t write_idx = rdram[0x190281u ^ 3u];
    uint8_t read_idx  = rdram[0x19116Cu ^ 3u];
    if (write_idx == read_idx) {
        yield_self_1ms(rdram);
    } else {
        ultramodern::check_running_queue(rdram);
    }
}

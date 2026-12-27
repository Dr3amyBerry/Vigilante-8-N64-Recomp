#include "v8_hooks.h"
#include "v8_dlls.h"
#include "v8_i18n.h"
#include "librecomp/overlays.hpp"
#include "ultramodern/ultramodern.hpp"

extern "C" void yield_self_1ms(uint8_t* rdram);

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <mutex>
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

    int default_resolution() {
        const char* value = std::getenv("V8_RESOLUTION");
#ifdef __ANDROID__
        char prop[PROP_VALUE_MAX] = {};
        if (__system_property_get("debug.v8.resolution", prop) > 0) value = prop;
#endif
        return (value && value[0] >= '0' && value[0] <= '2') ? value[0] - '0' : 2;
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

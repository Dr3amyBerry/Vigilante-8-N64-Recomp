#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>
#ifdef __ANDROID__
#include <android/log.h>
void v8_log(int level, const char* format, ...); // Also for the report of the launcher
#define RT64_LOGI(...) v8_log(ANDROID_LOG_INFO, __VA_ARGS__)
#else
#define RT64_LOGI(...) do { fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); fflush(stderr); } while(0)
#endif

#include "gbi/rt64_gbi.h"
#include "hle/rt64_application.h"
#include "common/rt64_black_box.h"
#include "common/rt64_thread.h"
#include "v8_hooks.h"
#include "ultramodern/config.hpp"
#include "ultramodern/renderer_context.hpp"
#include "ultramodern/ultramodern.hpp"

// Counter of the main loop of a match, in the memory of the game
#ifdef V8_SECOND
static constexpr uint32_t kMatchLoops = 0x1982E4;
static constexpr uint32_t kSplit = 0x18F0D4;  // 0 = one view, 1 = one on top of the other, 2 = side by side, 3 = four
#else
static constexpr uint32_t kSplit = 0x181530;
static constexpr uint32_t kMatchLoops = 0x190ACC;
#endif

static uint8_t DMEM[0x1000];
static uint8_t IMEM[0x1000];

static unsigned int MI_INTR_REG = 0;
static unsigned int DPC_START_REG = 0;
static unsigned int DPC_END_REG = 0;
static unsigned int DPC_CURRENT_REG = 0;
static unsigned int DPC_STATUS_REG = 0;
static unsigned int DPC_CLOCK_REG = 0;
static unsigned int DPC_BUFBUSY_REG = 0;
static unsigned int DPC_PIPEBUSY_REG = 0;
static unsigned int DPC_TMEM_REG = 0;

static void dummy_check_interrupts() {}

static RT64::UserConfiguration::AspectRatio to_rt64(ultramodern::renderer::AspectRatio option) {
    switch (option) {
        case ultramodern::renderer::AspectRatio::Expand:   return RT64::UserConfiguration::AspectRatio::Expand;
        case ultramodern::renderer::AspectRatio::Manual:   return RT64::UserConfiguration::AspectRatio::Manual;
        case ultramodern::renderer::AspectRatio::Original:
        default:                                           return RT64::UserConfiguration::AspectRatio::Original;
    }
}

static RT64::UserConfiguration::Antialiasing to_rt64(ultramodern::renderer::Antialiasing option) {
    switch (option) {
        case ultramodern::renderer::Antialiasing::MSAA2X: return RT64::UserConfiguration::Antialiasing::MSAA2X;
        case ultramodern::renderer::Antialiasing::MSAA4X: return RT64::UserConfiguration::Antialiasing::MSAA4X;
        case ultramodern::renderer::Antialiasing::MSAA8X: return RT64::UserConfiguration::Antialiasing::MSAA8X;
        case ultramodern::renderer::Antialiasing::None:
        default:                                          return RT64::UserConfiguration::Antialiasing::None;
    }
}

static RT64::UserConfiguration::RefreshRate to_rt64(ultramodern::renderer::RefreshRate option) {
    switch (option) {
        case ultramodern::renderer::RefreshRate::Display:  return RT64::UserConfiguration::RefreshRate::Display;
        case ultramodern::renderer::RefreshRate::Manual:   return RT64::UserConfiguration::RefreshRate::Manual;
        case ultramodern::renderer::RefreshRate::Original:
        default:                                           return RT64::UserConfiguration::RefreshRate::Original;
    }
}

static RT64::UserConfiguration::InternalColorFormat to_rt64(ultramodern::renderer::HighPrecisionFramebuffer option) {
    switch (option) {
        case ultramodern::renderer::HighPrecisionFramebuffer::On:   return RT64::UserConfiguration::InternalColorFormat::High;
        case ultramodern::renderer::HighPrecisionFramebuffer::Auto: return RT64::UserConfiguration::InternalColorFormat::Automatic;
        case ultramodern::renderer::HighPrecisionFramebuffer::Off:
        default:                                                    return RT64::UserConfiguration::InternalColorFormat::Standard;
    }
}

static void apply_config(RT64::Application* app, const ultramodern::renderer::GraphicsConfig& config) {
    switch (config.res_option) {
        default:
        case ultramodern::renderer::Resolution::Auto:
            app->userConfig.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
            app->userConfig.downsampleMultiplier = 1;
            break;
        case ultramodern::renderer::Resolution::Original:
            app->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
            app->userConfig.resolutionMultiplier = std::max(config.ds_option, 1);
            app->userConfig.downsampleMultiplier = std::max(config.ds_option, 1);
            break;
        case ultramodern::renderer::Resolution::Original2x:
            app->userConfig.resolution = RT64::UserConfiguration::Resolution::Manual;
            app->userConfig.resolutionMultiplier = 2.0 * std::max(config.ds_option, 1);
            app->userConfig.downsampleMultiplier = std::max(config.ds_option, 1);
            break;
    }

    app->userConfig.aspectRatio = to_rt64(config.ar_option);
    app->userConfig.extAspectRatio = RT64::UserConfiguration::AspectRatio::Expand; // v8_hook_hud places the HUD across the whole screen.
    app->userConfig.antialiasing = to_rt64(config.msaa_option);
    app->userConfig.refreshRate = to_rt64(config.rr_option);
    app->userConfig.refreshRateTarget = config.rr_manual_value;
    app->userConfig.internalColorFormat = to_rt64(config.hpfb_option);
    app->userConfig.displayBuffering = RT64::UserConfiguration::DisplayBuffering::Triple;
    app->userConfig.idleWorkActive = false;
    app->userConfig.presentWait = RT64::UserConfiguration::PresentWait::Disabled;
}

static ultramodern::renderer::SetupResult map_setup_result(RT64::Application::SetupResult r) {
    switch (r) {
        case RT64::Application::SetupResult::Success:                 return ultramodern::renderer::SetupResult::Success;
        case RT64::Application::SetupResult::DynamicLibrariesNotFound:return ultramodern::renderer::SetupResult::DynamicLibrariesNotFound;
        case RT64::Application::SetupResult::InvalidGraphicsAPI:      return ultramodern::renderer::SetupResult::InvalidGraphicsAPI;
        case RT64::Application::SetupResult::GraphicsAPINotFound:     return ultramodern::renderer::SetupResult::GraphicsAPINotFound;
        case RT64::Application::SetupResult::GraphicsDeviceNotFound:  return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
    }
    return ultramodern::renderer::SetupResult::GraphicsDeviceNotFound;
}

static ultramodern::renderer::GraphicsApi map_api(RT64::UserConfiguration::GraphicsAPI api) {
    switch (api) {
        case RT64::UserConfiguration::GraphicsAPI::D3D12:  return ultramodern::renderer::GraphicsApi::D3D12;
        case RT64::UserConfiguration::GraphicsAPI::Vulkan: return ultramodern::renderer::GraphicsApi::Vulkan;
        case RT64::UserConfiguration::GraphicsAPI::Metal:  return ultramodern::renderer::GraphicsApi::Metal;
        default:                                           return ultramodern::renderer::GraphicsApi::Auto;
    }
}

static const char* api_name_str(ultramodern::renderer::GraphicsApi api) {
    switch (api) {
        case ultramodern::renderer::GraphicsApi::D3D12:  return "D3D12";
        case ultramodern::renderer::GraphicsApi::Vulkan: return "Vulkan";
        case ultramodern::renderer::GraphicsApi::Metal:  return "Metal";
        default:                                         return "Auto";
    }
}

static const char* gbi_ucode_name(RT64::GBIUCode u) {
    switch (u) {
        case RT64::GBIUCode::RDP:       return "RDP";
        case RT64::GBIUCode::F3D:       return "F3D";
        case RT64::GBIUCode::F3DGOLDEN: return "F3DGOLDEN";
        case RT64::GBIUCode::F3DPD:     return "F3DPD";
        case RT64::GBIUCode::F3DWAVE:   return "F3DWAVE";
        case RT64::GBIUCode::F3DEX:     return "F3DEX";
        case RT64::GBIUCode::F3DEX2:    return "F3DEX2";
        case RT64::GBIUCode::F3DZEX2:   return "F3DZEX2";
        case RT64::GBIUCode::S2DEX:     return "S2DEX";
        case RT64::GBIUCode::S2DEX2:    return "S2DEX2";
        case RT64::GBIUCode::L3DEX2:    return "L3DEX2";
        default:                        return "Unknown";
    }
}

namespace v8 {
    extern bool g_dump_dl_only;
    extern bool g_headless_cpu_test;
    extern void log_audio_stats();
    extern std::atomic<float> g_view_scale;
    static std::atomic<RT64::DepthProbe*> g_depth_probe{ nullptr };

    bool display_depth(int32_t x, int32_t y, uint16_t& depth) {
        RT64::DepthProbe* probe = g_depth_probe;
        return (probe != nullptr) && probe->sample(x, y, depth);
    }
    class RT64Context : public ultramodern::renderer::RendererContext {
    public:
        RT64Context(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
            static unsigned char dummy_header[0x40] = {};
            RT64::Application::Core core{};
#if defined(_WIN32)
            core.window = window_handle.window;
#else
            core.window = window_handle;
#endif
            core.checkInterrupts = dummy_check_interrupts;
            core.HEADER = dummy_header;
            core.RDRAM = rdram;
            core.DMEM = DMEM;
            core.IMEM = IMEM;
            core.MI_INTR_REG = &MI_INTR_REG;
            core.DPC_START_REG = &DPC_START_REG;
            core.DPC_END_REG = &DPC_END_REG;
            core.DPC_CURRENT_REG = &DPC_CURRENT_REG;
            core.DPC_STATUS_REG = &DPC_STATUS_REG;
            core.DPC_CLOCK_REG = &DPC_CLOCK_REG;
            core.DPC_BUFBUSY_REG = &DPC_BUFBUSY_REG;
            core.DPC_PIPEBUSY_REG = &DPC_PIPEBUSY_REG;
            core.DPC_TMEM_REG = &DPC_TMEM_REG;

            auto* vi = ultramodern::renderer::get_vi_regs();
            core.VI_STATUS_REG = &vi->VI_STATUS_REG;
            core.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG;
            core.VI_WIDTH_REG = &vi->VI_WIDTH_REG;
            core.VI_INTR_REG = &vi->VI_INTR_REG;
            core.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG;
            core.VI_TIMING_REG = &vi->VI_TIMING_REG;
            core.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG;
            core.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
            core.VI_LEAP_REG = &vi->VI_LEAP_REG;
            core.VI_H_START_REG = &vi->VI_H_START_REG;
            core.VI_V_START_REG = &vi->VI_V_START_REG;
            core.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
            core.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG;
            core.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;

            RT64::ApplicationConfiguration appCfg;
            appCfg.useConfigurationFile = false;
            app = std::make_unique<RT64::Application>(core, appCfg);

            auto cur_cfg = ultramodern::renderer::get_graphics_config();
            apply_config(app.get(), cur_cfg);
#ifdef V8_SECOND
            // The menus save what is under the cursor and put it back on every frame. With noise on top it would never come back the same.
            app->emulatorConfig.dither.postBlendNoise = false;
#endif
            app->userConfig.developerMode = developer_mode;
            switch (cur_cfg.api_option) {
                case ultramodern::renderer::GraphicsApi::Vulkan:
                    app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::Vulkan;
                    break;
                case ultramodern::renderer::GraphicsApi::D3D12:
                default:
                    app->userConfig.graphicsAPI = RT64::UserConfiguration::GraphicsAPI::D3D12;
                    break;
            }

            uint32_t tid = 0;
#ifdef _WIN32
            tid = window_handle.thread_id;
#endif
            setup_result = map_setup_result(app->setup(tid));
            chosen_api = map_api(app->chosenGraphicsAPI);
            if (setup_result != ultramodern::renderer::SetupResult::Success) {
                fprintf(stderr, "[RT64] setup failed: %d\n", static_cast<int>(setup_result));
                app.reset();
                return;
            }
            g_depth_probe = &app->state->depthProbe;
            app->setFullScreen(cur_cfg.wm_option == ultramodern::renderer::WindowMode::Fullscreen);
            app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::Console;
            // The switch goes back to the slower way for comparisons.
            const bool fastMenus = (RT64::developerSwitch("debug.v8.menus", "V8_MENUS") == 0);
            // The menus draw the cars on their own and use them as textures. Copying them on the GPU is only right for what was drawn by
            // the same display list: the game reuses that memory, and the title loses its logo if older contents are taken from there.
            app->emulatorConfig.framebuffer.copyWithGPU = fastMenus;
            app->emulatorConfig.framebuffer.copyOnlyWithinList = true;
            app->emulatorConfig.framebuffer.skipMenuBuffers = fastMenus;
#ifdef __ANDROID__
            // Rendering the scene a second time for the game's memory halves the frame rate. The switch brings it back for comparisons.
            app->emulatorConfig.framebuffer.skipDisplayBuffers = (RT64::developerSwitch("debug.v8.copia", "V8_COPIA") == 0);
#endif
            app->updateEmulatorConfig();
            app->updateEnhancementConfig();
            std::string devName = app->device ? app->device->getDescription().name : "(unknown)";
            RT64_LOGI("[RT64] initialized successfully (API=%s, Device=%s)",
                    api_name_str(chosen_api), devName.c_str());
        }

        ~RT64Context() override { g_depth_probe = nullptr; }

        bool valid() override { return static_cast<bool>(app); }

        bool update_config(const ultramodern::renderer::GraphicsConfig& old_cfg,
                           const ultramodern::renderer::GraphicsConfig& new_cfg) override {
            if (!app) return false;
            if (old_cfg.rr_option != new_cfg.rr_option || old_cfg.rr_manual_value != new_cfg.rr_manual_value) {
                auto rate_only = old_cfg;
                rate_only.rr_option = new_cfg.rr_option;
                rate_only.rr_manual_value = new_cfg.rr_manual_value;
                if (rate_only == new_cfg) {
                    app->userConfig.refreshRate = to_rt64(new_cfg.rr_option);
                    app->userConfig.refreshRateTarget = new_cfg.rr_manual_value;
                    app->updateUserConfig(false);
                    return true;
                }
            }
            apply_config(app.get(), new_cfg);
            app->updateUserConfig(true);
            app->setFullScreen(new_cfg.wm_option == ultramodern::renderer::WindowMode::Fullscreen);
            return true;
        }

        void enable_instant_present() override {
            if (app) {
                app->enhancementConfig.presentation.mode = RT64::EnhancementConfiguration::Presentation::Mode::PresentEarly;
                app->updateEnhancementConfig();
            }
        }

        void send_dl(const OSTask* task) override {
            if (!app || !task || v8_catching_up()) return;
            static bool logged_gbi = false;
            static const bool fast_cores = (RT64::Thread::preferFastCores(), true);
            (void)fast_cores;
            app->state->rsp->reset();
            app->interpreter->loadUCodeGBI(task->t.ucode & 0x3FFFFFF, task->t.ucode_data & 0x3FFFFFF, true);
            if (!logged_gbi) {
                auto* gbi = app->interpreter->hleGBI;
                fprintf(stderr, "[RT64] matched GBI=%s\n", gbi ? gbi_ucode_name(gbi->ucode) : "NULL");
                fflush(stderr);
                logged_gbi = true;
            }
            // A match always aims for 60. Otherwise a few slow frames in a row make RT64 take it for a game that runs at 30: it
            // starts generating frames in between, which is slower, and the match can't get back to full speed.
            const bool match = v8_match_running();
            app->state->extended.sideViews = match && *reinterpret_cast<const uint32_t*>(app->core.RDRAM + kSplit) > 1;
            // The same happens in the driver selection, where the cars fell in slow motion.
            const bool selection = (app->state->pictureWorkloads >= RT64::State::MinimumPictureWorkloads);
            app->state->extended.refreshRate = (match || selection) ? 60 : UINT16_MAX;
            // Menus draw over the memory of other pictures, so they keep the original timing.
            ultramodern::set_show_on_swap(match);
            app->presentQueue->followDisplay = match;
            app->processDisplayLists(app->core.RDRAM, task->t.data_ptr & 0x3FFFFFF, 0, true);
            dl_frames++;
        }

        void send_dummy_workload(uint32_t fb_address) override {
            (void)fb_address;
        }

        void update_screen() override {
            if (!app || v8_catching_up()) return;
            const auto* shared = app->presentQueue->ext.sharedResources;
            if (app->userConfig.aspectRatio == RT64::UserConfiguration::AspectRatio::Expand && shared->swapChainHeight > 0) {
                const float ratio = float(shared->swapChainWidth) / float(shared->swapChainHeight);
                g_view_scale.store(std::clamp(ratio * 0.75f, 1.0f, 2.5f), std::memory_order_relaxed);
            } else {
                g_view_scale.store(1.0f, std::memory_order_relaxed);
            }
            app->updateScreen();
            ultramodern::set_refresh_delay(std::chrono::microseconds{ app->presentQueue->refreshDelay.load(std::memory_order_relaxed) });
            vi_frames++;
            auto now = std::chrono::steady_clock::now();
            if (last_fps_log.time_since_epoch().count() == 0) {
                last_fps_log = now;
            } else {
                double elapsed = std::chrono::duration<double>(now - last_fps_log).count();
                if (elapsed >= 2.0) {
                    const uint64_t submitted = app->presentQueue->submittedFrames.load(std::memory_order_relaxed);
                    const double fps = (submitted - last_submitted) / elapsed;
                    last_submitted = submitted;
                    // Main loop counter of a match. The game sends two display lists per frame and
                    // demos are locked to 30, so this is the only real frame rate.
                    const uint32_t loops = *reinterpret_cast<const uint32_t*>(app->core.RDRAM + kMatchLoops);
                    const uint32_t game_frames = (loops >= last_loops) ? loops - last_loops : 0;
                    last_loops = loops;
                    RT64_LOGI("[RT64] Perf: %.1f DL/s, %.1f VI/s, %.1f presents/s, %.1f game/s",
                            dl_frames / elapsed, vi_frames / elapsed, fps, game_frames / elapsed);
                    v8::log_audio_stats();
                    dl_frames = 0;
                    vi_frames = 0;
                    last_fps_log = now;
                }
            }
        }

        void shutdown() override {
            if (app) {
                app->end();
            }
        }

        uint32_t get_display_framerate() const override {
            return app ? app->presentQueue->ext.sharedResources->swapChainRate : 60;
        }

        float get_resolution_scale() const override {
            return 1.0f;
        }

    private:
        std::unique_ptr<RT64::Application> app;
        uint32_t last_loops = 0;
        uint64_t dl_frames = 0;
        uint64_t vi_frames = 0;
        uint64_t last_submitted = 0;
        std::chrono::steady_clock::time_point last_fps_log{};
    };

    // CPU-only Display List & Microcode Inspector (NEVER creates a GPU device!)
    class CpuDumpDLContext : public ultramodern::renderer::RendererContext {
    public:
        explicit CpuDumpDLContext(uint8_t* rdram_) : rdram(rdram_) {
            setup_result = ultramodern::renderer::SetupResult::Success;
            chosen_api = ultramodern::renderer::GraphicsApi::D3D12;
            fprintf(stderr, "[CPU-DUMP] Headless CPU-only DL inspector active (NO GPU initialized)\n");
            fflush(stderr);
        }
        bool valid() override { return true; }
        bool update_config(const ultramodern::renderer::GraphicsConfig&, const ultramodern::renderer::GraphicsConfig&) override { return true; }
        void enable_instant_present() override {}
        void send_dummy_workload(uint32_t) override {}
        void update_screen() override {
            auto* vi = ultramodern::renderer::get_vi_regs();
            if (vi && (vi->VI_STATUS_REG != last_vi_status || vi->VI_ORIGIN_REG != last_vi_origin ||
                       vi->VI_H_START_REG != last_vi_hstart || vi->VI_WIDTH_REG != last_vi_width)) {
                last_vi_status = vi->VI_STATUS_REG;
                last_vi_origin = vi->VI_ORIGIN_REG;
                last_vi_hstart = vi->VI_H_START_REG;
                last_vi_width  = vi->VI_WIDTH_REG;
                fprintf(stderr, "[CPU-VI] STATUS=0x%08X ORIGIN=0x%08X WIDTH=%u H_START=0x%08X V_START=0x%08X X_SCALE=0x%08X Y_SCALE=0x%08X\n",
                        vi->VI_STATUS_REG, vi->VI_ORIGIN_REG, vi->VI_WIDTH_REG,
                        vi->VI_H_START_REG, vi->VI_V_START_REG, vi->VI_X_SCALE_REG, vi->VI_Y_SCALE_REG);
                fflush(stderr);
            }
        }
        void shutdown() override {}
        uint32_t get_display_framerate() const override { return 60; }
        float get_resolution_scale() const override { return 1.0f; }

        void send_dl(const OSTask* task) override {
            if (!task) return;
            if (g_headless_cpu_test) {
                if (dl_count < 10 || (dl_count % 60) == 0) {
                    fprintf(stderr, "[HEADLESS] Gfx Task #%llu data_ptr=0x%08X\n",
                            (unsigned long long)dl_count, task->t.data_ptr);
                    fflush(stderr);
                }
                dl_count++;
                return;
            }
            uint32_t text_phys = task->t.ucode & 0x3FFFFFF;
            uint32_t data_phys = task->t.ucode_data & 0x3FFFFFF;
            uint32_t dl_phys   = task->t.data_ptr & 0x3FFFFFF;
            RT64::GBI* gbi = gbiManager.getGBIForUCode(rdram, text_phys & 0xFFFFF8, data_phys & 0xFFFFF8);
            fprintf(stderr, "\n=== [CPU-DUMP] Gfx Task #%llu ===\n", (unsigned long long)dl_count);
            fprintf(stderr, "  type=%u flags=0x%X ucode=0x%08X (size=0x%X) ucode_data=0x%08X (size=0x%X)\n",
                    task->t.type, task->t.flags, task->t.ucode, task->t.ucode_size,
                    task->t.ucode_data, task->t.ucode_data_size);
            fprintf(stderr, "  data_ptr=0x%08X data_size=0x%X yield_ptr=0x%08X\n",
                    task->t.data_ptr, task->t.data_size, task->t.yield_data_ptr);
            fprintf(stderr, "  RT64 GBI match: %s (ptr=%p)\n",
                    gbi ? gbi_ucode_name(gbi->ucode) : "NULL", (void*)gbi);

            // Walk display list with segment table and call stack
            uint32_t segs[16] = {};
            struct Frame { uint32_t pc; int depth; };
            std::vector<Frame> stack;
            uint32_t pc = dl_phys;
            int depth = 0;
            int cmd_count = 0;
            constexpr int MAX_CMDS = 50000;
            constexpr uint32_t RDRAM_LIMIT = 0x800000;
            int unknown_ops = 0;
            int op_counts[256] = {};
            uint32_t cur_timg_addr = 0, cur_timg_w = 0, cur_timg_fmt = 0, cur_timg_siz = 0;
            uint32_t yuv_timg_addr = 0;
            uint32_t max_tex_end = 0;
            uint32_t max_ult = 0;
            int oob_tex_count = 0;
            struct CmdLog { int idx; int depth; uint32_t pc; uint32_t w0; uint32_t w1; uint8_t op; bool ok; };
            std::vector<CmdLog> tail_log;

            while (cmd_count < MAX_CMDS) {
                if (pc + 8 > RDRAM_LIMIT || (pc & 7) != 0) {
                    fprintf(stderr, "  [!] INVALID PC: 0x%08X\n", pc);
                    break;
                }
                uint32_t w0 = *reinterpret_cast<const uint32_t*>(&rdram[pc]);
                uint32_t w1 = *reinterpret_cast<const uint32_t*>(&rdram[pc + 4]);
                uint8_t op = static_cast<uint8_t>(w0 >> 24);
                bool has_handler = (gbi != nullptr && gbi->map[op] != nullptr);
                if (!has_handler) unknown_ops++;
                op_counts[op]++;

                if (op == 0xFD) { // G_SETTIMG
                    cur_timg_fmt = (w0 >> 21) & 7;
                    cur_timg_siz = (w0 >> 19) & 3;
                    cur_timg_w   = (w0 & 0xFFF) + 1;
                    uint32_t seg = (w1 >> 24) & 0xF;
                    cur_timg_addr = (w1 >= 0x80000000u) ? (w1 & 0x00FFFFFFu) : ((segs[seg] + (w1 & 0x00FFFFFFu)) & 0x00FFFFFFu);
                    if (cur_timg_fmt == 1 && yuv_timg_addr == 0) yuv_timg_addr = cur_timg_addr;
                } else if (op == 0xF3) { // G_LOADBLOCK
                    uint32_t uls = (w0 >> 12) & 0xFFF;
                    uint32_t ult = w0 & 0xFFF;
                    uint32_t lrs = (w1 >> 12) & 0xFFF;
                    if (ult > max_ult) max_ult = ult;
                    uint32_t bpr = (cur_timg_w << cur_timg_siz) >> 1;
                    uint32_t boff = (uls << cur_timg_siz) >> 1;
                    uint32_t tstart = cur_timg_addr + boff + bpr * ult;
                    uint32_t wcnt = ((lrs >= uls) ? ((lrs - uls) >> (4 - cur_timg_siz)) + 1 : 0);
                    uint32_t tend = tstart + (wcnt << 3);
                    if (tend > max_tex_end) max_tex_end = tend;
                    if (tend > RDRAM_LIMIT) oob_tex_count++;
                }

                if (cmd_count < 45 || !has_handler || op == 0xDE || op == 0xDF || op == 0xFF || op == 0xFE || op == 0xFD || op == 0xED || op == 0xE9 || op == 0xF5) {
                    fprintf(stderr, "  [%05d] d=%d 0x%06X: %08X %08X  op=0x%02X%s\n",
                            cmd_count, depth, pc, w0, w1, op, has_handler ? "" : " [UNKNOWN!]");
                }
                if (tail_log.size() >= 30) tail_log.erase(tail_log.begin());
                tail_log.push_back({cmd_count, depth, pc, w0, w1, op, has_handler});
                cmd_count++;
                pc += 8;

                // Track G_MOVEWORD segment (F3DEX2: op=0xDB, index=(w0>>16)&0xFF == 6, seg=((w0&0xFFFF)>>2)&0xF)
                if (op == 0xDB && ((w0 >> 16) & 0xFF) == 0x06) {
                    uint32_t seg = ((w0 & 0xFFFF) >> 2) & 0xF;
                    segs[seg] = w1 & 0x00FFFFFF;
                    fprintf(stderr, "      -> SET SEGMENT[%u] = 0x%06X\n", seg, segs[seg]);
                } else if (op == 0xDE) { // G_DL (F3DEX2)
                    uint8_t push = static_cast<uint8_t>((w0 >> 16) & 0xFF);
                    uint32_t seg = (w1 >> 24) & 0xF;
                    uint32_t target = (w1 >= 0x80000000u) ? (w1 & 0x00FFFFFFu) : ((segs[seg] + (w1 & 0x00FFFFFFu)) & 0x00FFFFFFu);
                    if (push == 0) {
                        if (stack.size() >= 18) {
                            fprintf(stderr, "  [!] DL stack overflow!\n");
                            break;
                        }
                        stack.push_back({pc, depth});
                        depth++;
                    }
                    pc = target;
                } else if (op == 0xDF) { // G_ENDDL (F3DEX2)
                    if (stack.empty()) break;
                    auto fr = stack.back();
                    stack.pop_back();
                    pc = fr.pc;
                    depth = fr.depth;
                }
            }
            fprintf(stderr, "  --- Last %zu commands ---\n", tail_log.size());
            for (const auto& c : tail_log) {
                fprintf(stderr, "  [%05d] d=%d 0x%06X: %08X %08X  op=0x%02X%s\n",
                        c.idx, c.depth, c.pc, c.w0, c.w1, c.op, c.ok ? "" : " [UNKNOWN!]");
            }
            fprintf(stderr, "  Summary: cmds=%d unknown=%d G_LOADBLOCK(0xF3)=%d G_TEXRECT(0xE4)=%d G_SETTIMG(0xFD)=%d\n",
                    cmd_count, unknown_ops, op_counts[0xF3], op_counts[0xE4], op_counts[0xFD]);
            fprintf(stderr, "  Texture bounds: max_ult=0x%X max_tex_end=0x%08X oob_count=%d\n",
                    max_ult, max_tex_end, oob_tex_count);
            if (dl_count == 1 && yuv_timg_addr != 0 && yuv_timg_addr + 0x40000 < RDRAM_LIMIT) {
                auto dump_yuv = [&](uint32_t off, const char* label) {
                    fprintf(stderr, "  YUV sample %s (0x%06X):", label, yuv_timg_addr + off);
                    for (uint32_t i = 0; i < 32; i++) {
                        uint8_t b = rdram[(yuv_timg_addr + off + i) ^ 3];
                        fprintf(stderr, "%s%02X", (i % 4 == 0) ? " " : "", b);
                    }
                    fprintf(stderr, "\n");
                };
                dump_yuv(0x00000, "start");
                dump_yuv(0x20000, "mid1");
                dump_yuv(0x40000, "mid2");
            }
            fprintf(stderr, "=== [CPU-DUMP] End Task #%llu ===\n", (unsigned long long)dl_count);
            fflush(stderr);
            dl_count++;
            if (dl_count >= 2) {
                fprintf(stderr, "[CPU-DUMP] Captured Gfx task #0 and #1 cleanly. Exiting.\n");
                fflush(stderr);
                std::_Exit(0);
            }
        }
    private:
        uint8_t* rdram;
        RT64::GBIManager gbiManager;
        uint64_t dl_count = 0;
        uint32_t last_vi_status = 0xFFFFFFFF;
        uint32_t last_vi_origin = 0xFFFFFFFF;
        uint32_t last_vi_hstart = 0xFFFFFFFF;
        uint32_t last_vi_width  = 0xFFFFFFFF;
    };

    std::unique_ptr<ultramodern::renderer::RendererContext> create_render_context(
        uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
        if (g_dump_dl_only) {
            return std::make_unique<CpuDumpDLContext>(rdram);
        }
        return std::make_unique<RT64Context>(rdram, window_handle, developer_mode);
    }
}

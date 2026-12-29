#ifdef __ANDROID__

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>
#include <unwind.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "hle/rt64_android_window.h"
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
#include "v8_game.h"
#include "v8_hooks.h"
#include "v8_mods.h"
#include "v8_track.h"
#include "v8_net.h"
#include "v8_save.h"
#include "v8_i18n.h"
#include "xxHash/xxh3.h"

#define LOG_TAG "V8Recomp"
#define LOGI(...) v8_log(ANDROID_LOG_INFO, __VA_ARGS__)
#define LOGE(...) v8_log(ANDROID_LOG_ERROR, __VA_ARGS__)

// ---------- What is left when something goes wrong ----------
// log.txt has this session and log_before.txt the last one. If the game can't go on, problem.txt says why, and the launcher shows it
// (Report.java). Everything stays in the private folder of the application until the user shares it.
namespace {
    std::atomic<int> g_log_file{ -1 };
    std::string g_problem_path;       // Set before the crash handler
    std::atomic<size_t> g_log_size{ 0 };
    constexpr size_t kMostLog = 1024 * 1024;
    const auto g_log_start = std::chrono::steady_clock::now();

    void log_line(const char* text, size_t size) {
        const int file = g_log_file.load();
        if (file < 0 || g_log_size.fetch_add(size + 12) > kMostLog) return;
        char line[640];
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_log_start).count();
        const int head = std::snprintf(line, sizeof(line), "%8.2f ", now);
        size = std::min(size, sizeof(line) - size_t(head) - 1);
        std::memcpy(line + head, text, size);
        line[size_t(head) + size] = '\n';
        if (write(file, line, size_t(head) + size + 1) < 0) return;
    }

    void write_problem(const char* text, bool first) {
        const int file = open(g_problem_path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | (first ? O_TRUNC : O_APPEND), 0600);
        if (file < 0) return;
        if (write(file, text, std::strlen(text)) < 0 || write(file, "\n", 1) < 0) {}
        close(file);
    }

    constexpr int kCrashes[] = { SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGSEGV, SIGTRAP };
    struct sigaction g_before[std::size(kCrashes)];

    void on_crash(int signal, siginfo_t* info, void*) {
        static std::atomic<bool> known{ false };
        if (!known.exchange(true)) {
            char text[400], thread[32] = {};
            prctl(PR_GET_NAME, thread);
            const auto note = [&](bool first) { log_line(text, std::strlen(text)); write_problem(text, first); };
            std::snprintf(text, sizeof(text), "[CRASH] signal %d (%s), code %d, address %p, thread %s", signal, strsignal(signal), info->si_code, info->si_addr, thread);
            note(true);
            struct Frames { uintptr_t at[32]; int count; } frames{};
            _Unwind_Backtrace([](_Unwind_Context* context, void* to) {
                Frames& f = *static_cast<Frames*>(to);
                if (f.count < 32) f.at[f.count++] = _Unwind_GetIP(context);
                return f.count < 32 ? _URC_NO_REASON : _URC_END_OF_STACK;
            }, &frames);
            for (int i = 0; i < frames.count; i++) {
                Dl_info where{};
                const bool found = dladdr(reinterpret_cast<void*>(frames.at[i]), &where) != 0 && where.dli_fname != nullptr;
                const char* file = found ? std::strrchr(where.dli_fname, '/') : nullptr;
                std::snprintf(text, sizeof(text), "  #%02d %s+0x%zx %.200s", i, file != nullptr ? file + 1 : "?", size_t(frames.at[i] - (found ? uintptr_t(where.dli_fbase) : 0)), found && where.dli_sname != nullptr ? where.dli_sname : "");
                note(false);
            }
            usleep(150 * 1000); // What was said just before is still on its way to the file.
        }
        // Then, what the system does with any crash
        for (size_t i = 0; i < std::size(kCrashes); i++) if (kCrashes[i] == signal) sigaction(signal, &g_before[i], nullptr);
        if (info->si_code <= 0) syscall(SYS_tgkill, getpid(), gettid(), signal);
    }

    void open_log(const std::string& folder) {
        if (g_log_file.load() >= 0) return;
        const std::string path = folder + "/log.txt";
        std::rename(path.c_str(), (folder + "/log_before.txt").c_str());
        g_problem_path = folder + "/problem.txt";
        g_log_file.store(open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0600));
        struct sigaction action{};
        action.sa_sigaction = on_crash;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigemptyset(&action.sa_mask);
        for (size_t i = 0; i < std::size(kCrashes); i++) sigaction(kCrashes[i], &action, &g_before[i]);
    }
}

void v8_log(int level, const char* format, ...) {
    char text[600];
    va_list values;
    va_start(values, format);
    const int size = std::vsnprintf(text, sizeof(text), format, values);
    va_end(values);
    __android_log_write(level, LOG_TAG, text);
    if (size > 0) log_line(text, std::min(size_t(size), sizeof(text) - 1));
}

// The game can't start. The process ends without the message of the system, and the launcher comes back and explains it.
[[noreturn]] static void give_up(const std::string& why) {
    LOGE("[ERROR] %s", why.c_str());
    usleep(150 * 1000);
    write_problem(why.c_str(), true);
    _exit(1);
}

void v8_set_initial_resolution(int mode);
extern "C" void recomp_entrypoint(uint8_t* rdram, recomp_context* ctx);
RspExitReason n_aspMain_rsp(uint8_t* rdram, uint32_t ucode_addr);

namespace v8 {
    bool g_dump_dl_only = false;
    bool g_headless_cpu_test = false;
    void register_overlays();
    std::unique_ptr<ultramodern::renderer::RendererContext> create_render_context(
        uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode);
}

// ---------- Low-Latency AAudio 48 kHz Ring Buffer + Smooth Resampler ----------
namespace {
    constexpr uint32_t kOutRate = 48000;
    constexpr size_t kRingCapacity = 32768;

    AAudioStream* g_audio_stream = nullptr;
    uint32_t g_audio_freq = 22050;
    std::mutex g_audio_mutex;
    bool g_audio_paused = false;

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

    aaudio_data_callback_result_t aaudio_data_callback(
        AAudioStream* /*stream*/, void* /*userData*/, void* audioData, int32_t numFrames) {
        auto* out = reinterpret_cast<int16_t*>(audioData);
        size_t out_frames = static_cast<size_t>(std::max(numFrames, 0));
        std::lock_guard<std::mutex> lock(g_audio_mutex);

        const uint32_t in_rate = (g_audio_freq >= 8000 && g_audio_freq <= 96000) ? g_audio_freq : 22050;
        const double step = static_cast<double>(in_rate) / static_cast<double>(kOutRate);
        const size_t prime_threshold = (in_rate * 25) / 1000;

        if (g_audio_paused) {
            std::memset(out, 0, out_frames * 2 * sizeof(int16_t));
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        }

        if (!g_audio_primed) {
            if (g_ring_count < prime_threshold) {
                std::memset(out, 0, out_frames * 2 * sizeof(int16_t));
                return AAUDIO_CALLBACK_RESULT_CONTINUE;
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
                had_underrun = true;
                g_last_l *= 0.96f;
                g_last_r *= 0.96f;
                out[i * 2 + 0] = static_cast<int16_t>(g_last_l);
                out[i * 2 + 1] = static_cast<int16_t>(g_last_r);
            }
        }
        if (had_underrun) g_audio_underruns++;
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

    void audio_open(uint32_t freq) {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        uint32_t clamped = (freq >= 8000 && freq <= 96000) ? freq : 22050;
        g_audio_freq = clamped;
        if (g_audio_stream != nullptr) {
            LOGI("Updated N64 sample rate -> %u Hz (resampling to %u Hz)", g_audio_freq, kOutRate);
            return;
        }
        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) {
            LOGE("AAudio_createStreamBuilder failed");
            return;
        }
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setSampleRate(builder, static_cast<int32_t>(kOutRate));
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setFramesPerDataCallback(builder, 256);
        AAudioStreamBuilder_setDataCallback(builder, aaudio_data_callback, nullptr);

        aaudio_result_t res = AAudioStreamBuilder_openStream(builder, &g_audio_stream);
        AAudioStreamBuilder_delete(builder);
        if (res == AAUDIO_OK && g_audio_stream) {
            AAudioStream_requestStart(g_audio_stream);
            LOGI("AAudio opened @ %d Hz (N64=%u Hz)", AAudioStream_getSampleRate(g_audio_stream), g_audio_freq);
        } else {
            LOGE("AAudio openStream failed: %d", static_cast<int>(res));
            g_audio_stream = nullptr;
        }
    }

    void audio_close() {
        AAudioStream* stream = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_audio_mutex);
            std::swap(stream, g_audio_stream);
        }

        // Closing waits for the callback to finish, and the callback needs the mutex.
        if (stream) {
            AAudioStream_requestStop(stream);
            AAudioStream_close(stream);
        }

        std::lock_guard<std::mutex> lock(g_audio_mutex);
        g_ring_read = g_ring_write = g_ring_count = 0;
        g_resample_pos = 0.0;
        g_audio_primed = false;
    }

    void audio_set_paused(bool paused) {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        g_audio_paused = paused;
        g_audio_primed = false;
        if (!g_audio_stream) return;
        if (paused) {
            AAudioStream_requestPause(g_audio_stream);
        } else {
            AAudioStream_requestStart(g_audio_stream);
        }
    }

    void audio_set_frequency(uint32_t freq) {
        audio_open(freq);
    }

    void audio_queue_samples(int16_t* samples, size_t sample_count) {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        if (!g_audio_stream || !samples || sample_count < 2 || v8_catching_up()) return;
        size_t num_frames = sample_count / 2;

        const size_t max_frames = (g_audio_freq * 220) / 1000;
        const size_t trim_target = (g_audio_freq * 60) / 1000;
        if (g_ring_count + num_frames > max_frames && g_ring_count > trim_target) {
            size_t drop = g_ring_count - trim_target;
            g_ring_read = (g_ring_read + drop) % kRingCapacity;
            g_ring_count -= drop;
            g_audio_overflows++;
        }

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
        if (!g_audio_stream) return 0;
        const size_t cushion_frames = (g_audio_freq * 45) / 1000;
        return (g_ring_count > cushion_frames) ? (g_ring_count - cushion_frames) : 0;
    }
}

namespace v8 {
    void log_audio_stats() {
        std::lock_guard<std::mutex> lock(g_audio_mutex);
        double ms = (g_audio_freq > 0) ? (1000.0 * g_ring_count / g_audio_freq) : 0.0;
        LOGI("[Audio] buf=%zu frames (%.1f ms @ %u Hz), underruns=%llu, overflows=%llu",
             g_ring_count, ms, g_audio_freq,
             (unsigned long long)g_audio_underruns, (unsigned long long)g_audio_overflows);
    }
}

// ---------- Lock-Free Primitive Input (Zero-GC JNI) ----------
namespace {
    std::atomic<uint32_t> g_input_buttons{ 0 };
    std::atomic<uint32_t> g_input_pressed{ 0 }; // Pressed since the game last read them
    std::atomic<float> g_input_x{ 0.0f };
    std::atomic<float> g_input_y{ 0.0f };

    void input_poll() {}

    char test_driver() {
        static const char mode = [] {
            char value[PROP_VALUE_MAX] = {};
            return __system_property_get("debug.v8.autoplay", value) > 0 ? value[0] : '0';
        }();
        return mode;
    }

    // Once debug.v8.autoplay changes to 4, presses right on each controller by turns, with time to see every car land.
    void selector_test(int controller_num, uint16_t& buttons) {
        char value[PROP_VALUE_MAX] = {};
        if ((__system_property_get("debug.v8.autoplay", value) <= 0) || (value[0] != '4')) return;
        constexpr int change_ticks = 180, press_ticks = 6;
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        const int64_t tick = std::chrono::duration_cast<std::chrono::milliseconds>(now).count() * 60 / 1000;
        buttons = ((tick + controller_num * change_ticks / 2) % change_ticks < press_ticks) ? 0x0100 : 0;
    }

    bool input_get(int controller_num, uint16_t* buttons, float* x, float* y) {
        *buttons = 0;
        *x = *y = 0.0f;
        // The buttons of the other players come from the network, but the game has to see their controllers.
        if (controller_num != 0) {
            const bool selector = (test_driver() == '3') && (controller_num == 1);
            if (selector) selector_test(controller_num, *buttons);
            return selector || (controller_num < v8::net::players());
        }
        // A tap shorter than a frame would be over before the game looks at the buttons.
        *buttons = static_cast<uint16_t>(g_input_pressed.exchange(0) | g_input_buttons.load());
        *x = g_input_x.load(std::memory_order_relaxed);
        *y = g_input_y.load(std::memory_order_relaxed);
        // Test driver: adb shell setprop debug.v8.autoplay 1, then reopen the game.
        // 2 only walks through the menus and then leaves the controls to the touch screen.
        // 3 connects a second controller to measure how the cars fall in the driver selection.
        const char autoplay = test_driver();
        if (autoplay == '3') {
            selector_test(0, *buttons);
        }
        else if (autoplay == '1' || autoplay == '2') {
            static const auto start = std::chrono::steady_clock::now();
            const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
            const int tick = static_cast<int>(elapsed.count() * 60.0);
#ifdef V8_SECOND
            // Through the menus with A and START, and in the match, forward from side to side
            if (v8_match_running()) {
                if (autoplay == '1') {
                    *buttons = 0x8000;
                    *x = std::sin(elapsed.count() * 1.3) * 0.6f;
                }
            } else if (tick % 90 < 6) *buttons = tick % 180 < 90 ? 0x8000 : 0x1000;
#else
            if (autoplay == '1' || tick < 950) {
                v8::autopilot(tick, *buttons, *x);
                *y = 0.0f;
            }
#endif
        }
        if (v8::net::active()) v8::net::capture(*buttons, *x, *y);
        return true;
    }

    void input_set_rumble(int /*controller_num*/, bool /*rumble*/) {}

    ultramodern::input::connected_device_info_t input_device_info(int controller_num) {
        if (controller_num == 0) {
            return { ultramodern::input::Device::Controller, ultramodern::input::Pak::RumblePak };
        }
        if ((controller_num < v8::net::players()) || ((controller_num == 1) && (test_driver() == '3'))) return { ultramodern::input::Device::Controller, ultramodern::input::Pak::None };
        return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
    }

    RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
        if (task && task->t.type == M_AUDTASK) {
            return n_aspMain_rsp;
        }
        LOGE("[RSP] Unhandled task type=%u ucode=0x%08X", task ? task->t.type : 0, task ? task->t.ucode : 0);
        return nullptr;
    }

    // ---------- Runtime State ----------
    std::atomic<bool> g_running{ false };
    std::thread g_runtime_thread;
    ANativeWindow* g_native_window = nullptr;

    void* create_gfx() {
        audio_open(22050);
        return nullptr;
    }

    ultramodern::renderer::WindowHandle create_window(void*) {
        return g_native_window;
    }

    void update_gfx(void*) {}
    // The game counts screen refreshes to know how much time has passed, so holding them freezes the match while the
    // application is in the background and it continues from the same instant.
    void on_vi() {
        RT64::androidWindow.waitUntilAvailable();
    }

    void on_gfx_init() {
        LOGI("Graphics initialized (Android Vulkan), starting " V8_GAME_NAME "!");
        recomp::start_game(V8_U8(V8_GAME_ID), "");
    }

    void show_message_box(const char* msg) {
        const std::string text = msg ? msg : "(null)";
        if (text.find("encountered on startup") != std::string::npos) give_up(text);
        LOGE("[ERROR] %s", text.c_str());
        write_problem(text.c_str(), true);
    }

    std::string get_thread_name(const OSThread* t) {
        return "V8Thread_" + std::to_string(t ? t->id : 0);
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

    void start_stdio_logcat_redirect() {
        static std::atomic<bool> started{ false };
        if (started.exchange(true)) return;
        int pipefd[2];
        if (pipe(pipefd) != 0) return;
        setvbuf(stderr, nullptr, _IOLBF, 0);
        setvbuf(stdout, nullptr, _IOLBF, 0);
        dup2(pipefd[1], STDERR_FILENO);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        int read_fd = pipefd[0];
        std::thread([read_fd]() {
            char buf[512];
            std::string line;
            ssize_t n;
            while ((n = read(read_fd, buf, sizeof(buf) - 1)) > 0) {
                buf[n] = '\0';
                for (ssize_t i = 0; i < n; i++) {
                    if (buf[i] == '\n') {
                        if (!line.empty()) {
                            __android_log_print(ANDROID_LOG_INFO, "V8Stdio", "%s", line.c_str());
                            log_line(line.c_str(), line.size());
                            line.clear();
                        }
                    } else if (buf[i] != '\r') {
                        line.push_back(buf[i]);
                    }
                }
            }
            if (!line.empty()) {
                __android_log_print(ANDROID_LOG_INFO, "V8Stdio", "%s", line.c_str());
            }
            close(read_fd);
        }).detach();
    }

    std::string g_cars_folder; // Set before the engine starts
    void read_cars() {
        v8::save::open(std::filesystem::path(g_cars_folder).parent_path());
        v8::mods::offer(std::filesystem::path(g_cars_folder).parent_path());
    }

    void run_v8_engine(std::string rom_str, std::string user_dir_str, int lang_code, bool widescreen, int detail, bool classic) {
        std::error_code ignored;
        std::filesystem::create_directories(user_dir_str, ignored);
        open_log(user_dir_str);
        start_stdio_logcat_redirect();
        LOGI("Built on " __DATE__);
        // To test the report: adb shell setprop debug.v8.fallo 1 is a phone that can't, and 2 a crash some seconds later.
        char failure[PROP_VALUE_MAX] = {};
        if (__system_property_get("debug.v8.fallo", failure) > 0 && failure[0] == '1') show_message_box("An error has been encountered on startup: test");
        if (failure[0] == '2') std::thread([] { std::this_thread::sleep_for(std::chrono::seconds(8)); *reinterpret_cast<volatile int*>(16) = 1; }).detach();
        LOGI("Starting V8 engine: rom=%s dir=%s lang=%d widescreen=%d detail=%d",
             rom_str.c_str(), user_dir_str.c_str(), lang_code, widescreen ? 1 : 0, detail);

        v8::set_language(lang_code == 1 ? v8::Language::Spanish : v8::Language::English);

        std::filesystem::path rom_path(rom_str);
        uint64_t rom_hash = 0;
        if (!compute_file_xxh3(rom_path, rom_hash)) {
            give_up("The ROM can't be read");
        }
        LOGI("ROM XXH3-64: 0x%016llX", (unsigned long long)rom_hash);

        std::filesystem::path cfg_dir(user_dir_str);
        std::filesystem::create_directories(cfg_dir);
        setenv("HOME", user_dir_str.c_str(), 1);
        setenv("XDG_DATA_HOME", user_dir_str.c_str(), 1);
        recomp::register_config_path(cfg_dir);
        if (!v8::net::active()) read_cars(); // The room has already read them

        static bool overlays_registered = false;
        if (!overlays_registered) {
            v8::register_overlays();
            overlays_registered = true;
        }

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

        if (!recomp::is_rom_valid(V8_U8(V8_GAME_ID))) {
            auto res = recomp::select_rom(rom_path, V8_U8(V8_GAME_ID));
            if (res != recomp::RomValidationError::Good) {
                give_up("The ROM isn't accepted: " + std::to_string(static_cast<int>(res)));
            }
        }

        // Detail levels of the launcher: the game's own modes of 320 and 640 wide, and the latter at twice the size.
        // The mode of 480 isn't offered because its picture doesn't fill a wide screen.
        detail = std::clamp(detail, 0, 2);
        char net_text[PROP_VALUE_MAX] = {};
        v8::net::Config net_cfg;
        // The launcher may have joined a room already.
        if (!v8::net::active() && __system_property_get("debug.v8.net", net_text) > 0 && v8::net::parse(net_text, net_cfg)
            && !(v8::net::start(net_cfg) && v8::net::wait_ready(120))) {
            LOGE("Could not open the network match");
            v8::net::stop();
        }
        if (v8::net::ready()) v8::mods::use(v8::net::items());
        // The mode is part of the game's state, so it has to be the same for everybody in a network match.
        v8_set_initial_resolution(detail == 0 && !v8::net::active() ? 0 : 2);

        ultramodern::renderer::GraphicsConfig gfx_cfg{};
        gfx_cfg.res_option = (detail == 2) ? ultramodern::renderer::Resolution::Original2x
                                  : ultramodern::renderer::Resolution::Original;
        gfx_cfg.wm_option = ultramodern::renderer::WindowMode::Fullscreen;
        gfx_cfg.ar_option = widescreen ? ultramodern::renderer::AspectRatio::Expand
                                       : ultramodern::renderer::AspectRatio::Original;
        gfx_cfg.hr_option = ultramodern::renderer::HUDRatioMode::Original;
        gfx_cfg.api_option = ultramodern::renderer::GraphicsApi::Vulkan;
        gfx_cfg.msaa_option = ultramodern::renderer::Antialiasing::None;
        gfx_cfg.rr_option = classic ? ultramodern::renderer::RefreshRate::Original
                                    : ultramodern::renderer::RefreshRate::Manual;
        gfx_cfg.rr_manual_value = 60;
        gfx_cfg.hpfb_option = ultramodern::renderer::HighPrecisionFramebuffer::Off;
        gfx_cfg.ds_option = 1;
        ultramodern::renderer::set_graphics_config(gfx_cfg);

        static char arg0[] = "Vigilante8Recomp";
        static char* argv_dummy[] = { arg0, nullptr };

        recomp::Configuration cfg{};
        cfg.argc = 1;
        cfg.argv = argv_dummy;
        cfg.project_version = recomp::Version(1, 0, 0);
        cfg.rsp_callbacks = { .get_rsp_microcode = get_rsp_microcode };
        cfg.renderer_callbacks = { .create_render_context = v8::create_render_context };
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
        cfg.error_handling_callbacks = { .message_box = show_message_box };
        cfg.threads_callbacks = { .get_game_thread_name = get_thread_name };

        recomp::start(cfg);
        v8::net::stop();
        audio_close();
        // The renderer keeps the only reference to the window, as it can replace it. It's not needed anymore, but the process
        // ends right after this.
        g_native_window = nullptr;
        g_running.store(false);
        LOGI("V8 engine exited cleanly.");
    }
}

namespace {
std::string text_of(JNIEnv* env, jstring value) {
    // UTF-16 to UTF-8. The version of JNI for this writes the emojis in its own way.
    std::string text;
    const jsize length = value ? env->GetStringLength(value) : 0;
    const jchar* chars = length > 0 ? env->GetStringChars(value, nullptr) : nullptr;
    for (jsize i = 0; chars != nullptr && i < length; i++) {
        uint32_t code = chars[i];
        if (code >= 0xD800 && code < 0xDC00 && i + 1 < length && chars[i + 1] >= 0xDC00 && chars[i + 1] < 0xE000) {
            code = 0x10000 + ((code - 0xD800) << 10) + (chars[++i] - 0xDC00);
        }
        if (code < 0x80) {
            text += char(code);
        } else {
            const int extra = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
            text += char((0xFF00 >> (extra + 1) & 0xFF) | (code >> (6 * extra)));
            for (int k = extra - 1; k >= 0; k--) text += char(0x80 | (code >> (6 * k) & 0x3F));
        }
    }
    if (chars) env->ReleaseStringChars(value, chars);
    return text;
}

// The names and messages come from other devices and may have broken characters, which would close the application.
jstring java_text(JNIEnv* env, const std::string& text) {
    std::u16string wide;
    for (size_t i = 0; i < text.size();) {
        const uint8_t c = uint8_t(text[i]);
        const int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        uint32_t code = extra <= 0 ? c : c & (0x3F >> extra);
        bool good = extra >= 0 && i + size_t(extra) < text.size();
        for (int k = 1; good && k <= extra; k++) {
            good = (uint8_t(text[i + k]) & 0xC0) == 0x80;
            code = code << 6 | (uint8_t(text[i + k]) & 0x3F);
        }
        i += good ? size_t(extra) + 1 : 1;
        if (!good || (code >= 0xD800 && code < 0xE000) || code > 0x10FFFF) code = '?';
        if (code >= 0x10000) {
            wide += char16_t(0xD800 + ((code - 0x10000) >> 10));
            wide += char16_t(0xDC00 + ((code - 0x10000) & 0x3FF));
        } else {
            wide += char16_t(code);
        }
    }
    return env->NewString(reinterpret_cast<const jchar*>(wide.data()), jsize(wide.size()));
}
}

extern "C" {

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeSetInput(
    JNIEnv*, jclass, jint buttons, jfloat stickX, jfloat stickY) {
    g_input_buttons.store(static_cast<uint32_t>(buttons));
    g_input_pressed.fetch_or(static_cast<uint32_t>(buttons));
    g_input_x.store(stickX, std::memory_order_relaxed);
    g_input_y.store(stickY, std::memory_order_relaxed);
}

JNIEXPORT jboolean JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRoomSearch(JNIEnv* env, jclass, jstring jName) {
    v8::net::stop();
    return v8::net::search(text_of(env, jName)) ? JNI_TRUE : JNI_FALSE;
}

// Without an address, this device is the host.
JNIEXPORT jboolean JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRoomOpen(JNIEnv* env, jclass, jstring jAddress, jstring jName) {
    v8::net::stop();
    v8::net::Config config;
    config.room = true;
    config.address = text_of(env, jAddress);
    config.host = config.address.empty();
    config.name = text_of(env, jName);
    config.players = v8::net::kMaxPlayers;
    read_cars();
    return v8::net::start(config) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRoomState(JNIEnv* env, jclass) {
    return java_text(env, v8::net::describe());
}

// Trouble of the connection, and then the messages from that one on.
JNIEXPORT jstring JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeMatchState(JNIEnv* env, jclass, jint from) {
    return java_text(env, v8::net::describe_match(size_t(std::max(from, 0))));
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeMatchSay(JNIEnv* env, jclass, jstring jText) {
    v8::net::say(text_of(env, jText));
}

JNIEXPORT jstring JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRoomAddresses(JNIEnv* env, jclass) {
    std::string text;
    for (const std::string& address : v8::net::local_addresses()) text += (text.empty() ? "" : "  ·  ") + address;
    return env->NewStringUTF(text.c_str());
}

JNIEXPORT jboolean JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRoomBegin(JNIEnv*, jclass) {
    return v8::net::begin_match() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRoomLeave(JNIEnv*, jclass) {
    v8::net::stop();
}

JNIEXPORT jint JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeGetComboState(JNIEnv*, jclass) {
    return v8_combo_state();
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeRequestCombo(JNIEnv*, jclass, jint combo) {
    v8_request_combo(combo);
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeSetHudPosition(JNIEnv*, jclass, jint piece, jfloat x, jfloat y) {
    v8::set_hud_position(piece, x, y);
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeSetLanguage(
    JNIEnv*, jclass, jint langCode) {
    v8::set_language(langCode == 1 ? v8::Language::Spanish : v8::Language::English);
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeSetCars(
    JNIEnv* env, jclass, jstring folder) {
    const char* text = env->GetStringUTFChars(folder, nullptr);
    if (text == nullptr) return;
    g_cars_folder = text;
    env->ReleaseStringUTFChars(folder, text);
}

JNIEXPORT jboolean JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeStartGame(
    JNIEnv* env, jclass, jobject surface, jstring jRomPath, jstring jUserDir,
    jint langCode, jboolean widescreen, jint detail, jboolean classic) {
    if (g_running.exchange(true)) {
        LOGI("V8 engine already running");
        return JNI_FALSE;
    }
    ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
    if (!win) {
        LOGE("ANativeWindow_fromSurface returned null");
        g_running.store(false);
        return JNI_FALSE;
    }
    g_native_window = win;
    RT64::androidWindow.reset();

    const char* rom_c = env->GetStringUTFChars(jRomPath, nullptr);
    const char* dir_c = env->GetStringUTFChars(jUserDir, nullptr);
    std::string rom_str(rom_c ? rom_c : "");
    std::string dir_str(dir_c ? dir_c : "");
    if (rom_c) env->ReleaseStringUTFChars(jRomPath, rom_c);
    if (dir_c) env->ReleaseStringUTFChars(jUserDir, dir_c);

    if (g_runtime_thread.joinable()) {
        g_runtime_thread.join();
    }
    g_runtime_thread = std::thread(run_v8_engine, rom_str, dir_str,
                                   static_cast<int>(langCode),
                                   widescreen == JNI_TRUE,
                                   static_cast<int>(detail),
                                   classic == JNI_TRUE);
    return JNI_TRUE;
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeSurfaceDestroyed(JNIEnv*, jclass) {
    if (!g_running.load()) return;
    LOGI("Surface destroyed, pausing the game");
    v8::net::set_suspended(true);
    audio_set_paused(true);
    RT64::androidWindow.surfaceDestroyed();
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeSurfaceCreated(JNIEnv* env, jclass, jobject surface) {
    if (!g_running.load()) return;
    ANativeWindow* win = ANativeWindow_fromSurface(env, surface);
    if (!win) {
        LOGE("ANativeWindow_fromSurface returned null");
        return;
    }
    LOGI("Surface created, resuming the game");
    v8::net::set_suspended(false);
    RT64::androidWindow.surfaceCreated(win);
    audio_set_paused(false);
}

JNIEXPORT void JNICALL
Java_com_v8recomp_launcher_NativeBridge_nativeStopGame(JNIEnv*, jclass) {
    RT64::androidWindow.stop();
    if (g_running.load()) {
        LOGI("Stopping V8 engine...");
        ultramodern::quit();
    }
    if (g_runtime_thread.joinable()) {
        g_runtime_thread.join();
    }
}

} // extern "C"

#endif // __ANDROID__

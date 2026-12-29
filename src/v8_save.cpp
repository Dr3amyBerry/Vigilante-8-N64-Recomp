#include "v8_save.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

#include "recomp.h"
#include "v8_game.h"
#include "v8_hooks.h"

namespace {
    struct Region { uint32_t address, size; };
    constexpr gpr at(uint32_t address) { return (gpr)(int32_t)address; }

    // The same that each game writes in the Controller Pak.
#ifdef V8_SECOND
    constexpr Region kRegions[] = {
        { 0x80197FF0, 4 * 18 * 10 }, // Quests and upgrades of the 18 drivers, for each of the 4 players
        { 0x801982EC, 4 },           // Difficulty of each player
        { 0x80198304, 4 },
        { 0x801982C0, 4 * 9 },       // Names of the players
        { 0x8018F0A8, 32 },          // Buttons of each player
        { 0x801EFF6A, 2 }, { 0x801EFF68, 2 }, { 0x8018F558, 1 }, // Volume of the music and the effects, and stereo
        { 0x8018F0E3, 1 }, { 0x8018F0E4, 1 }, { 0x8018F0E6, 2 }, { 0x8018F0E8, 2 }, // Place and size of the picture
        { 0x8018F0F0, 4 },
    };
    constexpr gpr kInMenus = at(0x8018F0DC), kDemo = at(0x8019FF98), kMode = at(0x8018F0D9), kWon = at(0x8018F0DB), kAllObjectives = at(0x801982F0);
    constexpr gpr kDriver = at(0x801FEDE0), kLevel = at(0x80197FEC);
    constexpr int kQuestForTwo = 7;
    constexpr gpr kMusic = at(0x801EFF6A), kEffects = at(0x801EFF68), kStereo = at(0x8018F558);
#else
    constexpr Region kRegions[] = {
        { 0x80191298, 13 },          // Quests of each driver
        { 0x80181540, 32 },          // Buttons of each player
        { 0x801D3BCA, 2 }, { 0x801D3BC8, 2 }, { 0x80186FD0, 1 }, // Volume of the music and the effects, and stereo
        { 0x80181562, 1 },           // Difficulty
        { 0x80181567, 1 }, { 0x80181568, 1 }, { 0x8018156A, 2 }, { 0x8018156C, 2 }, // Place and size of the picture
    };
    constexpr gpr kInMenus = at(0x80181565), kDemo = at(0x80191178), kMode = at(0x80181561), kWon = at(0x80181564), kAllObjectives = at(0x80191180);
    constexpr gpr kDriver = at(0x80186AE0), kLevel = at(0x80190248);
    constexpr int kQuestForTwo = 6;
    constexpr gpr kMusic = at(0x801D3BCA), kEffects = at(0x801D3BC8), kStereo = at(0x80186FD0);
#endif

    constexpr size_t total() {
        size_t size = 0;
        for (const Region& region : kRegions) size += region.size;
        return size;
    }
    constexpr size_t kSize = total(), kHeader = 12;
    constexpr char kMagic[] = "V8S1";

    std::filesystem::path g_file;  // Empty: nothing is written
    std::string g_saved;           // The last thing that was saved
    std::string g_changed;         // What is about to be saved, once it stays the same for a moment
    int64_t g_changed_time = 0;
    bool g_loaded = false, g_in_menus = false, g_results = false;

    int64_t now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    uint32_t checksum(const std::string& data) {
        uint32_t sum = 0x811C9DC5;
        for (const char c : data) sum = (sum ^ uint8_t(c)) * 0x01000193;
        return sum;
    }
    void put(std::string& text, uint32_t value) { for (int shift = 24; shift >= 0; shift -= 8) text += char(value >> shift); }
    uint32_t get(const std::string& text, size_t from) {
        uint32_t value = 0;
        for (size_t i = 0; i < 4; i++) value = value << 8 | uint8_t(text[from + i]);
        return value;
    }

    bool read(const std::filesystem::path& path, std::string& data) {
        std::ifstream file(path, std::ios::binary);
        if (!file) return false;
        const std::string all{ std::istreambuf_iterator<char>(file), {} };
        if (all.size() != kHeader + kSize || all.compare(0, 4, kMagic) != 0 || get(all, 4) != kSize) return false;
        data = all.substr(kHeader);
        return get(all, 8) == checksum(data);
    }

    std::filesystem::path beside(const char* ending) {
        std::filesystem::path path = g_file;
        path += ending;
        return path;
    }

    // It only takes the place of the last one when it's complete, and that one is kept as well.
    void save(const std::string& data) {
        g_saved = g_changed = data;
        if (g_file.empty()) return;
        std::string all(kMagic, 4);
        put(all, uint32_t(kSize));
        put(all, checksum(data));
        all += data;
        const std::filesystem::path part = beside(".part");
        std::ofstream file(part, std::ios::binary | std::ios::trunc);
        file.write(all.data(), std::streamsize(all.size()));
        file.close();
        std::error_code error;
        if (file) {
            std::filesystem::rename(g_file, beside(".old"), error);
            std::filesystem::rename(part, g_file, error);
        }
        fprintf(stderr, !file || error ? "[Save] it can't be written\n" : "[Save] saved\n");
        fflush(stderr);
    }

    std::string collect(uint8_t* rdram) {
        std::string data;
        data.reserve(kSize);
        for (const Region& region : kRegions) for (uint32_t i = 0; i < region.size; i++) data += char(MEM_BU(i, at(region.address)));
#ifdef V8_SECOND
        data[kSize - 3] = char(uint8_t(data[kSize - 3]) & 0xEF); // The game doesn't keep this one either
#endif
        return data;
    }

    // The game only writes down a quest that has been won when it's back in the menus. This does the same as soon as it's won, only
    // in what is saved, in case the player closes the game while the results are shown.
    void add_quest(uint8_t* rdram, std::string& data) {
        const int mode = MEM_B(0, kMode), driver = MEM_B(0, kDriver), level = MEM_B(0, kLevel);
        if ((mode != 0 && mode != kQuestForTwo) || driver < 0 || level < 0) return;
#ifdef V8_SECOND
        const size_t place = size_t(driver) * 10;
        if (driver >= 18 || level > 13) return;
        uint32_t quests = uint32_t(uint8_t(data[place])) << 8 | uint8_t(data[place + 1]);
#else
        const size_t place = size_t(driver);
        if (driver >= 13 || level > 6) return;
        uint32_t quests = uint8_t(data[place]);
#endif
        if (quests >> level == 1) quests = (quests & ~(1u << level)) | 2u << level; // It was the last one: open the next
        if (MEM_B(0, kAllObjectives) != 0) quests |= 1u << level;
#ifdef V8_SECOND
        data[place] = char(quests >> 8);
        data[place + 1] = char(quests);
#else
        data[place] = char(quests);
#endif
    }
}

namespace v8::save {
    void open(const std::filesystem::path& folder) {
        g_saved.clear();
        g_loaded = false;
        const char* test = std::getenv("V8_SAVE"); // For tests: V8_SAVE=0 neither reads nor writes
        g_file = test != nullptr && test[0] == '0' ? std::filesystem::path() : folder / V8_GAME_ID ".sav";
        if (g_file.empty()) return;
        if (!read(g_file, g_saved) && !read(beside(".old"), g_saved)) g_saved.clear();
        fprintf(stderr, g_saved.empty() ? "[Save] nothing saved yet\n" : "[Save] found\n");
    }

    const std::string& data() { return g_saved; }

    void borrow(const std::string& data) {
        g_file.clear();
        g_saved = data.size() == kSize ? data : std::string();
    }
}

#ifdef V8_SECOND
extern "C" void func_801374B4(uint8_t* rdram, recomp_context* ctx); // Applies the volume
extern "C" void func_8012B944(uint8_t* rdram, recomp_context* ctx); // Applies the place of the picture
#else
extern "C" void func_8015BCF4(uint8_t* rdram, recomp_context* ctx);
extern "C" void func_80127EB8(uint8_t* rdram, recomp_context* ctx);
#endif

// The menus have just set everything as if it were the first time.
extern "C" void v8_hook_save_load(uint8_t* rdram, recomp_context* ctx) {
    g_loaded = true;
    if (g_saved.size() != kSize) {
        g_saved = g_changed = collect(rdram);
        return;
    }
    size_t from = 0;
    for (const Region& region : kRegions) for (uint32_t i = 0; i < region.size; i++) MEM_B(i, at(region.address)) = g_saved[from++];
    g_changed = g_saved;
    recomp_context call = *ctx;
    call.r4 = MEM_BU(0, kStereo) == 0;
    call.r5 = MEM_HU(0, kMusic);
    call.r6 = MEM_HU(0, kEffects);
#ifdef V8_SECOND
    func_801374B4(rdram, &call);
    call = *ctx;
    func_8012B944(rdram, &call);
#else
    func_8015BCF4(rdram, &call);
    call = *ctx;
    func_80127EB8(rdram, &call);
#endif
    fprintf(stderr, "[Save] loaded\n");
}

// The results of a match, which also decide the objectives and add the upgrades
extern "C" void v8_hook_save_results(void) { g_results = true; }

// Called each time the game reads the controllers
void v8_save_step(uint8_t* rdram) {
    if (!g_loaded || MEM_W(0, kDemo) != 0) return; // A demo changes the difficulty for a while
    const bool in_menus = MEM_B(0, kInMenus) != 0;
    if (in_menus) {
        g_in_menus = true;
        g_results = false;
        std::string data = collect(rdram);
        if (data == g_saved) {
            g_changed = std::move(data);
        } else if (data != g_changed) {
            g_changed = std::move(data);
            g_changed_time = now_ms();
        } else if (now_ms() - g_changed_time >= 300) {
            save(data);
        }
        return;
    }
    if (g_in_menus) {
        g_in_menus = false;
        if (g_changed != g_saved) save(std::string(g_changed));
    }
    if (MEM_B(0, kWon) == 0) g_results = false;
    if (g_results) {
        std::string data = collect(rdram);
        add_quest(rdram, data);
        if (data != g_saved) save(data);
    }
}

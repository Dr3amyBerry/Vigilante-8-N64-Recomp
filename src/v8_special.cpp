// The special weapons made by the users, inside the game. Each script (v8_script.cpp) is a weapon of its car, and its shots are
// objects of the game as the ones of the original weapons: they are drawn, they hit and they are removed in the same way.
// The script never touches the memory of the game. Its axes are in metres with y up, and the ones of the game have y down.

#include "v8_hooks.h"
#include "v8_mods.h"
#include "v8_net.h"
#include "v8_script.h"

#include "librecomp/overlays.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace {
    using namespace v8::script;

    // Where everything is. The two games have the same kind of objects with the fields in other places, and the same functions.
#ifdef V8_SECOND
    enum : uint32_t { SUPPORT = 0x80133204, PLACE = 0x801429AC, MAKE = 0x80141E44, INSERT = 0x80146B88, REMOVE = 0x80146F00, REPAIR = 0x80151344, DAMAGE = 0x801512AC, PUSH = 0x80141070,
        BURST = 0x80163480, CHANNEL = 0x801377F4, PLAY = 0x801381BC, RANDOM = 0x80140964, MESSAGE = 0x80127AD0, WEAPON_TICK = 0x8015820C, WEAPON_GONE = 0x801515A4, VIBRATE = 0x8012D088 };
    constexpr uint32_t kGround = 0x801C2838, kPlayers = 0x801F6B70, kObjects = 0x801FEBC8, kTeams = 0x801FEF0C, kViews = 0x8018F0D4, kMessages = 0x80198318, kSounds = 0x80197FDC;
    constexpr uint32_t kWeapons = 0x801FEE4C; // The models of the weapons
    enum { FUNCTION = 0, FLAGS = 4, KIND = 8, ID = 0xA, UP = 0x14, LIFE = 0x1C, WHOLE = 0x1E, AXES = 0x20, POSITION = 0x34, START = 0x4C, RADIUS = 0x58, MODEL = 0x5C, SHAPE = 0x60, MAKER = 0x80, SPEED = 0x88,
        CAR_SPEED = 0x80, CAR_MASS = 0xA6, CAR_TARGET = 0xF0, CAR_PARTS = 0xF8, PARTS = 2, CAR_WEAPONS = 0x120 };
    enum { TICK, CREATE, HIT = 3, FIRE = 0xC, AIM = 0xD, MOUNT = 0x100 }; // What the game tells to the function of an object
    enum { CAR = 2, PICKUP = 3, SHOT = 8 };                               // Kinds of objects
    constexpr uint32_t kShotFlags = 0x84, kGone = 0x20;                   // It moves
    constexpr uint32_t kStrikes = 0x60000000;                             // It counts for the points, and it can finish a car
#else
    enum : uint32_t { SUPPORT = 0x8013F698, PLACE = 0x80137E50, MAKE = 0x80137028, INSERT = 0x8013A918, REMOVE = 0x8013ABDC, REPAIR = 0x80146710, DAMAGE = 0x801466D4, PUSH = 0x801337EC,
        BURST = 0x80158884, CHANNEL = 0x8015BFD4, PLAY = 0x8015C898, RANDOM = 0x80133254, MESSAGE = 0x80129494, WEAPON_TICK = 0x80155340, WEAPON_GONE = 0x80146974, VIBRATE = 0x80128EA8 };
    constexpr uint32_t kGround = 0x801A9000, kPlayers = 0x80198370, kObjects = 0x801A03B0, kTeams = 0x801A0570, kViews = 0x80181530, kMessages = 0x801912A8, kSounds = 0x8019015C;
    constexpr uint32_t kWeapons = 0x801A049C; // The models of the weapons
    enum { FUNCTION = 0x64, FLAGS = 0, KIND = 4, ID = 6, UP = 0x3C, LIFE = 0xC, WHOLE = 0xE, AXES = 0x10, POSITION = 0x24, START = 0x48, RADIUS = 0x54, MODEL = 0x58, SHAPE = 0x5C, MAKER = 0x80, SPEED = 0x88,
        CAR_SPEED = 0x80, CAR_MASS = 0xA2, CAR_TARGET = 0xE4, CAR_PARTS = 0xEC, PARTS = 3, CAR_WEAPONS = 0x110 };
    enum { TICK, CREATE, HIT = 3, AIM = 0xA, FIRE = 0xB, MOUNT = 0xE };   // What the game tells to the function of an object
    enum { CAR = 2, PICKUP = 3, SHOT = 7 };                               // Kinds of objects
    constexpr uint32_t kShotFlags = 0x80 | 0x200, kGone = 0x20;           // It moves, and the shots don't hit each other
    constexpr uint32_t kStrikes = 0x01800000;                             // It counts for the combos, and it can finish a car
#endif

    // Addresses where the game finds our functions. They are over its own memory, and nothing is written there.
    constexpr uint32_t kWeapon = 0x80FD0000, kShot = 0x80FD0010;
    constexpr double kMetre = 16384.0;

    // What a shot has after the fields of the game
    enum { NUMBER = 0xA0, OWNER = 0xA4, ENDED = 0xA8, BOX = 0xB0, SHOT_SIZE = 0xD0 };

    gpr at(uint32_t address) { return static_cast<gpr>(static_cast<int32_t>(address)); }
    bool valid(gpr address) { return static_cast<uint32_t>(address) - 0x80000000u < 0x7FFE00u && (address & 3) == 0; }

    uint8_t* g_rdram = nullptr;
    recomp_context* g_ctx = nullptr;

    // To call functions of the game from the middle of another one: everything is left as it was. It gives some memory too.
    class Call {
    public:
        Call() : saved(*g_ctx) { g_ctx->r29 = at(uint32_t(saved.r29) - 0x80); memory = at(uint32_t(saved.r29) - 0x40); }
        ~Call() { *g_ctx = saved; }
        Call(const Call&) = delete;
        gpr operator()(uint32_t function, gpr a0 = 0, gpr a1 = 0, gpr a2 = 0, gpr a3 = 0) {
            const gpr stack = g_ctx->r29;
            g_ctx->r4 = a0; g_ctx->r5 = a1; g_ctx->r6 = a2; g_ctx->r7 = a3;
            get_function(static_cast<int32_t>(function))(g_rdram, g_ctx);
            g_ctx->r29 = stack;
            return g_ctx->r2;
        }
        gpr memory; // 64 bytes
    private:
        recomp_context saved;
    };

    // Where kShapes and kLooks are in the models of the game
#ifdef V8_SECOND
    constexpr int kPieces[] = { 0xAD, 0xD7, 0xAE, 0xB5, 0xAD }, kBursts[] = { 0x22, 0x23, 0x25, 0xB, 0xC, 0x1F };
#else
    constexpr int kPieces[] = { 4, 0xF, 5, 0xE, 4 }, kBursts[] = { 0xC, 0x10, 0, 0x11, 0x12, 0x16 };
#endif
    static_assert(std::size(kPieces) == std::size(kShapes) && std::size(kBursts) == std::size(kLooks));

    int32_t units(double metres) { return static_cast<int32_t>(std::floor(std::clamp(metres, -100000.0, 100000.0) * kMetre + 0.5)); }

    // Height of the ground, in units of the game. False: there is no map there, and the game would read any memory.
    bool ground_at(int32_t x, int32_t z, int32_t& height) {
        uint8_t* rdram = g_rdram;
        const uint32_t cx = static_cast<uint32_t>(x) >> 16, cz = static_cast<uint32_t>(z) >> 16;
        for (int i = 0; i < 4; i++) {
            const uint32_t bx = (cx + (i & 1)) >> 6, bz = (cz + (i >> 1)) >> 6;
            if (bx >= 32 || bz >= 32 || !valid(MEM_W(0, at(kGround + bx * 128 + bz * 4)))) return false;
        }
        Call call;
        height = static_cast<int32_t>(call(SUPPORT, at(static_cast<uint32_t>(x)), at(static_cast<uint32_t>(z))));
        return true;
    }

    // One for each player with a car that brings its own script
    class Weapon final : public Host {
    public:
        const int player;
        const uint32_t number;            // The shots know the weapon that made them
        std::unique_ptr<Script> script;

        Weapon(int player, uint32_t number, const std::string& text) : player(player), number(number) {
            script = std::make_unique<Script>(*this, text);
        }

        gpr own_car() const {
            uint8_t* rdram = g_rdram;
            const gpr car = MEM_W(player * 4, at(kPlayers));
            return valid(car) && MEM_BU(KIND, car) == CAR ? car : 0;
        }

        static bool running(gpr car) {
            uint8_t* rdram = g_rdram;
#ifndef V8_SECOND
            if ((MEM_W(FLAGS, car) & 0x4000) == 0) return false;
#endif
            return MEM_HU(LIFE, car) != 0;
        }

        template <typename F> void each_car(const F& what) const {
            uint8_t* rdram = g_rdram;
            gpr node = MEM_W(0, at(kObjects));
            for (int i = 0; i < 2048 && valid(node) && MEM_W(0, node) != 0; i++, node = MEM_W(0, node)) {
                const gpr car = MEM_W(8, node);
                if (valid(car) && MEM_BU(KIND, car) == CAR && running(car)) what(car);
            }
        }

        gpr find(int id) const {
            uint8_t* rdram = g_rdram;
            gpr found = 0;
            each_car([&](gpr car) { if (found == 0 && MEM_H(ID, car) == id) found = car; });
            return found;
        }

        void cars(std::vector<CarState>& list) override {
            uint8_t* rdram = g_rdram;
            const gpr teams = at(kTeams);
            list.clear();
            each_car([&](gpr car) {
                CarState state;
                state.id = MEM_H(ID, car);
                state.mine = state.id == -1 - player;
                if (!state.mine && state.id < 0 && state.id >= -4 && MEM_B(-1 - state.id, teams) == MEM_B(player, teams)) return;
                state.at = { MEM_W(POSITION, car) / kMetre, -(MEM_W(POSITION + 4, car) / kMetre), MEM_W(POSITION + 8, car) / kMetre };
                const double speed = kSteps / 128.0 / kMetre;
                state.speed = { MEM_W(CAR_SPEED, car) * speed, -(MEM_W(CAR_SPEED + 4, car) * speed), MEM_W(CAR_SPEED + 8, car) * speed };
                state.front = { MEM_H(AXES + 4, car) / 4096.0, -(MEM_H(AXES + 10, car) / 4096.0), MEM_H(AXES + 16, car) / 4096.0 };
                state.side = { MEM_H(AXES, car) / 4096.0, -(MEM_H(AXES + 6, car) / 4096.0), MEM_H(AXES + 12, car) / 4096.0 };
                double left = 0, full = MEM_HU(LIFE, car);
#ifdef V8_SECOND
                const bool whole = MEM_W(CAR_PARTS, car) == 0;
#else
                const bool whole = MEM_BU(0xD0, car) == 12; // The alien
#endif
                if (whole) { // It isn't made of pieces
                    left = full;
                    full = MEM_HU(WHOLE, car);
                } else {
                    for (int i = 0; i < PARTS; i++) if (const gpr piece = MEM_W(CAR_PARTS + i * 4, car); valid(piece)) left += MEM_HU(LIFE, piece);
                    full *= static_cast<double>(PARTS);
                }
                state.health = left * 100.0 / std::max(full, 1.0);
                list.insert(state.mine ? list.begin() : list.end(), state);
            });
        }

        int target() override {
            uint8_t* rdram = g_rdram;
            const gpr car = own_car(), other = car != 0 ? MEM_W(CAR_TARGET, car) : 0;
            return valid(other) && MEM_BU(KIND, other) == CAR && running(other) ? MEM_H(ID, other) : 0;
        }

        // Where the weapon is. Without it, over the car.
        Vec muzzle() override {
            uint8_t* rdram = g_rdram;
            const gpr car = own_car();
            if (car == 0) return {};
            for (int i = 0; i < 3; i++) {
                const gpr weapon = MEM_W(CAR_WEAPONS + i * 4, car);
                if (!valid(weapon) || static_cast<uint32_t>(MEM_W(FUNCTION, weapon)) != kWeapon) continue;
                Call call;
                const gpr place = call(PLACE, weapon);
                return { MEM_W(0x14, place) / kMetre, -(MEM_W(0x18, place) / kMetre), MEM_W(0x1C, place) / kMetre };
            }
            return { MEM_W(POSITION, car) / kMetre, -(MEM_W(POSITION + 4, car) / kMetre) + 1.0, MEM_W(POSITION + 8, car) / kMetre };
        }

        void shoot(int id, const Shot& shot) override {
            uint8_t* rdram = g_rdram;
            int piece = kPieces[0];
            gpr file = MEM_W(0, at(kWeapons));
            for (size_t i = 0; i < std::size(kShapes); i++) if (shot.model == kShapes[i]) piece = kPieces[i];
            int32_t height = 0;
            const gpr car = own_car();
            if (const int own = v8::mods::shot_piece(player); car != 0 && own >= 0 && (shot.model.empty() || shot.model == "shot")) { piece = own; file = MEM_W(MODEL, car); }
            if (car == 0 || !ground_at(units(shot.at.x), units(shot.at.z), height)) { lost.push_back(id); return; }
            Call call;
            const gpr object = call(MAKE, file, piece, SHOT_SIZE, 8);
            if (!valid(object)) { lost.push_back(id); return; }
            MEM_W(FLAGS, object) = kShotFlags;
            MEM_B(KIND, object) = SHOT;
            MEM_H(ID, object) = MEM_H(ID, car);
#ifndef V8_SECOND
            MEM_B(8, object) = 6;
#endif
            MEM_H(LIFE, object) = 0;
            MEM_W(FUNCTION, object) = static_cast<int32_t>(kShot);
            MEM_W(MAKER, object) = static_cast<int32_t>(car);
            MEM_W(NUMBER, object) = id;
            MEM_W(OWNER, object) = static_cast<int32_t>(number);
            MEM_W(ENDED, object) = 0;
            const int32_t size = units(shot.size);
            MEM_H(BOX, object) = 1;
            MEM_H(BOX + 2, object) = 0;
            for (int i = 0; i < 6; i++) MEM_W(BOX + 4 + i * 4, object) = i < 3 ? -size : size;
            MEM_H(BOX + 28, object) = 0;
            MEM_W(SHAPE, object) = static_cast<int32_t>(static_cast<uint32_t>(object) + BOX);
            put(object, shot);
#ifdef V8_SECOND
            call(INSERT, object); // It finds its radius too
            MEM_W(RADIUS, object) = std::max<int32_t>(MEM_W(RADIUS, object), size * 2);
#else
            call(0x8013843C, object);         // Its radius
            MEM_W(RADIUS, object) = std::max<int32_t>(MEM_W(RADIUS, object), size * 2);
            call(INSERT, object);
#endif
        }

        // The place and the speed of the script, in the object. It looks where it goes.
        static void put(gpr object, const Shot& shot) {
            uint8_t* rdram = g_rdram;
            const int32_t place[3] = { units(shot.at.x), units(-shot.at.y), units(shot.at.z) };
            const int32_t speed[3] = { units(shot.speed.x / kSteps), units(-shot.speed.y / kSteps), units(shot.speed.z / kSteps) };
            for (int i = 0; i < 3; i++) {
                MEM_W(POSITION + i * 4, object) = place[i];
                MEM_W(START + i * 4, object) = place[i];
                MEM_W(SPEED + i * 4, object) = speed[i];
            }
            const double fast = std::sqrt(shot.speed.x * shot.speed.x + shot.speed.y * shot.speed.y + shot.speed.z * shot.speed.z);
            if (fast < 0.01) return;
            const double front[3] = { shot.speed.x / fast, -shot.speed.y / fast, shot.speed.z / fast };
            const double flat = std::sqrt(front[0] * front[0] + front[2] * front[2]);
            const double side[3] = { flat > 0.01 ? front[2] / flat : 1.0, 0.0, flat > 0.01 ? -front[0] / flat : 0.0 };
            const double down[3] = { front[1] * side[2] - front[2] * side[1], front[2] * side[0] - front[0] * side[2], front[0] * side[1] - front[1] * side[0] };
            for (int i = 0; i < 3; i++) {
                const double* const axes[] = { side, down, front };
                for (int k = 0; k < 3; k++) MEM_H(AXES + i * 6 + k * 2, object) = static_cast<int16_t>(std::floor(axes[k][i] * 4096.0 + 0.5));
            }
        }

        // The damage waits for the next step: a script can ask for it in the middle of a list of the game, and a car that is
        // destroyed changes those lists.
        void hurt(int car, int points) override { if (hurts.size() < 256) hurts.push_back({ car, points }); }

        void repair(int id, int points) override {
            if (const gpr car = find(id); car != 0) { Call call; call(REPAIR, car, points); }
        }

        void push(int id, Vec speed) override {
            uint8_t* rdram = g_rdram;
            const gpr car = find(id);
            if (car == 0) return;
            const double scale = kMetre * 128.0 / kSteps;
            Call call;
            const double way[3] = { speed.x, -speed.y, speed.z };
            for (int i = 0; i < 3; i++) MEM_W(i * 4, call.memory) = static_cast<int32_t>(std::floor(way[i] * scale + 0.5));
            call(PUSH, car, call.memory, car + POSITION);
        }

        // False: out of the map
        static bool write_place(gpr memory, Vec place) {
            uint8_t* rdram = g_rdram;
            int32_t height = 0;
            if (!ground_at(units(place.x), units(place.z), height)) return false;
            MEM_W(0, memory) = units(place.x);
            MEM_W(4, memory) = units(-place.y);
            MEM_W(8, memory) = units(place.z);
            return true;
        }

        void burst(Vec place, int look) override {
            { Call call; if (!write_place(call.memory, place)) return; call(BURST, call.memory, kBursts[look]); }
            sound(look == LOOK_BLAST ? 0xA6 : 0xA3, place); // As the first game numbers them
        }

        void sound(int sound, Vec place) override {
            uint8_t* rdram = g_rdram;
            Call call;
            if (!write_place(call.memory, place)) return;
            if (sound < 0) {
                if (const int car = v8::mods::chosen(player); car >= 0 && v8::mods::cars()[car].sounds[v8::mods::SHOT]) v8_own_sound(player, v8::mods::SHOT);
                sound = 0x98;
            }
#ifdef V8_SECOND
            // The ones with a name in the scripts have other numbers there
            static constexpr int kSame[][2] = { { 0x9B, 0x34 }, { 0x98, 0x33 }, { 0x8D, 0x35 }, { 0xA6, 0x42 }, { 0xA5, 0x41 }, { 0x9F, 0x40 }, { 0xA3, 0x3F }, { 0x9D, 0x32 }, { 0x8E, 0x2B }, { 0x8F, 0x2B }, { 0x90, 0x2A } };
            for (const auto& same : kSame) if (same[0] == sound) { sound = same[1]; break; }
#endif
            const gpr channel = call(CHANNEL);
            call(PLAY, channel, MEM_W(0, at(kSounds)), sound, call.memory);
            v8_hook_sound_end();
        }

        double ground(double x, double z) override {
            int32_t height = 0;
            return ground_at(units(x), units(z), height) ? -(height / kMetre) : 0.0;
        }

        uint32_t random() override { Call call; return static_cast<uint32_t>(call(RANDOM)) & 0x7FFF; }

        void say(const std::string& text) override {
            uint8_t* rdram = g_rdram;
            if (v8::net::active() ? v8::net::local_player() != player : player > MEM_W(0, at(kViews))) return;
            Call call;
            int length = 0;
            for (char c : text) if (c >= ' ' && c <= '~' && length < 40) MEM_B(length++, call.memory) = c;
            MEM_B(length, call.memory) = 0;
            if (length == 0) return;
            const int view = MEM_W(0, at(kViews)) == 0 || v8::net::active() ? 0 : player + 1;
            call(MESSAGE, view, call.memory);
            MEM_H(view * 264, at(kMessages)) = 200; // The messages of the game stay for 512 steps, too long for a weapon
        }

        void log(const std::string& text) override { fprintf(stderr, "[Lua] player %d: %s\n", player + 1, text.c_str()); fflush(stderr); }

        // Every step, before anything moves
        void step() {
            script->update();
            for (const int id : lost) { script->ended(id); touched.erase(id); }
            lost.clear();
            const auto list = std::move(hurts);
            hurts.clear();
            uint8_t* rdram = g_rdram;
            for (const auto& [id, points] : list) {
                const gpr car = find(id);
                if (car == 0) continue;
                Call call;
                for (int i = 0; i < 3; i++) MEM_W(i * 4, call.memory) = 0; // In the middle of the car
                call(DAMAGE, car, -points, call.memory, 1);
            }
        }

        // True: it goes on
        bool touch(gpr object, int id, int car) {
            if (script->hit(id, car)) return true;
            const Shot* shot = script->shot(id);
            if (shot != nullptr && shot->burst) burst(shot->at, LOOK_HIT);
            uint8_t* rdram = g_rdram;
            MEM_W(ENDED, object) = 1; // It's removed in its turn
            MEM_W(FLAGS, object) = MEM_W(FLAGS, object) | kGone;
            return false;
        }

        std::map<int, std::vector<int>> touched; // Cars that each shot has already hit
        std::vector<int> lost;
    private:
        std::vector<std::pair<int, int>> hurts;
    };

    std::unique_ptr<Weapon> g_weapons[4];
    uint32_t g_number = 0;
    int g_creating = -1;

    Weapon* weapon_of(int player) { return player >= 0 && player < 4 ? g_weapons[player].get() : nullptr; }

    gpr car_of(uint8_t* rdram, gpr object) {
        for (int i = 0; i < 16 && valid(MEM_W(UP, object)); i++) object = MEM_W(UP, object);
        return object;
    }

    // The function of the weapon: object, message and data
    void weapon_function(uint8_t* rdram, recomp_context* ctx) {
        g_rdram = rdram;
        g_ctx = ctx;
        const gpr object = ctx->r4, data = ctx->r6;
        const int message = static_cast<int32_t>(ctx->r5);
        gpr answer = 0;
        if (message == TICK) { Call call; call(WEAPON_TICK, object, data); }
        if (message == MOUNT) answer = 0x801F;
        if (message == CREATE) {
            const Weapon* weapon = weapon_of(g_creating);
            MEM_H(LIFE, object) = static_cast<int16_t>(weapon != nullptr ? weapon->script->ammo() : 1);
#ifndef V8_SECOND
            MEM_B(8, object) = 6;
#endif
        }
        if (message == AIM || message == FIRE) {
            const gpr car = car_of(rdram, object);
            Weapon* weapon = weapon_of(~static_cast<int32_t>(MEM_H(ID, car)));
            if (weapon != nullptr && message == AIM) {
                std::vector<CarState> cars;
                weapon->cars(cars);
                const int wanted = weapon->target();
                for (const CarState& other : cars) {
                    if (other.id != wanted || !cars[0].mine) continue;
                    const double x = other.at.x - cars[0].at.x, y = other.at.y - cars[0].at.y, z = other.at.z - cars[0].at.z, range = weapon->script->range();
                    answer = x * x + y * y + z * z <= range * range ? 1 : 0;
                }
            }
            if (weapon != nullptr && message == FIRE) {
                answer = 15;
                if (weapon->script->fire()) {
                    answer = static_cast<gpr>(std::clamp(weapon->script->reload() * kSteps, 1.0, 3600.0));
                    const int left = std::max(MEM_HU(LIFE, object) - 1, 0);
                    MEM_H(LIFE, object) = static_cast<int16_t>(left);
                    if (left == 0) { Call call; call(WEAPON_GONE, object); }
                }
            }
        }
        ctx->r2 = answer;
    }

    // Tells another object that the shot has hit it, as the game does. hit: from the side of the shot.
    int32_t strike(gpr object, gpr hit, int damage) {
        uint8_t* rdram = g_rdram;
        const gpr other = MEM_W(0, hit), function = MEM_W(FUNCTION, other);
        if (function == 0) return 0;
        Call call;
        for (int i = 0; i < 0x34; i += 4) MEM_W(i, call.memory) = MEM_W(i, hit);
        MEM_W(0, call.memory) = MEM_W(0x10, call.memory) = static_cast<int32_t>(object);
        MEM_W(0xC, call.memory) = static_cast<int32_t>(other);
        MEM_W(4, call.memory) = MEM_W(8, hit);
        MEM_W(8, call.memory) = MEM_W(4, hit);
        MEM_H(LIFE, object) = static_cast<int16_t>(damage);
        MEM_W(FLAGS, object) = static_cast<int32_t>(static_cast<uint32_t>(MEM_W(FLAGS, object)) | kStrikes);
        const int32_t answer = static_cast<int32_t>(call(static_cast<uint32_t>(function), other, HIT, call.memory));
        MEM_H(LIFE, object) = 0;
        MEM_W(FLAGS, object) = static_cast<int32_t>(static_cast<uint32_t>(MEM_W(FLAGS, object)) & ~kStrikes);
        return answer;
    }

    // The same push as the one of a missile
    void push_by_shot(gpr object, gpr car, int damage) {
        uint8_t* rdram = g_rdram;
        const int64_t mass = std::max<int>(MEM_HU(CAR_MASS, car), 1), force = (int64_t(damage) << 11) / mass;
        Call call;
        for (int i = 0; i < 3; i++) MEM_W(i * 4, call.memory) = static_cast<int32_t>(std::clamp<int64_t>(MEM_W(SPEED + i * 4, object) * force, -0x80000, 0x80000));
        call(PUSH, car, call.memory, object + POSITION);
        if (const int id = MEM_H(ID, car); id < 0) call(VIBRATE, ~id, 0xFF, 2, 0x80); // Vibration
    }

    // The function of the shots. In the ones with a hit, the game calls first the function of the oldest object, so the other one
    // may already have seen this shot. Until here it had no damage, so nothing has happened yet.
    void shot_function(uint8_t* rdram, recomp_context* ctx) {
        g_rdram = rdram;
        g_ctx = ctx;
        const gpr object = ctx->r4, hit = ctx->r6;
        const int message = static_cast<int32_t>(ctx->r5), id = MEM_W(NUMBER, object);
        const bool first = static_cast<uint32_t>(ctx->r18) == static_cast<uint32_t>(object); // Register of func_80139488, func_8014555C there
        Weapon* weapon = weapon_of(~static_cast<int32_t>(MEM_H(ID, object)));
        if (weapon != nullptr && weapon->number != static_cast<uint32_t>(MEM_W(OWNER, object))) weapon = nullptr;
        gpr answer = 0;
        if (message == TICK) {
            MEM_H(LIFE, object) = 0;
            bool goes_on = weapon != nullptr && MEM_W(ENDED, object) == 0 && weapon->script->step(id);
            if (goes_on) {
                const Shot* shot = weapon->script->shot(id);
                int32_t height = 0;
                goes_on = std::fabs(shot->at.y) < 1000.0 && ground_at(units(shot->at.x), units(shot->at.z), height);
                if (goes_on && units(-shot->at.y) > height) goes_on = weapon->touch(object, id, 0);
                if (goes_on) weapon->put(object, *weapon->script->shot(id));
            }
            if (!goes_on) {
                if (weapon != nullptr) { weapon->script->ended(id); weapon->touched.erase(id); }
                Call call;
                call(REMOVE, object);
                answer = at(0xFFFFFFFF);
            }
        }
        if (message == HIT) {
            const gpr other = MEM_W(0, hit);
            const int kind = MEM_BU(KIND, other);
            answer = 1; // Nothing else to do between these two
            if (weapon != nullptr && MEM_W(ENDED, object) == 0 && kind != PICKUP && kind != SHOT) {
                const Shot* shot = weapon->script->shot(id);
                const int car = kind == CAR ? MEM_H(ID, other) : 0;
                auto& before = weapon->touched[id];
                if (shot != nullptr && (car == 0 || std::find(before.begin(), before.end(), car) == before.end())) {
                    if (car != 0) before.push_back(car);
                    weapon->touch(object, id, car);
                    shot = weapon->script->shot(id);
                    const int damage = shot != nullptr ? static_cast<int>(shot->damage) : 0;
                    if (car != 0) {
                        if (damage > 0) { push_by_shot(object, other, damage); strike(object, hit, damage); }
                    } else if (damage > 0 && first) {
                        MEM_H(LIFE, object) = static_cast<int16_t>(damage);
                        answer = 0; // Now the other one sees it
                    } else if (damage > 0 && strike(object, hit, damage) < 0) {
                        answer = at(0xFFFFFFFF); // Something has been removed: the game leaves its list
                    }
                }
            }
        }
        ctx->r2 = answer;
    }
}

namespace v8::special {
    uint64_t mark() {
        uint64_t all = 0;
        for (const auto& weapon : g_weapons) if (weapon != nullptr) all = all * 31 + weapon->script->mark();
        return all;
    }
}

extern "C" gpr v8_hook_special_function(uint8_t* rdram, recomp_context* ctx, gpr car, int mount, gpr function, int start) {
    const int player = ~static_cast<int32_t>(MEM_H(ID, car)), own = player >= 0 && player < 4 ? v8::mods::chosen(player) : -1;
    if (mount != 0x801F || own < 0 || v8::mods::script(own).empty()) return function;
    g_rdram = rdram;
    g_ctx = ctx;
    if (start || g_weapons[player] == nullptr) {
        recomp::overlays::add_loaded_function(static_cast<int32_t>(kWeapon), weapon_function);
        recomp::overlays::add_loaded_function(static_cast<int32_t>(kShot), shot_function);
        g_weapons[player] = std::make_unique<Weapon>(player, ++g_number, v8::mods::script(own));
        fprintf(stderr, "[Lua] player %d: %s has its own special weapon%s\n", player + 1, v8::mods::cars()[own].id.c_str(), g_weapons[player]->script->problem().empty() ? "" : ", but it doesn't work");
    }
    g_creating = player;
    return at(kWeapon);
}

extern "C" void v8_hook_special_step(uint8_t* rdram, recomp_context* ctx) {
    g_rdram = rdram;
    g_ctx = ctx;
    for (const auto& weapon : g_weapons) if (weapon != nullptr) weapon->step();
}

// A new world: the objects of the previous one don't exist any more.
extern "C" void v8_hook_special_forget(void) {
    for (auto& weapon : g_weapons) weapon.reset();
    g_number = 0;
}

extern "C" int v8_hook_special_scripted(uint8_t* rdram, gpr weapon) { return static_cast<uint32_t>(MEM_W(FUNCTION, weapon)) == kWeapon; }

// The closed box where the special weapons of the users run. See v8_script.h.
//
// Lua itself is compiled in here, without its libraries and with some of its macros changed: what depends on the device (addresses,
// the time, the mathematics of each system) would make two devices of a match go apart.

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cerrno>
#include <cfloat>
#include <climits>
#include <clocale>
#include <cmath>
#include <csetjmp>
#include <csignal>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <new>
#include <string>
#include <string_view>
#include <vector>

#include "v8_script.h"

namespace {
    // The same in every device. The ones of each system differ in the last digit.
    constexpr double kPi = 3.14159265358979323846;

    double exact_sin(double x) {
        if (!(std::fabs(x) < 1e9)) return 0.0;
        const double turns = std::floor(x / kPi + 0.5);
        const double a = x - turns * kPi, b = a * a; // From -90 to 90 degrees
        const double y = a * (1.0 + b * (-1.0 / 6 + b * (1.0 / 120 + b * (-1.0 / 5040 + b * (1.0 / 362880 + b * (-1.0 / 39916800 + b * (1.0 / 6227020800.0)))))));
        return std::fmod(turns, 2.0) != 0.0 ? -y : y;
    }

    double exact_cos(double x) { return exact_sin(x + kPi / 2); }

    double exact_atan(double x) {
        if (x != x) return 0.0;
        if (x < 0.0) return -exact_atan(-x);
        if (x > 1.0) return kPi / 2 - exact_atan(1.0 / x);
        // Half of the angle, twice, and the rest is small
        for (int i = 0; i < 2; i++) x = x / (1.0 + std::sqrt(1.0 + x * x));
        const double b = x * x;
        double sum = 0.0;
        for (int i = 21; i >= 1; i -= 2) sum = 1.0 / i - b * sum;
        return 4.0 * x * sum;
    }

    double exact_atan2(double y, double x) {
        if (x == 0.0) return y == 0.0 ? 0.0 : y > 0.0 ? kPi / 2 : -kPi / 2;
        const double a = exact_atan(y / x);
        return x > 0.0 ? a : y < 0.0 ? a - kPi : a + kPi;
    }

    double exact_log(double x) {
        if (!(x > 0.0)) return -HUGE_VAL;
        int power = 0;
        x = std::frexp(x, &power); // From 0.5 to 1
        const double a = (x - 0.75) / (x + 0.75), b = a * a;
        double sum = 0.0;
        for (int i = 25; i >= 1; i -= 2) sum = 1.0 / i + b * sum;
        return 2.0 * a * sum + -0.28768207245178092744 + power * 0.69314718055994530942;
    }

    double exact_exp(double x) {
        if (x > 700.0) return HUGE_VAL;
        if (!(x > -700.0)) return 0.0;
        const double power = std::floor(x / 0.69314718055994530942 + 0.5), a = x - power * 0.69314718055994530942;
        double sum = 1.0;
        for (int i = 17; i >= 1; i--) sum = 1.0 + a * sum / i;
        return std::ldexp(sum, int(power));
    }

    double exact_pow(double x, double y) {
        if (y == 0.5) return std::sqrt(x);
        if (y == std::floor(y) && std::fabs(y) <= 1024.0) {
            double result = 1.0, factor = x;
            for (unsigned n = unsigned(std::fabs(y)); n != 0; n >>= 1, factor *= factor) if (n & 1) result *= factor;
            return y < 0.0 ? 1.0 / result : result;
        }
        return x > 0.0 ? exact_exp(y * exact_log(x)) : 0.0;
    }

    int exact_text(char* text, size_t size, double value) {
        if (value != value) return std::snprintf(text, size, "nan"); // Its sign isn't the same in every processor
        if (value == HUGE_VAL || value == -HUGE_VAL) return std::snprintf(text, size, value > 0 ? "inf" : "-inf");
        return std::snprintf(text, size, "%.14g", value);
    }
}

// Lua, for this file only
#if defined(_MSC_VER)
#pragma warning(push, 0)
#pragma warning(disable: 4702 4244 4267 4310 4334)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
namespace v8lua {
#define LUA_CORE
#define LUA_LIB
#define ltable_c
#define lvm_c
#include "luaconf.h"
#undef LUA_API
#undef LUALIB_API
#undef LUAMOD_API
#undef LUAI_FUNC
#undef LUAI_DDEC
#undef LUAI_DDEF
#define LUA_API static
#define LUALIB_API static
#define LUAMOD_API static
#define LUAI_FUNC static
#define LUAI_DDEC(def)
#define LUAI_DDEF static
#undef lua_number2str
#undef lua_pointer2str
#define lua_number2str(text, size, n) exact_text(text, size, n)
#define lua_pointer2str(text, size, p) l_sprintf(text, size, "?%s", "")
#define luai_makeseed(L) ((void)L, 0u)
#define luai_numpow(L, a, b) ((void)L, exact_pow(a, b))
#define strcoll strcmp
#include "lzio.c"
#include "lctype.c"
#include "lopcodes.c"
#include "lmem.c"
#include "lundump.c"
#include "ldump.c"
#include "lstate.c"
#include "lgc.c"
#include "llex.c"
#include "lcode.c"
#include "lparser.c"
#include "ldebug.c"
#include "lfunc.c"
#include "lobject.c"
#include "ltm.c"
#include "lstring.c"
#include "ltable.c"
#include "ldo.c"
#include "lvm.c"
#include "lapi.c"
#undef strcoll
}
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace v8::script {
    using namespace v8lua;

    namespace {
        // The limits are counted, not timed: a slow device has to stop a script in the same place as a fast one.
        constexpr size_t kMemory = 2 * 1024 * 1024, kLongest = 4096;
        constexpr int kWork = 40000, kFirstWork = 200000; // Instructions of Lua in a step, and while it's being loaded
        constexpr int kEach = 100;
        constexpr double kFar = 100000.0, kFast = 120.0;

        struct Stop {};
    }

    struct Script::State {
        Host& host;
        lua_State* L = nullptr;
        size_t memory = 0;
        bool full = false;
        int work = 0;
        std::string problem;
        int ammo = 3;
        double reload = 3.0, range = 50.0;
        int64_t steps = 0;
        int next_shot = 1;
        bool heard = false;             // The script has already made a sound for this shot
        std::map<int, Shot> shots;
        struct Later { int64_t step; int order; int function; };
        std::vector<Later> later;
        int next_order = 0;
        std::vector<CarState> cars;     // Of this step
        explicit State(Host& host) : host(host) {}

        static State& of(lua_State* L) {
            void* data = nullptr;
            lua_getallocf(L, &data);
            return *static_cast<State*>(data);
        }

        static void* allocate(void* data, void* old, size_t old_size, size_t size) {
            State& state = *static_cast<State*>(data);
            const bool text = old == nullptr && (old_size & 15) == LUA_TSTRING;
            if (old == nullptr) old_size = 0;
            if (size == 0) {
                std::free(old);
                state.memory -= old_size;
                return nullptr;
            }
            if (size > old_size) {
                // Once it's full, it's over. Otherwise, it could spend all the time looking for free memory.
                if (state.full || state.memory + size - old_size > kMemory || (text && size > kLongest + 64)) {
                    state.full = true;
                    return nullptr;
                }
            }
            void* made = std::realloc(old, size);
            if (made != nullptr) state.memory += size - old_size;
            return made;
        }

        static void count(lua_State* L, lua_Debug*) { spend(L, kEach); }

        static void spend(lua_State* L, int amount) {
            State& state = of(L);
            state.work -= amount;
            if (state.work < 0) fail(L, "it takes too long. Is there a loop that doesn't end?");
        }

        // Says the line where the script is
        [[noreturn]] static void fail(lua_State* L, const std::string& text) {
            std::string place;
            lua_Debug where;
            for (int level = 0; level < 8 && place.empty() && lua_getstack(L, level, &where); level++) {
                lua_getinfo(L, "Sl", &where);
                if (where.currentline > 0) place = "special.lua:" + std::to_string(where.currentline) + ": ";
            }
            lua_pushstring(L, (place + text).c_str());
            lua_error(L);
            throw Stop{}; // It never gets here
        }

        void stop(const std::string& why) {
            if (!problem.empty()) return;
            problem = full ? "special.lua uses too much memory" : why;
            host.log(problem);
            host.say("SPECIAL.LUA ERROR");
            shots.clear();
            later.clear();
        }

        // Calls the function of the top of the stack, that has its arguments above.
        bool call(int arguments, int results) {
            const int status = lua_pcall(L, arguments, results, 0);
            if (status == LUA_OK) return true;
            const char* text = status == LUA_ERRMEM ? nullptr : lua_tostring(L, -1);
            stop(text != nullptr ? text : "special.lua uses too much memory");
            return false;
        }

        const CarState* car(int id) const {
            for (const CarState& c : cars) if (c.id == id) return &c;
            return nullptr;
        }
    };

    // What a script can call. Arguments are always checked: a wrong one stops the script and says where.
    struct Functions {
        using S = Script::State;

        static double number(lua_State* L, int at, const char* what) {
            int good = 0;
            const double value = lua_tonumberx(L, at, &good);
            if (!good) S::fail(L, std::string(what) + " has to be a number");
            if (!(std::fabs(value) <= kFar)) S::fail(L, std::string(what) + " is too big");
            return value;
        }

        static double field(lua_State* L, int table, const char* key, double other) {
            lua_getfield(L, table, key);
            const double value = lua_isnil(L, -1) ? other : number(L, -1, key);
            lua_pop(L, 1);
            return value;
        }

        static bool flag(lua_State* L, int table, const char* key, bool other) {
            lua_getfield(L, table, key);
            const bool value = lua_isnil(L, -1) ? other : lua_toboolean(L, -1) != 0;
            lua_pop(L, 1);
            return value;
        }

        static void set(lua_State* L, const char* key, double value) {
            lua_pushnumber(L, value);
            lua_setfield(L, -2, key);
        }

        static void push_car(lua_State* L, const CarState* car) {
            if (car == nullptr) { lua_pushnil(L); return; }
            S::spend(L, 40);
            lua_createtable(L, 0, 18);
            lua_pushinteger(L, car->id);
            lua_setfield(L, -2, "id");
            const std::pair<const char*, double> values[] = {
                { "x", car->at.x }, { "y", car->at.y }, { "z", car->at.z }, { "vx", car->speed.x }, { "vy", car->speed.y }, { "vz", car->speed.z },
                { "fx", car->front.x }, { "fy", car->front.y }, { "fz", car->front.z }, { "rx", car->side.x }, { "ry", car->side.y }, { "rz", car->side.z },
                { "speed", std::sqrt(car->speed.x * car->speed.x + car->speed.y * car->speed.y + car->speed.z * car->speed.z) }, { "health", car->health } };
            for (const auto& [key, value] : values) set(L, key, value);
            lua_pushboolean(L, car->mine);
            lua_setfield(L, -2, "mine");
        }

        // A car that the script gives back
        static const CarState* the_car(lua_State* L, int at) {
            if (!lua_istable(L, at)) S::fail(L, "a car was expected. Is it nil?");
            lua_getfield(L, at, "id");
            const int id = int(lua_tointeger(L, -1));
            lua_pop(L, 1);
            return S::of(L).car(id); // Null if it no longer exists
        }

        static Vec place(lua_State* L, int at, const char* what) {
            if (!lua_istable(L, at)) S::fail(L, std::string(what) + " has to have x, y and z");
            return { field(L, at, "x", 0), field(L, at, "y", 0), field(L, at, "z", 0) };
        }

        static double length(Vec v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

        static Vec slower(Vec v) { // Faster, it could go through a car without touching it
            const double fast = length(v);
            return fast > kFast ? Vec{ v.x * kFast / fast, v.y * kFast / fast, v.z * kFast / fast } : v;
        }

        static int me(lua_State* L) {
            for (const CarState& car : S::of(L).cars) if (car.mine) { push_car(L, &car); return 1; }
            lua_pushnil(L);
            return 1;
        }

        static int target(lua_State* L) {
            push_car(L, S::of(L).car(S::of(L).host.target()));
            return 1;
        }

        static int cars(lua_State* L) {
            const auto& list = S::of(L).cars;
            lua_createtable(L, int(list.size()), 0);
            int n = 0;
            for (const CarState& car : list) if (!car.mine) {
                push_car(L, &car);
                lua_rawseti(L, -2, ++n);
            }
            return 1;
        }

        // The table of a shot has its place and its speed, and the script can change them.
        static void show(lua_State* L, const Shot& shot) {
            const std::pair<const char*, double> values[] = { { "x", shot.at.x }, { "y", shot.at.y }, { "z", shot.at.z },
                { "vx", shot.speed.x }, { "vy", shot.speed.y }, { "vz", shot.speed.z }, { "damage", shot.damage }, { "gravity", shot.gravity }, { "life", shot.life } };
            for (const auto& [key, value] : values) set(L, key, value);
        }

        static void take(lua_State* L, int table, Shot& shot) {
            table = lua_absindex(L, table);
            shot.at = place(L, table, "a shot");
            shot.speed = slower({ field(L, table, "vx", 0), field(L, table, "vy", 0), field(L, table, "vz", 0) });
            shot.damage = std::clamp(field(L, table, "damage", 0), 0.0, 1000.0);
            shot.gravity = field(L, table, "gravity", 0);
            shot.life = std::min(field(L, table, "life", 0), 60.0);
        }

        // Leaves the table of a shot on the stack. False: there isn't one, and it leaves nothing.
        static bool find(lua_State* L, int id) {
            lua_getfield(L, LUA_REGISTRYINDEX, "shots");
            const bool found = lua_rawgeti(L, -1, id) == LUA_TTABLE;
            lua_remove(L, -2);
            if (!found) lua_pop(L, 1);
            return found;
        }

        static int id_of(lua_State* L, int at) {
            if (!lua_istable(L, at)) S::fail(L, "a shot was expected. Is it nil?");
            lua_getfield(L, at, "id");
            const int id = int(lua_tointeger(L, -1));
            lua_pop(L, 1);
            return S::of(L).shots.count(id) != 0 ? id : 0;
        }

        static int shoot(lua_State* L) {
            S& state = S::of(L);
            S::spend(L, 200);
            if (lua_isnoneornil(L, 1)) { lua_settop(L, 0); lua_newtable(L); }
            if (!lua_istable(L, 1)) S::fail(L, "shoot needs a table: shoot{ speed = 40 }");
            lua_settop(L, 1);
            const CarState* car = nullptr;
            for (const CarState& c : state.cars) if (c.mine) car = &c;
            if (car == nullptr || state.shots.size() >= size_t(kMaxShots)) { lua_pushnil(L); return 1; }
            Shot shot;
            const Vec from = state.host.muzzle();
            shot.at = { field(L, 1, "x", from.x), field(L, 1, "y", from.y), field(L, 1, "z", from.z) };
            // To the front of the car, turned to the right and up, and with the speed that the car already has.
            const double fast = field(L, 1, "speed", 40), turn = field(L, 1, "angle", 0) * kPi / 180, lift = field(L, 1, "lift", 0) * kPi / 180;
            const double ahead = fast * exact_cos(lift) * exact_cos(turn), aside = fast * exact_cos(lift) * exact_sin(turn), above = fast * exact_sin(lift);
            const Vec up = { car->side.y * car->front.z - car->side.z * car->front.y, car->side.z * car->front.x - car->side.x * car->front.z, car->side.x * car->front.y - car->side.y * car->front.x };
            const double sign = up.y < 0.0 ? -1.0 : 1.0; // The axes of the game are the ones of a mirror
            const Vec speed = { car->speed.x + car->front.x * ahead + car->side.x * aside + up.x * sign * above,
                                car->speed.y + car->front.y * ahead + car->side.y * aside + up.y * sign * above,
                                car->speed.z + car->front.z * ahead + car->side.z * aside + up.z * sign * above };
            shot.speed = slower({ field(L, 1, "vx", speed.x), field(L, 1, "vy", speed.y), field(L, 1, "vz", speed.z) });
            shot.gravity = field(L, 1, "gravity", 0);
            shot.damage = std::clamp(field(L, 1, "damage", shot.damage), 0.0, 1000.0);
            shot.life = std::clamp(field(L, 1, "life", shot.life), 0.0, 60.0);
            shot.size = std::clamp(field(L, 1, "size", shot.size), 0.1, 10.0);
            shot.through = flag(L, 1, "through", false);
            shot.burst = flag(L, 1, "explosion", true);
            lua_getfield(L, 1, "model");
            if (lua_type(L, -1) == LUA_TSTRING) shot.model = std::string(lua_tostring(L, -1)).substr(0, 32);
            lua_pop(L, 1);
            const int id = state.next_shot;
            if (!shot.model.empty() && std::none_of(std::begin(kShapes), std::end(kShapes), [&](const char* name) { return shot.model == name; })) S::fail(L, "there isn't a model called " + shot.model);
            state.host.shoot(id, shot);
            state.next_shot++;
            state.shots[id] = shot;
            // The table that the script has given is the one of the shot, so what it writes in it stays.
            lua_pushinteger(L, id);
            lua_setfield(L, 1, "id");
            show(L, shot);
            lua_getfield(L, LUA_REGISTRYINDEX, "shots");
            lua_pushvalue(L, 1);
            lua_rawseti(L, -2, id);
            lua_pop(L, 1);
            return 1;
        }

        static int remove(lua_State* L) {
            if (const int id = id_of(L, 1); id != 0) S::of(L).shots.erase(id); // The game takes it away in its next step
            return 0;
        }

        // Turns the way of a shot to a place, with a limit of degrees
        static int turn(lua_State* L) {
            S::spend(L, 40);
            if (!lua_istable(L, 1)) S::fail(L, "a shot was expected. Is it nil?");
            if (lua_isnoneornil(L, 2)) return 0; // Nobody to follow
            const Vec at = place(L, 1, "a shot"), to = place(L, 2, "the target");
            const double most = number(L, 3, "the angle") * kPi / 180;
            const Vec speed = { field(L, 1, "vx", 0), field(L, 1, "vy", 0), field(L, 1, "vz", 0) }, way = { to.x - at.x, to.y - at.y, to.z - at.z };
            const double fast = length(speed), far = length(way);
            if (fast < 1e-6 || far < 1e-6) return 0;
            const Vec a = { speed.x / fast, speed.y / fast, speed.z / fast }, b = { way.x / far, way.y / far, way.z / far };
            const double same = a.x * b.x + a.y * b.y + a.z * b.z, c = exact_cos(std::clamp(most, 0.0, kPi)), s = exact_sin(std::clamp(most, 0.0, kPi));
            Vec next = b;
            if (same < c) {
                Vec side = { b.x - a.x * same, b.y - a.y * same, b.z - a.z * same };
                double wide = length(side);
                if (wide < 1e-6) { side = { a.z, 0, -a.x }; wide = length(side); } // Right behind: to any side
                if (wide < 1e-6) return 0;
                next = { a.x * c + side.x / wide * s, a.y * c + side.y / wide * s, a.z * c + side.z / wide * s };
            }
            lua_settop(L, 1);
            set(L, "vx", next.x * fast);
            set(L, "vy", next.y * fast);
            set(L, "vz", next.z * fast);
            return 0;
        }

        static int hurt(lua_State* L) {
            S::spend(L, 200);
            const CarState* car = the_car(L, 1);
            const double points = number(L, 2, "the damage");
            if (car != nullptr && !car->mine && points >= 1.0) S::of(L).host.hurt(car->id, int(std::min(points, 1000.0)));
            return 0;
        }

        static int repair(lua_State* L) {
            S::spend(L, 50);
            const CarState* car = the_car(L, 1);
            const double points = number(L, 2, "the points");
            if (car != nullptr && points >= 1.0) S::of(L).host.repair(car->id, int(std::min(points, 1000.0)));
            return 0;
        }

        static int push(lua_State* L) {
            S::spend(L, 50);
            const CarState* car = the_car(L, 1);
            const Vec speed = { number(L, 2, "vx"), number(L, 3, "vy"), number(L, 4, "vz") };
            const double fast = length(speed);
            if (car != nullptr) S::of(L).host.push(car->id, fast > 40.0 ? Vec{ speed.x * 40 / fast, speed.y * 40 / fast, speed.z * 40 / fast } : speed);
            return 0;
        }

        static int explode(lua_State* L) {
            S& state = S::of(L);
            S::spend(L, 400);
            const Vec at = place(L, 1, "explode");
            const double radius = std::clamp(field(L, 1, "radius", 8), 0.0, 100.0), damage = field(L, 1, "damage", 0), strong = std::clamp(field(L, 1, "push", 0), -40.0, 40.0);
            int look = radius >= 8.0 ? LOOK_BLAST : LOOK_FIRE;
            if (lua_getfield(L, 1, "look") == LUA_TSTRING) {
                const std::string name = lua_tostring(L, -1);
                const auto it = std::find(std::begin(kLooks), std::end(kLooks), name);
                if (it == std::end(kLooks)) S::fail(L, "there isn't an explosion called " + name);
                look = int(it - std::begin(kLooks));
            }
            lua_pop(L, 1);
            state.host.burst(at, look);
            const std::vector<CarState> list = state.cars;
            for (const CarState& car : list) {
                if (car.mine) continue;
                const Vec way = { car.at.x - at.x, car.at.y - at.y, car.at.z - at.z };
                const double far = length(way);
                if (far > radius) continue;
                const double part = 1.0 - 0.5 * far / std::max(radius, 0.001); // Half of it at the edge
                if (strong != 0.0 && far > 0.001) state.host.push(car.id, { way.x / far * strong * part, way.y / far * strong * part + std::fabs(strong) * part * 0.3, way.z / far * strong * part });
                if (damage * part >= 1.0) state.host.hurt(car.id, int(std::min(damage * part, 1000.0)));
            }
            return 0;
        }

        static int sound(lua_State* L) {
            S& state = S::of(L);
            S::spend(L, 100);
            static const std::pair<const char*, int> names[] = { { "shot", -1 }, { "missile", 0x9B }, { "rocket", 0x98 }, { "cannon", 0x8D }, { "explosion", 0xA6 }, { "blast", 0xA5 }, { "hit", 0x9F }, { "shield", 0x9D }, { "repair", 0x8E }, { "bonus", 0x8F }, { "weapon", 0x90 } };
            int number = -2;
            if (lua_type(L, 1) == LUA_TSTRING) {
                for (const auto& [name, value] : names) if (std::strcmp(lua_tostring(L, 1), name) == 0) number = value;
                if (number == -2) S::fail(L, std::string("there isn't a sound called ") + lua_tostring(L, 1));
            } else number = int(Functions::number(L, 1, "the sound"));
            if (number < -1 || number > 0xA6) S::fail(L, "the sounds go from 0 to 166");
            Vec at;
            for (const CarState& car : state.cars) if (car.mine) at = car.at;
            if (lua_istable(L, 2)) at = place(L, 2, "the place");
            state.host.sound(number, at);
            state.heard = true;
            return 0;
        }

        static int ground(lua_State* L) {
            S::spend(L, 20);
            lua_pushnumber(L, S::of(L).host.ground(number(L, 1, "x"), number(L, 2, "z")));
            return 1;
        }

        static int distance(lua_State* L) {
            S::spend(L, 20);
            const Vec a = place(L, 1, "the first place"), b = place(L, 2, "the second place");
            lua_pushnumber(L, length({ a.x - b.x, a.y - b.y, a.z - b.z }));
            return 1;
        }

        static int time(lua_State* L) {
            lua_pushnumber(L, double(S::of(L).steps) / kSteps);
            return 1;
        }

        static int after(lua_State* L) {
            S& state = S::of(L);
            S::spend(L, 50);
            const double seconds = std::clamp(number(L, 1, "the time"), 0.0, 600.0);
            if (!lua_isfunction(L, 2)) S::fail(L, "after needs a function: after(1, function() ... end)");
            if (state.later.size() >= 200) S::fail(L, "too many things are waiting in after");
            lua_getfield(L, LUA_REGISTRYINDEX, "later");
            lua_pushvalue(L, 2);
            const int order = ++state.next_order;
            lua_rawseti(L, -2, order);
            state.later.push_back({ state.steps + std::max<int64_t>(1, int64_t(std::floor(seconds * kSteps + 0.5))), order, order });
            return 0;
        }

        static std::string text(lua_State* L, int at) {
            switch (lua_type(L, at)) {
                case LUA_TNIL: case LUA_TNONE: return "nil";
                case LUA_TBOOLEAN: return lua_toboolean(L, at) ? "true" : "false";
                case LUA_TNUMBER: case LUA_TSTRING: lua_pushvalue(L, at); { const std::string made = lua_tostring(L, -1); lua_pop(L, 1); return made; }
                default: return lua_typename(L, lua_type(L, at)); // Never its address
            }
        }

        static int say(lua_State* L) {
            S::spend(L, 100);
            std::string made;
            for (char c : text(L, 1)) if (c >= ' ' && c <= '~' && made.size() < 24) made += char(c >= 'a' && c <= 'z' ? c - 32 : c);
            S::of(L).host.say(made);
            return 0;
        }

        static int print(lua_State* L) {
            S::spend(L, 200);
            std::string made;
            for (int i = 1; i <= lua_gettop(L) && made.size() < 400; i++) made += (i > 1 ? " " : "") + text(L, i);
            S::of(L).host.log(made.substr(0, 400));
            return 0;
        }

        // From here on, the part of the libraries of Lua that is safe and doesn't depend on the device
        static int type(lua_State* L) { lua_pushstring(L, lua_typename(L, lua_type(L, 1))); return 1; }
        static int to_text(lua_State* L) { lua_pushstring(L, text(L, 1).c_str()); return 1; }

        static int to_number(lua_State* L) {
            S::spend(L, 10);
            if (lua_type(L, 1) == LUA_TNUMBER) { lua_settop(L, 1); return 1; }
            if (lua_type(L, 1) != LUA_TSTRING || lua_stringtonumber(L, lua_tostring(L, 1)) == 0) lua_pushnil(L);
            return 1;
        }

        static int error(lua_State* L) { S::fail(L, text(L, 1)); }

        static int assertion(lua_State* L) {
            if (lua_toboolean(L, 1)) return lua_gettop(L);
            S::fail(L, lua_isnoneornil(L, 2) ? "assertion failed" : text(L, 2));
        }

        static int next_item(lua_State* L) {
            const lua_Integer i = lua_tointeger(L, 2) + 1;
            lua_pushinteger(L, i);
            return lua_geti(L, 1, i) == LUA_TNIL ? 1 : 2;
        }

        static int ipairs(lua_State* L) {
            if (!lua_istable(L, 1)) S::fail(L, "ipairs needs a table. Is it nil?");
            lua_pushcfunction(L, next_item);
            lua_pushvalue(L, 1);
            lua_pushinteger(L, 0);
            return 3;
        }

        static int next_key(lua_State* L) {
            const lua_Integer i = lua_tointeger(L, lua_upvalueindex(2)) + 1;
            lua_pushinteger(L, i);
            lua_replace(L, lua_upvalueindex(2));
            if (lua_rawgeti(L, lua_upvalueindex(1), i) == LUA_TNIL) return 1;
            lua_pushvalue(L, -1);
            lua_gettable(L, 1);
            return 2;
        }

        // Always in the same order: numbers and then texts, from the lowest to the highest
        static int pairs(lua_State* L) {
            if (!lua_istable(L, 1)) S::fail(L, "pairs needs a table. Is it nil?");
            struct Key { bool is_text; double value; lua_Integer whole; bool is_whole; std::string text; };
            std::vector<Key> keys;
            lua_settop(L, 1);
            lua_pushnil(L);
            while (lua_next(L, 1) != 0) {
                lua_pop(L, 1);
                const int kind = lua_type(L, -1);
                if (kind != LUA_TNUMBER && kind != LUA_TSTRING) S::fail(L, "pairs only works with tables whose keys are numbers or texts");
                S::spend(L, 5);
                if (kind == LUA_TNUMBER) keys.push_back({ false, lua_tonumber(L, -1), lua_tointeger(L, -1), lua_isinteger(L, -1) != 0, {} });
                else keys.push_back({ true, 0, 0, false, lua_tostring(L, -1) });
            }
            std::sort(keys.begin(), keys.end(), [](const Key& a, const Key& b) {
                return a.is_text != b.is_text ? !a.is_text : a.is_text ? a.text < b.text : a.value != b.value ? a.value < b.value : a.whole < b.whole;
            });
            lua_createtable(L, int(keys.size()), 0);
            int n = 0;
            for (const Key& key : keys) {
                if (key.is_text) lua_pushlstring(L, key.text.data(), key.text.size());
                else if (key.is_whole) lua_pushinteger(L, key.whole);
                else lua_pushnumber(L, key.value);
                lua_rawseti(L, -2, ++n);
            }
            lua_pushinteger(L, 0);
            lua_pushcclosure(L, next_key, 2);
            lua_pushvalue(L, 1);
            return 2;
        }

        static int insert(lua_State* L) {
            if (!lua_istable(L, 1)) S::fail(L, "table.insert needs a table. Is it nil?");
            const lua_Integer size = lua_Integer(lua_rawlen(L, 1));
            if (lua_gettop(L) == 2) { lua_rawseti(L, 1, size + 1); return 0; }
            const lua_Integer at = lua_tointeger(L, 2);
            if (lua_gettop(L) != 3 || at < 1 || at > size + 1) S::fail(L, "wrong place in table.insert");
            S::spend(L, int(std::min<lua_Integer>(size - at + 1, 1000000)));
            for (lua_Integer i = size; i >= at; i--) { lua_rawgeti(L, 1, i); lua_rawseti(L, 1, i + 1); }
            lua_rawseti(L, 1, at);
            return 0;
        }

        static int take_out(lua_State* L) {
            if (!lua_istable(L, 1)) S::fail(L, "table.remove needs a table. Is it nil?");
            const lua_Integer size = lua_Integer(lua_rawlen(L, 1)), at = lua_isnoneornil(L, 2) ? size : lua_tointeger(L, 2);
            if (size == 0) { lua_pushnil(L); return 1; }
            if (at < 1 || at > size) S::fail(L, "wrong place in table.remove");
            S::spend(L, int(std::min<lua_Integer>(size - at, 1000000)));
            lua_rawgeti(L, 1, at);
            for (lua_Integer i = at; i < size; i++) { lua_rawgeti(L, 1, i + 1); lua_rawseti(L, 1, i); }
            lua_pushnil(L);
            lua_rawseti(L, 1, size);
            return 1;
        }

        template <double (*F)(double)> static int one(lua_State* L) { lua_pushnumber(L, F(any(L, 1))); return 1; }
        static double any(lua_State* L, int at) {
            int good = 0;
            const double value = lua_tonumberx(L, at, &good);
            if (!good) S::fail(L, "a number was expected");
            return value;
        }
        static double root(double x) { return std::sqrt(x); }
        static double degrees(double x) { return x * 180.0 / kPi; }
        static double radians(double x) { return x * kPi / 180.0; }
        static int atan(lua_State* L) { lua_pushnumber(L, exact_atan2(any(L, 1), lua_isnoneornil(L, 2) ? 1.0 : any(L, 2))); return 1; }
        static int whole(lua_State* L, double value) {
            if (std::fabs(value) < 9e15) lua_pushinteger(L, lua_Integer(value)); else lua_pushnumber(L, value);
            return 1;
        }
        static int floor(lua_State* L) { return whole(L, std::floor(any(L, 1))); }
        static int ceil(lua_State* L) { return whole(L, std::ceil(any(L, 1))); }
        static int abs(lua_State* L) { lua_pushnumber(L, std::fabs(any(L, 1))); return 1; }
        static int least(lua_State* L) { double v = any(L, 1); for (int i = 2; i <= lua_gettop(L); i++) v = std::min(v, any(L, i)); lua_pushnumber(L, v); return 1; }
        static int most(lua_State* L) { double v = any(L, 1); for (int i = 2; i <= lua_gettop(L); i++) v = std::max(v, any(L, i)); lua_pushnumber(L, v); return 1; }

        // As the one of Lua: random() from 0 to 1, random(6) from 1 to 6 and random(2, 5) from 2 to 5
        static int random(lua_State* L) {
            S::spend(L, 20);
            Host& host = S::of(L).host;
            const uint32_t high = host.random() & 0x7FFF, value = high << 15 | (host.random() & 0x7FFF);
            if (lua_gettop(L) == 0) { lua_pushnumber(L, value / 1073741824.0); return 1; }
            const double low = lua_gettop(L) > 1 ? std::floor(number(L, 1, "the number")) : 1.0, top = std::floor(number(L, lua_gettop(L) > 1 ? 2 : 1, "the number"));
            if (top < low) S::fail(L, "math.random goes from the lowest to the highest");
            return whole(L, low + double(value % uint32_t(top - low + 1.0)));
        }
    };

    Script::Script(Host& host, const std::string& text) : s(std::make_unique<State>(host)) {
        s->work = kFirstWork;
        if (text.size() > kMaxText) { s->stop("special.lua is too long. It can have 64 KB."); return; }
        s->L = lua_newstate(State::allocate, s.get());
        if (s->L == nullptr) { s->stop("there isn't enough memory for special.lua"); return; }
        lua_State* L = s->L;
        lua_sethook(L, State::count, LUA_MASKCOUNT, kEach);
        s->host.cars(s->cars);
        using F = Functions;
        const lua_CFunction prepare = [](lua_State* L) -> int {
            for (const char* name : { "shots", "later" }) { lua_newtable(L); lua_setfield(L, LUA_REGISTRYINDEX, name); }
            const std::pair<const char*, lua_CFunction> functions[] = {
                { "me", F::me }, { "target", F::target }, { "cars", F::cars }, { "shoot", F::shoot }, { "remove", F::remove }, { "turn", F::turn }, { "hurt", F::hurt }, { "repair", F::repair },
                { "push", F::push }, { "explode", F::explode }, { "sound", F::sound }, { "ground", F::ground }, { "distance", F::distance }, { "time", F::time }, { "after", F::after }, { "say", F::say },
                { "print", F::print }, { "type", F::type }, { "tostring", F::to_text }, { "tonumber", F::to_number }, { "error", F::error }, { "assert", F::assertion }, { "ipairs", F::ipairs }, { "pairs", F::pairs } };
            for (const auto& [name, function] : functions) { lua_pushcfunction(L, function); lua_setglobal(L, name); }
            const std::pair<const char*, lua_CFunction> maths[] = {
                { "sin", F::one<exact_sin> }, { "cos", F::one<exact_cos> }, { "sqrt", F::one<F::root> }, { "exp", F::one<exact_exp> }, { "log", F::one<exact_log> }, { "deg", F::one<F::degrees> }, { "rad", F::one<F::radians> },
                { "atan", F::atan }, { "floor", F::floor }, { "ceil", F::ceil }, { "abs", F::abs }, { "min", F::least }, { "max", F::most }, { "random", F::random } };
            lua_newtable(L);
            for (const auto& [name, function] : maths) { lua_pushcfunction(L, function); lua_setfield(L, -2, name); }
            F::set(L, "pi", kPi);
            F::set(L, "huge", HUGE_VAL);
            lua_setglobal(L, "math");
            lua_newtable(L);
            lua_pushcfunction(L, F::insert);
            lua_setfield(L, -2, "insert");
            lua_pushcfunction(L, F::take_out);
            lua_setfield(L, -2, "remove");
            lua_setglobal(L, "table");
            return 0;
        };
        lua_pushcfunction(L, prepare);
        if (!s->call(0, 0)) return;
        // Only as text: a compiled one could do anything.
        struct Reading { const std::string& text; bool done; } reading{ text, false };
        const lua_Reader reader = [](lua_State*, void* data, size_t* size) -> const char* {
            Reading& from = *static_cast<Reading*>(data);
            *size = from.done ? 0 : from.text.size();
            from.done = true;
            return from.text.data();
        };
        if (lua_load(L, reader, &reading, "=special.lua", "t") != LUA_OK) {
            const char* why = lua_tostring(L, -1);
            s->stop(why != nullptr ? why : "special.lua can't be read");
            return;
        }
        if (!s->call(0, 0)) return;
        const lua_CFunction read = [](lua_State* L) -> int {
            State& state = State::of(L);
            lua_pushglobaltable(L);
            const auto option = [&](const char* key, double other, double low, double high) { return std::clamp(F::field(L, 1, key, other), low, high); };
            state.ammo = int(option("ammo", 3, 1, 99));
            state.reload = option("reload", 3, 0.1, 60);
            state.range = option("range", 50, 1, 1000);
            lua_getfield(L, 1, "fire");
            if (!lua_isfunction(L, -1)) { lua_pushstring(L, "special.lua needs a function called fire"); lua_error(L); }
            return 0;
        };
        lua_pushcfunction(L, read);
        s->call(0, 0);
    }

    Script::~Script() { if (s->L != nullptr) lua_close(s->L); }

    const std::string& Script::problem() const { return s->problem; }
    int Script::ammo() const { return s->ammo; }
    double Script::reload() const { return s->reload; }
    double Script::range() const { return s->range; }
    size_t Script::memory() const { return s->memory; }

    const Shot* Script::shot(int id) const {
        const auto it = s->shots.find(id);
        return it != s->shots.end() ? &it->second : nullptr;
    }

    bool Script::fire() {
        if (!s->problem.empty()) return false;
        s->host.cars(s->cars);
        s->heard = false;
        lua_getglobal(s->L, "fire");
        if (!s->call(0, 1)) return false;
        const bool used = !(lua_isboolean(s->L, -1) && lua_toboolean(s->L, -1) == 0);
        lua_pop(s->L, 1);
        if (used && !s->heard) {
            Vec at;
            for (const CarState& car : s->cars) if (car.mine) at = car.at;
            s->host.sound(-1, at);
        }
        return used;
    }

    void Script::update() {
        if (!s->problem.empty()) return;
        s->work = kWork;
        s->steps++;
        s->host.cars(s->cars);
        lua_State* L = s->L;
        // In the order in which they were asked for
        for (size_t i = 0; i < s->later.size(); ) {
            if (s->later[i].step > s->steps) { i++; continue; }
            const int order = s->later[i].function;
            s->later.erase(s->later.begin() + std::ptrdiff_t(i));
            lua_getfield(L, LUA_REGISTRYINDEX, "later");
            lua_rawgeti(L, -1, order);
            lua_pushnil(L);
            lua_rawseti(L, -3, order);
            lua_remove(L, -2);
            if (!s->call(0, 0)) return;
        }
        if (std::none_of(s->cars.begin(), s->cars.end(), [](const CarState& car) { return car.mine; })) return;
        if (lua_getglobal(L, "update") == LUA_TFUNCTION) s->call(0, 0);
        else lua_pop(L, 1);
    }

    bool Script::step(int id) {
        const auto it = s->shots.find(id);
        if (!s->problem.empty() || it == s->shots.end()) return false;
        lua_State* L = s->L;
        const lua_CFunction move = [](lua_State* L) -> int {
            State& state = State::of(L);
            const int id = int(lua_tointeger(L, 1));
            Shot* shot = &state.shots.at(id);
            if (!Functions::find(L, id)) return 0;
            Functions::take(L, 2, *shot); // What the script has changed since the last step
            shot->life -= 1.0 / kSteps;
            shot->speed.y -= shot->gravity / kSteps;
            shot->at = { shot->at.x + shot->speed.x / kSteps, shot->at.y + shot->speed.y / kSteps, shot->at.z + shot->speed.z / kSteps };
            Functions::show(L, *shot);
            if (lua_getfield(L, 2, "step") != LUA_TFUNCTION) return 0;
            lua_pushvalue(L, 2);
            lua_call(L, 1, 0);
            const auto it = state.shots.find(id);
            if (it != state.shots.end()) Functions::take(L, 2, it->second);
            return 0;
        };
        lua_pushcfunction(L, move);
        lua_pushinteger(L, id);
        if (!s->call(1, 0)) return false;
        const auto now = s->shots.find(id);
        return now != s->shots.end() && now->second.life > 0.0 && std::fabs(now->second.at.x) < 20000 && std::fabs(now->second.at.y) < 20000 && std::fabs(now->second.at.z) < 20000;
    }

    bool Script::hit(int id, int car) {
        const auto it = s->shots.find(id);
        if (!s->problem.empty() || it == s->shots.end()) return false;
        const bool through = it->second.through && car != 0;
        lua_State* L = s->L;
        const lua_CFunction tell = [](lua_State* L) -> int {
            State& state = State::of(L);
            const int id = int(lua_tointeger(L, 1)), car = int(lua_tointeger(L, 2));
            if (!Functions::find(L, id)) return 0;
            if (lua_getfield(L, 3, "hit") != LUA_TFUNCTION) return 0;
            lua_pushvalue(L, 3);
            Functions::push_car(L, state.car(car));
            lua_call(L, 2, 1);
            const auto it = state.shots.find(id);
            if (it != state.shots.end()) Functions::take(L, 3, it->second);
            return 1;
        };
        lua_pushcfunction(L, tell);
        lua_pushinteger(L, id);
        lua_pushinteger(L, car);
        if (!s->call(2, 1)) return false;
        const bool answered = lua_isboolean(L, -1) != 0, goes_on = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        return s->shots.count(id) != 0 && (answered ? goes_on : through);
    }

    void Script::ended(int id) {
        s->shots.erase(id);
        if (!s->problem.empty()) return;
        lua_getfield(s->L, LUA_REGISTRYINDEX, "shots");
        lua_pushnil(s->L);
        lua_rawseti(s->L, -2, id);
        lua_pop(s->L, 1);
    }

    uint64_t Script::mark() const {
        uint64_t mark = 1469598103934665603ull;
        const auto add = [&](const void* data, size_t size) { for (size_t i = 0; i < size; i++) mark = (mark ^ static_cast<const uint8_t*>(data)[i]) * 1099511628211ull; };
        const uint64_t used = s->memory;
        add(&used, sizeof(used));
        add(&s->work, sizeof(s->work));
        for (const auto& [id, shot] : s->shots) {
            add(&id, sizeof(id));
            add(&shot.at, sizeof(shot.at));
            add(&shot.speed, sizeof(shot.speed));
        }
        return mark;
    }

    std::string check(const std::string& text) {
        struct Nothing : Host {
            void cars(std::vector<CarState>& list) override { list.clear(); }
            int target() override { return 0; }
            Vec muzzle() override { return {}; }
            void shoot(int, const Shot&) override {}
            void hurt(int, int) override {}
            void repair(int, int) override {}
            void push(int, Vec) override {}
            void burst(Vec, int) override {}
            void sound(int, Vec) override {}
            double ground(double, double) override { return 0; }
            uint32_t random() override { return 0; }
            void say(const std::string&) override {}
            void log(const std::string&) override {}
        } nothing;
        return Script(nothing, text).problem();
    }
}

// The selector of the menu. The cars of the users go after the last driver, and for the game each one is its base.

#include "v8_selector.h"
#include "v8_hooks.h"
#include "v8_i18n.h"
#include "v8_mods.h"

#include <algorithm>
#include <cstdio>
#include <string>

#ifdef V8_SECOND
static constexpr int kDrivers = 18;
static constexpr uint32_t kNames = 0x80A00000;
#else
static constexpr int kDrivers = 13;
static constexpr uint32_t kNames = 0x80FF0000; // Over the models
#endif

static struct { int car = -1, driver = 0; } g_shown[4];
static int g_photo_player = -1, g_model_player = -1;
// What is in each of the four places for models while the menu is open
static struct { int car = -1; uint32_t model = 0, used = 0; } g_menu_places[4];
static uint32_t g_menu_turn = 0;

// Everybody who shows the same car shares its model. A new one goes to the place that has been free for the longest time, because
// the screen could still be using the previous model.
uint32_t v8::selector::build(uint8_t* rdram, int car, uint64_t model) {
    int best = -1;
    for (int i = 0; i < 4; i++) {
        auto& place = g_menu_places[i];
        if (place.car == car && place.model != 0) { place.used = ++g_menu_turn; return place.model; }
        bool busy = false;
        for (int p = 0; p < 4; p++) busy |= place.car >= 0 && g_shown[p].car == place.car;
        if (!busy && (best < 0 || place.used < g_menu_places[best].used)) best = i;
    }
    if (best < 0) return 0;
    auto& place = g_menu_places[best];
    place.car = car;
    place.used = ++g_menu_turn;
    return place.model = v8::mods::build_car(rdram, car, best, model);
}

int v8::selector::model_player() {
    const int player = g_model_player;
    g_model_player = -1;
    return player;
}

int v8::selector::car(int player) { return player >= 0 && player < 4 ? g_shown[player].car : -1; }

extern "C" void v8_hook_selector(int player, int moment, gpr driver) {
    auto& shown = g_shown[player];
    if (moment == SELECTOR_OPEN) {
        shown.car = -1;
        for (auto& place : g_menu_places) place = {}; // The match has used them
#ifdef V8_SECOND
        if (player == 0) for (int i = 0; i < 4; i++) v8::mods::choose(i, -1); // Not all of them have to join
#endif
    }
    if (moment == SELECTOR_CLOSE) v8::mods::choose(player, shown.car);
    if (moment == SELECTOR_PHOTO) g_photo_player = player;
    if (moment == SELECTOR_MODEL) {
        g_model_player = player;
        shown.driver = static_cast<int32_t>(driver);
    }
}

extern "C" void v8_hook_selector_photo(uint8_t* rdram, gpr image) {
    if (g_photo_player >= 0 && g_shown[g_photo_player].car >= 0) v8::mods::paint_photo(rdram, g_shown[g_photo_player].car, image);
    g_photo_player = -1;
}

// The names of the driver and the car
extern "C" gpr v8_hook_selector_text(uint8_t* rdram, int player, int line, gpr text) {
    if (g_shown[player].car < 0) return text;
    const auto& car = v8::mods::cars()[g_shown[player].car];
    const std::string& own = line == 0 ? car.driver : car.name;
    if (own.empty()) return text;
    const gpr place = static_cast<gpr>(static_cast<int32_t>(kNames + player * 128 + line * 64));
    int length = 0;
    for (char c : v8::font_text(own)) if (uint8_t(c) >= ' ' && c != 0x7F && length < 40) MEM_B(length++, place) = c;
    MEM_B(length, place) = 0;
    return place;
}

#ifdef V8_SECOND
// The bars: acceleration, speed, armor and targeting, up to 200. The ones of the game follow its data like this, more or less.
extern "C" gpr v8_hook_selector_bar(uint8_t* rdram, int player, gpr bar, gpr value) {
    (void)rdram;
    if (g_shown[player].car < 0) return value;
    const int* traits = v8::mods::cars()[g_shown[player].car].traits;
    const int number = static_cast<int32_t>(bar), trait = number == 0 ? traits[v8::mods::ACCELERATION] : number == 1 ? traits[v8::mods::SPEED] : number == 2 ? traits[v8::mods::ARMOR] : 0;
    if (trait == 0) return value;
    return static_cast<gpr>(std::clamp(number == 0 ? 60 + 7 * trait : number == 1 ? 54 + 26 * trait / 3 : 20 + 9 * trait, 25, 200));
}

// The model that is going to be shown. That game frees it later, and has to receive its own one back.
static gpr g_model_of_game[4] = {};

extern "C" gpr v8_hook_selector_model(uint8_t* rdram, int player, gpr vehicle, gpr model) {
    auto& shown = g_shown[player];
    shown.driver = static_cast<int32_t>(vehicle);
    g_model_of_game[player] = model;
    if (shown.car < 0) return model;
    const uint32_t own = v8::selector::build(rdram, shown.car, model);
    fprintf(stderr, "[Mods] menu, player %d: %s%s\n", player + 1, v8::mods::cars()[shown.car].id.c_str(), own != 0 ? "" : " doesn't fit, it will use its base");
    return own != 0 ? static_cast<gpr>(static_cast<int32_t>(own)) : model;
}

extern "C" gpr v8_hook_selector_free(int player, gpr model) {
    return v8::mods::place_of(static_cast<uint32_t>(model)) >= 0 ? g_model_of_game[player] : model;
}

// The menu only loads the models of the drivers that aren't locked, one bit each. The base of an own car can be one of the others.
extern "C" gpr v8_hook_selector_models(gpr drivers) {
    uint32_t all = static_cast<uint32_t>(drivers);
    for (const auto& car : v8::mods::cars()) all |= 1u << car.base;
    return static_cast<gpr>(static_cast<int32_t>(all));
}

// The own cars have their own paint: it can't be changed there.
extern "C" int v8_hook_selector_own(int player) { return g_shown[player].car >= 0; }
#else
// The bars: top speed, armor and special weapon
extern "C" gpr v8_hook_selector_bar(uint8_t* rdram, int player, gpr bar, gpr value) {
    if (g_shown[player].car < 0) return value;
    const auto& car = v8::mods::cars()[g_shown[player].car];
    const int number = static_cast<int32_t>(bar), trait = number == 0 ? car.traits[v8::mods::SPEED] : number == 1 ? car.traits[v8::mods::ARMOR] : 0;
    if (number == 2) return MEM_BU(car.special * 36 + 0x22, static_cast<gpr>(static_cast<int32_t>(0x80186CCC)));
    return trait != 0 ? static_cast<gpr>(trait) : value;
}
#endif

// Two players can't choose the same driver, but two different cars with the same base are fine.
extern "C" int v8_hook_selector_differ(int player, int other) {
    return player != other && g_shown[player].car != g_shown[other].car;
}

// The game has already moved to the next driver that isn't locked (a bit of the mask for each locked one).
extern "C" gpr v8_hook_selector_move(int player, gpr buttons, gpr locked, gpr next) {
    auto& shown = g_shown[player];
    const int count = static_cast<int>(v8::mods::cars().size()), way = (buttons & 0x02000000) != 0 ? -1 : (buttons & 0x01000000) != 0 ? 1 : 0;
    if (count == 0 || way == 0) return next;
    const int driver = static_cast<int32_t>(next);
    if (shown.car < 0) {
        const bool around = way > 0 ? driver <= shown.driver : driver >= shown.driver;
        if (!around) return next;
        shown.car = way > 0 ? 0 : count - 1;
    } else {
        shown.car += way;
        if (shown.car < 0 || shown.car >= count) {
            shown.car = -1;
            for (int i = 0; i < kDrivers; i++) {
                const int candidate = way > 0 ? i : kDrivers - 1 - i;
                if ((locked >> candidate & 1) == 0) return candidate;
            }
            return next;
        }
    }
    return v8::mods::cars()[shown.car].base;
}

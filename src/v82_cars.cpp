// The cars of the users in 2nd Offense. The ones of the first game are in v8_hooks.cpp. Explained in docs/COCHES_PROPIOS.md.

#include "v8_hooks.h"
#include "v8_mods.h"
#include "v8_steps.h"

#include <cstdio>
#include <cstdlib>

namespace {
    using namespace v8;

    gpr at(uint32_t address) { return static_cast<gpr>(static_cast<int32_t>(address)); }

    constexpr uint32_t kDrivers = 0x801FEDE0; // The vehicle of each place of the match. The players go first.
    constexpr int kVehicles = 18, kImproved = 21; // The improved ones have this number more

    constexpr uint32_t kModels = 0x801FEE00;  // The loaded ones
    constexpr uint32_t kVoices = 0x80194E68;  // The sound of each driver, two bytes each
    constexpr uint32_t kNextBank = 0x802063CC; // Of sounds: only for the next one that starts
    constexpr int kSpecialWeapon = 7;

    int g_place = -1; // Whose car is being created: the next one that asks for its data

    int player_of(uint8_t* rdram, gpr car) {
        const int player = ~static_cast<int32_t>(MEM_H(0xA, car));
        return player >= 0 && player < 4 && mods::chosen(player) >= 0 ? player : -1;
    }

    // Driver, model and piece of the borrowed special weapon of a car. False: it carries the one of its base.
    bool borrowed_special(uint8_t* rdram, gpr car, int& driver, gpr& model, uint16_t& part) {
        const int player = player_of(rdram, car);
        if (player < 0) return false;
        const auto& info = mods::cars()[mods::chosen(player)];
        if (info.gun || info.special == info.base) return false;
        driver = info.special;
        model = MEM_W(driver * 4, at(kModels));
        if (model == 0) return false;
        const gpr file = MEM_W(4, model);
        // It hangs from the piece 0x801F of the car, that hangs from the first one
        int piece = MEM_HU(28 + 0x1A, file);
        for (int i = 0; i < 256 && piece != 0xFFFF; i++) {
            const gpr place = file + 28 + piece * 28;
            if (MEM_HU(0, place) == 0x801F) {
                part = MEM_HU(0x1A, place); // Some have nothing to draw
                return true;
            }
            piece = MEM_HU(0x18, place);
        }
        return false;
    }

    // The game asks for a sound by its number; just before it starts, the number and the bank change.
    int g_sound_place = -1, g_sound_number = 0; // For the next one that starts
    int g_shot_place = -1;                      // While a special weapon with its own sound is shooting
    bool g_shot_done = false;
}

// For tests: V8_CAR=name,name. The base takes the place of the driver before the game loads the models of the match.
extern "C" void v8_hook_own_cars(uint8_t* rdram) {
    for (int player = 0; player < 4; player++) if (const int car = mods::chosen(player); car >= 0 && MEM_B(player, at(kDrivers)) >= 0) MEM_B(player, at(kDrivers)) = int8_t(mods::cars()[car].base);
}

// place: a negative number is a player.
extern "C" gpr v8_hook_own_model(uint8_t* rdram, gpr model, gpr place, gpr vehicle) {
    const int player = ~static_cast<int32_t>(place), car = mods::chosen(player);
    g_place = -1;
    if (car < 0 || model == 0) return model;
    const auto& info = mods::cars()[car];
    if (static_cast<int32_t>(vehicle) % kImproved != info.base) return model;
    const uint32_t own = mods::build_car(rdram, car, player, model);
    fprintf(stderr, "[Mods] player %d: %s%s\n", player + 1, info.id.c_str(), own != 0 ? "" : " doesn't fit, it will use its base");
    mods::build_sounds(rdram, car, player);
    g_place = player;
    return own != 0 ? at(own) : model;
}

// The main menu: a match without the selector, as the ones of the demo, has the cars of the game.
extern "C" void v8_hook_cars_forget(void) {
    for (int player = 0; player < 4; player++) mods::choose(player, -1);
}

extern "C" gpr v8_hook_own_data(uint8_t* rdram, gpr model, gpr row) {
    const int player = g_place;
    g_place = -1;
    (void)model;
    return player < 0 ? row : at(mods::build_data(rdram, mods::chosen(player), player, row));
}

// The game reads the data again to apply the improvements that the player has got.
extern "C" gpr v8_hook_own_improved(uint8_t* rdram, gpr car, gpr row) {
    const int player = mods::place_of(uint32_t(MEM_W(0x5C, car)));
    return player < 0 ? row : at(mods::build_data(rdram, mods::chosen(player), player, row));
}

// The game is going to load the models and the programs of these drivers, one bit each.
extern "C" gpr v8_hook_own_loaded(gpr drivers) {
    uint32_t all = static_cast<uint32_t>(drivers);
    for (int player = 0; player < 4; player++) if (const int car = mods::chosen(player); car >= 0) all |= 1u << mods::cars()[car].special;
    return at(all);
}

// For tests: V8_WEAPONS, one bit each. 0 is the machine gun and 7 the special one. The car has room for three besides the gun.
extern "C" gpr v8_hook_own_weapons(uint8_t* rdram, gpr car, gpr weapons) {
    static const int wanted = v8_test_number("V8_WEAPONS", "debug.v8.weapons");
    return wanted != 0 && MEM_H(0xA, car) < 0 ? at(uint32_t(wanted) << 24) : weapons;
}

extern "C" gpr v8_hook_own_special(uint8_t* rdram, gpr car, gpr driver) {
    int other = 0;
    gpr model = 0;
    uint16_t part = 0;
    return borrowed_special(rdram, car, other, model, part) ? static_cast<gpr>(other) : driver;
}

extern "C" void v8_hook_own_special_model(uint8_t* rdram, gpr car, gpr* model, gpr* part) {
    int driver = 0;
    gpr own_model = 0;
    uint16_t own_part = 0;
    if (!borrowed_special(rdram, car, driver, own_model, own_part)) return;
    *model = own_model;
    *part = own_part;
    fprintf(stderr, "[Mods] player %d: special weapon of driver %d\n", -MEM_H(0xA, car), driver);
}

// In this game all the cars have the same engine. On water, snow or flying it's another one, that stays.
extern "C" gpr v8_hook_own_engine(uint8_t* rdram, gpr car, gpr sound) {
    const int player = player_of(rdram, car);
    if (player >= 0 && MEM_BU(0xAC, car) == 0 && mods::cars()[mods::chosen(player)].sounds[mods::ENGINE]) {
        g_sound_place = player;
        g_sound_number = mods::ENGINE;
    }
    return sound;
}

extern "C" gpr v8_hook_own_voice(uint8_t* rdram, gpr car, gpr sound) {
    const int player = player_of(rdram, car);
    if (player < 0) return sound;
    const auto& info = mods::cars()[mods::chosen(player)];
    if (info.sounds[mods::VOICE]) {
        g_sound_place = player;
        g_sound_number = mods::VOICE;
    }
    return MEM_HU(info.voice * 2, at(kVoices));
}

extern "C" void v8_hook_own_shot(uint8_t* rdram, gpr car, gpr weapon) {
    const int player = MEM_BU(0x9, weapon) == kSpecialWeapon && !v8_hook_special_scripted(rdram, weapon) ? player_of(rdram, car) : -1;
    if (player < 0 || !mods::cars()[mods::chosen(player)].sounds[mods::SHOT]) return;
    g_shot_place = player;
    g_shot_done = false;
}

extern "C" void v8_hook_own_shot_end(void) { g_shot_place = -1; }

extern "C" void v8_own_sound(int player, int sound) {
    g_sound_place = player;
    g_sound_number = sound;
}

// a0 is the number of the sound and a1 its volume.
extern "C" void v8_hook_own_sound(uint8_t* rdram, recomp_context* ctx) {
    int place = g_sound_place, number = g_sound_number;
    if (place < 0 && g_shot_place >= 0) {
        // The original shot can have several sounds: the first one becomes the own one, and the others are not heard.
        if (g_shot_done) ctx->r5 = 0;
        else { place = g_shot_place; number = mods::SHOT; }
        g_shot_done = true;
    }
    if (place < 0) return;
    MEM_W(0, at(kNextBank)) = static_cast<int32_t>(mods::sound_bank(place));
    ctx->r4 = number;
}

extern "C" void v8_hook_own_sound_end(void) { g_sound_place = -1; }
extern "C" void v8_hook_sound_end(void) { g_sound_place = -1; } // As v8_special.cpp calls it in both games

// Combo buttons, in both games. The original one fires a combo when the last directions match and the machine gun button is
// pressed, and it asks the three weapons the car carries. Each sequence belongs to a single weapon, so writing the selected
// weapon's own sequence is enough to fire that one and nothing else.
#include "v8_hooks.h"
#include "v8_net.h"
#include "v8_steps.h"
#if __has_include("v8_combos.h")
#include "v8_combos.h"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <iterator>

namespace {
    constexpr int kCombos = 3;
    struct WeaponCombos {
        uint32_t handler;
        int32_t sequence[kCombos]; // One direction per hex digit: 1 left, 2 down, 3 right, 4 up. 0: it doesn't have it
        int ammo[kCombos];         // What each one needs. 0 is the usual: two shots
    };
    // The table is a local file, like the generator. Without it there are no combo buttons.
    constexpr WeaponCombos kTable[] = {
#if defined(V8_SECOND) && defined(V82_COMBOS_TABLE)
        V82_COMBOS_TABLE
#elif !defined(V8_SECOND) && defined(V8_COMBOS_TABLE)
        V8_COMBOS_TABLE
#endif
        { 0, {}, {} },
    };
    constexpr int kWeapons = static_cast<int>(std::size(kTable)) - 1;

#ifdef V8_SECOND
    enum Field { NUMBER = 0xA, RELOAD = 0xB6, SLOT = 0xAE, WEAPONS = 0x120, HANDLER = 0, AMMO = 0x1C };
    constexpr auto kActions = &recomp_context::r20;
#else
    enum Field { NUMBER = 6, RELOAD = 0xAE, SLOT = 0xB3, WEAPONS = 0x110, HANDLER = 0x64, AMMO = 0xC };
    constexpr auto kActions = &recomp_context::r21;
#endif
    constexpr uint32_t kGunPressed = 0x20000, kNextWeapon = 0x80000;

    constexpr int64_t kStale = 300;   // The state is stale (menus, pause) after this long without updates.
    constexpr int64_t kPatience = 500; // How long a request waits for the previous shot to reload.

    std::atomic<int> g_state{ 0 }, g_request{ 0 };
    std::atomic<int64_t> g_state_time{ 0 }, g_request_time{ 0 };

    int64_t now_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    int needs(const WeaponCombos& weapon, int combo) { return weapon.ammo[combo] != 0 ? weapon.ammo[combo] : 2; }
}

int v8_combo_state() {
    return now_ms() - g_state_time.load(std::memory_order_relaxed) > kStale ? 0 : g_state.load(std::memory_order_relaxed);
}

void v8_request_combo(int combo) {
    if (combo < 1 || combo > kCombos) return;
    if (v8::net::active()) {
        v8::net::capture_combo(combo); // It comes back to every device with the buttons
        return;
    }
    g_request_time.store(now_ms(), std::memory_order_relaxed);
    g_request.store(combo, std::memory_order_release);
}

// Car in r19, controller in r23. The actions are in a different register in each game.
extern "C" void v8_hook_combo(uint8_t* rdram, recomp_context* ctx) {
    const gpr car = ctx->r19;
    const int player = -1 - MEM_H(NUMBER, car); // The rivals of the machine have positive numbers
    const bool net = v8::net::active();
    if (net ? player < 0 || player >= v8::net::players() : player != 0) return;

    const uint32_t slot = MEM_BU(SLOT, car);
    const gpr object = slot < 3 ? MEM_W(WEAPONS + slot * 4, car) : 0;
    int type = 0, ammo = 0, count = 0, ready = 0;
    if (object != 0) {
        const uint32_t handler = static_cast<uint32_t>(MEM_W(HANDLER, object));
        for (int i = 0; i < kWeapons; i++) if (kTable[i].handler == handler) type = i + 1;
        ammo = MEM_HU(AMMO, object);
    }
    const bool reloading = MEM_HU(RELOAD, car) != 0;
    if (type != 0) for (int i = 0; i < kCombos; i++) {
        if (kTable[type - 1].sequence[i] == 0) continue;
        count = i + 1;
        if (!reloading && ammo >= needs(kTable[type - 1], i)) ready |= 1 << i;
    }
    const int64_t now = now_ms();
    if (!net || player == v8::net::local_player()) {
        g_state.store(type == 0 ? 0 : type | ready << 8 | count << 12, std::memory_order_relaxed);
        g_state_time.store(now, std::memory_order_relaxed);
    }

    static const int test = v8_test_number("V8_COMBO", "debug.v8.combo");
    const auto fire = [&](int combo) {
        MEM_W(4, ctx->r23) = kTable[type - 1].sequence[combo - 1];
        ctx->*kActions |= kGunPressed; // Only for this call
    };

    if (net) {
        // Every device fires it at the same step, so the time is counted in steps.
        static struct { int combo; uint32_t limit; } requests[v8::net::kMaxPlayers];
        auto& request = requests[player];
        if (const int combo = v8::steps::pad(player).buttons >> v8::net::Pad::kComboShift & 3; combo != 0) request = { combo, v8::steps::number() + 30 };
        if (request.combo == 0) return;
        if (request.combo > count || v8::steps::number() > request.limit) {
            request.combo = 0;
        } else if (!reloading) {
            fire(request.combo);
            if (test != 0) fprintf(stderr, "[Combo] step %u player %d weapon %d combo %d ammo %d\n", v8::steps::number(), player + 1, type, request.combo, ammo);
            request.combo = 0;
        }
        return;
    }

    // Test switch: 1 fires every combo of every weapon in turn, and with 2 or 3, only that one of each weapon.
    if (test != 0) {
        static int tick = 0, fired_ammo = -1;
        if (fired_ammo >= 0) {
            fprintf(stderr, "[Combo] ammo %d -> %d, reload %d\n", fired_ammo, ammo, static_cast<int>(MEM_HU(RELOAD, car)));
            fired_ammo = -1;
        }
        const int step = tick++ % (180 * kCombos + 60);
        if (step == 0) ctx->*kActions |= kNextWeapon;
        else if (step % 180 == 60 && (test == 1 || test == step / 180 + 1)) v8_request_combo(step / 180 + 1);
        if (const int wanted = g_request.load(); wanted != 0 && !reloading) {
            fprintf(stderr, "[Combo] slot %u weapon %d combo %d state %X\n", slot, type, wanted, g_state.load());
            fired_ammo = ammo;
        }
    }

    const int combo = g_request.load(std::memory_order_acquire);
    if (combo == 0) return;
    if (combo > count || now - g_request_time.load(std::memory_order_relaxed) > kPatience) {
        g_request.store(0, std::memory_order_relaxed);
        return;
    }
    if (reloading) return;
    g_request.store(0, std::memory_order_relaxed);
    fire(combo);
}

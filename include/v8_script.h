#pragma once
// Special weapons programmed by the users: the special.lua of a car. The script comes from another person, so it runs closed in:
// it has no files, no network and no clock, and it's stopped if it takes too much time or memory. It also has to give exactly the
// same result in every device of a match, so it only has the functions of this file. See docs/ESPECIALES_LUA.md.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace v8::script {
    constexpr size_t kMaxText = 64 * 1024;
    constexpr int kMaxShots = 48;     // Of a car, at the same time
    constexpr int kSteps = 60;        // Per second

    // Shapes of the game that a shot can have, and what an explosion can look like
    constexpr const char* kShapes[] = { "missile", "plasma", "fireball", "mine", "shot" }; // The last one is the one of the car
    constexpr const char* kLooks[] = { "hit", "fire", "blast", "smoke", "dust", "ice" };
    enum Look { LOOK_HIT, LOOK_FIRE, LOOK_BLAST };

    struct Vec { double x = 0, y = 0, z = 0; }; // In metres, with y up

    struct CarState {
        int id = 0;                   // 0: there isn't one
        Vec at, speed, front, side;   // speed in metres per second. front and side have a length of 1.
        double health = 0;            // Of 100
        bool mine = false;
    };

    // What a script can choose for a shot
    struct Shot {
        Vec at, speed;
        double gravity = 0, damage = 50, life = 5, size = 0.5;
        bool through = false;         // Goes on after a car
        bool burst = true;            // An explosion when it ends in something
        std::string model;            // Empty: the one of the car, or a missile
    };

    // The game, for a script. In v8_special.cpp.
    class Host {
    public:
        virtual ~Host() = default;
        virtual void cars(std::vector<CarState>& list) = 0;      // The ones that go on, with its own first
        virtual int target() = 0;                                // Car that is being aimed at, or 0
        virtual Vec muzzle() = 0;
        virtual void shoot(int id, const Shot& shot) = 0;
        virtual void hurt(int car, int points) = 0;
        virtual void repair(int car, int points) = 0;
        virtual void push(int car, Vec speed) = 0;
        virtual void burst(Vec at, int look) = 0;                // What is seen and heard of an explosion. look: one of kLooks
        virtual void sound(int number, Vec at) = 0;              // -1: the one of the car
        virtual double ground(double x, double z) = 0;
        virtual uint32_t random() = 0;                           // The one of the match, 15 bits
        virtual void say(const std::string& text) = 0;           // On the screen of its player
        virtual void log(const std::string& text) = 0;
    };

    class Script {
    public:
        Script(Host& host, const std::string& text);
        ~Script();
        Script(const Script&) = delete;
        // Why it isn't working. When it isn't empty, nothing else does anything.
        const std::string& problem() const;
        int ammo() const;
        double reload() const, range() const;                    // Seconds, and metres
        bool fire();                                             // True: one less shot
        void update();                                           // Every step of the match, before the shots
        // Moves a shot one step. False: it has ended.
        bool step(int id);
        const Shot* shot(int id) const;
        // It has reached a car, or the scenery with 0. True: it goes on.
        bool hit(int id, int car);
        void ended(int id);
        size_t memory() const;
        uint64_t mark() const;                                   // Of all that it keeps of its shots, to compare two devices
        struct State;
    private:
        std::unique_ptr<State> s;
    };

    // Runs a script without a game. Returns what is wrong with it.
    std::string check(const std::string& text);
}

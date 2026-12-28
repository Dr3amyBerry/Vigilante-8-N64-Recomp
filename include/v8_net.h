#pragma once
// Matches over the local network. Every device runs the whole game and only the buttons travel: the game waits at each step
// until it has the buttons of all the players for that step, so all the devices compute the same match.

#include <cstdint>
#include <string>

namespace v8::net {
    constexpr int kMaxPlayers = 4;
    constexpr uint16_t kDefaultPort = 27864;

    struct Pad {
        uint16_t buttons = 0;
        int8_t x = 0, y = 0;
        // Bits that the N64 controller doesn't use carry the combo buttons.
        static constexpr uint16_t kCombo1 = 0x0040, kCombo2 = 0x0080;
    };

    struct Config {
        bool host = false;
        std::string address;          // Of the host, for the ones that join
        uint16_t port = kDefaultPort;
        int players = 2;              // Decided by the host
        int delay = 2;                // Steps between pressing a button and using it. Decided by the host.
    };

    // "host:2", "host:2:3" (players and delay) or "join:192.168.1.5". Returns false if the text says nothing.
    bool parse(const std::string& text, Config& config);
    bool start(const Config& config);
    // The game counts the controllers when it starts, so all the players have to arrive before. 0: no limit.
    bool wait_ready(int seconds);
    void stop();

    bool active();        // There is a session, even if the others haven't arrived yet
    bool ready();         // All the players have arrived
    int players();
    int local_player();
    uint32_t seed();

    // The platform calls it each time it reads the local controller. Short presses are kept until they are used.
    void capture(uint16_t buttons, float x, float y);
    void capture_combo(int combo);

    // Sends the local buttons for a later step. Has to be called once for each step, in order.
    void push_local(uint32_t step);
    // True if the buttons of all the players are known for this step. A player that left counts as pressing nothing.
    bool read(uint32_t step, Pad pads[kMaxPlayers]);
    // Compares the match with the other devices. Every device has to call it at the same steps.
    void check(uint32_t step, uint32_t fingerprint);
    uint32_t different_step(); // Last check that wasn't the same. 0: none.
}

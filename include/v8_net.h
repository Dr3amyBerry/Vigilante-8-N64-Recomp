#pragma once
// Matches over the local network. Every device runs the whole game and only the buttons travel: the game waits at each step
// until it has the buttons of all the players for that step, so all the devices compute the same match.

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace v8::net {
    constexpr int kMaxPlayers = 4;
    constexpr uint16_t kDefaultPort = 27864;

    struct Pad {
        uint16_t buttons = 0;
        int8_t x = 0, y = 0;
        // The two bits that the N64 controller doesn't use carry the number of a combo, from 1 to 3.
        static constexpr uint16_t kCombos = 0x00C0;
        static constexpr int kComboShift = 6;
    };

    struct Config {
        bool host = false;
        std::string address;          // Of the host, for the ones that join
        uint16_t port = kDefaultPort;
        int players = 2;              // Decided by the host
        int delay = 2;                // Steps between pressing a button and using it. Decided by the host.
        std::string name;             // Of the local player
        bool room = false;            // The host waits for begin_match, and joining gives up if nobody answers
    };

    enum class State { Off, Searching, Joining, Waiting, Ready, Failed };
    // Return: already playing, but it keeps the place of this player.
    // OtherGame: that room plays the other one of the two games.
    enum class Reason { None, NoAnswer, Full, Playing, OtherVersion, Closed, Return, OtherGame };
    struct Room {
        std::string name, address;    // Name of the host
        int players = 0, limit = 0;
        Reason problem = Reason::None; // Why it isn't possible to join
        int game = 0;                 // 0: Vigilante 8. 1: 2nd Offense.
    };
    struct Player {
        int number;                   // From 0. The host is always 0.
        std::string name;
        bool local;
    };

    // "host:2", "host:2:3" (players and delay) or "join:192.168.1.5". Returns false if the text says nothing.
    bool parse(const std::string& text, Config& config);
    bool start(const Config& config);
    // The game counts the controllers when it starts, so all the players have to arrive before. 0: no limit.
    bool wait_ready(int seconds);
    void stop();

    // Looks for the rooms of the local network, of the two games, until stop is called.
    bool search(const std::string& name);
    std::vector<Room> rooms();
    State state();
    Reason reason();              // After State::Failed
    std::vector<Player> roster(); // The host and everybody that arrived
    bool begin_match();           // Only the host, with one more player at least and once everybody has the cars
    std::vector<std::string> local_addresses();
    // The same as the functions above in plain text for the launchers: a line for the state, then one for each player or room.
    std::string describe();

    bool active();        // There is a session, even if the others haven't arrived yet
    bool ready();         // All the players have arrived
    int players();
    int local_player();
    uint32_t seed();

    // Cars of the players. Before the match, everybody gets the ones of the others through the host.
    struct Item { uint64_t id = 0; uint32_t size = 0; };                       // id: fingerprint of its content
    struct Library {
        std::vector<Item> own;
        std::function<bool(uint64_t id)> has;                                  // It's here and can be used
        std::function<bool(uint64_t id, std::string& data)> read;
        std::function<bool(uint64_t id, const std::string& data)> add;         // Checks what has arrived. False: it isn't valid.
    };
    void set_library(Library library);       // Before start. Its functions are called from the thread of the network.
    std::vector<uint64_t> items();           // Once it's ready: the ones of the match, in the same order for everybody
    struct Sharing { int percent = 100, items = 0, refused = 0; };
    Sharing sharing();                       // The match can't begin until it reaches 100

    // The platform calls it each time it reads the local controller. Short presses are kept until they are used.
    void capture(uint16_t buttons, float x, float y);
    void capture_combo(int combo);

    // Sends the local buttons for a later step. Has to be called once for each step, in order.
    void push_local(uint32_t step);
    // True if the buttons of all the players are known for this step. A player that left or lost the signal counts as pressing
    // nothing. It goes on playing when it's back, after computing again everything that it missed.
    bool read(uint32_t step, Pad pads[kMaxPlayers]);
    // Compares the match with the other devices. Every device has to call it at the same steps.
    void check(uint32_t step, uint32_t fingerprint);
    void set_paused(int player); // Who opened the pause menu, or -1 when it's closed. Every device has to call it at the same steps.
    uint32_t different_step(); // Last check that wasn't the same. 0: none.
    // Steps from this one on that this device has to compute as fast as it can, because the match went on without it.
    uint32_t pending(uint32_t step);

    // The game can't go on for now, but the application is still here: it's in the background, for example.
    void set_suspended(bool suspended);

    // What happens in the match and what the players write, in the same order for everybody.
    struct Message {
        enum class Kind { Text, Left, Lost, Suspended, Back, Different, Paused } kind;
        int player;
        std::string text;
    };
    void say(const std::string& text);
    std::vector<Message> messages(size_t from);
    std::string player_name(int player);
    // While the match can't go on: 0 it can, 1 this device lost the signal, 2 the host is away, 3 catching up
    int trouble();
    // In plain text for the platforms: a line with the trouble, or -1 without a match, and one for each message from that one on.
    std::string describe_match(size_t from);
}

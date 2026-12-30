#pragma once
// The room of 2nd Offense in Windows. The launcher belongs to the first game, but the connection made in the room has to be the
// one that the match uses. So the program of the second game opens at the beginning, without a window, and keeps the room. The
// launcher tells it what to do through a pipe, and shows what it answers: the text of v8::net::describe.

#include <filesystem>
#include <string>
#include <vector>

#include "v8_net.h"

namespace v8::room {
    // In the launcher
    struct Seen {
        net::State state = net::State::Off;
        net::Reason reason = net::Reason::None;
        net::Sharing sharing;
        std::vector<net::Player> players;
        std::string text;
    };
    bool open(const std::filesystem::path& program, const std::wstring& options, const std::string& address, const std::string& name);
    bool is_open();
    const Seen& look();  // What it said last
    void begin();
    void close();        // Leaves the room, unless the match has already begun

    // In the second game. Returns false if there is no match in the end.
    bool serve();
}

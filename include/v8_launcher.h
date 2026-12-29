#pragma once
// Launcher of the Windows version, for the two games: play, matches of the local network and settings.

#include <filesystem>
#include <string>

namespace v8::launcher {
    struct Settings {
        bool spanish = true;
        bool widescreen = true;
        bool classic = false;   // Frame rate of the console
        int detail = 1;         // 0: 320 wide, 1: 640 wide, 2: 640 wide at twice the size
        int window = 0;         // Up to kFullscreen
        int display = 0;
        std::string name;       // In the matches of the local network
        std::string address;    // Last one that was typed
        std::filesystem::path rom[2];   // Of Vigilante 8 and of 2nd Offense
        bool second = false;    // The game that is chosen
    };
    constexpr int kWindowHeights[] = { 480, 720, 900 };
    constexpr int kFullscreen = 3;

    // Returns false if the user closed it. If they joined a match, v8::net is ready when it returns.
    // The settings are read from the folder and saved there again. What they have before is used when the file doesn't say it.
    // With both, 2nd Offense can be chosen; with second, it starts there.
    bool run(const std::filesystem::path& folder, bool both, bool second, Settings& settings);
}

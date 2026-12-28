#pragma once
// Launcher of the Windows version: play, matches of the local network and settings.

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
        std::filesystem::path rom;
    };
    constexpr int kWindowHeights[] = { 480, 720, 900 };
    constexpr int kFullscreen = 3;

    // Returns false if the user closed it. If they joined a match, v8::net is ready when it returns.
    // The settings are read from the folder and saved there again.
    bool run(const std::filesystem::path& folder, const std::filesystem::path& default_rom, Settings& settings);
}

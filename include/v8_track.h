#pragma once
// Tracks made by the users. For the game, each one is an original arena (the base) with another terrain and other objects: the sky,
// the music and the models come from the base. The format is explained in docs/PISTAS_PROPIAS.md.

#include "v8_car.h"

#include <memory>

namespace v8::track {
    constexpr int kSmallest = 32, kLargest = 384; // Cells of each side. A cell is 4 metres.
    constexpr int kSignWidth = 88, kSignHeight = 23; // Pixels of the photos in the menu of the game
    constexpr size_t kMaxMaterials = 8, kMaxThings = 200;

    // Names of the arenas of the game, as they are in its files
    constexpr const char* kBases[] = { "airgrave", "canynlnd", "casnocty", "dreamlnd", "hoovrdam", "oilfield", "sandfact", "scrtbase", "skiresrt", "vallyfrm", "wildwest" };

    // A thing to take can be there or not: the game always has some of them around, and chooses the places
    enum Kind { START, ENEMY, ANY, WEAPON, POWER, CANNON, ROCKET, MISSILE, MORTAR, MINES, SPECIAL, HEALTH, SHIELD, JAMMER, UPGRADE, KINDS };
    extern const char* const kKinds[KINDS];

    struct Ground { uint32_t color = 0; car::Image image; int grip = 0, drag = 0; }; // Color in the map of the ground, as 0xRRGGBB
    struct Thing { int kind = 0; float x = 0, y = 0, turn = 0; };                    // In cells of the map. turn: degrees, clockwise from the top of the map.
    struct Track {
        std::string id, name, place;
        int base = 0;
        int width = 0, height = 0;    // In corners of cells
        float edge = 12.0f;           // Metres of the wall around it
        int wall = -1;                // Its material. -1: the one that is next to it
        int weapons = 0, powers = 0;  // How many there are at the same time. 0: by its size
        std::vector<float> hills;     // Metres over the lowest point
        std::vector<uint8_t> ground;  // Material of each corner
        std::vector<Ground> grounds;
        std::vector<Thing> things;
        std::vector<std::array<uint8_t, 3>> sign; // Its photo in the menu: photo.png, or a view of the ground
    };

    // Returns an explanation if it can't be used.
    std::string read_track(car::Source& source, Track& track);
    // The file of the arena for the game, from the one of its base. Empty if it can't be done.
    std::string build(const Track& track, const std::string& base);
    // Its things and the ones that the game gets where the track doesn't say it
    std::vector<Thing> filled(const Track& track);
    // The sign with 256 colors, in the format of the console
    void sign_colors(const Track& track, std::vector<uint16_t>& palette, std::vector<uint8_t>& pixels);

    using Ready = std::shared_ptr<const Track>;
    void show(std::vector<Ready> list); // The menu of the game has these ones, in this order. v8_mods.cpp reads and shares them.
    const std::vector<Ready>& tracks();
    void choose(int track);             // For the next match. -1: one of the game. With V8_TRACK this never changes.
    const Track* chosen();              // Null for one of the game

    std::string unpack_file(const std::string& data); // As the game does with the ones that are compressed
}

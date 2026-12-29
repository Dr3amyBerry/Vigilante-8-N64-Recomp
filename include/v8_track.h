#pragma once
// Tracks made by the users. For the game, each one is an original arena (the base) with another terrain and other objects: the sky,
// the music and the models come from the base. The format is explained in docs/PISTAS_PROPIAS.md.

#include "v8_car.h"

#include <memory>

namespace v8::track {
    constexpr int kSmallest = 32, kLargest = 384; // Cells of each side. A cell is 4 metres.
    constexpr int kSignWidth = 88, kSignHeight = 23; // Pixels of the photos in the menu of the game
    constexpr int kLoadingWidth = 320, kLoadingHeight = 112; // Of the picture that is shown while an arena loads
    constexpr size_t kMaxMaterials = 8, kMaxThings = 200;
    // Of the models of its objects. The memory for an arena is the one of the console.
    constexpr size_t kMaxModels = 24, kMaxObjects = 150, kMaxObjectFaces = 2500, kMaxObjectPoints = 20000, kMaxObjectTiles = 96;
    // The zones and the models of a track that fit in the memory of the console. Measured: it stops working from 1.6 MB on.
    constexpr size_t kMemory = 1150 * 1024, kZoneMemory = 16400;

    // Names of the arenas of the game, as they are in its files
    constexpr const char* kBases[] = { "airgrave", "canynlnd", "casnocty", "dreamlnd", "hoovrdam", "oilfield", "sandfact", "scrtbase", "skiresrt", "vallyfrm", "wildwest" };

    // A thing to take can be there or not: the game always has some of them around, and chooses the places
    enum Kind { START, ENEMY, ANY, WEAPON, POWER, CANNON, ROCKET, MISSILE, MORTAR, MINES, SPECIAL, HEALTH, SHIELD, JAMMER, UPGRADE, KINDS };
    extern const char* const kKinds[KINDS];

    struct Ground { uint32_t color = 0; car::Image image; int grip = 0, drag = 0; }; // Color in the map of the ground, as 0xRRGGBB
    struct Thing { int kind = 0; float x = 0, y = 0, turn = 0; };                    // In cells of the map. turn: degrees, clockwise from the top of the map.
    // What a car crashes into: a box, or the space that is behind some planes. In metres, with the axes of the game (y goes down).
    struct Solid {
        car::Vec low, high;
        std::vector<std::pair<car::Vec, float>> planes; // A normal and how far it is
        bool has(car::Vec p) const;
    };
    struct Model {
        std::string file;
        float size = 1.0f;            // Metres of each unit of the file
        int life = 100;               // 0: nothing destroys it
        bool solid = true;
        std::vector<car::Drawn> faces; // In metres from the center of its floor
        std::vector<car::Tile> tiles;
        std::vector<Solid> solids;
        car::Vec low, high;
        bool drivable() const;        // Whether there's room on it for a car
    };
    struct Object { int model = 0; float x = 0, y = 0, turn = 0, up = 0; }; // In cells, as the things. up: metres from the ground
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
        std::vector<Model> models;
        std::vector<Object> objects;
        std::string scenery;          // The models as they are in the file of an arena
        std::vector<std::array<uint8_t, 3>> sign; // Its photo in the menu: photo.png, or a view of the track
        car::Image loading;           // loading.png. Empty: a view of the track
    };

    // Returns an explanation if it can't be used.
    std::string read_track(car::Source& source, Track& track);
    // The same for a model of its objects. It has to know its file, its size and if it's solid.
    std::string read_model(car::Source& source, Model& model);
    size_t memory_of(int width, int height); // What the ground takes from kMemory
    std::string write_models(const std::vector<Model>& models); // As the ones of an arena
    // The file of the arena for the game, from the one of its base. Empty if it can't be done.
    std::string build(const Track& track, const std::string& base);
    // Its things and the ones that the game gets where the track doesn't say it
    std::vector<Thing> filled(const Track& track);
    car::Image fit_picture(const car::Image& image, int width, int height); // Fills the new size: what is left over is cut.
    // What is seen while it loads, with its borders. 320 x 112
    car::Image loading_picture(const Track& track);
    // The sign with 256 colors, in the format of the console
    void sign_colors(const Track& track, std::vector<uint16_t>& palette, std::vector<uint8_t>& pixels);

    using Ready = std::shared_ptr<const Track>;
    void show(std::vector<Ready> list); // The menu of the game has these ones, in this order. v8_mods.cpp reads and shares them.
    const std::vector<Ready>& tracks();
    void choose(int track);             // For the next match. -1: one of the game. With V8_TRACK this never changes.
    const Track* chosen();              // Null for one of the game

    std::string unpack_file(const std::string& data); // As the game does with the ones that are compressed
}

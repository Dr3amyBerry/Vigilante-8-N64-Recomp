#pragma once
// Cars made by the users. For the game, each one is an original car (the base) with other pieces: what a car doesn't bring comes
// from its base. The files are read and checked here, and they only become a model of the game when a match needs it.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace v8::mods {
    struct Car {
        std::string id;               // Name of its folder
        std::string name;
        int base = 0;                 // Driver of the game that gives everything else
        int triangles = 0;            // Of the drawing, once it's cut in pieces of texture
        uint32_t color = 0;           // The most common one, as 0xRRGGBB
    };

    // Folder with cars/NAME/model.obj inside. Reads all of them again. Returns how many are valid.
    int load(const std::filesystem::path& folder);
    const std::vector<Car>& cars();
    int find(const std::string& id);  // -1: there isn't one

    // The car that a player will drive in the next match. -1: one of the game.
    void choose(int player, int car);
    int chosen(int player);

    // Makes the model of a car in the memory of the game, from the one of its base. 0 if it can't.
    uint32_t build_car(uint8_t* rdram, int car, int player, uint64_t model);
}

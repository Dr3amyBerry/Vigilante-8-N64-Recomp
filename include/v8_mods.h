#pragma once
// Cars made by the users. For the game, each one is an original car (the base) with other pieces: what a car doesn't bring comes
// from its base. The files are read and checked here, and they only become a model of the game when a match needs it.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace v8::mods {
    // How a car drives. From 1 to 20, as the bars of the menu, and never beyond the cars of the game. DRIVE has its own values.
    enum Trait { SPEED, ARMOR, ACCELERATION, STEERING, WEIGHT, SUSPENSION, DRIVE, TRAITS };
    enum { FRONT_DRIVE = 1, REAR_DRIVE, ALL_DRIVE };

    struct Car {
        std::string id;               // Name of its folder
        std::string name;
        std::string driver;           // Empty: the one of the base
        int base = 0;                 // Driver of the game that gives everything else
        int special = 0;              // Drivers of the game whose special weapon, engine and voice it has
        int engine = 0, voice = 0;
        bool sounds[3] = {};          // Its own ones, by Sound
        bool script = false;          // A special weapon with its own special.lua
        bool gun = false, shot = false; // With their own shape
        int triangles = 0;            // Of the drawing, once it's cut in pieces of texture
        uint32_t color = 0;           // The most common one, as 0xRRGGBB
        int traits[TRAITS] = {};      // 0: the one of the base
    };

    // Folder with NAME/model.obj inside. Reads all of them again. Returns how many are valid.
    // cache: where the ones that other players share are kept.
    int load(const std::filesystem::path& folder, const std::filesystem::path& cache);
    const std::vector<Car>& cars();
    // To share them in a room. Each car is a package, known by the fingerprint of its content. Any thread can call these ones.
    struct Shared { uint64_t mark; uint32_t size; };
    std::vector<Shared> shared();                                 // The ones of this device
    bool has(uint64_t mark);                                      // It can be used, because it's from here or arrived before
    bool package(uint64_t mark, std::string& data);
    bool receive(uint64_t mark, const std::string& data);         // Checks it as if it came from an enemy. False: refused.
    void use(const std::vector<uint64_t>& list);                  // The selector has these ones and no others, in this order
    // Reads the cars and gives them to the network. Before opening a room.
    void offer(const std::filesystem::path& folder, const std::filesystem::path& cache);

    const std::string& script(int car); // The text of its special.lua, or empty
    int find(const std::string& id);  // -1: there isn't one

    // The car that a player will drive in the next match. -1: one of the game. With V8_CAR this never changes.
    void choose(int player, int car);
    int chosen(int player);

    // Makes the model of a car in the memory of the game, from the one of its base. 0 if it can't.
    // place: which of the four places for cars above the memory of the game.
    uint32_t build_car(uint8_t* rdram, int car, int place, uint64_t model);

    // The data of the car (36 bytes, the ones of its base) with its own traits. Returns the address to use.
    uint32_t build_data(uint8_t* rdram, int car, int place, uint64_t data);

    // Piece of the model of build_car with the own shape of its shots, or -1
    int shot_piece(int place);

    enum Sound { ENGINE, VOICE, SHOT };
    // Writes the own sounds of a car in the memory of the game, as one more bank. place: which of the four.
    void build_sounds(uint8_t* rdram, int car, int place);
    // Address of the bank of a place. The number of each sound in it is its Sound.
    uint32_t sound_bank(int place);

    // Draws the photo of the car over one that the game has just read. The game keeps the size.
    void paint_photo(uint8_t* rdram, int car, uint64_t image);
}

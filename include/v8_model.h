#pragma once
// Models in the format of the game, made from the triangles of a file. The cars use them in memory (v8_mods.cpp) and the objects of
// the tracks inside the file of the arena (v8_objects.cpp).

#include "v8_car.h"

namespace v8::model {
    struct Builder {
        std::vector<uint8_t> bytes;
        uint32_t address;
        explicit Builder(uint32_t address) : address(address) {}
        uint32_t here() const { return address + uint32_t(bytes.size()); }
        void half(int value) { bytes.push_back(uint8_t(value >> 8)); bytes.push_back(uint8_t(value)); }
        void word(uint32_t value) { half(int(value >> 16)); half(int(value & 0xFFFF)); }
        void align() { while (bytes.size() % 16 != 0) bytes.push_back(0); }
        void set(uint32_t at, uint32_t value) { for (int i = 0; i < 4; i++) bytes[at - address + i] = uint8_t(value >> (24 - i * 8)); }
    };

    // A model with its list for the graphics chip, and copies of it that only change the colors. Returns their addresses.
    // pixels: the address of each tile. Each entry of colors has the ones of all the tiles. scenery: for the file of an arena.
    std::vector<uint32_t> build_model(Builder& out, const std::vector<car::Drawn>& faces, const std::vector<uint32_t>& pixels, const std::vector<std::vector<uint32_t>>& colors, float scale, car::Vec move, bool scenery = false);
}

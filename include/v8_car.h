#pragma once
// What is inside a car made by a user: its files, the model that they have and how it's placed over its base. The game (v8_mods)
// and the editor of the launcher (v8_editor) share this, so that what is seen in the editor is what comes out in a match.

#include "v8_mods.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace v8::car {
    // A file that comes from another person can't make the game use too much memory or time.
    constexpr size_t kMaxFile = 16 * 1024 * 1024;
    constexpr size_t kMaxDrawn = 8000, kMaxTiles = 96;
    constexpr size_t kMaxGun = 1500, kMaxShot = 400; // There can be 48 shots of each player
    // Measured in a TECNO phone, in the slowest arena: 16000 triangles in sight don't change its 60 FPS, and 32000 take 3 of them.
    constexpr int kTile = 64;         // Pixels of each side. With 16 colors, it fills the texture memory of the console.
    constexpr size_t kMaxFiles = 160, kMaxName = 64;
    constexpr size_t kMaxPackage = 16 * 1024 * 1024; // All the files of a car

    struct Vec { float x = 0, y = 0, z = 0; };
    inline Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vec operator*(Vec a, float k) { return { a.x * k, a.y * k, a.z * k }; }
    inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline Vec unit(Vec a) { const float n = std::sqrt(dot(a, a)); return n > 1e-12f ? a * (1.0f / n) : Vec{ 0, -1, 0 }; }
    inline Vec lowest(Vec a, Vec b) { return { std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z) }; }
    inline Vec highest(Vec a, Vec b) { return { std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z) }; }

    struct Corner { Vec p, n; float u = 0, v = 0; };
    struct Material { std::string name, image; float color[3] = { 0.7f, 0.7f, 0.7f }; bool tint = false; }; // tint: the color also covers the image

    // A model as it is in its file
    struct Face { std::array<Corner, 3> c; int material = 0, part = 0; std::array<int, 3> point = {}; bool normals = true; };
    struct Part { std::string object, material; }; // Names in the file
    struct Model {
        std::vector<Face> faces;
        std::vector<Material> materials;
        std::vector<Part> parts;
        size_t points = 0;
    };

    // The same one, ready for the console
    struct Tile { uint16_t colors[16] = {}; uint8_t pixels[kTile * kTile / 2] = {}; };
    struct Drawn { std::array<Corner, 3> c; int tile = 0; }; // u and v in pixels of its tile
    struct Picture { int first = -1, across = 1, down = 1; }; // Its tiles
    struct Shape {
        std::vector<Drawn> faces;
        std::vector<Drawn> gun, shot; // Of a special weapon with a script: what the car carries and what it shoots
        Vec gun_at, shot_at;          // Their centers
        std::vector<Tile> tiles;
        Vec low, high;                // Of the body, with the axes of the game and the size of the file
        bool wheels = false;
        Vec wheel[4];                 // Front left, front right, back left, back right
        float scale = 1.0f;
        Vec move, weapons, special;   // How far the user moves the body, the weapons and the special one, in lengths of the base
    };
    struct Photo { int width = 0, height = 0; std::vector<uint8_t> pixels, alpha; }; // RGB. The second one is empty if nothing is transparent.
    struct Wave { std::vector<int16_t> samples; int rate = 0; };
    // The game's own ones are 0.5 to 2 seconds at 8000 or 11025 Hz. All the ones of a car have to fit in its place.
    constexpr uint32_t kSoundsSize = 0x58000, kSoundsStart = 0x200;
    struct Loaded { mods::Car info; Shape shape; Photo photo; Wave sounds[3]; std::string script; };

    constexpr const char* kBases[] = { "chassey", "clyde", "sheila", "torque", "dave", "convoy", "loki", "houston", "boogie", "beezwax", "molo", "sid" };
    constexpr int kBaseCount = 12;
    // The drivers of 2nd Offense, by the number that the game gives them. Two can't be a base: a motorbike and a car with three wheels.
    constexpr const char* kSecondBases[] = { "sheila", "torque", "trio", "houston", "convoy", "dave", "dallas", "nina", "molo", "clyde", "obake", "boogie", "bobo", "garbage", "chase", "chassey", "padre", "dusty" };
    constexpr int kSecondCount = 18;
    constexpr bool second_base(int driver) { return driver != 2 && driver != 10; }
    constexpr int kSecondOf[kBaseCount] = { 15, 9, 0, 1, 5, 4, 7, 3, 11, 17, 8, 6 }; // For each base of the first game, if the car doesn't say another one

    // Of the traits (v8_mods.h): their names in car.json and the ones that each base has
    constexpr const char* kTraits[mods::TRAITS] = { "speed", "armor", "acceleration", "steering", "weight", "suspension", "drive" };
    constexpr const char* kDrives[] = { "", "front", "rear", "all" };
    constexpr int kMostTrait = 20;
    extern const uint8_t kUsual[kBaseCount][mods::TRAITS], kSecondUsual[kSecondCount][mods::TRAITS];
    inline int trait_of(const mods::Car& car, int trait) { return car.traits[trait] != 0 ? car.traits[trait] : (car.in_second ? kSecondUsual : kUsual)[car.base][trait]; }

    std::string lower(std::string text);
    bool plain_name(const std::string& name); // Without anything that means something else for a system of files
    bool file_name(const std::string& name);  // One of the files that a car can have
    bool is_wheel(const std::string& name);
    enum Use { BODY_USE, WHEEL_USE, GUN_USE, SHOT_USE };
    Use use_of(const Part& part);             // By the names that it has in the file
    uint64_t fingerprint(const std::string& data);
    bool read_whole(const std::filesystem::path& path, size_t limit, std::string& data);

    using Files = std::map<std::string, std::string>;
    using Reader = std::function<bool(const std::string& name, std::string& data)>;

    // Where the files of a car are read from: its folder, or files that are already in memory.
    struct Source {
        std::filesystem::path folder;
        const Files* files = nullptr;
        Files used;
        std::map<std::string, std::vector<Tile>>* ready = nullptr; // Images that have already been converted, by content
        bool read(const std::string& wanted, std::string& data);
    };

    // These return an explanation if it can't be done.
    std::string read_obj(const Reader& read, const std::string& name, size_t max_points, size_t max_faces, Model& model);
    std::string read_car(Source& source, Loaded& car);

    std::string shorten_sound(std::string& data, int kind); // Leaves a small WAV file with what will be heard. kind: mods::Sound

    // Any format that people use: .obj, .glb, .gltf and .fbx. The result has the axes of the .obj files of Blender: Y up and -Z forward.
    // find: gives the other files that it asks for. images: the ones that its materials name.
    std::string import_model(const std::string& name, const std::string& data, const Reader& find, Model& model, Files& images);
    std::string open_zip(const std::string& data, Files& files);  // Without their folders
    std::string make_zip(const Files& files);

    void add_normals(Model& model);   // To the faces that don't have them
    // Each face can only use one tile, so the ones that go over several are cut by their edges. False: too many.
    bool add_face(const Face& face, const Picture& picture, std::vector<Drawn>& drawn);
    int tiles_for(int size);          // Tiles for one side of an image
    // clear: the transparent parts of the images are holes
    std::vector<Picture> add_pictures(Source& source, const std::vector<Material>& materials, const std::string& common, std::vector<Face>& faces, std::vector<Tile>& tiles, bool clear);

    struct Image { int width = 0, height = 0; std::vector<uint8_t> pixels, alpha; }; // RGB. alpha: only if the file has it
    bool read_image(const std::string& data, Image& image);
    // The average of what a new pixel covers in the original image
    std::array<uint8_t, 3> average(const uint8_t* image, int width, int height, int x0, int y0, int x1, int y1);

    // The car that gives everything else. Same axes as the game: x to the right, y down and z forward.
    enum { MOUNTS = 7 };              // Six for the weapons (8010 to 8015) and the one of the special (801F)
    struct Base { Vec low, high; Vec wheel[4]; Vec mount[MOUNTS]; float radius[2] = {}, width[2] = {}; };
    extern const Base kMeasures[kBaseCount], kSecondMeasures[kSecondCount]; // Of the models of a match. Radius and half width of the front and back wheels.
    inline const Base& measures(const mods::Car& car) { return (car.in_second ? kSecondMeasures : kMeasures)[car.base]; }

    struct Placement { float scale = 1.0f; Vec body; Vec wheel[4]; Vec mount[MOUNTS]; };
    Placement place(const Shape& shape, const Base& base);

    // The engine of a car. An axle only pushes as much as the weight on it allows, and then its wheels spin. Pushing takes weight
    // from the front axle to the back one. Measured in a match, for 11 of the 12 bases.
    struct Engine {
        int each = 0;                 // Of the wheels that it moves
        int push = 0;                 // What gets to the ground
        bool spins = false;
    };
    Engine engine_of(const mods::Car& car, const Placement& placed);
}

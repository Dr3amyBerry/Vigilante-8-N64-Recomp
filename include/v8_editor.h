#pragma once
// Editor of the cars of the user, for the launchers. It says which rows it has and draws the car; each launcher only shows them, so
// that Windows and Android have the same one. Every change makes the files of the car again and reads them like the game does.
// After tracks(true), all the functions are for the tracks: v8_track_editor.cpp.
// Everything can be called from any thread.

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace v8::editor {
    enum Section { PLACE, WHEELS, WEAPONS, PHYSICS, POLYGONS, PARTS, DATA, SOUND, SECTIONS };
    enum Can { PRESS = 1, STEP = 2, SLIDE = 4, TYPE = 8, OPEN = 16, HEAR = 32 };

    struct Row {
        int id = 0;
        Section section = PLACE;
        int can = 0;                  // What can be done with it, from Can
        std::string name, value;      // UTF-8
        float at = 0.0f;              // Of the bar, from 0 to 1
    };
    struct Entry { std::string id, name; };

    enum Moment { BEGIN, MOVE, END, HOVER };
    constexpr int kUndo = 12;         // The row that undoes, in the sections of a track
    constexpr int kObject = 60;       // The one that adds a model to a track: its file is like the ones of import

    void language(bool spanish);
    void tracks(bool yes);
    int sections();                   // From 0 to this one. The names of Section are the ones of a car.
    std::string section_name(Section section);
    std::vector<Entry> list(const std::filesystem::path& cars);

    // These return an explanation for the user if it can't be done.
    std::string open(const std::filesystem::path& cars, const std::string& id);
    // A model of another program, or a .zip with it. find: gives the other files that the model needs, by name.
    using Finder = std::function<bool(const std::string& name, std::string& data)>;
    std::string import(const std::filesystem::path& cars, const std::string& name, const std::string& data, const Finder& find);
    std::string create(const std::filesystem::path& tracks); // A new one, flat. Only for the tracks.
    std::string save();
    std::string remove(const std::filesystem::path& cars, const std::string& id);
    void close();
    bool changed();                   // There is something that isn't saved

    std::string title();              // Name of the car
    std::string note();               // Triangles, or why the car can't be used
    std::vector<Row> rows(Section section);
    std::string press(int row);
    std::string step(int row, int amount);
    std::string slide(int row, float at);
    std::string type(int row, const std::string& text);
    std::string file(int row, const std::string& name, const std::string& data, const Finder& find = {}); // find: as in import
    // The sound as the match will have it. 16 bits, one channel.
    bool sound(int row, std::vector<int16_t>& samples, int& rate);

    // The view. Pixels are 0xAARRGGBB, with the first row at the top.
    void draw(uint32_t* pixels, int width, int height, Section section);
    void turn(float across, float down); // In parts of the view
    void zoom(float times);
    // Only for the tracks. paint: what the pointer does in that place of the view, from 0 to 1. shape: width / height. False if it's
    // not for the ground, so the view can turn.
    void pan(float across, float down);
    bool paint(float x, float y, float shape, Section section, Moment moment);

    // For the launcher of Android: all of it in a text. The first line has the title, the note and if there are changes. Each of the
    // others, a row: id, what it can do, position of the bar, name and value, with tabs between them.
    std::string describe(Section section);
}

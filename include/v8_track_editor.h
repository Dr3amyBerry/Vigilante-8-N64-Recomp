#pragma once
// Editor of the tracks of the user. v8_editor.cpp passes everything to it while a track is open, so its functions are the same ones.

#include "v8_editor.h"

namespace v8::track_editor {
    using editor::Entry, editor::Finder, editor::Row;

    int sections();
    std::string section_name(int section);
    std::vector<Entry> list(const std::filesystem::path& tracks);

    std::string open(const std::filesystem::path& tracks, const std::string& id);
    std::string create(const std::filesystem::path& tracks);
    // The ground from a model of another program, from an image with its heights, or a .zip with a track
    std::string import(const std::filesystem::path& tracks, const std::string& name, const std::string& data, const Finder& find);
    std::string save();
    std::string remove(const std::filesystem::path& tracks, const std::string& id);
    void close();
    bool changed();

    std::string title();
    std::string note();
    std::vector<Row> rows(int section);
    std::string press(int row);
    std::string step(int row, int amount);
    std::string slide(int row, float at);
    std::string type(int row, const std::string& text);
    std::string file(int row, const std::string& name, const std::string& data, const Finder& find);

    void draw(uint32_t* pixels, int width, int height, int section);
    void turn(float across, float down);
    void zoom(float times);
    void pan(float across, float down);
    bool paint(float x, float y, float shape, int section, int moment);
}

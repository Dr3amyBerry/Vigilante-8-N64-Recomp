// Turns any model that people find into an object for a track: with as many triangles and images as the console can have, and in metres.

#include "v8_editor_tools.h"
#include "v8_track.h"

#include <cstdio>
#include <unordered_map>

namespace v8::editor::tools {
    constexpr size_t kGoodFaces = 1000;   // There are up to 150 objects, and all the ones that are in sight are drawn.
    constexpr int kMostTiles = 12;

    static bool crash_only(const std::string& object) { const std::string name = lower(object).substr(0, 3); return name == "col" || name == "ucx"; }

    std::string make_object(const std::string& file, const std::string& data, const Reader& find, const std::string& name, Files& files, float& size) {
        Files inside;
        std::string first = file;
        if (data.compare(0, 4, "PK\3\4") == 0) {
            if (const std::string problem = open_zip(data, inside); !problem.empty()) return problem;
            if ((first = main_file(inside)).empty()) return "the .zip has nothing that can be read";
        }
        Model model;
        Files images;
        if (const std::string problem = import_model(first, inside.empty() ? data : inside[first], inside.empty() ? find : finder(inside), model, images); !problem.empty()) return problem;
        if (model.faces.empty()) return "the model has no faces";
        Vec low{ 1e30f, 1e30f, 1e30f }, high = low * -1.0f;
        for (const Face& face : model.faces) for (const Corner& c : face.c) { low = lowest(low, c.p); high = highest(high, c.p); }
        const Vec all = high - low;
        const float largest = std::max({ all.x, all.y, all.z });
        if (!(largest > 1e-9f) || !std::isfinite(largest)) return "the model is flat";
        // In metres, if it makes sense: a lot of programs write centimetres or inches.
        size = largest >= 0.5f && largest <= 150.0f ? 1.0f : largest >= 50.0f && largest <= 15000.0f ? 0.01f : 10.0f / largest;

        // The images. The ones that cover less lose size until all of them fit.
        std::vector<Material> skins = model.materials;
        std::vector<float> area(skins.size());
        for (const Face& face : model.faces) {
            const Vec wide = cross(face.c[1].p - face.c[0].p, face.c[2].p - face.c[0].p);
            area[face.material] += std::sqrt(dot(wide, wide)) + 1e-9f;
        }
        struct Skin { Image image; float area = 0; int width = 0, height = 0; std::string file; };
        std::map<std::string, Skin> pictures; // With the same image and the same color, the same one
        const auto key = [](const Material& m) { return m.image + (m.tint ? "|" + std::to_string(int(m.color[0] * 32)) + "," + std::to_string(int(m.color[1] * 32)) + "," + std::to_string(int(m.color[2] * 32)) : ""); };
        for (size_t i = 0; i < skins.size(); i++) {
            Material& m = skins[i];
            const auto found = images.find(m.image);
            if (m.image.empty() || area[i] <= 0.0f || found == images.end()) { m.image.clear(); continue; }
            Skin& skin = pictures[key(m)];
            skin.area += area[i];
            if (skin.width != 0) continue;
            if (!read_image(found->second, skin.image)) { pictures.erase(key(m)); m.image.clear(); continue; }
            if (m.tint) for (size_t p = 0; p < skin.image.pixels.size(); p++) skin.image.pixels[p] = uint8_t(skin.image.pixels[p] * std::clamp(m.color[p % 3], 0.0f, 1.0f) + 0.5f);
            skin.width = std::min(tiles_for(skin.image.width), 2) * kTile;
            skin.height = std::min(tiles_for(skin.image.height), 2) * kTile;
        }
        while (true) {
            int total = 1; // For the plain colors
            Skin* worst = nullptr;
            const auto tiles = [](const Skin& s) { return s.width / kTile * (s.height / kTile); };
            for (auto& [mark, skin] : pictures) {
                total += tiles(skin);
                if (tiles(skin) > 1 && (worst == nullptr || skin.area / tiles(skin) < worst->area / tiles(*worst))) worst = &skin;
            }
            if (total <= kMostTiles || worst == nullptr) break;
            (worst->width >= worst->height ? worst->width : worst->height) /= 2;
        }
        // If there are too many even so, the smallest ones become a plain color.
        while (pictures.size() >= size_t(kMostTiles)) {
            const auto worst = std::min_element(pictures.begin(), pictures.end(), [](const auto& a, const auto& b) { return a.second.area < b.second.area; });
            const Image& image = worst->second.image;
            const auto c = average(image.pixels.data(), image.width, image.height, 0, 0, image.width, image.height);
            for (Material& m : skins) if (!m.image.empty() && key(m) == worst->first) { m.image.clear(); for (int k = 0; k < 3; k++) m.color[k] = c[k] / 255.0f; }
            pictures.erase(worst);
        }
        int number = 0;
        for (auto& [mark, skin] : pictures) {
            const int width = std::min(skin.width, skin.image.width), height = std::min(skin.height, skin.image.height);
            std::vector<uint8_t> pixels = smaller(skin.image, width, height);
            if (std::any_of(skin.image.alpha.begin(), skin.image.alpha.end(), [](uint8_t a) { return a < 128; })) {
                std::vector<uint8_t> clear;
                for (int y = 0; y < height; y++) for (int x = 0; x < width; x++) {
                    // The color of what isn't seen would get into the edges.
                    const int x0 = x * skin.image.width / width, x1 = std::max(x0 + 1, (x + 1) * skin.image.width / width), y0 = y * skin.image.height / height, y1 = std::max(y0 + 1, (y + 1) * skin.image.height / height);
                    uint32_t sum[3] = {}, seen = 0, count = 0;
                    for (int b = y0; b < y1; b++) for (int a = x0; a < x1; a++) {
                        const size_t at = size_t(b) * skin.image.width + a;
                        count++;
                        if (skin.image.alpha[at] < 128) continue;
                        seen++;
                        for (int c = 0; c < 3; c++) sum[c] += skin.image.pixels[at * 3 + c];
                    }
                    for (int c = 0; c < 3; c++) clear.push_back(uint8_t(seen > 0 ? sum[c] / seen : pixels[(size_t(y) * width + x) * 3 + c]));
                    clear.push_back(seen * 2 >= count ? 255 : 0);
                }
                pixels.swap(clear);
            }
            skin.file = name + "_" + std::to_string(++number) + ".png";
            files[skin.file] = png(pixels, width, height);
        }
        for (Material& m : skins) if (!m.image.empty()) m.image = pictures[key(m)].file;

        // Each object of the file stays apart, as the shapes that the cars crash into come from them.
        std::map<std::string, std::vector<Face>> objects, crashes;
        for (Face& face : model.faces) {
            const std::string& object = model.parts.empty() ? std::string() : model.parts[face.part].object;
            // Without an image there are no edges of it to keep.
            if (skins[face.material].image.empty()) for (Corner& c : face.c) c.u = c.v = 0.0f;
            (crash_only(object) ? crashes : objects)[object].push_back(face);
        }
        if (objects.empty()) return "the model has no faces";
        if (objects.size() > 8) {
            std::vector<Face> together;
            for (auto& [object, faces] : objects) together.insert(together.end(), faces.begin(), faces.end());
            objects.clear();
            objects["all"] = std::move(together);
        }
        const auto count_drawn = [&](const std::vector<Face>& faces) {
            std::vector<Drawn> drawn;
            size_t plain = 0;
            for (const Face& face : faces) {
                const Material& m = skins[face.material];
                if (m.image.empty()) { plain++; continue; }
                const Skin& skin = pictures.at(key(model.materials[face.material]));
                if (!add_face(face, { 0, tiles_for(skin.width), tiles_for(skin.height) }, drawn)) return size_t(1000000);
            }
            return plain + drawn.size();
        };
        const auto total = [&] { size_t sum = 0; for (const auto& [object, faces] : objects) sum += faces.size() > 200000 ? 1000000 : count_drawn(faces); return sum; };
        size_t drawn = total(), before = 0;
        for (const auto& [object, faces] : objects) before += faces.size();
        if (drawn > kGoodFaces) {
            if (before > 4000) for (auto& [object, faces] : objects) faces = outside(faces, 2);
            const auto original = objects;
            size_t left = 0;
            for (const auto& [object, faces] : original) left += faces.size();
            float part = std::min(1.0f, float(kGoodFaces) / float(left));
            std::map<std::string, unsigned int> ways;
            for (int turn = 0; turn < 6; turn++) {
                for (auto& [object, faces] : objects) {
                    const std::vector<Face>& from = original.at(object);
                    const auto way = ways.try_emplace(object, kAnyWay).first;
                    faces = from.size() <= 12 ? from : reduce(from, std::max<size_t>(size_t(from.size() * part), 8), way->second);
                }
                drawn = total();
                if (drawn <= kGoodFaces) break;
                part *= std::clamp(float(kGoodFaces) / float(drawn), 0.3f, 0.9f);
            }
            if (drawn > v8::track::kMaxObjectFaces) return "too many triangles once the textures are cut";
        }

        std::string obj = "# Vigilante 8 Recomp\nmtllib " + name + ".mtl\n", mtl, faces_text;
        char line[160];
        std::unordered_map<std::string, int> known[3];
        std::string values[3];
        const auto put = [&](int kind) {
            const auto [it, is_new] = known[kind].emplace(line, int(known[kind].size()) + 1);
            if (is_new) values[kind] += line;
            return it->second;
        };
        // Around its center and with numbers of a normal size, whatever the units of the file are
        const Vec center{ (low.x + high.x) / 2, low.y, (low.z + high.z) / 2 };
        std::vector<bool> written(skins.size());
        int each = 0;
        for (const auto* list : { &objects, &crashes }) for (const auto& [object, faces] : *list) {
            if (list == &crashes && faces.size() > 500) continue;
            faces_text += std::string("o ") + (list == &crashes ? "col_" : "part_") + std::to_string(++each) + "\n";
            for (size_t m = 0; m < skins.size(); m++) {
                bool started = false;
                for (const Face& face : faces) {
                    if (face.material != int(m)) continue;
                    if (!started) {
                        started = true;
                        const std::string own = "m" + std::to_string(m);
                        std::snprintf(line, sizeof(line), "newmtl %s\nKd %.4f %.4f %.4f\n", own.c_str(), skins[m].color[0], skins[m].color[1], skins[m].color[2]);
                        if (!written[m]) mtl += line + (skins[m].image.empty() ? std::string() : "map_Kd " + skins[m].image + "\n");
                        written[m] = true;
                        faces_text += "usemtl " + own + "\n";
                    }
                    faces_text += "f";
                    for (const Corner& c : face.c) {
                        const Vec p = (c.p - center) * size;
                        std::snprintf(line, sizeof(line), "v %.4f %.4f %.4f\n", p.x, p.y, p.z);
                        const int point = put(0);
                        std::snprintf(line, sizeof(line), "vt %.5f %.5f\n", std::isfinite(c.u) ? c.u : 0.0f, std::isfinite(c.v) ? c.v : 0.0f);
                        const int place = put(1);
                        std::snprintf(line, sizeof(line), "vn %.3f %.3f %.3f\n", c.n.x, c.n.y, c.n.z);
                        faces_text += " " + std::to_string(point) + "/" + std::to_string(place) + "/" + std::to_string(put(2));
                    }
                    faces_text += "\n";
                }
            }
        }
        files[name + ".obj"] = obj + values[0] + values[1] + values[2] + faces_text;
        files[name + ".mtl"] = mtl;
        size = 1.0f; // They are already in metres
        return {};
    }
}

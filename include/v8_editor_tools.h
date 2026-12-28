#pragma once
// What the editors of the cars and of the tracks share.

#include "v8_car.h"
#include "v8_editor.h"

#include <algorithm>
#include <cmath>

namespace v8::editor::tools {
    using namespace v8::car;

    void speak(bool spanish);
    bool spanish();
    std::string label(const char* es, const char* en);
    std::string explain(const std::string& problem);    // The readers explain themselves in English, for their log.
    std::string plain_text(const std::string& text);    // With the letters that the game has
    std::string png(const std::vector<uint8_t>& pixels, int width, int height); // RGB, or RGBA if there are four values for each one
    std::vector<uint8_t> smaller(const Image& image, int width, int height);
    Reader finder(const Files& files);
    std::string main_file(const Files& files);          // The model that a .zip or a folder has
    std::filesystem::path path_of(const std::filesystem::path& folder, const std::string& name);
    std::string write_files(const std::filesystem::path& folder, const Files& files);
    // A name that nobody has in that folder
    std::string new_folder(const std::filesystem::path& parent, const std::string& title, const std::string& usual);

    // Fewer triangles for a model. way: the options that were the best ones for it. Trying all of them again takes four times longer.
    constexpr unsigned int kAnyWay = ~0u;
    std::vector<Face> reduce(const std::vector<Face>& faces, size_t triangles, unsigned int& way);
    // Only what can be seen from outside. sides: 0, the front of the faces; 1, their back; 2, both.
    std::vector<Face> outside(const std::vector<Face>& faces, int sides);
    // The files of an object for a track, from any model: name.obj, name.mtl and its images. size: metres of each of its units
    std::string make_object(const std::string& file, const std::string& data, const Reader& find, const std::string& name, Files& files, float& size);

    // Draws triangles in memory, with a camera that looks at a center.
    struct Canvas {
        uint32_t* pixels;
        int width, height;
        std::vector<float> depth;     // 1 / distance
        Vec axis[3], center;
        float focus, distance;

        struct Seen { float x, y, w; };
        bool project(Vec p, Seen& s) const {
            const Vec q = p - center;
            const float z = dot(q, axis[2]) + distance;
            if (z < distance * 0.05f) return false;
            s = { width * 0.5f + dot(q, axis[0]) * focus / z, height * 0.5f + dot(q, axis[1]) * focus / z, 1.0f / z };
            return true;
        }

        // color(a, b, c) gets how much there is of each corner.
        template <typename F> void triangle(const Vec (&p)[3], bool both, F color) {
            Seen s[3];
            for (int i = 0; i < 3; i++) if (!project(p[i], s[i])) return;
            raster(s, both, color);
        }

        template <typename F> void raster(const Seen (&s)[3], bool both, F color) {
            each(s, both, [&](float a, float b, float c, uint32_t& pixel) { pixel = color(a, b, c); return true; });
        }
        // Both sides, and color(a, b, c, pixel) returns false where there's nothing.
        template <typename F> void holes(const Seen (&s)[3], F color) { each(s, true, color); }

        template <typename F> void each(const Seen (&s)[3], bool both, F color) {
            const float area = (s[1].x - s[0].x) * (s[2].y - s[0].y) - (s[2].x - s[0].x) * (s[1].y - s[0].y);
            if (!(std::abs(area) > 1e-6f) || (area > 0.0f && !both)) return; // Seen from behind, as in the game
            const int x0 = std::max(0, int(std::floor(std::min({ s[0].x, s[1].x, s[2].x })))), x1 = std::min(width - 1, int(std::ceil(std::max({ s[0].x, s[1].x, s[2].x }))));
            const int y0 = std::max(0, int(std::floor(std::min({ s[0].y, s[1].y, s[2].y })))), y1 = std::min(height - 1, int(std::ceil(std::max({ s[0].y, s[1].y, s[2].y }))));
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                const float px = float(x) + 0.5f, py = float(y) + 0.5f;
                float b = ((px - s[0].x) * (s[2].y - s[0].y) - (s[2].x - s[0].x) * (py - s[0].y)) / area, c = ((s[1].x - s[0].x) * (py - s[0].y) - (px - s[0].x) * (s[1].y - s[0].y)) / area;
                float a = 1.0f - b - c;
                if (a < 0.0f || b < 0.0f || c < 0.0f) continue;
                a *= s[0].w; b *= s[1].w; c *= s[2].w;
                const float near = a + b + c;
                float& before = depth[size_t(y) * width + x];
                if (near <= before) continue;
                if (color(a / near, b / near, c / near, pixels[size_t(y) * width + x])) before = near;
            }
        }

        void flat(Vec a, Vec b, Vec c, Vec color, Vec light) {
            const float shade = 0.55f + 0.45f * std::abs(dot(unit(cross(b - a, c - a)), light));
            const uint32_t value = paint(color * shade);
            triangle({ a, b, c }, true, [&](float, float, float) { return value; });
        }

        static uint32_t paint(Vec c) {
            const auto part = [](float v) { return uint32_t(std::clamp(v, 0.0f, 255.0f)); };
            return 0xFF000000 | part(c.x) << 16 | part(c.y) << 8 | part(c.z);
        }
    };

    inline void draw_box(Canvas& canvas, Vec center, Vec half, Vec color, Vec light) {
        Vec p[8];
        for (int i = 0; i < 8; i++) p[i] = center + Vec{ i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z };
        for (const auto& f : { std::array{ 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } }) {
            canvas.flat(p[f[0]], p[f[1]], p[f[2]], color, light);
            canvas.flat(p[f[0]], p[f[2]], p[f[3]], color, light);
        }
    }
}

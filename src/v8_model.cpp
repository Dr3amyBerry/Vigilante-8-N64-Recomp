// Writes the models of the game: points, lists for the graphics chip and their header. Explained in docs/COCHES_PROPIOS.md.

#include "v8_model.h"

#include <cstring>

namespace v8::model {
    using namespace v8::car;

    struct Point {
        int16_t p[3], t[2];
        int8_t n[3];
        bool operator==(const Point& o) const { return std::memcmp(p, o.p, sizeof(p)) == 0 && std::memcmp(t, o.t, sizeof(t)) == 0 && std::memcmp(n, o.n, sizeof(n)) == 0; }
    };

    std::vector<uint32_t> build_model(Builder& out, const std::vector<Drawn>& faces, const std::vector<uint32_t>& pixels, const std::vector<std::vector<uint32_t>>& colors, float scale, Vec move, bool scenery) {
        struct Command { uint32_t a, b; int tile = -1; };
        std::vector<Command> list = { { 0xE7000000, 0 }, { 0xE200001C, 0x00553078 }, { 0xE3000A01, 0 }, { 0xD9FBFFFF, 0 }, { 0xD9FFFFFF, 0x00020400 }, { 0xFC127E24, 0xFFFFF3F9 }, { 0xD7000002, 0xFFFFFFFF } };
        // As the ones of the arenas: with fog and with holes where the image is transparent. Both sides of the faces are seen, as the
        // models that people find aren't always made with care.
        if (scenery) list = { { 0xE7000000, 0 }, { 0xE200001C, 0xC8113078 }, { 0xE3000A01, 0x00100000 }, { 0xFC127FFF, 0xFFFFF238 }, { 0xD7000002, 0xFFFFFFFF }, { 0xD9FFFFFF, 0x00010000 }, { 0xD9FFFBFF, 0 } };
        std::vector<Point> points;
        size_t batch = 0; // First point of the group that is being filled
        std::vector<int> corners;
        float radius = 0.0f;
        const auto flush = [&] {
            const uint32_t count = uint32_t(points.size() - batch);
            if (count > 0) list.push_back({ 0x01000000 | count << 12 | count << 1, 0x01000000 | uint32_t(batch * 16) });
            const auto three = [&](size_t i) { return uint32_t(corners[i] * 2 << 16 | corners[i + 1] * 2 << 8 | corners[i + 2] * 2); };
            size_t i = 0;
            for (; i + 6 <= corners.size(); i += 6) list.push_back({ 0x06000000 | three(i), three(i + 3) });
            if (i < corners.size()) list.push_back({ 0x05000000 | three(i), 0 });
            corners.clear();
            batch = points.size();
        };
        int tile = -1;
        for (const Drawn& face : faces) {
            if (face.tile != tile) {
                flush();
                tile = face.tile;
                list.insert(list.end(), { { 0xE7000000, 0 }, { 0xFD100000, 0, tile }, { 0xE8000000, 0 }, { 0xF5000100, 0x07000000 }, { 0xE6000000, 0 }, { 0xF0000000, 0x0703C000 }, { 0xE7000000, 0 }, { 0xE3001001, 0x8000 },
                    { 0xFD500000, pixels[tile] }, { 0xF5500000, 0x07098260 }, { 0xE6000000, 0 }, { 0xF3000000, 0x073FF200 }, { 0xE7000000, 0 }, { 0xF5400800, 0x00098260 }, { 0xF2000000, 0x000FC0FC } });
            }
            Point made[3];
            for (int k = 0; k < 3; k++) {
                const Corner& c = face.c[k];
                const Vec p = c.p * scale + move, n = unit(c.n) * 127.0f;
                const auto shorter = [](float v) { return int16_t(std::clamp(std::lround(v), -32000L, 32000L)); };
                made[k] = { { shorter(p.x), shorter(p.y), shorter(p.z) }, { shorter(c.u * 32.0f - 16.0f), shorter(c.v * 32.0f - 16.0f) }, { int8_t(n.x), int8_t(n.y), int8_t(n.z) } };
                radius = std::max(radius, std::sqrt(dot(p, p)));
            }
            int index[3];
            for (int attempt = 0; attempt < 2; attempt++) {
                const size_t before = points.size();
                for (int k = 0; k < 3; k++) {
                    const auto it = std::find(points.begin() + batch, points.end(), made[k]);
                    index[k] = int(it - (points.begin() + batch));
                    if (it == points.end()) points.push_back(made[k]);
                }
                if (points.size() - batch <= 32) break;
                points.resize(before);
                flush();
            }
            corners.insert(corners.end(), index, index + 3);
        }
        flush();
        list.push_back({ 0xE7000000, 0 });
        if (scenery) list.insert(list.end(), { { 0xD9FFFFFF, 0x00000400 }, { 0xD9FEFFFF, 0 } });
        list.push_back({ 0xDF000000, 0 });

        if (points.empty()) points.resize(3); // The game could look for one of them
        out.align();
        const uint32_t first_point = out.here();
        for (const Point& point : points) {
            for (int16_t v : point.p) out.half(v);
            out.half(0);
            for (int16_t v : point.t) out.half(v);
            for (int8_t v : point.n) out.bytes.push_back(uint8_t(v));
            out.bytes.push_back(255);
        }
        std::vector<uint32_t> made;
        for (const auto& own : colors) {
            out.align();
            made.push_back(out.here());
            out.word(uint32_t(points.size()));
            const uint32_t from = scenery ? made.back() : 0; // In a file, the addresses are from the start of the model
            out.word(first_point - from);
            out.word(out.here() + 16 - from);
            out.word(0);
            out.word(0);
            out.word(0x08000000 | std::min(uint32_t(radius), 0xFFFFu));
            for (const Command& command : list) { out.word(command.a); out.word(command.tile < 0 ? command.b : own[command.tile]); }
        }
        return made;
    }
}

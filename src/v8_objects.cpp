// The buildings and the other objects that a track brings in .obj files: reads them, works out what the cars crash into, and writes
// them as the models of an arena. Everything may come from another person, so it's all checked. Explained in docs/PISTAS_PROPIAS.md.

#include "v8_model.h"
#include "v8_track.h"

#include <cstring>

namespace v8::track {
    using namespace v8::car;

    constexpr float kMetre = 64.0f;     // Units of the points of a model in a metre. The places of the pieces have 8 bits more.
    constexpr size_t kMostSolids = 24;  // Of each model
    constexpr float kThinnest = 0.3f;   // Metres. A car could go through something thinner.

    namespace {
        // Triangles that can be crashed into, all together
        using Triangle = std::array<Vec, 3>;
        struct Mesh { std::vector<Triangle> faces; Vec low{ 1e30f, 1e30f, 1e30f }, high{ -1e30f, -1e30f, -1e30f }; };

        void add(Mesh& mesh, const Triangle& t) {
            mesh.faces.push_back(t);
            for (const Vec& p : t) { mesh.low = lowest(mesh.low, p); mesh.high = highest(mesh.high, p); }
        }

        Solid box(Vec low, Vec high) {
            const auto wide = [](float& a, float& b) { if (b - a < kThinnest) { const float middle = (a + b) / 2; a = middle - kThinnest / 2; b = middle + kThinnest / 2; } };
            wide(low.x, high.x); wide(low.y, high.y); wide(low.z, high.z);
            return { low, high, {} };
        }

        // The normals of the game have 12 bits, and the distances have to be the ones of the rounded normal.
        Vec rounded(Vec n) {
            const auto part = [](float v) { return float(std::clamp(std::lround(v * 4096.0f), -4095L, 4096L)) / 4096.0f; };
            return { part(n.x), part(n.y), part(n.z) };
        }

        // The shape without hollows that covers a mesh: a plane for each group of faces that are at its outside
        Solid cover(const Mesh& mesh) {
            struct Group { Vec sum; float area; };
            std::vector<Group> groups;
            const auto join = [&](Vec n, float area) {
                for (Group& g : groups) if (dot(unit(g.sum), n) > 0.92f) { g.sum = g.sum + n * area; g.area += area; return; }
                if (groups.size() < 64) groups.push_back({ n * area, area });
            };
            const auto farthest = [&](Vec n) {
                float most = -1e30f;
                for (const Triangle& t : mesh.faces) for (const Vec& p : t) most = std::max(most, dot(p, n));
                return most;
            };
            const Vec size = mesh.high - mesh.low;
            const float near = std::max(0.02f, 0.03f * std::max({ size.x, size.y, size.z }));
            for (const Triangle& t : mesh.faces) {
                const Vec turned = cross(t[1] - t[0], t[2] - t[0]);
                const float area = std::sqrt(dot(turned, turned));
                if (area < 1e-6f) continue;
                const Vec n = turned * (1.0f / area);
                // The file could have its faces turned around, so it's the side where nothing else is what counts.
                for (const Vec side : { n, n * -1.0f }) if (farthest(side) - std::min({ dot(t[0], side), dot(t[1], side), dot(t[2], side) }) < near) { join(side, area); break; }
            }
            std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.area > b.area; });
            if (groups.size() > 10) groups.resize(10);
            std::vector<Vec> normals;
            for (const Group& g : groups) normals.push_back(unit(g.sum));
            for (const Vec n : { Vec{ 0, 1, 0 }, Vec{ 0, -1, 0 }, Vec{ 1, 0, 0 }, Vec{ -1, 0, 0 }, Vec{ 0, 0, 1 }, Vec{ 0, 0, -1 } })
                if (std::none_of(normals.begin(), normals.end(), [&](const Vec& other) { return dot(n, other) > 0.98f; })) normals.push_back(n);
            Solid made{ mesh.low, mesh.high, {} };
            for (const Vec& n : normals) { const Vec r = rounded(n); made.planes.push_back({ r, farthest(r) }); }
            return made;
        }

        // Whether a triangle touches a box, by looking for an axis that separates them
        bool touches(const Triangle& t, Vec middle, Vec half) {
            const Vec v[3] = { t[0] - middle, t[1] - middle, t[2] - middle };
            const auto apart = [&](Vec axis) {
                const float a = dot(v[0], axis), b = dot(v[1], axis), c = dot(v[2], axis);
                const float reach = half.x * std::fabs(axis.x) + half.y * std::fabs(axis.y) + half.z * std::fabs(axis.z);
                return std::min({ a, b, c }) > reach || std::max({ a, b, c }) < -reach;
            };
            const Vec edges[3] = { v[1] - v[0], v[2] - v[1], v[0] - v[2] };
            for (const Vec axis : { Vec{ 1, 0, 0 }, Vec{ 0, 1, 0 }, Vec{ 0, 0, 1 } }) {
                if (apart(axis)) return false;
                for (const Vec& edge : edges) if (apart(cross(axis, edge))) return false;
            }
            return !apart(cross(edges[0], edges[1]));
        }

        // The mesh cut in small boxes: which ones are part of it. What is closed is full, and the ground closes it from below.
        struct Grid {
            int nx, ny, nz;
            Vec low, cell;
            std::vector<uint8_t> full;
            size_t at(int x, int y, int z) const { return (size_t(y) * nz + z) * nx + x; }
            Vec corner(int x, int y, int z) const { return { low.x + cell.x * x, low.y + cell.y * y, low.z + cell.z * z }; }

            Grid(const Mesh& mesh, float wanted, int most) : low(mesh.low) {
                const Vec size = highest(mesh.high - mesh.low, { 1e-3f, 1e-3f, 1e-3f });
                const auto count = [&](float length) { return std::clamp(int(std::ceil(length / wanted)), 1, most); };
                nx = count(size.x); ny = count(size.y); nz = count(size.z);
                cell = { size.x / nx, size.y / ny, size.z / nz };
                full.assign(size_t(nx) * ny * nz, 0);
                const Vec half = cell * 0.5001f;
                for (const Triangle& t : mesh.faces) {
                    const Vec a = lowest(lowest(t[0], t[1]), t[2]) - low, b = highest(highest(t[0], t[1]), t[2]) - low;
                    const auto range = [](float from, float to, float step, int limit) { return std::pair{ std::clamp(int(from / step - 0.01f), 0, limit - 1), std::clamp(int(to / step + 0.01f), 0, limit - 1) }; };
                    const auto [x0, x1] = range(a.x, b.x, cell.x, nx);
                    const auto [y0, y1] = range(a.y, b.y, cell.y, ny);
                    const auto [z0, z1] = range(a.z, b.z, cell.z, nz);
                    for (int y = y0; y <= y1; y++) for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++)
                        if (full[at(x, y, z)] == 0 && touches(t, corner(x, y, z) + cell * 0.5f, half)) full[at(x, y, z)] = 1;
                }
                // The air that comes from outside. y goes down, so the last floor is the one that is on the ground.
                std::vector<std::array<int, 3>> next;
                const auto air = [&](int x, int y, int z) { if (x >= 0 && y >= 0 && z >= 0 && x < nx && y < ny && z < nz && full[at(x, y, z)] == 0) { full[at(x, y, z)] = 2; next.push_back({ x, y, z }); } };
                for (int y = 0; y < ny; y++) for (int z = 0; z < nz; z++) for (int x = 0; x < nx; x++) if (y == 0 || x == 0 || z == 0 || x == nx - 1 || z == nz - 1) air(x, y, z);
                while (!next.empty()) {
                    const auto [x, y, z] = next.back();
                    next.pop_back();
                    air(x - 1, y, z); air(x + 1, y, z); air(x, y - 1, z); air(x, y + 1, z); air(x, y, z - 1); air(x, y, z + 1);
                }
                for (uint8_t& v : full) v = v != 2;
            }

            // The largest boxes that fit, until nothing is left. Empty if there are too many.
            std::vector<Solid> boxes(size_t most) const {
                std::vector<uint8_t> left = full;
                std::vector<Solid> made;
                size_t rest = size_t(std::count(left.begin(), left.end(), uint8_t(1)));
                const size_t enough = rest / 100; // What is so small isn't worth a box
                while (rest > enough) {
                    if (made.size() >= most) return {};
                    int best[6] = {};
                    size_t volume = 0;
                    const auto free = [&](int x0, int y0, int z0, int x1, int y1, int z1) {
                        for (int y = y0; y <= y1; y++) for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) if (left[at(x, y, z)] == 0) return false;
                        return true;
                    };
                    for (int y = 0; y < ny; y++) for (int z = 0; z < nz; z++) for (int x = 0; x < nx; x++) {
                        if (left[at(x, y, z)] == 0) continue;
                        // Only from the corners: a box that starts in the middle of a row would be smaller.
                        if ((x > 0 && left[at(x - 1, y, z)] != 0) + (y > 0 && left[at(x, y - 1, z)] != 0) + (z > 0 && left[at(x, y, z - 1)] != 0) > 1) continue;
                        constexpr int orders[3][3] = { { 0, 2, 1 }, { 2, 1, 0 }, { 1, 0, 2 } };
                        for (const auto& order : orders) {
                            int to[3] = { x, y, z };
                            const int limit[3] = { nx, ny, nz };
                            for (int axis : order) while (to[axis] + 1 < limit[axis]) {
                                int from[3] = { x, y, z }, end[3] = { to[0], to[1], to[2] };
                                from[axis] = end[axis] = to[axis] + 1;
                                if (!free(from[0], from[1], from[2], end[0], end[1], end[2])) break;
                                to[axis]++;
                            }
                            const size_t size = size_t(to[0] - x + 1) * (to[1] - y + 1) * (to[2] - z + 1);
                            if (size > volume) { volume = size; const int box[6] = { x, y, z, to[0], to[1], to[2] }; std::copy(box, box + 6, best); }
                        }
                    }
                    if (volume == 0) break;
                    for (int y = best[1]; y <= best[4]; y++) for (int z = best[2]; z <= best[5]; z++) for (int x = best[0]; x <= best[3]; x++) left[at(x, y, z)] = 0;
                    rest -= volume;
                    made.push_back(box(corner(best[0], best[1], best[2]), corner(best[3] + 1, best[4] + 1, best[5] + 1)));
                }
                return made;
            }
        };

        // As few shapes as possible: a single one if the mesh has no hollows, or boxes that leave its doors and its arches free.
        void solids_of(const Mesh& mesh, std::vector<Solid>& solids) {
            const Vec size = mesh.high - mesh.low;
            const Solid whole = cover(mesh);
            float step = std::max(0.4f, std::max({ size.x, size.y, size.z }) / 40.0f);
            {
                const Grid grid(mesh, step, 40);
                size_t inside = 0, empty = 0;
                for (int y = 0; y < grid.ny; y++) for (int z = 0; z < grid.nz; z++) for (int x = 0; x < grid.nx; x++) {
                    if (!whole.has(grid.corner(x, y, z) + grid.cell * 0.5f)) continue;
                    inside++;
                    empty += grid.full[grid.at(x, y, z)] == 0;
                }
                if (std::min({ size.x, size.y, size.z }) < kThinnest) {
                    // A wall or a sign: the planes of its two sides would be too near.
                    if (empty * 5 <= inside) { solids.push_back(box(mesh.low, mesh.high)); return; }
                } else if (empty * 8 <= inside) { solids.push_back(whole); return; }
            }
            for (int turn = 0; turn < 6; turn++, step *= 1.5f) {
                const std::vector<Solid> made = Grid(mesh, step, 40).boxes(kMostSolids - 1);
                if (made.empty()) continue;
                solids.insert(solids.end(), made.begin(), made.end());
                return;
            }
            solids.push_back(whole);
        }
    }

    bool Solid::has(Vec p) const {
        if (p.x < low.x || p.y < low.y || p.z < low.z || p.x > high.x || p.y > high.y || p.z > high.z) return false;
        for (const auto& [n, far] : planes) if (dot(n, p) > far) return false;
        return true;
    }

    std::string read_model(Source& source, Model& model) {
        car::Model file;
        const Reader read = [&](const std::string& name, std::string& data) { return source.read(name, data); };
        if (const std::string problem = read_obj(read, model.file, kMaxObjectPoints, kMaxObjectPoints, file); !problem.empty()) return problem;
        // The ones that are called col... or ucx... are what the cars crash into, and aren't seen.
        const auto crash = [&](const Face& face) { const std::string name = lower(file.parts[face.part].object).substr(0, 3); return name == "col" || name == "ucx"; };
        Vec low{ 1e30f, 1e30f, 1e30f }, high = low * -1.0f;
        for (Face& face : file.faces) for (Corner& c : face.c) {
            c.p = Vec{ c.p.x, -c.p.y, -c.p.z } * model.size;
            c.n = unit({ c.n.x, -c.n.y, -c.n.z });
            low = lowest(low, c.p);
            high = highest(high, c.p);
        }
        const Vec size = high - low;
        const float largest = std::max({ size.x, size.y, size.z });
        if (largest < 0.05f) return "it's too small, 5 cm or less";
        if (largest > 400.0f) return "it's too big, more than 400 metres";
        // Its place is the center of its floor.
        const Vec center{ (low.x + high.x) / 2, high.y, (low.z + high.z) / 2 };
        std::vector<Face> seen;
        std::map<std::string, Mesh> parts, crashes;
        Mesh all;
        for (Face& face : file.faces) {
            for (Corner& c : face.c) c.p = c.p - center;
            const Triangle t = { face.c[0].p, face.c[1].p, face.c[2].p };
            if (crash(face)) { add(crashes[file.parts[face.part].object], t); continue; }
            seen.push_back(face);
            add(parts[file.parts[face.part].object], t);
            add(all, t);
        }
        if (seen.empty()) return "the model has no faces";
        model.low = all.low;
        model.high = all.high;
        file.faces.swap(seen);
        add_normals(file);
        const std::vector<Picture> pictures = add_pictures(source, file.materials, "", file.faces, model.tiles, true);
        for (const Face& face : file.faces) if (!add_face(face, pictures[face.material], model.faces) || model.faces.size() > kMaxObjectFaces) return "it has more than " + std::to_string(kMaxObjectFaces) + " triangles once the textures are cut";
        std::stable_sort(model.faces.begin(), model.faces.end(), [](const Drawn& a, const Drawn& b) { return a.tile < b.tile; });

        if (!model.solid) return {};
        if (!crashes.empty()) {
            for (const auto& [name, mesh] : crashes) if (model.solids.size() < kMostSolids) model.solids.push_back(cover(mesh));
            return {};
        }
        // Each part of the file by itself can be simpler than all of them together: the pillars and the floor of a bridge.
        std::vector<Solid> each;
        if (parts.size() > 1 && parts.size() <= 8) for (const auto& [name, mesh] : parts) solids_of(mesh, each);
        solids_of(all, model.solids);
        if (!each.empty() && model.solids.size() > 1 && each.size() <= kMostSolids) model.solids.swap(each);
        return {};
    }

    bool Model::drivable() const {
        for (const Solid& s : solids) if (std::min(s.high.x - s.low.x, s.high.z - s.low.z) >= 2.0f) return true;
        return false;
    }

    namespace {
        // What is left when it's destroyed: a heap of pieces, with its own images
        std::vector<Drawn> heap(const Model& model) {
            const Vec size = model.high - model.low;
            const float side = std::min(size.x, size.z), tall = std::min({ size.y * 0.35f, side * 0.25f, 2.5f });
            if (side < 1.5f || tall < 0.3f || model.faces.empty()) return {};
            std::map<int, float> area;
            for (const Drawn& face : model.faces) { const Vec c = cross(face.c[1].p - face.c[0].p, face.c[2].p - face.c[0].p); area[face.tile] += std::sqrt(dot(c, c)); }
            const int tile = std::max_element(area.begin(), area.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
            constexpr int n = 6;
            Vec point[n + 1][n + 1];
            uint32_t state = 0x6D2B79F5u;
            const auto chance = [&] { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return float(state % 1024) / 1024.0f; };
            for (int a = 0; a <= n; a++) for (int b = 0; b <= n; b++) {
                const bool edge = a == 0 || b == 0 || a == n || b == n;
                const float x = model.low.x + size.x * (a + (edge ? 0.0f : chance() * 0.6f - 0.3f)) / n, z = model.low.z + size.z * (b + (edge ? 0.0f : chance() * 0.6f - 0.3f)) / n;
                point[a][b] = { x, edge ? 0.6f : -tall * (0.25f + 0.75f * chance()), z };
            }
            std::vector<Drawn> made;
            for (int a = 0; a < n; a++) for (int b = 0; b < n; b++) {
                const Vec p[4] = { point[a][b], point[a + 1][b], point[a][b + 1], point[a + 1][b + 1] };
                for (const auto& corners : { std::array{ 0, 1, 2 }, std::array{ 3, 2, 1 } }) {
                    Drawn face;
                    face.tile = tile;
                    Vec normal = unit(cross(p[corners[1]] - p[corners[0]], p[corners[2]] - p[corners[0]]));
                    if (normal.y > 0) normal = normal * -1.0f;
                    for (int k = 0; k < 3; k++) face.c[k] = { p[corners[k]], normal, float(corners[k] & 1) * (kTile - 1) + 0.5f, float(corners[k] >> 1) * (kTile - 1) + 0.5f };
                    made.push_back(face);
                }
            }
            return made;
        }
    }

    std::string write_models(const std::vector<Model>& models) {
        v8::model::Builder out(0);
        struct Piece { int kind, solid, id; Vec at; int next, child; };
        std::vector<Piece> pieces;
        std::vector<const Model*> with;
        const int count = int(models.size());
        // First a piece for each model. What it is when it's destroyed hangs from it, and from that one, the explosions.
        for (int i = 0; i < count; i++) pieces.push_back({ i * 2, models[i].solids.empty() ? -1 : i, 0, {}, -1, -1 });
        std::vector<std::vector<Drawn>> heaps;
        for (int i = 0; i < count; i++) {
            const Model& model = models[i];
            heaps.push_back(model.life > 0 ? heap(model) : std::vector<Drawn>());
            if (model.life <= 0) continue;
            pieces[i].child = int(pieces.size());
            pieces.push_back({ 0xF000 | (heaps[i].empty() ? 0x7FF : i * 2 + 1), -1, 0, {}, -1, int(pieces.size()) + 1 });
            const Vec size = model.high - model.low;
            const int blasts = std::clamp(int(std::max(size.x, size.z) / 5.0f) + 1, 1, 5);
            for (int k = 0; k < blasts; k++) {
                const float across = blasts > 1 ? float(k) / (blasts - 1) - 0.5f : 0.0f;
                const Vec at{ (size.x >= size.z ? across : (k % 2 - 0.5f) * 0.5f) * size.x * 0.7f, -std::min(size.y * 0.5f, 6.0f), (size.x >= size.z ? (k % 2 - 0.5f) * 0.5f : across) * size.z * 0.7f };
                pieces.push_back({ size.y > 3.0f ? (k % 2 == 0 ? 0x8406 : 0x8402) : 0x8405, -1, k * 9, at, int(pieces.size()) + 1, -1 });
            }
            pieces.push_back({ size.y > 3.0f ? 0x9101 : 0x9105, -1, 0, {}, -1, -1 });
        }
        out.word(uint32_t(count * 2));
        for (int i = 0; i < 5; i++) out.word(0);
        out.word(uint32_t(pieces.size()));
        for (const Piece& p : pieces) {
            out.half(p.kind);
            out.half(p.solid);
            for (float v : { p.at.x, p.at.y, p.at.z }) out.word(uint32_t(int32_t(v * kMetre * 256.0f)));
            for (int v : { 0, 0, 0, p.id, p.next, p.child }) out.half(v);
        }
        const auto table = [&](int place, int entries) {
            out.set(place, uint32_t(entries));
            out.align();
            const uint32_t at = out.here();
            out.set(place + 4, at);
            for (int i = 0; i < entries; i++) out.word(0);
            return at;
        };
        // All the images are after the first one, and the lists of the models find them from it.
        out.set(0x10, 1);
        const uint32_t images = table(0x10, 1);
        out.align();
        const uint32_t first = out.here();
        out.set(images, first - images);
        std::vector<std::vector<uint32_t>> pixels(count);
        std::vector<std::vector<std::vector<uint32_t>>> colors(count, std::vector<std::vector<uint32_t>>(2)); // As new and burnt
        for (int i = 0; i < count; i++) for (const Tile& tile : models[i].tiles) {
            for (int state = 0; state < 2; state++) {
                colors[i][state].push_back(0x02000000 | (out.here() - first));
                for (uint16_t color : tile.colors) {
                    int c[3] = { color >> 11, color >> 6 & 31, color >> 1 & 31 };
                    if (state == 1) for (int& v : c) v = v * 2 / 5;
                    out.half(c[0] << 11 | c[1] << 6 | c[2] << 1 | (color & 1));
                }
            }
            pixels[i].push_back(0x02000000 | (out.here() - first));
            out.bytes.insert(out.bytes.end(), std::begin(tile.pixels), std::end(tile.pixels));
        }
        const uint32_t shapes = table(0, count * 2);
        for (int i = 0; i < count; i++) {
            const auto put = [&](int entry, const std::vector<Drawn>& faces, int state) { out.set(shapes + entry * 4, v8::model::build_model(out, faces, pixels[i], { colors[i][state] }, kMetre, {}, true)[0] - shapes); };
            put(i * 2, models[i].faces, 0);
            put(i * 2 + 1, heaps[i], 1);
        }
        const uint32_t solids = table(8, std::max(1, count));
        for (int i = 0; i < std::max(1, count); i++) {
            out.set(solids + i * 4, out.here() - solids);
            const auto far = [&](float v) { out.word(uint32_t(int32_t(v * kMetre * 256.0f))); };
            if (i < count) for (const Solid& solid : models[i].solids) {
                if (solid.planes.empty()) {
                    out.half(1);
                    out.half(0);
                    for (float v : { solid.low.x, solid.low.y, solid.low.z, solid.high.x, solid.high.y, solid.high.z }) far(v);
                } else {
                    out.half(2);
                    out.half(int(solid.planes.size()));
                    for (const auto& [n, distance] : solid.planes) {
                        for (float v : { n.x, n.y, n.z }) out.half(int(v * 4096.0f));
                        out.half(0);
                        far(distance);
                    }
                }
            }
            out.word(0);
        }
        out.align();
        return { out.bytes.begin(), out.bytes.end() };
    }
}

// Cars made by the users: reads .obj and images, and builds with them the models that the game understands.
// The format is explained in docs/COCHES_PROPIOS.md.

#include "v8_mods.h"
#include "v8_hooks.h"
#include "v8_net.h"
#include "json/json.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 4096
#include "stb/stb_image.h"

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>

namespace {
    using v8::mods::Car;

    // A file that comes from another person can't make the game use too much memory or time.
    constexpr size_t kMaxFile = 16 * 1024 * 1024;
    constexpr size_t kMaxPoints = 60000, kMaxFaces = 20000, kMaxDrawn = 8000, kMaxTiles = 96;
    // Measured in a TECNO phone, in the slowest arena: 16000 triangles in sight don't change its 60 FPS, and 32000 take 3 of them.
    constexpr int kTile = 64;         // Pixels of each side. With 16 colors, it fills the texture memory of the console.

    struct Vec { float x = 0, y = 0, z = 0; };
    Vec operator+(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    Vec operator*(Vec a, float k) { return { a.x * k, a.y * k, a.z * k }; }
    float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    Vec cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    Vec unit(Vec a) { const float n = std::sqrt(dot(a, a)); return n > 1e-12f ? a * (1.0f / n) : Vec{ 0, -1, 0 }; }

    struct Corner { Vec p, n; float u = 0, v = 0; };
    struct Face { std::array<Corner, 3> c; int material = 0; };
    struct Material { std::string name, image; float color[3] = { 0.7f, 0.7f, 0.7f }; };
    struct Tile { uint16_t colors[16] = {}; uint8_t pixels[kTile * kTile / 2] = {}; };
    struct Drawn { std::array<Corner, 3> c; int tile = 0; }; // u and v in pixels of its tile

    struct Shape {
        std::vector<Drawn> faces;
        std::vector<Tile> tiles;
        Vec low, high;                // Of the body, with the axes of the game and the size of the file
        bool wheels = false;
        Vec wheel[4];                 // Front left, front right, back left, back right
        float scale = 1.0f;
    };
    struct Photo { int width = 0, height = 0; std::vector<uint8_t> pixels; }; // RGB
    struct Wave { std::vector<int16_t> samples; int rate = 0; };
    struct Loaded { Car info; Shape shape; Photo photo; Wave sounds[3]; };
    using Ready = std::shared_ptr<const Loaded>;

    // Every car that can be used now, by the fingerprint of its package: the ones of this device and the ones that other players
    // have shared. The network has its own thread.
    struct Known { Ready car; std::filesystem::path folder; std::vector<std::string> files; uint32_t size = 0; };
    std::mutex g_mutex;
    std::map<uint64_t, Known> g_known;
    std::vector<uint64_t> g_own;      // In the order of the selector
    std::filesystem::path g_cache;

    std::vector<Ready> g_loaded;      // The ones of the selector
    std::vector<Car> g_cars;
    int g_chosen[4] = { -1, -1, -1, -1 };
    bool g_forced = false; // By V8_CAR

    constexpr const char* kBases[] = { "chassey", "clyde", "sheila", "torque", "dave", "convoy", "loki", "houston", "boogie", "beezwax", "molo", "sid" };

    std::string lower(std::string text) {
        for (char& c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return text;
    }

    // A car is its files, and only the ones that this reader asks for. That is what travels to the other devices, in a package:
    // V8CAR and the version, name of the car, number of files and, for each one in order, its name and its content.
    using Files = std::map<std::string, std::string>;
    constexpr char kPackage[] = "V8CAR\1";
    constexpr size_t kMaxPackage = 16 * 1024 * 1024, kMaxName = 64, kMaxFiles = 64, kMaxCache = 256 * 1024 * 1024;

    // Without anything that means something else for a system of files
    bool plain_name(const std::string& name) {
        if (name.empty() || name.size() > kMaxName || name[0] == '.' || name[0] == ' ' || name.back() == '.' || name.back() == ' ') return false;
        for (unsigned char c : name) if (c < 0x20 || c == 0x7F || std::strchr("/\\:*?\"<>|", c) != nullptr) return false;
        return true;
    }

    bool file_name(const std::string& name) {
        const size_t dot = name.rfind('.');
        if (!plain_name(name) || dot == std::string::npos) return false;
        const std::string kind = lower(name.substr(dot + 1));
        for (const char* known : { "obj", "mtl", "json", "png", "jpg", "jpeg", "tga", "bmp", "wav" }) if (kind == known) return true;
        return false;
    }

    // Where the files of a car are read from: its folder, or a package that is already in memory.
    struct Source {
        std::filesystem::path folder;
        const Files* files = nullptr;
        Files used;

        bool read(const std::string& wanted, std::string& data) {
            // Only files of the folder of the car: a name can't take us anywhere else.
            const std::string name = wanted.substr(wanted.find_last_of("/\\") + 1);
            if (!file_name(name) || (used.size() >= kMaxFiles && used.count(name) == 0)) return false;
            if (files != nullptr) {
                const auto it = files->find(name);
                if (it == files->end()) return false;
                data = it->second;
            } else if (!read_file(name, data)) return false;
            used[name] = data;
            return true;
        }

        bool read_file(const std::string& name, std::string& data) const {
            std::error_code error;
            std::filesystem::path path = folder / std::filesystem::u8path(name);
            if (!std::filesystem::is_regular_file(path, error)) {
                // Windows doesn't care about capital letters, so a car made there may have them wrong.
                path.clear();
                for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
                    const auto other = it->path().filename().u8string(); // char8_t in C++20
                    if (lower(std::string(other.begin(), other.end())) == lower(name)) path = it->path();
                }
                if (path.empty() || !std::filesystem::is_regular_file(path, error)) return false;
            }
            return read_whole(path, kMaxFile, data);
        }

        static bool read_whole(const std::filesystem::path& path, size_t limit, std::string& data) {
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            if (error || size > limit) return false;
            std::ifstream file(path, std::ios::binary);
            data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            return data.size() == size;
        }
    };

    uint64_t fingerprint(const std::string& data) {
        uint64_t value = 0xCBF29CE484222325;
        for (unsigned char c : data) value = (value ^ c) * 0x100000001B3;
        return value;
    }

    std::string pack(const std::string& id, const Files& files) {
        std::string data(kPackage, sizeof(kPackage) - 1);
        const auto text = [&](const std::string& t) { data += char(t.size()); data += t; };
        text(id);
        data += char(files.size());
        for (const auto& [name, content] : files) {
            text(name);
            for (int shift = 24; shift >= 0; shift -= 8) data += char(content.size() >> shift);
            data += content;
        }
        return data;
    }

    // Everything is checked, as it may come from another person.
    bool unpack(const std::string& data, std::string& id, Files& files) {
        size_t at = sizeof(kPackage) - 1;
        if (data.size() > kMaxPackage || data.compare(0, at, kPackage, at) != 0) return false;
        const auto take = [&](size_t size, std::string& out) {
            if (size > data.size() - at) return false;
            out.assign(data, at, size);
            at += size;
            return true;
        };
        const auto text = [&](std::string& out) { return at < data.size() && take(uint8_t(data[at++]), out); };
        if (!text(id) || !plain_name(id) || at >= data.size()) return false;
        const size_t count = uint8_t(data[at++]);
        if (count > kMaxFiles) return false;
        std::string last;
        for (size_t i = 0; i < count; i++) {
            std::string name, length, content;
            if (!text(name) || !file_name(name) || (i > 0 && name <= last) || !take(4, length)) return false;
            uint32_t size = 0;
            for (unsigned char c : length) size = size << 8 | c;
            if (size > kMaxFile || !take(size, content)) return false;
            files[name] = std::move(content);
            last = name;
        }
        return at == data.size();
    }

    std::string rest_of(std::istringstream& line) {
        std::string text;
        std::getline(line, text);
        const size_t from = text.find_first_not_of(" \t\r"), to = text.find_last_not_of(" \t\r");
        return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
    }

    void read_materials(Source& source, const std::string& name, std::vector<Material>& materials) {
        std::string text;
        if (!source.read(name, text)) return;
        std::istringstream lines(text);
        std::string line;
        Material* current = nullptr;
        while (std::getline(lines, line) && materials.size() < 256) {
            std::istringstream words(line);
            std::string word;
            words >> word;
            if (word == "newmtl") {
                materials.push_back({});
                current = &materials.back();
                current->name = rest_of(words);
            } else if (current != nullptr && word == "Kd") {
                for (float& c : current->color) if (!(words >> c)) c = 0.7f;
            } else if (current != nullptr && word == "map_Kd") {
                current->image = rest_of(words);
                // It can have options before the name, as in "-s 1 1 1 image.png".
                if (!current->image.empty() && current->image[0] == '-') current->image = current->image.substr(current->image.find_last_of(" \t") + 1);
            }
        }
    }

    // The nearest 16 colors of a piece of image, moving them a few times towards the pixels that take them.
    Tile make_tile(const std::vector<std::array<uint8_t, 3>>& pixels) {
        Vec colors[16];
        const auto value = [&](size_t i) { return Vec{ float(pixels[i][0]), float(pixels[i][1]), float(pixels[i][2]) }; };
        // Each new color is the pixel that is farthest from the ones that are already there.
        std::vector<float> distance(pixels.size(), 1e12f);
        size_t next = 0;
        int count = 0;
        for (; count < 16; count++) {
            colors[count] = value(next);
            float worst = 0.0f;
            for (size_t i = 0; i < pixels.size(); i++) {
                const Vec d = value(i) - colors[count];
                distance[i] = std::min(distance[i], dot(d, d));
                if (distance[i] > worst) { worst = distance[i]; next = i; }
            }
            if (worst < 1.0f) { count++; break; }
        }
        std::vector<uint8_t> chosen(pixels.size());
        for (int turn = 0; turn < 6; turn++) {
            Vec sum[16];
            int amount[16] = {};
            for (size_t i = 0; i < pixels.size(); i++) {
                const Vec pixel = value(i);
                float best = 1e12f;
                for (int k = 0; k < count; k++) {
                    const Vec d = pixel - colors[k];
                    if (dot(d, d) < best) { best = dot(d, d); chosen[i] = uint8_t(k); }
                }
                sum[chosen[i]] = sum[chosen[i]] + pixel;
                amount[chosen[i]]++;
            }
            for (int k = 0; k < count; k++) if (amount[k] > 0) colors[k] = sum[k] * (1.0f / amount[k]);
        }
        Tile tile;
        const auto part = [](float c) { return uint16_t(std::clamp(int(c * 31.0f / 255.0f + 0.5f), 0, 31)); };
        for (int k = 0; k < 16; k++) tile.colors[k] = uint16_t(part(colors[k].x) << 11 | part(colors[k].y) << 6 | part(colors[k].z) << 1 | 1);
        for (size_t i = 0; i + 1 < pixels.size(); i += 2) tile.pixels[i / 2] = uint8_t(chosen[i] << 4 | chosen[i + 1]);
        return tile;
    }

    // The average of what a new pixel covers in the original image
    std::array<uint8_t, 3> average(const uint8_t* image, int width, int height, int x0, int y0, int x1, int y1) {
        x0 = std::clamp(x0, 0, width - 1); y0 = std::clamp(y0, 0, height - 1);
        x1 = std::clamp(x1, x0 + 1, width); y1 = std::clamp(y1, y0 + 1, height);
        uint32_t sum[3] = {};
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) for (int c = 0; c < 3; c++) sum[c] += image[(y * width + x) * 3 + c];
        const uint32_t amount = uint32_t((x1 - x0) * (y1 - y0));
        return { uint8_t(sum[0] / amount), uint8_t(sum[1] / amount), uint8_t(sum[2] / amount) };
    }

    // nullptr if it can't be read. It has to be freed.
    stbi_uc* read_image(Source& source, const std::string& name, int& width, int& height) {
        std::string bytes;
        int channels = 0;
        if (!source.read(name, bytes)) return nullptr;
        const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
        if (!stbi_info_from_memory(data, int(bytes.size()), &width, &height, &channels) || width > 4096 || height > 4096 || width < 1 || height < 1) return nullptr;
        return stbi_load_from_memory(data, int(bytes.size()), &width, &height, &channels, 3);
    }

    void read_photo(Source& source, const std::string& name, Photo& photo) {
        int width = 0, height = 0;
        stbi_uc* image = read_image(source, name, width, height);
        if (image == nullptr) return;
        // The one of the menu is small, so there's no need to keep a big one.
        const int part = std::max(1, std::max(width, height) / 256);
        photo.width = std::max(1, width / part);
        photo.height = std::max(1, height / part);
        for (int y = 0; y < photo.height; y++) for (int x = 0; x < photo.width; x++) {
            const auto pixel = average(image, width, height, x * part, y * part, (x + 1) * part, (y + 1) * part);
            photo.pixels.insert(photo.pixels.end(), pixel.begin(), pixel.end());
        }
        stbi_image_free(image);
    }

    struct Picture { int first = -1, across = 1, down = 1; }; // Its tiles

    Picture add_picture(Source& source, const std::string& name, std::vector<Tile>& tiles) {
        Picture picture;
        int width = 0, height = 0;
        stbi_uc* image = read_image(source, name, width, height);
        if (image == nullptr) return picture;
        const auto pieces = [](int size) { return size <= 64 ? 1 : size <= 128 ? 2 : 4; };
        picture.across = pieces(width);
        picture.down = pieces(height);
        if (tiles.size() + size_t(picture.across * picture.down) > kMaxTiles) { stbi_image_free(image); return picture; }
        picture.first = int(tiles.size());
        const int full_width = picture.across * kTile, full_height = picture.down * kTile;
        for (int row = 0; row < picture.down; row++) for (int column = 0; column < picture.across; column++) {
            std::vector<std::array<uint8_t, 3>> pixels(kTile * kTile);
            for (int y = 0; y < kTile; y++) for (int x = 0; x < kTile; x++) {
                const int a = column * kTile + x, b = row * kTile + y;
                pixels[y * kTile + x] = average(image, width, height, a * width / full_width, b * height / full_height, (a + 1) * width / full_width, (b + 1) * height / full_height);
            }
            tiles.push_back(make_tile(pixels));
        }
        stbi_image_free(image);
        return picture;
    }

    // Keeps the part of a polygon where the value is over a limit (or under it).
    template <typename F> void cut(std::vector<Corner>& shape, F side) {
        std::vector<Corner> kept;
        for (size_t i = 0; i < shape.size(); i++) {
            const Corner &a = shape[i], &b = shape[(i + 1) % shape.size()];
            const float da = side(a), db = side(b);
            if (da >= 0.0f) kept.push_back(a);
            if ((da >= 0.0f) != (db >= 0.0f)) {
                const float t = da / (da - db);
                kept.push_back({ a.p + (b.p - a.p) * t, a.n + (b.n - a.n) * t, a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t });
            }
        }
        shape.swap(kept);
    }

    // Each face can only use one tile, so the ones that go over several are cut by their edges.
    bool add_face(const Face& face, const Picture& picture, std::vector<Drawn>& drawn) {
        std::vector<Corner> whole(face.c.begin(), face.c.end());
        for (Corner& c : whole) {
            if (!std::isfinite(c.u) || !std::isfinite(c.v)) c.u = c.v = 0.0f;
            c.u *= picture.across;
            c.v = (1.0f - c.v) * picture.down;
        }
        const auto [left, right] = std::minmax({ whole[0].u, whole[1].u, whole[2].u });
        const auto [top, bottom] = std::minmax({ whole[0].v, whole[1].v, whole[2].v });
        const float small = 1.0f / 256.0f;
        const int x0 = int(std::floor(std::clamp(left + small, -10000.0f, 10000.0f))), x1 = std::max(x0, int(std::ceil(std::clamp(right - small, -10000.0f, 10000.0f))) - 1);
        const int y0 = int(std::floor(std::clamp(top + small, -10000.0f, 10000.0f))), y1 = std::max(y0, int(std::ceil(std::clamp(bottom - small, -10000.0f, 10000.0f))) - 1);
        if (int64_t(x1 - x0 + 1) * (y1 - y0 + 1) > 256) return false;
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
            std::vector<Corner> piece = whole;
            if (x > x0) cut(piece, [&](const Corner& c) { return c.u - x; });
            if (x < x1) cut(piece, [&](const Corner& c) { return x + 1 - c.u; });
            if (y > y0) cut(piece, [&](const Corner& c) { return c.v - y; });
            if (y < y1) cut(piece, [&](const Corner& c) { return y + 1 - c.v; });
            if (piece.size() < 3) continue;
            const int column = ((x % picture.across) + picture.across) % picture.across, row = ((y % picture.down) + picture.down) % picture.down;
            for (Corner& c : piece) { c.u = (c.u - x) * kTile; c.v = (c.v - y) * kTile; }
            for (size_t i = 1; i + 1 < piece.size(); i++) drawn.push_back({ { piece[0], piece[i], piece[i + 1] }, picture.first + row * picture.across + column });
            if (drawn.size() > kMaxDrawn) return false;
        }
        return true;
    }

    bool is_wheel(const std::string& name) {
        const std::string text = lower(name);
        for (const char* word : { "wheel", "rueda", "tire", "tyre", "llanta" }) if (text.find(word) != std::string::npos) return true;
        return false;
    }

    // The game's own ones are 0.5 to 2 seconds at 8000 or 11025 Hz. All the ones of a car have to fit in its place.
    constexpr uint32_t kSounds = 0x808A0000, kSoundsSize = 0x58000, kSoundsStart = 0x200;
    constexpr int kLongest[3] = { 10, 6, 6 }; // Seconds
    // The game raises the tone of the engine up to two octaves, and its library mutes what goes over 44100 Hz.
    constexpr int kFastest[3] = { 11025, 22050, 22050 }, kSlowest = 8000;

    // A WAV file without compression, as a single channel from -1 to 1
    std::string read_wave(const std::string& data, int longest, std::vector<float>& samples, int& rate) {
        const auto number = [&](size_t at, int bytes) { uint32_t n = 0; for (int i = 0; i < bytes; i++) n |= uint32_t(uint8_t(data[at + i])) << (8 * i); return n; };
        if (data.size() < 12 || data.compare(0, 4, "RIFF") != 0 || data.compare(8, 4, "WAVE") != 0) return "it isn't a WAV file";
        int format = 0, channels = 0, bits = 0;
        for (size_t at = 12; at + 8 <= data.size(); ) {
            const std::string kind = data.substr(at, 4);
            const size_t start = at + 8, size = std::min<size_t>(number(at + 4, 4), data.size() - start);
            if (kind == "fmt " && size >= 16) {
                format = int(number(start, 2));
                channels = int(number(start + 2, 2));
                rate = int(std::min<uint32_t>(number(start + 4, 4), 1000000));
                bits = int(number(start + 14, 2));
                if (format == 0xFFFE && size >= 26) format = int(number(start + 24, 2));
            }
            if (kind == "data") {
                const bool whole = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
                if (!whole && !(format == 3 && bits == 32)) return "only WAV files without compression can be used";
                if (channels < 1 || channels > 8 || rate < 4000 || rate > 192000) return "the channels or the rate aren't valid";
                const size_t each = size_t(bits / 8), count = std::min(size / (each * channels), size_t(rate) * longest);
                samples.resize(count);
                for (size_t i = 0; i < count; i++) {
                    float sum = 0.0f;
                    for (int c = 0; c < channels; c++) {
                        const uint32_t n = number(start + (i * channels + c) * each, int(each));
                        float value = 0.0f;
                        if (format == 3) std::memcpy(&value, &n, 4);
                        else value = bits == 8 ? (float(n) - 128.0f) / 128.0f : float(int32_t(n << (32 - bits))) / 2147483648.0f;
                        if (std::isfinite(value)) sum += std::clamp(value, -1.0f, 1.0f);
                    }
                    samples[i] = sum / float(channels);
                }
                return count < 64 ? "it's too short" : "";
            }
            if (size >= data.size() - start) break;
            at = start + size + (size & 1);
        }
        return "it has no sound";
    }

    // To another rate, without the tones that it can't have
    std::vector<float> resample(const std::vector<float>& from, double step) {
        const double low = std::min(1.0, 1.0 / step) * 0.95;
        const int reach = int(std::ceil(12.0 / low));
        std::vector<float> to(std::max<size_t>(1, size_t(double(from.size()) / step)));
        for (size_t i = 0; i < to.size(); i++) {
            const double center = double(i) * step;
            const int first = std::max(0, int(center) - reach), last = std::min(int(from.size()) - 1, int(center) + reach);
            double sum = 0.0, weights = 0.0;
            for (int k = first; k <= last; k++) {
                const double x = (k - center) * low * 3.14159265358979, window = 0.5 + 0.5 * std::cos(3.14159265358979 * (k - center) / (reach + 1));
                const double weight = (std::abs(x) < 1e-9 ? 1.0 : std::sin(x) / x) * window;
                sum += weight * from[k];
                weights += weight;
            }
            to[i] = float(weights != 0.0 ? sum / weights : 0.0);
        }
        return to;
    }

    std::string read_sounds(Source& source, const std::string (&names)[3], Loaded& car) {
        std::vector<float> samples[3];
        int rates[3] = {};
        double seconds = 0.0;
        for (int i = 0; i < 3; i++) {
            if (names[i].empty()) continue;
            std::string data;
            if (!source.read(names[i], data)) return "there isn't a " + names[i] + " that can be read";
            if (const std::string problem = read_wave(data, kLongest[i], samples[i], rates[i]); !problem.empty()) return names[i] + ": " + problem;
            seconds += double(samples[i].size()) / rates[i];
        }
        // If they are long, they lose quality to fit.
        const int most = seconds > 0.0 ? std::clamp(int((kSoundsSize - kSoundsStart - 0x100) / 2 / seconds), kSlowest, kFastest[1]) : kFastest[1];
        for (int i = 0; i < 3; i++) {
            if (samples[i].empty()) continue;
            Wave& wave = car.sounds[i];
            wave.rate = std::min({ rates[i], most, kFastest[i] });
            std::vector<float> ready = wave.rate == rates[i] ? std::move(samples[i]) : resample(samples[i], double(rates[i]) / wave.rate);
            if (i == v8::mods::ENGINE) {
                // It repeats without an end, so its end becomes its beginning little by little.
                const size_t mix = std::min(ready.size() / 4, size_t(wave.rate / 10)), rest = ready.size() - mix;
                for (size_t k = 0; k < mix; k++) {
                    const float t = float(k) / float(mix);
                    ready[k] = ready[k] * std::sqrt(t) + ready[rest + k] * std::sqrt(1.0f - t);
                }
                ready.resize(rest);
            }
            // As loud as the ones of the game
            double power = 0.0;
            for (float s : ready) power += double(s) * s;
            const double usual = std::sqrt(power / double(ready.size())), gain = usual > 0.0 ? std::min((i == v8::mods::ENGINE ? 7500.0 : 10000.0) / usual, 32768.0 * 16) : 0.0;
            for (float s : ready) {
                double value = s * gain;
                const double over = std::abs(value) - 24000.0;
                if (over > 0.0) value = std::copysign(24000.0 + 8700.0 * std::tanh(over / 8700.0), value);
                wave.samples.push_back(int16_t(value));
            }
            car.info.sounds[i] = true;
        }
        return {};
    }

    // Returns an explanation if the car can't be used.
    std::string read_car(Source& source, Loaded& car) {
        nlohmann::json options = nlohmann::json::object();
        std::string text;
        if (source.read("car.json", text)) {
            options = nlohmann::json::parse(text, nullptr, false, true);
            if (!options.is_object()) return "car.json isn't valid";
        }
        const auto word = [&](const char* key, const char* other) { const auto it = options.find(key); return it != options.end() && it->is_string() ? it->get<std::string>() : std::string(other); };
        const auto number = [&](const char* key, double other) { const auto it = options.find(key); return it != options.end() && it->is_number() ? it->get<double>() : other; };
        car.info.name = word("name", car.info.id.c_str()).substr(0, 24);
        car.info.driver = word("driver", "").substr(0, 24);
        const std::string base = lower(word("base", "chassey"));
        car.info.base = -1;
        for (int i = 0; i < int(std::size(kBases)); i++) if (base == kBases[i]) car.info.base = i;
        if (car.info.base < 0) return "unknown base car: " + base;
        // These ones can come from another driver, and the last two can also be a file.
        std::string sounds[3];
        int* const drivers[] = { &car.info.engine, &car.info.voice, &car.info.special };
        const char* const keys[] = { "engine", "voice", "special" };
        for (int k = 0; k < 3; k++) {
            const std::string wanted = lower(word(keys[k], ""));
            const bool file = k < 2 && wanted.size() > 4 && wanted.compare(wanted.size() - 4, 4, ".wav") == 0;
            *drivers[k] = wanted.empty() || file ? car.info.base : -1;
            for (int i = 0; i < int(std::size(kBases)); i++) if (wanted == kBases[i]) *drivers[k] = i;
            if (*drivers[k] < 0) return std::string("unknown ") + keys[k] + ": " + wanted;
            if (file) sounds[k] = word(keys[k], "");
            std::string data;
            if (wanted.empty() && k < 2 && source.read(std::string(keys[k]) + ".wav", data)) sounds[k] = std::string(keys[k]) + ".wav";
        }
        sounds[v8::mods::SHOT] = word("shot", "");
        if (sounds[v8::mods::SHOT].empty() && source.read("shot.wav", text)) sounds[v8::mods::SHOT] = "shot.wav";
        if (const std::string problem = read_sounds(source, sounds, car); !problem.empty()) return problem;

        // The axes of the file. Blender writes -Z forward and Y up.
        const auto axis = [](const std::string& name, Vec other) {
            Vec v;
            const float sign = !name.empty() && name[0] == '-' ? -1.0f : 1.0f;
            const char letter = name.empty() ? ' ' : name.back();
            if (letter == 'x') v.x = sign; else if (letter == 'y') v.y = sign; else if (letter == 'z') v.z = sign; else return other;
            return v;
        };
        const Vec front = axis(lower(word("front", "-z")), { 0, 0, -1 }), up = axis(lower(word("up", "y")), { 0, 1, 0 });
        if (dot(front, up) != 0.0f) return "front and up are the same axis";
        const Vec right = cross(front, up);
        const auto turned = [&](Vec v) { return Vec{ dot(v, right), -dot(v, up), dot(v, front) }; };

        const std::string model = word("model", "model.obj");
        if (!source.read(model, text)) return "there isn't a " + model + " that can be read";
        std::vector<Vec> points, normals;
        std::vector<std::array<float, 2>> places;
        std::vector<Material> materials(1);
        std::vector<Face> faces;
        std::vector<std::array<int, 3>> face_points;
        std::vector<Vec> wheel_points;
        std::vector<bool> has_normals;
        int material = 0;
        bool wheel_object = false, wheel_material = false;
        std::istringstream lines(text);
        std::string line;
        while (std::getline(lines, line)) {
            std::istringstream words(line);
            std::string kind;
            words >> kind;
            if (kind == "v") {
                Vec v;
                if (!(words >> v.x >> v.y >> v.z) || !(std::abs(v.x) + std::abs(v.y) + std::abs(v.z) < 1e6f) || points.size() >= kMaxPoints) return "too many points, or one isn't valid";
                points.push_back(turned(v));
            } else if (kind == "vn") {
                Vec v;
                words >> v.x >> v.y >> v.z;
                normals.push_back(unit(turned(v)));
            } else if (kind == "vt") {
                std::array<float, 2> t = {};
                words >> t[0] >> t[1];
                places.push_back(t);
            } else if (kind == "o" || kind == "g") {
                wheel_object = is_wheel(rest_of(words));
            } else if (kind == "mtllib") {
                read_materials(source, rest_of(words), materials);
            } else if (kind == "usemtl") {
                const std::string name = rest_of(words);
                material = 0;
                for (size_t i = 1; i < materials.size(); i++) if (materials[i].name == name) material = int(i);
                wheel_material = is_wheel(name);
            } else if (kind == "f") {
                struct Index { int p = 0, t = 0, n = 0; };
                std::vector<Index> polygon;
                std::string item;
                while (words >> item && polygon.size() < 64) {
                    Index index;
                    int* const parts[] = { &index.p, &index.t, &index.n };
                    const size_t sizes[] = { points.size(), places.size(), normals.size() };
                    size_t from = 0;
                    for (int part = 0; part < 3 && from <= item.size(); part++) {
                        const size_t to = std::min(item.find('/', from), item.size());
                        int value = 0;
                        if (to > from) value = int(std::strtol(item.substr(from, to - from).c_str(), nullptr, 10));
                        if (value < 0) value += int(sizes[part]) + 1; // From the end
                        if (value < 0 || size_t(value) > sizes[part]) return "a face uses something that doesn't exist";
                        *parts[part] = value;
                        from = to + 1;
                    }
                    if (index.p == 0) return "a face uses something that doesn't exist";
                    polygon.push_back(index);
                }
                if (wheel_object || wheel_material) {
                    for (const Index& index : polygon) wheel_points.push_back(points[index.p - 1]);
                    continue;
                }
                for (size_t i = 1; i + 1 < polygon.size(); i++) {
                    if (faces.size() >= kMaxFaces) return "it has more than " + std::to_string(kMaxFaces) + " triangles";
                    Face face;
                    face.material = material;
                    bool complete = true;
                    const Index corners[] = { polygon[0], polygon[i], polygon[i + 1] };
                    for (int k = 0; k < 3; k++) {
                        face.c[k].p = points[corners[k].p - 1];
                        if (corners[k].t > 0) { face.c[k].u = places[corners[k].t - 1][0]; face.c[k].v = places[corners[k].t - 1][1]; }
                        if (corners[k].n > 0) face.c[k].n = normals[corners[k].n - 1]; else complete = false;
                    }
                    faces.push_back(face);
                    has_normals.push_back(complete);
                    face_points.push_back({ corners[0].p - 1, corners[1].p - 1, corners[2].p - 1 });
                }
            }
        }
        if (faces.empty()) return "the model has no faces";

        // Without normals in the file: round the edges that turn less than 45 degrees, and leave the others sharp.
        std::vector<Vec> flat(faces.size());
        std::vector<std::vector<int>> around(points.size());
        for (size_t i = 0; i < faces.size(); i++) {
            flat[i] = cross(faces[i].c[1].p - faces[i].c[0].p, faces[i].c[2].p - faces[i].c[0].p);
            for (int p : face_points[i]) around[p].push_back(int(i));
        }
        for (size_t i = 0; i < faces.size(); i++) {
            if (has_normals[i]) continue;
            const Vec own = unit(flat[i]);
            for (int k = 0; k < 3; k++) {
                Vec sum;
                const auto& others = around[face_points[i][k]];
                for (size_t j = 0; j < others.size() && j < 64; j++) if (dot(unit(flat[others[j]]), own) > 0.7f) sum = sum + flat[others[j]];
                faces[i].c[k].n = dot(sum, sum) > 0.0f ? unit(sum) : own;
            }
        }

        // The pictures first. The plain colors share tiles of 16.
        Shape& shape = car.shape;
        std::vector<Picture> pictures(materials.size());
        std::vector<bool> used(materials.size());
        for (const Face& face : faces) used[face.material] = true;
        const std::string common = word("texture", "");
        std::vector<int> plain;
        for (size_t i = 0; i < materials.size(); i++) {
            if (!used[i]) continue;
            std::string image = materials[i].image;
            if (image.empty()) image = common;
            if (image.empty() && i == 0) for (const char* name : { "texture.png", "texture.jpg" }) if (pictures[i].first < 0) pictures[i] = add_picture(source, name, shape.tiles);
            if (!image.empty()) pictures[i] = add_picture(source, image, shape.tiles);
            if (pictures[i].first < 0) plain.push_back(int(i));
        }
        for (size_t i = 0; i < plain.size(); i += 16) {
            std::vector<std::array<uint8_t, 3>> pixels(kTile * kTile);
            const int tile = int(shape.tiles.size());
            for (int y = 0; y < kTile; y++) for (int x = 0; x < kTile; x++) {
                const size_t k = std::min(i + size_t(y / 16 * 4 + x / 16), plain.size() - 1);
                for (int c = 0; c < 3; c++) pixels[y * kTile + x][c] = uint8_t(std::clamp(materials[plain[k]].color[c], 0.0f, 1.0f) * 255.0f);
            }
            shape.tiles.push_back(make_tile(pixels));
            for (size_t k = i; k < std::min(i + 16, plain.size()); k++) {
                const float u = (float((k - i) % 4) + 0.5f) / 4.0f, v = 1.0f - (float((k - i) / 4) + 0.5f) / 4.0f;
                pictures[plain[k]].first = tile;
                for (Face& face : faces) if (face.material == plain[k]) for (Corner& c : face.c) { c.u = u; c.v = v; }
            }
        }
        shape.low = shape.high = faces[0].c[0].p;
        for (const Face& face : faces) {
            for (const Corner& c : face.c) {
                shape.low = { std::min(shape.low.x, c.p.x), std::min(shape.low.y, c.p.y), std::min(shape.low.z, c.p.z) };
                shape.high = { std::max(shape.high.x, c.p.x), std::max(shape.high.y, c.p.y), std::max(shape.high.z, c.p.z) };
            }
            if (!add_face(face, pictures[face.material], shape.faces)) return "too many triangles once the textures are cut (the limit is " + std::to_string(kMaxDrawn) + ")";
        }
        if (shape.high.z - shape.low.z < 1e-6f || shape.high.x - shape.low.x < 1e-6f) return "the model is flat";
        std::stable_sort(shape.faces.begin(), shape.faces.end(), [](const Drawn& a, const Drawn& b) { return a.tile < b.tile; });
        shape.scale = float(std::clamp(number("scale", 1.0), 0.25, 3.0));

        // The wheels of the file tell where to put the ones of the game.
        const float middle_x = (shape.low.x + shape.high.x) / 2, middle_z = (shape.low.z + shape.high.z) / 2;
        Vec low[4], high[4];
        bool found[4] = {};
        for (const Vec& p : wheel_points) {
            const int k = (p.z < middle_z ? 2 : 0) + (p.x > middle_x ? 1 : 0);
            if (!found[k]) { low[k] = high[k] = p; found[k] = true; }
            low[k] = { std::min(low[k].x, p.x), std::min(low[k].y, p.y), std::min(low[k].z, p.z) };
            high[k] = { std::max(high[k].x, p.x), std::max(high[k].y, p.y), std::max(high[k].z, p.z) };
        }
        shape.wheels = found[0] && found[1] && found[2] && found[3];
        for (int k = 0; k < 4; k++) shape.wheel[k] = (low[k] + high[k]) * 0.5f;

        // The color of the car is the one that covers most of its surface, without counting the greys.
        std::map<int, float> area;
        for (const Drawn& face : shape.faces) {
            const Vec size = cross(face.c[1].p - face.c[0].p, face.c[2].p - face.c[0].p);
            const Tile& tile = shape.tiles[face.tile];
            const int x = std::clamp(int((face.c[0].u + face.c[1].u + face.c[2].u) / 3), 0, kTile - 1), y = std::clamp(int((face.c[0].v + face.c[1].v + face.c[2].v) / 3), 0, kTile - 1);
            const uint8_t pair = tile.pixels[(y * kTile + x) / 2];
            const int color = tile.colors[(x & 1) ? pair & 15 : pair >> 4];
            const int r = color >> 11, g = color >> 6 & 31, b = color >> 1 & 31;
            area[(r >> 2) << 6 | (g >> 2) << 3 | b >> 2] += std::sqrt(dot(size, size)) * (0.15f + float(std::max({ r, g, b }) - std::min({ r, g, b })) / 31.0f);
        }
        const int best = std::max_element(area.begin(), area.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
        const auto part = [&](int shift) { return uint32_t((best >> shift & 7) * 255 / 7); };
        car.info.color = part(6) << 16 | part(3) << 8 | part(0);
        car.info.triangles = int(shape.faces.size());
        std::string photo = word("photo", "");
        if (photo.empty()) for (const char* name : { "photo.png", "photo.jpg" }) if (car.photo.pixels.empty()) read_photo(source, name, car.photo);
        if (!photo.empty()) read_photo(source, photo, car.photo);
        return {};
    }

    // From here on, the model for the game. Its memory only has 8 MB and is full, so the cars go above.
    constexpr uint32_t kRoom = 0x80B00000, kRoomSize = 0x130000; // For each player
    constexpr float kUnit = 256.0f; // The places of the pieces have 8 bits more than the points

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

    struct Point {
        int16_t p[3], t[2];
        int8_t n[3];
        bool operator==(const Point& o) const { return std::memcmp(p, o.p, sizeof(p)) == 0 && std::memcmp(t, o.t, sizeof(t)) == 0 && std::memcmp(n, o.n, sizeof(n)) == 0; }
    };

    // A model with its list for the graphics chip, and copies of it that only change the colors. Returns their addresses.
    // Each entry of colors has the ones of all the tiles.
    std::vector<uint32_t> build_model(Builder& out, const std::vector<Drawn>& faces, const std::vector<uint32_t>& pixels, const std::vector<std::vector<uint32_t>>& colors, float scale, Vec move) {
        struct Command { uint32_t a, b; int tile = -1; };
        std::vector<Command> list = { { 0xE7000000, 0 }, { 0xE200001C, 0x00553078 }, { 0xE3000A01, 0 }, { 0xD9FBFFFF, 0 }, { 0xD9FFFFFF, 0x00020400 }, { 0xFC127E24, 0xFFFFF3F9 }, { 0xD7000002, 0xFFFFFFFF } };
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
                    { 0xFD500000, pixels[tile] & 0xFFFFFF }, { 0xF5500000, 0x07098260 }, { 0xE6000000, 0 }, { 0xF3000000, 0x073FF000 }, { 0xE7000000, 0 }, { 0xF5400800, 0x00098260 }, { 0xF2000000, 0x000FC0FC } });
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
            out.word(first_point);
            out.word(out.here() + 16);
            out.word(0);
            out.word(0);
            out.word(0x08000000 | std::min(uint32_t(radius), 0xFFFFu));
            for (const Command& command : list) { out.word(command.a); out.word(command.tile < 0 ? command.b : own[command.tile] & 0xFFFFFF); }
        }
        return made;
    }

    gpr place(uint32_t address) { return (gpr)(int32_t)address; }

    // The car of the base with another body. Everything that isn't the body stays: the wheels, the places of the weapons and the special one.
    bool build(uint8_t* rdram, const Loaded& car, uint32_t room, gpr model) {
        const gpr file = MEM_W(0, model);
        const int models = MEM_W(0, file), pieces = MEM_W(0x18, file);
        if (models <= 0 || models > 500 || pieces <= 0 || pieces > 500) return false;
        constexpr int kSize = 28;
        const auto piece = [&](int i) { return file + 0x1C + i * kSize; };
        const auto kind = [&](int i) { return MEM_HU(0, piece(i)); };
        const auto next = [&](int i) { const int n = MEM_HU(0x18, piece(i)); return n < pieces ? n : -1; };
        const auto child = [&](int i) { const int n = MEM_HU(0x1A, piece(i)); return n < pieces ? n : -1; };
        const int kBody = models, kDamaged = models + 1, kBurnt = models + 2, kEmpty = models + 3;

        // What each piece draws now: -1, the same.
        std::vector<int> other(pieces, -1);
        Vec low{ 1e9f, 1e9f, 1e9f }, high{ -1e9f, -1e9f, -1e9f };
        int front_piece = -1, anchors[4] = { -1, -1, -1, -1 };
        const auto where = [&](int i) { return Vec{ MEM_W(4, piece(i)) / kUnit, MEM_W(8, piece(i)) / kUnit, MEM_W(12, piece(i)) / kUnit }; };
        const auto measure = [&](int i) {
            const int number = kind(i) & 0x7FF;
            if (number >= models) return;
            const gpr drawn = MEM_W(number * 4, MEM_W(4, file)), points = MEM_W(4, drawn);
            const Vec at = where(i);
            // Each model has its own scale. Ours use 8 bits.
            const float unit = std::ldexp(1.0f, 8 - (MEM_BU(0x14, drawn) & 31));
            for (int k = 0; k < MEM_W(0, drawn); k++) {
                const Vec p = at + Vec{ float(MEM_H(k * 16, points)), float(MEM_H(k * 16 + 2, points)), float(MEM_H(k * 16 + 4, points)) } * unit;
                low = { std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z) };
                high = { std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z) };
            }
        };
        // The one of the menu is simpler: the body is the first piece, and the others hang from it.
        const bool menu = kind(0) < models;
        if (menu) {
            measure(0);
            low = low - where(0);
            high = high - where(0);
            front_piece = 0;
            other[0] = kBody;
        }
        int limit = pieces;
        for (int i = child(0); i >= 0 && limit-- > 0; i = next(i)) {
            const int type = kind(i) >> 12, id = MEM_HU(0x16, piece(i));
            if (kind(i) >= 0x8000 && kind(i) <= 0x8003 && anchors[kind(i) & 3] < 0) anchors[kind(i) & 3] = i;
            if (type == 0xC) other[i] = kBody;  // Seen from far away
            if (type == 0xF) other[i] = kBurnt; // What is left of it, with the places where its pieces jump
            if (menu && kind(i) < models) other[i] = kEmpty;
            if (menu || type != 0 || id > 2 || (kind(i) & 0x7FF) >= models) continue;
            // One of the three parts of the body: all of ours goes in the first one.
            measure(i);
            const bool first = id == 0 && front_piece < 0;
            if (first) front_piece = i;
            other[i] = first ? kBody : kEmpty;
            std::vector<int> below;
            if (child(i) >= 0) below.push_back(child(i));
            for (int turns = 0; !below.empty() && turns < pieces; turns++) {
                const int k = below.back();
                below.pop_back();
                const int below_type = kind(k) >> 12;
                if (below_type == 0 || below_type == 0xF) other[k] = first && below_type == 0xF ? kDamaged : kEmpty;
                if (next(k) >= 0) below.push_back(next(k));
                if (child(k) >= 0) below.push_back(child(k));
            }
        }
        if (front_piece < 0) return false;

        const Shape& shape = car.shape;
        const float scale = (high.z - low.z) / (shape.high.z - shape.low.z) * shape.scale;
        float axle = 0.0f; // Height of the wheels of the base
        for (int a : anchors) if (a >= 0) axle += MEM_W(8, piece(a)) / kUnit / 4.0f;
        Vec move{ -(shape.low.x + shape.high.x) / 2 * scale, high.y - shape.high.y * scale, (low.z + high.z) / 2 - (shape.low.z + shape.high.z) / 2 * scale };
        if (shape.wheels) move.y = axle - (shape.wheel[0].y + shape.wheel[1].y + shape.wheel[2].y + shape.wheel[3].y) / 4 * scale;

        Builder out(room + 16);
        for (int i = 0; i < 0x1C + pieces * kSize; i += 4) out.word(uint32_t(MEM_W(i, file)));
        const uint32_t start = room + 16;
        for (int i = 0; i < pieces; i++) {
            if (other[i] < 0) continue;
            const uint32_t at = start + 0x1C + i * kSize;
            if (other[i] == kBurnt || (other[i] == kBody && i != front_piece)) {
                // The body is made for the place of the front piece.
                for (int k = 4; k < 16; k += 4) out.set(at + k, uint32_t(MEM_W(k, piece(front_piece))));
                out.set(at + 16, 0);
                out.set(at + 20, uint32_t(MEM_HU(0x16, piece(i))));
            }
            out.set(at, uint32_t((kind(i) & 0xF800) | other[i]) << 16 | uint32_t(MEM_HU(2, piece(i))));
        }
        const float wide = (shape.high.x - shape.low.x) * scale / (high.x - low.x);
        for (int k = 0; k < 4; k++) {
            if (anchors[k] < 0) continue;
            const gpr from = piece(anchors[k]);
            const uint32_t at = start + 0x1C + anchors[k] * kSize;
            Vec p{ MEM_W(4, from) / kUnit * wide, MEM_W(8, from) / kUnit, MEM_W(12, from) / kUnit * shape.scale };
            if (shape.wheels) p = shape.wheel[k] * scale + move;
            out.set(at + 4, uint32_t(int32_t(p.x * kUnit)));
            out.set(at + 8, uint32_t(int32_t(p.y * kUnit)));
            out.set(at + 12, uint32_t(int32_t(p.z * kUnit)));
        }
        const uint32_t table = out.here();
        for (int i = 0; i < models; i++) out.word(uint32_t(MEM_W(i * 4, MEM_W(4, file))));
        for (int i = models; i <= kEmpty; i++) out.word(0);
        out.set(start, uint32_t(kEmpty + 1));
        out.set(start + 4, table);
        std::vector<uint32_t> pixels;
        std::vector<std::vector<uint32_t>> colors(3); // As new, damaged and burnt
        for (const Tile& tile : shape.tiles) {
            out.align();
            for (int state = 0; state < 3; state++) {
                colors[state].push_back(out.here());
                for (uint16_t color : tile.colors) {
                    int c[3] = { color >> 11, color >> 6 & 31, color >> 1 & 31 };
                    const int grey = (c[0] * 2 + c[1] * 5 + c[2]) / 8;
                    for (int& v : c) v = state == 0 ? v : state == 1 ? (v * 2 + grey) / 4 : grey / 4;
                    out.half(c[0] << 11 | c[1] << 6 | c[2] << 1 | 1);
                }
            }
            out.align();
            pixels.push_back(out.here());
            out.bytes.insert(out.bytes.end(), std::begin(tile.pixels), std::end(tile.pixels));
        }
        const auto bodies = build_model(out, shape.faces, pixels, colors, scale, menu ? move : move - where(front_piece));
        for (int i = 0; i < 3; i++) out.set(table + (models + i) * 4, bodies[i]);
        out.set(table + kEmpty * 4, build_model(out, {}, {}, { {} }, 1.0f, {})[0]);
        if (out.bytes.size() + 16 > kRoomSize) return false;

        for (size_t i = 0; i < out.bytes.size(); i++) MEM_B(i, place(start)) = int8_t(out.bytes[i]);
        // The animations and the sound of the base
        MEM_W(0, place(room)) = int32_t(start);
        MEM_W(4, place(room)) = MEM_W(4, model);
        MEM_W(8, place(room)) = MEM_W(8, model);
        return true;
    }
}

namespace v8::mods {
    // For tests: V8_CAR=name,name chooses the ones of the first players.
    static void force_cars() {
        std::string wanted;
        if (const char* text = std::getenv("V8_CAR")) wanted = text;
#ifdef __ANDROID__
        char prop[PROP_VALUE_MAX] = {};
        if (__system_property_get("debug.v8.car", prop) > 0) wanted = prop;
#endif
        std::istringstream names(wanted);
        std::string name;
        g_forced = false;
        for (int player = 0; std::getline(names, name, ','); player++) choose(player, find(name));
        g_forced = !wanted.empty();
    }

    // Reads and checks a car. Returns an explanation if it can't be used.
    static std::string prepare(Source& source, const std::string& id, Known& known, uint64_t& mark, std::string& data) {
        auto car = std::make_shared<Loaded>();
        car->info.id = id;
        try {
            if (!plain_name(id)) return "the name of the folder isn't valid";
            if (const std::string problem = read_car(source, *car); !problem.empty()) return problem;
        } catch (const std::exception& e) {
            return e.what();
        }
        data = pack(id, source.used);
        for (const auto& [name, content] : source.used) known.files.push_back(name);
        mark = fingerprint(data);
        known.size = uint32_t(data.size());
        known.car = std::move(car);
        return {};
    }

    static void show(const std::vector<uint64_t>& list) {
        g_loaded.clear();
        g_cars.clear();
        std::fill(std::begin(g_chosen), std::end(g_chosen), -1);
        for (const uint64_t mark : list) {
            const auto it = g_known.find(mark);
            if (it == g_known.end()) continue;
            g_loaded.push_back(it->second.car);
            g_cars.push_back(it->second.car->info);
        }
        force_cars();
        fflush(stderr);
    }

    int load(const std::filesystem::path& folder, const std::filesystem::path& cache) {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_known.clear();
        g_own.clear();
        g_cache = cache;
        const auto start = std::chrono::steady_clock::now();
        std::error_code error;
        std::vector<std::pair<std::string, std::filesystem::path>> folders;
        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            const auto id = it->path().filename().u8string(); // char8_t in C++20
            std::error_code other; // One folder that can't be read doesn't hide the next ones
            if (it->is_directory(other)) folders.push_back({ std::string(id.begin(), id.end()), it->path() });
            else if (other) fprintf(stderr, "[Mods] %s can't be read: %s\n", std::string(id.begin(), id.end()).c_str(), other.message().c_str());
        }
        std::sort(folders.begin(), folders.end());
        for (const auto& [id, path] : folders) {
            Source source{ path };
            Known known;
            known.folder = path;
            uint64_t mark = 0;
            std::string data;
            if (const std::string problem = prepare(source, id, known, mark, data); !problem.empty()) {
                fprintf(stderr, "[Mods] %s: %s\n", id.c_str(), problem.c_str());
                continue;
            }
            const Loaded& car = *known.car;
            fprintf(stderr, "[Mods] %s: \"%s\", base %s, %d triangles, %zu textures, color %06X%s\n", id.c_str(), car.info.name.c_str(), kBases[car.info.base],
                    car.info.triangles, car.shape.tiles.size(), car.info.color, car.shape.wheels ? ", with places for the wheels" : "");
            if (g_known.emplace(mark, std::move(known)).second) g_own.push_back(mark);
        }
        if (!folders.empty()) {
            const auto time = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
            fprintf(stderr, "[Mods] %zu cars read in %d ms\n", g_own.size(), int(time.count()));
        }
        show(g_own);
        return int(g_cars.size());
    }

    void use(const std::vector<uint64_t>& list) {
        std::lock_guard<std::mutex> lock(g_mutex);
        show(list);
        fprintf(stderr, "[Mods] %zu cars in this match\n", g_cars.size());
    }

    // Package that another player has shared. It only becomes a car if it is what it says and has nothing else inside.
    static std::string accept(uint64_t mark, const std::string& data) {
        std::string id, again;
        Files files;
        if (fingerprint(data) != mark || !unpack(data, id, files)) return "the package isn't valid";
        Source source;
        source.files = &files;
        Known known;
        uint64_t same = 0;
        if (std::string problem = prepare(source, id, known, same, again); !problem.empty()) return problem;
        if (same != mark) return "it has files that aren't of the car";
        fprintf(stderr, "[Mods] shared car: %s, %d triangles, %u KB\n", id.c_str(), known.car->info.triangles, known.size / 1024);
        std::lock_guard<std::mutex> lock(g_mutex);
        g_known.emplace(mark, std::move(known));
        return {};
    }

    static std::filesystem::path cached(uint64_t mark) {
        char name[32];
        std::snprintf(name, sizeof(name), "%016llx.v8car", static_cast<unsigned long long>(mark));
        return g_cache / name;
    }

    // Makes room for a new package, starting with the ones that haven't been used for the longest time.
    static void trim_cache(size_t coming) {
        struct Old { std::filesystem::file_time_type time; std::filesystem::path path; uint64_t size; };
        std::vector<Old> files;
        uint64_t total = coming;
        std::error_code error;
        for (std::filesystem::directory_iterator it(g_cache, error), end; !error && it != end; it.increment(error)) {
            std::error_code e;
            if (it->path().extension() != ".v8car" || !it->is_regular_file(e)) continue;
            files.push_back({ it->last_write_time(e), it->path(), uint64_t(it->file_size(e)) });
            total += files.back().size;
        }
        std::sort(files.begin(), files.end(), [](const Old& a, const Old& b) { return a.time < b.time; });
        for (const Old& file : files) {
            if (total <= kMaxCache) break;
            if (std::filesystem::remove(file.path, error)) total -= file.size;
        }
    }

    std::vector<Shared> shared() {
        std::lock_guard<std::mutex> lock(g_mutex);
        std::vector<Shared> list;
        for (const uint64_t mark : g_own) list.push_back({ mark, g_known[mark].size });
        return list;
    }

    bool has(uint64_t mark) {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_known.count(mark) != 0) return true;
        }
        std::string data;
        if (g_cache.empty() || !Source::read_whole(cached(mark), kMaxPackage, data) || !accept(mark, data).empty()) return false;
        std::error_code error;
        std::filesystem::last_write_time(cached(mark), std::filesystem::file_time_type::clock::now(), error);
        return true;
    }

    bool package(uint64_t mark, std::string& data) {
        std::string id;
        std::vector<std::string> files;
        std::filesystem::path folder;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            const auto it = g_known.find(mark);
            if (it == g_known.end()) return false;
            folder = it->second.folder;
            files = it->second.files;
            id = it->second.car->info.id;
        }
        if (folder.empty()) {
            if (!Source::read_whole(cached(mark), kMaxPackage, data)) return false;
        } else {
            Source source{ folder };
            for (const std::string& name : files) if (std::string content; !source.read(name, content)) return false;
            data = pack(id, source.used);
        }
        return fingerprint(data) == mark; // Somebody may have changed its files
    }

    bool receive(uint64_t mark, const std::string& data) {
        const std::string problem = accept(mark, data);
        if (!problem.empty()) {
            fprintf(stderr, "[Mods] a shared car was refused: %s\n", problem.c_str());
            return false;
        }
        std::error_code error;
        std::filesystem::create_directories(g_cache, error);
        trim_cache(data.size());
        // It only gets its name once it's complete.
        const std::filesystem::path path = cached(mark);
        std::filesystem::path part = path;
        part += ".part";
        std::ofstream(part, std::ios::binary).write(data.data(), std::streamsize(data.size()));
        std::filesystem::rename(part, path, error);
        return true;
    }

    void offer(const std::filesystem::path& folder, const std::filesystem::path& cache) {
        load(folder, cache);
        net::Library library;
        for (const Shared& car : shared()) library.own.push_back({ car.mark, car.size });
        library.has = has;
        library.read = package;
        library.add = receive;
        net::set_library(std::move(library));
    }

    const std::vector<Car>& cars() { return g_cars; }

    int find(const std::string& id) {
        for (size_t i = 0; i < g_cars.size(); i++) if (g_cars[i].id == id) return int(i);
        return -1;
    }

    void choose(int player, int car) { if (!g_forced && player >= 0 && player < 4) g_chosen[player] = car < int(g_cars.size()) ? car : -1; }
    int chosen(int player) { return player >= 0 && player < 4 ? g_chosen[player] : -1; }

    uint32_t build_car(uint8_t* rdram, int car, int place, uint64_t model) {
        if (car < 0 || car >= int(g_loaded.size()) || place < 0 || place >= 4) return 0;
        const uint32_t room = kRoom + uint32_t(place) * kRoomSize;
        return build(rdram, *g_loaded[car], room, model) ? room : 0;
    }

    uint32_t sound_bank(int place) { return kSounds + uint32_t(place) * kSoundsSize; }

    // The sound library of the game (libmus) finds everything through the header of a bank: which orders each sound has, and which
    // wave they use. These ones have the same orders as the original ones, with waves without compression.
    void build_sounds(uint8_t* rdram, int car, int place) {
        if (car < 0 || car >= int(g_loaded.size()) || place < 0 || place >= 4) return;
        const uint32_t bank = sound_bank(place), waves = bank + 0x40, table = bank + 0x80, tones = bank + 0x90, list = bank + 0xA0, wave = bank + 0xB0, loop = bank + 0x100, orders = bank + 0x140;
        const auto at = [](uint32_t address) { return static_cast<gpr>(static_cast<int32_t>(address)); };
        const auto set = [&](uint32_t address, uint32_t value) { MEM_W(0, at(address)) = int32_t(value); };
        for (uint32_t i = 0; i < kSoundsStart; i += 4) set(bank + i, 0);
        const uint32_t header[] = { 3, 3, 3, 1, waves, table };
        for (int i = 0; i < 6; i++) set(bank + i * 4, header[i]);
        const char name[] = "N64 PtrTablesV2";
        for (int i = 0; i < 16; i++) MEM_B(i, at(waves)) = name[i];
        set(waves + 0x10, 0x80000000);
        set(waves + 0x20, 3);
        set(waves + 0x24, tones + 0xC); // Not used: the notes of a keyboard
        set(waves + 0x28, tones);
        set(waves + 0x2C, list);
        uint32_t data = bank + kSoundsStart;
        for (int i = 0; i < 3; i++) {
            const Wave& own = g_loaded[car]->sounds[i];
            MEM_H(i * 2, at(table)) = int16_t(i);
            set(bank + 0x18 + i * 8, orders + i * 0x20);
            set(bank + 0x1C + i * 8, 100); // Priority
            set(list + i * 4, wave + i * 0x18);
            if (own.samples.empty()) continue;
            // The orders play the note 48, and the game runs at 22050 Hz.
            const float tone = float(12.0 * std::log2(own.rate / 22050.0) - 48.0);
            uint32_t raw = 0;
            std::memcpy(&raw, &tone, 4);
            set(tones + i * 4, raw);
            const uint32_t size = uint32_t(own.samples.size());
            set(wave + i * 0x18, data);
            set(wave + i * 0x18 + 4, size * 2);
            set(wave + i * 0x18 + 8, 0x01010000); // Without compression
            if (i == ENGINE) {
                set(wave + i * 0x18 + 12, loop);
                set(loop + 4, size);
                set(loop + 8, 0xFFFFFFFF);
            }
            const int length = i == ENGINE ? 0x7FFF : int(double(size) / own.rate * 96.0) + 2; // 96 steps per second
            const uint8_t sequence[] = { 0x81, uint8_t(i), 0x84, 1, 0x7F, 1, 0x7F, 1, 0x7F, 1, 48, uint8_t(0x80 | length >> 8), uint8_t(length), 0x80 };
            for (size_t k = 0; k < sizeof(sequence); k++) MEM_B(k, at(orders + i * 0x20)) = int8_t(sequence[k]);
            for (uint32_t k = 0; k < size; k++) MEM_H(k * 2, at(data)) = own.samples[k];
            data += (size * 2 + 31) & ~15u;
        }
    }

    void paint_photo(uint8_t* rdram, int car, uint64_t image) {
        if (car < 0 || car >= int(g_loaded.size()) || g_loaded[car]->photo.pixels.empty() || image == 0) return;
        const Photo& photo = g_loaded[car]->photo;
        // The game keeps the photos in squares of 16 pixels, one after the other.
        const int width = MEM_HU(4, image), height = MEM_HU(6, image), across = (width + 15) / 16;
        if (width < 1 || height < 1 || width > 640 || height > 480) return;
        // It fills the space, and what is left over is cut.
        const float scale = std::min(float(photo.width) / width, float(photo.height) / height);
        const float left = (photo.width - width * scale) / 2, top = (photo.height - height * scale) / 2;
        // Two pixels share their color: U, light of the first one, V, light of the second one.
        const auto byte = [](float v) { return int8_t(uint8_t(std::clamp(v, 0.0f, 255.0f) + 0.5f)); };
        for (int y = 0; y < height; y++) for (int x = 0; x < width; x += 2) {
            Vec color[2];
            float light[2];
            for (int k = 0; k < 2; k++) {
                const auto c = average(photo.pixels.data(), photo.width, photo.height, int(left + (x + k) * scale), int(top + y * scale), int(left + (x + k + 1) * scale), int(top + (y + 1) * scale));
                color[k] = { float(c[0]), float(c[1]), float(c[2]) };
                light[k] = dot(color[k], { 0.299f, 0.587f, 0.114f });
            }
            const Vec both = (color[0] + color[1]) * 0.5f;
            const float middle = (light[0] + light[1]) * 0.5f;
            const int place = 8 + ((y / 16 * across + x / 16) * 256 + (y % 16) * 16 + x % 16) * 2;
            MEM_B(place, image) = byte((both.z - middle) * 0.564f + 128.0f);
            MEM_B(place + 1, image) = byte(light[0]);
            MEM_B(place + 2, image) = byte((both.x - middle) * 0.713f + 128.0f);
            MEM_B(place + 3, image) = byte(light[1]);
        }
    }
}

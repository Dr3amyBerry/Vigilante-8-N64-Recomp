// Reads the files of a car: .obj, images, sounds and car.json. Everything may come from another person, so it's all checked.
// The format is explained in docs/COCHES_PROPIOS.md.

#include "v8_car.h"
#include "v8_script.h"
#include "json/json.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 4096
#include "stb/stb_image.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace v8::car {
    constexpr size_t kMaxPoints = 60000, kMaxFaces = 20000;

    std::string lower(std::string text) {
        for (char& c : text) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        return text;
    }

    bool plain_name(const std::string& name) {
        if (name.empty() || name.size() > kMaxName || name[0] == '.' || name[0] == ' ' || name.back() == '.' || name.back() == ' ') return false;
        for (unsigned char c : name) if (c < 0x20 || c == 0x7F || std::strchr("/\\:*?\"<>|", c) != nullptr) return false;
        return true;
    }

    bool file_name(const std::string& name) {
        const size_t dot = name.rfind('.');
        if (!plain_name(name) || dot == std::string::npos) return false;
        const std::string kind = lower(name.substr(dot + 1));
        for (const char* known : { "obj", "mtl", "json", "png", "jpg", "jpeg", "tga", "bmp", "wav", "lua" }) if (kind == known) return true;
        return false;
    }

    bool read_whole(const std::filesystem::path& path, size_t limit, std::string& data) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size > limit) return false;
        std::ifstream file(path, std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return data.size() == size;
    }

    bool Source::read(const std::string& wanted, std::string& data) {
        // Only files of the folder of the car: a name can't take us anywhere else.
        const std::string name = wanted.substr(wanted.find_last_of("/\\") + 1);
        if (!file_name(name) || (used.size() >= kMaxFiles && used.count(name) == 0)) return false;
        if (files != nullptr) {
            const auto it = files->find(name);
            if (it == files->end()) return false;
            data = it->second;
        } else {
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
            if (!read_whole(path, kMaxFile, data)) return false;
        }
        used[name] = data;
        return true;
    }

    uint64_t fingerprint(const std::string& data) {
        uint64_t value = 0xCBF29CE484222325;
        for (unsigned char c : data) value = (value ^ c) * 0x100000001B3;
        return value;
    }

    static std::string rest_of(std::istringstream& line) {
        std::string text;
        std::getline(line, text);
        const size_t from = text.find_first_not_of(" \t\r"), to = text.find_last_not_of(" \t\r");
        return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
    }

    static void read_materials(const Reader& read, const std::string& name, std::vector<Material>& materials) {
        std::string text;
        if (!read(name, text)) return;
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
    // holes: the pixels where nothing is drawn. They take one of the colors.
    static Tile make_tile(std::vector<std::array<uint8_t, 3>> pixels, const std::vector<bool>& holes = {}) {
        const bool some = std::find(holes.begin(), holes.end(), true) != holes.end();
        if (some) {
            // The color of the image where it's transparent can be anything, and would be seen in the edges.
            uint64_t sum[3] = {}, seen = 0;
            for (size_t i = 0; i < pixels.size(); i++) if (!holes[i]) { seen++; for (int c = 0; c < 3; c++) sum[c] += pixels[i][c]; }
            for (size_t i = 0; i < pixels.size(); i++) if (holes[i]) for (int c = 0; c < 3; c++) pixels[i][c] = uint8_t(seen > 0 ? sum[c] / seen : 0);
        }
        const int most = some ? 15 : 16;
        Vec colors[16];
        const auto value = [&](size_t i) { return Vec{ float(pixels[i][0]), float(pixels[i][1]), float(pixels[i][2]) }; };
        // Each new color is the pixel that is farthest from the ones that are already there.
        std::vector<float> distance(pixels.size(), 1e12f);
        size_t next = 0;
        int count = 0;
        for (; count < most; count++) {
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
        if (some) {
            Vec sum;
            for (size_t i = 0; i < pixels.size(); i++) if (holes[i]) { sum = value(i); chosen[i] = 15; }
            tile.colors[15] = uint16_t(part(sum.x) << 11 | part(sum.y) << 6 | part(sum.z) << 1);
        }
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

    bool read_image(const std::string& data, Image& image) {
        const auto* bytes = reinterpret_cast<const stbi_uc*>(data.data());
        int width = 0, height = 0, channels = 0;
        if (data.size() > 0x7FFFFFFF || !stbi_info_from_memory(bytes, int(data.size()), &width, &height, &channels) || width > 4096 || height > 4096 || width < 1 || height < 1) return false;
        const bool clear = channels == 2 || channels == 4;
        stbi_uc* pixels = stbi_load_from_memory(bytes, int(data.size()), &width, &height, &channels, clear ? 4 : 3);
        if (pixels == nullptr) return false;
        const size_t count = size_t(width) * height;
        image = { width, height, {}, {} };
        if (!clear) image.pixels.assign(pixels, pixels + count * 3);
        else {
            image.pixels.resize(count * 3);
            image.alpha.resize(count);
            for (size_t i = 0; i < count; i++) { std::memcpy(&image.pixels[i * 3], pixels + i * 4, 3); image.alpha[i] = pixels[i * 4 + 3]; }
        }
        stbi_image_free(pixels);
        return true;
    }

    static void read_photo(Source& source, const std::string& name, Photo& photo) {
        std::string data;
        Image image;
        if (!source.read(name, data) || !read_image(data, image)) return;
        // The one of the menu is small, so there's no need to keep a big one.
        const int part = std::max(1, std::max(image.width, image.height) / 256);
        photo.width = std::max(1, image.width / part);
        photo.height = std::max(1, image.height / part);
        const bool cut = std::count_if(image.alpha.begin(), image.alpha.end(), [](uint8_t a) { return a < 128; }) > int(image.alpha.size() / 50);
        for (int y = 0; y < photo.height; y++) for (int x = 0; x < photo.width; x++) {
            const auto pixel = average(image.pixels.data(), image.width, image.height, x * part, y * part, (x + 1) * part, (y + 1) * part);
            photo.pixels.insert(photo.pixels.end(), pixel.begin(), pixel.end());
            if (cut) photo.alpha.push_back(image.alpha[size_t(y * part + part / 2) * image.width + x * part + part / 2]);
        }
    }

    int tiles_for(int size) { return size <= 64 ? 1 : size <= 128 ? 2 : 4; }

    static Picture add_picture(Source& source, const std::string& name, std::vector<Tile>& tiles, bool clear) {
        Picture picture;
        std::string data;
        Image image;
        int channels = 0;
        if (!source.read(name, data) || !stbi_info_from_memory(reinterpret_cast<const stbi_uc*>(data.data()), int(data.size()), &image.width, &image.height, &channels)) return {};
        picture.across = tiles_for(image.width);
        picture.down = tiles_for(image.height);
        if (tiles.size() + size_t(picture.across * picture.down) > kMaxTiles) return {};
        const std::string mark = source.ready != nullptr ? std::to_string(fingerprint(data)) + (clear ? "c" : "") : std::string();
        if (source.ready != nullptr) if (const auto it = source.ready->find(mark); it != source.ready->end()) {
            picture.first = int(tiles.size());
            tiles.insert(tiles.end(), it->second.begin(), it->second.end());
            return picture;
        }
        if (!read_image(data, image)) return {};
        picture.first = int(tiles.size());
        const int full_width = picture.across * kTile, full_height = picture.down * kTile;
        for (int row = 0; row < picture.down; row++) for (int column = 0; column < picture.across; column++) {
            std::vector<std::array<uint8_t, 3>> pixels(kTile * kTile);
            std::vector<bool> holes(clear && !image.alpha.empty() ? pixels.size() : 0);
            for (int y = 0; y < kTile; y++) for (int x = 0; x < kTile; x++) {
                const int a = column * kTile + x, b = row * kTile + y;
                if (!holes.empty()) holes[y * kTile + x] = image.alpha[size_t((b * 2 + 1) * image.height / (full_height * 2)) * image.width + (a * 2 + 1) * image.width / (full_width * 2)] < 128;
                pixels[y * kTile + x] = average(image.pixels.data(), image.width, image.height, a * image.width / full_width, b * image.height / full_height, (a + 1) * image.width / full_width, (b + 1) * image.height / full_height);
            }
            tiles.push_back(make_tile(pixels, holes));
        }
        if (source.ready != nullptr) source.ready->emplace(mark, std::vector<Tile>(tiles.begin() + picture.first, tiles.end()));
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
        for (const char* word : { "steering", "volante" }) if (text.find(word) != std::string::npos) return false;
        for (const char* word : { "wheel", "rueda", "tire", "tyre", "llanta" }) if (text.find(word) != std::string::npos) return true;
        return false;
    }

    Use use_of(const Part& part) {
        if (is_wheel(part.object) || is_wheel(part.material)) return WHEEL_USE;
        const auto starts = [&](std::initializer_list<const char*> words) {
            for (const std::string* name : { &part.object, &part.material }) for (const char* word : words) if (lower(*name).compare(0, std::strlen(word), word) == 0) return true;
            return false;
        };
        return starts({ "special", "especial", "weapon", "arma" }) ? GUN_USE : starts({ "shot", "disparo", "bullet" }) ? SHOT_USE : BODY_USE;
    }

    constexpr int kLongest[3] = { 10, 6, 6 }; // Seconds
    // The game raises the tone of the engine up to two octaves, and its library mutes what goes over 44100 Hz.
    constexpr int kFastest[3] = { 11025, 22050, 22050 }, kSlowest = 8000;

    // A WAV file without compression, as a single channel from -1 to 1
    static std::string read_wave(const std::string& data, int longest, std::vector<float>& samples, int& rate) {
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
    static std::vector<float> resample(const std::vector<float>& from, double step) {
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

    std::string shorten_sound(std::string& data, int kind) {
        std::vector<float> samples;
        int rate = 0;
        if (const std::string problem = read_wave(data, kLongest[kind], samples, rate); !problem.empty()) return problem;
        std::string made = "RIFF";
        const auto number = [&](uint32_t value, int bytes) { for (int i = 0; i < bytes; i++) made += char(value >> (8 * i)); };
        const uint32_t size = uint32_t(samples.size() * 2);
        number(36 + size, 4);
        made += "WAVEfmt ";
        for (const auto& [value, bytes] : { std::pair{ 16u, 4 }, { 1u, 2 }, { 1u, 2 }, { uint32_t(rate), 4 }, { uint32_t(rate) * 2, 4 }, { 2u, 2 }, { 16u, 2 } }) number(value, bytes);
        made += "data";
        number(size, 4);
        for (float s : samples) number(uint32_t(int32_t(std::lround(s * 32767.0f))), 2);
        data = std::move(made);
        return {};
    }

    static std::string read_sounds(Source& source, const std::string (&names)[3], Loaded& car) {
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

    // Words of a line, without making a copy of each one: a model can have a million lines.
    struct Words {
        const char* at;
        const char* end;
        static bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }
        std::string_view next() {
            while (at < end && blank(*at)) at++;
            const char* from = at;
            while (at < end && !blank(*at)) at++;
            return { from, size_t(at - from) };
        }
        std::string rest() {
            while (at < end && blank(*at)) at++;
            const char* to = end;
            while (to > at && blank(to[-1])) to--;
            return { at, to };
        }
        bool number(float& value) {
            const std::string_view word = next();
            char text[64], *stop = nullptr;
            if (word.empty() || word.size() >= sizeof(text)) return false;
            std::memcpy(text, word.data(), word.size());
            text[word.size()] = 0;
            const float read = std::strtof(text, &stop);
            if (stop == text || !std::isfinite(read)) return false;
            value = read;
            return true;
        }
    };

    std::string read_obj(const Reader& read, const std::string& name, size_t max_points, size_t max_faces, Model& model) {
        std::string text;
        if (!read(name, text)) return "there isn't a " + name + " that can be read";
        std::vector<Vec> points, normals;
        std::vector<std::array<float, 2>> places;
        std::map<std::pair<std::string, std::string>, int> parts;
        std::string object, material_name;
        int material = 0, part = -1;
        model.materials.assign(1, {});
        struct Index { int p = 0, t = 0, n = 0; };
        std::vector<Index> polygon;
        for (const char *line = text.data(), *const finish = line + text.size(); line < finish; ) {
            const char* stop = static_cast<const char*>(std::memchr(line, '\n', size_t(finish - line)));
            if (stop == nullptr) stop = finish;
            Words words{ line, stop };
            line = stop + 1;
            const std::string_view kind = words.next();
            if (kind == "v") {
                Vec v;
                if (!words.number(v.x) || !words.number(v.y) || !words.number(v.z) || !(std::abs(v.x) + std::abs(v.y) + std::abs(v.z) < 1e6f) || points.size() >= max_points) return "too many points, or one isn't valid";
                points.push_back(v);
            } else if (kind == "vn") {
                Vec v;
                if (words.number(v.x) && words.number(v.y)) words.number(v.z);
                normals.push_back(v);
            } else if (kind == "vt") {
                std::array<float, 2> t = {};
                if (words.number(t[0])) words.number(t[1]);
                places.push_back(t);
            } else if (kind == "o" || kind == "g") {
                object = words.rest();
                part = -1;
            } else if (kind == "mtllib") {
                read_materials(read, words.rest(), model.materials);
            } else if (kind == "usemtl") {
                material_name = words.rest();
                material = 0;
                for (size_t i = 1; i < model.materials.size(); i++) if (model.materials[i].name == material_name) material = int(i);
                part = -1;
            } else if (kind == "f") {
                polygon.clear();
                for (std::string_view word = words.next(); !word.empty() && polygon.size() < 64; word = words.next()) {
                    Index index;
                    int* const kinds[] = { &index.p, &index.t, &index.n };
                    const size_t sizes[] = { points.size(), places.size(), normals.size() };
                    size_t from = 0;
                    for (int k = 0; k < 3 && from <= word.size(); k++) {
                        const size_t to = std::min(word.find('/', from), word.size());
                        long value = 0;
                        if (to > from) value = std::strtol(std::string(word.substr(from, to - from)).c_str(), nullptr, 10);
                        if (value < 0) value += long(sizes[k]) + 1; // From the end
                        if (value < 0 || size_t(value) > sizes[k]) return "a face uses something that doesn't exist";
                        *kinds[k] = int(value);
                        from = to + 1;
                    }
                    if (index.p == 0) return "a face uses something that doesn't exist";
                    polygon.push_back(index);
                }
                if (part < 0) {
                    const auto [it, is_new] = parts.emplace(std::make_pair(object, material_name), int(model.parts.size()));
                    if (is_new) model.parts.push_back({ object, material_name });
                    part = it->second;
                }
                for (size_t i = 1; i + 1 < polygon.size(); i++) {
                    if (model.faces.size() >= max_faces) return "it has more than " + std::to_string(max_faces) + " triangles";
                    Face face;
                    face.material = material;
                    face.part = part;
                    const Index corners[] = { polygon[0], polygon[i], polygon[i + 1] };
                    for (int k = 0; k < 3; k++) {
                        face.point[k] = corners[k].p - 1;
                        face.c[k].p = points[corners[k].p - 1];
                        if (corners[k].t > 0) { face.c[k].u = places[corners[k].t - 1][0]; face.c[k].v = places[corners[k].t - 1][1]; }
                        if (corners[k].n > 0) face.c[k].n = normals[corners[k].n - 1]; else face.normals = false;
                    }
                    model.faces.push_back(face);
                }
            }
        }
        model.points = points.size();
        return model.faces.empty() ? "the model has no faces" : "";
    }

    void add_normals(Model& model) {
        // Round the edges that turn less than 45 degrees, and leave the others sharp.
        std::vector<Vec> flat(model.faces.size());
        std::vector<std::vector<int>> around(model.points);
        for (size_t i = 0; i < model.faces.size(); i++) {
            const Face& face = model.faces[i];
            flat[i] = cross(face.c[1].p - face.c[0].p, face.c[2].p - face.c[0].p);
            for (int p : face.point) around[p].push_back(int(i));
        }
        for (size_t i = 0; i < model.faces.size(); i++) {
            Face& face = model.faces[i];
            if (face.normals) continue;
            const Vec own = unit(flat[i]);
            for (int k = 0; k < 3; k++) {
                Vec sum;
                const auto& others = around[face.point[k]];
                for (size_t j = 0; j < others.size() && j < 64; j++) if (dot(unit(flat[others[j]]), own) > 0.7f) sum = sum + flat[others[j]];
                face.c[k].n = dot(sum, sum) > 0.0f ? unit(sum) : own;
            }
            face.normals = true;
        }
    }

    // The images of a model and its plain colors, that share tiles of 16. Leaves the faces of those pointing to their color.
    std::vector<Picture> add_pictures(Source& source, const std::vector<Material>& materials, const std::string& common, std::vector<Face>& faces, std::vector<Tile>& tiles, bool clear) {
        std::vector<Picture> pictures(materials.size());
        std::vector<bool> used(materials.size());
        for (const Face& face : faces) used[face.material] = true;
        std::vector<int> plain;
        for (size_t i = 0; i < materials.size(); i++) {
            if (!used[i]) continue;
            std::string image = materials[i].image;
            if (image.empty()) image = common;
            if (image.empty() && i == 0) for (const char* name : { "texture.png", "texture.jpg" }) if (pictures[i].first < 0) pictures[i] = add_picture(source, name, tiles, clear);
            if (!image.empty()) pictures[i] = add_picture(source, image, tiles, clear);
            if (pictures[i].first < 0) plain.push_back(int(i));
        }
        for (size_t i = 0; i < plain.size(); i += 16) {
            std::vector<std::array<uint8_t, 3>> pixels(kTile * kTile);
            const int tile = int(tiles.size());
            for (int y = 0; y < kTile; y++) for (int x = 0; x < kTile; x++) {
                const size_t k = std::min(i + size_t(y / 16 * 4 + x / 16), plain.size() - 1);
                for (int c = 0; c < 3; c++) pixels[y * kTile + x][c] = uint8_t(std::clamp(materials[plain[k]].color[c], 0.0f, 1.0f) * 255.0f);
            }
            tiles.push_back(make_tile(pixels));
            for (size_t k = i; k < std::min(i + 16, plain.size()); k++) {
                const float u = (float((k - i) % 4) + 0.5f) / 4.0f, v = 1.0f - (float((k - i) / 4) + 0.5f) / 4.0f;
                pictures[plain[k]].first = tile;
                for (Face& face : faces) if (face.material == plain[k]) for (Corner& c : face.c) { c.u = u; c.v = v; }
            }
        }
        return pictures;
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
        // The same car in 2nd Offense, that has other drivers. What it doesn't say comes from what it says for the first game.
        const auto second = options.find("second");
        const char* const second_keys[] = { "base", "special", "voice" };
        const int first[] = { car.info.base, car.info.special, car.info.voice };
        for (int k = 0; k < 3; k++) {
            int& driver = car.info.second[k];
            driver = k == 0 || first[k] != first[0] ? kSecondOf[first[k]] : car.info.second[0];
            if (second == options.end() || !second->is_object()) continue;
            const auto it = second->find(second_keys[k]);
            if (it == second->end() || !it->is_string()) continue;
            const std::string wanted = lower(it->get<std::string>());
            driver = -1;
            for (int i = 0; i < kSecondCount; i++) if (wanted == kSecondBases[i] && (k != 0 || second_base(i))) driver = i;
            if (driver < 0) return std::string("unknown ") + second_keys[k] + " for 2nd Offense: " + wanted;
        }
        sounds[v8::mods::SHOT] = word("shot", "");
        if (sounds[v8::mods::SHOT].empty() && source.read("shot.wav", text)) sounds[v8::mods::SHOT] = "shot.wav";
        if (const std::string problem = read_sounds(source, sounds, car); !problem.empty()) return problem;

        if (const auto it = options.find("physics"); it != options.end() && it->is_object()) {
            for (int k = 0; k < v8::mods::TRAITS; k++) {
                const auto value = it->find(kTraits[k]);
                if (value == it->end()) continue;
                int& trait = car.info.traits[k];
                if (k == v8::mods::DRIVE && value->is_string()) {
                    const std::string wanted = lower(value->get<std::string>());
                    for (int i = 1; i < int(std::size(kDrives)); i++) if (wanted == kDrives[i]) trait = i;
                } else if (k != v8::mods::DRIVE && value->is_number()) trait = int(std::lround(std::clamp(value->get<double>(), 1.0, double(kMostTrait))));
                if (trait == 0) return std::string("unknown physics, ") + kTraits[k];
            }
        }

        if (source.read("special.lua", car.script)) {
            if (const std::string problem = script::check(car.script); !problem.empty()) return problem;
            car.info.script = true;
        }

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

        Model model;
        const Reader read = [&](const std::string& name, std::string& data) { return source.read(name, data); };
        if (const std::string problem = read_obj(read, word("model", "model.obj"), kMaxPoints, kMaxPoints, model); !problem.empty()) return problem;
        std::vector<Vec> wheel_points;
        std::vector<Face> faces;
        std::vector<Use> uses;
        for (const Part& part : model.parts) {
            const Use use = use_of(part);
            uses.push_back(use == WHEEL_USE || car.info.script ? use : BODY_USE); // The weapon of a driver of the game needs its own pieces
        }
        bool body = false;
        for (Face& face : model.faces) {
            for (Corner& c : face.c) c.p = turned(c.p);
            body |= uses[face.part] == BODY_USE;
            if (uses[face.part] == WHEEL_USE) {
                for (const Corner& c : face.c) wheel_points.push_back(c.p);
                continue;
            }
            for (Corner& c : face.c) c.n = unit(turned(c.n));
            faces.push_back(face);
        }
        if (!body) return "the model has no faces";
        if (faces.size() > kMaxFaces) return "it has more than " + std::to_string(kMaxFaces) + " triangles";
        model.faces.swap(faces);
        add_normals(model);
        faces.swap(model.faces);

        Shape& shape = car.shape;
        const std::vector<Picture> pictures = add_pictures(source, model.materials, word("texture", ""), faces, shape.tiles, false);
        shape.low = Vec{ 1e30f, 1e30f, 1e30f };
        shape.high = shape.low * -1.0f;
        struct { std::vector<Drawn>* faces; Vec* center; size_t most; Vec low, high; } others[] = { { &shape.gun, &shape.gun_at, kMaxGun }, { &shape.shot, &shape.shot_at, kMaxShot } };
        for (auto& other : others) { other.low = shape.low; other.high = shape.high; }
        for (const Face& face : faces) {
            if (uses[face.part] != BODY_USE) {
                auto& other = others[uses[face.part] == GUN_USE ? 0 : 1];
                for (const Corner& c : face.c) { other.low = lowest(other.low, c.p); other.high = highest(other.high, c.p); }
                if (!add_face(face, pictures[face.material], *other.faces) || other.faces->size() > other.most) return "the special weapon or its shot has too many triangles (the limits are " + std::to_string(kMaxGun) + " and " + std::to_string(kMaxShot) + ")";
                *other.center = (other.low + other.high) * 0.5f;
                continue;
            }
            for (const Corner& c : face.c) {
                shape.low = { std::min(shape.low.x, c.p.x), std::min(shape.low.y, c.p.y), std::min(shape.low.z, c.p.z) };
                shape.high = { std::max(shape.high.x, c.p.x), std::max(shape.high.y, c.p.y), std::max(shape.high.z, c.p.z) };
            }
            if (!add_face(face, pictures[face.material], shape.faces)) return "too many triangles once the textures are cut (the limit is " + std::to_string(kMaxDrawn) + ")";
        }
        if (shape.high.z - shape.low.z < 1e-6f || shape.high.x - shape.low.x < 1e-6f) return "the model is flat";
        for (auto* list : { &shape.faces, &shape.gun, &shape.shot }) std::stable_sort(list->begin(), list->end(), [](const Drawn& a, const Drawn& b) { return a.tile < b.tile; });
        car.info.gun = !shape.gun.empty();
        car.info.shot = !shape.shot.empty();
        shape.scale = float(std::clamp(number("scale", 1.0), 0.25, 3.0));
        // Written as people think of them: to the right, up and forward
        const auto three = [&](const char* key) {
            float v[3] = {};
            const auto it = options.find(key);
            if (it != options.end() && it->is_array() && it->size() == 3) for (int i = 0; i < 3; i++) if ((*it)[i].is_number()) v[i] = float(std::clamp((*it)[i].get<double>(), -1.0, 1.0));
            return Vec{ v[0], -v[1], v[2] };
        };
        shape.move = three("move");
        shape.weapons = three("weapons");
        shape.special = three("special_move");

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
        car.info.triangles = int(shape.faces.size() + shape.gun.size() + shape.shot.size());
        std::string photo = word("photo", "");
        if (photo.empty()) for (const char* name : { "photo.png", "photo.jpg" }) if (car.photo.pixels.empty()) read_photo(source, name, car.photo);
        if (!photo.empty()) read_photo(source, photo, car.photo);
        return {};
    }

    Engine engine_of(const mods::Car& car, const Placement& placed) {
        constexpr float weight = 360.0f, moved = 0.32f; // Of the push, what goes from one axle to the other
        const float front = placed.wheel[0].z, back = -placed.wheel[2].z, on_front = weight * std::clamp(front + back > 1.0f ? back / (front + back) : 0.5f, 0.2f, 0.8f);
        const float wanted = float(90 + 10 * trait_of(car, mods::ACCELERATION));
        const int drive = trait_of(car, mods::DRIVE);
        float each = wanted / 2, most = drive == mods::FRONT_DRIVE ? on_front / (1 + moved) : (weight - on_front) / (1 - moved);
        if (drive == mods::ALL_DRIVE) {
            const float grip = std::max(on_front - wanted * moved, 0.0f); // The other axle does the rest
            each = std::max(wanted / 4, (wanted - grip) / 2);
            most = wanted;
        }
        return { std::clamp(int(each), 1, 255), int(std::min(wanted, most)), wanted > most };
    }

    // The first two are the bars of the menu. The rest, measured in a match or taken from the data of each car.
    const uint8_t kUsual[kBaseCount][mods::TRAITS] = {
        { 18, 7, 18, 11, 2, 10, 2 },   // chassey
        { 14, 12, 19, 6, 7, 15, 3 },  // clyde
        { 8, 5, 8, 14, 1, 17, 1 },    // sheila
        { 12, 13, 7, 1, 8, 10, 1 },    // torque
        { 9, 14, 5, 3, 11, 5, 1 },    // dave
        { 12, 17, 4, 5, 14, 2, 3 },   // convoy
        { 7, 10, 10, 20, 4, 7, 3 },   // loki
        { 17, 10, 15, 7, 5, 6, 2 },   // houston
        { 9, 8, 4, 15, 1, 17, 1 },    // boogie
        { 7, 13, 13, 2, 10, 15, 3 },  // beezwax
        { 5, 20, 3, 1, 20, 5, 1 },    // molo
        { 20, 11, 11, 7, 5, 10, 2 },   // sid
    };

    const uint8_t kSecondUsual[kSecondCount][mods::TRAITS] = {
        { 3, 3, 13, 13, 5, 7, 2 },     // sheila
        { 12, 8, 20, 15, 10, 7, 2 },   // torque
        { 7, 15, 13, 20, 1, 20, 2 },   // trio
        { 5, 12, 9, 8, 13, 12, 3 },    // houston
        { 1, 20, 1, 3, 20, 5, 3 },     // convoy
        { 3, 15, 1, 1, 15, 5, 1 },     // dave
        { 13, 11, 14, 5, 12, 1, 3 },   // dallas
        { 6, 9, 11, 7, 11, 10, 2 },    // nina
        { 1, 17, 1, 1, 17, 5, 1 },     // molo
        { 6, 13, 5, 1, 14, 12, 1 },    // clyde
        { 20, 1, 20, 10, 1, 14, 3 },   // obake
        { 2, 2, 20, 7, 2, 20, 1 },     // boogie
        { 1, 5, 14, 1, 9, 1, 3 },      // bobo
        { 1, 19, 1, 1, 19, 2, 1 },     // garbage
        { 14, 3, 20, 13, 6, 12, 2 },   // chase
        { 15, 4, 20, 20, 9, 19, 2 },   // chassey
        { 2, 16, 11, 5, 16, 14, 3 },   // padre
        { 9, 7, 17, 7, 10, 12, 3 },    // dusty
    };

    const Base kMeasures[kBaseCount] = {
        { { -79, -61, -163 }, { 79, 19, 159 }, { { -67.9f, 18.3f, 102.1f }, { 67.9f, 18.3f, 102.1f }, { -67.9f, 18.3f, -93.8f }, { 67.9f, 18.3f, -93.8f } },
          { { 0, -41.8f, 34.9f }, { -34.4f, -61, -47.5f }, { 70.4f, -28.6f, 0.4f }, { 0.2f, -61, -47.5f }, { 34.3f, -61, -47.5f }, { 0.2f, -15.2f, -160.9f }, { -0.1f, -27.4f, 130.6f } }, { 25.75f, 25.75f }, { 9.75f, 9.75f } }, // chassey
        { { -74, -110.1f, -199.9f }, { 74, -8.1f, 174.1f }, { { -74.1f, 2.7f, 96.8f }, { 74.2f, 2.7f, 96.8f }, { -74.1f, 2.7f, -97.7f }, { 74.2f, 2.7f, -97.7f } },
          { { 19.8f, -69.9f, 93.9f }, { -40.7f, -110.9f, -89.2f }, { -25.8f, -110.7f, -18 }, { 25.9f, -110.8f, -18 }, { -22.2f, -110.9f, -150.9f }, { -42.5f, -14.8f, -186.9f }, { 68.6f, -14.2f, -156.5f } }, { 36.5f, 36.5f }, { 18.75f, 18.75f } }, // clyde
        { { -63.5f, -79, -176.1f }, { 63.5f, 8, 90.4f }, { { -56.5f, 11.8f, 55.8f }, { 56.5f, 11.8f, 55.8f }, { -56.5f, 7.5f, -110.9f }, { 56.5f, 7.5f, -110.9f } },
          { { 0, -32.3f, 33 }, { -30.8f, -78.9f, -64.8f }, { 39.6f, -75.3f, -65.1f }, { 0.2f, -74.5f, -34.1f }, { 0.1f, -79.8f, -79.9f }, { 31.4f, -36.9f, -151.9f }, { 31.3f, -70.1f, -10.5f } }, { 22.25f, 27 }, { 11, 18.5f } }, // sheila
        { { -85, -83.4f, -229.9f }, { 85, 7.6f, 208.1f }, { { -81.2f, 12.4f, 134.1f }, { 81.4f, 12.4f, 134.1f }, { -81.2f, 12.4f, -134.2f }, { 81.4f, 12.4f, -134.2f } },
          { { 0, -50.5f, 113.1f }, { -43.5f, -85, -43.4f }, { 30.5f, -85.3f, -4.4f }, { -30.6f, -85.3f, -4.4f }, { 0.1f, -84.3f, -71.5f }, { 36.3f, -16.7f, -232.8f }, { 0.1f, -49, -180.4f } }, { 22.5f, 22.5f }, { 14.5f, 14.5f } }, // torque
        { { -86, -121.2f, -220.9f }, { 86, 19.8f, 190.1f }, { { -81.5f, 26.1f, 129.2f }, { 81.3f, 26.1f, 129.2f }, { -81.5f, 26.1f, -123.8f }, { 81.3f, 26.1f, -123.8f } },
          { { 82.4f, -46.7f, 152.5f }, { -53, -122.4f, -86.2f }, { 74.6f, -119.9f, 47.5f }, { -33, -122.4f, 44.9f }, { 58.8f, -122.4f, -86.2f }, { -44.5f, 9.7f, -207.3f }, { -0.2f, -122.1f, -133.1f } }, { 30, 30 }, { 18.25f, 18.25f } }, // dave
        { { -129, -206.4f, -261.6f }, { 130, 31.6f, 195.4f }, { { -116.4f, 47.6f, 138.9f }, { 116.4f, 47.6f, 138.9f }, { -99.4f, 36.1f, -180.9f }, { 99.4f, 36.1f, -180.9f } },
          { { -0.1f, 5.4f, 176 }, { -100.2f, -44.5f, 63.3f }, { -45.1f, -125.8f, 16.7f }, { 45.4f, -125.8f, 16.7f }, { -0.1f, -125.8f, -17.1f }, { -0.1f, 2.2f, -267.9f }, { 0, -10.6f, -201.6f } }, { 41.25f, 41.25f }, { 15, 32 } }, // convoy
        { { -60, -91, -115 }, { 60, 4, 120 }, { { -60.9f, 15.4f, 74.2f }, { 60.7f, 15.4f, 74.2f }, { -60.9f, 15.4f, -71.3f }, { 60.7f, 15.4f, -71.3f } },
          { { -20.3f, -49.4f, 73.9f }, { -41.3f, -91, -25.2f }, { 54.2f, -90.8f, -25.2f }, { 0, -91, -25.2f }, { -26.1f, -89.3f, -92.7f }, { -32.1f, -3.7f, -117.4f }, { 23.5f, -89.4f, -100 } }, { 25.75f, 25.75f }, { 9.75f, 9.75f } }, // loki
        { { -76.5f, -76.7f, -195.4f }, { 76.5f, 11.8f, 172.6f }, { { -66.3f, 15.6f, 108.6f }, { 66.3f, 15.6f, 108.6f }, { -66.3f, 15.6f, -109.5f }, { 66.3f, 15.6f, -109.5f } },
          { { -32.5f, -46.5f, 78.2f }, { -36, -76.6f, -47.5f }, { 24, -46.6f, 97 }, { -23.8f, -74.3f, -15.1f }, { 35.6f, -76.6f, -47.5f }, { -23.6f, -14.6f, -194.4f }, { 29.2f, -74.3f, -2.4f } }, { 25.75f, 30 }, { 9.75f, 18.25f } }, // houston
        { { -71, -106.6f, -144.4f }, { 71, 12.4f, 138.6f }, { { -64.7f, 10, 92.7f }, { 64.7f, 10, 92.7f }, { -64.7f, 10, -91.1f }, { 64.7f, 10, -91.1f } },
          { { 0, -46.1f, 68.3f }, { -35.2f, -73.8f, -59.7f }, { 56.2f, -64.8f, -53.3f }, { 0.2f, -73.8f, -31.4f }, { 0.2f, -73.9f, -92.2f }, { 46.8f, -3.3f, -148 }, { -0.1f, -12.9f, -144.6f } }, { 25.75f, 25.75f }, { 9.75f, 9.75f } }, // boogie
        { { -78, -110.5f, -205.9f }, { 78, 23.5f, 217.1f }, { { -68.6f, 25.4f, 166.4f }, { 68.6f, 25.4f, 166.4f }, { -68.6f, 20.7f, -90.8f }, { 68.6f, 20.7f, -90.8f } },
          { { 29.8f, -38.1f, 150.2f }, { -69.4f, -33.3f, -8.6f }, { -40.4f, -111.2f, 32.6f }, { 40.9f, -111.2f, 32.6f }, { -35.2f, -111.2f, -189.7f }, { 70.2f, 8.2f, -173.7f }, { 63.9f, -111.5f, -33 } }, { 25.75f, 25.75f }, { 9.75f, 9.75f } }, // beezwax
        { { -86, -164.8f, -343.3f }, { 86, 20.2f, 255.7f }, { { -78.7f, 17, 186.5f }, { 79, 17, 186.5f }, { -78.7f, 17, -189.1f }, { 79, 17, -189.1f } },
          { { -86.1f, -44.5f, 215.4f }, { -82.6f, -70.3f, 52.7f }, { 74.2f, -159.7f, 48.6f }, { -0.4f, -165.1f, 161.5f }, { 65.6f, -165.4f, -136.8f }, { 42.9f, 12.9f, -352.6f }, { -46.9f, 12.9f, -352.9f } }, { 37.25f, 37.25f }, { 13.5f, 13.5f } }, // molo
        { { -73, -72.7f, -190.4f }, { 73, 15.3f, 180.6f }, { { -65.6f, 12.3f, 108.4f }, { 65.6f, 12.3f, 108.4f }, { -65.6f, 12.3f, -108 }, { 65.6f, 12.3f, -108 } },
          { { -0.1f, -42.3f, 45.7f }, { -24.8f, -72.5f, -34.9f }, { 43.5f, -64, -51.7f }, { 0.1f, -72.5f, -34.9f }, { -27.4f, -72.2f, -82.9f }, { -29.3f, -19.3f, -193 }, { 0, -36.2f, -185.6f } }, { 25.75f, 25.75f }, { 9.75f, 9.75f } }, // sid
    };

    const Base kSecondMeasures[kSecondCount] = {
        { { -55, -74.5f, -155.1f }, { 55, 8, 116.9f }, { { -56.3f, 14.9f, 81.5f }, { 56.3f, 14.9f, 81.5f }, { -69.1f, 14.9f, -107.8f }, { 69.1f, 14.9f, -107.8f } },
          { { 0, -19.3f, 101.9f }, { -31, -73, -18.1f }, { 0.3f, -68.5f, -94.9f }, { 0, -70.5f, -4.8f }, { 0.2f, -32.5f, -131.4f }, { 0, -2.7f, -165 }, { 33.1f, -75.1f, -36.4f } }, { 26, 30 }, { 23, 39 } }, // sheila
        { { -85, -79, -210 }, { 86, 14, 189 }, { { -70.8f, 12, 112.1f }, { 70.9f, 12, 112.1f }, { -70.8f, 14.7f, -110.3f }, { 70.9f, 14.7f, -110.3f } },
          { { 0.1f, -11.1f, 188.3f }, { -44.2f, -77.5f, -34.3f }, { 0, -70.4f, -108.5f }, { 0.2f, -77.5f, -17.4f }, { 63.1f, -48.6f, -160.5f }, { 0.2f, -17.2f, -207.5f }, { 35.8f, -80.2f, -39.5f } }, { 25, 28 }, { 9, 13 } }, // torque
        { { -63.5f, -63.5f, -91.5f }, { 42.5f, 16, 89 }, { { -52.6f, -5.6f, 67.7f }, { 51.6f, -5.6f, 67.7f }, { -52.6f, -5.8f, -67.8f }, { 51.6f, -5.6f, -28.9f } },
          { { -8.7f, -10.6f, 90.5f }, { -67.6f, -50.2f, 15.4f }, { 6.8f, -34.9f, 54.7f }, { -52.6f, -66.7f, 31.7f }, { -52.5f, -46.3f, -81.8f }, { 6.8f, -10.1f, -76.7f }, { 8.4f, -23.5f, -20.1f } }, { 33, 33 }, { 4.5f, 4.5f } }, // trio
        { { -81, -115, -205 }, { 81, 10, 201 }, { { -68.3f, 16.9f, 139.1f }, { 68.2f, 16.9f, 139.1f }, { -68.3f, 16.9f, -139 }, { 68.2f, 16.9f, -139 } },
          { { -0.3f, -20.5f, 192.8f }, { -60.1f, -66.6f, -43 }, { -57.4f, -64.5f, 161.7f }, { -0.3f, -98.4f, 56.3f }, { 59.3f, -66.6f, -42.7f }, { -0.3f, 1.9f, -204 }, { 0.1f, -52.7f, -52 } }, { 28, 28 }, { 13, 13 } }, // houston
        { { -93, -190.6f, -249 }, { 93, 49.4f, 261 }, { { -101.4f, 28.9f, 203.6f }, { 101.3f, 28.8f, 203.6f }, { -101.7f, 28.8f, -198.1f }, { 101.3f, 28.8f, -198.1f } },
          { { 0.2f, -30.3f, 258.6f }, { -60.9f, -103.9f, 90 }, { 62.8f, -151.6f, 96.1f }, { 0.1f, -108.1f, 217.1f }, { 0.1f, -155.1f, 62.3f }, { 0, -4, -254.5f }, { -0.1f, -153.3f, 80.6f } }, { 41, 42 }, { 30, 54 } }, // convoy
        { { -93, -237.3f, -291.6f }, { 95, 22.7f, 229.4f }, { { -79.4f, 22.3f, 154 }, { 82.2f, 22.3f, 154 }, { -79.4f, 22.3f, -120 }, { 82.2f, 22.3f, -120 } },
          { { 0, -13, 224.9f }, { -85, -34.7f, 153 }, { 21.7f, -176.3f, -135.4f }, { 0.3f, -144.4f, 196.2f }, { 0.3f, -150.6f, -274.1f }, { 0.3f, 16.8f, -281.3f }, { 0, -150, -53.2f } }, { 31, 31 }, { 13, 13 } }, // dave
        { { -109, -80, -201 }, { 109, 8, 195 }, { { -80.8f, 31.9f, 122.9f }, { 81, 31.9f, 122.9f }, { -84.2f, 31.9f, -122.9f }, { 84.5f, 31.9f, -122.9f } },
          { { 0, -8.5f, 191.8f }, { -51.2f, -78.5f, -14 }, { 79.1f, -51, -110.2f }, { 0, -79.8f, -29.8f }, { 0, -48.1f, -189.4f }, { 0, -16.4f, -207.7f }, { 0, -41.7f, 133.1f } }, { 31, 31 }, { 13, 13 } }, // dallas
        { { -77, -76.4f, -216 }, { 77, 10.6f, 171 }, { { -63.8f, 10.8f, 110.5f }, { 64.3f, 10.8f, 110.5f }, { -63.8f, 16, -112.2f }, { 64.3f, 16, -112.2f } },
          { { -0.1f, -19, 167 }, { -35.9f, -77, -16.5f }, { 49.7f, -45.6f, 110.3f }, { 0, -77, -16.5f }, { 58, -49.7f, -171.3f }, { 1.5f, -12.4f, -221.1f }, { -0.1f, -32.5f, -156.1f } }, { 25, 28 }, { 9, 13 } }, // nina
        { { -90, -174.5f, -385 }, { 90, 22.5f, 299 }, { { -85.9f, 20.1f, 218.9f }, { 86.1f, 20.1f, 219.1f }, { -85.9f, 20.1f, -215 }, { 86.1f, 20.1f, -214.8f } },
          { { -0.1f, -12.8f, 302 }, { -79.1f, -50.1f, 219.6f }, { -72.6f, -168.4f, 168 }, { -0.1f, -175.2f, 237 }, { 74, -163.7f, -222 }, { 47.3f, 15, -384.7f }, { -72.1f, -2.4f, -392.7f } }, { 36, 36 }, { 27, 27 } }, // molo
        { { -88, -74, -286 }, { 88, 16, 247 }, { { -77.8f, 20.9f, 196.9f }, { 77.7f, 20.9f, 196.9f }, { -77.8f, 20.9f, -197.3f }, { 77.7f, 20.9f, -197.3f } },
          { { 1.3f, -20.6f, 249.4f }, { -69, -44.3f, 153.7f }, { 0.1f, -73.8f, -66.1f }, { 0.1f, -73.1f, 45 }, { 70.6f, -47.1f, -196.4f }, { 0.1f, -2.6f, -291.2f }, { -0.1f, -36.2f, -275.3f } }, { 25, 25 }, { 9, 9 } }, // clyde
        { { -43, -78, -127 }, { 43, 18, 144 }, { { -94.6f, 18.2f, 117.3f }, { 94.6f, 18.2f, 117.3f }, { 0, -14.7f, -117.8f }, { 0, -14.7f, -117.8f } },
          { { 0.1f, -4.5f, 120.3f }, { -35, -26.5f, 25.8f }, { 35.6f, -26.5f, 25.8f }, { -0.1f, -76.6f, -98.4f }, { 17.6f, -69.5f, -94.8f }, { 0, -64.7f, -131.2f }, { 0, -4, 115.7f } }, { 31, 34 }, { 13, 17 } }, // obake
        { { -70, -75, -158 }, { 70, 10, 139 }, { { -60.1f, 11, 92.5f }, { 60.1f, 11, 92.5f }, { -60.1f, 11, -93.5f }, { 60.1f, 11, -93.5f } },
          { { 0.2f, -24.4f, 139.1f }, { -35.8f, -74.7f, -46.6f }, { 44.6f, -73, -39.6f }, { -0.2f, -72.7f, -6.4f }, { 61.7f, -39, -96.5f }, { 0, 2.9f, -163.3f }, { -0.5f, -61.4f, -118.8f } }, { 23, 23 }, { 9, 9 } }, // boogie
        { { -74, -97.3f, -157.7f }, { 74, 8.7f, 107.3f }, { { -75, 13, 95.1f }, { 74.8f, 13, 95.1f }, { -75, 13, -97.3f }, { 74.8f, 13, -97.3f } },
          { { 27.2f, -53.5f, 65.8f }, { -43.8f, -55.1f, 39.6f }, { 0.2f, -93.9f, -48.5f }, { -0.4f, -51.1f, 82.5f }, { -0.1f, -75.7f, -147.5f }, { -0.1f, -33.7f, -141.1f }, { 0, -45, 70.6f } }, { 32, 32 }, { 53, 53 } }, // bobo
        { { -100, -246, -281 }, { 98, 15, 292 }, { { -85.4f, 21.4f, 177 }, { 83.7f, 21.4f, 177 }, { -93, 21.4f, -204.5f }, { 91.3f, 21.3f, -204.5f } },
          { { 0, -33.8f, 290.9f }, { -86.7f, -98.7f, -32.3f }, { -69.7f, -211.7f, -121.6f }, { -0.2f, -204.6f, 220.3f }, { 83, -207.2f, -159.5f }, { -0.2f, -21, -272.7f }, { 0, -49.4f, 137.8f } }, { 41, 42 }, { 30, 54 } }, // garbage
        { { -78, -75, -168 }, { 78, 12, 154 }, { { -68.3f, 11.5f, 119.4f }, { 68.1f, 11.5f, 119.4f }, { -63.4f, 7.7f, -121.2f }, { 63.2f, 7.7f, -121.2f } },
          { { 0.1f, -9.6f, 145.5f }, { -35.1f, -71, -38 }, { -0.2f, -55.9f, -130.4f }, { 0, -73.9f, -46.1f }, { 50.5f, -47.4f, -92.4f }, { 0, -19.6f, -172.8f }, { 0, -47.2f, 35.8f } }, { 24, 27 }, { 10, 15 } }, // chase
        { { -68, -58, -159 }, { 68, 12, 178 }, { { -58.5f, 12.9f, 109 }, { 58.3f, 13, 109 }, { -58.5f, 12.9f, -108.5f }, { 58.3f, 13, -108.5f } },
          { { 0, -19.3f, 164.8f }, { -34.4f, -57.6f, -15.8f }, { -0.3f, -52.1f, -91.2f }, { -0.1f, -58.7f, -10.9f }, { 53.7f, -42.9f, -89.1f }, { -0.1f, -12.6f, -163.1f }, { 0, -186.3f, -10.2f } }, { 24, 24 }, { 10, 10 } }, // chassey
        { { -81, -107.5f, -251 }, { 81, -3.5f, 178 }, { { -81.2f, 11.6f, 139.6f }, { 81.3f, 11.6f, 139.6f }, { -81.3f, 11.6f, -133.5f }, { 81.1f, 11.6f, -133.5f } },
          { { -0.1f, -8.6f, 169.3f }, { -71.2f, -76.9f, 6.2f }, { 64.2f, -108.4f, 1.2f }, { 0.3f, -109, 8.9f }, { 79.2f, -104.7f, -213.3f }, { 0.3f, -7.7f, -254.9f }, { -1.8f, -197.6f, -52.7f } }, { 32, 30 }, { 23, 40 } }, // padre
        { { -76, -104.2f, -199 }, { 76, -0.2f, 187 }, { { -74, 15.4f, 114.7f }, { 74.1f, 15.4f, 114.7f }, { -74, 15.4f, -117.4f }, { 74.1f, 15.4f, -117.4f } },
          { { -13.4f, -35.9f, 176.7f }, { -48.4f, -102.6f, -20 }, { 36.4f, -103.2f, -57.7f }, { 0, -103.6f, 7.4f }, { 68.1f, -56.3f, -124.7f }, { 0, -23.2f, -201.3f }, { 107.1f, -218.6f, -27.4f } }, { 28, 28 }, { 12, 12 } }, // dusty
    };

    // Height of the highest thing of the body in a place. If there's nothing, the one that it had.
    static float surface(const Shape& shape, const Placement& placed, Vec at) {
        float best = 1e9f;
        for (const Drawn& face : shape.faces) {
            const Vec a = face.c[0].p * placed.scale + placed.body, b = face.c[1].p * placed.scale + placed.body, c = face.c[2].p * placed.scale + placed.body;
            const float whole = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
            if (std::abs(whole) < 1e-3f) continue;
            const float v = ((at.x - a.x) * (c.z - a.z) - (c.x - a.x) * (at.z - a.z)) / whole, w = ((b.x - a.x) * (at.z - a.z) - (at.x - a.x) * (b.z - a.z)) / whole;
            if (v >= 0.0f && w >= 0.0f && v + w <= 1.0f) best = std::min(best, a.y + (b.y - a.y) * v + (c.y - a.y) * w);
        }
        return best < 1e8f ? best : at.y;
    }

    // The body has the length of the base and its top at the same height, or its wheels at the height of the ones of the base.
    Placement place(const Shape& shape, const Base& base) {
        Placement result;
        const Vec low = base.low, high = base.high;
        const float length = high.z - low.z, scale = length / (shape.high.z - shape.low.z) * shape.scale;
        float axle = 0.0f;
        for (const Vec& wheel : base.wheel) axle += wheel.y / 4.0f;
        Vec move{ -(shape.low.x + shape.high.x) / 2 * scale, high.y - shape.high.y * scale, (low.z + high.z) / 2 - (shape.low.z + shape.high.z) / 2 * scale };
        if (shape.wheels) move.y = axle - (shape.wheel[0].y + shape.wheel[1].y + shape.wheel[2].y + shape.wheel[3].y) / 4 * scale;
        const float wide = (shape.high.x - shape.low.x) * scale / (high.x - low.x);
        for (int k = 0; k < 4; k++) {
            const Vec from = base.wheel[k];
            result.wheel[k] = shape.wheels ? shape.wheel[k] * scale + move : Vec{ from.x * wide, from.y, from.z * shape.scale };
        }
        result.scale = scale;
        result.body = move + shape.move * length;

        // The weapons stand on whatever is under their place, as a van and a sports car don't have the roof at the same height.
        // The ones behind the car, and the special ones that aren't on the roof of the base, stay where they were.
        for (int k = 0; k < MOUNTS; k++) {
            Vec& at = result.mount[k];
            at = { base.mount[k].x * wide, base.mount[k].y, base.mount[k].z * shape.scale };
            if (k < 5 || (k == 6 && at.y < low.y + (high.y - low.y) * 0.15f)) at.y = surface(shape, result, at);
            if (k == 6 && !shape.gun.empty()) at = shape.gun_at * scale + result.body; // Where it is in the file
            at = at + (k == 6 ? shape.special : shape.weapons) * length;
        }
        return result;
    }
}

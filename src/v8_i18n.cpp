// The texts of the game in Spanish. The game asks for the width of a text, splits it in lines or draws it, and at that moment it
// gets the address of the translation instead. Nothing of the game is overwritten, so a translation can be longer than the original.
#include "v8_i18n.h"
#include "v8_hooks.h"
#include "v8_texts.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace v8 {
    static std::atomic<int> g_lang{ static_cast<int>(Language::Spanish) };

    void set_language(Language lang) { g_lang.store(static_cast<int>(lang), std::memory_order_relaxed); }
    Language get_language() { return static_cast<Language>(g_lang.load(std::memory_order_relaxed)); }

    // U+00C0 to U+00FF without accents
    static constexpr char kPlain[] = "AAAAAAACEEEEIIIIDNOOOOO OUUUUY  aaaaaaaceeeeiiiidnooooo ouuuuy y";
    // The ones that the fonts have, once compose() has added the Spanish ones
    static constexpr char kSpecial[] = "\xA1\xBF\xC1\xC7\xC9\xCD\xD1\xD3\xDA\xDC\xDF\xE1\xE4\xE7\xE9\xED\xF1\xF3\xF6\xFA\xFC";

    static char without_accent(uint8_t c) { return c >= 0xC0 ? kPlain[c - 0xC0] : c == 0xA1 ? '!' : c == 0xBF ? '?' : ' '; }

    std::string font_text(const std::string& utf8) {
        std::string text;
        for (size_t i = 0; i < utf8.size(); i++) {
            const uint8_t c = utf8[i];
            if (c < 0x80) { text += char(c); continue; }
            if ((c != 0xC2 && c != 0xC3) || i + 1 >= utf8.size()) continue;
            const uint8_t letter = uint8_t((c << 6) | (uint8_t(utf8[++i]) & 0x3F));
            if (std::strchr(kSpecial, char(letter)) != nullptr) text += char(letter);
            else if (letter >= 0xC0) text += without_accent(letter);
        }
        return text;
    }

    // ---- Translation ----

    static uint64_t hash(const std::string& text) {
        uint64_t value = 0xCBF29CE484222325ull;
        for (const char c : text) value = (value ^ uint8_t(c)) * 0x100000001B3ull;
        return value;
    }

    struct Pattern { std::string before, after, spanish; char kind; }; // kind: * any text, # a number
    static std::unordered_map<std::string, std::string> g_phrases;
    static std::unordered_map<uint64_t, std::string> g_stories;
    static std::vector<Pattern> g_patterns;

    static void prepare() {
        for (size_t i = 0; i < texts::kPhraseCount; i++) {
            const std::string original = texts::kPhrases[i].original, spanish = font_text(texts::kPhrases[i].spanish);
            const size_t place = original.find_first_of("*#");
            if (place == std::string::npos) g_phrases.emplace(original, spanish);
            else g_patterns.push_back({ original.substr(0, place), original.substr(place + 1), spanish, original[place] });
        }
        for (size_t i = 0; i < texts::kStoryCount; i++) g_stories.emplace(texts::kStories[i].original, font_text(texts::kStories[i].spanish));
    }

    static bool number(const std::string& text) {
        return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
    }

    static bool phrase(const std::string& text, std::string& spanish) {
        if (const auto it = g_phrases.find(text); it != g_phrases.end()) { spanish = it->second; return true; }
        if (const auto it = g_stories.find(hash(text)); it != g_stories.end()) { spanish = it->second; return true; }
        for (const Pattern& pattern : g_patterns) {
            const size_t around = pattern.before.size() + pattern.after.size();
            if (text.size() <= around || text.compare(0, pattern.before.size(), pattern.before) != 0) continue;
            std::string kept = text.substr(pattern.before.size(), text.size() - around), after = pattern.after;
            if (after.find('#') != std::string::npos) { // Two numbers: "# of #"
                const std::string middle = after.substr(0, after.find('#'));
                const size_t place = text.find(middle);
                if (place == std::string::npos || !number(text.substr(0, place)) || !number(text.substr(place + middle.size()))) continue;
                spanish = pattern.spanish;
                spanish.replace(spanish.find('#'), 1, text.substr(0, place));
                spanish.replace(spanish.rfind('#'), 1, text.substr(place + middle.size()));
                return true;
            }
            if (text.compare(text.size() - after.size(), after.size(), after) != 0 || (pattern.kind == '#' && !number(kept))) continue;
            if (std::string inner; pattern.kind == '*' && phrase(kept, inner)) kept = inner; // "PLAYER 2 destroyed!"
            spanish = pattern.spanish;
            spanish.replace(spanish.find(pattern.kind), 1, kept);
            return true;
        }
        return false;
    }

    // The codes below 32 change the color or the place of what follows, and have some bytes after them.
    static size_t code_length(uint8_t code) {
        static constexpr uint8_t kBytes[] = { 0, 3, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 2, 0, 0, 0, 1 };
        return 1 + (code < sizeof(kBytes) ? kBytes[code] : 0);
    }

    // The parts between codes are translated one by one, and the codes stay where they were.
    static std::string translate(const std::string& text) {
        std::string result, spanish;
        for (size_t i = 0; i < text.size();) {
            const uint8_t c = text[i];
            if (c < 0x20) {
                result.append(text, i, code_length(c));
                i += code_length(c);
                continue;
            }
            if (c >= 0x7F) { result += text[i++]; continue; } // The pictures of the buttons
            size_t end = i;
            while (end < text.size() && uint8_t(text[end]) >= 0x20 && uint8_t(text[end]) < 0x7F) end++;
            size_t first = i, last = end;
            while (first < last && text[first] == ' ') first++;
            while (last > first && text[last - 1] == ' ') last--;
            const std::string part = text.substr(first, last - first);
            result.append(text, i, first - i);
            result += phrase(part, spanish) ? spanish : part;
            result.append(text, last, end - last);
            i = end;
        }
        return result;
    }

    // Test switch: V8_TEXTS=1 lists what is drawn, with a mark on what stays as in the original.
    static void list(const std::string& text, const std::string& result) {
        static const bool enabled = [] { const char* value = std::getenv("V8_TEXTS"); return value && *value == '1'; }();
        static std::set<std::string> seen;
        if (!enabled || !seen.insert(text).second) return;
        seen.insert(result); // It comes back when the game draws it
        std::string shown;
        for (const char c : result) {
            char code[8];
            if (c >= ' ' && c <= '~') shown += c;
            else { std::snprintf(code, sizeof(code), "<%02X>", uint8_t(c)); shown += code; }
        }
        fprintf(stderr, "[Texts] %s %s\n", text == result ? "same" : "es", shown.c_str());
    }

    // ---- Letters ----
    // The fonts come with the letters of French and German. The Spanish ones that are missing are made with pieces of those, in the
    // place of others that no text uses, so the font takes the same memory.

    constexpr int kThreshold = 3;

    struct Glyph { int x, page, width, advance, shift; };

    class Font {
    public:
        Font(uint8_t* memory, gpr at) : rdram(memory), data(at) {
            picture = ADD32(data, MEM_W(0, data));
            count = MEM_BU(4, data);
            first = MEM_BU(5, data);
            height = MEM_BU(6, data);
            width = MEM_HU(4, picture);
        }
        bool has(int c) const { return c >= first && c < first + count && get(c).width != 0; }
        Glyph get(int c) const {
            const gpr at = place(c);
            return { int(MEM_BU(0, at)), int(MEM_BU(1, at)), int(MEM_BU(2, at)), int(MEM_BU(3, at)), int(MEM_B(4, at)) };
        }
        void set(int c, const Glyph& glyph) {
            const gpr at = place(c);
            const int values[] = { glyph.x, glyph.page, glyph.width, glyph.advance, glyph.shift };
            for (int i = 0; i < 5; i++) MEM_B(i, at) = int8_t(values[i]);
        }

        using Rows = std::vector<std::vector<int>>;
        Rows read(int c) const {
            const Glyph glyph = get(c);
            Rows rows(height, std::vector<int>(glyph.width));
            for (int y = 0; y < height; y++) for (int x = 0; x < glyph.width; x++) {
                const gpr at = pixel(glyph, x, y);
                rows[y][x] = (MEM_BU(0, at) >> shift(glyph, x)) & 15;
            }
            return rows;
        }
        void draw(int c, const Rows& rows) {
            const Glyph glyph = get(c);
            for (int y = 0; y < height; y++) for (int x = 0; x < glyph.width; x++) {
                const gpr at = pixel(glyph, x, y);
                const int bits = shift(glyph, x);
                MEM_B(0, at) = int8_t((MEM_BU(0, at) & ~(15 << bits)) | (std::clamp(rows[y][x], 0, 15) << bits));
            }
        }
        Rows blank(int c) const { return Rows(height, std::vector<int>(get(c).width)); }

        int count, first, height, width;
    private:
        gpr place(int c) const { return ADD32(data, 8 + 5 * (c - first)); }
        gpr pixel(const Glyph& glyph, int x, int y) const {
            const int column = (glyph.x + x) ^ ((y & 1) ? 8 : 0); // Odd rows have their words swapped, as the console loads them
            return ADD32(picture, 8 + glyph.page * (width * height / 2) + y * (width / 2) + column / 2);
        }
        static int shift(const Glyph& glyph, int x) { return ((glyph.x + x) & 1) ? 0 : 4; }

        uint8_t* rdram;
        gpr data, picture;
    };

    static int top_row(const Font::Rows& rows) {
        for (size_t y = 0; y < rows.size(); y++) for (const int value : rows[y]) if (value > kThreshold) return int(y);
        return 0;
    }
    static int bottom_row(const Font::Rows& rows) {
        for (size_t y = rows.size(); y-- > 0;) for (const int value : rows[y]) if (value > kThreshold) return int(y);
        return 0;
    }
    // Leftmost and rightmost columns with ink between two rows
    static void columns(const Font::Rows& rows, int from, int to, int& left, int& right) {
        left = 1000;
        right = -1;
        for (int y = from; y < to; y++) for (int x = 0; x < int(rows[y].size()); x++) if (rows[y][x] > kThreshold) {
            left = std::min(left, x);
            right = std::max(right, x);
        }
    }

    static void compose(Font& font) {
        static constexpr struct { int from[4], to[4], accent, base, n, n_from, n_to; } kCases[] = {
            { { 0xC0, 0xCC, 0xD2, 0xD9 }, { 0xC1, 0xCD, 0xD3, 0xDA }, 0xC9, 'E', 'N', 0xDB, 0xD1 },
            { { 0xE0, 0xEC, 0xF2, 0xF9 }, { 0xE1, 0xED, 0xF3, 0xFA }, 0xE9, 'e', 'n', 0xFB, 0xF1 },
        };
        for (const auto& letters : kCases) {
            if (font.has(letters.to[0]) || !font.has(letters.accent) || !font.has(letters.n_from) || !font.has(letters.n)) continue;
            // Where the accent ends in the letter that has it: the emptiest row near the height of the letter without it
            const Font::Rows model = font.read(letters.accent), base = font.read(letters.base);
            const int guess = bottom_row(model) - (bottom_row(base) - top_row(base));
            int cut = 1, least = 1 << 20;
            for (int y = std::max(guess - 2, 1); y < std::min(guess + 3, font.height); y++) {
                int ink = std::abs(y - guess);
                for (const int value : model[y - 1]) ink += value * 16;
                if (ink < least) { least = ink; cut = y; }
            }
            int left, right, body_left, body_right;
            columns(model, 0, cut, left, right);
            columns(model, cut, font.height, body_left, body_right);
            if (right < 0 || body_right < 0) continue;
            for (int i = 0; i < 4; i++) {
                if (!font.has(letters.from[i])) continue;
                const Glyph glyph = font.get(letters.from[i]);
                Font::Rows rows = font.read(letters.from[i]);
                for (int y = 0; y < cut; y++) std::fill(rows[y].begin(), rows[y].end(), 0);
                int from, to;
                columns(rows, cut, font.height, from, to);
                if (to < 0) continue;
                const int move = std::max(-left, std::min((from + to - body_left - body_right) / 2, glyph.width - 1 - right));
                for (int y = 0; y < cut; y++) for (int x = left; x <= right; x++) if (x + move >= 0 && x + move < glyph.width) rows[y][x + move] = model[y][x];
                font.draw(letters.from[i], rows);
                font.set(letters.to[i], glyph);
            }
            // The n takes the place of the u with a circumflex, and its tilde is drawn where that was
            const Glyph space = font.get(letters.n_from), n = font.get(letters.n);
            const Font::Rows old = font.read(letters.n_from), plain = font.read(letters.n);
            Font::Rows rows = font.blank(letters.n_from);
            const int down = bottom_row(old) - bottom_row(plain);
            for (int y = 0; y < font.height; y++) for (int x = 0; x < std::min(n.width, space.width); x++) if (y + down >= cut && y + down < font.height) rows[y + down][x] = plain[y][x];
            columns(old, 0, cut, left, right);
            const int top = top_row(old);
            int bottom = top;
            for (int y = top; y < cut; y++) for (const int value : old[y]) if (value > kThreshold) bottom = y;
            const double length = std::max(6.0, std::round(n.width * 0.52)), thick = std::max(1.0, font.height / 17.0);
            const double middle = (top + bottom) / 2.0 + 0.5, wave = std::max(0.7, (bottom - top + 1 - thick) / 2.0 * 0.8);
            const double start = std::max(0.0, std::min((left + right) / 2.0 - length / 2.0, space.width - length));
            for (int y = 0; y < cut; y++) for (int x = 0; x < space.width; x++) {
                int covered = 0;
                for (int s = 0; s < 16; s++) {
                    const double px = x + ((s & 3) + 0.5) / 4.0, py = y + ((s >> 2) + 0.5) / 4.0;
                    if (px >= start && px <= start + length) covered += std::abs(py - (middle - wave * std::sin((px - start) / length * 6.283185))) <= thick * 0.62;
                }
                rows[y][x] = std::max(rows[y][x], covered * 15 / 16);
            }
            font.draw(letters.n_from, rows);
            font.set(letters.n_to, { space.x, space.page, space.width, n.advance, n.shift });
        }
        // The signs that open a question or an exclamation are the others upside down, a bit lower if the font has small letters.
        std::vector<int> free = { 0xCE, 0xCF, 0xCB, 0xCA, 0xC8, 0xD4, 0xD6, 0xC2, 0xC4 };
        for (const auto& [from, to] : { std::pair<int, int>{ '!', 0xA1 }, { '?', 0xBF } }) {
            if (font.has(to) || !font.has(from)) continue;
            const Glyph sign = font.get(from);
            int best = -1;
            for (size_t i = 0; i < free.size(); i++) if (font.has(free[i]) && font.get(free[i]).width >= sign.width && (best < 0 || font.get(free[i]).width < font.get(free[best]).width)) best = int(i);
            if (best < 0) continue;
            const int c = free[best];
            free.erase(free.begin() + best);
            const Font::Rows original = font.read(from);
            Font::Rows rows = font.blank(c);
            const int top = top_row(original), bottom = bottom_row(original);
            const int down = font.has('e') ? std::min(font.height - 1 - bottom, int(std::lround((bottom - top) * 0.22))) : 0;
            for (int y = 0; y < font.height; y++) {
                const int other = top + bottom - y + down;
                if (other >= 0 && other < font.height) for (int x = 0; x < sign.width; x++) rows[other][sign.width - 1 - x] = original[y][x];
            }
            font.draw(c, rows);
            const Glyph space = font.get(c);
            font.set(to, { space.x, space.page, sign.width, sign.advance, sign.shift });
        }
    }
}

static bool in_memory(gpr address) { return static_cast<uint32_t>(address) - 0x80000000u < 0x1000000u; }

// A font has just been loaded. It's the same in both languages, because the names of the players can have accents too.
extern "C" void v8_hook_font(uint8_t* rdram, gpr data) {
    if (!in_memory(data) || (MEM_W(0, data) & 0xFFFF0000) != 0) return;
    v8::Font font(rdram, data);
    // Only the ones with all the letters. The others are numbers or the ones of the passcode.
    if (font.first != 0x20 || font.count < 0xBD || font.height > 48 || font.width > 512 || !font.has(0xC0)) return;
    v8::compose(font);
}

// font is 0 when the game only copies the text, to draw it later.
extern "C" gpr v8_hook_text(uint8_t* rdram, gpr font, gpr text) {
    using namespace v8;
    if (get_language() != Language::Spanish || !in_memory(text)) return text;
    if (font != 0) {
        const gpr data = in_memory(font) ? static_cast<gpr>(MEM_W(0, font)) : 0;
        if (!in_memory(data) || MEM_BU(5, data) != 0x20) return text;
    }
    std::string original;
    for (int i = 0; i < 2048; i++) {
        const char c = char(MEM_B(i, text));
        if (c == 0) break;
        original += c;
    }
    if (original.empty()) return text;

    // The addresses last long enough for the game to use them: the oldest ones are written again only after all the others.
    // Free: the vertices of the terrain, the sounds and the display lists are below, and the cars above (table in docs/ESTADO.md).
    static constexpr uint32_t kPlace = 0x80A90000, kSize = 0x60000;
    static std::mutex mutex;
    static std::unordered_map<std::string, uint32_t> places;
    static std::unordered_map<std::string, std::string> known;
    static uint32_t next = 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (g_phrases.empty()) prepare();
    auto it = known.find(original);
    if (it == known.end()) {
        if (known.size() > 2000) known.clear(); // The results of the matches are always different
        it = known.emplace(original, translate(original)).first;
        list(original, it->second);
    }
    const std::string& result = it->second;
    if (result == original) return text;
    if (const auto place = places.find(result); place != places.end()) return static_cast<gpr>(static_cast<int32_t>(place->second));
    if (next + result.size() + 1 > kSize) { next = 0; places.clear(); }
    const uint32_t address = kPlace + next;
    const gpr to = static_cast<gpr>(static_cast<int32_t>(address));
    for (size_t i = 0; i <= result.size(); i++) MEM_B(i, to) = result.c_str()[i];
    next += uint32_t(result.size() + 1);
    places.emplace(result, address);
    return to;
}

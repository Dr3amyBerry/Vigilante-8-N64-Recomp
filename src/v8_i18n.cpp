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

    struct Pattern { std::string original, spanish; }; // With * for any text and # for a number
    static std::unordered_map<std::string, std::string> g_phrases;
    static std::unordered_map<uint64_t, std::string> g_stories;
    static std::vector<Pattern> g_patterns;

    static void prepare() {
        for (size_t i = 0; i < texts::kPhraseCount; i++) {
            const std::string original = texts::kPhrases[i].original, spanish = font_text(texts::kPhrases[i].spanish);
            if (original.find_first_of("*#") == std::string::npos) g_phrases.emplace(original, spanish);
            else g_patterns.push_back({ original, spanish });
        }
        for (size_t i = 0; i < texts::kStoryCount; i++) g_stories.emplace(texts::kStories[i].original, font_text(texts::kStories[i].spanish));
    }

    static bool number(const std::string& text) {
        return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
    }

    // What there is in the place of each * and # of a pattern
    static bool match(const char* pattern, const std::string& text, size_t at, std::vector<std::string>& kept) {
        for (; *pattern != 0 && *pattern != '*' && *pattern != '#'; pattern++, at++) if (at >= text.size() || text[at] != *pattern) return false;
        if (*pattern == 0) return at == text.size();
        for (size_t end = text.size(); end > at; end--) {
            const std::string part = text.substr(at, end - at);
            if (*pattern == '#' && !number(part)) continue;
            kept.push_back(part);
            if (match(pattern + 1, text, end, kept)) return true;
            kept.pop_back();
        }
        return false;
    }

    static bool phrase(const std::string& text, std::string& spanish) {
        if (const auto it = g_phrases.find(text); it != g_phrases.end()) { spanish = it->second; return true; }
        if (const auto it = g_stories.find(hash(text)); it != g_stories.end()) { spanish = it->second; return true; }
        for (const Pattern& pattern : g_patterns) {
            std::vector<std::string> kept;
            if (!match(pattern.original.c_str(), text, 0, kept)) continue;
            spanish.clear();
            size_t next = 0;
            for (const char c : pattern.spanish) {
                if ((c != '*' && c != '#') || next >= kept.size()) { spanish += c; continue; }
                std::string inner; // "PLAYER 2 destroyed!"
                spanish += c == '*' && phrase(kept[next], inner) ? inner : kept[next];
                next++;
            }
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

    static std::atomic<bool> g_waiting{ false };
    static std::mutex g_wait_mutex;
    static std::set<std::string> g_drawn;

    bool text_seen(const std::string& part) {
        std::lock_guard<std::mutex> lock(g_wait_mutex);
        g_waiting = true;
        return std::any_of(g_drawn.begin(), g_drawn.end(), [&](const std::string& text) { return text.find(part) != std::string::npos; });
    }
    void forget_texts() {
        std::lock_guard<std::mutex> lock(g_wait_mutex);
        g_drawn.clear();
    }
    static void drawn(const std::string& text) {
        if (!g_waiting.load(std::memory_order_relaxed)) return;
        std::lock_guard<std::mutex> lock(g_wait_mutex);
        g_drawn.insert(text);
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
#ifdef V8_SECOND
        // Room for one more letter, after the last ones that were added
        bool add(int c, Glyph glyph, uint32_t most) {
            if (next < 0 || next + glyph.width > width) {
                if (uint32_t(pages) >= most) return false;
                pages++;
                next = 0;
            }
            glyph.x = next;
            glyph.page = pages - 1;
            next += glyph.width;
            set(c, glyph);
            return true;
        }
        int pages = 0, next = -1;
#endif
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

#ifdef V8_SECOND
    // ---- Fonts of 2nd Offense ----
    // Some of its fonts don't have the accents, nor room for them. The game uses a copy instead, with more pages at the end where
    // the letters that are missing are drawn.
    constexpr uint32_t kFontPlace = 0x80AD0000, kFontSize = 0x30000; // After the translated texts
    static uint32_t g_font_next = 0;
    static std::unordered_map<uint64_t, uint32_t> g_font_copies;   // By its content
    static std::unordered_map<uint32_t, uint32_t> g_font_originals; // Where the game has the one of each copy

    // The picture of a letter, moved and squeezed until it goes from one row to another
    static Font::Rows fit(const Font::Rows& rows, int top, int bottom) {
        const int from = top_row(rows), to = bottom_row(rows);
        Font::Rows result(rows.size(), std::vector<int>(rows[0].size()));
        const double step = double(to - from + 1) / (bottom - top + 1);
        for (int y = top; y <= bottom; y++) for (size_t x = 0; x < rows[0].size(); x++) {
            const double first = from + (y - top) * step, last = first + step;
            double ink = 0.0;
            for (int s = int(first); s <= to && s < last; s++) ink += rows[s][x] * (std::min(last, s + 1.0) - std::max(first, double(s)));
            result[y][x] = std::clamp(int(std::lround(ink / step)), 0, 15);
        }
        return result;
    }

    // A thick line, or the wave of a tilde, over what there is
    static void stroke(Font::Rows& rows, double x0, double y0, double x1, double y1, double thick, double wave) {
        for (int y = 0; y < int(rows.size()); y++) for (int x = 0; x < int(rows[y].size()); x++) {
            int covered = 0;
            for (int s = 0; s < 16; s++) {
                const double px = x + ((s & 3) + 0.5) / 4.0, py = y + ((s >> 2) + 0.5) / 4.0;
                const double dx = x1 - x0, dy = y1 - y0, along = std::clamp(((px - x0) * dx + (py - y0) * dy) / std::max(dx * dx + dy * dy, 0.01), 0.0, 1.0);
                const double cx = x0 + along * dx, cy = y0 + along * dy - wave * std::sin(along * 6.283185);
                covered += (px - cx) * (px - cx) + (py - cy) * (py - cy) <= thick * thick / 4.0;
            }
            rows[y][x] = std::max(rows[y][x], covered * 15 / 16);
        }
    }

    static void complete(Font& font, uint32_t end) {
        static constexpr struct { int letter; char base, sign; } kLetters[] = {
            { 0xC1, 'A', '\'' }, { 0xC9, 'E', '\'' }, { 0xCD, 'I', '\'' }, { 0xD3, 'O', '\'' }, { 0xDA, 'U', '\'' }, { 0xDC, 'U', ':' }, { 0xD1, 'N', '~' },
            { 0xE1, 'a', '\'' }, { 0xE9, 'e', '\'' }, { 0xED, 'i', '\'' }, { 0xF3, 'o', '\'' }, { 0xFA, 'u', '\'' }, { 0xFC, 'u', ':' }, { 0xF1, 'n', '~' },
            { 0xA1, '!', 0 }, { 0xBF, '?', 0 } };
        const Font::Rows tall = font.read('E');
        const int top = top_row(tall), bottom = bottom_row(tall), size = bottom - top + 1;
        const double thick = std::max(1.4, size / 8.0);
        const int high = std::max(3, int(std::lround(size * 0.24)));
        for (const auto& one : kLetters) {
            if (font.has(one.letter) || !font.has(one.base)) continue;
            const Glyph glyph = font.get(one.base);
            Font::Rows rows = font.read(one.base);
            constexpr int kSide = 4; // The accent can be wider than an i
            for (auto& row : rows) { row.insert(row.begin(), kSide, 0); row.insert(row.end(), kSide, 0); }
            int left, right;
            if (one.sign == 0) { // Upside down, and a bit lower if there are small letters
                const Font::Rows old = rows;
                const int first = top_row(old), last = bottom_row(old), down = std::min(font.height - 1 - last, int(std::lround(size * 0.22)));
                for (auto& row : rows) std::fill(row.begin(), row.end(), 0);
                columns(old, 0, font.height, left, right);
                for (int y = first; y <= last; y++) for (int x = left; x <= right; x++) rows[first + last - y + down][left + right - x] = old[y][x];
            } else {
                const int below = bottom_row(rows);
                if (one.base == 'i') { // Without its dot
                    const int body = top_row(font.read('n'));
                    for (int y = 0; y < body; y++) std::fill(rows[y].begin(), rows[y].end(), 0);
                }
                int start = top_row(rows);
                if (start < high + 1) { // Capital letters get smaller when there's no room above, as the ones that some fonts have
                    start = high + 1;
                    rows = fit(rows, start, below);
                }
                columns(rows, 0, font.height, left, right);
                const double middle = (left + right + 1) / 2.0, up = start - 1 - high + thick / 2.0, low = start - 1 - thick / 2.0;
                if (one.sign == '\'') stroke(rows, middle - high * 0.22, low, middle + high * 0.45, up, thick, 0.0);
                else if (one.sign == '~') stroke(rows, middle - size * 0.24, (up + low) / 2.0, middle + size * 0.24, (up + low) / 2.0, thick * 0.8, high * 0.24);
                else for (const double side : { -0.2, 0.2 }) stroke(rows, middle + side * size, low, middle + side * size, low, thick * 1.2, 0.0);
            }
            columns(rows, 0, font.height, left, right);
            left = std::max(left - 1, 0);
            right = std::min(right + 1, int(rows[0].size()) - 1);
            if (!font.add(one.letter, { 0, 0, right - left + 1, glyph.advance, glyph.shift - kSide + left }, end)) return;
            for (auto& row : rows) row = std::vector<int>(row.begin() + left, row.begin() + right + 1);
            font.draw(one.letter, rows);
        }
    }

    static gpr copy_font(uint8_t* rdram, gpr data) {
        const Font old(rdram, data);
        const uint32_t table = 8 + 5 * old.count, picture = uint32_t(MEM_W(0, data)), page = uint32_t(old.width * old.height / 2);
        const uint32_t pages = MEM_HU(6, ADD32(data, picture)) / uint32_t(old.height);
        if (old.first != 0x20 || old.count < 0x3B || old.count > 0xE0 || old.height > 48 || old.width > 512 || page == 0 || pages == 0 || pages > 32
            || picture < table || picture > table + 16 || !old.has('E') || !old.has('N')) return data;
        std::string content;
        for (uint32_t i = 0; i < picture + 8 + pages * page; i++) content += char(MEM_B(i, data));
        const uint64_t key = hash(content);
        auto found = g_font_copies.find(key);
        if (found == g_font_copies.end()) {
            constexpr uint32_t kCount = 0xE0, kPicture = 8 + 5 * kCount;
            const uint32_t room = kPicture + 8 + (pages + 8) * page;
            if (g_font_next + room > kFontSize) return data;
            const uint32_t place = kFontPlace + g_font_next;
            const gpr to = static_cast<gpr>(static_cast<int32_t>(place));
            for (uint32_t i = 0; i < room; i++) MEM_B(i, to) = 0;
            for (uint32_t i = 0; i < table; i++) MEM_B(i, to) = content[i];
            for (uint32_t i = 0; i < 8 + pages * page; i++) MEM_B(kPicture + i, to) = content[picture + i];
            MEM_W(0, to) = int32_t(kPicture);
            MEM_B(4, to) = int8_t(kCount);
            Font font(rdram, to);
            font.pages = int(pages);
            if (font.has(0xC0) && font.has(0xDB)) compose(font);
            complete(font, pages + 8);
            MEM_H(6, ADD32(to, kPicture)) = int16_t(font.pages * font.height);
            g_font_next += (kPicture + 8 + uint32_t(font.pages) * page + 15) & ~15u;
            found = g_font_copies.emplace(key, place).first;
        }
        g_font_originals[found->second] = static_cast<uint32_t>(data);
        return static_cast<gpr>(static_cast<int32_t>(found->second));
    }
#endif
}

static bool in_memory(gpr address) { return static_cast<uint32_t>(address) - 0x80000000u < 0x1000000u; }

// A font has just been loaded. It's the same in both languages, because the names of the players can have accents too.
extern "C" gpr v8_hook_font(uint8_t* rdram, gpr data) {
    if (!in_memory(data) || (MEM_W(0, data) & 0xFFFF0000) != 0) return data;
#ifdef V8_SECOND
    return v8::copy_font(rdram, data);
#else
    v8::Font font(rdram, data);
    // Only the ones with all the letters. The others are numbers or the ones of the passcode.
    if (font.first != 0x20 || font.count < 0xBD || font.height > 48 || font.width > 512 || !font.has(0xC0)) return data;
    v8::compose(font);
    return data;
#endif
}

#ifdef V8_SECOND
// What the game frees is what it loaded.
extern "C" gpr v8_hook_font_free(gpr data) {
    if (static_cast<uint32_t>(data) - v8::kFontPlace >= v8::kFontSize) return data;
    const auto original = v8::g_font_originals.find(static_cast<uint32_t>(data));
    return original == v8::g_font_originals.end() ? data : static_cast<gpr>(static_cast<int32_t>(original->second));
}
#endif

// The page of the Controller Pak says now that the game is saved by itself. The Spanish of this is with the rest of the texts.
static std::string english(const std::string& text) {
    static const struct { const char* original; const char* english; } kTexts[] = {
        { "ControllerPak", "Saving" }, { "CONTROLLER PAK", "SAVING" }, { "CONTROLLER PAK #", "SAVING" }, { "Controller Pak #", "Player #" },
        { "(NONE INSERTED)", "(AUTOMATIC)" }, { "(none inserted)", "(automatic)" },
        { "There is no Controller Pak", "The game is saved by itself:" }, { "in controller #", "there is nothing to do" }, { "in Controller #", "there is nothing to do" },
    };
    const bool numbered = text.size() > 2 && text[text.size() - 2] == ' ' && text.back() >= '0' && text.back() <= '9';
    const std::string general = numbered ? text.substr(0, text.size() - 1) + "#" : text;
    for (const auto& one : kTexts) {
        if (general != one.original) continue;
        std::string result = one.english;
        if (numbered && result.back() == '#') result.back() = text.back();
        return result;
    }
    return text;
}

// font is 0 when the game only copies the text, to draw it later.
extern "C" gpr v8_hook_text(uint8_t* rdram, gpr font, gpr text) {
    using namespace v8;
    if (!in_memory(text)) return text;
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
#ifdef V8_SECOND
    static constexpr uint32_t kPlace = 0x80A90000, kSize = 0x40000; // The fonts go after them.
#else
    static constexpr uint32_t kPlace = 0x80A90000, kSize = 0x60000;
#endif
    static std::mutex mutex;
    static std::unordered_map<std::string, uint32_t> places;
    static std::unordered_map<std::string, std::string> known;
    static uint32_t next = 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (g_phrases.empty()) prepare();
    auto it = known.find(original);
    if (it == known.end()) {
        if (known.size() > 2000) known.clear(); // The results of the matches are always different
        it = known.emplace(original, get_language() == Language::Spanish ? translate(original) : english(original)).first;
        list(original, it->second);
    }
    const std::string& result = it->second;
    drawn(result);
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

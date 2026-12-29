#pragma once
#include <cstdint>
#include <string>

namespace v8 {
    enum class Language : int {
        English = 0,
        Spanish = 1,
    };

    void set_language(Language lang);
    Language get_language();

    // Text in UTF-8 as the fonts of the game have it: one byte for each letter. The letters that no font has lose their accent.
    std::string font_text(const std::string& utf8);
}

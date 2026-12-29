#pragma once
#include <cstddef>
#include <cstdint>

// The Spanish texts, in UTF-8. The code that uses them is in v8_i18n.cpp.
namespace v8::texts {
    struct Phrase { const char* original; const char* spanish; };
    struct Story { uint64_t original; const char* spanish; };
    extern const Phrase kPhrases[];
    extern const size_t kPhraseCount;
    extern const Story kStories[];
    extern const size_t kStoryCount;
}

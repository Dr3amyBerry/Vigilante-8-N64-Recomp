#pragma once
#include <cstdint>

namespace v8 {
    enum class Language : int {
        English = 0,
        Spanish = 1,
    };

    void set_language(Language lang);
    Language get_language();

    // Patches null-terminated ASCII strings inside a loaded DLL region in N64 word-swapped RDRAM
    // when Spanish is selected. Strictly preserves original buffer capacities.
    void apply_dll_translation(uint8_t* rdram, uint32_t base_vram, uint32_t size, const char* dll_name);
}

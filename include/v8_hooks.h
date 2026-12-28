#pragma once
#include <stdio.h>
#include "recomp.h"

#ifdef __cplusplus
extern "C" {
#endif

void v8_hook_load_dll_begin(uint8_t* rdram, recomp_context* ctx);
void v8_hook_load_dll_end(uint8_t* rdram, recomp_context* ctx);
void v8_hook_unload_dll(uint8_t* rdram, recomp_context* ctx);
void v8_hook_poll_yield(uint8_t* rdram);
gpr v8_hook_wait_tick(uint8_t* rdram, gpr elapsed);
gpr v8_hook_cull_width(uint8_t* rdram, gpr width);
gpr v8_hook_flare_x(uint8_t* rdram, gpr x);
gpr v8_hook_flare_depth_x(uint8_t* rdram, gpr x);
gpr v8_hook_flare_depth(uint8_t* rdram, gpr y, gpr depth);
void v8_hook_terrain_corners(uint8_t* rdram, recomp_context* ctx);
void v8_hook_arena_mode(uint8_t* rdram);
void v8_hook_arena(uint8_t* rdram, recomp_context* ctx);
void v8_hook_music_begin(void);
int v8_hook_music_invalid(uint8_t* rdram, recomp_context* ctx);
void v8_hook_sky_panels(uint8_t* rdram, recomp_context* ctx);
void v8_hook_combo(uint8_t* rdram, recomp_context* ctx);
void v8_hook_start_weapons(uint8_t* rdram, recomp_context* ctx);

#ifdef __cplusplus
}

// Combo buttons. The state is 0 outside a match or if the selected weapon has no combos; otherwise the weapon (1 to 5) plus
// 0x100 when it can fire. A request (1 or 2) only ever fires the selected weapon.
int v8_combo_state();
// True during a match, but not in the demos, which run at 30 FPS on purpose.
bool v8_match_running();
void v8_request_combo(int combo);
#endif

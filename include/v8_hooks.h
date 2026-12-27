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

#ifdef __cplusplus
}
#endif

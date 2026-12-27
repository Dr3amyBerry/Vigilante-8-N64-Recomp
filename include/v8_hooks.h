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

#ifdef __cplusplus
}
#endif

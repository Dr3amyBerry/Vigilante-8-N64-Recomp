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
// The progress, in v8_save.cpp
void v8_hook_save_load(uint8_t* rdram, recomp_context* ctx);
void v8_hook_save_results(void);
void v8_hook_fatal(uint8_t* rdram, recomp_context* ctx); // Only in 2nd Offense
gpr v8_hook_wait_tick(uint8_t* rdram, gpr elapsed);
gpr v8_hook_clock(uint8_t* rdram, gpr next);
void v8_hook_wait_screen(uint8_t* rdram);
void v8_hook_song_stopped(uint8_t* rdram, recomp_context* ctx);
void v8_hook_path(recomp_context* ctx);
void v8_hook_sound_seed(uint8_t* rdram, int begin);
void v8_hook_pause(int player);
void v8_hook_car_place(gpr place);
gpr v8_hook_car_model(uint8_t* rdram, gpr model, gpr* row);
gpr v8_hook_selector_bar(uint8_t* rdram, int player, gpr bar, gpr value);
gpr v8_hook_cars_loaded(gpr drivers);
gpr v8_hook_special_driver(uint8_t* rdram, gpr car, gpr driver);
void v8_hook_special_model(uint8_t* rdram, gpr car, gpr* model, gpr* part);
gpr v8_hook_car_sound(uint8_t* rdram, gpr car, int kind, gpr sound);
void v8_hook_special_shot(uint8_t* rdram, gpr car, gpr weapon);
void v8_hook_special_shot_end(void);
// Special weapons programmed by the users, in v8_special.cpp
gpr v8_hook_special_function(uint8_t* rdram, recomp_context* ctx, gpr car, int mount, gpr function, int start);
void v8_hook_special_step(uint8_t* rdram, recomp_context* ctx);
void v8_hook_special_forget(void);
int v8_hook_special_scripted(uint8_t* rdram, gpr weapon);
void v8_own_sound(int player, int sound); // The next sound that starts will be this one of the car of the player
void v8_hook_sound(uint8_t* rdram, recomp_context* ctx);
void v8_hook_sound_end(void);
void v8_hook_cars_forget(void);
enum { SELECTOR_OPEN, SELECTOR_PHOTO, SELECTOR_MODEL, SELECTOR_CLOSE };
void v8_hook_selector(int player, int moment, gpr driver);
void v8_hook_selector_photo(uint8_t* rdram, gpr image);
gpr v8_hook_selector_text(uint8_t* rdram, int player, int line, gpr text);
int v8_hook_selector_differ(int player, int other);
// The menu of the arenas, with the tracks of the users
gpr v8_hook_arenas_signs(uint8_t* rdram, gpr model);
gpr v8_hook_arenas_list(uint8_t* rdram, gpr list, gpr count);
gpr v8_hook_arenas_place(void);
gpr v8_hook_arenas_table(uint8_t* rdram, gpr table);
gpr v8_hook_arenas_free(gpr model);
gpr v8_hook_arenas_chosen(uint8_t* rdram, gpr position);
gpr v8_hook_selector_move(int player, gpr buttons, gpr locked, gpr next);
void v8_hook_views(uint8_t* rdram);
void v8_hook_view_cameras(uint8_t* rdram, recomp_context* ctx);
void v8_hook_view_end(uint8_t* rdram, recomp_context* ctx);
gpr v8_hook_hud_target(uint8_t* rdram, gpr previous);
gpr v8_hook_flare_list(gpr list);
gpr v8_hook_pause_picture(uint8_t* rdram, gpr picture);
void v8_hook_submit(uint8_t* rdram, recomp_context* ctx);
void v8_hook_view(uint8_t* rdram, recomp_context* ctx);
gpr v8_hook_cull_width(uint8_t* rdram, gpr width);
void v8_hook_plane_begin(gpr distance);
void v8_hook_plane_corners(uint8_t* rdram, recomp_context* ctx);
void v8_hook_water_tiles(uint8_t* rdram, recomp_context* ctx);
void v8_hook_match_step(uint8_t* rdram, recomp_context* ctx);
gpr v8_hook_camera_ground(uint8_t* rdram, gpr camera, gpr target, gpr ground);
gpr v8_hook_arena_path(uint8_t* rdram, gpr path); // 2nd Offense
// The cars of the users there
void v8_hook_own_cars(uint8_t* rdram);
gpr v8_hook_own_model(uint8_t* rdram, gpr model, gpr place, gpr vehicle);
gpr v8_hook_own_data(uint8_t* rdram, gpr model, gpr row);
gpr v8_hook_own_improved(uint8_t* rdram, gpr car, gpr row);
gpr v8_hook_own_loaded(gpr drivers);
gpr v8_hook_selector_model(uint8_t* rdram, int player, gpr vehicle, gpr model);
gpr v8_hook_selector_free(int player, gpr model);
int v8_hook_selector_own(int player);
gpr v8_hook_selector_models(gpr drivers);
gpr v8_hook_own_weapons(uint8_t* rdram, gpr car, gpr weapons);
gpr v8_hook_own_special(uint8_t* rdram, gpr car, gpr driver);
void v8_hook_own_special_model(uint8_t* rdram, gpr car, gpr* model, gpr* part);
gpr v8_hook_own_engine(uint8_t* rdram, gpr car, gpr sound);
gpr v8_hook_own_voice(uint8_t* rdram, gpr car, gpr sound);
void v8_hook_own_shot(uint8_t* rdram, gpr car, gpr weapon);
void v8_hook_own_shot_end(void);
void v8_hook_own_sound(uint8_t* rdram, recomp_context* ctx);
void v8_hook_own_sound_end(void);
gpr v8_hook_terrain_width(uint8_t* rdram, gpr width, gpr depth); // 2nd Offense
gpr v8_hook_flare_x(uint8_t* rdram, gpr x);
gpr v8_hook_flare_depth_x(uint8_t* rdram, gpr x);
gpr v8_hook_flare_depth(uint8_t* rdram, gpr y, gpr depth);
void v8_hook_terrain_corners(uint8_t* rdram, recomp_context* ctx);
void v8_hook_arena_mode(uint8_t* rdram);
void v8_hook_arena(uint8_t* rdram, recomp_context* ctx);
// Files of the game that come from somewhere else
void v8_hook_file_name(uint8_t* rdram, uint64_t name);
void v8_hook_file_open(uint8_t* rdram, uint64_t* place, uint64_t* size);
uint64_t v8_hook_arena_function(uint64_t function);
int v8_hook_file_read(uint8_t* rdram, uint64_t to, uint64_t from, uint64_t size);
void v8_hook_music_begin(void);
int v8_hook_music_invalid(uint8_t* rdram, recomp_context* ctx);
void v8_hook_sky_panels(uint8_t* rdram, recomp_context* ctx);
void v8_hook_combo(uint8_t* rdram, recomp_context* ctx);
void v8_hook_start_weapons(uint8_t* rdram, recomp_context* ctx);
// Texts: the letters that a font lacks, and the translation of a text when the game uses it
gpr v8_hook_font(uint8_t* rdram, gpr data);
gpr v8_hook_font_free(gpr data); // 2nd Offense
gpr v8_hook_text(uint8_t* rdram, gpr font, gpr text);
// Marks where each piece of the HUD starts: a piece below, or one of these
enum { HUD_BEGIN = -1, HUD_END = -2, HUD_FIXED = -3, HUD_PANEL = -4 };
void v8_hook_hud(uint8_t* rdram, recomp_context* ctx, int piece);

#ifdef __cplusplus
}

// Combo buttons. The state is 0 outside a match or if the selected weapon has no combos; otherwise the weapon (from 1),
// plus 0x100, 0x200 and 0x400 when each combo can fire, and how many it has from 0x1000. A request (from 1) only ever fires the
// selected weapon.
int v8_combo_state();
// True during a match, but not in the demos, which run at 30 FPS on purpose.
bool v8_match_running();
// This device is computing what it missed of a network match: nothing has to be drawn or heard.
bool v8_catching_up();
void v8_request_combo(int combo);

namespace v8::special { uint64_t mark(); } // Of what the scripts of all the cars keep, to compare two devices

namespace v8 {
    enum { HUD_RADAR, HUD_WEAPON, HUD_ARMOR, HUD_TARGET, HUD_PIECES };
    // Center of a piece of the HUD, from 0 to 1 across the whole screen. Negative: next to the border.
    void set_hud_position(int piece, float x, float y);
}
#endif

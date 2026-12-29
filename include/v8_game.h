#pragma once
// Which of the two games this is

#define V8_SECOND_ROM "Vigilante 8 - 2nd Offense (USA).z64"
#define V8_SECOND_FOLDER "rom_extract/2nd_offense/"

#ifdef V8_SECOND
#define V8_GAME_NAME "Vigilante 8: 2nd Offense"
#define V8_GAME_ROM V8_SECOND_ROM
#define V8_GAME_FOLDER V8_SECOND_FOLDER
#define V8_GAME_ID "v82_us"
#else
#define V8_GAME_NAME "Vigilante 8"
#define V8_GAME_ROM "Vigilante 8 (USA).z64"
#define V8_GAME_FOLDER "rom_extract/"
#define V8_GAME_ID "v8_us"
#endif
// The programs of the two games, which share the launcher of the first one
#define V8_FIRST_PROGRAM L"Vigilante8Recomp.exe"
#define V8_SECOND_PROGRAM L"Vigilante82Recomp.exe"
#define V8_U8(text) u8"" text

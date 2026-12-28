#pragma once
// Notices and chat of a match of the local network in Windows, over the picture of the game. They also have to be seen when the
// game can't go on because the signal was lost. All of it runs in the thread of the window of the game.

#include <string>

namespace v8::notices {
    // Has to be called often. The window is an HWND.
    void update(void* game_window);
    bool writing();
    void write(bool on);              // Starts or cancels a message
    void type(const std::string& utf8);
    void erase();
    void send();
}

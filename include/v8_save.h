#pragma once
// The progress is saved by itself. The games ask for a Controller Pak and a trip to its menu; here, what they would write in it
// is kept in a file each time it changes, and it's put back when the game starts.

#include <filesystem>
#include <string>

namespace v8::save {
    // Reads what was saved. Before opening a room, as everybody plays with the progress of the host.
    void open(const std::filesystem::path& folder);
    const std::string& data();                 // Empty: nothing saved yet
    void borrow(const std::string& data);      // Joining a match: use the progress of the host, and don't write it here
}

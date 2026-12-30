#include "v8_room.h"

#include <winsock2.h>
#include <windows.h>

#include <cstdio>
#include <sstream>

namespace v8::room {
#ifndef V8_SECOND
namespace {
    HANDLE g_process = nullptr, g_to = nullptr, g_from = nullptr;
    std::string g_received;
    Seen g_seen;

    void write(const std::string& line) {
        DWORD written = 0;
        if (g_to != nullptr) WriteFile(g_to, line.data(), DWORD(line.size()), &written, nullptr);
    }

    void forget() {
        for (HANDLE* handle : { &g_to, &g_from, &g_process }) {
            if (*handle != nullptr) CloseHandle(*handle);
            *handle = nullptr;
        }
    }

    Seen read(const std::string& text) {
        Seen seen;
        seen.text = text;
        std::istringstream lines(text);
        std::string line;
        for (bool first = true; std::getline(lines, line); first = false) {
            std::vector<std::string> parts;
            std::istringstream fields(line);
            for (std::string part; std::getline(fields, part, '\t');) parts.push_back(part);
            const auto number = [&](size_t i) { return i < parts.size() ? std::atoi(parts[i].c_str()) : 0; };
            if (first) {
                seen.state = net::State(number(0));
                seen.reason = net::Reason(number(1));
            } else if (!parts.empty() && parts[0] == "S") {
                seen.sharing = { number(1), number(2), number(3) };
            } else if (!parts.empty() && parts[0] == "P") {
                seen.players.push_back({ number(1), parts.size() > 3 ? parts[3] : std::string(), number(2) != 0 });
            }
        }
        return seen;
    }
}

bool open(const std::filesystem::path& program, const std::wstring& options, const std::string& address, const std::string& name) {
    close();
    SECURITY_ATTRIBUTES inherit{ sizeof(inherit), nullptr, TRUE };
    HANDLE its_input = nullptr, its_output = nullptr;
    if (!CreatePipe(&its_input, &g_to, &inherit, 0)) return false;
    if (!CreatePipe(&g_from, &its_output, &inherit, 0)) {
        CloseHandle(its_input);
        forget();
        return false;
    }
    // Our ends stay here: if the other program had them too, it would never notice that the launcher is gone.
    SetHandleInformation(g_to, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(g_from, HANDLE_FLAG_INHERIT, 0);
    std::wstring line = L"\"" + program.wstring() + L"\" " + options + L" --room";
    STARTUPINFOW start{ sizeof(start) };
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = its_input;
    start.hStdOutput = its_output;
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    const bool created = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process);
    CloseHandle(its_input);
    CloseHandle(its_output);
    if (!created) {
        forget();
        return false;
    }
    CloseHandle(process.hThread);
    g_process = process.hProcess;
    AllowSetForegroundWindow(process.dwProcessId); // Its window comes later, and has to be in front
    g_seen = {};
    g_seen.state = net::State::Joining;
    g_received.clear();
    write(address + "\n" + name + "\n");
    return true;
}

bool is_open() { return g_process != nullptr; }

const Seen& look() {
    char data[1024];
    DWORD ready = 0, count = 0;
    while (g_from != nullptr && PeekNamedPipe(g_from, nullptr, 0, nullptr, &ready, nullptr) && ready > 0
        && ReadFile(g_from, data, std::min<DWORD>(ready, sizeof(data)), &count, nullptr) && count > 0) g_received.append(data, count);
    // An empty line ends each one
    for (size_t end; (end = g_received.find("\n\n")) != std::string::npos; g_received.erase(0, end + 2)) g_seen = read(g_received.substr(0, end + 1));
    if (g_process != nullptr && g_seen.state != net::State::Ready && g_seen.state != net::State::Failed && WaitForSingleObject(g_process, 0) == WAIT_OBJECT_0) {
        g_seen.state = net::State::Failed;
        g_seen.reason = net::Reason::None;
    }
    return g_seen;
}

void begin() { write("begin\n"); }

void close() {
    forget(); // It notices that nobody is on the other side
    g_seen = {};
}

#else

bool serve() {
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE), output = GetStdHandle(STD_OUTPUT_HANDLE);
    std::string received, last;
    const auto say = [&](const std::string& text) {
        DWORD written = 0;
        if (text != last) WriteFile(output, (text + "\n").data(), DWORD(text.size() + 1), &written, nullptr);
        last = text;
    };
    int line_number = 0;
    std::string address;
    for (;; Sleep(20)) {
        char data[256];
        DWORD ready = 0, count = 0;
        // Without the launcher there is no room.
        if (!PeekNamedPipe(input, nullptr, 0, nullptr, &ready, nullptr)) break;
        if (ready > 0 && ReadFile(input, data, std::min<DWORD>(ready, sizeof(data)), &count, nullptr)) received.append(data, count);
        for (size_t end; (end = received.find('\n')) != std::string::npos; received.erase(0, end + 1)) {
            const std::string line = received.substr(0, end);
            if (line_number == 0) {
                address = line;
            } else if (line_number == 1) {
                net::Config config;
                config.room = true;
                config.host = address.empty();
                config.address = address;
                config.name = line;
                config.players = net::kMaxPlayers;
                if (!net::start(config)) {
                    say(std::to_string(int(net::State::Failed)) + "\t0\n");
                    return false;
                }
            } else if (line == "begin") {
                net::begin_match();
            }
            line_number++;
        }
        if (line_number < 2) continue;
        say(net::describe());
        if (net::state() == net::State::Ready) return true;
        if (net::state() == net::State::Failed) break;
    }
    net::stop();
    return false;
}

#endif
}

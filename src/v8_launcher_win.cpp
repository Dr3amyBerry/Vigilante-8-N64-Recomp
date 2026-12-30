#include "v8_launcher.h"
#include "v8_editor.h"
#include "v8_mods.h"
#include "v8_net.h"
#include "v8_room.h"
#include "v8_save.h"

#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <objidl.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
namespace Gdiplus {
    using std::max;
    using std::min;
}
#include <gdiplus.h>

#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <sstream>
#include <unordered_map>
#include <vector>

#include <SDL.h>
#include "xxHash/xxh3.h"

namespace v8::launcher {
namespace {
    using Gdiplus::Color;
    using Gdiplus::RectF;

    // The two ROMs, in .z64 format
    struct Rom { uintmax_t size; uint64_t hash; const wchar_t* title; const wchar_t* name; };
    constexpr Rom kRoms[2] = { { 8 * 1024 * 1024, 0x43C254629928B027, L"VIGILANTE 8", L"Vigilante 8 (USA)" },
                               { 12 * 1024 * 1024, 0x2B8C3EFB65731C4F, L"2ND OFFENSE", L"Vigilante 8: 2nd Offense (USA)" } };
    const std::wstring kGames[2] = { L"Vigilante 8", L"2nd Offense" };
    constexpr float kWidth = 960.0f, kHeight = 540.0f; // Everything is placed on this size and then scaled
    // The two sides of a screen, and the stripe that goes between them. The editor has the view and a panel.
    constexpr float kLeft = 48.0f, kLeftWidth = 292.0f, kRight = 428.0f, kRightWidth = 480.0f, kBottom = 504.0f, kStripe = 384.0f, kSlope = 0.075f;
    constexpr float kPanel = 580.0f, kPanelWidth = 350.0f;
    constexpr DWORD kAmber = 0xffffb547, kInk = 0xff14171b, kWhite = 0xfffff6e8, kGray = 0xffc1c7cf, kDim = 0xff8b939d, kSide = 0xff1e2329, kButton = 0xff2a3037;

    enum class Screen { Home, Search, Room, Garage, Car };
    enum class Edit { None, Name, Address, Row };
    // Focus goes by number, because the texts and the rooms change while the screen is open.
    enum Id { NONE, PLAY, MULTI, GRAPHICS, CONTROLS, GENERAL, ASPECT, WINDOW, DISPLAY, DETAIL, RATE, LANGUAGE, ROM,
              NAME, CREATE, ADDRESS, BACK, BEGIN, LEAVE, MODS, IMPORT, FOLDER, SAVE, REMOVE, UNDO, NEW, SHOW_CARS, SHOW_TRACKS, FIRST, SECOND, TABS = 60, ROOMS = 100, CARS = 200,
              ROW = 10000, MINUS = 20000, PLUS = 30000, FILE_OF = 40000, LISTEN = 50000 }; // The last ones, plus the number of the row

    struct Item {
        int id = NONE;
        RectF area;
        std::wstring text, detail, value; // The second one goes under it, and the last one on the right
        float size = 15.0f;
        DWORD color = kWhite;
        bool primary = false, enabled = true, title = false, centered = false, box = false, lines = false;
        bool flat = false, empty = false, chosen = false; // Without a box until the mouse comes, only its edge, or the one of several that is on
        std::function<void()> action;
        std::function<void(int)> step; // Left and right change it
        bool pointer = false;         // Only for the mouse: with the keys, its row does the same
        float bar = -1.0f;            // From 0 to 1
        float arrow = -1.0f;          // From closed to open
        float taken = 0.0f;           // What other buttons take of its right side
        int number = 0;
        bool inside = false;          // In the list, that moves with the wheel
        float cut = 0.0f;             // Where a part that is opening ends
        int key = 0;                  // For what is moving, if its order can change
    };
    // How an item looks now, on its way to how it has to look
    struct Look { float shown = 0.0f, over = 0.0f, focus = 0.0f, chosen = 0.0f; bool inside = false; };

    struct State {
        std::filesystem::path folder;
        Settings* settings = nullptr;
        HWND window = nullptr;
        Screen screen = Screen::Home;
        int section = NONE, focus = PLAY, hover = NONE;
        Edit edit = Edit::None;
        std::wstring typed, notice, last;
        bool both = false, rom_ready[2] = {}, host = false, play = false, done = false;
        std::filesystem::path other;  // The program of the second game
        std::string address;          // Of the room that is open
        std::vector<Item> items;
        float scale = 1.0f, left = 0.0f, top = 0.0f;
        SDL_GameController* pad = nullptr;
        uint32_t pad_held = 0;

        // The editor of cars and of tracks. What takes long is done in another thread, and the screen waits for it.
        editor::Section tab = editor::PLACE;
        int row = 0, sure = NONE;
        std::vector<editor::Entry> cars;
        std::string opened;
        std::future<std::string> work;
        std::function<void(const std::string&)> after;
        bool busy = false, tracks = false, dragging = false, sliding_map = false, painting = false;
        int sliding = NONE;           // The row whose bar is being dragged
        int held = NONE;
        std::chrono::steady_clock::time_point held_since;
        POINT mouse{};
        float slide = 0.0f;
        std::vector<uint32_t> view;
        int view_width = 0, view_height = 0;
        bool view_old = true;
        std::string sound;            // Has to last while it's playing

        // What moves
        std::unordered_map<int, Look> looks;
        float unfold[3] = {};         // The parts of the settings: from closed to open
        RectF list;                   // Where the list of the screen is, and how long it is
        float content = 0.0f, scroll = 0.0f, scroll_to = 0.0f, busy_for = 0.0f;
        bool scrolling = false, moving = false;
        int page = -1;
        Screen built = Screen::Home;
        std::map<std::pair<int, bool>, std::unique_ptr<Gdiplus::Font>> fonts;
        HDC back_dc = nullptr;
        HBITMAP back = nullptr;
        int back_width = 0, back_height = 0;
    };
    State g;
    const RectF kView{ 24.0f, 20.0f, 536.0f, 386.0f };

    std::wstring wide(const std::string& text) {
        std::wstring result(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), result.data(), int(result.size()));
        return result;
    }

    std::string narrow(const std::wstring& text) {
        std::string result(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), result.data(), int(result.size()), nullptr, nullptr);
        return result;
    }

    std::wstring label(const wchar_t* es, const wchar_t* en) {
        return g.settings->spanish ? es : en;
    }

    // How far the list can go, and the thumb of its bar
    float furthest() { return std::max(0.0f, g.content - g.list.Height); }
    RectF scroll_thumb() {
        const float height = std::max(30.0f, g.list.Height * g.list.Height / std::max(g.content, 1.0f)), most = furthest();
        return RectF(g.list.GetRight() + 7.0f, g.list.Y + (most > 0.0f ? g.scroll / most : 0.0f) * (g.list.Height - height), 4.0f, height);
    }

    // The next pictures are drawn one after the other until nothing moves.
    void wake() { g.moving = true; }

    // Which of the two games it is, or -1
    int check_rom(const std::filesystem::path& path) {
        std::error_code error;
        const uintmax_t size = path.empty() ? 0 : std::filesystem::file_size(path, error);
        for (int game = 0; game < 2; game++) {
            if (error || size != kRoms[game].size) continue;
            std::ifstream file(path, std::ios::binary);
            std::vector<char> data(size);
            if (file.read(data.data(), std::streamsize(data.size())) && XXH3_64bits(data.data(), data.size()) == kRoms[game].hash) return game;
        }
        return -1;
    }

    // ---------- Settings file ----------

    void load(const std::filesystem::path& path, Settings& s) {
        std::ifstream file(path);
        const auto number = [](const std::string& text, int low, int high) { return std::clamp(std::atoi(text.c_str()), low, high); };
        for (std::string line; std::getline(file, line);) {
            const size_t equal = line.find('=');
            if (equal == std::string::npos) continue;
            const std::string key = line.substr(0, equal), value = line.substr(equal + 1);
            if (key == "spanish") s.spanish = value == "1";
            else if (key == "widescreen") s.widescreen = value == "1";
            else if (key == "classic") s.classic = value == "1";
            else if (key == "detail") s.detail = number(value, 0, 2);
            else if (key == "window") s.window = number(value, 0, kFullscreen);
            else if (key == "display") s.display = number(value, 0, 15);
            else if (key == "name") s.name = value;
            else if (key == "address") s.address = value;
            else if (key == "rom" && !value.empty()) s.rom[0] = wide(value);
            else if (key == "rom2" && !value.empty()) s.rom[1] = wide(value);
            else if (key == "second") s.second = value == "1";
        }
    }

    void save(const std::filesystem::path& path, const Settings& s) {
        std::ofstream file(path);
        file << "spanish=" << s.spanish << "\nwidescreen=" << s.widescreen << "\nclassic=" << s.classic << "\ndetail=" << s.detail
             << "\nwindow=" << s.window << "\ndisplay=" << s.display << "\nname=" << s.name << "\naddress=" << s.address
             << "\nrom=" << narrow(s.rom[0].wstring()) << "\nrom2=" << narrow(s.rom[1].wstring()) << "\nsecond=" << s.second << "\n";
    }

    // ---------- What each button does ----------

    void go(Screen screen, int focus) {
        g.screen = screen;
        g.focus = focus;
        g.edit = Edit::None;
    }

    void finish(bool play) {
        g.play = play;
        g.done = true;
    }

    // The room of the second game is in its own program. See v8_room.h.
    net::State room_state() { return room::is_open() ? room::look().state : net::state(); }
    net::Reason room_reason() { return room::is_open() ? room::look().reason : net::reason(); }
    net::Sharing room_sharing() { return room::is_open() ? room::look().sharing : net::sharing(); }
    std::vector<net::Player> room_players() { return room::is_open() ? room::look().players : net::roster(); }
    std::string room_text() { return room::is_open() ? room::look().text : net::describe(); }

    void close_room() {
        room::close();
        net::stop();
    }

    void show_search() {
        close_room();
        go(Screen::Search, CREATE);
        if (!net::search(g.settings->name)) g.notice = label(L"No se pudo usar la red.", L"The network could not be used.");
    }

    std::wstring room_not_created() {
        return label(L"No se pudo crear la sala. ¿Hay otra abierta en este equipo?", L"The room could not be created. Is there another one open on this computer?");
    }

    void open_room(const std::string& address) {
        close_room();
        net::Config config;
        config.room = true;
        config.host = address.empty();
        config.address = address;
        config.name = g.settings->name;
        config.players = net::kMaxPlayers;
        g.host = config.host;
        g.address = address;
        g.notice.clear();
        if (g.settings->second) {
            if (room::open(g.other, second_options(*g.settings), address, config.name)) {
                go(Screen::Room, LEAVE);
                return;
            }
            show_search();
            g.notice = label(L"No se pudo abrir 2nd Offense.", L"2nd Offense could not be opened.");
            return;
        }
        save::open(g.folder);
        mods::offer(g.folder);
        if (net::start(config)) {
            go(Screen::Room, LEAVE);
            return;
        }
        show_search();
        g.notice = config.host ? room_not_created()
                               : label(L"Esa dirección no es válida.", L"That address isn't valid.");
    }

    // Goes to the room of the game that it plays, whichever is chosen now.
    void join_room(const std::string& address, int game) {
        if (!g.rom_ready[game]) {
            g.notice = label(L"En esa sala se juega a ", L"That room plays ") + kRoms[game].name + label(L". Falta su ROM.", L". Its ROM is missing.");
            return;
        }
        g.settings->second = game == 1;
        open_room(address);
    }

    // Empty if the user doesn't choose any. For tests, V8_LAUNCHER_PICK has the answer.
    std::filesystem::path pick_file(const wchar_t* filter) {
        if (const char* answer = std::getenv("V8_LAUNCHER_PICK")) return wide(answer);
        wchar_t path[1024] = {};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = g.window;
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = path;
        dialog.nMaxFile = 1024;
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&dialog) ? path : L"";
    }

    void pick_rom() {
        const std::filesystem::path path = pick_file(L"Nintendo 64 (*.z64)\0*.z64\0");
        if (path.empty()) return;
        const int game = check_rom(path); // Whichever of the two it is, it goes to its place
        if (game == 0 || (game == 1 && g.both)) {
            g.settings->rom[game] = path;
            g.settings->second = game == 1;
            g.rom_ready[game] = true;
            g.notice.clear();
        } else {
            g.notice = label(L"Archivo inválido. Elige ", L"Invalid file. Choose ") + kRoms[g.settings->second].name + label(L" en formato .z64.", L" in .z64 format.");
        }
    }

    // ---------- Cars of the user ----------

    std::filesystem::path cars_folder() { return g.folder / (g.tracks ? "tracks" : "cars"); }

    // Does something in another thread. If it's quick, nobody notices.
    void work(std::function<std::string()> action, std::function<void(const std::string&)> after) {
        if (g.busy) return;
        g.work = std::async(std::launch::async, std::move(action));
        g.after = std::move(after);
        g.busy = true;
        if (g.work.wait_for(std::chrono::milliseconds(120)) != std::future_status::ready) return;
        g.busy = false;
        g.after(g.work.get());
    }

    void show_garage() {
        editor::language(g.settings->spanish);
        editor::close();
        editor::tracks(g.tracks);
        PlaySoundW(nullptr, nullptr, 0);
        g.cars = editor::list(cars_folder());
        go(Screen::Garage, g.tracks ? NEW : IMPORT);
    }

    void show_car(const std::string& problem) {
        if (!problem.empty()) {
            show_garage();
            g.notice = wide(problem);
            return;
        }
        g.notice.clear();
        g.tab = editor::PLACE;
        g.sure = NONE;
        go(Screen::Car, TABS);
    }

    void open_car(const std::string& id) {
        g.opened = id;
        g.notice = label(L"Abriendo…", L"Opening…");
        work([id] { return editor::open(cars_folder(), id); }, show_car);
    }

    bool read_file(const std::filesystem::path& path, std::string& data) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (error || size > 192 * 1024 * 1024 || !std::filesystem::is_regular_file(path, error)) return false;
        std::ifstream file(path, std::ios::binary);
        data.resize(size_t(size));
        return bool(file.read(data.data(), std::streamsize(size)));
    }

    // Finds the other files of a model: its images are usually next to it.
    editor::Finder beside(const std::filesystem::path& path) {
        return [folder = path.parent_path()](const std::string& name, std::string& content) {
            for (const std::filesystem::path& place : { folder, folder / "textures", folder.parent_path() / "textures" }) if (read_file(place / wide(name), content)) return true;
            return false;
        };
    }

    void import_car(const std::filesystem::path& path) {
        if (path.empty()) return;
        g.opened.clear();
        g.notice = label(L"Importando…", L"Importing…");
        const std::string failure = narrow(label(L"No se puede leer el archivo.", L"The file can't be read."));
        work([path, failure] {
            std::string data;
            if (!read_file(path, data)) return failure;
            return editor::import(cars_folder(), narrow(path.filename().wstring()), data, beside(path));
        }, show_car);
    }

    void changed(const std::string& problem) { g.notice = wide(problem); }

    void change(std::function<std::string()> action) {
        g.notice.clear();
        g.sure = NONE;
        work(std::move(action), changed);
    }

    void pick_for(int row) {
        const bool photo = g.tracks || (row == g.row && g.tab == editor::DATA);
        const std::filesystem::path path = pick_file(g.tracks && row == editor::kObject ? L"GLB, FBX, OBJ, ZIP\0*.glb;*.gltf;*.fbx;*.obj;*.zip\0" : !g.tracks && g.tab == editor::WEAPONS ? L"Lua\0*.lua;*.txt\0" : photo ? L"PNG, JPG, TGA, BMP\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0" : L"WAV\0*.wav\0");
        std::string data;
        if (path.empty()) return;
        if (!read_file(path, data)) g.notice = label(L"No se puede leer el archivo.", L"The file can't be read.");
        else change([row, path, data = std::move(data)] { return editor::file(row, narrow(path.filename().wstring()), data, beside(path)); });
    }

    void listen(int row) {
        std::vector<int16_t> samples;
        int rate = 0;
        if (!editor::sound(row, samples, rate)) return;
        PlaySoundW(nullptr, nullptr, 0);
        const auto number = [](uint32_t value, int bytes) { std::string text; for (int i = 0; i < bytes; i++) text += char(value >> (8 * i)); return text; };
        const uint32_t size = uint32_t(samples.size() * 2);
        g.sound = "RIFF" + number(36 + size, 4) + "WAVEfmt " + number(16, 4) + number(1, 2) + number(1, 2) + number(uint32_t(rate), 4) + number(uint32_t(rate) * 2, 4) + number(2, 2) + number(16, 2) + "data" + number(size, 4);
        g.sound.append(reinterpret_cast<const char*>(samples.data()), size);
        PlaySoundW(reinterpret_cast<LPCWSTR>(g.sound.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }

    // The buttons that lose something ask for a second press.
    bool sure(int id, const wchar_t* es, const wchar_t* en) {
        if (g.sure == id) return true;
        g.sure = id;
        g.notice = label(es, en);
        return false;
    }

    void leave_car() {
        if (!editor::changed() || sure(BACK, L"Hay cambios sin guardar. Pulsa Volver otra vez para perderlos.", L"There are changes that aren't saved. Press Back again to lose them.")) {
            g.notice.clear();
            show_garage();
        }
    }

    void begin_edit(Edit edit) {
        g.edit = edit;
        if (edit != Edit::Row) g.typed = wide(edit == Edit::Name ? g.settings->name : g.settings->address);
        g.notice.clear();
    }

    void end_edit(bool accept) {
        const Edit edit = g.edit;
        g.edit = Edit::None;
        if (!accept || edit == Edit::None) return;
        const std::string text = narrow(g.typed);
        if (edit == Edit::Row) {
            change([row = g.row, text] { return editor::type(row, text); });
        } else if (edit == Edit::Name) {
            if (text.find_first_not_of(' ') != std::string::npos) g.settings->name = text;
            show_search(); // The rooms keep the place of a player by name
        } else if (!text.empty()) {
            g.settings->address = text;
            open_room(text);
        }
    }

    std::wstring problem(net::Reason reason) {
        switch (reason) {
            case net::Reason::NoAnswer: return label(L"Nadie respondió en esa dirección.", L"Nobody answered at that address.");
            case net::Reason::Full: return label(L"La sala está llena.", L"The room is full.");
            case net::Reason::Playing: return label(L"Esa sala ya está jugando.", L"That room is already playing.");
            case net::Reason::OtherVersion: return label(L"Las versiones del juego son distintas.", L"The versions of the game are different.");
            case net::Reason::Closed: return label(L"La sala se cerró o se perdió la conexión.", L"The room was closed or the connection was lost.");
            case net::Reason::Return: return label(L"Volver a la partida", L"Go back to the match");
            case net::Reason::OtherGame: return label(L"En esa sala se juega al otro Vigilante 8, y falta aquí.", L"That room plays the other Vigilante 8, which is missing here.");
            default: return {};
        }
    }

    // ---------- Screens ----------

    const Gdiplus::Font& font(float size, bool title) {
        std::unique_ptr<Gdiplus::Font>& made = g.fonts[{ int(size * 4.0f + 0.5f), title }];
        if (made == nullptr) made = std::make_unique<Gdiplus::Font>(title ? L"Bahnschrift Condensed" : L"Segoe UI", size, title ? Gdiplus::FontStyleBoldItalic : Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        return *made;
    }

    // How much room a text takes. With a width, it can take several lines.
    Gdiplus::SizeF measure(const std::wstring& text, float size, bool title = false, float width = 0.0f) {
        static HDC screen = CreateCompatibleDC(nullptr);
        Gdiplus::Graphics canvas(screen);
        canvas.SetPageUnit(Gdiplus::UnitPixel);
        canvas.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        RectF room;
        canvas.MeasureString(text.c_str(), int(text.size()), &font(size, title), RectF(0, 0, width > 0.0f ? width : 4000.0f, 4000.0f), &room);
        return { std::ceil(room.Width), std::ceil(room.Height) };
    }

    Item& place_item(int id, const RectF& area, const std::wstring& text, std::function<void()> action = nullptr) {
        Item item;
        item.id = id;
        item.area = area;
        item.text = text;
        item.action = std::move(action);
        item.box = item.centered = true;
        g.items.push_back(std::move(item));
        return g.items.back();
    }

    // Puts one thing under the other. What goes in the list of the screen can be longer than its place: it moves with the wheel.
    struct Column {
        float x, width, y;
        bool inside = false;

        Item& add(int id, float height, float gap, const std::wstring& text, std::function<void()> action = nullptr) {
            Item& item = place_item(id, RectF(x, y + gap, width, height), text, std::move(action));
            item.inside = inside;
            y += gap + height;
            return item;
        }
        Item& text(const std::wstring& content, float size, DWORD color, float gap = 0.0f, bool title = false) {
            const float height = content.empty() ? 0.0f : measure(content, size, title, width).Height;
            Item& item = add(NONE, height, gap, content);
            item.size = size;
            item.color = color;
            item.title = title;
            item.box = item.centered = false;
            item.lines = !title;
            return item;
        }
        Item& button(int id, const std::wstring& content, std::function<void()> action) { return add(id, 44.0f, 8.0f, content, std::move(action)); }
        Item& primary(int id, const std::wstring& content, std::function<void()> action) {
            Item& item = add(id, 52.0f, 8.0f, content, std::move(action));
            item.size = 19.0f;
            item.primary = true;
            return item;
        }
        // Something of a list: its name, something else under it and a value on the right
        Item& card(int id, const std::wstring& name, const std::wstring& detail, std::function<void()> action, float gap = 8.0f) {
            Item& item = add(id, detail.empty() ? 46.0f : 56.0f, gap, name, std::move(action));
            item.detail = detail;
            item.centered = false;
            return item;
        }
        Item& option(int id, const std::wstring& name, const std::wstring& value, std::function<void()> action) {
            Item& item = add(id, 38.0f, 2.0f, name, std::move(action));
            item.value = value;
            item.centered = false;
            item.flat = true;
            return item;
        }
    };

    // The title of a screen, and the text that is always at the bottom of the left side
    Column left_side(const std::wstring& title, float size, const std::wstring& subtitle, float lower = 0.0f) {
        Column left{ kLeft, kLeftWidth, 52.0f + lower };
        left.text(title, size, kWhite, 0.0f, true).area.X -= size * 0.24f; // It leans to the right
        if (!subtitle.empty()) left.text(subtitle, 14.0f, kAmber);
        left.y += 14.0f;
        return left;
    }
    void left_bottom(const std::wstring& text, DWORD color, float size = 14.0f) {
        if (text.empty()) return;
        const float height = measure(text, size, false, kLeftWidth).Height;
        Item& item = place_item(NONE, RectF(kLeft, kBottom - height, kLeftWidth, height), text);
        item.box = item.centered = false;
        item.lines = true;
        item.size = size;
        item.color = color;
    }

    // The list of the screen, under its heading. end_list has to be called when it's complete.
    Column start_list(const std::wstring& heading) {
        Column top{ kRight, kRightWidth, 58.0f };
        if (!heading.empty()) top.text(heading, 19.0f, kAmber);
        g.list = RectF(kRight, top.y + 6.0f, kRightWidth, kBottom - top.y - 6.0f);
        return { kRight, kRightWidth, g.list.Y - 8.0f, true };
    }
    void end_list(const Column& column) { g.content = column.y - g.list.Y; }

    // A part of the settings: its button opens it and closes the others. What it has is behind the edge of its box until there's room.
    void section(Column& column, int id, const std::wstring& name, const std::wstring& summary, const std::function<void(Column&)>& fill) {
        const float open = g.unfold[id - GRAPHICS], smooth = open * open * (3.0f - 2.0f * open);
        const size_t back = g.items.size();
        column.card(NONE, L"", L" ", nullptr).key = -1000 * id; // The box of all of it
        column.y -= 64.0f;
        Item& head = column.card(id, name, summary, [id] { g.section = g.section == id ? NONE : id; });
        head.arrow = open;
        head.flat = true;
        if (open <= 0.0f) return;
        const float start = column.y;
        const size_t first = g.items.size();
        Column body{ column.x + 10.0f, column.width - 20.0f, start, true };
        fill(body);
        const float height = (body.y + 10.0f - start) * smooth;
        for (size_t i = first; i < g.items.size(); i++) {
            g.items[i].cut = start + height;
            g.items[i].key = -1000 * id - 1 - int(i - first);
            if (open < 1.0f) g.items[i].id = NONE;
        }
        g.items[back].area.Height += height;
        column.y += height;
    }

    void build_home() {
        Settings& s = *g.settings;
        const Rom& game = kRoms[s.second];
        const bool ready = g.rom_ready[s.second];
        const auto tab = [&](int id, const wchar_t* name, bool second, float x) {
            Item& item = place_item(id, RectF(x, 20.0f, kLeftWidth / 2 - 4, 34.0f), name, [second] { g.settings->second = second; g.notice.clear(); });
            item.chosen = s.second == second;
        };
        if (g.both) {
            tab(FIRST, L"Vigilante 8", false, kLeft);
            tab(SECOND, L"2nd Offense", true, kLeft + kLeftWidth / 2 + 4);
        }
        Column left = left_side(game.title, 58.0f, L"N64 RECOMP", g.both ? 16.0f : 0.0f);
        left.primary(PLAY, ready ? label(L"Jugar", L"Play") : label(L"Seleccionar ROM", L"Select ROM"), [ready] {
            if (ready) finish(true);
            else pick_rom();
        });
        left.button(MULTI, label(L"Multijugador", L"Multiplayer"), [] {
            g.notice.clear();
            show_search();
        }).enabled = ready;
        if (!s.second) {
            left.button(MODS, L"Mods", [] {
                g.notice.clear();
                show_garage();
            });
        }
        left.text(!g.notice.empty() ? g.notice : ready ? game.name + label(L" · ROM verificada", L" · ROM verified")
            : label(L"Elige tu ROM de ", L"Choose your ") + game.name + label(L" en formato .z64.", L" ROM in .z64 format."), 14.0f, g.notice.empty() ? kGray : kAmber, 16.0f);
        if (s.second) left_bottom(label(L"Este juego todavía no tiene mods ni combos.", L"This game doesn't have mods or combos yet."), kDim, 13.0f);

        Column right = start_list(label(L"Configuración", L"Settings"));
        const std::wstring sizes[] = { L"320 × 240", L"640 × 480", L"HD 2×" };
        const std::wstring size = s.window == kFullscreen ? label(L"Pantalla completa", L"Full screen")
            : std::to_wstring(s.widescreen ? (kWindowHeights[s.window] * 16 + 8) / 9 / 2 * 2 : kWindowHeights[s.window] * 4 / 3) + L" × " + std::to_wstring(kWindowHeights[s.window]);
        section(right, GRAPHICS, label(L"Gráficos", L"Graphics"), size + L"  ·  " + sizes[s.detail] + L"  ·  " + (s.classic ? label(L"FPS clásico", L"Classic FPS") : L"60 FPS"), [&](Column& c) {
            c.option(ASPECT, label(L"Imagen", L"Picture"), s.widescreen ? label(L"Panorámica", L"Wide") : L"4:3", [&s] { s.widescreen = !s.widescreen; });
            c.option(WINDOW, label(L"Ventana", L"Window"), size, [&s] { s.window = (s.window + 1) % (kFullscreen + 1); });
            const int displays = GetSystemMetrics(SM_CMONITORS);
            if (displays > 1) c.option(DISPLAY, L"Monitor", std::to_wstring(std::min(s.display, displays - 1) + 1), [&s, displays] { s.display = (s.display + 1) % displays; });
            c.option(DETAIL, label(L"Resolución", L"Resolution"), sizes[s.detail], [&s] { s.detail = (s.detail + 1) % 3; });
            c.option(RATE, L"FPS", s.classic ? label(L"Clásico", L"Classic") : std::wstring(L"60"), [&s] { s.classic = !s.classic; });
        });
        section(right, CONTROLS, label(L"Controles", L"Controls"), label(L"Teclado y mando", L"Keyboard and gamepad"), [&](Column& c) {
            const std::array<std::wstring, 2> keys[] = {
                { label(L"Conducir", L"Steer"), label(L"Flechas o WASD", L"Arrows or WASD") }, { label(L"Acelerar y aceptar (A)", L"Gas and accept (A)"), label(L"Z o K", L"Z or K") },
                { label(L"Frenar y volver (B)", L"Brake and back (B)"), label(L"X o J", L"X or J") }, { label(L"Disparar (Z)", L"Fire (Z)"), label(L"Mayús o Ctrl", L"Shift or Ctrl") },
                { L"Start", label(L"Intro o Espacio", L"Enter or Space") }, { label(L"L y R", L"L and R"), label(L"Q y E", L"Q and E") }, { label(L"Botones C", L"C buttons"), L"I  M  U  O" },
                { label(L"Pantalla completa y salir", L"Full screen and exit"), label(L"F11 y Esc", L"F11 and Esc") } };
            for (const auto& [name, key] : keys) {
                Item& item = c.option(NONE, name, key, nullptr);
                item.area.Height = 24.0f;
                item.size = 14.0f;
                item.color = kGray;
                c.y -= 15.0f;
            }
        });
        section(right, GENERAL, L"General", label(L"Idioma y ROM", L"Language and ROM"), [&](Column& c) {
            c.option(LANGUAGE, label(L"Idioma", L"Language"), label(L"Español", L"English"), [&s] { s.spanish = !s.spanish; });
            c.option(ROM, L"ROM", ready ? label(L"Cambiar…", L"Change…") : label(L"Seleccionar…", L"Select…"), pick_rom);
        });
        end_list(right);
    }

    void build_search() {
        Column left = left_side(label(L"MULTIJUGADOR", L"MULTIPLAYER"), 46.0f, g.settings->second ? L"2nd Offense" : L"Vigilante 8");
        left.primary(CREATE, label(L"Crear sala", L"Create room"), [] { open_room({}); });
        const bool naming = g.edit == Edit::Name, addressing = g.edit == Edit::Address;
        Item& name = left.card(NAME, naming ? g.typed + L"|" : wide(g.settings->name), label(L"Tu nombre", L"Your name"), [] { begin_edit(Edit::Name); });
        if (naming) name.color = kAmber;
        Item& address = left.card(ADDRESS, addressing ? g.typed + L"|" : label(L"Unirse con dirección", L"Join with an address"), addressing ? label(L"Dirección", L"Address") : std::wstring(), [] { begin_edit(Edit::Address); });
        if (addressing) address.color = kAmber;
        left.button(BACK, label(L"Volver", L"Back"), [] {
            net::stop();
            g.notice.clear();
            go(Screen::Home, MULTI);
        });
        left_bottom(addressing ? label(L"Escribe la dirección que muestra la sala y pulsa Intro.", L"Type the address shown in the room and press Enter.")
            : naming ? label(L"Escribe tu nombre y pulsa Intro.", L"Type your name and press Enter.") : g.notice, kAmber);

        Column right = start_list(label(L"Salas en tu red", L"Rooms in your network"));
        const std::vector<net::Room> rooms = net::rooms();
        for (size_t i = 0; i < std::min<size_t>(rooms.size(), CARS - ROOMS); i++) {
            const net::Room& room = rooms[i];
            Item& item = right.card(ROOMS + int(i), wide(room.name), g.both ? kGames[room.game] + (room.problem == net::Reason::None ? std::wstring() : L"  ·  " + problem(room.problem)) : problem(room.problem),
                [address = room.address, game = room.game] { join_room(address, game); });
            item.value = std::to_wstring(room.players) + L" / " + std::to_wstring(room.limit);
            item.enabled = (room.problem == net::Reason::None || room.problem == net::Reason::Return) && (room.game == 0 || g.both);
        }
        if (rooms.empty()) right.text(label(L"Buscando… Todos tienen que estar en la misma red. Sin router, activa la zona Wi-Fi de un teléfono y conecta los demás a ella.",
            L"Searching… Everybody has to be in the same network. Without a router, turn on the hotspot of a phone and connect the others to it."), 14.0f, kGray, 10.0f);
        end_list(right);
    }

    void build_room() {
        const std::vector<net::Player> players = room_players();
        const net::Sharing cars = room_sharing();
        const bool sharing = cars.percent < 100 && players.size() > 1, enough = players.size() > 1;
        std::wstring addresses;
        if (g.host) for (const std::string& address : net::local_addresses()) addresses += (addresses.empty() ? L"" : L"  ·  ") + wide(address);
        Column left = left_side(g.host ? label(L"TU SALA", L"YOUR ROOM") : label(L"SALA", L"ROOM"), 46.0f, g.settings->second ? L"2nd Offense" : L"Vigilante 8");
        if (g.host) left.primary(BEGIN, label(L"Empezar partida", L"Start match"), [] {
            if (room::is_open()) room::begin();
            else net::begin_match();
        }).enabled = enough && !sharing;
        left.button(LEAVE, g.host ? label(L"Cerrar sala", L"Close room") : label(L"Salir de la sala", L"Leave room"), show_search);
        left.text(sharing ? label(L"Compartiendo coches y pistas…", L"Sharing cars and tracks…") : g.host ? (enough ? label(L"Empieza cuando estén todos.", L"Start when everybody is here.") : label(L"Esperando jugadores…", L"Waiting for players…"))
            : room_state() == net::State::Joining ? label(L"Conectando…", L"Connecting…") : label(L"Empieza el dueño de la sala.", L"The owner of the room starts the match."), 14.0f, kWhite, 16.0f);
        if (g.host) left.text(label(L"Dirección: ", L"Address: ") + addresses, 14.0f, kGray, 6.0f);
        if (sharing) {
            Item& bar = left.add(NONE, 20.0f, 0.0f, L"");
            bar.flat = true;
            bar.bar = float(cars.percent) / 100.0f;
        }
        if (g.host && !enough) left_bottom(label(L"Si Windows pregunta por el cortafuegos, permite el acceso para que los demás puedan entrar.", L"If Windows asks about the firewall, allow access so that the others can join."), kDim, 13.0f);

        Column right = start_list(label(L"Jugadores", L"Players") + L"  ·  " + std::to_wstring(players.size()) + L" / " + std::to_wstring(net::kMaxPlayers));
        for (const net::Player& player : players) {
            Item& item = right.card(NONE, wide(player.name), L"", nullptr);
            item.size = 17.0f;
            item.number = player.number + 1;
            if (player.local) item.value = label(L"Tú", L"You");
        }
        for (size_t i = players.size(); i < size_t(net::kMaxPlayers); i++) {
            Item& item = right.card(NONE, label(L"Sitio libre", L"Free place"), L"", nullptr);
            item.color = 0xff6d757f;
            item.empty = true;
        }
        if (cars.items > 0) right.text(label(L"Coches y pistas propios en esta sala: ", L"Custom cars and tracks in this room: ") + std::to_wstring(cars.items), 14.0f, kGray, 14.0f);
        if (cars.refused > 0) right.text(std::to_wstring(cars.refused) + label(L" no se pueden usar: no son válidos o pesan demasiado.", L" can't be used: they aren't valid or are too big."), 14.0f, kAmber, 4.0f);
        end_list(right);
    }

    void build_garage() {
        Column left = left_side(L"MODS", 58.0f, L"");
        const auto kind = [&](int id, const std::wstring& name, bool tracks, float x) {
            Item& item = place_item(id, RectF(x, left.y, kLeftWidth / 2 - 4, 40.0f), name, [tracks] { g.tracks = tracks; g.notice.clear(); show_garage(); });
            item.chosen = g.tracks == tracks;
        };
        kind(SHOW_CARS, label(L"Coches", L"Cars"), false, kLeft);
        kind(SHOW_TRACKS, label(L"Pistas", L"Tracks"), true, kLeft + kLeftWidth / 2 + 4);
        left.y += 46.0f;
        if (g.tracks) {
            left.primary(NEW, label(L"Pista nueva", L"New track"), [] {
                g.opened.clear();
                work([] { return editor::create(cars_folder()); }, show_car);
            });
            left.button(IMPORT, label(L"Importar un terreno", L"Import a terrain"), [] { import_car(pick_file(L"GLB, FBX, OBJ, ZIP, PNG, JPG\0*.glb;*.gltf;*.fbx;*.obj;*.zip;*.png;*.jpg;*.jpeg\0")); });
        } else left.primary(IMPORT, label(L"Importar coche", L"Import a car"), [] { import_car(pick_file(L"GLB, FBX, OBJ, ZIP\0*.glb;*.gltf;*.fbx;*.obj;*.zip\0")); });
        left.button(FOLDER, label(L"Abrir la carpeta", L"Open the folder"), [] {
            std::error_code error;
            std::filesystem::create_directories(cars_folder(), error);
            ShellExecuteW(g.window, L"open", cars_folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        });
        left.button(BACK, label(L"Volver", L"Back"), [] {
            g.notice.clear();
            go(Screen::Home, MODS);
        });
        left_bottom(!g.notice.empty() ? g.notice : g.tracks ? label(L"Un modelo .glb, .fbx, .obj o .zip, o un dibujo con las alturas en grises. También puedes soltarlo aquí.",
            L"A .glb, .fbx, .obj or .zip model, or an image with the heights in greys. You can also drop it here.") : label(L"Un modelo .glb, .fbx, .obj o un .zip con todo. También puedes soltarlo en esta ventana.",
            L"A .glb, .fbx or .obj model, or a .zip with everything. You can also drop it in this window."), g.notice.empty() ? kGray : kAmber, 13.0f);

        Column right = start_list((g.tracks ? label(L"Tus pistas", L"Your tracks") : label(L"Tus coches", L"Your cars")) + L"  ·  " + std::to_wstring(g.cars.size()));
        for (size_t i = 0; i < std::min<size_t>(g.cars.size(), ROW - CARS); i++) right.card(CARS + int(i), wide(g.cars[i].name), L"", [id = g.cars[i].id] { open_car(id); }).value = L"›";
        right.text(g.tracks ? (g.cars.empty() ? label(L"Aquí salen las pistas que hagas.", L"The tracks that you make appear here.")
                : label(L"Elige una para cambiarla. En el juego salen en el menú de escenarios, después de las once arenas.", L"Choose one to change it. In the game they are in the menu of arenas, after the eleven ones."))
            : g.cars.empty() ? label(L"Aquí salen los coches que importes.", L"The cars that you import appear here.")
                : label(L"Elige uno para cambiarlo. En el juego salen en el selector, después del último piloto.", L"Choose one to change it. In the game they are in the selection screen, after the last driver."), 14.0f, kGray, 12.0f);
        if (!g.tracks) right.text(label(L"Para modelar o arreglar una malla: Blender, o Whisk3D en el teléfono.", L"To model or repair a mesh: Blender, or Whisk3D on the phone."), 13.0f, kDim, 6.0f);
        end_list(right);
    }

    void build_car() {
        const auto line = [&](float y, float height, const std::wstring& text, float size, DWORD color) {
            Item& item = place_item(NONE, RectF(kView.X, y, kView.Width, height), text);
            item.box = false;
            item.size = size;
            item.color = color;
        };
        line(kView.GetBottom() + 6, 22, !g.notice.empty() ? g.notice : wide(editor::note()), 14.0f, g.notice.empty() ? kGray : kAmber);
        line(kView.GetBottom() + 27, 18, !g.tracks ? label(L"Arrastra: girar  ·  Rueda: acercar", L"Drag: turn  ·  Wheel: zoom")
            : g.tab < 4 ? label(L"Botón derecho: girar  ·  Rueda: acercar  ·  Mayús + arrastrar: mover", L"Right button: turn  ·  Wheel: zoom  ·  Shift + drag: move")
            : label(L"Arrastra: girar  ·  Rueda: acercar  ·  Mayús + arrastrar: mover", L"Drag: turn  ·  Wheel: zoom  ·  Shift + drag: move"), 12.0f, kDim);

        // The buttons share the width of the view.
        struct Below { int id; std::wstring name; float share; std::function<void()> action; };
        std::vector<Below> below;
        below.push_back({ SAVE, label(L"Guardar", L"Save"), 1.5f, [] {
            g.sure = NONE;
            work([] { return editor::save(); }, [](const std::string& problem) { g.notice = !problem.empty() ? wide(problem) : g.tracks ? label(L"Guardada. Ya está en el menú de escenarios.", L"Saved. It's already in the menu of arenas.") : label(L"Guardado. Ya está en el selector del juego.", L"Saved. It's already in the selection screen of the game."); });
        } });
        below.push_back({ BACK, label(L"Volver", L"Back"), 1.0f, leave_car });
        if (g.tracks) below.push_back({ UNDO, label(L"Deshacer", L"Undo"), 1.0f, [] { change([] { return editor::press(editor::kUndo); }); } });
        if (!g.opened.empty()) below.push_back({ REMOVE, label(L"Borrar", L"Delete"), 1.0f, [] {
            if (!sure(REMOVE, L"Se borrará del disco. Pulsa Borrar otra vez.", L"It will be deleted from the disk. Press Delete again.")) return;
            const std::string problem = editor::remove(cars_folder(), g.opened);
            show_garage();
            g.notice = wide(problem);
        } });
        float shares = 0.0f, x = kView.X;
        for (const Below& button : below) shares += button.share;
        for (Below& button : below) {
            const float wide_as = (kView.Width - 8.0f * float(below.size() - 1)) * button.share / shares;
            place_item(button.id, RectF(x, kBottom - 44.0f, wide_as, 44.0f), button.name, std::move(button.action)).primary = button.id == SAVE;
            x += wide_as + 8.0f;
        }

        Item& name = place_item(NONE, RectF(kPanel, 20, kPanelWidth, 36), wide(editor::title()));
        name.box = name.centered = false;
        name.title = true;
        name.size = 28.0f;
        name.area.X -= 6.0f;
        float y = 62.0f;
        const int sections = editor::sections(), across = sections > 4 ? (sections + 1) / 2 : sections;
        for (int i = 0; i < sections; i++) {
            const float w = (kPanelWidth - 6 * float(across - 1)) / float(across);
            Item& tab = place_item(TABS + i, RectF(kPanel + float(i % across) * (w + 6), y + float(i / across) * 38.0f, w, 32), wide(editor::section_name(editor::Section(i))), [i] { g.tab = editor::Section(i); });
            tab.size = 13.0f;
            tab.chosen = i == g.tab;
        }
        y += sections > across ? 82.0f : 44.0f;
        g.list = RectF(kPanel, y, kPanelWidth, kBottom - y);
        for (const editor::Row& row : editor::rows(g.tab)) {
            const int id = row.id;
            const bool typing = g.edit == Edit::Row && g.row == id, slides = (row.can & editor::SLIDE) != 0;
            const float height = slides ? 62.0f : 44.0f;
            Item& item = place_item(ROW + id, RectF(kPanel, y, kPanelWidth, height), wide(row.name), [row] {
                if (row.can & editor::TYPE) {
                    begin_edit(Edit::Row);
                    g.row = row.id;
                    g.typed = row.name == narrow(label(L"Nombre", L"Name")) ? wide(editor::title()) : std::wstring();
                } else if (row.can & editor::PRESS) change([row] { return editor::press(row.id); });
                else if (row.can & editor::OPEN) { g.row = row.id; pick_for(row.id); }
                else if (row.can & editor::STEP) change([row] { return editor::step(row.id, 1); });
            });
            item.inside = true;
            item.centered = false;
            item.size = 14.0f;
            item.detail = typing ? g.typed + L"|" : wide(row.value);
            if (typing) item.color = kAmber;
            if (row.can & editor::STEP) item.step = [id](int amount) { change([id, amount] { return editor::step(id, amount); }); };
            if (slides) item.bar = g.sliding == ROW + id ? g.slide : row.at;
            const size_t own = g.items.size() - 1;
            float right = kPanel + kPanelWidth - 6;
            const auto side = [&](int kind, const std::wstring& text, std::function<void()> action, float size = 34.0f) {
                right -= size;
                Item& button = place_item(kind + id, RectF(right, y + 6, size, 32), text, std::move(action));
                button.inside = button.pointer = true;
                button.size = text.size() > 1 ? 13.0f : 16.0f;
                right -= 4;
            };
            if (row.can & editor::HEAR) side(LISTEN, L"▶", [id] { listen(id); });
            if (row.can & editor::OPEN) side(FILE_OF, label(L"Archivo", L"File"), [id] { g.row = id; pick_for(id); }, 70.0f);
            if (row.can & editor::STEP) {
                side(PLUS, L"+", [id] { change([id] { return editor::step(id, 1); }); });
                side(MINUS, L"−", [id] { change([id] { return editor::step(id, -1); }); });
            }
            g.items[own].taken = kPanel + kPanelWidth - 6 - right; // Its text doesn't go under them
            y += height + 6.0f;
        }
        g.content = y - 6.0f - g.list.Y;
    }

    void build() {
        // While another thread changes the car or the track, what there was stays.
        if (g.screen == Screen::Car && g.busy && g.built == Screen::Car && !g.items.empty()) return;
        // Another screen, or another part of it, starts from the top.
        const int page = int(g.screen) * 100 + (g.screen == Screen::Car ? int(g.tab) : g.screen == Screen::Garage ? int(g.tracks) : 0);
        if (page != g.page) {
            if (g.screen != g.built) g.looks.clear();
            else std::erase_if(g.looks, [](const auto& look) { return look.second.inside; });
            g.page = page;
            g.scroll = g.scroll_to = 0.0f;
        }
        g.built = g.screen;
        g.items.clear();
        g.list = {};
        g.content = 0.0f;
        if (g.screen == Screen::Garage) build_garage();
        else if (g.screen == Screen::Car) build_car();
        else if (g.screen == Screen::Home) build_home();
        else if (g.screen == Screen::Search) build_search();
        else build_room();
        g.scroll_to = std::clamp(g.scroll_to, 0.0f, furthest());
    }

    // ---------- Movement ----------

    // Texts don't have a number of their own: they go by order.
    int key_of(size_t i) { return g.items[i].key != 0 ? g.items[i].key : g.items[i].id != NONE ? g.items[i].id : -1 - int(i); }

    // Everything goes little by little to where it has to be. False when there's nothing left to move.
    bool advance(float seconds) {
        bool moving = g.busy;
        const float part = 1.0f - std::exp(-seconds * 17.0f);
        const auto ease = [&](float& value, float to, float enough) {
            value += (to - value) * part;
            if (std::abs(to - value) < enough) value = to;
            else moving = true;
        };
        g.busy_for = g.busy ? g.busy_for + seconds : 0.0f;
        bool folding = false;
        for (int i = 0; i < 3; i++) {
            const float to = g.section == GRAPHICS + i ? 1.0f : 0.0f;
            folding = folding || g.unfold[i] != to;
            ease(g.unfold[i], to, 0.004f);
        }
        if (folding) build();
        ease(g.scroll, g.scroll_to, 0.3f);
        for (size_t i = 0; i < g.items.size(); i++) {
            const Item& item = g.items[i];
            const auto [it, added] = g.looks.try_emplace(key_of(i));
            Look& look = it->second;
            // The ones of a list arrive one after the other.
            if (added) look.shown = item.inside && item.cut == 0.0f ? -std::clamp((item.area.Y - g.list.Y) / 500.0f, 0.0f, 0.8f) : 0.0f;
            look.inside = item.inside;
            if (look.shown < 1.0f) { look.shown = std::min(1.0f, look.shown + seconds * 6.5f); moving = true; }
            ease(look.over, item.id != NONE && item.id == g.hover ? 1.0f : 0.0f, 0.02f);
            ease(look.focus, item.id != NONE && item.id == g.focus ? 1.0f : 0.0f, 0.02f);
            ease(look.chosen, item.chosen ? 1.0f : 0.0f, 0.02f);
        }
        return moving;
    }

    // The focus never stays out of sight.
    void show_focus() {
        for (const Item& item : g.items) if (item.inside && item.id != NONE && item.id == g.focus) {
            if (item.area.Y - 10.0f < g.list.Y + g.scroll_to) g.scroll_to = item.area.Y - 10.0f - g.list.Y;
            if (item.area.GetBottom() + 10.0f > g.list.GetBottom() + g.scroll_to) g.scroll_to = item.area.GetBottom() + 10.0f - g.list.GetBottom();
        }
        g.scroll_to = std::clamp(g.scroll_to, 0.0f, furthest());
    }

    // ---------- Drawing ----------

    DWORD mixed(DWORD a, DWORD b, float amount) {
        DWORD made = 0;
        for (int bits = 0; bits < 32; bits += 8) made |= DWORD(std::lround(float(a >> bits & 255) * (1.0f - amount) + float(b >> bits & 255) * amount)) << bits;
        return made;
    }
    Color faded(DWORD color, float amount) { return Color((color & 0xffffff) | DWORD(std::lround(float(color >> 24) * std::clamp(amount, 0.0f, 1.0f))) << 24); }

    void round_box(Gdiplus::Graphics& canvas, RectF r, const Color* fill, const Color* border, float corner = 9.0f, float line = 2.0f) {
        r.Inflate(-line / 2, -line / 2); // The border stays inside
        const float d = std::min({ corner * 2, r.Width, r.Height });
        if (d <= 0.0f) return;
        Gdiplus::GraphicsPath path;
        path.AddArc(r.X, r.Y, d, d, 180, 90);
        path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
        path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
        path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
        path.CloseFigure();
        if (fill != nullptr) {
            Gdiplus::SolidBrush brush(*fill);
            Gdiplus::Pen pen(*fill, line);
            canvas.FillPath(&brush, &path);
            if (fill->GetA() == 255) canvas.DrawPath(&pen, &path);
        }
        if (border != nullptr) {
            Gdiplus::Pen pen(*border, line);
            canvas.DrawPath(&pen, &path);
        }
    }

    enum Align { LEFT, CENTER, RIGHT };
    // A line that doesn't fit gets smaller, and if that isn't enough it ends in dots.
    void write(Gdiplus::Graphics& canvas, const std::wstring& text, const RectF& area, float size, const Color& color, Align align = LEFT, bool title = false, bool lines = false) {
        if (text.empty() || area.Width <= 0.0f || color.GetA() == 0) return;
        if (!lines) {
            const float width = measure(text, size, title).Width;
            if (width > area.Width) size = std::max(size * 0.82f, std::floor(size * area.Width / width * 4.0f) / 4.0f);
        }
        Gdiplus::StringFormat format(lines ? 0 : Gdiplus::StringFormatFlagsNoWrap);
        format.SetAlignment(align == CENTER ? Gdiplus::StringAlignmentCenter : align == RIGHT ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentNear);
        format.SetLineAlignment(lines ? Gdiplus::StringAlignmentNear : Gdiplus::StringAlignmentCenter);
        format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        Gdiplus::SolidBrush brush(color);
        canvas.DrawString(text.c_str(), int(text.size()), &font(size, title), lines ? RectF(area.X, area.Y, area.Width + 1.0f, area.Height + 2.0f) : area, &format, &brush);
    }

    // The car, with the pixels of the screen. While another thread changes it, the last picture stays.
    void draw_view(Gdiplus::Graphics& canvas) {
        const int width = std::max(1, int(kView.Width * g.scale)), height = std::max(1, int(kView.Height * g.scale));
        if ((!g.busy && (g.view_old || width != g.view_width || height != g.view_height)) || g.view.empty()) {
            g.view.assign(size_t(width) * height, 0xFF1B1F24);
            g.view_width = width;
            g.view_height = height;
            if (!g.busy) editor::draw(g.view.data(), width, height, g.tab);
            g.view_old = g.busy;
        }
        Gdiplus::Bitmap picture(g.view_width, g.view_height, g.view_width * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(g.view.data()));
        // Pixel by pixel: it already has the size of the screen.
        const Gdiplus::GraphicsState state = canvas.Save();
        canvas.ResetTransform();
        canvas.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        canvas.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        canvas.DrawImage(&picture, Gdiplus::Rect(int(g.left + kView.X * g.scale), int(g.top + kView.Y * g.scale), width, height), 0, 0, g.view_width, g.view_height, Gdiplus::UnitPixel);
        canvas.Restore(state);
        Gdiplus::Pen border(Color(0xff3a424c), 2.0f);
        canvas.DrawRectangle(&border, kView);
    }

    void draw_item(Gdiplus::Graphics& canvas, const Item& item, const Look& look) {
        const float shown = std::clamp(look.shown, 0.0f, 1.0f), smooth = 1.0f - (1.0f - shown) * (1.0f - shown);
        if (shown <= 0.0f) return;
        RectF area = item.area;
        if (item.inside) {
            area.Y -= g.scroll;
            if (item.cut == 0.0f) area.X += (1.0f - smooth) * 16.0f;
            if (area.GetBottom() < g.list.Y || area.Y > g.list.GetBottom()) return;
        }
        RectF inside = area;
        DWORD color = !item.enabled ? 0xff8b939d : item.primary ? kInk : mixed(item.color, kAmber, look.chosen);
        if (item.box) {
            const float over = item.enabled ? look.over : 0.0f;
            DWORD fill = !item.enabled ? 0xff24282e : item.primary ? mixed(kAmber, 0xffffcf85, over) : mixed(item.pointer ? 0xff3a424c : mixed(kButton, 0xff38312a, look.chosen), 0xff4a525c, over);
            if (item.flat) fill = mixed(0x004a525c, 0xff3a424c, over);
            const Color back = faded(fill, smooth), ring = faded(kWhite, look.focus * smooth), edge = faded(0xff3a424c, smooth);
            if (!item.empty && !(item.flat && over <= 0.0f)) round_box(canvas, area, &back, nullptr);
            if (item.empty) round_box(canvas, area, nullptr, &edge);
            if (look.focus > 0.0f) round_box(canvas, area, nullptr, &ring);
            const float edge_width = item.pointer || area.Width < 110.0f ? 3.0f : 14.0f;
            inside.X += edge_width;
            inside.Width -= edge_width * 2 + (item.taken > 0.0f ? item.taken - 8.0f : 0.0f);
        }
        if (item.bar >= 0.0f) {
            const RectF bar(area.X + (item.flat ? 0.0f : 14.0f), area.GetBottom() - 14, area.Width - (item.flat ? 0.0f : 28.0f), 4);
            inside.Height -= 20.0f;
            Gdiplus::SolidBrush empty{ faded(0xff4a525c, smooth) }, full{ faded(kAmber, smooth) };
            canvas.FillRectangle(&empty, bar);
            canvas.FillRectangle(&full, RectF(bar.X, bar.Y, bar.Width * item.bar, bar.Height));
            if (!item.flat) canvas.FillEllipse(&full, bar.X + bar.Width * item.bar - 6, bar.Y - 4, 12.0f, 12.0f);
        }
        if (item.number > 0) {
            const Color back = faded(kAmber, smooth);
            const RectF badge(inside.X - 4, area.Y + 9, 28, area.Height - 18);
            round_box(canvas, badge, &back, nullptr, 7.0f);
            write(canvas, std::to_wstring(item.number), badge, 15.0f, faded(kInk, smooth), CENTER);
            inside.X += 34.0f;
            inside.Width -= 34.0f;
        }
        if (item.arrow >= 0.0f) {
            Gdiplus::Pen pen(faded(mixed(kGray, kAmber, item.arrow), smooth), 2.4f);
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            const float x = inside.GetRight() - 8, y = area.Y + area.Height / 2, up = 4.0f - item.arrow * 8.0f; // It turns over when it opens
            const Gdiplus::PointF points[] = { { x - 6, y - up / 2 }, { x, y + up / 2 }, { x + 6, y - up / 2 } };
            canvas.DrawLines(&pen, points, 3);
            inside.Width -= 28.0f;
        }
        if (!item.value.empty()) {
            const float width = std::min(measure(item.value, item.size).Width, inside.Width * 0.62f);
            write(canvas, item.value, RectF(inside.GetRight() - width, inside.Y, width, inside.Height), item.size, faded(item.enabled ? kAmber : 0xff8b939d, smooth), RIGHT);
            inside.Width -= width + 8.0f;
        }
        if (item.detail.size() > 0 && !item.text.empty()) {
            const float middle = inside.Y + inside.Height * 0.53f;
            write(canvas, item.detail, RectF(inside.X, middle, inside.Width, inside.Height * 0.36f), 12.0f, faded(kGray, smooth));
            inside.Height = middle - inside.Y;
            inside.Y += area.Height * 0.08f;
            inside.Height -= area.Height * 0.08f;
        }
        write(canvas, item.text, inside, item.primary && item.id == SAVE ? 17.0f : item.size, faded(color, smooth), item.centered ? CENTER : LEFT, item.title, item.lines);
    }

    // Where the canvas goes in a window of this size
    void fit(float width, float height) {
        g.scale = std::max(std::min(width / kWidth, height / kHeight), 0.1f);
        g.left = (width - kWidth * g.scale) / 2.0f;
        g.top = (height - kHeight * g.scale) / 2.0f;
    }

    void draw(Gdiplus::Graphics& canvas, float width, float height) {
        canvas.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        canvas.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        canvas.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        canvas.Clear(Color(g.screen == Screen::Car ? kSide : kInk));
        fit(width, height);
        canvas.TranslateTransform(g.left, g.top);
        canvas.ScaleTransform(g.scale, g.scale);
        if (g.screen != Screen::Car) {
            // The stripe goes between the two sides, in a gap where there's never anything. It goes on to the edges of any window.
            const float up = -g.top / g.scale - 2, down = kHeight - up, end = kWidth + g.left / g.scale + 2;
            const auto at = [](float y) { return kStripe + (kHeight / 2 - y) * kSlope; };
            const Gdiplus::PointF side[] = { { at(up), up }, { end, up }, { end, down }, { at(down), down } };
            Gdiplus::SolidBrush panel{ Color(kSide) };
            canvas.FillPolygon(&panel, side, 4);
            Gdiplus::Pen stripe(Color(kAmber), 4.0f);
            canvas.DrawLine(&stripe, side[0], side[3]);
        } else draw_view(canvas);
        static const Look none;
        for (size_t i = 0; i < g.items.size(); i++) {
            const Item& item = g.items[i];
            const auto look = g.looks.find(key_of(i));
            if (item.inside) {
                RectF room(g.list.X - 4, g.list.Y - 2, g.list.Width + 8, g.list.Height + 4);
                if (item.cut > 0.0f) room.Height = std::min(room.Height, item.cut - g.scroll - room.Y);
                if (room.Height <= 0.0f) continue;
                canvas.SetClip(room);
            }
            draw_item(canvas, item, look == g.looks.end() ? none : look->second);
            if (item.inside) canvas.ResetClip();
        }
        if (furthest() > 0.0f) {
            // There's more under the edges.
            const auto fade = [&](float y, bool top, float amount) {
                if (amount <= 0.0f) return;
                const RectF band(g.list.X - 4, y, g.list.Width + 8, 22);
                const Color solid = faded(kSide, std::min(amount / 20.0f, 1.0f)), clear = faded(kSide, 0.0f);
                Gdiplus::LinearGradientBrush brush(RectF(band.X, band.Y - 1, band.Width, band.Height + 2), top ? solid : clear, top ? clear : solid, Gdiplus::LinearGradientModeVertical);
                canvas.FillRectangle(&brush, band);
            };
            fade(g.list.Y - 3, true, g.scroll);
            fade(g.list.GetBottom() - 19, false, furthest() - g.scroll);
            const RectF thumb = scroll_thumb();
            const auto first = std::find_if(g.items.begin(), g.items.end(), [](const Item& item) { return item.inside; });
            const auto look = first == g.items.end() ? g.looks.end() : g.looks.find(key_of(size_t(first - g.items.begin())));
            const float shown = look == g.looks.end() ? 1.0f : std::clamp(look->second.shown, 0.0f, 1.0f); // It comes with the first one
            const Color rail = faded(0xff2b3138, shown), color = faded(g.scrolling ? kAmber : 0xff5a636e, shown);
            round_box(canvas, RectF(thumb.X, g.list.Y, thumb.Width, g.list.Height), &rail, nullptr, 2.0f, 1.0f);
            round_box(canvas, thumb, &color, nullptr, 2.0f, 1.0f);
        }
        if (g.busy) {
            // Something is being done, and nobody knows how long it takes.
            const float turn = std::fmod(g.busy_for * 0.9f, 1.0f), up = -g.top / g.scale;
            Gdiplus::SolidBrush brush{ Color(kAmber) };
            const float from = -g.left / g.scale, all = kWidth + 2 * g.left / g.scale, x = from + (turn * 1.4f - 0.4f) * all;
            canvas.FillRectangle(&brush, RectF(x, up, all * 0.4f, 4.0f));
        }
    }

    void render(HDC target, int width, int height) {
        if (width != g.back_width || height != g.back_height) {
            if (g.back != nullptr) DeleteObject(g.back);
            if (g.back_dc == nullptr) g.back_dc = CreateCompatibleDC(target);
            BITMAPINFO info{};
            info.bmiHeader = { sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB };
            void* pixels = nullptr;
            g.back = CreateDIBSection(target, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            SelectObject(g.back_dc, g.back);
            g.back_width = width;
            g.back_height = height;
        }
        {
            Gdiplus::Graphics canvas(g.back_dc);
            draw(canvas, float(width), float(height));
        }
        BitBlt(target, 0, 0, width, height, g.back_dc, 0, 0, SRCCOPY);
    }

    // Test: V8_LAUNCHER_SHOT is a file where a hidden window draws itself when it's asked to. With now, in the middle of its movement.
    void take_picture(bool now) {
        const char* path = std::getenv("V8_LAUNCHER_SHOT");
        if (path == nullptr) return;
        RECT r;
        GetClientRect(g.window, &r);
        Gdiplus::Bitmap picture(r.right, r.bottom, PixelFormat32bppPARGB);
        Gdiplus::Graphics canvas(&picture);
        if (!now) for (int i = 0; i < 2; i++) { build(); advance(10.0f); }
        const auto timed = [&](bool old) {
            g.view_old = old;
            const auto start = std::chrono::steady_clock::now();
            draw(canvas, float(r.right), float(r.bottom));
            canvas.ResetTransform();
            return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
        };
        const float whole = timed(true), again = now ? timed(false) : 0.0f;
        if (now) fprintf(stderr, "[Launcher] %.1f ms, and %.1f with the same view\n", whole, again);
        const CLSID png = { 0x557cf406, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };
        picture.Save(wide(path).c_str(), &png);
    }

    // ---------- Input ----------

    void refresh() {
        build();
        // The focused button may be gone or disabled.
        const auto usable = [](const Item& item) { return item.id != NONE && item.enabled && item.action; };
        const auto focused = std::find_if(g.items.begin(), g.items.end(), [&](const Item& item) { return usable(item) && item.id == g.focus; });
        if (focused == g.items.end()) {
            const auto first = std::find_if(g.items.begin(), g.items.end(), usable);
            g.focus = first == g.items.end() ? int(NONE) : first->id;
        }
        g.view_old = true;
        wake();
    }

    void press(int id) {
        if (id == NONE) return;
        for (const Item& item : g.items) {
            if (item.id != id || !item.enabled || !item.action) continue;
            if (g.busy) return;
            const std::function<void()> action = item.action; // The list is built again meanwhile
            if (!item.pointer) g.focus = id;
            action();
            refresh();
            return;
        }
    }

    void move_focus(int step) {
        std::vector<int> ids;
        for (const Item& item : g.items) if (item.id != NONE && item.enabled && item.action && !item.pointer) ids.push_back(item.id);
        if (ids.empty()) return;
        const auto at = std::find(ids.begin(), ids.end(), g.focus);
        const int size = int(ids.size());
        const int index = at == ids.end() ? 0 : (int(at - ids.begin()) + step + size) % size;
        g.focus = ids[size_t(index)];
        show_focus();
        wake();
    }

    bool on_right(const Item& item) { return item.area.X >= (g.screen == Screen::Car ? kPanel : kRight) - 1.0f; }

    // Left and right jump to the other column.
    void change_side(bool right) {
        for (const Item& item : g.items) if (item.id == g.focus && item.step && !g.busy) {
            const auto step = item.step; // The list is built again meanwhile
            step(right ? 1 : -1);
            refresh();
            return;
        }
        const auto usable = [&](const Item& item) { return item.id != NONE && item.enabled && item.action && !item.pointer && on_right(item) == right; };
        for (const Item& item : g.items) if (item.id == g.focus && usable(item)) return;
        const auto first = std::find_if(g.items.begin(), g.items.end(), usable);
        if (first != g.items.end()) g.focus = first->id;
        show_focus();
        wake();
    }

    void back() {
        if (g.edit != Edit::None) end_edit(false);
        else if (g.screen == Screen::Room) show_search();
        else if (g.screen != Screen::Home) press(BACK);
        refresh();
    }

    // Position of the mouse in the bar that is being dragged
    void drag_bar(LPARAM position) {
        for (const Item& item : g.items) if (item.id == g.sliding) g.slide = std::clamp(((float(GET_X_LPARAM(position)) - g.left) / g.scale - item.area.X - 14) / (item.area.Width - 28), 0.0f, 1.0f);
        refresh();
    }

    // What the mouse does over the ground of a track. False if it isn't for it.
    bool paint(LPARAM position, editor::Moment moment) {
        const float x = (float(GET_X_LPARAM(position)) - g.left) / g.scale, y = (float(GET_Y_LPARAM(position)) - g.top) / g.scale;
        return !g.busy && editor::paint((x - kView.X) / kView.Width, (y - kView.Y) / kView.Height, kView.Width / kView.Height, g.tab, moment);
    }

    // The mouse in the editor: turning the view or painting, and the bars
    bool grab(LPARAM position, bool other_button = false, bool move = false) {
        const float x = (float(GET_X_LPARAM(position)) - g.left) / g.scale, y = (float(GET_Y_LPARAM(position)) - g.top) / g.scale;
        if (g.screen != Screen::Car || g.busy) return false;
        g.mouse = { GET_X_LPARAM(position), GET_Y_LPARAM(position) };
        if (g.list.Contains(x, y)) for (const Item& item : g.items) if (item.bar >= 0.0f && item.area.Contains(x, y + g.scroll) && y + g.scroll > item.area.GetBottom() - 26 && !other_button) g.sliding = item.id;
        const bool inside = !g.sliding && kView.Contains(x, y);
        g.sliding_map = inside && g.tracks && move;
        g.painting = inside && !other_button && !g.sliding_map && paint(position, editor::BEGIN);
        g.dragging = inside && !g.painting;
        if (g.sliding) drag_bar(position);
        if (g.painting) refresh();
        if (g.sliding || inside) SetCapture(g.window);
        return g.sliding || inside;
    }

    void release() {
        if (GetCapture() == g.window) ReleaseCapture();
        if (g.scrolling) wake();
        g.scrolling = false;
        g.held = NONE;
        g.dragging = false;
        if (g.painting) {
            g.painting = false;
            editor::paint(-1, -1, 1, g.tab, editor::END);
            refresh();
        }
        if (g.sliding == NONE) return;
        change([row = g.sliding - ROW, at = g.slide] { return editor::slide(row, at); });
        g.sliding = NONE;
        refresh();
    }

    int item_at(LPARAM position) {
        const float x = (float(GET_X_LPARAM(position)) - g.left) / g.scale, y = (float(GET_Y_LPARAM(position)) - g.top) / g.scale;
        int id = NONE; // The last one is on top
        for (const Item& item : g.items) if (item.id != NONE && item.enabled && (item.inside ? g.list.Contains(x, y) && item.area.Contains(x, y + g.scroll) : item.area.Contains(x, y))) id = item.id;
        return id;
    }

    // The bar of the list. False if the mouse isn't there.
    bool grab_scroll(LPARAM position, bool start) {
        const float x = (float(GET_X_LPARAM(position)) - g.left) / g.scale, y = (float(GET_Y_LPARAM(position)) - g.top) / g.scale;
        const RectF thumb = scroll_thumb();
        if (start && (furthest() <= 0.0f || x < thumb.X - 5 || x > thumb.GetRight() + 9 || y < g.list.Y || y > g.list.GetBottom())) return false;
        g.scroll_to = std::clamp((y - g.list.Y - thumb.Height / 2) / std::max(g.list.Height - thumb.Height, 1.0f), 0.0f, 1.0f) * furthest();
        g.scrolling = true;
        wake();
        return true;
    }

    void poll_pad() {
        SDL_GameControllerUpdate();
        if (g.pad != nullptr && !SDL_GameControllerGetAttached(g.pad)) {
            SDL_GameControllerClose(g.pad);
            g.pad = nullptr;
        }
        for (int i = 0; g.pad == nullptr && i < SDL_NumJoysticks(); i++) if (SDL_IsGameController(i)) g.pad = SDL_GameControllerOpen(i);
        if (g.pad == nullptr || GetForegroundWindow() != g.window) return;
        const auto button = [](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(g.pad, b) != 0; };
        const int x = SDL_GameControllerGetAxis(g.pad, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(g.pad, SDL_CONTROLLER_AXIS_LEFTY);
        uint32_t held = 0;
        if (button(SDL_CONTROLLER_BUTTON_DPAD_UP) || y < -16000) held |= 1;
        if (button(SDL_CONTROLLER_BUTTON_DPAD_DOWN) || y > 16000) held |= 2;
        if (button(SDL_CONTROLLER_BUTTON_DPAD_LEFT) || x < -16000) held |= 4;
        if (button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || x > 16000) held |= 8;
        if (button(SDL_CONTROLLER_BUTTON_A)) held |= 16;
        if (button(SDL_CONTROLLER_BUTTON_B)) held |= 32;
        const uint32_t now = held & ~g.pad_held;
        g.pad_held = held;
        if (now & 1) move_focus(-1);
        if (now & 2) move_focus(1);
        if (now & 4) change_side(false);
        if (now & 8) change_side(true);
        if (now & 16) press(g.focus);
        if (now & 32) back();
        if (g.screen == Screen::Car && !g.busy) {
            const float across = SDL_GameControllerGetAxis(g.pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32768.0f, down = SDL_GameControllerGetAxis(g.pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32768.0f;
            if (std::abs(across) + std::abs(down) > 0.2f) {
                editor::turn(across * 0.03f, down * 0.03f);
                g.view_old = true;
                wake();
            }
        }
    }

    void tick() {
        poll_pad();
        if (g.busy && g.work.valid() && g.work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            g.busy = false;
            g.after(g.work.get());
            refresh();
        }
        // A button that changes a value repeats while it's held.
        if (g.held != NONE && !g.busy && std::chrono::steady_clock::now() - g.held_since > std::chrono::milliseconds(450)) press(g.held);
        if (g.screen != Screen::Search && g.screen != Screen::Room) return;
        const net::State state = room_state();
        if (state == net::State::Ready) {
            finish(true);
            return;
        }
        if (state == net::State::Failed) {
            const net::Reason reason = room_reason();
            const int other = g.settings->second ? 0 : 1;
            if (reason == net::Reason::OtherGame && (other == 0 || g.both) && g.rom_ready[other]) {
                join_room(std::string(g.address), other); // That address has a room of the other game
                return;
            }
            const std::wstring text = reason == net::Reason::None ? room_not_created() : problem(reason);
            show_search();
            g.notice = text;
        }
        const std::wstring text = wide(room_text());
        if (text == g.last && state != net::State::Failed) return;
        g.last = text;
        refresh();
        // With somebody in the room, the owner only has to press the button.
        const size_t now = room_players().size();
        const bool ready = now >= 2 && room_sharing().percent >= 100;
        static bool before = false;
        if (g.host && ready && !before) g.focus = BEGIN;
        before = ready;
    }

    // One picture of the movement
    void step() {
        static std::chrono::steady_clock::time_point last;
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::min(std::chrono::duration<float>(now - last).count(), 0.034f); // After a rest, it starts slowly
        last = now;
        g.moving = false;
        if (advance(seconds)) g.moving = true;
        InvalidateRect(g.window, nullptr, FALSE);
        UpdateWindow(g.window);
    }

    LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wide_param, LPARAM param) {
        switch (message) {
            case WM_PAINT: {
                PAINTSTRUCT paint;
                const HDC target = BeginPaint(window, &paint);
                RECT r;
                GetClientRect(window, &r);
                if (r.right > 0 && r.bottom > 0) render(target, r.right, r.bottom);
                EndPaint(window, &paint);
                return 0;
            }
            case WM_ERASEBKGND: return 1;
            case WM_SIZE:
                if (LOWORD(param) > 0 && HIWORD(param) > 0) fit(float(LOWORD(param)), float(HIWORD(param)));
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            case WM_DPICHANGED: {
                const RECT* r = reinterpret_cast<const RECT*>(param);
                SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            case WM_TIMER:
                tick();
                // While the window is being moved or resized, Windows has its own loop.
                if (g.moving) step();
                return 0;
            case WM_APP:
                take_picture(wide_param != 0);
                return 0;
            case WM_MOUSEMOVE: {
                if (g.scrolling && (wide_param & MK_LBUTTON) != 0) { grab_scroll(param, false); return 0; }
                if (g.sliding) { drag_bar(param); return 0; }
                if (g.painting && (wide_param & MK_LBUTTON) == 0) release();
                if (g.painting) {
                    paint(param, editor::MOVE);
                    g.view_old = true;
                    wake();
                    return 0;
                }
                if (g.dragging) {
                    if (!g.busy) (g.sliding_map ? editor::pan : editor::turn)(float(GET_X_LPARAM(param) - g.mouse.x) / (kView.Width * g.scale), float(GET_Y_LPARAM(param) - g.mouse.y) / (kView.Height * g.scale));
                    g.mouse = { GET_X_LPARAM(param), GET_Y_LPARAM(param) };
                    g.view_old = true;
                    wake();
                    return 0;
                }
                const int id = item_at(param);
                const bool over = g.screen == Screen::Car && g.tracks && paint(param, editor::HOVER);
                if (over) { g.view_old = true; wake(); }
                TRACKMOUSEEVENT leaving{ sizeof(leaving), TME_LEAVE, window, 0 };
                TrackMouseEvent(&leaving);
                SetCursor(LoadCursor(nullptr, id != NONE ? IDC_HAND : IDC_ARROW));
                if (id != g.hover) {
                    g.hover = id;
                    wake();
                }
                return 0;
            }
            case WM_MOUSELEAVE:
                g.hover = NONE;
                wake();
                return 0;
            case WM_SETCURSOR:
                if (LOWORD(param) == HTCLIENT) return TRUE;
                break;
            case WM_LBUTTONDOWN: {
                const int id = item_at(param);
                if (g.edit != Edit::None) end_edit(g.edit != Edit::Address);
                refresh();
                if (grab_scroll(param, true)) { SetCapture(window); return 0; }
                if (grab(param, false, (wide_param & MK_SHIFT) != 0)) return 0;
                press(id);
                if (id >= MINUS && id < FILE_OF) {
                    g.held = id;
                    g.held_since = std::chrono::steady_clock::now();
                }
                return 0;
            }
            case WM_RBUTTONDOWN:
            case WM_MBUTTONDOWN:
                if (GetCapture() != window) grab(param, true, message == WM_MBUTTONDOWN);
                return 0;
            case WM_LBUTTONUP:
            case WM_RBUTTONUP:
            case WM_MBUTTONUP:
                release();
                return 0;
            case WM_CAPTURECHANGED:
                g.dragging = false;
                return 0;
            case WM_MOUSEWHEEL:
            {
                POINT at{ GET_X_LPARAM(param), GET_Y_LPARAM(param) };
                ScreenToClient(window, &at);
                const float turned = float(GET_WHEEL_DELTA_WPARAM(wide_param)) / WHEEL_DELTA;
                if (g.screen != Screen::Car || (float(at.x) - g.left) / g.scale >= kPanel - 10.0f) g.scroll_to = std::clamp(g.scroll_to - turned * 78.0f, 0.0f, furthest());
                else if (!g.busy) {
                    editor::zoom(std::pow(1.15f, turned));
                    g.view_old = true;
                }
                wake();
                return 0;
            }
            case WM_GETMINMAXINFO: {
                const int dpi = int(GetDpiForWindow(window));
                reinterpret_cast<MINMAXINFO*>(param)->ptMinTrackSize = { MulDiv(660, dpi, 96), MulDiv(410, dpi, 96) };
                return 0;
            }
            case WM_DROPFILES: {
                const HDROP drop = reinterpret_cast<HDROP>(wide_param);
                wchar_t path[1024] = {};
                const bool one = DragQueryFileW(drop, 0, path, 1024) > 0;
                DragFinish(drop);
                if (!one || g.busy || g.screen == Screen::Search || g.screen == Screen::Room) return 0;
                if (g.screen == Screen::Car && editor::changed()) g.notice = g.tracks ? label(L"Guarda o cierra esta pista antes de importar otra.", L"Save or close this track before importing another one.") : label(L"Guarda o cierra este coche antes de importar otro.", L"Save or close this car before importing another one.");
                else import_car(path);
                refresh();
                return 0;
            }
            case WM_CHAR:
                if (g.edit == Edit::None || wide_param < 0x20 || wide_param == 0x7F) return 0;
                if (g.edit == Edit::Address ? g.typed.size() < 15 && (iswdigit(wint_t(wide_param)) || wide_param == L'.') : g.typed.size() < (g.edit == Edit::Row ? 24 : 16)) g.typed += wchar_t(wide_param);
                refresh();
                return 0;
            case WM_KEYDOWN:
                if (g.edit != Edit::None) {
                    if (wide_param == VK_BACK && !g.typed.empty()) g.typed.pop_back();
                    else if (wide_param == VK_RETURN) end_edit(true);
                    else if (wide_param == VK_ESCAPE) end_edit(false);
                    refresh();
                    return 0;
                }
                switch (wide_param) {
                    case VK_UP: move_focus(-1); break;
                    case VK_DOWN: move_focus(1); break;
                    case VK_TAB: move_focus(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); break;
                    case VK_LEFT: change_side(false); break;
                    case VK_RIGHT: change_side(true); break;
                    case VK_RETURN: case VK_SPACE: if ((param & (1 << 30)) == 0) press(g.focus); break;
                    case VK_ESCAPE: back(); break;
                    case 'Z': if (g.tracks && g.screen == Screen::Car && GetKeyState(VK_CONTROL) < 0) change([] { return editor::press(editor::kUndo); }); refresh(); break;
                }
                return 0;
            case WM_CLOSE:
                if (g.screen == Screen::Car && !g.busy && editor::changed() && !sure(BACK, L"Hay cambios sin guardar. Vuelve a cerrar para perderlos.", L"There are changes that aren't saved. Close again to lose them.")) refresh();
                else finish(false);
                return 0;
        }
        return DefWindowProcW(window, message, wide_param, param);
    }
}

std::wstring second_options(const Settings& settings) {
    const int height = kWindowHeights[settings.window == kFullscreen ? 0 : settings.window];
    const int width = settings.widescreen ? (height * 16 + 8) / 9 / 2 * 2 : height * 4 / 3;
    std::wstring options = L"\"" + settings.rom[1].wstring() + L"\" --size " + std::to_wstring(width) + L"x" + std::to_wstring(height)
        + L" --display " + std::to_wstring(settings.display + 1) + L" --detail " + std::to_wstring(settings.detail);
    if (settings.window == kFullscreen) options += L" --fullscreen";
    if (!settings.widescreen) options += L" --4:3";
    if (settings.classic) options += L" --classic";
    if (!settings.spanish) options += L" --english";
    return options;
}

bool run(const std::filesystem::path& folder, const std::filesystem::path& other, bool second, Settings& settings) {
    const bool both = !other.empty();
    const std::filesystem::path before_rom[2] = { settings.rom[0], settings.rom[1] };
    const std::filesystem::path file = folder / "launcher.txt";
    load(file, settings);
    if (settings.name.empty()) {
        wchar_t computer[64] = {};
        DWORD size = 64;
        settings.name = GetComputerNameW(computer, &size) ? narrow(computer) : "PC";
    }
    g = {};
    g.settings = &settings;
    g.folder = folder;
    g.both = both;
    g.other = other;
    settings.second = both && (settings.second || second);
    for (int game = 0; game <= int(both); game++) {
        if (check_rom(settings.rom[game]) != game) settings.rom[game] = before_rom[game];
        g.rom_ready[game] = check_rom(settings.rom[game]) == game;
    }

    // Sharp on any screen. Only here: the window of the game keeps its own way.
    const DPI_AWARENESS_CONTEXT before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    SDL_SetMainReady();
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);

    WNDCLASSW type{};
    type.lpfnWndProc = procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.lpszClassName = L"V8Launcher";
    RegisterClassW(&type);
    const UINT dpi = GetDpiForSystem();
    RECT r{ 0, 0, MulDiv(960, int(dpi), 96), MulDiv(540, int(dpi), 96) };
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    RECT desk{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &desk, 0);
    const int width = r.right - r.left, height = r.bottom - r.top;
    g.window = CreateWindowW(L"V8Launcher", L"Vigilante 8 Recomp", WS_OVERLAPPEDWINDOW, desk.left + (desk.right - desk.left - width) / 2,
        desk.top + std::max(int(desk.bottom - desk.top - height) / 2, 0), width, height, nullptr, nullptr, type.hInstance, nullptr);
    refresh();
    if (std::getenv("V8_LAUNCHER_SHOT") == nullptr) {
        ShowWindow(g.window, SW_SHOW);
        SetForegroundWindow(g.window);
    }
    DragAcceptFiles(g.window, TRUE);
    SetTimer(g.window, 1, 60, nullptr);
    for (MSG message{}; !g.done && message.message != WM_QUIT;) {
        if (g.moving) {
            while (!g.done && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) && message.message != WM_QUIT) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (g.done) break;
            step();
            if (DwmFlush() != S_OK) Sleep(8); // Waits for the screen
        } else if (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (g.edit == Edit::Name) end_edit(true);
    if (g.work.valid()) g.work.wait();
    editor::close();
    PlaySoundW(nullptr, nullptr, 0);
    save(file, settings);
    if (g.pad != nullptr) SDL_GameControllerClose(g.pad);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    DestroyWindow(g.window);
    settings.playing = room::is_open() && room::look().state == net::State::Ready;
    room::close();
    if (!net::ready()) net::stop();
    g.fonts.clear();
    if (g.back != nullptr) DeleteObject(g.back);
    if (g.back_dc != nullptr) DeleteDC(g.back_dc);
    Gdiplus::GdiplusShutdown(token);
    SetThreadDpiAwarenessContext(before);
    return g.play;
}
}

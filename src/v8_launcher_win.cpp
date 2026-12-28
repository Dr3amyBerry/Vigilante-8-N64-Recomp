#include "v8_launcher.h"
#include "v8_editor.h"
#include "v8_mods.h"
#include "v8_net.h"

#include <winsock2.h>
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <mmsystem.h>
#include <objidl.h>
#include <shellapi.h>

#include <algorithm>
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
#include <sstream>
#include <vector>

#include <SDL.h>
#include "xxHash/xxh3.h"

namespace v8::launcher {
namespace {
    using Gdiplus::Color;
    using Gdiplus::RectF;

    constexpr uint64_t kRomHash = 0x43C254629928B027; // Vigilante 8 (USA), .z64
    constexpr uintmax_t kRomSize = 8 * 1024 * 1024;
    constexpr float kWidth = 960.0f, kHeight = 540.0f; // Everything is placed on this size and then scaled
    constexpr float kLeft = 55.0f, kRight = 540.0f, kRightWidth = 380.0f;
    constexpr DWORD kAmber = 0xffffb547, kInk = 0xff14171b, kWhite = 0xfffff6e8, kGray = 0xffc1c7cf, kButton = 0xff292e34;

    enum class Screen { Home, Search, Room, Garage, Car };
    enum class Edit { None, Name, Address, Row };
    // Focus goes by number, because the texts and the rooms change while the screen is open.
    enum Id { NONE, PLAY, MULTI, GRAPHICS, CONTROLS, GENERAL, ASPECT, WINDOW, DISPLAY, DETAIL, RATE, LANGUAGE, ROM,
              NAME, CREATE, ADDRESS, BACK, BEGIN, LEAVE, MODS, IMPORT, FOLDER, SAVE, REMOVE, LESS, MORE, NEW, SHOW_CARS, SHOW_TRACKS, TABS = 60, ROOMS = 100, CARS = 200,
              ROW = 10000, MINUS = 20000, PLUS = 30000, FILE_OF = 40000, LISTEN = 50000 }; // The last ones, plus the number of the row

    struct Item {
        int id = NONE;
        RectF area;
        std::wstring text, detail;
        float size = 15.0f;
        DWORD color = kWhite;
        bool primary = false, enabled = true, title = false, centered = false, box = false;
        std::function<void()> action;
        std::function<void(int)> step; // Left and right change it
        bool pointer = false;         // Only for the mouse: with the keys, its row does the same
        float bar = -1.0f;            // From 0 to 1
    };

    struct State {
        std::filesystem::path folder;
        Settings* settings = nullptr;
        HWND window = nullptr;
        Screen screen = Screen::Home;
        int section = NONE, focus = PLAY, hover = NONE;
        Edit edit = Edit::None;
        std::wstring typed, notice, last;
        bool rom_ready = false, host = false, play = false, done = false;
        std::vector<Item> items;
        float scale = 1.0f, left = 0.0f, top = 0.0f;
        SDL_GameController* pad = nullptr;
        uint32_t pad_held = 0;

        // The editor of cars and of tracks. What takes long is done in another thread, and the screen waits for it.
        editor::Section tab = editor::PLACE;
        int page = 0, row = 0, sure = NONE;
        std::vector<editor::Entry> cars;
        std::string opened;
        std::future<std::string> work;
        std::function<void(const std::string&)> after;
        bool busy = false, tracks = false, dragging = false, moving = false, painting = false;
        int sliding = NONE;           // The row whose bar is being dragged
        int held = NONE;
        std::chrono::steady_clock::time_point held_since;
        POINT mouse{};
        float slide = 0.0f;
        std::vector<uint32_t> view;
        int view_width = 0, view_height = 0;
        std::string sound;            // Has to last while it's playing
    };
    State g;
    const RectF kView{ 24.0f, 20.0f, 536.0f, 388.0f };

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

    bool check_rom(const std::filesystem::path& path) {
        std::error_code error;
        if (path.empty() || std::filesystem::file_size(path, error) != kRomSize || error) return false;
        std::ifstream file(path, std::ios::binary);
        std::vector<char> data(kRomSize);
        return file.read(data.data(), std::streamsize(data.size())) && XXH3_64bits(data.data(), data.size()) == kRomHash;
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
            else if (key == "rom") s.rom = wide(value);
        }
    }

    void save(const std::filesystem::path& path, const Settings& s) {
        std::ofstream file(path);
        file << "spanish=" << s.spanish << "\nwidescreen=" << s.widescreen << "\nclassic=" << s.classic << "\ndetail=" << s.detail
             << "\nwindow=" << s.window << "\ndisplay=" << s.display << "\nname=" << s.name << "\naddress=" << s.address
             << "\nrom=" << narrow(s.rom.wstring()) << "\n";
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

    void show_search() {
        net::stop();
        go(Screen::Search, CREATE);
        if (!net::search(g.settings->name)) g.notice = label(L"No se pudo usar la red.", L"The network could not be used.");
    }

    void open_room(const std::string& address) {
        net::stop();
        net::Config config;
        config.room = true;
        config.host = address.empty();
        config.address = address;
        config.name = g.settings->name;
        config.players = net::kMaxPlayers;
        g.host = config.host;
        g.notice.clear();
        mods::offer(g.folder);
        if (net::start(config)) {
            go(Screen::Room, LEAVE);
            return;
        }
        show_search();
        g.notice = config.host ? label(L"No se pudo crear la sala. ¿Hay otra abierta en este equipo?", L"The room could not be created. Is there another one open on this computer?")
                               : label(L"Esa dirección no es válida.", L"That address isn't valid.");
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
        if (check_rom(path)) {
            g.settings->rom = path;
            g.rom_ready = true;
            g.notice.clear();
        } else {
            g.notice = label(L"Archivo inválido. Elige Vigilante 8 (USA) en formato .z64.", L"Invalid file. Choose Vigilante 8 (USA) in .z64 format.");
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
        g.page = 0;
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
        g.page = 0;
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
            default: return {};
        }
    }

    // ---------- Screens ----------

    struct Column {
        float x, width, y = 0.0f;
        size_t first = g.items.size();

        Item& add(float height, float gap) {
            Item item;
            item.area = RectF(x, y + gap, width, height);
            y += gap + height;
            g.items.push_back(std::move(item));
            return g.items.back();
        }
        void text(const std::wstring& content, float size, DWORD color, float height, float gap = 0.0f, bool title = false) {
            Item& item = add(height, gap);
            item.text = content;
            item.size = size;
            item.color = color;
            item.title = title;
        }
        Item& button(int id, const std::wstring& content, std::function<void()> action, float button_width = 0.0f) {
            Item& item = add(42.0f, 7.0f);
            item.id = id;
            item.text = content;
            item.action = std::move(action);
            item.centered = item.box = true;
            if (button_width > 0.0f) item.area.Width = button_width;
            return item;
        }
        Item& primary(int id, const std::wstring& content, std::function<void()> action, float button_width) {
            Item& item = button(id, content, std::move(action), button_width);
            item.area.Height = 48.0f;
            item.size = 19.0f;
            item.primary = true;
            y += 6.0f;
            return item;
        }
        void center() {
            const float move = std::max((kHeight - y) / 2.0f, 6.0f);
            for (size_t i = first; i < g.items.size(); i++) g.items[i].area.Y += move;
        }
    };

    void section(Column& column, int id, const std::wstring& name, const std::wstring& summary) {
        Item& item = column.button(id, (g.section == id ? L"▾  " : L"▸  ") + name, [id] { g.section = g.section == id ? NONE : id; });
        item.detail = summary;
        item.area.Height = 52.0f;
        item.centered = false;
        column.y += 10.0f;
    }

    void option(Column& column, int id, const std::wstring& content, std::function<void()> action) {
        Item& item = column.button(id, content, std::move(action));
        item.area.X += 18.0f;
        item.area.Width -= 18.0f;
        item.area.Height = 36.0f;
        column.y -= 6.0f;
    }

    void build_home() {
        Settings& s = *g.settings;
        Column left{ kLeft, 430.0f };
        left.text(L"VIGILANTE 8", 42.0f, kWhite, 52.0f, 0.0f, true);
        left.text(L"N64 RECOMP", 14.0f, kAmber, 22.0f);
        left.text(!g.notice.empty() ? g.notice : g.rom_ready ? label(L"Vigilante 8 (USA) · ROM verificada", L"Vigilante 8 (USA) · ROM verified")
            : label(L"Elige tu ROM de Vigilante 8 (USA) en formato .z64.", L"Choose your Vigilante 8 (USA) ROM in .z64 format."), 14.0f, kWhite, 24.0f, 12.0f);
        left.primary(PLAY, g.rom_ready ? label(L"Jugar", L"Play") : label(L"Seleccionar ROM", L"Select ROM"), [] {
            if (g.rom_ready) finish(true);
            else pick_rom();
        }, 210.0f);
        left.button(MULTI, label(L"Multijugador", L"Multiplayer"), [] {
            g.notice.clear();
            show_search();
        }, 210.0f).enabled = g.rom_ready;
        left.button(MODS, L"Mods", [] {
            g.notice.clear();
            show_garage();
        }, 210.0f);
        left.text(L"Vigilante 8: 2nd Offense  ·  " + label(L"Próximamente", L"Coming soon"), 14.0f, kGray, 24.0f, 14.0f);
        left.center();

        Column right{ kRight, kRightWidth };
        right.text(label(L"Configuración", L"Settings"), 18.0f, kAmber, 26.0f);
        const std::wstring sizes[] = { L"320 × 240", L"640 × 480", L"HD 2×" };
        const std::wstring size = s.window == kFullscreen ? label(L"Pantalla completa", L"Full screen")
            : std::to_wstring(s.widescreen ? (kWindowHeights[s.window] * 16 + 8) / 9 / 2 * 2 : kWindowHeights[s.window] * 4 / 3) + L" × " + std::to_wstring(kWindowHeights[s.window]);
        const std::wstring rate = s.classic ? label(L"FPS clásico", L"Classic FPS") : L"60 FPS";
        section(right, GRAPHICS, label(L"Gráficos", L"Graphics"), size + L"  ·  " + sizes[s.detail] + L"  ·  " + rate);
        if (g.section == GRAPHICS) {
            option(right, ASPECT, label(L"Imagen · ", L"Picture · ") + (s.widescreen ? label(L"Panorámica", L"Wide") : L"4:3"), [&s] { s.widescreen = !s.widescreen; });
            option(right, WINDOW, label(L"Ventana · ", L"Window · ") + size, [&s] { s.window = (s.window + 1) % (kFullscreen + 1); });
            const int displays = GetSystemMetrics(SM_CMONITORS);
            if (displays > 1) option(right, DISPLAY, label(L"Monitor · ", L"Monitor · ") + std::to_wstring(std::min(s.display, displays - 1) + 1), [&s, displays] { s.display = (s.display + 1) % displays; });
            option(right, DETAIL, label(L"Resolución · ", L"Resolution · ") + sizes[s.detail], [&s] { s.detail = (s.detail + 1) % 3; });
            option(right, RATE, L"FPS · " + (s.classic ? label(L"Clásico", L"Classic") : std::wstring(L"60")), [&s] { s.classic = !s.classic; });
        }
        section(right, CONTROLS, label(L"Controles", L"Controls"), label(L"Teclado y mando", L"Keyboard and gamepad"));
        if (g.section == CONTROLS) {
            for (const std::wstring& line : { label(L"Conducir · Flechas o WASD", L"Steer · Arrows or WASD"), label(L"Acelerar y aceptar (A) · Z o K", L"Gas and accept (A) · Z or K"),
                    label(L"Frenar y volver (B) · X o J", L"Brake and back (B) · X or J"), label(L"Disparar (Z) · Mayús o Ctrl", L"Fire (Z) · Shift or Ctrl"),
                    label(L"Start · Intro o Espacio", L"Start · Enter or Space"), label(L"L y R · Q y E      Botones C · I M U O", L"L and R · Q and E      C buttons · I M U O"),
                    label(L"Pantalla completa · F11      Salir · Esc", L"Full screen · F11      Exit · Esc") }) {
                right.x += 18.0f;
                right.text(line, 14.0f, kGray, 21.0f, 2.0f);
                right.x -= 18.0f;
            }
        }
        section(right, GENERAL, L"General", label(L"Idioma y ROM", L"Language and ROM"));
        if (g.section == GENERAL) {
            option(right, LANGUAGE, label(L"Idioma · Español", L"Language · English"), [&s] { s.spanish = !s.spanish; });
            option(right, ROM, g.rom_ready ? label(L"Cambiar ROM", L"Change ROM") : label(L"Seleccionar ROM", L"Select ROM"), pick_rom);
        }
        right.center();
    }

    void build_search() {
        Column left{ kLeft, 430.0f };
        left.text(label(L"MULTIJUGADOR", L"MULTIPLAYER"), 34.0f, kWhite, 44.0f, 0.0f, true);
        left.text(label(L"Red local o zona Wi-Fi", L"Local network or hotspot"), 14.0f, kAmber, 24.0f);
        const std::wstring name = label(L"Tu nombre · ", L"Your name · "), address = label(L"Dirección · ", L"Address · ");
        left.button(NAME, name + (g.edit == Edit::Name ? g.typed + L"|" : wide(g.settings->name)), [] { begin_edit(Edit::Name); }, 300.0f);
        left.primary(CREATE, label(L"Crear sala", L"Create room"), [] { open_room({}); }, 300.0f);
        left.button(ADDRESS, g.edit == Edit::Address ? address + g.typed + L"|" : label(L"Unirse con dirección", L"Join with an address"), [] { begin_edit(Edit::Address); }, 300.0f);
        left.button(BACK, label(L"Volver", L"Back"), [] {
            net::stop();
            g.notice.clear();
            go(Screen::Home, MULTI);
        }, 300.0f);
        left.center();

        Column right{ kRight, kRightWidth };
        right.text(label(L"Salas en tu red", L"Rooms in your network"), 18.0f, kAmber, 26.0f);
        const std::vector<net::Room> rooms = net::rooms();
        for (size_t i = 0; i < std::min<size_t>(rooms.size(), 7); i++) {
            const net::Room& room = rooms[i];
            Item& item = right.button(ROOMS + int(i), wide(room.name) + L"  ·  " + std::to_wstring(room.players) + L"/" + std::to_wstring(room.limit), [address = room.address] { open_room(address); });
            item.enabled = room.problem == net::Reason::None || room.problem == net::Reason::Return;
            if (room.problem != net::Reason::None) {
                item.text += L"  ·  " + problem(room.problem);
                item.size = 13.0f;
            }
        }
        const std::wstring help = g.edit == Edit::Address ? label(L"Escribe la dirección que muestra la sala y pulsa Intro.", L"Type the address shown in the room and press Enter.")
            : g.edit == Edit::Name ? label(L"Escribe tu nombre y pulsa Intro.", L"Type your name and press Enter.") : !g.notice.empty() ? g.notice : !rooms.empty() ? std::wstring()
            : label(L"Buscando… Todos tienen que estar en la misma red. Sin router, activa la zona Wi-Fi de un teléfono y conecta los demás a ella.",
                    L"Searching… Everybody has to be in the same network. Without a router, turn on the hotspot of a phone and connect the others to it.");
        right.text(help, 14.0f, kGray, 76.0f, 10.0f);
        right.center();
    }

    void build_room() {
        const std::vector<net::Player> players = net::roster();
        const net::Sharing cars = net::sharing();
        const std::wstring busy = cars.percent < 100 && players.size() > 1 ? label(L"Compartiendo coches y pistas… ", L"Sharing cars and tracks… ") + std::to_wstring(cars.percent) + L" %" : L"";
        Column left{ kLeft, 430.0f };
        left.text(g.host ? label(L"TU SALA", L"YOUR ROOM") : label(L"SALA", L"ROOM"), 34.0f, kWhite, 44.0f, 0.0f, true);
        if (g.host) {
            std::wstring addresses;
            for (const std::string& address : net::local_addresses()) addresses += (addresses.empty() ? L"" : L"  ·  ") + wide(address);
            const bool enough = players.size() > 1;
            left.text(!busy.empty() ? busy : enough ? label(L"Empieza cuando estén todos.", L"Start when everybody is here.") : label(L"Esperando jugadores…", L"Waiting for players…"), 14.0f, kGray, 22.0f, 6.0f);
            left.text(label(L"Dirección: ", L"Address: ") + addresses, 14.0f, kGray, 22.0f);
            left.primary(BEGIN, label(L"Empezar partida", L"Start match"), [] { net::begin_match(); }, 220.0f).enabled = enough && busy.empty();
        } else {
            left.text(!busy.empty() ? busy : net::state() == net::State::Joining ? label(L"Conectando…", L"Connecting…") : label(L"Empieza el dueño de la sala.", L"The owner of the room starts the match."), 14.0f, kGray, 22.0f, 6.0f);
        }
        left.button(LEAVE, g.host ? label(L"Cerrar sala", L"Close room") : label(L"Salir de la sala", L"Leave room"), show_search, 220.0f);
        if (g.host && players.size() < 2) {
            left.text(label(L"Si Windows pregunta por el cortafuegos, permite el acceso para que los demás puedan entrar.", L"If Windows asks about the firewall, allow access so that the others can join."), 13.0f, kGray, 44.0f, 14.0f);
        }
        left.center();

        Column right{ kRight, kRightWidth };
        right.text(label(L"Jugadores · ", L"Players · ") + std::to_wstring(players.size()), 18.0f, kAmber, 26.0f);
        for (const net::Player& player : players) {
            Item& item = right.add(42.0f, 7.0f);
            item.text = std::to_wstring(player.number + 1) + L"   " + wide(player.name) + (player.local ? label(L"  (tú)", L"  (you)") : L"");
            item.size = 17.0f;
            item.color = player.local ? kAmber : kWhite;
            item.box = true;
        }
        if (cars.items > 0) right.text(label(L"Coches y pistas propios en esta sala · ", L"Custom cars and tracks in this room · ") + std::to_wstring(cars.items), 14.0f, kGray, 22.0f, 10.0f);
        if (cars.refused > 0) right.text(std::to_wstring(cars.refused) + label(L" no se pueden usar: no son válidos o pesan demasiado.", L" can't be used: they aren't valid or are too big."), 13.0f, kGray, 22.0f);
        right.center();
    }

    void build_garage() {
        Column left{ kLeft, 430.0f };
        left.text(L"MODS", 42.0f, kWhite, 52.0f, 0.0f, true);
        const auto kind = [&](int id, const std::wstring& name, bool tracks) {
            Item& item = left.button(id, name, [tracks] { g.tracks = tracks; g.notice.clear(); show_garage(); }, 146.0f);
            if (g.tracks == tracks) item.color = kAmber;
        };
        kind(SHOW_CARS, label(L"Coches", L"Cars"), false);
        left.y -= 49.0f;
        kind(SHOW_TRACKS, label(L"Pistas", L"Tracks"), true);
        g.items.back().area.X += 154.0f;
        if (g.tracks) {
            left.primary(NEW, label(L"Pista nueva", L"New track"), [] {
                g.opened.clear();
                work([] { return editor::create(cars_folder()); }, show_car);
            }, 300.0f);
            left.button(IMPORT, label(L"Importar un terreno", L"Import a terrain"), [] { import_car(pick_file(L"GLB, FBX, OBJ, ZIP, PNG, JPG\0*.glb;*.gltf;*.fbx;*.obj;*.zip;*.png;*.jpg;*.jpeg\0")); }, 300.0f);
        } else left.primary(IMPORT, label(L"Importar coche", L"Import a car"), [] { import_car(pick_file(L"GLB, FBX, OBJ, ZIP\0*.glb;*.gltf;*.fbx;*.obj;*.zip\0")); }, 300.0f);
        left.button(FOLDER, label(L"Abrir la carpeta", L"Open the folder"), [] {
            std::error_code error;
            std::filesystem::create_directories(cars_folder(), error);
            ShellExecuteW(g.window, L"open", cars_folder().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }, 300.0f);
        left.button(BACK, label(L"Volver", L"Back"), [] {
            g.notice.clear();
            go(Screen::Home, MODS);
        }, 300.0f);
        left.text(!g.notice.empty() ? g.notice : g.tracks ? label(L"Un modelo .glb, .fbx, .obj o .zip, o un dibujo con las alturas en grises. También puedes soltarlo aquí.",
            L"A .glb, .fbx, .obj or .zip model, or an image with the heights in greys. You can also drop it here.") : label(L"Vale un modelo .glb, .fbx, .obj o un .zip con todo. También puedes soltarlo en esta ventana.",
            L"A .glb, .fbx or .obj model, or a .zip with everything. You can also drop it in this window."), 14.0f, g.notice.empty() ? kGray : kAmber, 60.0f, 14.0f);
        g.items.back().area.Width = 390.0f;
        left.center();

        Column right{ kRight, kRightWidth };
        right.text((g.tracks ? label(L"Tus pistas · ", L"Your tracks · ") : label(L"Tus coches · ", L"Your cars · ")) + std::to_wstring(g.cars.size()), 18.0f, kAmber, 26.0f);
        constexpr int kShown = 7;
        const int pages = std::max(1, (int(g.cars.size()) + kShown - 1) / kShown);
        g.page = std::clamp(g.page, 0, pages - 1);
        for (int i = g.page * kShown; i < std::min(int(g.cars.size()), (g.page + 1) * kShown); i++) {
            right.button(CARS + i, wide(g.cars[i].name), [id = g.cars[i].id] { open_car(id); }).centered = false;
        }
        if (pages > 1) right.button(MORE, label(L"Más · ", L"More · ") + std::to_wstring(g.page + 1) + L"/" + std::to_wstring(pages), [pages] { g.page = (g.page + 1) % pages; }, 130.0f);
        if (g.tracks) right.text(g.cars.empty() ? label(L"Aquí salen las pistas que hagas.", L"The tracks that you make appear here.")
            : label(L"Elige una para cambiarla. En el juego salen en el menú de escenarios, después de las once arenas.", L"Choose one to change it. In the game they are in the menu of arenas, after the eleven ones."), 14.0f, kGray, 44.0f, 8.0f);
        else right.text(g.cars.empty() ? label(L"Aquí salen los coches que importes.", L"The cars that you import appear here.")
            : label(L"Elige uno para cambiarlo. En el juego salen en el selector, después del último piloto.", L"Choose one to change it. In the game they are in the selection screen, after the last driver."), 14.0f, kGray, 44.0f, 8.0f);
        if (!g.tracks) right.text(label(L"Para modelar o arreglar una malla: Blender, o Whisk3D en el teléfono.", L"To model or repair a mesh: Blender, or Whisk3D on the phone."), 13.0f, kGray, 40.0f);
        right.center();
    }

    Item& place_item(int id, const RectF& area, const std::wstring& text, std::function<void()> action) {
        Item item;
        item.id = id;
        item.area = area;
        item.text = text;
        item.action = std::move(action);
        item.box = item.centered = true;
        g.items.push_back(std::move(item));
        return g.items.back();
    }

    void build_car() {
        place_item(NONE, RectF(kView.X + 6, kView.GetBottom() + 4, kView.Width - 12, 24), g.busy ? label(L"Preparando…", L"Working…") : !g.notice.empty() ? g.notice : wide(editor::note()), nullptr).box = false;
        g.items.back().size = 14.0f;
        g.items.back().color = g.notice.empty() && !g.busy ? kGray : kAmber;
        const float bottom = 452.0f;
        Item& save = place_item(SAVE, RectF(kView.X + 6, bottom, 170, 46), label(L"Guardar", L"Save"), [] {
            g.sure = NONE;
            work([] { return editor::save(); }, [](const std::string& problem) { g.notice = !problem.empty() ? wide(problem) : g.tracks ? label(L"Guardada. Ya está en el menú de escenarios.", L"Saved. It's already in the menu of arenas.") : label(L"Guardado. Ya está en el selector del juego.", L"Saved. It's already in the selection screen of the game."); });
        });
        save.primary = true;
        save.size = 18.0f;
        place_item(BACK, RectF(kView.X + 188, bottom, 130, 46), label(L"Volver", L"Back"), leave_car);
        if (!g.opened.empty()) place_item(REMOVE, RectF(kView.X + 330, bottom, 130, 46), label(L"Borrar", L"Delete"), [] {
            if (!sure(REMOVE, L"Se borrará del disco. Pulsa Borrar otra vez.", L"It will be deleted from the disk. Press Delete again.")) return;
            const std::string problem = editor::remove(cars_folder(), g.opened);
            show_garage();
            g.notice = wide(problem);
        });

        constexpr float x = 578.0f, width = 358.0f;
        Item& name = place_item(NONE, RectF(x, 16, width, 34), wide(editor::title()), nullptr);
        name.box = name.centered = false;
        name.title = true;
        name.size = 27.0f;
        float y = 56.0f;
        const int sections = editor::sections(), across = sections > 5 ? 4 : sections;
        for (int i = 0; i < sections; i++) {
            const float w = (width - 6 * float(across - 1)) / float(across);
            Item& tab = place_item(TABS + i, RectF(x + float(i % across) * (w + 6), y + float(i / across) * 36.0f, w, 30), wide(editor::section_name(editor::Section(i))), [i] {
                g.tab = editor::Section(i);
                g.page = 0;
            });
            tab.size = 13.0f;
            if (i == g.tab) tab.color = kAmber;
        }
        y += sections > across ? 80.0f : 44.0f;
        const std::vector<editor::Row> rows = editor::rows(g.tab);
        constexpr int kShown = 8;
        const int count = int(rows.size()), pages = count <= kShown ? 1 : (count + kShown - 2) / (kShown - 1), shown = pages > 1 ? kShown - 1 : kShown;
        g.page = std::clamp(g.page, 0, pages - 1);
        for (int i = g.page * shown; i < std::min(count, (g.page + 1) * shown); i++) {
            const editor::Row& row = rows[i];
            const int id = row.id;
            const bool typing = g.edit == Edit::Row && g.row == id;
            const bool slides = row.can & editor::SLIDE;
            Item& item = place_item(ROW + id, RectF(x, y, width, slides ? 60.0f : 41.0f), wide(row.name), [row] {
                if (row.can & editor::TYPE) {
                    begin_edit(Edit::Row);
                    g.row = row.id;
                    g.typed = row.name == narrow(label(L"Nombre", L"Name")) ? wide(editor::title()) : std::wstring();
                } else if (row.can & editor::PRESS) change([row] { return editor::press(row.id); });
                else if (row.can & editor::OPEN) { g.row = row.id; pick_for(row.id); }
                else if (row.can & editor::STEP) change([row] { return editor::step(row.id, 1); });
            });
            item.centered = false;
            item.size = 14.0f;
            item.detail = typing ? g.typed + L"|" : wide(row.value);
            if (typing) item.color = kAmber;
            if (row.can & editor::STEP) item.step = [id](int amount) { change([id, amount] { return editor::step(id, amount); }); };
            if (slides) item.bar = g.sliding == ROW + id ? g.slide : row.at;
            float right = x + width - 5;
            const auto side = [&](int kind, const wchar_t* text, std::function<void()> action, float size = 34.0f) {
                right -= size;
                Item& button = place_item(kind + id, RectF(right, y + 5, size, 31), text, std::move(action));
                button.pointer = true;
                button.size = 16.0f;
                right -= 4;
            };
            if (row.can & editor::HEAR) side(LISTEN, L"▶", [id] { listen(id); });
            if (row.can & editor::OPEN) side(FILE_OF, label(L"Archivo", L"File").c_str(), [id] { g.row = id; pick_for(id); }, 74.0f);
            if (row.can & editor::STEP) {
                side(PLUS, L"+", [id] { change([id] { return editor::step(id, 1); }); });
                side(MINUS, L"−", [id] { change([id] { return editor::step(id, -1); }); });
            }
            y += slides ? 65.0f : 46.0f;
        }
        if (pages > 1) {
            place_item(LESS, RectF(x, y, 60, 34), L"◂", [pages] { g.page = (g.page + pages - 1) % pages; });
            place_item(MORE, RectF(x + 150, y, 60, 34), L"▸", [pages] { g.page = (g.page + 1) % pages; });
            Item& number = place_item(NONE, RectF(x + 62, y, 86, 34), std::to_wstring(g.page + 1) + L"/" + std::to_wstring(pages), nullptr);
            number.box = false;
        }
    }

    void build() {
        g.items.clear();
        if (g.screen == Screen::Garage) return build_garage();
        if (g.screen == Screen::Car) return build_car();
        if (g.screen == Screen::Home) build_home();
        else if (g.screen == Screen::Search) build_search();
        else build_room();
    }

    // ---------- Drawing ----------

    void round_box(Gdiplus::Graphics& canvas, const RectF& r, Color fill, Color border) {
        constexpr float d = 14.0f;
        Gdiplus::GraphicsPath path;
        path.AddArc(r.X, r.Y, d, d, 180, 90);
        path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
        path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
        path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
        path.CloseFigure();
        Gdiplus::SolidBrush brush(fill);
        Gdiplus::Pen pen(border, 2.0f);
        canvas.FillPath(&brush, &path);
        canvas.DrawPath(&pen, &path);
    }

    void write(Gdiplus::Graphics& canvas, const std::wstring& text, const RectF& area, float size, DWORD color, bool centered, bool title) {
        Gdiplus::Font font(title ? L"Bahnschrift Condensed" : L"Segoe UI", size, title ? Gdiplus::FontStyleBoldItalic : Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::StringFormat format;
        format.SetAlignment(centered ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentNear);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        Gdiplus::SolidBrush brush{ Color(color) };
        canvas.DrawString(text.c_str(), int(text.size()), &font, area, &format, &brush);
    }

    // The car, with the pixels of the screen. While another thread changes it, the last picture stays.
    void draw_view(Gdiplus::Graphics& canvas) {
        const int width = std::max(1, int(kView.Width * g.scale)), height = std::max(1, int(kView.Height * g.scale));
        if (!g.busy || g.view.empty()) {
            g.view.assign(size_t(width) * height, 0xFF1B1F24);
            g.view_width = width;
            g.view_height = height;
            if (!g.busy) editor::draw(g.view.data(), width, height, g.tab);
        }
        Gdiplus::Bitmap picture(g.view_width, g.view_height, g.view_width * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(g.view.data()));
        canvas.DrawImage(&picture, kView, 0, 0, Gdiplus::REAL(g.view_width), Gdiplus::REAL(g.view_height), Gdiplus::UnitPixel);
        Gdiplus::Pen border(Color(0xff3a424c), 2.0f);
        canvas.DrawRectangle(&border, kView);
        if (g.tracks) write(canvas, g.tab < 4 ? label(L"Botón derecho: girar · Rueda: acercar · Mayús + arrastrar: mover", L"Right button: turn · Wheel: zoom · Shift + drag: move") : label(L"Arrastra para girar · Rueda: acercar · Mayús + arrastrar: mover", L"Drag to turn · Wheel: zoom · Shift + drag: move"),
            RectF(kView.X + 10, kView.GetBottom() - 26, 500, 20), 12.0f, 0xff8b939d, false, false);
        else write(canvas, label(L"Arrastra para girar · Rueda para acercar", L"Drag to turn · Wheel to zoom"), RectF(kView.X + 10, kView.GetBottom() - 26, 400, 20), 12.0f, 0xff8b939d, false, false);
    }

    void draw(Gdiplus::Graphics& canvas, float width, float height) {
        canvas.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        canvas.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        canvas.Clear(Color(kInk));
        const Gdiplus::PointF side[] = { { width * 0.58f, 0 }, { width, 0 }, { width, height }, { width * 0.46f, height } };
        Gdiplus::SolidBrush panel{ Color(0xff1e2329) };
        canvas.FillPolygon(&panel, side, 4);
        g.scale = std::min(width / kWidth, height / kHeight);
        g.left = (width - kWidth * g.scale) / 2.0f;
        g.top = (height - kHeight * g.scale) / 2.0f;
        Gdiplus::Pen stripe(Color(kAmber), 3.0f * g.scale);
        canvas.DrawLine(&stripe, side[0], side[3]);
        canvas.TranslateTransform(g.left, g.top);
        canvas.ScaleTransform(g.scale, g.scale);
        if (g.screen == Screen::Car) draw_view(canvas);
        for (const Item& item : g.items) {
            RectF inside = item.area;
            DWORD color = item.color;
            if (item.box) {
                const bool over = item.enabled && item.id != NONE && item.id == g.hover;
                const DWORD fill = !item.enabled ? 0xff494949 : item.primary ? (over ? 0xffffc56e : kAmber) : over ? 0xff4a525c : item.pointer ? 0xff3a424c : kButton;
                round_box(canvas, item.area, Color(fill), Color(item.id != NONE && item.id == g.focus ? kWhite : fill));
                const float edge = item.area.Width < 100.0f ? 3.0f : 14.0f;
                inside.X += edge;
                inside.Width -= edge * 2;
                if (!item.enabled) color = 0xffcccccc;
                else if (item.primary) color = kInk;
            }
            if (item.bar >= 0.0f) {
                const RectF bar(item.area.X + 14, item.area.GetBottom() - 13, item.area.Width - 28, 4);
                inside.Height -= 19.0f;
                Gdiplus::SolidBrush empty{ Color(0xff4a525c) }, full{ Color(kAmber) };
                canvas.FillRectangle(&empty, bar);
                canvas.FillRectangle(&full, RectF(bar.X, bar.Y, bar.Width * item.bar, bar.Height));
                canvas.FillEllipse(&full, bar.X + bar.Width * item.bar - 6, bar.Y - 4, 12.0f, 12.0f);
            }
            if (!item.detail.empty()) {
                write(canvas, item.detail, RectF(inside.X, inside.Y + inside.Height * 0.5f, inside.Width, inside.Height * 0.42f), 12.0f, kGray, false, false);
                inside.Height *= 0.58f;
            }
            write(canvas, item.text, inside, item.size, color, item.centered, item.title);
        }
    }

    void render(HDC target, int width, int height) {
        Gdiplus::Bitmap picture(width, height, PixelFormat32bppPARGB);
        Gdiplus::Graphics canvas(&picture);
        draw(canvas, float(width), float(height));
        Gdiplus::Graphics screen(target);
        screen.DrawImage(&picture, 0, 0, width, height);
    }

    // Test: V8_LAUNCHER_SHOT is a file where a hidden window draws itself when it's asked to.
    void take_picture() {
        const char* path = std::getenv("V8_LAUNCHER_SHOT");
        if (path == nullptr) return;
        RECT r;
        GetClientRect(g.window, &r);
        Gdiplus::Bitmap picture(r.right, r.bottom, PixelFormat32bppPARGB);
        Gdiplus::Graphics canvas(&picture);
        build();
        draw(canvas, float(r.right), float(r.bottom));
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
        InvalidateRect(g.window, nullptr, FALSE);
    }

    void press(int id) {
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
        InvalidateRect(g.window, nullptr, FALSE);
    }

    // Left and right jump to the other column.
    void change_side(bool right) {
        for (const Item& item : g.items) if (item.id == g.focus && item.step && !g.busy) {
            const auto step = item.step; // The list is built again meanwhile
            step(right ? 1 : -1);
            refresh();
            return;
        }
        const auto usable = [&](const Item& item) { return item.id != NONE && item.enabled && item.action && !item.pointer && (item.area.X >= kRight) == right; };
        for (const Item& item : g.items) if (item.id == g.focus && usable(item)) return;
        const auto first = std::find_if(g.items.begin(), g.items.end(), usable);
        if (first != g.items.end()) g.focus = first->id;
        InvalidateRect(g.window, nullptr, FALSE);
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
        for (const Item& item : g.items) if (item.bar >= 0.0f && item.area.Contains(x, y) && y > item.area.GetBottom() - 23 && !other_button) g.sliding = item.id;
        const bool inside = !g.sliding && kView.Contains(x, y);
        g.moving = inside && g.tracks && move;
        g.painting = inside && !other_button && !g.moving && paint(position, editor::BEGIN);
        g.dragging = inside && !g.painting;
        if (g.sliding) drag_bar(position);
        if (g.painting) refresh();
        if (g.sliding || inside) SetCapture(g.window);
        return g.sliding || inside;
    }

    void release() {
        if (GetCapture() == g.window) ReleaseCapture();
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
        for (const Item& item : g.items) if (item.id != NONE && item.enabled && item.area.Contains(x, y)) id = item.id;
        return id;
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
                InvalidateRect(g.window, nullptr, FALSE);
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
        const net::State state = net::state();
        if (state == net::State::Ready) {
            finish(true);
            return;
        }
        if (state == net::State::Failed) {
            const std::wstring reason = problem(net::reason());
            show_search();
            g.notice = reason;
        }
        const std::wstring text = wide(net::describe());
        if (text == g.last && state != net::State::Failed) return;
        g.last = text;
        refresh();
        // With somebody in the room, the owner only has to press the button.
        const size_t now = net::roster().size();
        const bool ready = now >= 2 && net::sharing().percent >= 100;
        static bool before = false;
        if (g.host && ready && !before) g.focus = BEGIN;
        before = ready;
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
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            case WM_DPICHANGED: {
                const RECT* r = reinterpret_cast<const RECT*>(param);
                SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            case WM_TIMER:
                tick();
                return 0;
            case WM_APP:
                take_picture();
                return 0;
            case WM_MOUSEMOVE: {
                if (g.sliding) { drag_bar(param); return 0; }
                if (g.painting && (wide_param & MK_LBUTTON) == 0) release();
                if (g.painting) {
                    paint(param, editor::MOVE);
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                if (g.dragging) {
                    if (!g.busy) (g.moving ? editor::pan : editor::turn)(float(GET_X_LPARAM(param) - g.mouse.x) / (kView.Width * g.scale), float(GET_Y_LPARAM(param) - g.mouse.y) / (kView.Height * g.scale));
                    g.mouse = { GET_X_LPARAM(param), GET_Y_LPARAM(param) };
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                const int id = item_at(param);
                const bool over = g.screen == Screen::Car && g.tracks && paint(param, editor::HOVER);
                if (over) InvalidateRect(window, nullptr, FALSE);
                SetCursor(LoadCursor(nullptr, id != NONE ? IDC_HAND : IDC_ARROW));
                if (id != g.hover) {
                    g.hover = id;
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
            case WM_SETCURSOR:
                if (LOWORD(param) == HTCLIENT) return TRUE;
                break;
            case WM_LBUTTONDOWN: {
                const int id = item_at(param);
                if (g.edit != Edit::None) end_edit(g.edit != Edit::Address);
                refresh();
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
                if (g.screen != Screen::Car || g.busy) return 0;
                editor::zoom(std::pow(1.15f, float(GET_WHEEL_DELTA_WPARAM(wide_param)) / WHEEL_DELTA));
                InvalidateRect(window, nullptr, FALSE);
                return 0;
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

bool run(const std::filesystem::path& folder, const std::filesystem::path& default_rom, Settings& settings) {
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
    if (!check_rom(settings.rom)) settings.rom = default_rom;
    g.rom_ready = check_rom(settings.rom);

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
    for (MSG message; !g.done && GetMessageW(&message, nullptr, 0, 0) > 0;) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (g.edit == Edit::Name) end_edit(true);
    if (g.work.valid()) g.work.wait();
    editor::close();
    PlaySoundW(nullptr, nullptr, 0);
    save(file, settings);
    if (g.pad != nullptr) SDL_GameControllerClose(g.pad);
    SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    DestroyWindow(g.window);
    if (!net::ready()) net::stop();
    Gdiplus::GdiplusShutdown(token);
    SetThreadDpiAwarenessContext(before);
    return g.play;
}
}

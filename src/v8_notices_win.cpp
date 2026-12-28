#include "v8_notices.h"
#include "v8_i18n.h"
#include "v8_net.h"

#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <atomic>
namespace Gdiplus {
    using std::max;
    using std::min;
}
#include <gdiplus.h>

#include <cstdlib>
#include <vector>

namespace v8::notices {
namespace {
    constexpr ULONGLONG kShownMs = 8000, kPollMs = 100;
    constexpr size_t kMaxLines = 5, kMaxText = 60;
    constexpr DWORD kAmber = 0xffffb547, kWhite = 0xfffff6e8;

    struct Line {
        std::wstring name, text;
        ULONGLONG since;
    };
    std::vector<Line> g_lines;
    size_t g_received = 0;
    int g_trouble = 0;
    std::atomic<bool> g_writing{ false }; // The game asks from another thread
    bool g_started = false, g_changed = false;
    std::wstring g_typed;
    HWND g_window = nullptr;

    std::wstring wide(const std::string& text) {
        std::wstring result(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), result.data(), int(result.size()));
        return result;
    }

    std::wstring label(const wchar_t* es, const wchar_t* en) {
        return get_language() == Language::Spanish ? es : en;
    }

    void add(const net::Message& message) {
        using Kind = net::Message::Kind;
        const std::wstring name = wide(net::player_name(message.player));
        const bool own = message.player == net::local_player();
        Line line{ {}, {}, GetTickCount64() };
        switch (message.kind) {
            case Kind::Text: line.name = name + L": "; line.text = wide(message.text); break;
            case Kind::Left: line.text = name + label(L" salió de la partida", L" left the match"); break;
            case Kind::Lost: line.text = own ? label(L"Perdiste la conexión", L"You lost the connection") : name + label(L" se desconectó. Reintentando…", L" lost the connection. Retrying…"); break;
            case Kind::Suspended: line.text = own ? label(L"La partida siguió sin ti", L"The match went on without you") : name + label(L" está ausente", L" is away"); break;
            case Kind::Back: line.text = own ? label(L"Volviste a la partida", L"You are back in the match") : name + label(L" volvió a la partida", L" is back in the match"); break;
            case Kind::Different: line.text = label(L"La partida ya no es igual en el aparato de ", L"The match is no longer the same for ") + name; break;
            case Kind::Paused: line.text = own ? label(L"Pausaste la partida", L"You paused the match") : name + label(L" pausó la partida", L" paused the match"); break;
        }
        g_lines.push_back(std::move(line));
        if (g_lines.size() > kMaxLines) g_lines.erase(g_lines.begin());
    }

    // One line of text with its box. Returns its height.
    float draw_line(Gdiplus::Graphics& canvas, const std::wstring& name, const std::wstring& text, float x, float y, float size, float limit, DWORD color, bool centered) {
        const Gdiplus::Font font(L"Segoe UI", size, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        format.SetFormatFlags(format.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        Gdiplus::RectF name_size, all_size;
        const std::wstring all = name + text;
        const Gdiplus::RectF space(0, 0, limit, size * 5.0f);
        canvas.MeasureString(name.c_str(), int(name.size()), &font, space, &format, &name_size);
        canvas.MeasureString(all.c_str(), int(all.size()), &font, space, &format, &all_size);
        const float pad = size * 0.55f;
        if (centered) x -= all_size.Width / 2.0f + pad;
        const Gdiplus::RectF box(x, y, all_size.Width + pad * 2.0f, all_size.Height + pad);
        Gdiplus::SolidBrush back{ Gdiplus::Color(0xb314171b) }, brush{ Gdiplus::Color(color) }, amber{ Gdiplus::Color(kAmber) };
        canvas.FillRectangle(&back, box);
        const Gdiplus::RectF inside(x + pad, y + pad / 2.0f, all_size.Width + size, all_size.Height + size);
        canvas.DrawString(all.c_str(), int(all.size()), &font, inside, &format, &brush);
        if (!name.empty()) canvas.DrawString(name.c_str(), int(name.size()), &font, inside, &format, &amber);
        return box.Height;
    }

    void draw(int width, int height, int x, int y) {
        Gdiplus::Bitmap picture(width, height, PixelFormat32bppPARGB);
        Gdiplus::Graphics canvas(&picture);
        canvas.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        canvas.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        const float size = std::clamp(float(height) / 30.0f, 13.0f, 30.0f), left = float(width) * 0.03f, limit = float(width) * 0.42f;
        float top = float(height) * 0.36f;
        for (const Line& line : g_lines) top += draw_line(canvas, line.name, line.text, left, top, size, limit, line.name.empty() ? kAmber : kWhite, false) + size * 0.25f;
        if (g_writing) draw_line(canvas, label(L"Todos: ", L"Everybody: "), g_typed + L"|", left, top, size, limit, kWhite, false);
        if (g_trouble > 0) {
            draw_line(canvas, {}, g_trouble == 3 ? label(L"Poniéndote al día…", L"Catching up…") : g_trouble == 1 ? label(L"Sin conexión con la sala. Reintentando…", L"No connection with the room. Retrying…")
                : label(L"El dueño de la sala está ausente. Esperando…", L"The owner of the room is away. Waiting…"), float(width) / 2.0f, float(height) * 0.47f, size * 1.2f, float(width) * 0.8f, kAmber, true);
        }
        HBITMAP bitmap = nullptr;
        picture.GetHBITMAP(Gdiplus::Color(0), &bitmap);
        const HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
        const HGDIOBJ before = SelectObject(memory, bitmap);
        POINT place{ x, y }, origin{ 0, 0 };
        SIZE extent{ width, height };
        BLENDFUNCTION blend{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(g_window, screen, &place, &extent, memory, &origin, 0, &blend, ULW_ALPHA);
        SelectObject(memory, before);
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        DeleteObject(bitmap);
        // Test: V8_NOTICES_SHOT is the beginning of the name of the files where each change is saved.
        if (const char* path = std::getenv("V8_NOTICES_SHOT")) {
            static int number = 0;
            const CLSID png = { 0x557cf406, 0x1a04, 0x11d3, { 0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e } };
            if (number < 200) picture.Save((wide(path) + std::to_wstring(number++) + L".png").c_str(), &png);
        }
    }
}

void update(void* game_window) {
    static ULONGLONG last = 0;
    static RECT shown{};
    const ULONGLONG now = GetTickCount64();
    if (!net::ready() || (now - last < kPollMs && !g_changed)) return;
    last = now;
    const HWND game = static_cast<HWND>(game_window);
    if (g_window == nullptr) {
        static ULONG_PTR token = 0;
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return;
        WNDCLASSW type{};
        type.lpfnWndProc = DefWindowProcW;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = L"V8Notices";
        RegisterClassW(&type);
        // It belongs to the window of the game, so it goes with it. The mouse and the keyboard go through.
        g_window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"V8Notices", L"", WS_POPUP, 0, 0, 1, 1, game, nullptr, type.hInstance, nullptr);
        if (g_window == nullptr) return;
    }
    if (!g_started) {
        g_started = g_changed = true;
        g_lines.push_back({ {}, label(L"Pulsa T para escribir a los demás", L"Press T to write to the others"), now });
    }
    for (const net::Message& message : net::messages(g_received)) {
        g_received++;
        g_changed = true;
        add(message);
    }
    const size_t count = g_lines.size();
    std::erase_if(g_lines, [&](const Line& line) { return now - line.since > kShownMs; });
    const int trouble = net::trouble();
    if (trouble != g_trouble || count != g_lines.size()) g_changed = true;
    g_trouble = trouble;

    RECT client{};
    GetClientRect(game, &client);
    POINT corner{ 0, 0 };
    ClientToScreen(game, &corner);
    const RECT area{ corner.x, corner.y, corner.x + client.right, corner.y + client.bottom };
    const bool needed = (!g_lines.empty() || g_writing || g_trouble > 0) && client.right > 0 && client.bottom > 0;
    if (needed && (g_changed || !EqualRect(&area, &shown))) {
        draw(client.right, client.bottom, corner.x, corner.y);
        shown = area;
    }
    const bool visible = needed && IsWindowVisible(game) && !IsIconic(game);
    if (visible != (IsWindowVisible(g_window) != FALSE)) ShowWindow(g_window, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
    g_changed = false;
}

bool writing() { return g_writing; }

void write(bool on) {
    g_writing = on && net::ready();
    g_typed.clear();
    g_changed = true;
}

void type(const std::string& utf8) {
    if (!g_writing) return;
    g_typed += wide(utf8);
    if (g_typed.size() > kMaxText) g_typed.resize(kMaxText);
    g_changed = true;
}

void erase() {
    if (!g_typed.empty()) g_typed.pop_back();
    if (!g_typed.empty() && IS_HIGH_SURROGATE(g_typed.back())) g_typed.pop_back();
    g_changed = true;
}

void send() {
    std::string text(size_t(WideCharToMultiByte(CP_UTF8, 0, g_typed.data(), int(g_typed.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, g_typed.data(), int(g_typed.size()), text.data(), int(text.size()), nullptr, nullptr);
    net::say(text);
    write(false);
}
}

// Graphical launcher for SmashHit-VR (Windows and Linux): one SDL3 window that edits the
// launcher::Settings, shows the exact command line it builds, and starts the game beside it.
// The argument logic itself lives in launcher_options.hpp and is unit-tested separately.

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "launcher_options.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace launcher;

namespace {

// --- palette (dark glass, like the game) ---
struct Color { Uint8 r, g, b, a = 255; };
constexpr Color kBg{16, 20, 28};
constexpr Color kPanel{24, 30, 42};
constexpr Color kField{13, 17, 24};
constexpr Color kBorder{62, 76, 98};
constexpr Color kText{226, 233, 242};
constexpr Color kMuted{148, 163, 184};
constexpr Color kAccent{56, 189, 248};
constexpr Color kAccentDark{12, 74, 110};
constexpr Color kGood{74, 222, 128};
constexpr Color kBad{248, 113, 113};
constexpr Color kButton{34, 44, 62};
constexpr Color kButtonHover{45, 58, 80};

constexpr int kWinW = 1020;
constexpr int kWinH = 800;

SDL_Renderer* g_renderer = nullptr;
float g_mouse_x = -1, g_mouse_y = -1;
bool g_clicked = false;  // left button pressed this frame

void set_color(Color c) { SDL_SetRenderDrawColor(g_renderer, c.r, c.g, c.b, c.a); }

void fill_rect(float x, float y, float w, float h, Color c) {
    set_color(c);
    const SDL_FRect r{x, y, w, h};
    SDL_RenderFillRect(g_renderer, &r);
}

void stroke_rect(float x, float y, float w, float h, Color c) {
    set_color(c);
    const SDL_FRect r{x, y, w, h};
    SDL_RenderRect(g_renderer, &r);
}

// SDL's built-in debug font is 8x8; render it scaled for readability (scale 2 = 16px text).
void draw_text(float x, float y, const std::string& text, Color c, float scale = 2.0f) {
    set_color(c);
    SDL_SetRenderScale(g_renderer, scale, scale);
    SDL_RenderDebugText(g_renderer, x / scale, y / scale, text.c_str());
    SDL_SetRenderScale(g_renderer, 1.0f, 1.0f);
}

float text_width(const std::string& text, float scale = 2.0f) {
    return static_cast<float>(text.size()) * SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * scale;
}

// Word-wrap into lines of at most max_chars (the debug font is monospace).
std::vector<std::string> wrap(std::string text, size_t max_chars) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    std::vector<std::string> lines;
    std::string line;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t sp = text.find(' ', pos);
        if (sp == std::string::npos) sp = text.size();
        const std::string word = text.substr(pos, sp - pos);
        if (!line.empty() && line.size() + 1 + word.size() > max_chars) {
            lines.push_back(line);
            line.clear();
        }
        if (word.size() > max_chars) {  // a long path: hard-split
            if (!line.empty()) { lines.push_back(line); line.clear(); }
            for (size_t i = 0; i < word.size(); i += max_chars) lines.push_back(word.substr(i, max_chars));
        } else {
            if (!line.empty()) line += ' ';
            line += word;
        }
        pos = sp + 1;
    }
    if (!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
}

bool hovered(float x, float y, float w, float h) {
    return g_mouse_x >= x && g_mouse_x < x + w && g_mouse_y >= y && g_mouse_y < y + h;
}

bool button(float x, float y, float w, float h, const std::string& label, bool primary = false) {
    const bool hov = hovered(x, y, w, h);
    fill_rect(x, y, w, h, primary ? (hov ? kAccent : kAccentDark) : (hov ? kButtonHover : kButton));
    stroke_rect(x, y, w, h, primary ? kAccent : kBorder);
    const float tw = text_width(label);
    draw_text(x + (w - tw) / 2, y + (h - 16) / 2, label, primary ? Color{255, 255, 255} : kText);
    return hov && g_clicked;
}

// Radio/checkbox row: a small box plus label; returns true when clicked.
bool toggle(float x, float y, const std::string& label, bool on, bool round) {
    const float box = 18;
    const float w = box + 8 + text_width(label);
    const bool hov = hovered(x, y - 2, w, box + 4);
    stroke_rect(x, y, box, box, on ? kAccent : kBorder);
    if (on) fill_rect(x + 4, y + 4, box - 8, box - 8, kAccent);
    (void)round;  // square boxes for both; the filled centre reads as selected either way
    draw_text(x + box + 8, y + 1, label, hov ? Color{255, 255, 255} : kText);
    return hov && g_clicked;
}

struct App {
    Settings settings;
    fs::path dir;             // folder the launcher lives in (game + ini beside it)
    std::string* focused = nullptr;  // text field being edited
    std::string status;       // message under the command preview
    bool status_error = false;
    bool dirty = false;       // settings changed since last save
    bool quit = false;

    fs::path game_path() const {
#ifdef _WIN32
        return dir / "SmashHit-VR.exe";
#else
        return dir / "SmashHit-VR";
#endif
    }
    fs::path ini_path() const { return dir / "smashhit-vr-launcher.ini"; }

    // The APK a field points at: the typed path, or the default name beside the launcher.
    fs::path apk_path(const std::string& field, const char* fallback) const {
        const std::string t = trim(field);
        if (t.empty()) return dir / fallback;
        fs::path p = fs::path(std::u8string(t.begin(), t.end()));
        return p.is_absolute() ? p : dir / p;
    }

    void save() {
        std::ofstream out(ini_path(), std::ios::binary | std::ios::trunc);
        if (out) out << serialize(settings);
        dirty = false;
    }
    void load() {
        std::ifstream in(ini_path(), std::ios::binary);
        if (!in) return;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        settings = deserialize(text);
    }
};

App g_app;

// SDL file dialog callback: writes the chosen path into the field it was opened for.
void dialog_callback(void* userdata, const char* const* filelist, int /*filter*/) {
    auto* field = static_cast<std::string*>(userdata);
    if (filelist && filelist[0]) {
        *field = filelist[0];
        g_app.dirty = true;
    }
}

void browse(std::string* field, SDL_Window* window) {
    static const SDL_DialogFileFilter kFilters[] = {{"Android package (APK)", "apk"}, {"All files", "*"}};
    SDL_ShowOpenFileDialog(dialog_callback, field, window, kFilters, 2,
                           g_app.dir.string().c_str(), false);
}

// Editable text field. Click to focus; typing/backspace handled in the event loop.
void text_field(float x, float y, float w, std::string& value, const std::string& placeholder) {
    const float h = 34;
    const bool focused = g_app.focused == &value;
    fill_rect(x, y, w, h, kField);
    stroke_rect(x, y, w, h, focused ? kAccent : kBorder);
    if (hovered(x, y, w, h) && g_clicked) g_app.focused = &value;
    // Show the tail of long paths, so the file name stays visible.
    const size_t max_chars = static_cast<size_t>((w - 16) / 16);
    std::string shown = value;
    if (shown.size() > max_chars) shown = "..." + shown.substr(shown.size() - (max_chars - 3));
    if (value.empty()) draw_text(x + 8, y + 9, placeholder, kMuted);
    else draw_text(x + 8, y + 9, shown, kText);
    if (focused && (SDL_GetTicks() / 530) % 2 == 0)
        fill_rect(x + 8 + text_width(shown) + 2, y + 7, 2, 20, kAccent);
}

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

#ifdef _WIN32
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}
#endif

// Start the game detached, in the launcher's folder. Returns an error message, empty on success.
std::string launch_game(const std::vector<std::string>& args) {
    const fs::path game = g_app.game_path();
#ifdef _WIN32
    const std::string cmd = command_line(utf8(game), args);
    std::wstring wcmd = widen(cmd);
    const std::wstring wdir = widen(utf8(g_app.dir));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, wcmd.data(), nullptr, nullptr, FALSE, 0, nullptr, wdir.c_str(), &si, &pi))
        return "Could not start " + utf8(game.filename()) + " (Windows error " +
               std::to_string(GetLastError()) + ").";
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
#else
    std::vector<std::string> all{utf8(game)};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (std::string& a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) return "Could not start the game (fork failed).";
    if (pid == 0) {
        // Detach so the game outlives the launcher and does not become a zombie.
        if (fork() == 0) {
            if (chdir(g_app.dir.c_str()) != 0) _exit(127);
            execv(argv[0], argv.data());
            _exit(127);
        }
        _exit(0);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    return {};
#endif
}

// Validate everything Play needs, then launch. Sets g_app.status either way.
void play() {
    const Command cmd = build_command(g_app.settings);
    if (!cmd.error.empty()) {
        g_app.status = cmd.error;
        g_app.status_error = true;
        return;
    }
    std::error_code ec;
    if (!fs::exists(g_app.game_path(), ec)) {
        g_app.status = "Game not found: " + utf8(g_app.game_path()) +
                       " — put the launcher beside the game.";
        g_app.status_error = true;
        return;
    }
    const Settings& s = g_app.settings;
    const fs::path vr = g_app.apk_path(s.apk_vr, "game_vr.apk");
    const fs::path android = g_app.apk_path(s.apk_android, "game_android.apk");
    // append layers the Android build over the VR build, vr reads only the VR build,
    // overwrite replaces the VR build's content with the Android/mod one (both files read).
    if (!fs::exists(vr, ec)) {
        g_app.status = "VR build not found: " + utf8(vr) + " — pick it above or copy it beside the launcher.";
        g_app.status_error = true;
        return;
    }
    if (s.launch_mode != LaunchMode::kVr && !fs::exists(android, ec)) {
        g_app.status = "Android build not found: " + utf8(android) +
                       " — pick it above, or use the VR-only launch mode.";
        g_app.status_error = true;
        return;
    }
    g_app.save();
    const std::string err = launch_game(cmd.args);
    g_app.status = err.empty() ? "Game started. You can close the launcher or change options and play again." : err;
    g_app.status_error = !err.empty();
}

void section_label(float x, float y, const std::string& label) {
    draw_text(x, y, label, kAccent);
}

void draw_ui(SDL_Window* window) {
    Settings& s = g_app.settings;
    fill_rect(0, 0, kWinW, kWinH, kBg);
    fill_rect(0, 0, kWinW, 56, kPanel);
    draw_text(28, 14, "SmashHit-VR Launcher", kText, 3.0f);
    draw_text(kWinW - 28 - text_width("Windows + Linux"), 20, "Windows + Linux", kMuted);

    float y = 72;
    // --- game files ---
    auto apk_row = [&](const char* label, std::string& field, const char* fallback) {
        section_label(28, y, label);
        const fs::path p = g_app.apk_path(field, fallback);
        std::error_code ec;
        const bool found = fs::exists(p, ec);
        const std::string state = found ? "found" : "NOT FOUND";
        draw_text(kWinW - 28 - text_width(state), y, state, found ? kGood : kBad);
        y += 22;
        text_field(28, y, 824, field, std::string(fallback) + "  (beside the launcher)");
        if (button(864, y, 128, 34, "Browse")) browse(&field, window);
        y += 48;
    };
    apk_row("Gear VR build (game_vr.apk)", s.apk_vr, "game_vr.apk");
    apk_row("Android / mod build (game_android.apk)", s.apk_android, "game_android.apk");

    // --- launch mode ---
    y += 6;
    section_label(28, y, "Launch mode");
    y += 24;
    struct ModeChoice { LaunchMode mode; const char* label; const char* hint; float x; };
    const ModeChoice modes[] = {
        {LaunchMode::kAppend, "Append", "Android content over\nVR build (recommended)", 28},
        {LaunchMode::kVr, "VR only", "Gear VR build alone", 372},
        {LaunchMode::kOverwrite, "Overwrite", "Mod replaces\nthe VR build", 680},
    };
    for (const ModeChoice& m : modes) {
        if (toggle(m.x, y, m.label, s.launch_mode == m.mode, true)) {
            s.launch_mode = m.mode;
            g_app.dirty = true;
        }
        float hy = y + 22;
        for (const std::string& line : wrap(std::string(m.hint), 26)) {
            draw_text(m.x + 26, hy, line, kMuted, 1.5f);
            hy += 16;
        }
    }
    y += 72;

    // --- render mode + start ---
    section_label(28, y, "Render mode");
    section_label(430, y, "Start at");
    y += 24;
    if (toggle(28, y, "VR headset", s.render_mode == RenderMode::kVr, true)) {
        s.render_mode = RenderMode::kVr; g_app.dirty = true;
    }
    if (toggle(210, y, "Desktop", s.render_mode == RenderMode::kDesktop, true)) {
        s.render_mode = RenderMode::kDesktop; g_app.dirty = true;
    }
    if (toggle(430, y, "Menu", s.start_mode == StartMode::kMenu, true)) {
        s.start_mode = StartMode::kMenu; g_app.dirty = true;
    }
    if (toggle(540, y, "Checkpoint", s.start_mode == StartMode::kCheckpoint, true)) {
        s.start_mode = StartMode::kCheckpoint; g_app.dirty = true;
    }
    if (toggle(740, y, "Room", s.start_mode == StartMode::kRoom, true)) {
        s.start_mode = StartMode::kRoom; g_app.dirty = true;
    }
    if (s.start_mode != StartMode::kMenu) text_field(852, y - 8, 110, s.start_number, "number");
    y += 48;

    // --- gameplay row ---
    section_label(28, y, "Game mode");
    section_label(300, y, "Balls");
    section_label(540, y, "FOV (desktop)");
    section_label(812, y, "Size");
    y += 22;
    static const char* kGamemodes[] = {"0 Training", "1 Classic", "2 Mayhem", "3 Zen"};
    if (button(28, y, 220, 34, kGamemodes[s.gamemode])) {
        s.gamemode = (s.gamemode + 1) % 4;
        g_app.dirty = true;
    }
    text_field(300, y, 180, s.balls, "default");
    text_field(540, y, 180, s.pov, "90");
    text_field(812, y, 180, s.size, "1280x720");
    y += 46;
    draw_text(28, y + 4, "Size presets:", kMuted, 1.5f);
    static const char* kSizes[] = {"1280x720", "1600x900", "1920x1080", "2560x1440"};
    float sx = 190;
    for (const char* size : kSizes) {
        const float w = text_width(size) + 24;
        if (button(sx, y, w, 30, size)) {
            s.size = size;
            g_app.dirty = true;
        }
        sx += w + 10;
    }
    y += 46;

    // --- checkboxes ---
    struct Check { const char* label; bool* value; float x; };
    const Check checks[] = {
        {"Unlock all checkpoints", &s.unlock, 28},
        {"Force bosses", &s.force_bosses, 430},
        {"Mute", &s.mute, 660},
        {"Hide HUD", &s.no_hud, 780},
    };
    for (const Check& c : checks) {
        if (toggle(c.x, y, c.label, *c.value, false)) {
            *c.value = !*c.value;
            g_app.dirty = true;
        }
    }
    y += 44;

    // --- command preview ---
    section_label(28, y, "Command");
    y += 22;
    const Command cmd = build_command(s);
    fill_rect(28, y, kWinW - 56, 76, kField);
    stroke_rect(28, y, kWinW - 56, 76, cmd.error.empty() ? kBorder : kBad);
    const std::string preview = cmd.error.empty()
        ? command_line(utf8(g_app.game_path().filename()), cmd.args)
        : cmd.error;
    const auto lines = wrap(preview, 58);
    for (size_t i = 0; i < lines.size() && i < 4; ++i)
        draw_text(40, y + 8 + static_cast<float>(i) * 18, lines[i],
                  cmd.error.empty() ? kText : kBad, 1.5f);
    y += 88;

    if (!g_app.status.empty()) {
        const auto status_lines = wrap(g_app.status, 58);
        for (size_t i = 0; i < status_lines.size() && i < 2; ++i)
            draw_text(28, y + static_cast<float>(i) * 18, status_lines[i],
                      g_app.status_error ? kBad : kGood, 1.5f);
    }

    if (button(kWinW - 28 - 220, kWinH - 76, 220, 52, "Play", true)) play();
    if (button(28, kWinH - 76, 140, 52, "Quit")) g_app.quit = true;
}

}  // namespace

int main(int argc, char* argv[]) {
    const char* base = SDL_GetBasePath();
    g_app.dir = base ? fs::path(base) : fs::current_path();
    g_app.load();

    std::string screenshot_path;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) screenshot_path = argv[++i];
    }
    const bool autoplay = std::getenv("SH_LAUNCHER_AUTOPLAY") != nullptr;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("SmashHit-VR Launcher", kWinW, kWinH, 0);
    if (!window) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        return 1;
    }
    g_renderer = SDL_CreateRenderer(window, nullptr);
    if (!g_renderer) {
        SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
        return 1;
    }
    SDL_StartTextInput(window);

    bool first_frame = true;
    while (!g_app.quit) {
        g_clicked = false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                    g_app.quit = true;
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    g_mouse_x = event.motion.x;
                    g_mouse_y = event.motion.y;
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    g_mouse_x = event.button.x;
                    g_mouse_y = event.button.y;
                    if (event.button.button == SDL_BUTTON_LEFT) g_clicked = true;
                    break;
                case SDL_EVENT_TEXT_INPUT:
                    if (g_app.focused) {
                        *g_app.focused += event.text.text;
                        g_app.dirty = true;
                    }
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_BACKSPACE && g_app.focused && !g_app.focused->empty()) {
                        // Drop one UTF-8 code point, not one byte.
                        std::string& v = *g_app.focused;
                        size_t n = v.size() - 1;
                        while (n > 0 && (static_cast<unsigned char>(v[n]) & 0xC0) == 0x80) --n;
                        v.resize(n);
                        g_app.dirty = true;
                    } else if (event.key.key == SDLK_ESCAPE) {
                        g_app.focused = nullptr;
                    } else if (event.key.key == SDLK_RETURN && g_app.focused) {
                        g_app.focused = nullptr;
                    }
                    break;
                default:
                    break;
            }
        }

        draw_ui(window);
        SDL_RenderPresent(g_renderer);

        if (first_frame && autoplay) {
            play();
            std::fprintf(stderr, "autoplay: %s\n", g_app.status.c_str());
            g_app.quit = true;
        }
        if (first_frame && !screenshot_path.empty()) {
            SDL_Surface* shot = SDL_RenderReadPixels(g_renderer, nullptr);
            if (shot) {
                SDL_SaveBMP(shot, screenshot_path.c_str());
                SDL_DestroySurface(shot);
            }
            g_app.quit = true;
        }
        first_frame = false;
        if (g_app.dirty) g_app.save();
        SDL_Delay(16);
    }

    if (g_app.dirty) g_app.save();
    SDL_DestroyRenderer(g_renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

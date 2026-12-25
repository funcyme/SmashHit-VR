// Launcher settings -> SmashHit-VR command line. Pure logic (no GUI, no OS calls) so the
// argument building and validation can be unit-tested on any platform (tests/test_launcher_options.cpp).
// The option names mirror tools/play/main.cpp's parser; keep the two in sync.

#pragma once

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace launcher {

enum class LaunchMode { kAppend, kVr, kOverwrite };
enum class RenderMode { kVr, kDesktop };
enum class StartMode { kMenu, kCheckpoint, kRoom };

// Everything the launcher window edits. Optional numbers stay as text so an empty field means
// "leave the game's default alone" and invalid text can be reported instead of silently coerced.
struct Settings {
    std::string apk_vr;       // empty = game_vr.apk beside the game
    std::string apk_android;  // empty = game_android.apk beside the game
    LaunchMode launch_mode = LaunchMode::kAppend;
    RenderMode render_mode = RenderMode::kVr;
    StartMode start_mode = StartMode::kMenu;
    std::string start_number;  // checkpoint or room number, per start_mode
    int gamemode = 1;          // 0 training, 1 classic, 2 mayhem, 3 zen
    std::string balls;         // empty = default (25, or the checkpoint record)
    std::string pov;           // empty = default (90); desktop only
    std::string size = "1280x720";
    bool unlock = false;
    bool mute = false;
    bool no_hud = false;
    bool force_bosses = false;
};

inline std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// A whole number in [lo, hi], nothing else in the text.
inline std::optional<int> parse_int(const std::string& text, int lo, int hi) {
    const std::string t = trim(text);
    if (t.empty()) return std::nullopt;
    char* end = nullptr;
    const long v = std::strtol(t.c_str(), &end, 10);
    if (end == t.c_str() || *end != '\0' || v < lo || v > hi) return std::nullopt;
    return static_cast<int>(v);
}

inline std::optional<float> parse_float(const std::string& text, float lo, float hi) {
    const std::string t = trim(text);
    if (t.empty()) return std::nullopt;
    char* end = nullptr;
    const float v = std::strtof(t.c_str(), &end);
    if (end == t.c_str() || *end != '\0' || !(v > lo && v < hi)) return std::nullopt;
    return v;
}

// "1280x720" with both sides at least 64 (the game's own --size rule).
inline bool valid_size(const std::string& text) {
    const std::string t = trim(text);
    const size_t x = t.find('x');
    if (x == std::string::npos) return false;
    const auto w = parse_int(t.substr(0, x), 64, 16384);
    const auto h = parse_int(t.substr(x + 1), 64, 16384);
    return w.has_value() && h.has_value();
}

struct Command {
    std::vector<std::string> args;  // arguments only, without the program name
    std::string error;              // non-empty: why the settings cannot launch
};

// Settings -> game arguments. Defaults the game would pick anyway are left out, so the preview
// shows only what actually changes (classic gamemode, 1280x720 and empty optional fields add nothing).
inline Command build_command(const Settings& s) {
    Command c;
    auto fail = [&](const std::string& why) {
        c.error = why;
        c.args.clear();
        return c;
    };

    c.args.push_back("--launch-mode");
    c.args.push_back(s.launch_mode == LaunchMode::kAppend    ? "append"
                     : s.launch_mode == LaunchMode::kVr      ? "vr"
                                                             : "overwrite");
    if (!trim(s.apk_vr).empty()) {
        c.args.push_back("--apk-vr");
        c.args.push_back(trim(s.apk_vr));
    }
    // In vr launch mode the Android build is not read at all, so its path is not passed either.
    if (s.launch_mode != LaunchMode::kVr && !trim(s.apk_android).empty()) {
        c.args.push_back("--apk-android");
        c.args.push_back(trim(s.apk_android));
    }

    c.args.push_back("--render-mode");
    c.args.push_back(s.render_mode == RenderMode::kVr ? "vr" : "desktop");

    if (s.start_mode != StartMode::kMenu) {
        const bool checkpoint = s.start_mode == StartMode::kCheckpoint;
        const auto n = parse_int(s.start_number, 0, 100000);
        if (!n) return fail(std::string("Enter a valid ") + (checkpoint ? "checkpoint" : "room") +
                            " number (0 or more), or start in the menu.");
        c.args.push_back(checkpoint ? "--checkpoint" : "--room");
        c.args.push_back(std::to_string(*n));
    }

    if (s.gamemode < 0 || s.gamemode > 3) return fail("Game mode must be training, classic, mayhem or zen.");
    if (s.gamemode != 1) {
        c.args.push_back("--gamemode");
        c.args.push_back(std::to_string(s.gamemode));
    }

    if (!trim(s.balls).empty()) {
        const auto balls = parse_int(s.balls, 1, 1000000);
        if (!balls) return fail("Starting balls must be a whole number of 1 or more, or left empty.");
        c.args.push_back("--balls");
        c.args.push_back(std::to_string(*balls));
    }

    // --pov is desktop-only in the game; in VR it would be ignored, so it is not passed there.
    if (s.render_mode == RenderMode::kDesktop && !trim(s.pov).empty()) {
        const auto pov = parse_float(s.pov, 1.0f, 179.0f);
        if (!pov) return fail("Field of view must be a number between 2 and 178 degrees, or left empty.");
        c.args.push_back("--pov");
        c.args.push_back(trim(s.pov));
    }

    if (!trim(s.size).empty() && trim(s.size) != "1280x720") {
        if (!valid_size(s.size)) return fail("Window size must look like 1280x720 (both sides at least 64).");
        c.args.push_back("--size");
        c.args.push_back(trim(s.size));
    }

    if (s.unlock) c.args.push_back("--unlock");
    if (s.force_bosses) c.args.push_back("--force-bosses");
    if (s.mute) c.args.push_back("--mute");
    if (s.no_hud) c.args.push_back("--no-hud");
    return c;
}

// One argument as it has to appear on a Windows command line (quoted when it contains spaces or quotes).
inline std::string quote_arg(const std::string& arg) {
    if (!arg.empty() && arg.find_first_of(" \t\"") == std::string::npos) return arg;
    std::string out = "\"";
    size_t backslashes = 0;
    for (const char ch : arg) {
        if (ch == '\\') {
            ++backslashes;
            out += ch;
        } else if (ch == '"') {
            out.append(backslashes, '\\');  // double the run before the quote, then escape the quote
            out += "\\\"";
            backslashes = 0;
        } else {
            out += ch;
            backslashes = 0;
        }
    }
    out.append(backslashes, '\\');  // a trailing run would escape the closing quote
    out += '"';
    return out;
}

inline std::string command_line(const std::string& program, const std::vector<std::string>& args) {
    std::string out = quote_arg(program);
    for (const std::string& a : args) out += " " + quote_arg(a);
    return out;
}

// --- Settings file: plain key=value lines (smashhit-vr-launcher.ini beside the launcher). ---

inline std::string serialize(const Settings& s) {
    std::string out = "# SmashHit-VR launcher settings\n";
    auto line = [&](const char* key, const std::string& value) { out += key + ("=" + value + "\n"); };
    line("apk_vr", s.apk_vr);
    line("apk_android", s.apk_android);
    line("launch_mode", s.launch_mode == LaunchMode::kAppend ? "append" : s.launch_mode == LaunchMode::kVr ? "vr" : "overwrite");
    line("render_mode", s.render_mode == RenderMode::kVr ? "vr" : "desktop");
    line("start_mode", s.start_mode == StartMode::kMenu ? "menu" : s.start_mode == StartMode::kCheckpoint ? "checkpoint" : "room");
    line("start_number", s.start_number);
    line("gamemode", std::to_string(s.gamemode));
    line("balls", s.balls);
    line("pov", s.pov);
    line("size", s.size);
    line("unlock", s.unlock ? "1" : "0");
    line("mute", s.mute ? "1" : "0");
    line("no_hud", s.no_hud ? "1" : "0");
    line("force_bosses", s.force_bosses ? "1" : "0");
    return out;
}

// Unknown keys and malformed lines are ignored; missing keys keep their defaults.
inline Settings deserialize(const std::string& text) {
    Settings s;
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string raw = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? text.size() : nl + 1;
        const std::string row = trim(raw);
        if (row.empty() || row[0] == '#' || row[0] == ';') continue;
        const size_t eq = row.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(row.substr(0, eq));
        const std::string value = trim(row.substr(eq + 1));
        if (key == "apk_vr") s.apk_vr = value;
        else if (key == "apk_android") s.apk_android = value;
        else if (key == "launch_mode")
            s.launch_mode = value == "vr" ? LaunchMode::kVr : value == "overwrite" ? LaunchMode::kOverwrite : LaunchMode::kAppend;
        else if (key == "render_mode") s.render_mode = value == "desktop" ? RenderMode::kDesktop : RenderMode::kVr;
        else if (key == "start_mode")
            s.start_mode = value == "checkpoint" ? StartMode::kCheckpoint : value == "room" ? StartMode::kRoom : StartMode::kMenu;
        else if (key == "start_number") s.start_number = value;
        else if (key == "gamemode") {
            if (const auto v = parse_int(value, 0, 3)) s.gamemode = *v;
        } else if (key == "balls") s.balls = value;
        else if (key == "pov") s.pov = value;
        else if (key == "size") s.size = value;
        else if (key == "unlock") s.unlock = value == "1";
        else if (key == "mute") s.mute = value == "1";
        else if (key == "no_hud") s.no_hud = value == "1";
        else if (key == "force_bosses") s.force_bosses = value == "1";
    }
    return s;
}

}  // namespace launcher

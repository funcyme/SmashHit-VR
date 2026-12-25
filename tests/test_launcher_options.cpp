// The launcher's settings -> command line logic (tools/launcher/launcher_options.hpp):
// the presets a player picks in the window, validation, quoting and the settings round trip.

#include "launcher/launcher_options.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) ++g_failures;
}

bool has(const std::vector<std::string>& args, const std::string& a) {
    for (const std::string& x : args)
        if (x == a) return true;
    return false;
}

// "--room" immediately followed by "12".
bool has_pair(const std::vector<std::string>& args, const std::string& a, const std::string& b) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == a && args[i + 1] == b) return true;
    return false;
}

}  // namespace

int main() {
    using namespace launcher;

    {  // VR + room: the headset preset (menu is not clickable without controllers).
        Settings s;
        s.launch_mode = LaunchMode::kVr;
        s.apk_android = "game_android.apk";  // must not be passed in vr launch mode
        s.render_mode = RenderMode::kVr;
        s.start_mode = StartMode::kRoom;
        s.start_number = "12";
        const Command c = build_command(s);
        check(c.error.empty(), "vr+room builds");
        check(has_pair(c.args, "--launch-mode", "vr") && has_pair(c.args, "--render-mode", "vr"), "vr+room modes");
        check(has_pair(c.args, "--room", "12"), "vr+room room number");
        check(!has(c.args, "--apk-android"), "vr+room drops the android apk");
        check(!has(c.args, "--gamemode") && !has(c.args, "--size") && !has(c.args, "--balls"),
              "vr+room leaves defaults out");
    }

    {  // Desktop window + menu + append: the vanilla preset.
        Settings s;
        s.apk_vr = "C:\\Games\\Smash Hit\\game_vr.apk";
        s.apk_android = "game_android.apk";
        s.render_mode = RenderMode::kDesktop;
        s.pov = "60";
        s.size = "1920x1080";
        const Command c = build_command(s);
        check(c.error.empty(), "desktop+menu+append builds");
        check(has_pair(c.args, "--launch-mode", "append") && has_pair(c.args, "--render-mode", "desktop"),
              "desktop+menu+append modes");
        check(has_pair(c.args, "--apk-vr", s.apk_vr) && has_pair(c.args, "--apk-android", "game_android.apk"),
              "desktop+menu+append apk paths");
        check(!has(c.args, "--room") && !has(c.args, "--checkpoint"), "desktop+menu starts in the menu");
        check(has_pair(c.args, "--pov", "60") && has_pair(c.args, "--size", "1920x1080"), "desktop pov and size");
        check(command_line("SmashHit-VR.exe", c.args).find("\"C:\\Games\\Smash Hit\\game_vr.apk\"") !=
                  std::string::npos,
              "paths with spaces are quoted in the preview");
    }

    {  // Overwrite mod + checkpoint + unlock: the custom-levels preset.
        Settings s;
        s.launch_mode = LaunchMode::kOverwrite;
        s.start_mode = StartMode::kCheckpoint;
        s.start_number = "84";
        s.unlock = true;
        s.gamemode = 2;
        s.balls = "50";
        s.force_bosses = true;
        s.mute = true;
        s.no_hud = true;
        s.pov = "60";  // VR render: must not be passed
        const Command c = build_command(s);
        check(c.error.empty(), "overwrite+checkpoint+unlock builds");
        check(has_pair(c.args, "--launch-mode", "overwrite") && has_pair(c.args, "--checkpoint", "84"),
              "overwrite checkpoint start");
        check(has(c.args, "--unlock") && has(c.args, "--force-bosses") && has(c.args, "--mute") &&
                  has(c.args, "--no-hud"),
              "overwrite checkboxes");
        check(has_pair(c.args, "--gamemode", "2") && has_pair(c.args, "--balls", "50"), "overwrite mode and balls");
        check(!has(c.args, "--pov"), "pov is not passed in vr render mode");
    }

    {  // Validation: bad numbers are reported, never coerced.
        Settings s;
        s.start_mode = StartMode::kRoom;
        s.start_number = "abc";
        check(!build_command(s).error.empty(), "room number must be a number");
        s.start_number = "-1";
        check(!build_command(s).error.empty(), "room number must not be negative");
        s.start_number = "";
        check(!build_command(s).error.empty(), "room number is required for a room start");
        s.start_mode = StartMode::kMenu;
        s.balls = "0";
        check(!build_command(s).error.empty(), "balls must be at least 1");
        s.balls = "many";
        check(!build_command(s).error.empty(), "balls must be a number");
        s.balls = "";
        s.render_mode = RenderMode::kDesktop;
        s.pov = "200";
        check(!build_command(s).error.empty(), "pov must stay under 179");
        s.pov = "";
        s.size = "big";
        check(!build_command(s).error.empty(), "size must look like WxH");
        s.size = "32x32";
        check(!build_command(s).error.empty(), "size sides must be at least 64");
        s.size = "1280x720";
        check(build_command(s).error.empty(), "valid settings build again");
    }

    {  // Quoting edge cases.
        check(quote_arg("plain") == "plain", "plain argument stays bare");
        check(quote_arg("") == "\"\"", "empty argument is quoted");
        check(quote_arg("a b") == "\"a b\"", "spaces are quoted");
        check(quote_arg("C:\\a b\\") == "\"C:\\a b\\\\\"", "trailing backslash is doubled");
    }

    {  // Settings file round trip, and tolerance for junk.
        Settings s;
        s.apk_vr = "D:\\apk\\game_vr.apk";
        s.launch_mode = LaunchMode::kOverwrite;
        s.render_mode = RenderMode::kDesktop;
        s.start_mode = StartMode::kCheckpoint;
        s.start_number = "112";
        s.gamemode = 3;
        s.balls = "99";
        s.unlock = true;
        const Settings back = deserialize(serialize(s));
        check(back.apk_vr == s.apk_vr && back.launch_mode == s.launch_mode && back.render_mode == s.render_mode &&
                  back.start_mode == s.start_mode && back.start_number == s.start_number &&
                  back.gamemode == s.gamemode && back.balls == s.balls && back.unlock == s.unlock,
              "settings survive a save/load round trip");
        const Settings junk = deserialize("nonsense\n=orphan\ngamemode=9\nunlock=yes\n# comment\n");
        check(junk.gamemode == 1 && !junk.unlock && junk.launch_mode == LaunchMode::kAppend,
              "junk in the settings file falls back to defaults");
    }

    std::printf(g_failures ? "%d FAILURES\n" : "all ok\n", g_failures);
    return g_failures ? 1 : 0;
}

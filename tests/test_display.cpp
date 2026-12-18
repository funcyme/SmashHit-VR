// The game's Display (game/display): the field of view -- the original's wide/narrow target, and the
// sh_play --pov override of it.

#include <cmath>
#include <cstdio>

#include "core/rand48.hpp"
#include "game/display.hpp"

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) ++g_failures;
}

bool near(float a, float b) { return std::abs(a - b) < 1e-4f; }

sh::game::DisplayInput input() {
    sh::game::DisplayInput in;
    in.game_state = 3;
    in.level_camera = {0, 1, 0};
    return in;
}

}  // namespace

int main() {
    sh::Rand48 rng;
    sh::game::Display display(rng);
    display.set_geometry(1280, 720);

    display.update(input());
    check(near(display.fov_target, 90.0f) && near(display.main_view.fov, 90.0f), "wide field of view by default: 90");
    check(near(display.main_view.projection.m[0], 1.0f), "90 degrees across: horizontal focal length 1");

    display.wide_fov = false;
    display.update(input());
    check(near(display.fov_target, 60.0f) && near(display.main_view.fov, 60.0f), "narrow field of view: 60");

    sh::game::DisplayInput pov = input();
    pov.pov = 120.0f;
    display.update(pov);
    check(near(display.fov_target, 120.0f) && near(display.main_view.fov, 120.0f), "--pov overrides the target");
    const float tan60 = std::tan(120.0f * 3.1415927f / 360.0f);
    check(near(display.main_view.projection.m[0], 1.0f / tan60), "--pov 120: horizontal focal length 1/tan(60)");

    display.update(input());
    check(near(display.main_view.fov, 60.0f), "no --pov: back to the wide/narrow target");

    std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}

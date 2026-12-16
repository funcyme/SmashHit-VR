// mgBodyDecal: the obstacle script's draw() records world-space sprites for the decal pass.
// Synthetic scripts only; no game data.

#include "script/level_script.hpp"

#include "core/rand48.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-64s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

struct Harness {
    sh::Rand48 rng{0};
    sh::script::ScriptLevel level;
    sh::phys::World world;
    sh::phys::RigidBody body{world};
    sh::script::ObstacleState state;
    std::string chunk;

    Harness() { body.set_transform({1, 2, 3}, {0, 0, 0, 1}); }

    auto reader() {
        return [this](const std::string& path) -> std::optional<std::string> {
            if (path == "test") return chunk;
            return std::string();
        };
    }

    // The draw() under test: one good decal (on the body) and one with a null body.
    void use_boss_draw() {
        chunk = "function draw()\n  mgBodyDecal(" + std::to_string(level.handles.add(&body)) +
                ", 17, 2.5, 2.5, 0, 0, 0.8, 0, 0, 0)\n  mgBodyDecal(0, 6, 1, 1, 0, 0, 0, 0, 0, 0)\nend\n";
    }
};

void test_body_decal() {
    Harness h;
    h.use_boss_draw();
    sh::script::ScriptObstacle ob;
    ob.id = &ob;
    ob.state = &h.state;
    sh::script::LevelScript script(h.rng, {}, false, 0, &h.level, ob);
    if (!script.load("test", h.reader(), false)) check(false, "script loads");
    script.draw();
    check(h.state.decals.size() == 1, "draw records one decal (null body ignored)");
    if (h.state.decals.empty()) return;
    const sh::script::BodyDecal& d = h.state.decals.front();
    check(d.cell == 17, "decal cell kept");
    check(near(d.size[0], 2.5f) && near(d.size[1], 2.5f), "decal size kept");
    check(near(d.pos.x, 1.0f) && near(d.pos.y, 2.0f) && near(d.pos.z, 3.8f), "decal at body * local");
    check(near(d.rot.x, 0.0f) && near(d.rot.y, 0.0f) && near(d.rot.z, 0.0f) && near(d.rot.w, 1.0f),
          "decal orientation follows the body");
}

void test_body_decal_rotated() {
    Harness h;
    h.body.set_transform({0, 0, 0}, sh::phys::axis_angle({0, 0, 1}, 1.5707964f));
    h.use_boss_draw();
    sh::script::ScriptObstacle ob;
    ob.id = &ob;
    ob.state = &h.state;
    sh::script::LevelScript script(h.rng, {}, false, 0, &h.level, ob);
    if (!script.load("test", h.reader(), false)) check(false, "rotated script loads");
    script.draw();
    check(h.state.decals.size() == 1, "rotated body records one decal");
    if (h.state.decals.empty()) return;
    // Local (0, 0, 0.8) is on the rotation axis: position unchanged.
    const sh::script::BodyDecal& d = h.state.decals.front();
    check(near(d.pos.x, 0.0f) && near(d.pos.y, 0.0f) && near(d.pos.z, 0.8f), "decal position rotates with the body");
}

void test_no_draw_no_decals() {
    Harness h;
    h.chunk = "function tick() end\n";
    sh::script::ScriptObstacle ob;
    ob.id = &ob;
    ob.state = &h.state;
    sh::script::LevelScript script(h.rng, {}, false, 0, &h.level, ob);
    auto read = [&h](const std::string& path) -> std::optional<std::string> {
        if (path == "test") return h.chunk;
        return std::string();
    };
    if (!script.load("test", read, false)) check(false, "script without draw loads");
    script.draw();
    check(h.state.decals.empty(), "no draw() means no decals");
}

}  // namespace

int main() {
    test_body_decal();
    test_body_decal_rotated();
    test_no_draw_no_decals();
    if (g_failures) std::printf("%d FAILED\n", g_failures);
    return g_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

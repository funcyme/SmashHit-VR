# SmashHit-VR Launcher

A small graphical launcher for Windows and Linux: pick the game files and options in a window instead of
remembering command-line flags, see the exact command that will run, and press **Play**.

It is a single SDL3 executable (`SmashHit-VR-Launcher.exe` on Windows, `SmashHit-VR-Launcher`
on Linux) that sits beside the game and starts it with the chosen options:

- **Game files** — your Gear VR build (`game_vr.apk`) and Android build (`game_android.apk`),
  with a Browse button and a found / NOT FOUND indicator for each.
- **Launch mode** — append (recommended), VR build only, or overwrite for mods.
- **Render mode** — VR headset or desktop window.
- **Start at** — the menu, or skip it and start at a checkpoint or room number (handy without
  VR controllers, where the menu cannot be clicked in the headset).
- **Gameplay** — game mode, starting balls, field of view (desktop), window size, and checkboxes
  for unlocking all checkpoints, forcing boss rooms, muting sound and hiding the HUD.
- **Command preview** — the exact command line, updated live; invalid input (for example a
  missing room number) is explained there and blocks Play with a clear message instead of
  starting the game into an error.

Settings are remembered in `smashhit-vr-launcher.ini` beside the launcher.

## Building

The launcher builds with the rest of the project on Windows and Linux (target `sh_launcher`):

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target sh_launcher
```

The argument-building logic lives in `launcher_options.hpp`, separate from the window code, and
is covered by `tests/test_launcher_options.cpp` (`ctest -R launcher_options`) on every platform.

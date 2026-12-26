# Put Out Those Embers

An SKSE plugin for Skyrim SE/AE. The embers of burnt places no longer burn forever: stay away for 3 days, and you come back to find them cold and dark.

Download: [Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/205283)

- No ESP, no scripts, no edits to the world.
- Covers the burnt wood and rubble of Helgen, the Hall of the Vigilant and other ruins, and the fire craters of Solstheim with the burning logs, branches and debris around them.
- The glow, the flames, the smoke and the sound of the craters go. The charred wood and the rocks stay.
- Each place has its own count, which starts when you leave. Embers never go out in front of you, and a place that has gone cold stays cold.
- Burnt wood in lit fireplaces and campfires keeps burning, and heart stones keep their glow.
- Works on the copies the game makes of its own models, found by model path, so embers placed by other mods are covered too, including the craters swapped by Put Out The Fires.
- Crater sounds and thin smoke are the only objects it disables, and they are written into saves as enabled, so nothing should stay off if the mod is removed.
- An optional key switches everything around you between burning and cold, for screenshots.

Tested on Skyrim 1.5.97.

Requires [SKSE](https://skse.silverlock.org/) and [Address Library](https://www.nexusmods.com/skyrimspecialedition/mods/32444).

Settings: `Data\SKSE\Plugins\PutOutThoseEmbers.ini`. Log: `Documents\My Games\Skyrim Special Edition\SKSE\PutOutThoseEmbers.log`.

## Building

Requirements:
- Visual Studio 2022 with the C++ tools and a Windows SDK
- CMake
- vcpkg

```
git clone --recurse-submodules https://github.com/avgvs/Put-Out-Those-Embers.git
cd Put-Out-Those-Embers
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build build --config Release
```

CMake applies `patches/commonlibsse-ng-skyrim-1.7.patch` to the CommonLibSSE-NG submodule on configure, which adds support for Skyrim 1.7.99+.

The plugin is `build\Release\PutOutThoseEmbers.dll`. It installs to `Data\SKSE\Plugins\`, together with `PutOutThoseEmbers.ini`.

## Credits

A.V.G.V.S (author), Claude (code), CommonLibSSE NG and spdlog (MIT). License: MIT.

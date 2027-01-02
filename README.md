# No Loading Screens

![No Loading Screens](header.png)

An F4SE plugin that removes Fallout 4's loading screens. No fade to black, no loading menu, no spinning models. Areas behind nearby doors load while you walk up to them, so going through a door is usually just a short hitch.

**[Nexus Mods page](https://www.nexusmods.com/fallout4/mods/113662)** · **[GitHub releases](https://github.com/DevelopmentStatus/F4NoLoadingScreens/releases)**

## What it does

- Hides every loading screen: doors, fast travel, loading a save and starting a new game. The last picture of the game stays on screen until the load is done.
- Skips the fade to black when you use a door.
- Loads the areas behind the nearest doors in the background as you get close.
- If an area isn't ready when you use its door, keeps the game running for up to 3 seconds while it loads.
- Shortens several fixed waits in the game's loading code.

## Download

Pick the file for your game version. With the wrong one, the mod stays off and changes nothing.

| Fallout 4 | [F4SE](https://f4se.silverlock.org/) | File |
|---|---|---|
| 1.11.240 | 0.7.9 | `F4NoLoadingScreens-0.9.2-for-1.11.240.zip` ([Nexus](https://www.nexusmods.com/fallout4/mods/113662?tab=files) or [GitHub](https://github.com/DevelopmentStatus/F4NoLoadingScreens/releases/tag/v0.9.2)) |
| 1.10.163 | 0.6.23 | `F4NoLoadingScreens-0.9.2-for-1.10.163.zip` ([Nexus](https://www.nexusmods.com/fallout4/mods/113662?tab=files) or [GitHub](https://github.com/DevelopmentStatus/F4NoLoadingScreens/releases/tag/v0.9.2)) |

Install with your mod manager, or copy the `F4SE` folder from the zip into `Fallout 4\Data`. Start the game through F4SE. There is no ESP or ESL, and nothing is stored in your saves, so you can remove the mod at any time.

## Settings

Every feature has a switch in `Data\F4SE\Plugins\F4NoLoadingScreens.ini`. Changes apply the next time you start the game.

| Problem | Try |
|---|---|
| Crashes near doors | `bPreloadDoors=0` and `iHoldDoorMs=0` |
| Falling through the ground, or big holes after going outside | `bQuickExit=0` |
| Quests, settlements or scripted mods misbehave after doors | `iDoorScriptMs=-1` |
| Textures stay blurry | `bSkipTextureWait=0` |

The log is `Documents\My Games\Fallout4\F4SE\F4NoLoadingScreens.log`.

## Compatibility

- **[Addictol](https://github.com/Dear-Modding-FO4/Addictol):** version 0.9.2 and newer load alongside it with its default settings. With 0.9.1, set `bPostLoadUpdate = false` and `bLoadQueueWait = false` in `Addictol.toml`.
- If another mod has changed the same game code in a way this one doesn't know, it turns itself off and tells you.

## Known limits

- Fast travel and loading a save show a frozen picture until the load is done. The game can't load ahead, because it doesn't know where you will go.
- Running straight to a door can still cause a wait.
- Elevators and doors into a different world space don't load ahead.
- Objects and sharp textures can appear just after you arrive.
- Not tested with other mods that change loading screens or loading speed, such as High FPS Physics Fix.

## Building

Needs Visual Studio 2022 and CMake.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

| Game version | Plugin |
|---|---|
| 1.11.240 | `build\Release\F4NoLoadingScreens.dll` |
| 1.10.163 | `build\1.10.163\Release\F4NoLoadingScreens.dll` |

[PLAN.md](PLAN.md) explains how the mod works, how to run the offline checks and what was measured.

Made with Opus 5.6.

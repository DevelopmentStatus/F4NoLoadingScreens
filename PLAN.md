# F4NoLoadingScreens: plan

F4SE plugin (C++ DLL) for Fallout 4 **1.11.240**, F4SE **0.7.9**. A second build supports **1.10.163**, F4SE **0.6.23** (section 6).
Goal: no loading menu, no fade to black, no spinner. Gameplay continues straight through.

Status: Phase 1 plugin runs in game. First log read: one save load and one door.
Phase 2 is built and passes its offline checks. Phase 2 has run in game: one save load and three doors, every loading frame was replaced (`logs/phase2-run1.log`).

## 1. Scope: every transition

Decision: **everything is covered, even where the result looks rough.** No loading menu, spinner or
load-related black fade anywhere. Where the game has to stop and load, the last picture stays on screen.

| Transition | What you will see |
|---|---|
| Door, destination preloaded | Short hitch while the area attaches (length unmeasured) |
| Door, not preloaded | Picture freezes, then you are inside |
| Elevators / transition cells | Unchanged, the engine already does this without a menu |
| Fast travel, scripted moves | Picture freezes, then cuts to the destination |
| Loading a save in game, or after death | Picture freezes, then cuts to the save |
| Loading a save from the main menu | Full-size picture captured when that save was made, then play resumes from it. Older saves: main menu freezes |
| New game | Main menu freezes, then cuts to the intro |
| Game start-up | Last picture from the previous session, once the renderer and plugin are up. Anything earlier can't be covered by a plugin |

The limit that remains: the game doesn't simulate during a blocking load, so you can't move while the picture
is frozen. Preloading (Phase 3) shortens this for doors. The engine keeps only one exterior grid, so
fast travel and save loads will keep their full load time.

## 2. Findings in the decomp (addresses are 1.10.163)

### Door sequence
1. `TESObjectDOOR::HandleOpenFinish` `14033d320`: unless a "no load menu" flag is set, calls
   `SendUIMessage::StartLoadingScreenFade` `1412b96c0` with a `NormalDoorFadeCallback`.
   **The teleport runs from that callback.** Blocking the fade without running the callback breaks doors.
2. `TESObjectDOOR::HandlePlayerTeleport` `14033cd30`: fills `PLAYER_TARGET_LOC`, copying
   `DoorTeleportData.cFlags & 2` to `bPreventLoadMenu`.
3. `PlayerCharacter::HandlePositionPlayerRequest` `140e9ac60`: does the move.
   Calls `TES::ShowLoadingMenu`, `PositionPlayer` `140ebc6c0`, then `TES::HideLoadingMenu`.
4. `TES::LoadInterior` `1400f7d50` / `TES::LeaveInterior` `1400f8250`: detach, load, attach.

`TESObjectDOOR::AutoDoorCallback` `14033dfc0` also starts the fade, so it needs the same treatment.

### The engine already has a quiet path
- In step 3, if the current or target cell is a *transition cell*, or `bPreventLoadMenu` is set and the
  target is an **interior**, global `1458d08c0` is set and `ShowLoadingMenu` opens no menu.
- For **exterior** targets the engine clears `bPreventLoadMenu` on purpose. That direction needs our own hook.
- With `bPreventLoadMenu` still set, the engine also skips `LoadAllQueuedPriorities` and `HideLoadingMenu`.
  Skipping the wait could mean visible pop-in.
- The decomp names the transition-cell test `bIsInterior`. That name looks wrong: it tests form flag `0x10`,
  which another file calls `IsTransitionCell`.

### UI
- `TES::ShowLoadingMenu` `1400fb180`: shows the loading menu, sends an instant black fader, and calls
  `JobListManager::SetLoading(true)` (inferred from its counterpart). The last one is engine state, not UI.
- `JobListManager::ServingThread::DisplayLoadingScreen` `140cbfe30`: draws the menu while the main thread loads.
- `TES::HideLoadingMenu` `1400fb360`: hides the menu and starts the fade-in, **and** finishes terrain loads,
  clears loading flags and sends `LoadingStatusChanged`. So neither Show nor Hide can simply be stubbed out.
- `FaderMenu` is shared with the scope menu and Papyrus `Game.FadeOutGame`. Don't disable it globally.

### One function draws every blocking load
- While the main thread loads, the serving thread loops in `DisplayLoadingScreen` and calls
  `LoadingMenu::Render` `141297be0`. It is that function's only caller. Render clears to black and draws the menus.
- Replacing `Render` with "draw the saved last frame" covers every load that goes through this loop,
  while the loading menu and its state handling still exist invisibly. That is safer than blocking the menu.
- `HideLoadingMenu` has a parameter, `aForceCloseFader`, that closes the black fader at once instead of fading in.
  Forcing it to true removes the fade after a load using the engine's own code. The branch is skipped after
  a full reset, so that case needs checking.
- Save loads end through `BGSSaveLoadManager::EndLoadGame` `140cf2330`, and quitting to the menu through
  `Main::PerformGameReset` `140d3b800`. Both call `HideLoadingMenu`, so both are covered by the same hooks.
- `Render` also has a mode (`145adbe0f`) that draws the live world during a load. `Main::OnIdle` uses it when the
  player outruns loading. It is risky while an area is being torn down, so it is not the basis of this plan.

### Native preloader, off by default
- `PlayerCharacter::PreloadLinkedAreas` `140ebe2a0`, called from `PlayerCharacter::Update`, queues background loads
  for doors within `fTeleportPreloadDistance` (4096).
- Gated by `bPreloadLinkedAreas:General`, default **false**. Your INIs do not set it.
- Interiors kept: `uInterior Cell Buffer:General`, default **3**.
- From an interior it preloads the exterior grid with `TES::PreloadWorld` `1400fc0d0`.
- It takes doors in map order, not nearest first. If a door leads to a different worldspace than the loaded one,
  it frees a buffered cell on that pass instead of preloading the exterior.

### Where the remaining stall comes from
`IOManager::LoadQueuedPriority` `141ca3a10` loops on the main thread with `Sleep(1)` or `Sleep(50)` until
the queue is empty. Preloading should shrink this; attach work and texture purges remain.

## 3. Getting to 1.11.240

The decomp is for 1.10.163, so its addresses can't be used directly. These were found in the 1.11.240 exe by following
setting names, shared globals and calls, then compared with the decomp source:

| Function | 1.10.163 | 1.11.240 |
|---|---|---|
| `PlayerCharacter::HandlePositionPlayerRequest` | `140e9ac60` | `140d56330` |
| `PlayerCharacter::PositionPlayer` | `140ebc6c0` | `140d79f90` |
| `TES::LoadInterior` | `1400f7d50` | `1402d06f0` |
| `TES::LeaveInterior` | `1400f8250` | `1402d0e00` |
| `TES::ShowLoadingMenu` | `1400fb180` | `1402d41d0` |
| `TES::HideLoadingMenu` | `1400fb360` | `1402d43b0` |
| `IOManager::LoadQueuedPriority` | `141ca3a10` | `1417af820` |
| `LoadingMenu::Render` | `141297be0` | `141067780` |
| `SendUIMessage::StartLoadingScreenFade` | `1412b96c0` | `141083160` |
| `TESObjectDOOR::HandleOpenFinish` | `14033d320` | `14046b090` |
| `TESObjectDOOR::AutoDoorCallback` | `14033dfc0` | `14046bf80` |
| `TESObjectDOOR::HandlePlayerTeleport` | `14033cd30` | `14046aa10` |
| `BGSSaveLoadManager::EndLoadGame` | `140cf2330` | `140c00ab0` |
| `PlayerCharacter::PreloadLinkedAreas` (not hooked yet) | `140ebe2a0` | `140d7bfa0` |

`tools/gen_signatures.py` turns these into `src/Signatures.h`.

- The plugin declares the small part of the F4SE 0.7.9 interface it needs; it doesn't link F4SE.
- Hooks use the addresses above, and each one's byte signature is checked at startup. If any fails to match,
  the plugin logs it and disables itself without changing anything.
- Address Library / CommonLibF4 support for 1.11.240 could not be confirmed, so the plan doesn't depend on them.
- Build tools present: Visual Studio 2022, CMake, Git.

## 4. Phases

**Phase 0: INI experiment, no code.** In `Fallout4Custom.ini`:
```ini
[General]
bPreloadLinkedAreas=1
uInterior Cell Buffer=6
fNormalDoorFadeSecs=0
fAutoDoorFadeSecs=0
[Interface]
fFadeToBlackFadeSeconds=0
fMinSecondsForLoadFadeIn=0
```
Shows whether the preloader is stable and how much time it saves. The loading menu will still appear.

**Phase 1: logging plugin.** Find the remaining functions, hook them without changing behaviour, and log
transition type, preload state and milliseconds per stage.
*Done when:* logs match the sequence above for doors in both directions, elevators and fast travel.

Build and offline check:
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\test_framehold.exe
.\build\Release\test_hooks.exe "A:\SteamLibrary\steamapps\common\Fallout 4\Fallout4.exe" .\build\Release\F4NoLoadingScreens.dll
```
(The offline check overwrites the log below, so copy a log you want to keep first.)

Test route in game: load a save, walk through a load door in and back out, go through the same door again,
use an elevator, fast travel near and far, quicksave and quickload, quit to the menu.
Log: `Documents\My Games\Fallout4\F4SE\F4NoLoadingScreens.log`

**Phase 1 results, run 1** (`logs/phase1-run1.log`): all 13 hooks installed, game exited normally.

| | Save from main menu | Door, exterior to interior, not preloaded |
|---|---|---|
| Fade out before the load | none | 470 ms |
| Loading screen up | 7921 ms | 1997 ms |
| Frames drawn by `LoadingMenu::Render` | 471 (about 60 fps) | 119 (about 60 fps) |

Where the door's 2015 ms went: `LoadInterior` 137, low-priority queue 823, second queue wait 50,
**then about 950 between that wait and `HideLoadingMenu`**, hide 32.

- The ~950 ms is not file loading through `LoadQueuedPriority`, so preloading alone may not remove it. Main suspect:
  `Main::ForceUpdateTextures` (`140c54910`), which loops until texture streaming catches up. Not measured yet.
- Automatic doors fade first, and the fade's callback then opens the door and teleports. For flagged doors the engine
  runs that same callback directly with no fade, so Phase 2 can do the same.
- Gameplay loads run on job threads, not the main thread as written above. The serving thread draws meanwhile.

Not covered yet: interior to exterior, repeat visit, elevator, fast travel, quickload, quit to menu.

**Phase 2: no loading screens, everywhere.** Built, not yet run in game:
1. **Doors:** `StartLoadingScreenFade` called from a door function runs its callback at once, with no fade.
2. **During any load:** `Present` (`141818550` in 1.11.240, the one place every frame is shown) keeps a GPU copy of the
   last gameplay frame and shows it while the game's loading flag is set. This replaces the earlier idea of hooking
   `LoadingMenu::Render`: it also hides the fader and anything else drawn during a load.
   Frames from pausing menus (Pip-Boy, pause menu) are not saved, so fast travel freezes on the world, not the map.
3. **After any load:** `HideLoadingMenu` closes the black fader instead of fading in. The fader's hide message is also
   queued just before, because the engine ignores `aForceCloseFader` after a full reset and when going to the main menu.

Left alone: loads where a script asked to stay faded (`aSkipAutoFadeUp`) and `Game.FadeOutGame`.
Also timed now: `ForceUpdateTextures` and four other steps after file loading, to explain the ~950 ms.

To check in game: stray black frames, loading-menu sounds, the HUD save/load icon, cursor and input after each load.

*Done when:* doors both ways, fast travel, quickload, death reload, main-menu load, new game and quit to menu
all run with no black frame, menu or spinner, and input works after each.

**Phase 2 results, run 1** (`logs/phase2-run1.log`; game on an NVMe SSD):

| Door | Total | File queue wait | `ForceUpdateTextures` |
|---|---|---|---|
| #1 interior to exterior | 10.9 s | 8.3 s | 1.6 s |
| #2 exterior to interior | 2.6 s | 1.5 s | 0.5 s |
| #3 interior to exterior | 31.5 s | 30.3 s | 0.5 s |

- `LoadQueuedPriority` handles finished files for `iPostProcessMillisecondsLoadingQueuedPriority:BackgroundLoad` (20 ms), then
  sleeps 50 ms while more files are queued than finished. Suspect for the long waits, not proven.
- No baseline without the plugin for an exit, so it is not ruled out that the plugin causes the 30 s.
- `HandlePositionPlayerRequest` calls `ForceDegradeAllTextures` before some moves and `ForceUpdateTextures` after.
- Interior 0005E62F was state 0 on re-entry 4 s after leaving, despite a 3-cell buffer. Cause unknown.
- The native preloader evicts buffered interiors that no nearby door leads to, and all of them when no door is near.
  So it works against keeping visited cells; Phase 3 needs its own keep/preload rules.
- Exterior was state 4 (not 0) before door #3 and it still waited 30 s, so keeping cells is not enough alone.

**Phase 2 results, run 2** (`logs/phase2-run2.log`, interior buffer 6, `iPostProcessMillisecondsLoadingQueuedPriority=200`):
one door in, 7.5 s: 2.3 s file queue, **4.6 s `ForceUpdateTextures`**, and about 500 ms between it and `HideLoadingMenu`.
Every door so far has that same 500 ms; cause unknown, now timed. The INI setting showed no gain.

**Phase 3: predictive streaming and shorter waits.** Built, works in game.
Each part has a switch in `F4NoLoadingScreens.ini`.
- `bSkipTextureWait`: `ForceUpdateTextures` does nothing. Textures sharpen during play.
- `bFastLoadLoop`: the 50 ms sleep in `LoadQueuedPriority` becomes 1 ms. While the held picture is up, it is shown 4 times
  a second instead of 60. The loading loop holds the renderer lock through `Present` and its VSync wait, and anything
  else that needs the renderer has to wait for that lock.
- `bPreloadDoors`: replaces `PreloadLinkedAreas`. Every 250 ms it takes the 1 to 3 nearest load doors within
  `fTeleportPreloadDistance` and queues the nearest interior that isn't ready. From an interior, it preloads the
  exterior behind the nearest door if that is in the same worldspace. It never evicts anything itself.
- `iHoldDoorMs`: if an interior isn't ready, the teleport waits up to 3 s while the game keeps running.
- Keeping visited interiors is the game's own `uInterior Cell Buffer`. The log lists it before and after each move.
- Waits over 0.5 s log what is still queued once a second, to explain the 30 s exit.

Not covered: preloading for fast travel, interiors reached by elevators, holding the door when going outside.
*Done when:* walking up to a door and through it gives no more than a short hitch, both ways, with no crashes.

**Phase 3 results, run 1** (`logs/phase3-run1.log`, no crashes, "much faster, feels good"):
in 0.53 to 0.58 s (was 2.6 to 7.5 s); out 1.0 to 1.2 s when preloaded (was 11 to 31 s), 2.7 to 3.3 s when not.
- 500 ms of every door is the script engine: `GameVM` gets the "finished moving the player" event and runs nothing but
  scripts for `fPostLoadUpdateTimeMS:Papyrus` = 500 ms, even with nothing to do.
- About 450 ms of every preloaded exit is `LeaveInterior` waiting for priority 4 work.
- The first exit after loading a save inside was not preloaded: the game has no worldspace then and our check refused it.

**Phase 3b: quick doors.** Built, works in game.
- `iDoorScriptMs=10`: script time for doors only. Loading a save and fast travel keep the game's value.
- `bQuickExit`: when every cell outside is loaded, wait for priority 2 (what the game uses for a loaded interior), not 4.
  Risk: ground or collision missing for a moment. The log shows what is still queued after 50 ms, by priority.
- Exteriors are preloaded when there is no current worldspace, and the door waits for them too (`iHoldDoorMs`).

**Phase 3b results** (`logs/phase3b-run2.log`, 5 doors): in 61 to 85 ms, out 432 and 615 ms. What is left of an exit is
`LeaveInterior` waiting for 40 to 50 priority 0 tasks, one finishing every 10 to 20 ms. Scripted moves still take 500 ms.

**Release:** `release/` has the zip, the Nexus description and the page fields.

**New game crash, fixed in 0.9.1.** Two dumps (exe+1DACBBA, exe+1AF82D3): the loading screen thread
(`AdvanceMenus`, called at 0xBD75C1) and the script period after a load (`RunScripts` 0x10EA410, through F4SE) were inside the
same Scaleform movie, and both threads faulted. The unmodified game has the same gap. Likely trigger on this setup:
HideYourHUD loads a swf into HUDMenu from OnQuestInit. `MenuGuard.h`: the loading thread skips menu work while scripts run.

**0.9.1 results** (`logs/release-run1.log`, 25 minutes, 42 moves and 4 save loads, no crash, Hide Your HUD active):
in 30 to 82 ms (one 314), out 0.39 to 1.13 s, fast travel 1.4 to 5.4 s, between worldspaces 0.9 and 3.9 s, saves 1.8 to 4.3 s.
The guard was never bypassed (no "NOT GUARDED"). A new game was started after the fix and played on (character 99BCB632),
with no new crash dump, but its log is gone and the number of new game starts is unknown.

**Phase 4: better pictures for the long loads.**
- On each save, store a full-size picture next to the save, keyed to its name. Show it when that save is loaded.
- Store the last frame on exit and show it at the next start-up, as early as the plugin can draw.
- Optional, off by default: short blend from the frozen picture to the new scene instead of a hard cut.

*Done when:* loading a new save from the main menu goes picture -> gameplay with no loading screen between.

**Phase 5: hardening.** INI toggle per transition type, companions, power armor, combat, autosave on door use,
DLC worldspaces, a long session for memory growth, and ReShade (installed here) on and off.

Scripted fades (`Game.FadeOutGame`, used by quests to hide scene changes) and the scope fade are not loading
screens. They stay vanilla by default, with an INI switch to remove the scripted ones too.

## 5. Main risks

| Risk | Handling |
|---|---|
| Loading state skipped, causing stuck input or broken AI | Replace only the drawing; never stub Show/Hide |
| Frozen picture looks like a crash on long loads | Accepted. Loads can still be told apart in the log |
| Drawing from the serving thread conflicts with the renderer or ReShade | Use the same Begin/End path the original Render runs inside |
| Crash or pop-in from preloading | Phase 0 tests it before any code depends on it |
| Hitch still noticeable | Measure in Phase 1; hold the door in Phase 3 |
| Falling through an unloaded floor | Keep the engine's wait for collision and high-priority loads |
| Game update breaks the plugin | Signature check and self-disable |
| Save damage | Back up `Documents\My Games\Fallout4\Saves` first; test on a copy |

## 6. The 1.10.163 build

Same source and behaviour. What differs is in `src/Addresses_1_10_163.h` and `src/Signatures_1_10_163.h`; CMake builds it to
`build/1.10.163/Release/`. Addresses come from the decomp and were checked against the code of the running game.

- `IOManager` fields are 0x80 lower than in 1.11.240, and the handle lookup takes its arguments in the other order.
- `ForceUpdateTextures` starts with a RIP-relative call, so `Hook::Install` adjusts the address when it moves it.
- F4SE 0.6.23 calls `F4SEPlugin_Query`; it doesn't read `F4SEPlugin_Version`.
- The seven `AfterLoad_*` timing hooks are left out. They only wrote to the log.
- Steam encrypts this exe's code on disk. For the signatures and the offline check, start the game and run
  `python tools/read_running_text.py <text.bin>`. Don't commit that file.

```powershell
.\build\Release\test_hooks_1_10_163.exe "A:\SteamLibrary\steamapps\common\Fallout 4\Fallout4.exe" .\build\1.10.163\Release\F4NoLoadingScreens.dll <text.bin>
```

**Tested:** the offline check passes and all 20 hooks install. Doors, fast travel, loading a save and starting a new game all work in play.

`logs/1.10.163-play-run1.log` (6 minutes, 5 doors, 1 fast travel, 1 save load): in 0.45 and 0.10 s, out 3.3 s right after loading
the save, then 0.70 and 0.72 s, fast travel 2.6 s, save 2.0 s. Every loading frame was covered. The new game is not in that log.

## 7. Addictol (0.9.2)

Addictol 1.9.0 loads before us (F4SE goes by file name) and changes code we check, so 0.9.1 turned itself off in both versions.

| Addictol setting | What it changes | What we do |
|---|---|---|
| `bLoadQueueWait` (on) | The 50 ms load sleep becomes 1 ms, as we do | Accept 50 or 1 |
| `bPostLoadUpdate` (on) | Hooks `RunScripts` to stop early when scripts are idle | Put our hook in front and call theirs, so `MenuGuard` covers their loop |
| `bSaveLoadTiming` (off) | Hooks `EndLoadGame` | Leave out our hook, it only writes to the log |
| `bRefExtended` (off, 1.11.240 only) | Handle masks across the exe, and reference counts go from 10 bits to 8 | Leave out `AfterLoad_DAA3E0`, and `Release` reads the mask from the game |

Only `RunScripts` may be shared. Any other change to a function that matters still turns the plugin off.
If we load first, Addictol sees our changes and skips its first two by itself.

`test_hooks` makes these changes to the mapped exe and runs the plugin's own startup on it.

**Tested in game** with Addictol 1.9.0 on its default settings (`logs/1.10.163-addictol-run1.log`, `logs/1.11.240-addictol-run1.log`):
all hooks installed and `RunScripts` shared in both versions. One save load each, 4 and 5 doors: in 32 to 47 ms, out 0.46 to 1.13 s.
Scripts stopped after 3 to 4 ms at most doors instead of using their 10. Every loading frame was covered.
Not in those logs: fast travel, a new game, and Addictol's two optional settings.

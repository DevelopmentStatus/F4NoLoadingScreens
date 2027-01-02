// F4NoLoadingScreens: no fades around loads, the last game frame stays on screen while the game loads (phase 2),
// and loads are shorter: no texture wait, no long sleeps, areas behind doors loaded ahead (phase 3).
// These hooks change something: StartLoadingScreenFade, HideLoadingMenu, Present, ForceUpdateTextures,
// PreloadLinkedAreas and HandlePositionPlayerRequest. The rest only write timings to the log.

#include "F4SE.h"
#include "FadeCallback.h"
#include "FrameHold.h"
#include "Game.h"
#include "Hook.h"
#include "Log.h"
#include "MenuGuard.h"
#include "Preload.h"

#include <Windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace
{
    struct Settings
    {
        bool skipTextureWait = true;
        bool fastLoadLoop = true;
        bool preloadDoors = true;
        int  holdDoorMs = 3000;
        bool quickExit = true;
        int  doorScriptMs = 10;
    } g_settings;

    // ---- Game data, the same in every supported version (the rest is in Addresses.h) ------
    constexpr std::size_t   kUI_MenuMode = 0x1E0;          // number of open menus that pause the game
    constexpr std::size_t   kRenderWindow_SwapChain = 0x18;
    constexpr std::uint8_t  kScriptTimeLoadCode[] = { 0xF3, 0x0F, 0x10, 0x0D };
    constexpr int           kMessage_Hide = 3;

    // PlayerCharacter::kQueuedTargetLoc (PLAYER_TARGET_LOC)
    constexpr std::size_t kPlayer_Target = 0x8E8;
    constexpr std::size_t kTarget_World = 0x00;
    constexpr std::size_t kTarget_Interior = 0x08;
    constexpr std::size_t kTarget_Location = 0x18;
    constexpr std::size_t kTarget_Arrival = 0x38;
    constexpr std::size_t kTarget_Marker = 0x4C;
    constexpr std::size_t kTarget_PreventLoadMenu = 0x56;
    constexpr std::size_t kTarget_SkyTransition = 0x57;
    constexpr std::size_t kTarget_Valid = 0x58;

    struct CellText
    {
        char text[96];
        explicit CellText(const void* cell)
        {
            if (!cell) {
                std::snprintf(text, sizeof(text), "none");
                return;
            }
            const bool interior = Read<std::uint16_t>(cell, kCell_Flags) & 1;
            const bool transition = Read<std::uint32_t>(cell, kForm_Flags) & 0x10;
            std::snprintf(text, sizeof(text), "%s %08X state=%u%s", interior ? "interior" : "exterior", FormID(cell),
                Read<std::uint8_t>(cell, kCell_State), transition ? " transition-cell" : "");
        }
    };

    // ---- Nested timing ------------------------------------------------------------------
    thread_local int t_depth = 0;
    thread_local const char* t_fadeSource = "other";  // which door function is running
    thread_local bool        t_isDoor = false;

    struct DoorScope
    {
        explicit DoorScope(const char* source) : _source(t_fadeSource), _isDoor(t_isDoor)
        {
            t_fadeSource = source;
            t_isDoor = true;
        }
        ~DoorScope()
        {
            t_fadeSource = _source;
            t_isDoor = _isDoor;
        }
        DoorScope(const DoorScope&) = delete;
        DoorScope& operator=(const DoorScope&) = delete;

        const char* _source;
        bool        _isDoor;
    };

    class Stage
    {
    public:
        // Logs "> name" now and "< name  N ms" when destroyed.
        explicit Stage(const char* name, const char* detail = "") : _name(name), _start(Log::Now())
        {
            Log::Line("%*s> %s %s", t_depth * 2, "", name, detail);
            ++t_depth;
        }
        ~Stage()
        {
            --t_depth;
            Log::Line("%*s< %s  %.1f ms", t_depth * 2, "", _name, Log::Now() - _start);
        }
        Stage(const Stage&) = delete;
        Stage& operator=(const Stage&) = delete;

    private:
        const char* _name;
        double      _start;
    };

    // ---- Loading screen visibility (drawn from another thread) --------------------------
    std::atomic<std::uint32_t> g_screenFrames{ 0 };
    std::atomic<double>        g_shownAt{ 0.0 };

    // ---- Holding the last frame ---------------------------------------------------------
    // True while ShowLoadingMenu runs: it opens the menu and the black fader before the game's own flag is set.
    std::atomic<bool>          g_loadStarting{ false };
    std::atomic<std::uint32_t> g_heldFrames{ 0 };
    std::atomic<std::uint32_t> g_skippedFrames{ 0 };  // not shown again, the held picture was already up
    std::atomic<std::uint32_t> g_missedFrames{ 0 };  // should have been held, but there was no usable saved frame
    std::atomic<double>        g_capturedAt{ 0.0 };

    // ---- Hooks --------------------------------------------------------------------------
    bool (*o_HandlePositionPlayerRequest)(void*);
    void (*o_PositionPlayer)(void*, const float*, const float*, void*, bool);
    void (*o_LoadInterior)(void*, void*, const float*);
    void (*o_LeaveInterior)(void*, const float*);
    void (*o_ShowLoadingMenu)(void*, void*, bool, bool);
    void (*o_HideLoadingMenu)(void*, void*, bool, float, bool);
    void (*o_LoadQueuedPriority)(void*, int);
    void (*o_LoadingMenuRender)();
    void (*o_StartLoadingScreenFade)(bool, float, void*, float);
    void (*o_DoorHandleOpenFinish)(void*, void*, void*);
    void (*o_DoorAutoDoorCallback)(void*, std::uint32_t, bool);
    void (*o_DoorHandlePlayerTeleport)(void*, std::uint32_t*);
    void (*o_EndLoadGame)(void*);
    void (*o_Present)(bool*);
    void (*o_ForceUpdateTextures)();
    void (*o_PreloadLinkedAreas)(void*);
    bool (*o_UpdateQueue)(void*);
    void (*o_RunScripts)(void*, float);
    void (*o_ProcessMenuMessages)(void*);
    void (*o_AdvanceMenus)(void*);

    // Called once per frame. Does nothing unless a move is queued.
    MenuGuard             g_menuGuard;
    std::atomic<unsigned> g_menuTurnsSkipped{ 0 };

    void h_RunScripts(void* vm, float ms)
    {
        g_menuTurnsSkipped = 0;
        const double start = Log::Now();
        const bool   guarded = g_menuGuard.Scripts([&] { o_RunScripts(vm, ms); });
        Log::Line("%*s- scripts ran %.1f ms, %u menu updates skipped%s", t_depth * 2, "", Log::Now() - start,
            g_menuTurnsSkipped.load(), guarded ? "" : ", NOT GUARDED");
    }
    void h_ProcessMenuMessages(void* ui)
    {
        if (_ReturnAddress() != reinterpret_cast<void*>(g_base + kLoadingLoop_ProcessMenuMessages))
            o_ProcessMenuMessages(ui);
        else if (!g_menuGuard.LoadingThread([&] { o_ProcessMenuMessages(ui); }))
            ++g_menuTurnsSkipped;
    }
    void h_AdvanceMenus(void* ui)
    {
        if (_ReturnAddress() != reinterpret_cast<void*>(g_base + kLoadingLoop_AdvanceMenus))
            o_AdvanceMenus(ui);
        else if (!g_menuGuard.LoadingThread([&] { o_AdvanceMenus(ui); }))
            ++g_menuTurnsSkipped;
    }

    // For one trip through a door: shorter script time, and how much loading to wait for.
    thread_local int t_maxPriority = 99;
    class QuickDoor
    {
    public:
        QuickDoor(bool isDoor, bool outsideReady)
        {
            auto* time = reinterpret_cast<float*>(g_base + kSetting_fPostLoadUpdateTimeMS);
            _old = *time;
            _changed = isDoor && g_settings.doorScriptMs >= 0 && _old > static_cast<float>(g_settings.doorScriptMs);
            if (_changed)
                *time = static_cast<float>(g_settings.doorScriptMs);
            // What the game waits for when it enters an interior that is already loaded. The rest finishes during play.
            if (isDoor && outsideReady && g_settings.quickExit)
                t_maxPriority = 2;
        }
        ~QuickDoor()
        {
            if (_changed)
                *reinterpret_cast<float*>(g_base + kSetting_fPostLoadUpdateTimeMS) = _old;
            t_maxPriority = 99;
        }
        QuickDoor(const QuickDoor&) = delete;
        QuickDoor& operator=(const QuickDoor&) = delete;

    private:
        float _old;
        bool  _changed;
    };

    bool h_HandlePositionPlayerRequest(void* player)
    {
        static double   lastTick = 0.0;
        static unsigned count = 0;
        static unsigned justFinished = 0;

        const double tick = Log::Now();
        if (lastTick > 0.0 && (justFinished || tick - lastTick > 100.0)) {
            if (justFinished)
                Log::Line("FRAME GAP %.1f ms, includes transition #%u", tick - lastTick, justFinished);
            else
                Log::Line("FRAME GAP %.1f ms", tick - lastTick);
        }
        lastTick = tick;
        justFinished = 0;

        const auto* target = static_cast<const std::uint8_t*>(player) + kPlayer_Target;
        if (!Read<bool>(target, kTarget_Valid))
            return o_HandlePositionPlayerRequest(player);

        const auto* interior = Read<const void*>(target, kTarget_Interior);
        const auto* world = Read<const void*>(target, kTarget_World);
        const auto  arrival = Read<std::uintptr_t>(target, kTarget_Arrival);
        const bool  marker = Read<std::uint32_t>(target, kTarget_Marker) != Global<std::uint32_t>(kNullHandle);
        const char* kind = marker ? "FAST TRAVEL" : arrival == g_base + kDoorArrivalCallback ? "DOOR" : "SCRIPTED/OTHER";

        // Going somewhere that is still loading: let the game run until it is ready, but not for too long.
        static double heldSince = 0.0;
        const bool    isDoor = !marker && arrival == g_base + kDoorArrivalCallback;
        const auto*   location = reinterpret_cast<const float*>(target + kTarget_Location);
        const auto    ready = [&] { return interior ? Preload::IsReady(interior) : world && Preload::IsReady(world, location); };
        const bool    canHold = interior ? !(Read<std::uint32_t>(interior, kForm_Flags) & 0x10) : Preload::CanRequest(world);
        if (g_settings.holdDoorMs > 0 && isDoor && canHold && !Global<bool>(kLoadingShown)) {
            if (!ready()) {
                if (heldSince == 0.0) {
                    heldSince = tick;
                    Log::Line("door: waiting for %08X in the background", FormID(interior ? interior : world));
                    if (interior)
                        Preload::Request(const_cast<void*>(interior));
                    else
                        Preload::Request(const_cast<void*>(world), location);
                }
                if (tick - heldSince < g_settings.holdDoorMs)
                    return false;  // the request stays queued, and we are asked again next frame
            }
            if (heldSince != 0.0)
                Log::Line("door: %s after %.0f ms", ready() ? "ready" : "NOT ready, going anyway", tick - heldSince);
        }
        heldSince = 0.0;
        const bool outsideReady = isDoor && !interior && ready();

        const CellText from(Read<const void*>(player, kRefr_ParentCell));
        const CellText to(interior);
        const unsigned id = count + 1;
        Log::Line("==== #%u %s  from [%s]  to [%s] world=%08X  preventLoadMenu=%d skyTransition=%d", id, kind, from.text,
            to.text, FormID(world), Read<bool>(target, kTarget_PreventLoadMenu), Read<bool>(target, kTarget_SkyTransition));

        Preload::LogBuffer("before");
        bool moved;
        {
            Stage stage("HandlePositionPlayerRequest", interior ? "" : outsideReady ? "outside is ready" : "outside is not ready");
            QuickDoor quick(isDoor, outsideReady);
            moved = o_HandlePositionPlayerRequest(player);
        }
        if (moved) {
            count = id;
            justFinished = id;
        }
        const CellText now(Read<const void*>(player, kRefr_ParentCell));
        Log::Line("==== #%u %s  player now in [%s]", id, moved ? "done" : "NOT DONE", now.text);
        Preload::LogBuffer("after");
        return moved;
    }

    void h_PositionPlayer(void* player, const float* pos, const float* angle, void* cell, bool resetWeather)
    {
        const CellText text(cell);
        Stage stage("PositionPlayer", text.text);
        o_PositionPlayer(player, pos, angle, cell, resetWeather);
    }

    void h_LoadInterior(void* tes, void* cell, const float* pos)
    {
        const CellText text(cell);
        Stage stage("LoadInterior", text.text);
        o_LoadInterior(tes, cell, pos);
    }

    void h_LeaveInterior(void* tes, const float* pos)
    {
        Stage stage("LeaveInterior");
        o_LeaveInterior(tes, pos);
    }

    void h_ShowLoadingMenu(void* tes, void* location, bool toInterior, bool simple)
    {
        const bool before = Global<bool>(kLoadingShown);
        if (!before) {
            g_screenFrames = 0;
            g_heldFrames = 0;
            g_skippedFrames = 0;
            g_missedFrames = 0;
            g_shownAt = Log::Now();
        }
        const double start = Log::Now();
        g_loadStarting = true;
        o_ShowLoadingMenu(tes, location, toInterior, simple);
        g_loadStarting = false;
        Log::Line("%*s- ShowLoadingMenu toInterior=%d simple=%d quiet=%d loading %d->%d  %.1f ms", t_depth * 2, "", toInterior,
            simple, Global<bool>(kQuietLoading), before, Global<bool>(kLoadingShown), Log::Now() - start);
    }

    void h_HideLoadingMenu(void* tes, void* location, bool skipFadeUp, float fade, bool closeFader)
    {
        const bool   before = Global<bool>(kLoadingShown);
        const double start = Log::Now();
        // skipFadeUp means a script wants the screen to stay faded, so leave that alone. Otherwise close the black
        // fader instead of fading in. The original ignores closeFader after a full reset and when going to the main
        // menu, so also queue the message ourselves: the original processes the queue before it returns.
        if (!skipFadeUp) {
            const auto name = reinterpret_cast<const void* (*)()>(g_base + kFaderMenuName);
            const auto add = reinterpret_cast<void (*)(void*, const void*, int)>(g_base + kAddMessage);
            if (void* queue = Global<void*>(kUIMessageQueue))
                add(queue, name(), kMessage_Hide);
        }
        o_HideLoadingMenu(tes, location, skipFadeUp, fade, closeFader || !skipFadeUp);
        const double end = Log::Now();
        Log::Line("%*s- HideLoadingMenu skipFadeUp=%d fade=%.2f closeFader=%d  %.1f ms", t_depth * 2, "", skipFadeUp, fade,
            closeFader, end - start);
        if (before)
            Log::Line("%*s- load took %.1f ms, %u loading frames drawn, %u replaced, %u skipped, %u not replaced, held frame was %.0f ms old at the start",
                t_depth * 2, "", end - g_shownAt.load(), g_screenFrames.load(), g_heldFrames.load(), g_skippedFrames.load(), g_missedFrames.load(),
                g_shownAt.load() - g_capturedAt.load());
    }

    // What a long wait is waiting for, one line a second.
    struct QueueWatch
    {
        int      priority;
        double   start;
        double   nextLine;
        double   working = 0.0;
        unsigned passes = 0;
    };
    thread_local QueueWatch* t_watch = nullptr;

    bool h_UpdateQueue(void* io)
    {
        QueueWatch* watch = t_watch;
        if (!watch)
            return o_UpdateQueue(io);

        const double start = Log::Now();
        const bool   secondaryDone = o_UpdateQueue(io);
        const double end = Log::Now();
        watch->working += end - start;
        ++watch->passes;
        if (end >= watch->nextLine) {
            watch->nextLine = end + (end - watch->start < 500.0 ? 150.0 : 1000.0);
            const auto* buckets = Read<const std::uint32_t*>(io, kIO_Buckets);
            unsigned    waiting = 0;
            char        detail[160] = "";
            int         used = 0;
            for (int i = 0; buckets && i < (watch->priority + 1) * 5; ++i) {
                waiting += buckets[i];
                if (buckets[i] && used < 130)
                    used += std::snprintf(detail + used, sizeof(detail) - used, " %d.%d:%u", i / 5, i % 5, buckets[i]);
            }
            const auto external = Read<unsigned (*)()>(io, kIO_ExternalCount);
            Log::Line("%*s- waiting %.0f ms: %u at this priority, %u queued in all, %u to finish, %u external, models %s, %u passes, %.0f ms working,%s",
                t_depth * 2, "", end - watch->start, waiting, Read<std::uint32_t>(io, kIO_Queued), Read<std::uint32_t>(io, kIO_ToFinish),
                external ? external() : 0u, secondaryDone ? "done" : "NOT done", watch->passes, watch->working, detail);
        }
        return secondaryDone;
    }

    void h_LoadQueuedPriority(void* io, int priority)
    {
        const double start = Log::Now();
        const int    asked = priority;
        priority = std::min(priority, t_maxPriority);
        QueueWatch   watch{ priority, start, start + 50.0 };
        QueueWatch*  outer = t_watch;
        t_watch = &watch;
        o_LoadQueuedPriority(io, priority);
        t_watch = outer;
        const double ms = Log::Now() - start;
        if (ms >= 1.0)
            Log::Line("%*s- LoadQueuedPriority(%d%s) waited %.1f ms, %u passes, %.1f ms working", t_depth * 2, "", priority, asked != priority ? ", lowered" : "", ms,
                watch.passes, watch.working);
    }

    // Waits until every texture is sharp. The game sharpens them over the next frames anyway, and this function
    // already returns without doing anything when another thread is busy with textures.
    void h_ForceUpdateTextures()
    {
        if (g_settings.skipTextureWait) {
            Log::Line("%*s- ForceUpdateTextures skipped", t_depth * 2, "");
            return;
        }
        const double start = Log::Now();
        o_ForceUpdateTextures();
        Log::Line("%*s- ForceUpdateTextures %.1f ms", t_depth * 2, "", Log::Now() - start);
    }

    void h_PreloadLinkedAreas(void* player)
    {
        if (g_settings.preloadDoors && !Global<bool>(kSetting_bPreloadLinkedAreas))
            Preload::Update(player);
        else
            o_PreloadLinkedAreas(player);
    }

    void h_LoadingMenuRender()
    {
        if (g_screenFrames.fetch_add(1) == 0)
            Log::Line("first loading screen frame, %.1f ms after ShowLoadingMenu", Log::Now() - g_shownAt.load());
        o_LoadingMenuRender();
    }

    void h_StartLoadingScreenFade(bool fadeOut, float seconds, void* callback, float minSeconds)
    {
        Log::Line("%*s- StartLoadingScreenFade out=%d seconds=%.2f min=%.2f callback=%s source=%s", t_depth * 2, "", fadeOut, seconds,
            minSeconds, callback ? "yes" : "no", t_fadeSource);
        // Doors teleport from the callback. The game itself runs it directly, with no fade, for doors flagged that way.
        if (fadeOut && callback && t_isDoor) {
            Stage stage("door callback, fade skipped");
            RunNow(static_cast<FadeCallback*>(callback));
            return;
        }
        o_StartLoadingScreenFade(fadeOut, seconds, callback, minSeconds);
    }

    void h_DoorHandleOpenFinish(void* door, void* ref, void* activator)
    {
        // Runs for every ordinary door too, so only the fade or teleport it triggers is logged.
        const DoorScope scope("door opened");
        o_DoorHandleOpenFinish(door, ref, activator);
    }

    void h_DoorAutoDoorCallback(void* object, std::uint32_t a2, bool a3)
    {
        const DoorScope scope("auto door");
        o_DoorAutoDoorCallback(object, a2, a3);
    }

    void h_DoorHandlePlayerTeleport(void* door, std::uint32_t* handle)
    {
        Log::Line("%*s- DoorHandlePlayerTeleport (player used a load door) source=%s", t_depth * 2, "", t_fadeSource);
        o_DoorHandlePlayerTeleport(door, handle);
    }

    void h_EndLoadGame(void* manager)
    {
        Stage stage("EndLoadGame");
        o_EndLoadGame(manager);
    }

    // Every frame goes through here, including the ones the loading screen draws from its own loop.
    void h_Present(bool* skip)
    {
        static double lastShown = -1000.0;
        static int linger = 0;  // the loading loop can still show a frame or two after the load ends

        const auto* window = Global<const void*>(kRenderWindow);
        auto* swapChain = window ? Read<IDXGISwapChain*>(window, kRenderWindow_SwapChain) : nullptr;
        if (*skip || !swapChain) {
            o_Present(skip);
            return;
        }

        const bool loading = g_loadStarting || Global<bool>(kLoadingShown);
        if (loading)
            linger = 2;
        if (loading || linger > 0) {
            if (!loading)
                --linger;
            const double now = Log::Now();
            if (g_settings.fastLoadLoop && loading && now - lastShown < 250.0) {
                // The held picture is already on screen. Showing it again would wait for the monitor while holding
                // the renderer lock, which loading threads need too. Let go of the lock instead.
                auto* lock = reinterpret_cast<CRITICAL_SECTION*>(g_base + kRendererLock);
                if (lock->OwningThread == reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(GetCurrentThreadId())) && lock->RecursionCount == 1) {
                    LeaveCriticalSection(lock);
                    Sleep(15);
                    EnterCriticalSection(lock);
                    ++g_skippedFrames;
                    *skip = true;
                    o_Present(skip);
                    return;
                }
            }
            if (FrameHold::Restore(swapChain)) {
                ++g_heldFrames;
                lastShown = now;
            } else {
                ++g_missedFrames;
            }
        } else {
            lastShown = -1000.0;
            // While a menu pauses the game, keep the gameplay frame from before it. That way fast travel doesn't
            // freeze on the map. With no world loaded (main menu), the menu is the only picture there is.
            const auto* ui = Global<const void*>(kUI);
            const auto* player = Global<const void*>(kPlayer);
            const bool  inMenu = ui && Read<std::uint32_t>(ui, kUI_MenuMode) != 0;
            const bool  inWorld = player && Read<const void*>(player, kRefr_ParentCell);
            if ((!inMenu || !inWorld) && FrameHold::Capture(swapChain))
                g_capturedAt = Log::Now();
        }
        o_Present(skip);
    }

    // Steps between the end of file loading and HideLoadingMenu, only timed. None takes float or stack arguments.
    // Only the 1.11.240 build has them: they are for the log and change nothing.
    template <const Target& target>
    struct Timed
    {
        static inline void* (*original)(void*, void*, void*, void*) = nullptr;
        static void* Run(void* a, void* b, void* c, void* d)
        {
            const double start = Log::Now();
            void* result = original(a, b, c, d);
            const double ms = Log::Now() - start;
            if (ms >= 1.0)
                Log::Line("%*s- %s %.1f ms", t_depth * 2, "", target.name, ms);
            return result;
        }
    };

    // ---- Startup ------------------------------------------------------------------------
    // What to do when the game's code is not the original.
    enum class Changed
    {
        Refuse,  // turn the plugin off
        Share,   // fine if another plugin hooked it: ours runs first and calls theirs
        Skip     // only writes to the log, go on without it
    };

    struct HookEntry
    {
        const Target* target;
        void*         replacement;
        void**        original;
        Changed       changed;
    };

#define HOOK_IF(name, changed) HookEntry{ &k##name, reinterpret_cast<void*>(&h_##name), reinterpret_cast<void**>(&o_##name), changed }
#define HOOK(name) HOOK_IF(name, Changed::Refuse)
#define TIMED(name) HookEntry{ &k##name, reinterpret_cast<void*>(&Timed<k##name>::Run), reinterpret_cast<void**>(&Timed<k##name>::original), Changed::Skip }
    const HookEntry kHooks[] = {
        HOOK(HandlePositionPlayerRequest), HOOK(PositionPlayer), HOOK(LoadInterior), HOOK(LeaveInterior),
        HOOK(ShowLoadingMenu), HOOK(HideLoadingMenu), HOOK(LoadQueuedPriority), HOOK(LoadingMenuRender),
        HOOK(StartLoadingScreenFade), HOOK(DoorHandleOpenFinish), HOOK(DoorAutoDoorCallback),
        HOOK(DoorHandlePlayerTeleport), HOOK_IF(EndLoadGame, Changed::Skip), HOOK(Present),
        HOOK(ForceUpdateTextures), HOOK(PreloadLinkedAreas), HOOK(UpdateQueue),
        HOOK_IF(RunScripts, Changed::Share),  // Addictol's "Post Load Update" hooks it too, to stop early when scripts are idle
        HOOK(ProcessMenuMessages), HOOK(AdvanceMenus),
#ifndef GAME_1_10_163
        TIMED(AfterLoad_7FF4E0), TIMED(AfterLoad_33C6F0), TIMED(AfterLoad_4EAA30),
        TIMED(AfterLoad_2D62D0), TIMED(AfterLoad_2CEDD0), TIMED(AfterLoad_BFE9E0),
        TIMED(AfterLoad_DAA3E0),
#endif
    };
#undef HOOK
#undef HOOK_IF
#undef TIMED
    static_assert(std::size(kHooks) == std::size(kAllTargets));

    // F4NoLoadingScreens.ini next to the DLL. Everything is on if the file is missing.
    void LoadSettings()
    {
        wchar_t path[MAX_PATH] = L"";
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&LoadSettings), &self);
        const DWORD length = GetModuleFileNameW(self, path, MAX_PATH);
        if (length > 4 && length < MAX_PATH)
            std::memcpy(path + length - 3, L"ini", 3 * sizeof(wchar_t));
        const auto get = [&](const wchar_t* key, int fallback) {
            return static_cast<int>(GetPrivateProfileIntW(L"Main", key, fallback, path));
        };
        g_settings.skipTextureWait = get(L"bSkipTextureWait", 1) != 0;
        g_settings.fastLoadLoop = get(L"bFastLoadLoop", 1) != 0;
        g_settings.preloadDoors = get(L"bPreloadDoors", 1) != 0;
        g_settings.holdDoorMs = get(L"iHoldDoorMs", 3000);
        g_settings.quickExit = get(L"bQuickExit", 1) != 0;
        g_settings.doorScriptMs = get(L"iDoorScriptMs", 10);
        Log::Line("bQuickExit=%d iDoorScriptMs=%d", g_settings.quickExit, g_settings.doorScriptMs);
        Log::Line("bSkipTextureWait=%d bFastLoadLoop=%d bPreloadDoors=%d iHoldDoorMs=%d", g_settings.skipTextureWait,
            g_settings.fastLoadLoop, g_settings.preloadDoors, g_settings.holdDoorMs);
    }

    void ShortenLoadSleep()
    {
        auto* value = reinterpret_cast<std::uint8_t*>(g_base + kLoadSleep + 3);
        DWORD old = 0;
        if (!VirtualProtect(value, 1, PAGE_EXECUTE_READWRITE, &old))
            return;
        *value = 1;
        VirtualProtect(value, 1, old, &old);
        FlushInstructionCache(GetCurrentProcess(), value, 1);
    }

    // F4SE 0.7 shows its own message when a plugin refuses to load. Older versions only write it to a log.
    void TellPlayer(const F4SE::Interface* f4se)
    {
        if (f4se->f4seVersion < 0x00070000)
            MessageBoxW(nullptr,
                L"No Loading Screens is turned off, so you will see the normal loading screens.\n\n"
                L"The game's code is not what it expects. Another mod has probably changed the same part of the game.\n\n"
                L"Nothing was changed and it is safe to play. Details are in\n"
                L"Documents\\My Games\\Fallout4\\F4SE\\F4NoLoadingScreens.log",
                L"No Loading Screens", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    }

    void OnMessage(F4SE::Message* message)
    {
        if (message->type < std::size(F4SE::kMessageNames))
            Log::Line("F4SE message: %s", F4SE::kMessageNames[message->type]);
        if (message->type == F4SE::kMessage_GameLoaded)
            Log::Line("settings: bPreloadLinkedAreas=%d fTeleportPreloadDistance=%.0f uInterior Cell Buffer=%u",
                Global<bool>(kSetting_bPreloadLinkedAreas), Global<float>(kSetting_fTeleportPreloadDistance),
                Global<std::uint32_t>(kSetting_uInteriorCellBuffer));
    }
}

constexpr std::uint32_t kPluginVersion = 6;

#ifdef GAME_1_10_163
// F4SE 0.6.23 and older ask the plugin.
extern "C" __declspec(dllexport) bool F4SEPlugin_Query(const F4SE::Interface* f4se, F4SE::PluginInfo* info)
{
    info->infoVersion = F4SE::PluginInfo::kInfoVersion;
    info->name = "F4NoLoadingScreens";
    info->version = kPluginVersion;
    return !f4se->isEditor && f4se->runtimeVersion == kGameVersion;
}
#else
// F4SE 0.7 and newer read this without running the plugin.
extern "C" __declspec(dllexport) constinit F4SE::VersionData F4SEPlugin_Version = {
    .pluginVersion = kPluginVersion,
    .name = "F4NoLoadingScreens",
    .author = "",
    .addressIndependence = 0,
    .structureIndependence = 0,
    .compatibleVersions = { kGameVersion, 0 },
    .seVersionRequired = 0,
    .reservedNonBreaking = 0,
    .reservedBreaking = 0,
    .reserved = {},
};
#endif

extern "C" __declspec(dllexport) bool F4SEPlugin_Load(const F4SE::Interface* f4se)
{
    Log::Open();
    Log::Line("F4NoLoadingScreens 0.9.2, runtime %08X, F4SE %08X", f4se->runtimeVersion, f4se->f4seVersion);

    if (f4se->isEditor || f4se->runtimeVersion != kGameVersion) {
        Log::Line("unsupported game version, disabled");
        return false;
    }
    g_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    LoadSettings();
    Log::Line("Addictol: %s", GetModuleHandleW(L"Addictol.dll") ? "loaded before us" : "not loaded so far");

    // Check every signature before touching any code. One unknown change to a function that matters turns us off.
    bool ok = true;
    bool use[std::size(kHooks)]{};
    for (std::size_t i = 0; i < std::size(kHooks); ++i) {
        const auto& hook = kHooks[i];
        use[i] = Hook::Matches(g_base, *hook.target);
        if (use[i])
            continue;
        if (hook.changed == Changed::Share && Hook::MatchesDetoured(g_base, *hook.target)) {
            Log::Line("%s is already hooked by another plugin, sharing it", hook.target->name);
            use[i] = true;
        } else if (hook.changed == Changed::Skip) {
            Log::Line("%s was changed by another plugin, not timing it", hook.target->name);
        } else {
            Log::Line("signature mismatch: %s at +%X", hook.target->name, hook.target->rva);
            ok = false;
        }
    }
    // Safe to read only once the signatures show this is the right exe.
    if (ok) {
        for (const auto& check : kCalls)
            ok = ok && Matches(check);
        ok = ok && LoadSleepMs() && RefCountMask();
        const auto* load = reinterpret_cast<const std::uint8_t*>(g_base + kScriptTimeLoad);
        ok = ok && !std::memcmp(load, kScriptTimeLoadCode, sizeof(kScriptTimeLoadCode)) &&
            kScriptTimeLoad + 8 + Read<std::int32_t>(load, 4) == kSetting_fPostLoadUpdateTimeMS;
        if (!ok)
            Log::Line("the game's code around the functions we call is not what we expect");
    }
    if (!ok) {
        Log::Line("disabled, nothing was changed");
        TellPlayer(f4se);
        return false;
    }

    if (!Hook::Init(g_base, static_cast<std::uint32_t>(std::size(kHooks)))) {
        Log::Line("could not reserve memory near the game, disabled");
        return false;
    }
    std::size_t installed = 0;
    for (std::size_t i = 0; i < std::size(kHooks); ++i) {
        if (!use[i])
            continue;
        const auto& hook = kHooks[i];
        // The original pointer is set before the game can reach the hook: plugins load on the main
        // thread before the game's own startup code runs.
        *hook.original = Hook::Install(g_base, *hook.target, hook.replacement);
        if (!*hook.original) {
            // Hooks already installed only pass calls through, so the plugin has to stay loaded.
            Log::Line("could not hook %s, continuing without it", hook.target->name);
        } else {
            ++installed;
        }
    }

    if (LoadSleepMs() == 1)
        Log::Line("the load sleep is already 1 ms");
    else if (g_settings.fastLoadLoop)
        ShortenLoadSleep();

    auto* messaging = static_cast<F4SE::Messaging*>(f4se->QueryInterface(F4SE::kInterface_Messaging));
    if (!messaging || !messaging->RegisterListener(f4se->GetPluginHandle(), "F4SE", OnMessage))
        Log::Line("no F4SE messages, continuing without them");

    Log::Line("ready, %zu of %zu hooks", installed, std::size(kHooks));
    return true;
}

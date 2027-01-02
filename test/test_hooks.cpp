// Offline check, game not running: test_hooks <Fallout4.exe> <F4NoLoadingScreens.dll> [text.bin]
//  (text.bin: for 1.10.163, whose code is encrypted on disk. Made by tools/read_running_text.py)
//  1. maps the exe as data (none of its code runs), checks every signature and installs every detour
//  2. checks the patched bytes lead to the replacement and the saved bytes lead back
//  3. calls a detoured function of our own, to prove arguments and results survive
//  4. makes the changes Addictol makes and checks that they are accepted, and that other changes are not
//  5. runs the plugin's own startup on the mapped exe: unmodified, changed by Addictol, and changed by something else
//  6. loads the plugin into this (wrong) process and expects it to refuse
#include "F4SE.h"
#include "Game.h"
#include "Hook.h"

#include <Windows.h>
#include <cstdio>
#include <cstring>
#include <vector>

static int g_failed = 0;
#define CHECK(x, ...) do { if (!(x)) { ++g_failed; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static std::uintptr_t Follow(const std::uint8_t* p)  // jmp [rip+0]; dq target
{
    std::uintptr_t to = 0;
    if (p[0] == 0xFF && p[1] == 0x25 && !std::memcmp(p + 2, "\0\0\0\0", 4))
        std::memcpy(&to, p + 6, 8);
    return to;
}

using Fn = double (*)(int, float, void*, float, int);
static Fn g_original;
static int g_calls;
static double Replacement(int a, float b, void* c, float d, int e) { ++g_calls; return g_original(a, b, c, d, e) + 1000; }

static Fn g_otherOriginal;
static double OtherPlugin(int a, float b, void* c, float d, int e) { return g_otherOriginal(a, b, c, d, e) * 2; }

static void Poke(std::uint32_t rva, const void* bytes, std::size_t size)
{
    auto* at = reinterpret_cast<std::uint8_t*>(g_base + rva);
    DWORD old = 0;
    CHECK(VirtualProtect(at, size, PAGE_EXECUTE_READWRITE, &old), "unprotect %X", rva);
    std::memcpy(at, bytes, size);
}

// What Addictol 1.9 does to the code we check. Leaves everything as it was.
static void TestAddictol()
{
    // Load Queue Wait: 50 ms becomes 1 ms
    CHECK(LoadSleepMs() == 50, "load sleep");
    Poke(kLoadSleep + 3, "\x01", 1);
    CHECK(LoadSleepMs() == 1, "Addictol's load sleep");
    Poke(kLoadSleep + 3, "\x07", 1);
    CHECK(LoadSleepMs() == 0, "unknown load sleep must be refused");
    Poke(kLoadSleep + 3, "\x32", 1);

    // Post Load Update: E9 rel32, then NOPs up to the next instruction
    const Target& scripts = kRunScripts;
    std::uint8_t  before[16], jump[16];
    std::memcpy(before, reinterpret_cast<const void*>(g_base + scripts.rva), sizeof(before));
    std::memset(jump, 0x90, sizeof(jump));
    jump[0] = 0xE9;
    const std::int32_t rel = static_cast<std::int32_t>(kPresent.rva) - static_cast<std::int32_t>(scripts.rva + 5);  // any code
    std::memcpy(jump + 1, &rel, sizeof(rel));
    CHECK(!Hook::MatchesDetoured(g_base, scripts), "the original is not detoured");
    Poke(scripts.rva, jump, scripts.steal);
    CHECK(!Hook::Matches(g_base, scripts) && Hook::MatchesDetoured(g_base, scripts), "Addictol's detour");
    auto* original = static_cast<std::uint8_t*>(Hook::Install(g_base, scripts, reinterpret_cast<void*>(&Replacement)));
    CHECK(original && Follow(original) == g_base + kPresent.rva, "the original must be the other plugin's hook");
    const auto* site = reinterpret_cast<const std::uint8_t*>(g_base + scripts.rva);
    std::int32_t ours;
    std::memcpy(&ours, site + 1, sizeof(ours));
    CHECK(site[0] == 0xE9 && Follow(site + 5 + ours) == reinterpret_cast<std::uintptr_t>(&Replacement), "our hook must come first");

    Poke(scripts.rva, jump, scripts.steal);
    Poke(scripts.rva + scripts.steal, "\xCC", 1);
    CHECK(!Hook::MatchesDetoured(g_base, scripts), "changes past the jump must be refused");
    Poke(scripts.rva, before, sizeof(before));
    Poke(scripts.rva, "\xCC", 1);
    CHECK(!Hook::Matches(g_base, scripts) && !Hook::MatchesDetoured(g_base, scripts), "other changes must be refused");
    const std::int32_t nowhere = -static_cast<std::int32_t>(scripts.rva + 5) + 0x200;  // the exe's header, not code
    std::memcpy(jump + 1, &nowhere, sizeof(nowhere));
    Poke(scripts.rva, jump, scripts.steal);
    CHECK(!Hook::MatchesDetoured(g_base, scripts) && !Hook::Install(g_base, scripts, reinterpret_cast<void*>(&Replacement)),
        "a jump to something that is not code must be refused");
    Poke(scripts.rva, before, sizeof(before));
    CHECK(Hook::Matches(g_base, scripts), "restored");

    // bRefExtended: the reference count gets fewer bits. Addictol only does this in 1.11.240.
    CHECK(RefCountMask() == 0x3FF, "reference count bits");
    if constexpr (kRefCountTest != 0) {
        std::uint32_t mask = 0xFF;
        Poke(kRefCountTest + 1, &mask, sizeof(mask));
        CHECK(RefCountMask() == 0xFF, "Addictol's reference count bits");
        mask = 0x7F;
        Poke(kRefCountTest + 1, &mask, sizeof(mask));
        CHECK(RefCountMask() == 0, "unknown reference count bits must be refused");
        mask = 0x3FF;
        Poke(kRefCountTest + 1, &mask, sizeof(mask));
    }
    std::puts("ok Addictol's changes are accepted, others are refused");
}

// The plugin asks Windows where the game is. Answer with the mapped exe.
static decltype(&GetModuleHandleW) g_getModule = &GetModuleHandleW;
static HMODULE WINAPI MappedGame(LPCWSTR name) { return name ? g_getModule(name) : reinterpret_cast<HMODULE>(g_base); }

static bool RedirectGetModuleHandle(HMODULE dll, void* to)
{
    const auto base = reinterpret_cast<std::uintptr_t>(dll);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto* import = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; import->Name; ++import) {
        const auto* name = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + import->OriginalFirstThunk);
        auto*       slot = reinterpret_cast<void**>(base + import->FirstThunk);
        for (; name->u1.AddressOfData; ++name, ++slot) {
            if (IMAGE_SNAP_BY_ORDINAL64(name->u1.Ordinal) ||
                std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData)->Name, "GetModuleHandleW"))
                continue;
            DWORD old;
            VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old);
            *slot = to;
            VirtualProtect(slot, sizeof(*slot), old, &old);
            return true;
        }
    }
    return false;
}

static void Detour(const Target& target)  // as Addictol does it, to some other code
{
    std::uint8_t jump[16];
    std::memset(jump, 0x90, sizeof(jump));
    jump[0] = 0xE9;
    const std::int32_t rel = static_cast<std::int32_t>(kUpdateQueue.rva) - static_cast<std::int32_t>(target.rva + 5);
    std::memcpy(jump + 1, &rel, sizeof(rel));
    Poke(target.rva, jump, target.steal);
}

static bool Hooked(const Target& target)  // by the plugin: a jump to one of its relays
{
    const auto* site = reinterpret_cast<const std::uint8_t*>(g_base + target.rva);
    std::int32_t rel;
    std::memcpy(&rel, site + 1, sizeof(rel));
    return site[0] == 0xE9 && Follow(site + 5 + rel) != 0;
}

static void TestStartup(const char* path)
{
    HMODULE dll = LoadLibraryA(path);
    CHECK(dll, "load plugin, error %lu", GetLastError());
    if (!dll) return;
    const auto load = reinterpret_cast<bool (*)(const F4SE::Interface*)>(GetProcAddress(dll, "F4SEPlugin_Load"));
    const bool ready = load && RedirectGetModuleHandle(dll, reinterpret_cast<void*>(&MappedGame));
    CHECK(ready, "prepare plugin");
    if (!ready) return;

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(g_base + reinterpret_cast<const IMAGE_DOS_HEADER*>(g_base)->e_lfanew);
    const auto* text = IMAGE_FIRST_SECTION(nt);
    auto*       code = reinterpret_cast<std::uint8_t*>(g_base + text->VirtualAddress);
    const std::vector<std::uint8_t> original(code, code + text->Misc.VirtualSize);

    const F4SE::Interface game{ 0x00070090, kGameVersion, 0, 0, [](std::uint32_t) -> void* { return nullptr; }, nullptr };
    const auto run = [&](const char* name, bool expected, auto&& change, auto&& check) {
        change();
        const std::vector<std::uint8_t> before(code, code + original.size());
        const bool loaded = load(&game);
        CHECK(loaded == expected, "startup, %s: %s", name, loaded ? "loaded" : "refused");
        if (loaded)
            check();
        else
            CHECK(!std::memcmp(code, before.data(), before.size()), "startup, %s: changed the game although it refused", name);
        DWORD old = 0;
        VirtualProtect(code, original.size(), PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(code, original.data(), original.size());
        std::printf("ok startup, %s: %s\n", name, loaded ? "loaded" : "refused");
    };
    const auto nothing = [] {};
    const auto addictol = [] { Poke(kLoadSleep + 3, "\x01", 1); Detour(kRunScripts); };
    const auto works = [] { CHECK(Hooked(kRunScripts) && Hooked(kPresent) && LoadSleepMs() == 1, "startup: hooks and load sleep"); };

    run("unmodified game", true, nothing, [&] { works(); CHECK(Hooked(kEndLoadGame), "EndLoadGame"); });
    run("Addictol", true, addictol, works);
    run("Addictol with save timing", true, [&] { addictol(); Detour(kEndLoadGame); },
        [&] { works(); CHECK(!Hooked(kEndLoadGame), "EndLoadGame must be left alone"); });
#ifndef GAME_1_10_163
    run("Addictol with bRefExtended", true, [&] {
        addictol();
        Poke(kRefCountTest + 1, "\xFF\x00\x00\x00", 4);
        Poke(kAfterLoad_DAA3E0.rva + 0x74, "\x00\x00\x80\x0F", 4);  // the mask for a handle's age
    }, [&] { works(); CHECK(!Hooked(kAfterLoad_DAA3E0), "AfterLoad_DAA3E0 must be left alone"); });
#endif
    run("unknown hook on Present", false, [] { Detour(kPresent); }, nothing);
    run("unknown load sleep", false, [] { Poke(kLoadSleep + 3, "\x07", 1); }, nothing);
    FreeLibrary(dll);
}

int main(int argc, char** argv)
{
    if (argc < 3) return 2;

    HMODULE exe = LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
    CHECK(exe, "map exe, error %lu", GetLastError());
    if (!exe) return 1;
    const auto base = reinterpret_cast<std::uintptr_t>(exe);
    CHECK(Hook::Init(base, 32), "Init");

    g_base = base;
    if (argc > 3) {
        constexpr std::size_t kTextSize = 0x2C0B000;
        auto* text = reinterpret_cast<std::uint8_t*>(base + 0x1000);
        DWORD old = 0;
        std::FILE* file = nullptr;
        const bool read = !fopen_s(&file, argv[3], "rb") && VirtualProtect(text, kTextSize, PAGE_EXECUTE_READWRITE, &old) &&
            std::fread(text, 1, kTextSize, file) == kTextSize;
        CHECK(read, "read %s", argv[3]);
        if (file) std::fclose(file);
        if (!read) return 1;
    }
    for (const auto& check : kCalls)
        CHECK(Matches(check), "call at %X", check.site);
    CHECK(Matches({ kLoadingLoop_ProcessMenuMessages - 5, kProcessMenuMessages.rva }) &&
        Matches({ kLoadingLoop_AdvanceMenus - 5, kAdvanceMenus.rva }), "loading loop return addresses");
    const auto* movss = reinterpret_cast<const std::uint8_t*>(base + kScriptTimeLoad);
    CHECK(!std::memcmp(movss, "\xF3\x0F\x10\x0D", 4) &&
        kScriptTimeLoad + 8 + Read<std::int32_t>(movss, 4) == kSetting_fPostLoadUpdateTimeMS, "script time load");
    CHECK(Global<float>(kSetting_fPostLoadUpdateTimeMS) == 500.0f, "script time setting");
    CHECK(Global<float>(kSetting_fTeleportPreloadDistance) == 4096.0f && !Global<bool>(kSetting_bPreloadLinkedAreas) &&
        Global<std::uint32_t>(kSetting_uInteriorCellBuffer) == 3, "preload settings");
    std::puts("ok functions we call are where the game calls them");

    TestAddictol();
    TestStartup(argv[2]);

    for (const Target* t : kAllTargets) {
        CHECK(Hook::Matches(base, *t), "%s signature", t->name);
        auto* site = reinterpret_cast<std::uint8_t*>(base + t->rva);
        std::uint8_t before[32], after[32];
        std::memcpy(before, site, 32);
        auto* original = static_cast<std::uint8_t*>(Hook::Install(base, *t, reinterpret_cast<void*>(&Replacement)));
        CHECK(original, "%s install", t->name);
        if (!original) continue;
        std::memcpy(after, site, 32);
        std::int32_t rel;
        std::memcpy(&rel, site + 1, 4);
        CHECK(site[0] == 0xE9 && Follow(site + 5 + rel) == reinterpret_cast<std::uintptr_t>(&Replacement), "%s jump", t->name);
        if (t->ripAt) {  // must still refer to the same place from where it is now
            std::int32_t from, to;
            std::memcpy(&from, before + t->ripAt, 4);
            std::memcpy(&to, original + t->ripAt, 4);
            CHECK(original + t->ripEnd + to == site + t->ripEnd + from, "%s moved address", t->name);
            std::memcpy(before + t->ripAt, original + t->ripAt, 4);
        }
        CHECK(!std::memcmp(original, before, t->steal), "%s saved bytes", t->name);
        CHECK(Follow(original + t->steal) == reinterpret_cast<std::uintptr_t>(site) + t->steal, "%s return jump", t->name);
        CHECK(!std::memcmp(before + t->steal, after + t->steal, 32 - t->steal), "%s bytes past the patch", t->name);
        CHECK(!Hook::Matches(base, *t), "%s should no longer match", t->name);
        std::printf("ok %s\n", t->name);
    }

    // mov [rsp+8],rcx ; cvtsi2sd xmm0,ecx ; cvtss2sd xmm1,xmm1 ; addsd ; cvtss2sd xmm3,xmm3 ; addsd ; cvtsi2sd xmm2,[rsp+28h] ; addsd ; ret
    static const std::uint8_t code[] = { 0x48,0x89,0x4C,0x24,0x08, 0xF2,0x0F,0x2A,0xC1, 0xF3,0x0F,0x5A,0xC9, 0xF2,0x0F,0x58,0xC1,
        0xF3,0x0F,0x5A,0xDB, 0xF2,0x0F,0x58,0xC3, 0xF2,0x0F,0x2A,0x54,0x24,0x28, 0xF2,0x0F,0x58,0xC2, 0xC3 };
    // put it in unused space inside the mapped exe's header page so it is in jump range
    DWORD old;
    auto* mine = reinterpret_cast<std::uint8_t*>(base + 0xE00);
    VirtualProtect(mine, 64, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(mine, code, sizeof(code));
    const Target t{ "own", 0xE00, 5, nullptr, 0 };
    const auto call = reinterpret_cast<Fn>(mine);
    CHECK(call(1, 2.5f, nullptr, 4.0f, 8) == 15.5, "own function");
    g_original = reinterpret_cast<Fn>(Hook::Install(base, t, reinterpret_cast<void*>(&Replacement)));
    CHECK(g_original && call(1, 2.5f, nullptr, 4.0f, 8) == 1015.5 && g_calls == 1, "detoured call");
    std::puts("ok detoured call keeps int, float and stack arguments");

    // The same with another plugin's hook already there: ours, then theirs, then the game's. (15.5 * 2) + 1000
    auto* shared = mine + 0x80;
    VirtualProtect(shared, 64, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(shared, code, sizeof(code));
    const Target both{ "shared", 0xE80, 5, nullptr, 0 };
    const auto callShared = reinterpret_cast<Fn>(shared);
    g_otherOriginal = reinterpret_cast<Fn>(Hook::Install(base, both, reinterpret_cast<void*>(&OtherPlugin)));
    CHECK(g_otherOriginal && callShared(1, 2.5f, nullptr, 4.0f, 8) == 31.0, "the other plugin's hook");
    g_original = reinterpret_cast<Fn>(Hook::Install(base, both, reinterpret_cast<void*>(&Replacement)));
    CHECK(g_original && callShared(1, 2.5f, nullptr, 4.0f, 8) == 1031.0 && g_calls == 2, "shared call");
    std::puts("ok a function hooked by another plugin runs both hooks");

    HMODULE dll = LoadLibraryA(argv[2]);
    CHECK(dll, "load plugin, error %lu", GetLastError());
    if (dll) {
        const auto load = reinterpret_cast<bool (*)(const F4SE::Interface*)>(GetProcAddress(dll, "F4SEPlugin_Load"));
        constexpr std::uint32_t kOther = kGameVersion == 0x010A0A30 ? 0x010B0F00 : 0x010A0A30;
#ifdef GAME_1_10_163
        const auto query = reinterpret_cast<bool (*)(const F4SE::Interface*, F4SE::PluginInfo*)>(GetProcAddress(dll, "F4SEPlugin_Query"));
        const bool exports = query && load;
#else
        const auto* version = reinterpret_cast<const F4SE::VersionData*>(GetProcAddress(dll, "F4SEPlugin_Version"));
        const bool exports = version && load;
#endif
        CHECK(exports, "exports");
        if (exports) {
            F4SE::Interface wrong{ 0, kOther, 0, 0, nullptr, nullptr };
#ifdef GAME_1_10_163
            F4SE::PluginInfo info{};
            const F4SE::Interface right{ 0, kGameVersion, 0, 0, nullptr, nullptr };
            CHECK(query(&right, &info) && info.infoVersion == 1 && !std::strcmp(info.name, "F4NoLoadingScreens") && info.version, "query");
            CHECK(!query(&wrong, &info), "query must refuse another version");
#else
            CHECK(version->dataVersion == 1 && !std::strcmp(version->name, "F4NoLoadingScreens") &&
                  version->compatibleVersions[0] == kGameVersion && !version->compatibleVersions[1], "version data");
#endif
            CHECK(!load(&wrong), "must refuse another version");
            std::puts("ok plugin refuses another game version");
            F4SE::Interface fake{ 0x00070090 /* older ones get a message box */, kGameVersion, 0, 0, nullptr, nullptr };
            CHECK(!load(&fake), "must refuse an exe whose code does not match");
            std::puts("ok plugin refuses an exe whose code does not match");
        }
    }
    std::printf(g_failed ? "%d FAILED\n" : "ALL PASSED\n", g_failed);
    return g_failed != 0;
}

// Offline check, game not running: test_hooks <Fallout4.exe> <F4NoLoadingScreens.dll>
//  1. maps the exe as data (none of its code runs), checks every signature and installs every detour
//  2. checks the patched bytes lead to the replacement and the saved bytes lead back
//  3. calls a detoured function of our own, to prove arguments and results survive
//  4. loads the plugin into this (wrong) process and expects it to refuse
#include "F4SE.h"
#include "Game.h"
#include "Hook.h"
#include "Preload.h"
#include "Signatures.h"

#include <Windows.h>
#include <cstdio>
#include <cstring>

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

int main(int argc, char** argv)
{
    if (argc < 3) return 2;

    HMODULE exe = LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
    CHECK(exe, "map exe, error %lu", GetLastError());
    if (!exe) return 1;
    const auto base = reinterpret_cast<std::uintptr_t>(exe);
    CHECK(Hook::Init(base, 32), "Init");

    g_base = base;
    for (const auto& check : Preload::kCalls)
        CHECK(Matches(check), "call at %X", check.site);
    CHECK(Matches({ 0x2D45E6, 0x1A86DD0 }) && Matches({ 0x2D45F7, 0x1A89630 }), "fader calls");
    CHECK(Matches({ 0xBD75B5, 0x1A80610 }) && Matches({ 0xBD75C1, 0x1A81810 }), "loading loop calls");
    CHECK(!std::memcmp(reinterpret_cast<const void*>(base + 0x17AF973), "\x45\x8D\x6E\x32", 4), "load sleep");
    CHECK(!std::memcmp(reinterpret_cast<const void*>(base + 0x10EB7EB), "\xF3\x0F\x10\x0D", 4) &&
        0x10EB7EB + 8 + Read<std::int32_t>(reinterpret_cast<const void*>(base + 0x10EB7EB), 4) == 0x2F3BB88, "script time load");
    CHECK(Global<float>(0x2F3BB88) == 500.0f, "script time setting");
    std::puts("ok functions we call are where the game calls them");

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

    HMODULE dll = LoadLibraryA(argv[2]);
    CHECK(dll, "load plugin, error %lu", GetLastError());
    if (dll) {
        const auto* version = reinterpret_cast<const F4SE::VersionData*>(GetProcAddress(dll, "F4SEPlugin_Version"));
        const auto load = reinterpret_cast<bool (*)(const F4SE::Interface*)>(GetProcAddress(dll, "F4SEPlugin_Load"));
        CHECK(version && load, "exports");
        if (version && load) {
            CHECK(version->dataVersion == 1 && !std::strcmp(version->name, "F4NoLoadingScreens") &&
                  version->compatibleVersions[0] == F4SE::kRuntime_1_11_240 && !version->compatibleVersions[1], "version data");
            F4SE::Interface wrong{ 0, 0x010A0A30, 0, 0, nullptr, nullptr };
            CHECK(!load(&wrong), "must refuse 1.10.163");
            std::puts("ok plugin refuses another game version");
            F4SE::Interface fake{ 0, F4SE::kRuntime_1_11_240, 0, 0, nullptr, nullptr };
            CHECK(!load(&fake), "must refuse an exe whose code does not match");
            std::puts("ok plugin refuses an exe whose code does not match");
        }
    }
    std::printf(g_failed ? "%d FAILED\n" : "ALL PASSED\n", g_failed);
    return g_failed != 0;
}

#include "Preload.h"
#include "Log.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
    constexpr std::uint32_t kLockRead = 0x1659400;      // void(BSReadWriteLock*)
    constexpr std::uint32_t kUnlockRead = 0x16596D0;    // void(BSReadWriteLock*)
    constexpr std::uint32_t kLookup = 0x21E490;         // TESObjectREFR**(TESObjectREFR** out, uint32* handle), adds a reference
    constexpr std::uint32_t kGetTeleport = 0x563150;    // DoorTeleportData*(TESObjectREFR*)
    constexpr std::uint32_t kTeleportWorld = 0x2C22F0;  // TESWorldSpace*(DoorTeleportData*)
    constexpr std::uint32_t kTeleportPos = 0x2C2080;    // const float*(DoorTeleportData*)
    constexpr std::uint32_t kTeleportCell = 0x2C20A0;   // TESObjectCELL*(DoorTeleportData*)
    constexpr std::uint32_t kPreloadWorld = 0x2D5240;   // void(TES*, TESWorldSpace*, int x, int y, bool singleCell)
    constexpr std::uint32_t kPreloadInterior = 0x2D54B0;  // void(TES*, TESObjectCELL*)
    constexpr std::uint32_t kQueuedRefs = 0x4D9130;     // uint32(TESObjectCELL*)
    constexpr std::uint32_t kAllCellsLoaded = 0x3684B0;  // bool(GridCellArray*), every cell around the centre is state 4

    constexpr std::size_t kTES_Grid = 0x18;
    constexpr std::size_t kGrid_CenterX = 0x08;
    constexpr std::size_t kGrid_CenterY = 0x0C;
    constexpr std::size_t kWorld_ParentUse = 0x88;  // bit 0x40: always centred on a fixed cell

    // Loaded load-door map: lock at +0, hash table at +0x10 (size +4, entries +0x20; entry: key, handle +4, next +8)
    constexpr std::uint32_t kDoorOwner = 0x31ED418;
    constexpr std::size_t   kDoorOwner_Map = 0x150;
    constexpr std::size_t   kMap_Table = 0x10;

    constexpr double      kInterval = 250.0;
    constexpr double      kRetry = 15000.0;
    constexpr std::size_t kMaxDoors = 3;

    struct Door
    {
        void* ref = nullptr;
        float distance = 0.0f;
    };

    // Same as the game's BSHandleRefObject release.
    void Release(void* ref)
    {
        auto* object = static_cast<std::uint8_t*>(ref) + 0x20;
        if ((InterlockedDecrement(reinterpret_cast<volatile long*>(object + 8)) & 0x3FF) == 0)
            (*reinterpret_cast<void (***)(void*)>(object))[1](object);
    }

    float Distance(const void* a, const void* b)
    {
        float d = 0.0f;
        for (std::size_t i = 0; i < 3; ++i) {
            const float x = Read<float>(a, kRefr_Position + i * 4) - Read<float>(b, kRefr_Position + i * 4);
            d += x * x;
        }
        return std::sqrt(d);
    }

    // Nearest first. The caller releases the references.
    std::size_t NearestDoors(const void* player, float range, std::size_t wanted, Door (&doors)[kMaxDoors + 1])
    {
        auto* owner = Global<std::uint8_t*>(kDoorOwner);
        if (!owner)
            return 0;
        std::uint8_t* map = owner + kDoorOwner_Map;
        std::size_t   count = 0;

        Function<void (*)(void*)>(kLockRead)(map);
        const auto* entries = Read<const std::uint8_t*>(map, kMap_Table + 0x20);
        const auto  size = entries ? Read<std::uint32_t>(map, kMap_Table + 4) : 0;
        for (std::uint32_t i = 0; i < size; ++i) {
            const auto* entry = entries + i * std::size_t{ 16 };
            if (!Read<const void*>(entry, 8))
                continue;  // empty slot
            auto  handle = Read<std::uint32_t>(entry, 4);
            void* ref = nullptr;
            Function<void** (*)(void**, std::uint32_t*)>(kLookup)(&ref, &handle);
            if (!ref)
                continue;
            const float distance = Distance(ref, player);
            const bool  disabled = Read<std::uint32_t>(ref, kForm_Flags) & 0x800;
            if (distance > range || disabled || !Function<void* (*)(void*)>(kGetTeleport)(ref)) {
                Release(ref);
                continue;
            }
            doors[count++] = { ref, distance };
            std::sort(doors, doors + count, [](const Door& a, const Door& b) { return a.distance < b.distance; });
            if (count > wanted)
                Release(doors[--count].ref);
        }
        Function<void (*)(void*)>(kUnlockRead)(map);
        return count;
    }

    // Remembers recent requests so each area is asked for once.
    bool RecentlyAsked(std::uint64_t key)
    {
        static struct { std::uint64_t key; double at; } recent[8]{};
        static std::size_t next = 0;
        const double now = Log::Now();
        for (const auto& r : recent)
            if (r.key == key && now - r.at < kRetry)
                return true;
        recent[next++ % std::size(recent)] = { key, now };
        return false;
    }

    int CellCoord(float position) { return static_cast<int>(std::floor(position)) >> 12; }
}

const CallCheck Preload::kCalls[11] = {
    { 0xD7C030, kLockRead }, { 0xD7C03E, kUnlockRead }, { 0xD84507, kLookup }, { 0xD7C1AF, kGetTeleport },
    { 0xD7C1B7, kTeleportWorld }, { 0xD7C203, kTeleportPos }, { 0xD7C275, kTeleportCell }, { 0xD7C262, kPreloadWorld },
    { 0xD88B21, kPreloadInterior }, { 0x2D0C85, kQueuedRefs }, { 0x2D0F05, kAllCellsLoaded },
};

bool Preload::IsReady(const void* cell)
{
    const auto state = Read<std::uint8_t>(cell, kCell_State);
    return state >= 3 && state <= 8 && Function<std::uint32_t (*)(const void*)>(kQueuedRefs)(cell) == 0;
}

void Preload::Request(void* cell)
{
    void* tes = Global<void*>(kTES);
    if (!tes || IsReady(cell) || RecentlyAsked(FormID(cell)))
        return;
    Log::Line("preload: interior %08X state=%u", FormID(cell), Read<std::uint8_t>(cell, kCell_State));
    Function<void (*)(void*, void*)>(kPreloadInterior)(tes, cell);
}

bool Preload::IsReady(const void* world, const float* position)
{
    const void* tes = Global<const void*>(kTES);
    if (!tes || Read<const void*>(tes, kTES_WorldSpace) != world)
        return false;
    const void* grid = Read<const void*>(tes, kTES_Grid);
    return grid && Read<int>(grid, kGrid_CenterX) == CellCoord(position[0]) && Read<int>(grid, kGrid_CenterY) == CellCoord(position[1]) &&
        Function<bool (*)(const void*)>(kAllCellsLoaded)(grid);
}

bool Preload::CanRequest(const void* world)
{
    // No world: a save was loaded inside. Another world: the game would throw that one and all kept interiors out.
    const void* tes = Global<const void*>(kTES);
    if (!tes || !world || !Read<const void*>(tes, kTES_InteriorCell) || (Read<std::uint8_t>(world, kWorld_ParentUse) & 0x40))
        return false;
    const void* current = Read<const void*>(tes, kTES_WorldSpace);
    return !current || current == world;
}

void Preload::Request(void* world, const float* position)
{
    if (!CanRequest(world) || IsReady(world, position))
        return;
    const int  x = CellCoord(position[0]);
    const int  y = CellCoord(position[1]);
    const auto key = std::uint64_t{ 1 } << 63 | std::uint64_t{ FormID(world) } << 24 | (x & 0xFFFu) << 12 | (y & 0xFFFu);
    if (RecentlyAsked(key))
        return;
    Log::Line("preload: outside %08X cell %d,%d", FormID(world), x, y);
    Function<void (*)(void*, void*, int, int, bool)>(kPreloadWorld)(Global<void*>(kTES), world, x, y, false);
}

void Preload::Update(const void* player)
{
    static double last = -kInterval;
    const double  now = Log::Now();
    if (now - last < kInterval)
        return;
    last = now;

    // The conditions the game's own preloader checks.
    void*       tes = Global<void*>(kTES);
    const void* here = Read<const void*>(player, kRefr_ParentCell);
    if (!tes || !here || Global<bool>(kLoadingShown) || (Read<std::uint8_t>(player, 0xE00) & 0x10) ||
        (Read<std::uint32_t>(here, kForm_Flags) & 0x10) || Read<bool>(tes, 0xC5) || Read<bool>(tes, 0xC6))
        return;

    // Use at most half the places for interiors, so visited ones stay.
    const std::size_t wanted = std::clamp<std::size_t>(Global<std::uint32_t>(kSetting_uInteriorCellBuffer) / 2, 1, kMaxDoors);
    Door              doors[kMaxDoors + 1];
    const std::size_t count = NearestDoors(player, Global<float>(kSetting_fTeleportPreloadDistance), wanted, doors);

    bool busy = false;  // one interior at a time, nearest first
    for (std::size_t i = 0; i < count; ++i) {
        void* teleport = Function<void* (*)(void*)>(kGetTeleport)(doors[i].ref);
        void* cell = teleport ? Function<void* (*)(void*)>(kTeleportCell)(teleport) : nullptr;
        if (cell && (Read<std::uint16_t>(cell, kCell_Flags) & 1)) {
            if (!busy && !(Read<std::uint32_t>(cell, kForm_Flags) & 0x10) && !IsReady(cell)) {
                Request(cell);
                busy = true;
            }
        } else if (teleport && i == 0) {
            if (void* world = Function<void* (*)(void*)>(kTeleportWorld)(teleport))
                Request(world, Function<const float* (*)(void*)>(kTeleportPos)(teleport));
        }
        Release(doors[i].ref);
    }
}

void Preload::LogBuffer(const char* when)
{
    const void* tes = Global<const void*>(kTES);
    const auto* buffer = tes ? Read<const void* const*>(tes, kTES_InteriorBuffer) : nullptr;
    if (!buffer)
        return;
    char text[256] = "";
    int  used = 0;
    for (std::uint32_t i = 0; i < std::min(Global<std::uint32_t>(kSetting_uInteriorCellBuffer), 10u); ++i)
        if (const void* cell = buffer[i])
            used += std::snprintf(text + used, sizeof(text) - used, " %08X(state %u)", FormID(cell), Read<std::uint8_t>(cell, kCell_State));
    Log::Line("interiors kept %s:%s", when, used ? text : " none");
}

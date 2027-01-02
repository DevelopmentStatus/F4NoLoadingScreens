#pragma once
#include "Addresses.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

// Access to the running game.
inline std::uintptr_t g_base = 0;

template <class T>
T Read(const void* p, std::size_t offset)
{
    return *reinterpret_cast<const T*>(static_cast<const std::uint8_t*>(p) + offset);
}
template <class T>
T Global(std::uint32_t rva)
{
    return *reinterpret_cast<const volatile T*>(g_base + rva);
}
template <class T>
T Function(std::uint32_t rva)
{
    return reinterpret_cast<T>(g_base + rva);
}

inline bool Matches(const CallCheck& check)
{
    const auto* p = reinterpret_cast<const std::uint8_t*>(g_base + check.site);
    std::int32_t rel;
    std::memcpy(&rel, p + 1, sizeof(rel));
    return p[0] == 0xE8 && check.site + 5 + rel == check.function;
}

// The sleep in LoadQueuedPriority: 50 ms in the game, 1 after Addictol's "Load Queue Wait" or our own change.
// 0 if the code is not what we expect.
inline int LoadSleepMs()
{
    const auto* p = reinterpret_cast<const std::uint8_t*>(g_base + kLoadSleep);  // lea r13d, [r14+ms]
    return p[0] == 0x45 && p[1] == 0x8D && p[2] == 0x6E && (p[3] == 50 || p[3] == 1) ? p[3] : 0;
}

// The bits of a reference that hold its count. 0 if the code is not what we expect.
// Read from the game each time: Addictol can change them after we load.
inline std::uint32_t RefCountMask()
{
    constexpr std::uint32_t kNormal = 0x3FF, kAddictol = 0xFF;
    if constexpr (kRefCountTest == 0) {
        return kNormal;
    } else {
        const auto* p = reinterpret_cast<const std::uint8_t*>(g_base + kRefCountTest);
        const auto  mask = Read<std::uint32_t>(p, 1);
        return p[0] == 0xA9 && (mask == kNormal || mask == kAddictol) ? mask : 0;
    }
}

// The same in every supported version.
constexpr std::size_t kForm_Flags = 0x10;
constexpr std::size_t kForm_ID = 0x14;
constexpr std::size_t kRefr_ParentCell = 0xB8;
constexpr std::size_t kRefr_Position = 0xD0;
constexpr std::size_t kCell_Flags = 0x40;
constexpr std::size_t kCell_State = 0x44;
constexpr std::size_t kTES_InteriorCell = 0x58;
constexpr std::size_t kTES_InteriorBuffer = 0x60;
constexpr std::size_t kTES_WorldSpace = 0xD8;

inline std::uint32_t FormID(const void* form) { return form ? Read<std::uint32_t>(form, kForm_ID) : 0; }

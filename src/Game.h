#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Access to the running game, 1.11.240.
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

// A function we call, and a place where the game calls it. Checking the call proves the address.
struct CallCheck
{
    std::uint32_t site;
    std::uint32_t function;
};
inline bool Matches(const CallCheck& check)
{
    const auto* p = reinterpret_cast<const std::uint8_t*>(g_base + check.site);
    std::int32_t rel;
    std::memcpy(&rel, p + 1, sizeof(rel));
    return p[0] == 0xE8 && check.site + 5 + rel == check.function;
}

constexpr std::uint32_t kTES = 0x32DD158;
constexpr std::uint32_t kPlayer = 0x32DD370;
constexpr std::uint32_t kLoadingShown = 0x30E8946;  // set by ShowLoadingMenu, cleared by HideLoadingMenu
constexpr std::uint32_t kSetting_bPreloadLinkedAreas = 0x2F34540;
constexpr std::uint32_t kSetting_fTeleportPreloadDistance = 0x2F34528;
constexpr std::uint32_t kSetting_uInteriorCellBuffer = 0x2EDABB0;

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

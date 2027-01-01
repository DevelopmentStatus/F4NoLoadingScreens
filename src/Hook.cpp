#include "Hook.h"

#include <Windows.h>
#include <cstring>

namespace
{
    constexpr std::size_t kJmpAbs = 14;
    constexpr std::size_t kSlot = 64;  // [relay: jmp abs][stolen bytes + jmp abs]

    std::uint8_t* g_pool = nullptr;
    std::size_t   g_used = 0;
    std::size_t   g_size = 0;

    void WriteJmpAbs(std::uint8_t* at, std::uintptr_t to)
    {
        const std::uint8_t op[6] = { 0xFF, 0x25, 0, 0, 0, 0 };  // jmp [rip+0]
        std::memcpy(at, op, sizeof(op));
        std::memcpy(at + sizeof(op), &to, sizeof(to));
    }
}

bool Hook::Matches(std::uintptr_t base, const Target& target)
{
    const auto* p = reinterpret_cast<const std::uint8_t*>(base + target.rva);

    // Don't read past the image if this is not the exe we expect.
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(p, &info, sizeof(info)) || info.State != MEM_COMMIT || info.AllocationBase != reinterpret_cast<void*>(base))
        return false;
    if (reinterpret_cast<std::uintptr_t>(p) + target.sigLen > reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize)
        return false;

    for (std::size_t i = 0; i < target.sigLen; ++i)
        if (target.sig[i] >= 0 && p[i] != static_cast<std::uint8_t>(target.sig[i]))
            return false;
    return true;
}

bool Hook::Init(std::uintptr_t base, std::uint32_t maxHooks)
{
    const std::size_t size = (maxHooks * kSlot + 0xFFF) & ~static_cast<std::size_t>(0xFFF);
    SYSTEM_INFO sys{};
    GetSystemInfo(&sys);
    const std::uintptr_t step = sys.dwAllocationGranularity;

    // Walk down from the module. 1 GB keeps every byte of the exe within a signed 32-bit jump.
    const std::uintptr_t lowest = base > 0x40000000 ? base - 0x40000000 : step;
    for (std::uintptr_t at = (base - step) & ~(step - 1); at > lowest; at -= step) {
        MEMORY_BASIC_INFORMATION info{};
        if (!VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof(info)))
            break;
        if (info.State != MEM_FREE || info.RegionSize < size)
            continue;
        if (void* mem = VirtualAlloc(reinterpret_cast<void*>(at), size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) {
            g_pool = static_cast<std::uint8_t*>(mem);
            g_size = size;
            g_used = 0;
            return true;
        }
    }
    return false;
}

void* Hook::Install(std::uintptr_t base, const Target& target, void* replacement)
{
    if (!g_pool || g_used + kSlot > g_size || target.steal < 5 || kJmpAbs * 2 + target.steal > kSlot)
        return nullptr;

    auto* site = reinterpret_cast<std::uint8_t*>(base + target.rva);
    std::uint8_t* relay = g_pool + g_used;
    std::uint8_t* original = relay + kJmpAbs;

    const std::intptr_t disp = relay - (site + 5);
    if (disp != static_cast<std::int32_t>(disp))
        return nullptr;

    std::int32_t moved = 0;
    if (target.ripAt) {
        std::int32_t rel32;
        std::memcpy(&rel32, site + target.ripAt, sizeof(rel32));
        const std::intptr_t wanted = rel32 + (site - original);
        moved = static_cast<std::int32_t>(wanted);
        if (wanted != moved)
            return nullptr;
    }

    WriteJmpAbs(relay, reinterpret_cast<std::uintptr_t>(replacement));
    std::memcpy(original, site, target.steal);
    if (target.ripAt)
        std::memcpy(original + target.ripAt, &moved, sizeof(moved));
    WriteJmpAbs(original + target.steal, reinterpret_cast<std::uintptr_t>(site) + target.steal);

    DWORD old = 0;
    if (!VirtualProtect(site, target.steal, PAGE_EXECUTE_READWRITE, &old))
        return nullptr;
    const auto rel = static_cast<std::int32_t>(disp);
    site[0] = 0xE9;
    std::memcpy(site + 1, &rel, sizeof(rel));
    std::memset(site + 5, 0x90, target.steal - 5);
    VirtualProtect(site, target.steal, old, &old);

    FlushInstructionCache(GetCurrentProcess(), site, target.steal);
    FlushInstructionCache(GetCurrentProcess(), relay, kSlot);
    g_used += kSlot;
    return original;
}

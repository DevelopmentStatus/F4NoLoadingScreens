#pragma once
#include <cstddef>
#include <cstdint>

// A function in the game that we detour.
struct Target
{
    const char*  name;
    std::uint32_t rva;
    std::uint32_t steal;  // whole instructions moved out of the way, at least 5 bytes
    const short* sig;     // -1 = any byte
    std::size_t  sigLen;
    std::uint32_t ripAt = 0;   // where the moved bytes hold an address relative to themselves, and
    std::uint32_t ripEnd = 0;  // where that instruction ends. 0 = nowhere
};

namespace Hook
{
    // True if the bytes at base+rva are the ones the signature expects.
    bool Matches(std::uintptr_t base, const Target& target);

    // True if another plugin already detoured the target with a 5-byte jump and the rest of the signature still
    // matches. Install then puts the replacement in front, and "the original" is the other plugin's hook.
    bool MatchesDetoured(std::uintptr_t base, const Target& target);

    // Reserves executable memory within rel32 range of the module.
    bool Init(std::uintptr_t base, std::uint32_t maxHooks);

    // Redirects the target to `replacement` and returns a pointer that calls the original,
    // or nullptr (nothing changed) on failure.
    void* Install(std::uintptr_t base, const Target& target, void* replacement);
}

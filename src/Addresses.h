#pragma once
#include <cstddef>
#include <cstdint>

// Everything that differs between game versions. Each build of the plugin supports one version, picked in CMakeLists.txt.

// A function we call, and a place where the game calls it. Checking the call proves the address.
struct CallCheck
{
    std::uint32_t site;
    std::uint32_t function;
};

#ifdef GAME_1_10_163
#include "Addresses_1_10_163.h"
#include "Signatures_1_10_163.h"
#else
#include "Addresses_1_11_240.h"
#include "Signatures.h"
#endif

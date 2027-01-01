#pragma once
#include "Game.h"

// Loads the areas behind the nearest doors in the background, using the game's own low-priority loader.
// Unlike the game's preloader (off by default), it never throws out interiors you have visited.
namespace Preload
{
    extern const CallCheck kCalls[11];

    // From PlayerCharacter::Update, where the game runs its own preloader.
    void Update(const void* player);

    // True once an interior and the models in it are in memory.
    bool IsReady(const void* cell);

    // Asks for an interior to be loaded in the background. Repeated requests are ignored for a while.
    void Request(void* cell);

    // The same for the cells around a position outside. CanRequest: the game can load them without first throwing out
    // the world it has, and it keeps them centred on that position.
    bool IsReady(const void* world, const float* position);
    bool CanRequest(const void* world);
    void Request(void* world, const float* position);

    // The interiors the game is keeping, for the log.
    void LogBuffer(const char* when);
}

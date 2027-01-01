#pragma once

struct IDXGISwapChain;

// Keeps a GPU copy of the last good frame and puts it on screen in place of whatever is drawn during a load.
// Call from the thread that presents, just before Present.
namespace FrameHold
{
    // Saves the frame about to be shown.
    bool Capture(IDXGISwapChain* swapChain);

    // Overwrites the frame about to be shown with the saved one.
    // False if nothing is saved, or the screen size or format changed since.
    bool Restore(IDXGISwapChain* swapChain);
}

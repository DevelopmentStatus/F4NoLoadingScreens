#pragma once
#include <Windows.h>

// The game's IFadeDoneCallback: what to do once a fade has finished.
struct FadeCallback
{
    virtual void Destroy(unsigned int flags) = 0;
    virtual void Run() = 0;
    volatile long refs;
};

// What the fader does when a fade ends, minus the fade. New callbacks arrive with zero references.
inline void RunNow(FadeCallback* callback)
{
    InterlockedIncrement(&callback->refs);
    callback->Run();
    if (InterlockedDecrement(&callback->refs) == 0)
        callback->Destroy(1);
}

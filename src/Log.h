#pragma once

namespace Log
{
    // Documents\My Games\Fallout4\F4SE\F4NoLoadingScreens.log, replaced on every start.
    bool Open();

    // Thread-safe, flushed per line so the log survives a crash.
    void Line(const char* format, ...);

    // Milliseconds since Open().
    double Now();
}

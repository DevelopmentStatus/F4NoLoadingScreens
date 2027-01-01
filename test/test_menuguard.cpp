// The loading thread and the scripts must never be inside the menus together, and the loading thread must not wait.
#include "MenuGuard.h"
#include <atomic>
#include <cstdio>
#include <thread>

int main()
{
    using namespace std::chrono;
    MenuGuard        guard;
    std::atomic<int> inside{ 0 }, overlaps{ 0 }, skipped{ 0 }, turns{ 0 };
    std::atomic<bool> stop{ false };
    long long        slowestSkip = 0;
    const auto use = [&](microseconds time) {
        if (++inside != 1)
            ++overlaps;
        std::this_thread::sleep_for(time);
        --inside;
    };
    std::thread loading([&] {
        while (!stop) {
            const auto start = steady_clock::now();
            if (guard.LoadingThread([&] { use(microseconds(200)); })) {
                ++turns;
            } else {
                ++skipped;
                slowestSkip = (std::max)(slowestSkip, static_cast<long long>(duration_cast<milliseconds>(steady_clock::now() - start).count()));
            }
            std::this_thread::yield();
        }
    });
    bool guarded = true;
    for (int i = 0; i < 100; ++i) {
        guarded = guard.Scripts([&] { use(milliseconds(3)); }) && guarded;
        std::this_thread::sleep_for(milliseconds(2));
    }
    stop = true;
    loading.join();
    std::printf("overlaps %d, turns %d, skipped %d, slowest skip %lld ms, guarded %d\n", overlaps.load(), turns.load(), skipped.load(), slowestSkip, guarded);
    const bool ok = overlaps == 0 && turns > 0 && skipped > 0 && slowestSkip < 50 && guarded;
    std::puts(ok ? "ALL PASSED" : "FAILED");
    return ok ? 0 : 1;
}

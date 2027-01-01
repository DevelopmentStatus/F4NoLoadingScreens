#pragma once
#include <atomic>
#include <chrono>
#include <mutex>

// While the game loads, one thread animates the menus while another runs scripts for a moment. Scripts can change those
// menus (F4SE's UI functions), and Scaleform crashes when two threads use one movie. The unmodified game allows this.
// Scripts get the menus for as long as they run. The loading thread never waits: it skips its turn, which nobody
// sees because the held picture is on screen.
class MenuGuard
{
public:
    template <class Work>
    bool LoadingThread(Work&& work)
    {
        if (_scripts > 0)
            return false;  // also while they wait: otherwise this thread could take the menus again and again
        std::unique_lock lock(_menus, std::try_to_lock);
        if (!lock)
            return false;
        work();
        return true;
    }

    // Waits for the loading thread to finish its turn. Gives up after a while rather than hang the game.
    template <class Work>
    bool Scripts(Work&& work)
    {
        ++_scripts;
        std::unique_lock lock(_menus, std::chrono::seconds(2));
        work();
        --_scripts;
        return lock.owns_lock();
    }

private:
    std::timed_mutex _menus;
    std::atomic<int> _scripts{ 0 };
};

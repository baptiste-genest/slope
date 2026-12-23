#ifndef SHOWCLOCK_H
#define SHOWCLOCK_H

#include "libslope.h"
#include <optional>

namespace slope {

// Clock used by all the animations. When it is paused and resumed, it continues from the same time.
class ShowClock {
public:
    static TimeStamp now() { return stopped ? *stopped : Time::now() - behind; }
    // Seconds between A and now on this clock.
    static TimeTypeSec since(const TimeStamp& A) { return TimeBetween(A, now()); }

    static bool paused() { return stopped.has_value(); }
    static void pause() { stopped = now(); }
    static void resume() {
        if (stopped)
            behind = Time::now() - *stopped;
        stopped.reset();
    }
    static void toggle() { paused() ? resume() : pause(); }

private:
    static inline std::optional<TimeStamp> stopped;
    static inline Time::duration behind{0};
};

} // namespace slope

#endif // SHOWCLOCK_H

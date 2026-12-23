// The keyframe queries of a TimeObject : when the boolean ones step across a
// slide change, and that they read the same whether a primitive is settled,
// arriving or leaving.
#include "slope.h"
#include "content/core/TimeObject.h"

#include <algorithm>
#include <iostream>
#include <map>

using namespace slope;

static int failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::cerr << "CHECK FAILED: " #cond " at " << __FILE__ << ":"    \
                      << __LINE__ << std::endl;                              \
            failures++;                                                      \
        }                                                                    \
    } while (0)

// the show sitting `progress` into the change from slide n-1 into slide n
static TimeObject at(int n, parameter progress)
{
    TimeObject t;
    t.absolute_frame_number = n;
    t.slide_progress = progress;
    t.transition_parameter = progress;
    return t;
}

int main()
{
    static const std::map<std::string, int> kf{{"a", 2}, {"b", 3}};
    TimeObject::keyframes = &kf;

    // ── the tests change at the click, for the whole transition ──────────
    for (parameter p : {0.0, 0.25, 0.75, 1.0}) {
        const TimeObject t = at(3, p);
        CHECK(t.shownFrame() == 3);
        CHECK(t.atKeyframe("b") && !t.atKeyframe("a"));
        CHECK(t.afterKeyframe("b") && !t.beforeKeyframe("b"));
        CHECK(t.slidesSinceKeyframe("a") == 1);
        CHECK(!at(2, p).afterKeyframe("b") && at(2, p).beforeKeyframe("b"));
    }

    // ── an animation inside a test starts without a jump ─────────────────
    // secondsSinceKeyframe and sinceKeyframe are 0 when the test becomes true
    {
        const std::map<int, TimeTypeSec> times{{2, 0}, {3, 2}};
        TimeObject::slide_times = &times;
        for (int i = 0; i <= 10; i++) {
            TimeObject t = at(3, i / parameter(10));
            t.from_begin = 2 + i / TimeTypeSec(10);
            CHECK(t.afterKeyframe("b"));
            CHECK(std::abs(t.secondsSinceKeyframe("b") - i / TimeTypeSec(10)) < 1e-6);
            CHECK((t.sinceKeyframe("b") == 0) == (i == 0));
        }
        TimeObject::slide_times = nullptr;
    }

    // ── settled is unambiguous, whichever slide ──────────────────────────
    for (int n = 0; n < 5; n++)
        CHECK(at(n, 1.0).shownFrame() == n);

    // ── an unknown name is never reached, in either direction ────────────
    CHECK(!at(3, 1.0).afterKeyframe("nope"));
    CHECK(!at(3, 1.0).beforeKeyframe("nope"));
    CHECK(at(3, 1.0).slidesSinceKeyframe("nope") == TimeObject::keyframe_unreached);

    // ── the queries do not depend on which path draws the primitive ──────
    // Primitive::intro and ::outro overwrite transition_parameter with the
    // primitive's own half-ramp, which used to drag the keyframe queries with
    // it. slide_progress is the deck wide reading and stays put.
    for (parameter p : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const TimeObject settled = at(3, p);
        TimeObject arriving = settled;   // second half of the change, 0 -> 1
        arriving.transition_parameter = 2*p - 1;
        TimeObject leaving = settled;    // first half, 0 -> 1
        leaving.transition_parameter = 2*p;

        CHECK(arriving.shownFrame() == settled.shownFrame());
        CHECK(leaving.shownFrame() == settled.shownFrame());
        CHECK(arriving.slidePosition() == settled.slidePosition());
        CHECK(leaving.slidePosition() == settled.slidePosition());
        CHECK(arriving.duringKeyframe("b") == settled.duringKeyframe("b"));
        CHECK(leaving.sinceKeyframe("a") == settled.sinceKeyframe("a"));
    }

    // ── slidePosition slides, it does not jump ───────────────────────────
    CHECK(at(3, 0.0).slidePosition() == 2);
    CHECK(at(3, 1.0).slidePosition() == 3);
    // neighbouring windows sum to 1 across the change, so a blend of the two
    // states is continuous
    for (parameter p : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const TimeObject t = at(3, p);
        CHECK(std::abs(t.duringKeyframe("a") + t.duringKeyframe("b") - 1) < 1e-6);
    }

    // ── a skipped keyframe is passed between slides 1 and 2 ──────────────
    static const std::map<std::string, int> sk{
        {"one", 1}, {"two", 2}, {"four", 4},
        {"s", TimeObject::skippedBefore(2)}, {"s2", TimeObject::skippedBefore(2)},
        {"s4", TimeObject::skippedBefore(4)}, {"start", TimeObject::skippedBefore(0)}};
    TimeObject::keyframes = &sk;
    for (int n = 0; n < 6; n++) {
        const TimeObject t = at(n, 1.0);
        CHECK(t.afterKeyframe("s") == (n >= 2));
        CHECK(t.beforeKeyframe("s") == (n < 2));
        CHECK(!t.atKeyframe("s"));
        CHECK(t.slidesSinceKeyframe("s") == (n < 2 ? n - 2 : n - 1));
        CHECK(t.afterKeyframe("start") && t.slidesSinceKeyframe("start") == n + 1);
        for (parameter p : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const TimeObject u = at(n, p);
            CHECK(u.duringKeyframe("s") == 0);
            CHECK(u.duringKeyframe("s", "s2") == 0);
            CHECK(u.sinceKeyframe("s") == u.sinceKeyframe("two"));
            // windows with one or both ends skipped, in either order
            CHECK(u.duringKeyframe("one", "s") == u.duringKeyframe("one"));
            CHECK(u.duringKeyframe("s", "two") == u.duringKeyframe("two"));
            CHECK(u.duringKeyframe("two", "s") == u.duringKeyframe("two"));
            CHECK(u.duringKeyframe("s", "four") == u.duringKeyframe("two", std::string("four")));
        }
        // a literal second name is a name, not the sequential flag
        for (parameter p : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            const TimeObject u = at(n, p);
            const std::string one = "one", four = "four";
            CHECK(u.duringKeyframe("one", "four") == u.duringKeyframe(one, four));
            CHECK(u.duringKeyframe(one, "four") == u.duringKeyframe(one, four));
            CHECK(u.duringKeyframe("one", "four", true) == u.duringKeyframe(one, four, true));
            CHECK(u.duringKeyframe("one", true) == u.duringKeyframe("one", one, true));
        }
        CHECK((t.duringKeyframe("s", "s4") == 1) == (n == 2 || n == 3));
    }

    std::cout << (failures ? "FAILED" : "ok") << std::endl;
    return failures ? 1 : 0;
}

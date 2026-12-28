#include "../src/core/display_meter.hpp"
#include "../src/core/frame_meter.hpp"
#include "../src/core/state_filter.hpp"

#include <cstdio>

using namespace p4im;

namespace {
bool ok = true;

void check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    ok = false;
}

PlayerFrame idleFrame() {
    PlayerFrame f;
    f.actionable = true;
    f.common = true;
    f.stateBlacklisted = true;
    return f;
}
}  // namespace

int main() {
    {
        FrameMeter meter(200);
        // P1 attacks 4 frames, active for 3, recovers for 10; P2 blocks 16.
        for (int f = 0; f < 30; ++f) {
            PlayerFrame a, b;
            if (f <= 3) a.actionable = false;
            else if (f <= 6) {
                a.actionable = false;
                a.hitboxActive = true;
            } else if (f <= 16) {
                a.actionable = false;
            }
            if (f >= 4 && f <= 19) {
                b.actionable = false;
                b.blockstun = true;
            }
            meter.push(a, b);
        }
        const auto advantage = meter.advantage();
        check(advantage && *advantage == 3, "frame advantage");
    }

    {
        DisplayMeter display;
        auto projectile = [](bool hit, bool entity, bool actionable) {
            PlayerFrame f;
            f.stateName = "TestProjectile";
            f.actionable = actionable;
            f.hitboxActive = hit;
            f.entityActive = entity;
            return f;
        };
        for (int i = 0; i < 4; ++i)
            display.push(projectile(false, false, false), idleFrame());
        for (int i = 0; i < 3; ++i)
            display.push(projectile(true, true, false), idleFrame());
        for (int i = 0; i < 2; ++i)
            display.push(projectile(false, false, false), idleFrame());
        display.push(projectile(false, false, true), idleFrame());
        const auto move = display.displayMove(0);
        check(move && move->startup == 5 && move->active == 0 && move->recovery == 5,
              "projectile display");
    }

    {
        FrameMeter meter(200);
        for (int f = 0; f < 20; ++f) {
            PlayerFrame a, b;
            a.actionable = f >= 9;
            a.hitboxActive = f >= 4 && f <= 5;
            b.actionable = !(f >= 4 && f <= 15);
            b.blockstun = f >= 4 && f <= 15;
            a.displayedMove = f >= 10 && f <= 13;
            meter.push(a, b);
        }
        const auto advantage = meter.advantage();
        check(advantage && *advantage == 2, "displayed movement advantage");
    }

    {
        check(isBlacklistedMovement("CmnActFWalk"), "walk state filter");
        check(isBlacklistedMovement("CmnActBWalk"), "back walk state filter");

        DisplayMeter display;
        MoveDisplayOptions options;
        options.enabled[6] = true;
        display.setMoveOptions(options);

        PlayerFrame walk;
        walk.stateName = "CmnActFWalk";
        walk.actionable = true;
        walk.common = true;
        walk.stateBlacklisted = isBlacklisted(walk.stateName);
        walk.stateBlacklistedMovement = isBlacklistedMovement(walk.stateName);
        display.pushColumn(walk, idleFrame(), true, true);
        check(display.lastMoveVisible(0), "walk movement display");
    }

    if (ok) std::puts("ok");
    return ok ? 0 : 1;
}

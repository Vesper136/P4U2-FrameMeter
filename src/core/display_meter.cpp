#include "display_meter.hpp"

#include <algorithm>

#include "state_filter.hpp"

namespace p4im {

// ---------------------------------------------------------------- hitstop

void HitstopGate::reset() {
    for (int p = 0; p < 2; ++p) {
        lastAnim_[p] = -1;
        lastHs_[p] = 0;
        lastState_[p].clear();
        lastStun_[p] = false;
    }
    lastAnyHitstop_ = false;
}

bool HitstopGate::realFrame(int p, const PlayerFrame& f, bool prevAnyHitstop) {
    const int hs = f.hitstopFrames;
    const bool animChanged = f.animationFrame != lastAnim_[p];
    const bool increased = hs > lastHs_[p];
    const bool newStun = (f.blockstun || f.hitstun) && !lastStun_[p];
    bool real;

    if (hs > 0) {
        // Contact frame that starts hitstop, or the defender's first
        // Blockstun/Hitstun frame one raw tick after the attacker's hitstop
        // began. Metadata changes during an ongoing hitstop remain duplicates.
        real = animChanged && (!prevAnyHitstop || (increased && (f.hitboxActive || newStun)));
    } else {
        const bool newAttack = !f.stateName.empty() && !f.common && f.stateName != lastState_[p];
        real = newAttack || !(lastHs_[p] > 0 && !animChanged);
    }

    lastAnim_[p] = f.animationFrame;
    lastHs_[p] = hs;
    lastStun_[p] = f.blockstun || f.hitstun;
    if (real && !f.stateName.empty()) lastState_[p] = f.stateName;
    return real;
}

bool HitstopGate::classify(const PlayerFrame& p1, const PlayerFrame& p2, bool& real1, bool& real2) {
    const bool prev = lastAnyHitstop_;
    real1 = realFrame(0, p1, prev);
    real2 = realFrame(1, p2, prev);
    lastAnyHitstop_ = p1.hitstopFrames > 0 || p2.hitstopFrames > 0;
    return real1 || real2;
}

// ---------------------------------------------------------------- timeline

void TimelineBar::clear() {
    columns_.clear();
    dropped_ = 0;
}

std::shared_ptr<TimelineColumn> TimelineBar::appendColumn(const std::shared_ptr<TimelineColumn>& col) {
    columns_.push_back(col);
    while (columns_.size() > kCapacity) {
        columns_.pop_front();
        ++dropped_;
    }
    return col;
}

std::shared_ptr<TimelineColumn> TimelineBar::appendIdleTail() {
    auto col = std::make_shared<TimelineColumn>();
    col->has[0] = col->has[1] = true;
    col->kind[0] = col->kind[1] = FrameKind::Idle;
    return appendColumn(col);
}

MeterView TimelineBar::view() const {
    MeterView v;
    v.ready = !columns_.empty();
    v.fixed = true;
    if (columns_.empty()) return v;

    const uint64_t total = dropped_ + columns_.size();
    const uint64_t page = ((total - 1) / MeterView::kCells) * MeterView::kCells;
    const int progress = static_cast<int>(total - page);
    if (total > MeterView::kCells && progress < MeterView::kCells) v.pageProgress = progress;

    for (size_t i = 0; i < columns_.size(); ++i) {
        const uint64_t at = dropped_ + i;
        if (total - at > MeterView::kCells) continue;
        const int pos = static_cast<int>(at % MeterView::kCells);
        const bool old = at < page;
        const auto& col = columns_[i];
        for (int p = 0; p < 2; ++p) {
            if (!col->has[p]) continue;
            auto& c = v.cells[p][pos];
            c.used = true;
            c.old = old;
            c.kind = col->kind[p];
            c.count = col->count[p];
            c.inv = 0;
        }
    }
    return v;
}

// ---------------------------------------------------------------- page/tail

namespace DisplayTimeline {

int normalTail(int64_t idleFrames) {
    return static_cast<int>(std::min<int64_t>(kNormalTailCap, idleFrames / 2));
}

void applyPageWrap(MeterView& view, bool resting) {
    if (resting) return;
    const int progress = view.pageProgress;
    if (progress <= 0 || progress >= MeterView::kCells) return;
    const int end = std::min(MeterView::kCells, progress + kPageGapCells);
    for (int p = 0; p < 2; ++p) {
        for (int i = progress; i < end; ++i) {
            auto& c = view.cells[p][i];
            c.used = false;
            c.old = false;
            c.count = 0;
            c.inv = 0;
        }
    }
}

void applyTailAlignment(MeterView& view, bool resting, int64_t idleFrames) {
    if (!resting) return;
    int end = 0, last0 = -1, last1 = -1;
    for (int i = 0; i < MeterView::kCells; ++i) {
        const auto& c1 = view.cells[0][i];
        const auto& c2 = view.cells[1][i];
        if (c1.used && !c1.old) last0 = i;
        if (c2.used && !c2.old) last1 = i;
        if ((c1.used && !c1.old) || (c2.used && !c2.old)) end = i + 1;
    }
    if (end == 0) return;

    const int endExclusive = std::min(MeterView::kCells, end + normalTail(idleFrames));
    int start0 = last0 < 0 ? 0 : last0 + 1;
    int start1 = last1 < 0 ? 0 : last1 + 1;
    if (start0 > endExclusive) start0 = endExclusive;
    if (start1 > endExclusive) start1 = endExclusive;
    const int oldStart = view.pageProgress > 0
        ? std::min(MeterView::kCells, view.pageProgress + kPageGapCells)
        : MeterView::kCells;

    for (int p = 0; p < 2; ++p) {
        const int start = p == 0 ? start0 : start1;
        for (int i = 0; i < MeterView::kCells; ++i) {
            auto& c = view.cells[p][i];
            if (i >= endExclusive) {
                if (i >= oldStart && c.used && c.old) {
                    // Old-page cells beyond the fixed wrap gap stay visible.
                } else {
                    c.used = false;
                    c.count = 0;
                    c.old = false;
                }
            } else if (i >= start || !c.used) {
                c.used = true;
                c.kind = FrameKind::Idle;
                c.count = 0;
                c.old = false;
                c.inv = 0;
            }
        }
    }
}

void fillShortRow(MeterView& view) {
    for (int i = 0; i < MeterView::kCells; ++i) {
        auto& c0 = view.cells[0][i];
        auto& c1 = view.cells[1][i];
        if (c0.used && !c1.used) {
            c1.used = true;
            c1.kind = FrameKind::Idle;
            c1.count = 0;
            c1.old = c0.old;
            c1.inv = 0;
        } else if (c1.used && !c0.used) {
            c0.used = true;
            c0.kind = FrameKind::Idle;
            c0.count = 0;
            c0.old = c1.old;
            c0.inv = 0;
        }
    }
}

}  // namespace DisplayTimeline

// ---------------------------------------------------------------- display meter

DisplayMeter::DisplayMeter() : lane0_(480, true), lane1_(480, true), dummy_(makeDummy()) {}

PlayerFrame DisplayMeter::makeDummy() {
    PlayerFrame f;
    f.actionable = true;
    f.common = true;
    f.stateBlacklisted = true;
    f.hp = 1000;
    return f;
}

void DisplayMeter::clear() {
    lane0_.clear();
    lane1_.clear();
    bar_.clear();
    idleFrames_ = 0;
    resting_ = false;
    lastVisible_[0] = lastVisible_[1] = false;
    lastMoveVisible_[0] = lastMoveVisible_[1] = false;
    lastKind_[0] = lastKind_[1] = FrameKind::Idle;
    moveTrack_[0] = MoveTrack{};
    moveTrack_[1] = MoveTrack{};
    resetRuns();
}

void DisplayMeter::setMoveOptions(const MoveDisplayOptions& options) {
    moveOptions_ = options;
}

bool DisplayMeter::isSuppressed(const PlayerFrame& f) {
    return f.stateBlacklisted && !f.hitboxActive && !f.hitstun && !f.blockstun;
}

FrameKind DisplayMeter::laneKind(int p) const {
    const auto& row = p == 0 ? lane0_.row(0) : lane1_.row(1);
    return row.empty() ? FrameKind::Idle : row.back();
}

MoveKind DisplayMeter::classifyMove(int p, const PlayerFrame& f) {
    MoveTrack& t = moveTrack_[p];
    const std::string& n = f.stateName;
    const bool jump = startsWithAny(n, {"CmnActJumpEx"});
    const bool newState = n != t.lastState;

    // Observed P4AU transition: a double jump re-enters
    // CmnActJumpExUpper from UpperToTop, Top or Down. A normal takeoff enters
    // Upper only from CmnActJumpExTakeOff.
    if (jump) {
        if (n == "CmnActJumpExTakeOff" && !t.inJump) t.doubleJump = false;
        if (newState && n == "CmnActJumpExTakeOff" && t.inJump) t.doubleJump = true;
        if (newState && n == "CmnActJumpExUpper" && t.inJump &&
            t.lastState != "CmnActJumpExTakeOff") {
            t.doubleJump = true;
        }
        if (newState && t.inJump &&
            (n == "CmnActJumpExTopToUpper" || n == "CmnActJumpExDownToTop")) {
            t.doubleJump = true;
        }
    }
    if (n == "CmnActJumpLanding" || n == "CmnActLandingStiff") t.doubleJump = false;

    MoveKind kind = MoveKind::None;
    if (startsWithAny(n, {"CmnActFDash"})) kind = MoveKind::Dash;
    else if (startsWithAny(n, {"CmnActBDash"})) kind = MoveKind::Backstep;
    else if (startsWithAny(n, {"CmnActAirFDash", "CmnActAirBDash"})) kind = MoveKind::AirDash;
    else if (n == "CmnActSurinuke") kind = MoveKind::ForwardDodge;
    else if (n == "CmnActFWalk") kind = MoveKind::WalkForward;
    else if (n == "CmnActBWalk") kind = MoveKind::WalkBackward;
    else if (jump) kind = t.doubleJump ? MoveKind::DoubleJump : MoveKind::Jump;

    t.lastState = n;
    t.inJump = jump;
    return kind;
}

std::optional<MoveSummary> DisplayMeter::lastMove(int player) const {
    return player == 0 ? lane0_.lastMove(0) : lane1_.lastMove(1);
}

std::optional<MoveSummary> DisplayMeter::displayMove(int player) const {
    return player == 0 ? lane0_.displayMove(0) : lane1_.displayMove(1);
}

MeterView DisplayMeter::view() const {
    return bar_.view();
}

MeterView DisplayMeter::renderView() const {
    MeterView v = view();
    DisplayTimeline::applyTailAlignment(v, resting_, idleFrames_);
    DisplayTimeline::fillShortRow(v);
    DisplayTimeline::applyPageWrap(v, resting_);
    return v;
}

void DisplayMeter::resetRuns() {
    for (auto& run : runs_) {
        run.has = false;
        run.count = 0;
        run.last.reset();
    }
}

void DisplayMeter::resetBar() {
    bar_.clear();
    resetRuns();
}

void DisplayMeter::onRealEvent(int p, FrameKind kind, bool visible, const std::shared_ptr<TimelineColumn>& col) {
    Run& run = runs_[p];
    if (!visible) {
        run.has = false;
        return;
    }
    if (run.has && run.kind == kind) {
        if (run.last) run.last->count[p] = 0;
        ++run.count;
        if (col) col->count[p] = run.count;
        run.last = col;
        return;
    }
    if (run.has && run.kind == FrameKind::Startup && kind == FrameKind::Active && run.last)
        ++run.last->count[p];
    run.has = true;
    run.kind = kind;
    run.count = 1;
    run.last = col;
    if (col) col->count[p] = 1;
}

void DisplayMeter::onHoldCell(int p, FrameKind kind, const std::shared_ptr<TimelineColumn>& col) {
    Run& run = runs_[p];
    if (!run.has || run.kind != kind) return;
    if (run.last) run.last->count[p] = 0;
    if (col) col->count[p] = run.count;
    run.last = col;
}

void DisplayMeter::push(const PlayerFrame& p1, const PlayerFrame& p2) {
    pushColumn(p1, p2, true, true);
}

void DisplayMeter::pushColumn(const PlayerFrame& p1, const PlayerFrame& p2, bool real1, bool real2) {
    if (!real1 && !real2) return;

    if (real1) lane0_.push(p1, dummy_);
    if (real2) lane1_.push(dummy_, p2);

    const FrameKind k1 = laneKind(0);
    const FrameKind k2 = laneKind(1);
    const MoveKind move1 = real1 ? classifyMove(0, p1) : MoveKind::None;
    const MoveKind move2 = real2 ? classifyMove(1, p2) : MoveKind::None;
    const bool attackVisible1 = real1 && !isSuppressed(p1) && k1 != FrameKind::Idle;
    const bool attackVisible2 = real2 && !isSuppressed(p2) && k2 != FrameKind::Idle;
    const bool moveVisible1 = real1 && !attackVisible1 && moveOptions_.on(move1);
    const bool moveVisible2 = real2 && !attackVisible2 && moveOptions_.on(move2);
    const bool visible1 = attackVisible1 || moveVisible1;
    const bool visible2 = attackVisible2 || moveVisible2;
    if (real1) lastMoveVisible_[0] = moveVisible1;
    if (real2) lastMoveVisible_[1] = moveVisible2;
    const FrameKind kind1 = moveVisible1 ? FrameKind::Move : k1;
    const FrameKind kind2 = moveVisible2 ? FrameKind::Move : k2;
    const bool oldVisible1 = lastVisible_[0];
    const bool oldVisible2 = lastVisible_[1];
    const bool holdVisible1 = !real1 && oldVisible1;
    const bool holdVisible2 = !real2 && oldVisible2;
    if (real1) {
        lastVisible_[0] = visible1;
        if (visible1) lastKind_[0] = kind1;
    }
    if (real2) {
        lastVisible_[1] = visible2;
        if (visible2) lastKind_[1] = kind2;
    }

    const bool bothIdle = k1 == FrameKind::Idle && k2 == FrameKind::Idle &&
                          !p1.stateBlacklistedMovement && !p2.stateBlacklistedMovement;
    if (bothIdle) {
        ++idleFrames_;
        resting_ = true;
        if (real1) onRealEvent(0, k1, false, nullptr);
        if (real2) onRealEvent(1, k2, false, nullptr);
        return;
    }

    if (!visible1 && !visible2 && !holdVisible1 && !holdVisible2) {
        if (real1) onRealEvent(0, k1, false, nullptr);
        if (real2) onRealEvent(1, k2, false, nullptr);
        return;
    }

    const bool lateNow = (real1 && lane0_.lastPushWasLate()) || (real2 && lane1_.lastPushWasLate());
    if (idleFrames_ > 0 && bar_.hasFrames()) {
        if (lateNow) {
            for (int64_t i = 0; i < idleFrames_; ++i) bar_.appendIdleTail();
        } else if (idleFrames_ < kIdleResetFrames) {
            const int tail = DisplayTimeline::normalTail(idleFrames_);
            for (int i = 0; i < tail; ++i) bar_.appendIdleTail();
        } else {
            resetBar();
        }
    } else if (idleFrames_ >= kIdleResetFrames && !lateNow) {
        resetBar();
    }

    auto col = std::make_shared<TimelineColumn>();
    if (visible1) {
        col->has[0] = true;
        col->kind[0] = kind1;
    } else if (!real1 && holdVisible1) {
        col->has[0] = true;
        col->kind[0] = lastKind_[0];
    }
    if (visible2) {
        col->has[1] = true;
        col->kind[1] = kind2;
    } else if (!real2 && holdVisible2) {
        col->has[1] = true;
        col->kind[1] = lastKind_[1];
    }
    bar_.appendColumn(col);

    if (real1) onRealEvent(0, kind1, visible1, col);
    else if (holdVisible1) onHoldCell(0, lastKind_[0], col);
    if (real2) onRealEvent(1, kind2, visible2, col);
    else if (holdVisible2) onHoldCell(1, lastKind_[1], col);
    idleFrames_ = 0;
    resting_ = false;
}

}  // namespace p4im

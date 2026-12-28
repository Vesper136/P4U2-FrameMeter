// Built-in display timeline for the frame meter. This is the C++ port of the
// external overlay's v1.21 logic: hitstop repeats are classified per player,
// the original time columns are preserved, and the visible 120-cell bar is a
// filtered view of those columns. Counts only ever count real frames.
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>

#include "frame_meter.hpp"

namespace p4im {

// Optional non-attack actions shown in the timeline. All options default off.
enum class MoveKind : uint8_t {
    None, Dash, Backstep, Jump, DoubleJump, AirDash, ForwardDodge, WalkForward, WalkBackward
};

struct MoveDisplayOptions {
    static constexpr int kCount = 8;
    bool enabled[kCount] = {};

    bool on(MoveKind kind) const {
        const int i = static_cast<int>(kind) - 1;
        return i >= 0 && i < kCount && enabled[i];
    }
    void set(MoveKind kind, bool value) {
        const int i = static_cast<int>(kind) - 1;
        if (i >= 0 && i < kCount) enabled[i] = value;
    }
};

class HitstopGate {
public:
    void reset();
    bool classify(const PlayerFrame& p1, const PlayerFrame& p2, bool& real1, bool& real2);
private:
    bool realFrame(int p, const PlayerFrame& f, bool prevAnyHitstop);
    int lastAnim_[2] = {-1, -1};
    int lastHs_[2] = {0, 0};
    std::string lastState_[2];
    bool lastStun_[2] = {false, false};
    bool lastAnyHitstop_ = false;
};

struct TimelineColumn {
    bool has[2] = {false, false};
    FrameKind kind[2] = {FrameKind::Idle, FrameKind::Idle};
    int count[2] = {0, 0};
};

class TimelineBar {
public:
    void clear();
    bool hasFrames() const { return !columns_.empty(); }
    std::shared_ptr<TimelineColumn> appendColumn(const std::shared_ptr<TimelineColumn>& col);
    std::shared_ptr<TimelineColumn> appendIdleTail();
    MeterView view() const;
private:
    std::deque<std::shared_ptr<TimelineColumn>> columns_;
    uint64_t dropped_ = 0;
    static constexpr size_t kCapacity = 480;
};

namespace DisplayTimeline {
constexpr int kPageGapCells = 6;
constexpr int kNormalTailCap = 6;
int normalTail(int64_t idleFrames);
void applyPageWrap(MeterView& view, bool resting);
void applyTailAlignment(MeterView& view, bool resting, int64_t idleFrames);
void fillShortRow(MeterView& view);
}  // namespace DisplayTimeline

class DisplayMeter {
public:
    static constexpr int64_t kIdleResetFrames = 20;

    DisplayMeter();
    void clear();
    void push(const PlayerFrame& p1, const PlayerFrame& p2);
    void pushColumn(const PlayerFrame& p1, const PlayerFrame& p2, bool real1, bool real2);
    void setMoveOptions(const MoveDisplayOptions& options);
    MeterView view() const;
    MeterView renderView() const;
    std::optional<MoveSummary> lastMove(int player) const;
    std::optional<MoveSummary> displayMove(int player) const;
    bool lastMoveVisible(int player) const { return lastMoveVisible_[player & 1]; }
    int64_t idleFrames() const { return idleFrames_; }
    bool resting() const { return resting_; }

private:
    struct Run {
        bool has = false;
        FrameKind kind = FrameKind::Idle;
        int count = 0;
        std::shared_ptr<TimelineColumn> last;
    };
    static PlayerFrame makeDummy();
    static bool isSuppressed(const PlayerFrame& f);
    FrameKind laneKind(int p) const;
    MoveKind classifyMove(int p, const PlayerFrame& f);
    void resetRuns();
    void resetBar();
    void onRealEvent(int p, FrameKind kind, bool visible, const std::shared_ptr<TimelineColumn>& col);
    void onHoldCell(int p, FrameKind kind, const std::shared_ptr<TimelineColumn>& col);

    struct MoveTrack {
        bool inJump = false;
        bool doubleJump = false;
        std::string lastState;
    };

    FrameMeter lane0_;
    FrameMeter lane1_;
    TimelineBar bar_;
    PlayerFrame dummy_;
    MoveDisplayOptions moveOptions_;
    MoveTrack moveTrack_[2];
    FrameKind lastKind_[2] = {FrameKind::Idle, FrameKind::Idle};
    bool lastVisible_[2] = {false, false};
    bool lastMoveVisible_[2] = {false, false};
    Run runs_[2];
    int64_t idleFrames_ = 0;
    bool resting_ = false;
};

}  // namespace p4im

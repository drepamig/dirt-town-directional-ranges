// The mod's decisions, with no game or Windows in them so tests/tests.cpp can run them.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

enum class Dir { Forward, Reverse };
struct Vec2 { double x, z; };
struct Ranges { int forward = -1; int reverse = -1; };   // 0-based; -1: not set

// Which way the machine is being driven. The lever says where the player wants to go; the direction follows once the
// machine has nearly stopped or has turned back, so a range never changes while it still rolls the other way. With the
// lever let go it stays, so a range picked while standing still is for the way the machine was driven last.
class DirectionTracker {
public:
    Dir update(float lever, Vec2 v, double dt) {
        const double speed = std::hypot(v.x, v.z);
        const bool turnedBack = v.x * rolling_.x + v.z * rolling_.z < 0;
        if (speed > kRolling) rolling_ = v;
        const bool wantsForward = lever > kDeadZone, wantsReverse = lever < -kDeadZone;
        const bool opposite = dir_ == Dir::Forward ? wantsReverse : wantsForward;
        if (opposite && (speed < kRolling || turnedBack)) dir_ = wantsReverse ? Dir::Reverse : Dir::Forward;
        return dir_;                                       // let go and stopped: still the way it was driven last
    }
    // For a machine whose lever is not known: `forwardSpeed` is its speed along the way it faces, below 0 in reverse.
    // Standing still for a moment counts as forward here, as nothing tells which way it will go next.
    Dir updateByMotion(double forwardSpeed, double dt) {
        if (forwardSpeed > kRolling) dir_ = Dir::Forward;
        else if (forwardSpeed < -kRolling) dir_ = Dir::Reverse;
        return settle(std::abs(forwardSpeed) < kStopped, dt);
    }
    void reset() { *this = DirectionTracker(); }

private:
    Dir settle(bool idle, double dt) {                     // standing idle for a moment: back to forward
        idle_ = idle ? idle_ + dt : 0;
        if (idle_ >= kIdleSeconds) dir_ = Dir::Forward;
        return dir_;
    }
    static constexpr float kDeadZone = 0.1f;
    static constexpr double kRolling = 0.25, kStopped = 0.1, kIdleSeconds = 0.5;   // m/s, m/s, s
    Dir dir_ = Dir::Forward;
    Vec2 rolling_{0, 0};   // the last velocity worth calling movement
    double idle_ = 0;
};

// A machine in the game's mod format names its own controls. The ones it is driven with are the axes whose ends are
// "reverse" and "forward" (a throttle, or two tracks); a mod that says "back" instead gets those, unless it has a
// reverse one as well, as a grader's blade pitch also goes back and forward. One bit per control in `shapes`.
struct ControlShape { bool axis; std::string_view back, forward; };
inline uint32_t travelControls(const ControlShape* shapes, int count) {
    auto is = [](std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (size_t i = 0; i < a.size(); i++) if ((a[i] | 0x20) != b[i]) return false;
        return true;
    };
    uint32_t reverse = 0, back = 0;
    for (int i = 0; i < count && i < 32; i++) {
        if (!shapes[i].axis || !is(shapes[i].forward, "forward")) continue;
        if (is(shapes[i].back, "reverse")) reverse |= 1u << i;
        else if (is(shapes[i].back, "back")) back |= 1u << i;
    }
    return reverse ? reverse : back;
}
// The lever of such a machine: its travel controls together, so two tracks forward are forward and opposite ones turn
// it on the spot. `values` holds one value per control, from -1 to 1.
inline float travelLever(uint32_t controls, const float* values) {
    float sum = 0;
    for (int i = 0; i < 32; i++) if (controls >> i & 1) sum += values[i];
    return sum > 1 ? 1 : sum < -1 ? -1 : sum;
}

struct Choice { int index; bool picked; };   // picked: the player just set a range

// Keeps the two ranges of the machine being driven. The game stays in charge of the range keys: when its index is not
// the one handed out last, the player picked it, and it counts for the direction being driven. `pressed` is the range
// asked for since the last update (-1: none): pressing the range the machine is already in changes nothing in the
// game, but it is a choice for this direction all the same.
// `full` hands out the top range instead, both ways. A range picked meanwhile wins until `full` has been off again.
class RangeKeeper {
public:
    void enter(Ranges remembered, int gameIndex, int count) {
        auto ok = [count](int i) { return i >= 0 && i < count; };
        ranges_.forward = ok(remembered.forward) ? remembered.forward : gameIndex;
        ranges_.reverse = ok(remembered.reverse) ? remembered.reverse : -1;
        last_ = gameIndex;
        pickWins_ = false;
    }
    Choice update(Dir dir, int gameIndex, int count, int pressed = -1, bool full = false) {
        const bool picked = (gameIndex != last_ || gameIndex == pressed) && gameIndex >= 0 && gameIndex < count;
        if (picked) (dir == Dir::Forward ? ranges_.forward : ranges_.reverse) = gameIndex;
        pickWins_ = full && (pickWins_ || picked);
        last_ = dir == Dir::Reverse && ranges_.reverse >= 0 ? ranges_.reverse : ranges_.forward;
        if (full && !pickWins_) last_ = count - 1;
        return {last_, picked};
    }
    Ranges ranges() const { return ranges_; }

private:
    Ranges ranges_;
    int last_ = -1;
    bool pickWins_ = false;
};

// Whether a dozer's blade is all the way up with the grade hold off. Lowering it has to go a little further than
// raising it, so a blade that sags or bounces on the way does not change the range back and forth.
class BladeWatch {
public:
    bool update(double liftDeg, double maxDeg, bool gradeHold) {
        up_ = !gradeHold && liftDeg >= maxDeg - (up_ ? kLowered : kRaised);
        return up_;
    }
    void reset() { up_ = false; }
    bool up() const { return up_; }

private:
    static constexpr double kRaised = 1, kLowered = 3;     // degrees below the highest point
    bool up_ = false;
};

// Finds the joint that lifts a dozer's blade in a machine mod, whatever it is called: the blade sits on a mount, the
// mount on an arm, and the arm on the hull (body 0) by a hinge. `edge` is the body the grade hold follows. -1: the
// machine is not built like that, as graders and loaders are not.
struct JointShape { bool hinge; int parent, child; };
inline int liftJoint(const JointShape* joints, int jointCount, const JointShape* mounts, int mountCount, int edge) {
    for (int m = 0; m < mountCount; m++)
        for (int j = 0; mounts[m].child == edge && j < jointCount; j++)
            if (joints[j].hinge && joints[j].parent == 0 && joints[j].child == mounts[m].parent) return j;
    return -1;
}

// "delivered_cat_d6xe" -> "Cat d6xe"
inline std::string displayName(std::string_view machineName) {
    constexpr std::string_view kDelivered = "delivered_";
    if (machineName.starts_with(kDelivered)) machineName.remove_prefix(kDelivered.size());
    if (machineName.empty()) return "Machine";
    std::string s(machineName);
    for (char& c : s) if (c == '_') c = ' ';
    if (s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

inline std::string noteText(std::string_view machineName, Ranges r) {
    return displayName(machineName) + ": forward " + std::to_string(r.forward + 1) + ", reverse "
         + (r.reverse >= 0 ? std::to_string(r.reverse + 1) : std::string("same"));
}

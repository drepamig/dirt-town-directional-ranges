// The mod's decisions, with no game or Windows in them so tests/tests.cpp can run them.
#pragma once
#include <cmath>
#include <string>
#include <string_view>

enum class Dir { Forward, Reverse };
struct Vec2 { double x, z; };
struct Ranges { int forward = -1; int reverse = -1; };   // 0-based; -1: not set

// Which way the machine is being driven. The lever says where the player wants to go; the direction follows once the
// machine has nearly stopped or has turned back, so a range never changes while it still rolls the other way.
class DirectionTracker {
public:
    Dir update(float lever, Vec2 v, double dt) {
        const double speed = std::hypot(v.x, v.z);
        const bool turnedBack = v.x * rolling_.x + v.z * rolling_.z < 0;
        if (speed > kRolling) rolling_ = v;
        const bool wantsForward = lever > kDeadZone, wantsReverse = lever < -kDeadZone;
        const bool opposite = dir_ == Dir::Forward ? wantsReverse : wantsForward;
        if (opposite && (speed < kRolling || turnedBack)) dir_ = wantsReverse ? Dir::Reverse : Dir::Forward;

        return settle(!wantsForward && !wantsReverse && speed < kStopped, dt);
    }
    // For a machine whose lever is not known: `forwardSpeed` is its speed along the way it faces, below 0 in reverse.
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

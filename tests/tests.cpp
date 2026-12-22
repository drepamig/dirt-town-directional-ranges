#include "builds.h"
#include "logic.h"
#include "range_memory.h"
#include "replace_file.h"
#include <cstdio>
#include <initializer_list>

static int g_failed = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED %s:%d  %s\n", __func__, __LINE__, #x); g_failed++; } } while (0)

static bool is(Choice c, int index, bool picked) { return c.index == index && c.picked == picked; }
static bool is(Ranges r, int f, int b) { return r.forward == f && r.reverse == b; }
static const double DT = 1.0 / 60;

// ---- direction
static void startsForward() { DirectionTracker t; CHECK(t.update(0, {0, 0}, DT) == Dir::Forward); }
static void reverseFromStandstill() { DirectionTracker t; CHECK(t.update(-1, {0, 0}, DT) == Dir::Reverse); }
static void leverDeadZone() { DirectionTracker t; CHECK(t.update(-0.05f, {0, 0}, DT) == Dir::Forward); }
static void keepsForwardWhileRolling() {
    DirectionTracker t;
    t.update(1, {0, 2}, DT);
    CHECK(t.update(-1, {0, 1.5}, DT) == Dir::Forward);
}
static void flipsWhenTurnedBack() {
    DirectionTracker t;
    t.update(1, {0, 2}, DT);
    t.update(-1, {0, 1.5}, DT);
    CHECK(t.update(-1, {0, -0.3}, DT) == Dir::Reverse);
}
static void neutralRollKeepsReverse() {
    DirectionTracker t;
    t.update(-1, {0, 0}, DT);
    Dir d = Dir::Forward;
    for (int i = 0; i < 120; i++) d = t.update(0, {0, -1}, DT);
    CHECK(d == Dir::Reverse);
}
// Standing still with the lever let go keeps the way it was last driven, so a range picked after backing up and
// stopping is the reverse range, not the forward one. Seen in game on the JK K8.
static void stoppedKeepsLastDirection() {
    DirectionTracker t;
    t.update(-1, {0, 0}, DT);
    t.update(-1, {0, -1}, DT);
    Dir d = Dir::Forward;
    for (int i = 0; i < 120; i++) d = t.update(0, {0, 0}, DT);
    CHECK(d == Dir::Reverse);
    CHECK(t.update(1, {0, 0}, DT) == Dir::Forward);   // the lever forward: at once
}
// Backing up, stopping and picking a range sets reverse; the forward range is left as it was.
static void pickAfterStoppingInReverse() {
    DirectionTracker t; RangeKeeper k; k.enter({0, 2}, 0, 4);
    Dir d = t.update(-1, {0, 0}, DT);
    CHECK(is(k.update(d, 0, 4), 2, false));
    for (int i = 0; i < 120; i++) d = t.update(0, {0, 0}, DT);
    CHECK(is(k.update(d, 1, 4), 1, true));
    CHECK(is(k.ranges(), 0, 1));
}
static void resetGoesForward() {
    DirectionTracker t;
    t.update(-1, {0, 0}, DT);
    t.reset();
    CHECK(t.update(0, {0, -2}, DT) == Dir::Forward);
}

// Machines in the game's mod format keep their levers elsewhere, so only their motion tells. Seen in game: a roller
// and a dozer mod never got a reverse range.
static void motionReverse() { DirectionTracker t; CHECK(t.updateByMotion(-0.5, DT) == Dir::Reverse); }
static void motionIgnoresCreep() { DirectionTracker t; CHECK(t.updateByMotion(-0.2, DT) == Dir::Forward); }
static void motionBackToForward() {
    DirectionTracker t;
    t.updateByMotion(-2, DT);
    CHECK(t.updateByMotion(-0.2, DT) == Dir::Reverse);
    CHECK(t.updateByMotion(0.2, DT) == Dir::Reverse);
    CHECK(t.updateByMotion(0.3, DT) == Dir::Forward);
}
static void motionStoppedBecomesForward() {
    DirectionTracker t;
    t.updateByMotion(-2, DT);
    CHECK(t.updateByMotion(0, DT) == Dir::Reverse);   // not at once
    Dir d = Dir::Reverse;
    for (int i = 0; i < 36; i++) d = t.updateByMotion(0, DT);
    CHECK(d == Dir::Forward);
}

// The controls of a machine in the game's mod format: which ones say where it is driven.
static uint32_t travel(std::initializer_list<ControlShape> c) { return travelControls(c.begin(), (int)c.size()); }
static void throttleOfADozer() {   // JK K8: gear is a select and not in this list
    CHECK(travel({{true, "reverse", "forward"}, {true, "left", "right"}, {true, "lower", "raise"}, {false, "", ""}}) == 0b1);
}
static void reverseWinsOverBack() {   // a grader: its blade pitch goes back and forward as well
    CHECK(travel({{true, "back", "forward"}, {true, "reverse", "forward"}, {true, "forward", "back"}}) == 0b10);
}
static void tracksGoBack() {       // the excavators: two tracks, back and forward
    CHECK(travel({{true, "left", "right"}, {true, "back", "forward"}, {true, "back", "forward"}}) == 0b110);
}
static void endsInCapitals() { CHECK(travel({{true, "Reverse", "Forward"}}) == 0b1); }
static void onlyAxes() { CHECK(travel({{false, "reverse", "forward"}, {true, "top forward", "top back"}}) == 0); }
static void noControls() { CHECK(travel({}) == 0); }
static void leverFromControls() {
    const float v[] = {0.5f, -1, -1, 1};
    CHECK(travelLever(0b0001, v) == 0.5f);
    CHECK(travelLever(0b0110, v) == -1);          // both tracks back: full reverse, not -2
    CHECK(travelLever(0b1100, v) == 0);           // turning on the spot
    CHECK(travelLever(0, v) == 0);
}

// ---- ranges
static void unsetReverseMirrors() {
    RangeKeeper k; k.enter({}, 2, 3);
    CHECK(is(k.update(Dir::Reverse, 2, 3), 2, false));
    CHECK(is(k.ranges(), 2, -1));
}
static void pickInReverse() {
    RangeKeeper k; k.enter({}, 2, 3);
    k.update(Dir::Reverse, 2, 3);
    CHECK(is(k.update(Dir::Reverse, 0, 3), 0, true));
    CHECK(is(k.ranges(), 2, 0));
    CHECK(is(k.update(Dir::Forward, 0, 3), 2, false));
    CHECK(is(k.update(Dir::Reverse, 2, 3), 0, false));
}
static void pickInForwardKeepsReverse() {
    RangeKeeper k; k.enter({1, 2}, 1, 3);
    CHECK(is(k.update(Dir::Forward, 0, 3), 0, true));
    CHECK(is(k.ranges(), 0, 2));
}
// Seen in game: starting in range 3, press 3 while reversing, then 2 going forward. Reverse has to stay on 3.
static void pressingTheSameRangeSetsIt() {
    RangeKeeper k; k.enter({}, 2, 3);
    CHECK(is(k.update(Dir::Reverse, 2, 3, 2), 2, true));
    CHECK(is(k.ranges(), 2, 2));
    CHECK(is(k.update(Dir::Forward, 1, 3, 1), 1, true));
    CHECK(is(k.ranges(), 1, 2));
    CHECK(is(k.update(Dir::Reverse, 1, 3), 2, false));
}
static void refusedPressIgnored() {   // the machine has no such range, the game stays where it is
    RangeKeeper k; k.enter({}, 2, 3);
    CHECK(is(k.update(Dir::Reverse, 2, 3, 5), 2, false));
    CHECK(is(k.ranges(), 2, -1));
}
static void samePickBothWays() {
    RangeKeeper k; k.enter({1, 1}, 1, 3);
    CHECK(is(k.update(Dir::Reverse, 1, 3), 1, false));
}
static void rememberedApplied() {
    RangeKeeper k; k.enter({0, 2}, 1, 3);
    CHECK(is(k.update(Dir::Forward, 1, 3), 0, false));
}
static void tooHighFallsBack() {
    RangeKeeper k; k.enter({0, 7}, 1, 3); CHECK(is(k.ranges(), 0, -1));
    RangeKeeper j; j.enter({9, 2}, 1, 3); CHECK(is(j.ranges(), 1, 2));
}
static void newMachineNotAPick() {
    RangeKeeper k; k.enter({2, 1}, 2, 3);
    k.update(Dir::Reverse, 2, 3);
    k.enter({0, 2}, 1, 3);
    CHECK(is(k.update(Dir::Forward, 1, 3), 0, false));
    CHECK(is(k.ranges(), 0, 2));
}

// ---- full speed with the blade up
static void bladeUpNearTheTop() {
    BladeWatch b;
    CHECK(!b.update(23.8, 25, false));
    CHECK(b.update(24.1, 25, false));
}
static void bladeStaysUpUntilLowered() {   // it sags and bounces a little while driving
    BladeWatch b; b.update(25, 25, false);
    CHECK(b.update(22.5, 25, false));
    CHECK(!b.update(21.9, 25, false));
    CHECK(!b.update(23, 25, false));
}
static void gradeHoldKeepsOwnRanges() {
    BladeWatch b;
    CHECK(!b.update(25, 25, true));
    CHECK(b.update(25, 25, false));
    CHECK(!b.update(25, 25, true));
}
static void bladeUnknownIsNotUp() { BladeWatch b; b.update(25, 25, false); b.reset(); CHECK(!b.up()); }

static void fullSpeedBothWays() {
    RangeKeeper k; k.enter({0, 1}, 0, 3);
    CHECK(is(k.update(Dir::Forward, 0, 3, -1, true), 2, false));
    CHECK(is(k.update(Dir::Reverse, 2, 3, -1, true), 2, false));
    CHECK(is(k.ranges(), 0, 1));
    CHECK(is(k.update(Dir::Reverse, 2, 3, -1, false), 1, false));
    CHECK(is(k.update(Dir::Forward, 1, 3, -1, false), 0, false));
}
static void pickWithBladeUpWins() {   // until the blade has been lowered and raised again
    RangeKeeper k; k.enter({0, 2}, 0, 3);
    k.update(Dir::Forward, 0, 3, -1, true);
    CHECK(is(k.update(Dir::Forward, 1, 3, 1, true), 1, true));
    CHECK(is(k.ranges(), 1, 2));
    CHECK(is(k.update(Dir::Forward, 1, 3, -1, true), 1, false));
    CHECK(is(k.update(Dir::Forward, 1, 3, -1, false), 1, false));
    CHECK(is(k.update(Dir::Forward, 1, 3, -1, true), 2, false));
}
static void pressingTopWithBladeUpSetsIt() {
    RangeKeeper k; k.enter({0, 1}, 0, 3);
    k.update(Dir::Forward, 0, 3, -1, true);
    CHECK(is(k.update(Dir::Forward, 2, 3, 2, true), 2, true));
    CHECK(is(k.ranges(), 2, 1));
}
static void newMachineForgetsThePick() {
    RangeKeeper k; k.enter({0, 1}, 0, 3);
    k.update(Dir::Forward, 1, 3, 1, true);
    k.enter({0, 1}, 0, 3);
    CHECK(is(k.update(Dir::Forward, 0, 3, -1, true), 2, false));
}

// The shapes of installed machines: body 0 is the hull.
static void liftOfADozer() {
    const JointShape joints[] = {{true, 0, 1}}, mounts[] = {{false, 1, 2}};
    CHECK(liftJoint(joints, 1, mounts, 1, 2) == 0);
}
static void liftIsNotTheFirstJoint() {   // a ripper on the same hull, and the mount's own axes listed as joints
    const JointShape joints[] = {{true, 0, 3}, {false, 1, 2}, {true, 0, 1}}, mounts[] = {{false, 1, 2}};
    CHECK(liftJoint(joints, 3, mounts, 1, 2) == 2);
}
static void noLiftOnAGrader() {   // hitch, drawbar roll, lift; the mount holds a carrier the blade slides on
    const JointShape joints[] = {{true, 0, 1}, {true, 0, 2}, {true, 2, 3}, {false, 4, 5}}, mounts[] = {{false, 3, 4}};
    CHECK(liftJoint(joints, 4, mounts, 1, 5) == -1);
}
static void noLiftOnALoader() {   // boom, then the bucket on a hinge
    const JointShape joints[] = {{true, 1, 2}, {true, 2, 3}};
    CHECK(liftJoint(joints, 2, nullptr, 0, 3) == -1);
}

// ---- words
static void names() {
    CHECK(displayName("delivered_cat_d6xe") == "Cat d6xe");
    CHECK(displayName("dozer_2") == "Dozer 2");
    CHECK(displayName("") == "Machine");
}
static void notes() {
    CHECK(noteText("dozer", {0, 2}) == "Dozer: forward 1, reverse 3");
    CHECK(noteText("dozer", {0, -1}) == "Dozer: forward 1, reverse same");
}

// ---- memory
static bool has(const Memory& m, const char* save, const char* machine, int f, int b) {
    auto r = m.get(save, machine);
    return r && is(*r, f, b);
}
static void roundTrip() {
    Memory m; m.set("valley.save", "dozer", {0, 2}); m.set("valley.save", "hauler", {1, -1});
    Memory n; n.parse(m.write());
    CHECK(has(n, "valley.save", "dozer", 0, 2));
    CHECK(has(n, "valley.save", "hauler", 1, -1));
}
static void fileFormat() {
    Memory m; m.set("valley.2.save", "dozer_2", {0, 2}); m.set("valley.2.save", "hauler", {1, -1});
    CHECK(m.write() == "# Directional Ranges memory 1\nvalley.2.save\tdozer_2\t1\t3\nvalley.2.save\thauler\t2\t-\n");
}
static void savesApart() {
    Memory m; m.set("valley.save", "dozer", {0, 2}); m.set("valley.2.save", "dozer", {1, 1});
    CHECK(has(m, "valley.save", "dozer", 0, 2));
    CHECK(has(m, "valley.2.save", "dozer", 1, 1));
}
static void badLinesSkipped() {
    Memory m;
    m.parse("# x\nvalley.save\tdozer\t1\t3\r\nvalley.save\thauler\tx\t3\nvalley.save\tloader\t0\t1\n"
            "valley.save\ttruck\t99999999999\t1\nvalley.save\thaul");
    CHECK(has(m, "valley.save", "dozer", 0, 2));
    CHECK(!m.get("valley.save", "hauler"));
    CHECK(!m.get("valley.save", "loader"));
    CHECK(!m.get("valley.save", "truck"));
    CHECK(!m.get("valley.save", "haul"));
}
static void emptyText() { Memory m; m.parse(""); CHECK(!m.get("valley.save", "dozer")); }
static void adoptMoves() {
    Memory m; m.set("(new)", "dozer", {0, 2}); m.adopt("(new)", "valley.save");
    CHECK(has(m, "valley.save", "dozer", 0, 2));
    CHECK(!m.get("(new)", "dozer"));
}
static const std::string kMenu = "site 'start' loaded in 473 ms: cells 30, tiles 36\n";
static const std::string kSite = "site 'Valley' loaded in 15202 ms: cells 5052, tiles 758\n";
static const std::string kLoaded = "save: loaded at tick 3208436, 35 of 35 record(s) on 28 machine(s), on foot, from "
                                   "C:\\Users\\A B\\Dirt Town\\1/saves/valley.2.save\n";
static const std::string kWrote = "save: wrote C:\\Users\\A B\\Dirt Town\\1/saves/flower_hill.save at tick 5, 3 machine(s)\r\n";

static void trackerNothingYet() { SaveTracker t; t.feed("main menu\n"); CHECK(t.name() == "(unknown)"); }
static void trackerLoaded() { SaveTracker t; t.feed(kMenu + kLoaded + kSite); CHECK(t.name() == "valley.2.save"); }
static void trackerNewGame() {
    SaveTracker t; t.feed(kLoaded + kSite + kMenu + kSite);
    CHECK(t.name() == "(new)");
    t.feed(kWrote);
    CHECK(t.name() == "flower_hill.save");
}
static void trackerCountsSites() {
    SaveTracker t; t.feed(kMenu); const int a = t.sites();
    t.feed(kLoaded + kSite); CHECK(t.sites() == a + 1);
    t.feed(kWrote); CHECK(t.sites() == a + 1);
}
static void trackerPartialLines() {
    SaveTracker t; const std::string all = kMenu + kLoaded + kSite;
    for (char c : all) t.feed(std::string_view(&c, 1));
    CHECK(t.name() == "valley.2.save");
}
static void trackerIgnoresBackups() {
    SaveTracker t; t.feed(kLoaded + kSite + "save: set C:/x/saves/a.save aside as C:/x/backup\\a-1.save\n");
    CHECK(t.name() == "valley.2.save");
}
static void adoptReplacesOldSave() {   // the old file of that name is gone: a new game wrote it afresh
    Memory m; m.set("valley.save", "hauler", {1, 1}); m.set("(new)", "dozer", {0, 2}); m.adopt("(new)", "valley.save");
    CHECK(!m.get("valley.save", "hauler"));
    CHECK(has(m, "valley.save", "dozer", 0, 2));
}
static void forgetDrops() {
    Memory m; m.set("(new)", "dozer", {0, 2}); m.set("valley.save", "dozer", {1, 1}); m.forget("(new)");
    CHECK(!m.get("(new)", "dozer"));
    CHECK(has(m, "valley.save", "dozer", 1, 1));
}

static void newGameQuitAtOnce() {   // written and back in the menu before the log is read again
    SaveTracker t; Memory m;
    followLog(kMenu + kSite, t, m);
    m.set(t.name(), "dozer", {0, 2});
    CHECK(followLog(kWrote + kMenu, t, m));
    CHECK(has(m, "flower_hill.save", "dozer", 0, 2));
    CHECK(!m.get("(new)", "dozer"));
}
static void abandonedNewGameForgotten() {
    SaveTracker t; Memory m;
    followLog(kMenu + kSite, t, m);
    m.set(t.name(), "dozer", {0, 2});
    followLog(kMenu + kSite, t, m);
    CHECK(!m.get("(new)", "dozer"));
}
static void loadedSaveKeepsEntries() {
    SaveTracker t; Memory m; m.set("valley.2.save", "dozer", {0, 2});
    followLog(kMenu + kLoaded + kSite + kWrote, t, m);
    CHECK(has(m, "valley.2.save", "dozer", 0, 2));
}

// ---- files
static void blockedWriteIsReported() {   // a virus scanner or a sync tool has the file open: the caller tries again
    const std::wstring path = L"build\\test.saved.txt";
    CHECK(ReplaceFileText(path, "old"));
    HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    CHECK(!ReplaceFileText(path, "new"));
    CloseHandle(held);
    CHECK(ReplaceFileText(path, "new"));
    char got[8] = "";
    DWORD n = 0;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(ReadFile(f, got, sizeof got - 1, &n, nullptr) && std::string(got, n) == "new");
    CloseHandle(f);
    DeleteFileW(path.c_str());
}

// ---- game builds
static void knownBuilds() {
    const Build* a = FindBuild("5c25db8fe242");
    const Build* b = FindBuild("25c710534b58");
    CHECK(a && a->callSite == 0x8A0BBE && a->modMachineClass == 0x1DC18C0);
    CHECK(b && b->callSite == 0x90FF2E && b->modMachineClass == 0x1E434E0);
}
static void bladeAddressesPerBuild() {
    for (const Build& x : kBuilds) {
        CHECK(x.jointAngleStartSize >= 8 && x.jointAngleStartSize <= sizeof x.jointAngleStart);
        CHECK(x.specHoldEdge < x.specHasHold && x.dozerClass != x.modMachineClass);
    }
    const Build* a = FindBuild("5c25db8fe242");
    const Build* b = FindBuild("25c710534b58");
    CHECK(a->jointSize == 0xC0 && a->modSpec == 0x1048 && a->specHoldEdge == 0x8F4 && a->jointAngle == 0x1AB7C0);
    CHECK(b->jointSize == 0xE0 && b->modSpec == 0x12E8 && b->specHoldEdge == 0xAF4 && b->jointAngle == 0x1BE6A0);
}
static void controlListPerBuild() {   // read by the game's own control lookup: 0x1B3050 and 0x1C6920
    CHECK(FindBuild("5c25db8fe242")->specControls == 0x690);
    CHECK(FindBuild("25c710534b58")->specControls == 0x7F0);
}
static void newLayoutOn8bc7() {       // lists are a start and a count there, and the range commands begin one lower
    const Build* o = FindBuild("25c710534b58");
    const Build* n = FindBuild("8bc760ee0dcf");
    CHECK(n && n->callSite == 0x97274B && n->modMachineClass == 0x1F3F870 && n->jointSize == 0x100);
    CHECK(!o->countLists && o->firstRange == 0x1E && o->controlSize == 0xB0 && o->gradeHold == 0x5BC && o->specLiftMax == 0x480);
    CHECK(n->countLists && n->firstRange == 0x1D && n->controlSize == 0xF8 && n->gradeHold == 0x5EC && n->specLiftMax == 0x4C0);
}
static void listsOfBothKinds() {
    const Build* o = FindBuild("25c710534b58");
    const Build* n = FindBuild("8bc760ee0dcf");
    const float f[6] = {};
    const uintptr_t ends[2] = {(uintptr_t)f, (uintptr_t)(f + 6)}, counts[2] = {(uintptr_t)f, 6}, none[2] = {0, 0};
    CHECK(ListCount(*o, (uintptr_t)ends, sizeof(float)) == 6);
    CHECK(ListCount(*n, (uintptr_t)counts, sizeof(float)) == 6);
    CHECK(ListCount(*o, (uintptr_t)none, 4) == 0 && ListCount(*n, (uintptr_t)none, 4) == 0);
    const uintptr_t junk[2] = {(uintptr_t)f, 0xCDCDCDCD00000006};      // the game reads the count as 32 bits
    CHECK(ListCount(*n, (uintptr_t)junk, sizeof(float)) == 6);
    const uintptr_t backwards[2] = {(uintptr_t)(f + 6), (uintptr_t)f};
    CHECK(ListCount(*o, (uintptr_t)backwards, sizeof(float)) == 0);
}
static void otherBuildsRefused() {
    CHECK(!FindBuild("3c3449b46d64"));   // public for one day, never tried
    CHECK(!FindBuild("5c25db8"));
    CHECK(!FindBuild(""));               // the loader did not find the id
    CHECK(!FindBuild(nullptr));
}

int main() {
    knownBuilds(); bladeAddressesPerBuild(); controlListPerBuild(); newLayoutOn8bc7(); listsOfBothKinds(); otherBuildsRefused();
    blockedWriteIsReported();
    motionReverse(); motionIgnoresCreep(); motionBackToForward(); motionStoppedBecomesForward();
    startsForward(); reverseFromStandstill(); leverDeadZone(); keepsForwardWhileRolling(); flipsWhenTurnedBack();
    neutralRollKeepsReverse(); stoppedKeepsLastDirection(); pickAfterStoppingInReverse(); resetGoesForward();
    throttleOfADozer(); reverseWinsOverBack(); tracksGoBack(); endsInCapitals(); onlyAxes(); noControls(); leverFromControls();
    unsetReverseMirrors(); pickInReverse(); pickInForwardKeepsReverse(); samePickBothWays(); rememberedApplied();
    pressingTheSameRangeSetsIt(); refusedPressIgnored();
    tooHighFallsBack(); newMachineNotAPick();
    bladeUpNearTheTop(); bladeStaysUpUntilLowered(); gradeHoldKeepsOwnRanges(); bladeUnknownIsNotUp();
    fullSpeedBothWays(); pickWithBladeUpWins(); pressingTopWithBladeUpSetsIt(); newMachineForgetsThePick();
    liftOfADozer(); liftIsNotTheFirstJoint(); noLiftOnAGrader(); noLiftOnALoader();
    names(); notes();
    roundTrip(); fileFormat(); savesApart(); badLinesSkipped(); emptyText(); adoptMoves(); adoptReplacesOldSave(); forgetDrops();
    trackerNothingYet(); trackerLoaded(); trackerNewGame(); trackerCountsSites(); trackerPartialLines(); trackerIgnoresBackups();
    newGameQuitAtOnce(); abandonedNewGameForgotten(); loadedSaveKeepsEntries();
    if (g_failed) { std::printf("%d check(s) failed\n", g_failed); return 1; }
    std::puts("all passed");
    return 0;
}

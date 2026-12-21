// Directional Ranges: one speed range going forward, another in reverse, for the machine you drive.
//
// The game asks one function for the driven machine's ranges and the one picked, every frame (kCallSite). The mod runs
// after it and puts the range for the current direction in, both in the answer and in the game's own table of picks,
// so the range keys, the range menu and the panel all keep working and show the truth. When the table holds another
// range than the mod left there, the player picked it. Pressing the range the machine is already in leaves the table
// alone, so the mod also listens to the game's command function, where every range key, button and menu row ends up.
//
// The addresses for each supported game build are in builds.h. On any other build the mod stays off, and HookCall also
// checks the game's code before it changes a call.
#include "modloader.h"
#include "builds.h"
#include "logic.h"
#include "range_memory.h"
#include "replace_file.h"
#include <cstring>
#include <string>

namespace {

const char* const MOD = "directional_ranges";
const MLApi* ml = nullptr;

// ---- the game
const Build* g_build = nullptr;                                       // the running one; set whenever a hook is in
constexpr size_t kInputSize = 0xE4, kDrive = 0x00, kTrackLeft = 0x30, kTrackRight = 0x34;

struct FloatVec { const float *begin, *end; };
struct RangeInfo { const FloatVec* ranges; float topSpeed; int start; int current; };
struct Pick { Pick* next; uintptr_t machine; int index; };            // a node of the game's unordered_map
struct PickTable { void* buckets; size_t bucketCount; Pick* first; size_t count; };
struct RangeCtx { uintptr_t site; PickTable* picks; };
using GetRangesFn = RangeInfo* (*)(RangeInfo* out, RangeCtx* ctx);
GetRangesFn g_getRanges = nullptr;

constexpr unsigned kRange1 = 0x1E, kRange9 = 0x26;                     // command numbers
using CommandFn = uintptr_t (*)(void* ctx, unsigned command, unsigned how);
CommandFn g_command[kCommandCount];
volatile LONG g_pressed = -1;                                          // the range asked for last, until it is used
template <int N> uintptr_t CommandHook(void* ctx, unsigned command, unsigned how) {
    const uintptr_t r = g_command[N](ctx, command, how);
    const unsigned c = command & 0xFF;
    if (c >= kRange1 && c <= kRange9) InterlockedExchange(&g_pressed, (LONG)(c - kRange1));
    return r;
}
constexpr CommandFn kCommandHooks[] = { &CommandHook<0>, &CommandHook<1>, &CommandHook<2>, &CommandHook<3>, &CommandHook<4> };
static_assert(sizeof kCommandHooks / sizeof kCommandHooks[0] == kCommandCount);

Pick* FindPick(const PickTable* t, uintptr_t machine) {
    Pick* p = t->first;
    for (size_t i = 0; p && i < t->count; i++, p = p->next) if (p->machine == machine) return p;
    return nullptr;
}
// Machines in the game's mod format are all of one class. Their controls are a list each mod names and orders its own
// way, in the definition; the value of control i is at +0x50 + 4i in the same input record, read as the game's own
// lookup does it (0x1C6920 on 25c710534b58): axes from -1 to 1. travelControls picks the ones it is driven with. A mod
// that has none is told by its motion, the way the game's own forward_speed reading works it out: the speed along the
// facing of the first body.
constexpr size_t kBodyFacing = 0x40;
constexpr size_t kControlSize = 0xB0, kControlHold = 0x40, kControlPress = 0x41, kControlEnds = 0x48, kControlToggle = 0xAC;
constexpr size_t kInputControls = 0x50;
constexpr int kMaxControls = 32;                                       // the game reads no more than these
struct GameString { const char* text; size_t size; };                 // the start of the game's std::string
constexpr size_t kStringSize = 0x20;
std::string_view View(uintptr_t at) {
    const GameString* s = (const GameString*)at;
    return s->text && s->size < 64 ? std::string_view(s->text, s->size) : std::string_view();
}
bool IsModMachine(uintptr_t machine) { return *(const uintptr_t*)machine == (uintptr_t)ml->game + g_build->modMachineClass; }
double ForwardSpeed(uintptr_t machine, Vec2 v) {
    const float* facing = (const float*)(*(const uintptr_t*)(machine + g_build->bodies) + kBodyFacing);
    return v.x * facing[0] + v.z * facing[2];
}
// The blade, for the full speed with the blade up: where its lift stands, how far up it goes, and the grade hold.
constexpr size_t kGradeHold = 0x5BC;                                   // any machine: 1 while its grade hold is on
constexpr size_t kSpecLiftMax = 0x480;                                 // in the game dozer's spec: degrees
constexpr size_t kSpecJoints = 0x38, kSpecMounts = 0x50, kMountSize = 0x60;
constexpr size_t kJointSlides = 0x20, kJointBodies = 0x24, kJointMax = 0x54, kJointMount = 0x58, kMountBodies = 0x20;
constexpr double kDegrees = 57.29577951308232;

struct Lift { bool known = false; int joint = -1; double maxDeg = 0; };  // joint -1: the game's own dozer
Lift FindLift(uintptr_t machine) {
    if (*(const uintptr_t*)machine == (uintptr_t)ml->game + g_build->dozerClass)
        return {true, -1, *(const float*)(*(const uintptr_t*)(machine + g_build->dozerSpec) + kSpecLiftMax)};
    if (!IsModMachine(machine) || std::memcmp(ml->game + g_build->jointAngle, g_build->jointAngleStart, g_build->jointAngleStartSize)) return {};
    const uintptr_t spec = *(const uintptr_t*)(machine + g_build->modSpec);
    if (!*(const char*)(spec + g_build->specHasHold)) return {};
    JointShape joints[64], mounts[16];
    int jointCount = 0, mountCount = 0;
    const uintptr_t j0 = *(const uintptr_t*)(spec + kSpecJoints), j1 = *(const uintptr_t*)(spec + kSpecJoints + 8);
    for (uintptr_t j = j0; j < j1 && jointCount < 64; j += g_build->jointSize) {
        const int* bodies = (const int*)(j + kJointBodies);
        // a mount's axes are listed as joints as well; those are not hinges
        joints[jointCount++] = {!*(const char*)(j + kJointSlides) && *(const int*)(j + kJointMount) < 0, bodies[0], bodies[1]};
    }
    const uintptr_t m0 = *(const uintptr_t*)(spec + kSpecMounts), m1 = *(const uintptr_t*)(spec + kSpecMounts + 8);
    for (uintptr_t m = m0; m < m1 && mountCount < 16; m += kMountSize) {
        const int* bodies = (const int*)(m + kMountBodies);
        mounts[mountCount++] = {false, bodies[0], bodies[1]};
    }
    const int j = liftJoint(joints, jointCount, mounts, mountCount, *(const int*)(spec + g_build->specHoldEdge));
    if (j < 0) return {};
    return {true, j, *(const float*)(j0 + j * g_build->jointSize + kJointMax) * kDegrees};
}
double LiftDegrees(uintptr_t machine, const Lift& lift) {
    if (lift.joint < 0) return *(const float*)(machine + g_build->dozerLift) * kDegrees;
    return ((float (*)(uintptr_t, size_t))(ml->game + g_build->jointAngle))(machine, (size_t)lift.joint) * kDegrees;
}
bool GradeHold(uintptr_t machine) { return *(const char*)(machine + kGradeHold) != 0; }

// The controls a mod machine is driven with, one bit each; 0: none, or not a mod machine. `names` lists them.
uint32_t FindTravel(uintptr_t machine, std::string* names) {
    if (!IsModMachine(machine)) return 0;
    const uintptr_t spec = *(const uintptr_t*)(machine + g_build->modSpec);
    const uintptr_t c0 = *(const uintptr_t*)(spec + g_build->specControls), c1 = *(const uintptr_t*)(spec + g_build->specControls + 8);
    ControlShape shapes[kMaxControls];
    int count = 0;
    for (uintptr_t c = c0; c < c1 && count < kMaxControls; c += kControlSize) {
        const uintptr_t e0 = *(const uintptr_t*)(c + kControlEnds), e1 = *(const uintptr_t*)(c + kControlEnds + 8);
        const bool axis = !*(const char*)(c + kControlHold) && !*(const char*)(c + kControlPress) && !*(const char*)(c + kControlToggle);
        shapes[count++] = e1 - e0 == 2 * kStringSize ? ControlShape{axis, View(e0), View(e0 + kStringSize)} : ControlShape{};
    }
    const uint32_t travel = travelControls(shapes, count);
    for (int i = 0; i < count; i++)
        if (travel >> i & 1) *names += (names->empty() ? "" : ", ") + std::string(View(c0 + i * kControlSize));
    return travel;
}

uintptr_t InputRecord(uintptr_t site) {
    const int seat = *(const int*)(site + g_build->siteSeat);
    const uintptr_t inputs = *(const uintptr_t*)(site + g_build->siteInputs);
    return seat < 0 || !inputs ? 0 : inputs + (size_t)seat * kInputSize;
}
float TravelLever(uintptr_t site, uint32_t travel) {
    const uintptr_t in = InputRecord(site);
    if (!in) return 0;
    float v[kMaxControls];
    for (int i = 0; i < kMaxControls; i++) {
        const float x = *(const float*)(in + kInputControls + i * 4);
        v[i] = x > 1 ? 1 : x < -1 ? -1 : x == x ? x : 0;
    }
    return travelLever(travel, v);
}
float Lever(uintptr_t site) {
    const uintptr_t in = InputRecord(site);
    if (!in) return 0;
    const float drive = *(const float*)(in + kDrive);
    // the dozer and the excavators leave drive at 0 and move their tracks
    return drive != 0 ? drive : (*(const float*)(in + kTrackLeft) + *(const float*)(in + kTrackRight)) / 2;
}

// ---- files: the remembered ranges, and the game's log
std::wstring g_memoryPath, g_logPath;
Memory g_memory;
SaveTracker g_save;
bool g_dirty = false;
ULONGLONG g_lastWrite = 0, g_lastLogRead = 0;
LONGLONG g_logRead = 0;                                                // how much of the log was read

std::string ReadFrom(const std::wstring& path, LONGLONG from, LONGLONG* size) {
    std::string text;
    *size = -1;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return text;
    LARGE_INTEGER n{}, at{};
    if (GetFileSizeEx(f, &n)) {
        *size = n.QuadPart;
        at.QuadPart = from;
        if (n.QuadPart > from && n.QuadPart - from < (64 << 20) && SetFilePointerEx(f, at, nullptr, FILE_BEGIN)) {
            text.resize((size_t)(n.QuadPart - from));
            DWORD got = 0;
            if (!ReadFile(f, text.data(), (DWORD)text.size(), &got, nullptr)) got = 0;
            text.resize(got);
        }
    }
    CloseHandle(f);
    return text;
}
void FollowLog() {
    g_lastLogRead = GetTickCount64();
    LONGLONG size;
    std::string text = ReadFrom(g_logPath, g_logRead, &size);
    if (size >= 0 && size < g_logRead) {                               // the game began a new log
        g_save = SaveTracker();
        g_logRead = 0;
        text = ReadFrom(g_logPath, 0, &size);
    }
    g_logRead += (LONGLONG)text.size();
    if (followLog(text, g_save, g_memory)) g_dirty = true;
}
void WriteMemory() {
    static bool told = false;                                          // one line for a row of failures
    g_lastWrite = GetTickCount64();
    g_dirty = !ReplaceFileText(g_memoryPath, g_memory.write());        // still dirty: tried again in 2 seconds
    if (g_dirty && !told) ml->Log(MOD, "cannot write the memory file (error %lu), trying again", GetLastError());
    told = g_dirty;
}
void FindPaths() {
    wchar_t exe[MAX_PATH] = L"", appdata[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir.resize(dir.find_last_of(L"\\/") + 1);
    g_memoryPath = dir + L"mod_configs\\directional_ranges.saved.txt";
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    g_logPath = std::wstring(appdata) + L"\\Dirt Town\\dirttown.log";
}

// ---- the machine being driven
SRWLOCK g_lock = SRWLOCK_INIT;
bool g_enabled = true, g_hooked = false;
uintptr_t g_machine = 0;                                               // the machine, or the player's figure on foot
int g_siteCount = -1;                                                  // SaveTracker::sites() when it was entered
bool g_entered = false;                                                // g_keeper holds g_machine's ranges
std::string g_machineName;
RangeKeeper g_keeper;
DirectionTracker g_direction;
Dir g_dir = Dir::Forward;
double g_pos[3];
Lift g_lift;
uint32_t g_travel = 0;                                                 // a mod machine's travel controls
bool g_travelMoved = false;                                            // they have been seen moving since it was entered
BladeWatch g_blade;
bool g_bladeSpeed = false;                                             // the setting "blade up full speed"
bool g_havePos = false;

bool SettingOn(const char* name) {
    char v[16] = "";
    ml->Setting(MOD, name, v, sizeof v);
    return _stricmp(v, "false") && _stricmp(v, "off") && _stricmp(v, "no") && strcmp(v, "0");
}
void Note() { if (SettingOn("show notes")) ml->Toast(noteText(g_machineName, g_keeper.ranges()).c_str()); }

// Switched off while driving: the machine goes back to its forward range.
void LetGo(PickTable* picks) {
    if (g_entered && g_keeper.ranges().forward >= 0)
        if (Pick* p = FindPick(picks, g_machine)) p->index = g_keeper.ranges().forward;
    g_entered = false;
}

// Something in the game was not as expected: off, and the player is told.
void Fault(const char* while_) {
    if (g_enabled) {
        ml->Log(MOD, "fault while %s: switched off, the on/off key turns it on again", while_);
        ml->Toast("Directional Ranges ran into a problem and is off. Its on/off key turns it on again");
    }
    g_enabled = g_entered = false;
}
void AfterGetRanges(RangeInfo* out, RangeCtx* ctx) {
    int pressed = (int)InterlockedExchange(&g_pressed, -1);
    const uintptr_t machine = ml->Controlled(ctx->site);
    if (machine != g_machine || g_siteCount != g_save.sites()) {
        g_machine = machine;
        g_siteCount = g_save.sites();
        g_entered = g_havePos = false;
        g_direction.reset();
        g_dir = Dir::Forward;
        g_lift = {};
        g_travel = 0;
        g_travelMoved = false;
        g_blade.reset();
    }
    if (!g_enabled) { LetGo(ctx->picks); return; }
    const int count = machine && out->ranges ? (int)(out->ranges->end - out->ranges->begin) : 0;
    Pick* pick = count >= 2 ? FindPick(ctx->picks, machine) : nullptr;
    if (!pick) return;

    if (!g_entered) {
        char name[64] = "";
        if (ml->MachineName(machine, name, sizeof name) <= 0) return;
        FollowLog();
        g_siteCount = g_save.sites();
        g_machineName = name;
        g_keeper.enter(g_memory.get(g_save.name(), g_machineName).value_or(Ranges{}), pick->index, count);
        g_entered = true;
        g_lift = FindLift(machine);
        std::string travelNames;
        g_travel = FindTravel(machine, &travelNames);
        g_travelMoved = false;
        pressed = -1;                                                  // meant for what was driven before
        if (g_travel) ml->Log(MOD, "in %s: %d ranges, direction from its controls: %s", name, count, travelNames.c_str());
        else ml->Log(MOD, "in %s: %d ranges, direction from its %s", name, count, IsModMachine(machine) ? "motion" : "lever");
        if (g_lift.known) ml->Log(MOD, "it has a dozer blade that lifts to %.1f degrees", g_lift.maxDeg);
        Note();
    }
    const bool full = g_bladeSpeed && g_blade.up();
    if (full && !g_memory.get(g_save.name(), g_machineName)) {         // or its range would be lost to the top one
        g_memory.set(g_save.name(), g_machineName, g_keeper.ranges());
        g_dirty = true;
    }
    const Choice c = g_keeper.update(g_dir, pick->index, count, pressed, full);
    if (c.index < 0 || c.index >= count) return;                       // the game reads its list with this, unchecked
    if (c.picked) {
        FollowLog();
        g_memory.set(g_save.name(), g_machineName, g_keeper.ranges());
        g_dirty = true;
        Note();
    }
    pick->index = out->current = c.index;
}
RangeInfo* GetRangesHook(RangeInfo* out, RangeCtx* ctx) {
    RangeInfo* r = g_getRanges(out, ctx);
    AcquireSRWLockExclusive(&g_lock);
    __try { AfterGetRanges(out, ctx); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        Fault("setting the range");
    }
    ReleaseSRWLockExclusive(&g_lock);
    return r;
}

void Tick(uintptr_t site) {
    static bool told = false;
    if (!g_hooked) {
        if (!told) ml->Toast("Directional Ranges is off: this game version is not supported");
        told = true;
        return;
    }
    const bool bladeKey = ml->KeyPressed(MOD, "blade up key"), onOffKey = ml->KeyPressed(MOD, "on off key");
    if (bladeKey) {                                                    // Ctrl+0 may count as 0 as well
        g_bladeSpeed = !g_bladeSpeed;
        ml->SetSetting(MOD, "blade up full speed", g_bladeSpeed ? "true" : "false");
        ml->Toast(g_bladeSpeed ? "Full speed with the blade up: on" : "Full speed with the blade up: off");
    } else if (onOffKey) {
        g_enabled = !g_enabled;
        ml->SetSetting(MOD, "enabled", g_enabled ? "true" : "false");
        ml->Toast(g_enabled ? "Directional Ranges on" : "Directional Ranges off");
    }
    const ULONGLONG now = GetTickCount64();
    if (now - g_lastLogRead >= 1000) FollowLog();
    if (g_dirty && now - g_lastWrite >= 2000) WriteMemory();

    double p[3];
    // another machine may be driven by now, and the old one gone; the hook takes the new one up next frame
    if (!g_entered || ml->Controlled(site) != g_machine || !ml->PlayerPos(site, p)) { g_havePos = false; return; }
    constexpr double kStep = 1.0 / 60;                                 // a simulation step, however fast they come
    Vec2 v{0, 0};
    if (g_havePos) v = {(p[0] - g_pos[0]) / kStep, (p[2] - g_pos[2]) / kStep};
    if (std::hypot(v.x, v.z) > 60) v = {0, 0};                         // put down elsewhere, not driven
    std::memcpy(g_pos, p, sizeof p);
    g_havePos = true;
    if (!IsModMachine(g_machine)) g_dir = g_direction.update(Lever(site), v, kStep);
    else {
        // its controls count once they have been seen moving; until then, and without any, its motion tells
        const float lever = g_travel ? TravelLever(site, g_travel) : 0;
        if (!g_travelMoved && std::abs(lever) >= 0.5f) {
            g_travelMoved = true;
            ml->Log(MOD, "%s: controls read %+.2f", g_machineName.c_str(), lever);
        }
        g_dir = g_travelMoved ? g_direction.update(lever, v, kStep) : g_direction.updateByMotion(ForwardSpeed(g_machine, v), kStep);
    }
    if (!g_bladeSpeed) g_blade.reset();
    else if (g_lift.known) {
        g_blade.update(LiftDegrees(g_machine, g_lift), g_lift.maxDeg, GradeHold(g_machine));
    }
}
void OnTick(uintptr_t site) {
    AcquireSRWLockExclusive(&g_lock);
    __try { Tick(site); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        Fault("reading the machine");
    }
    ReleaseSRWLockExclusive(&g_lock);
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID reserved) {
    if (why == DLL_PROCESS_DETACH && ml && reserved) {                 // the game is closing, and may just have saved
        FollowLog();
        if (g_dirty) WriteMemory();
    }
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(h);
    if (!(ml = MLBind()) || ml->version < 3) { ml = nullptr; return TRUE; }
    FindPaths();
    LONGLONG size;
    g_memory.parse(ReadFrom(g_memoryPath, 0, &size));
    g_memory.forget(SaveTracker::kNew);                                // a new game that was never written
    g_enabled = SettingOn("enabled");
    g_bladeSpeed = SettingOn("blade up full speed");
    const int tick = ml->Subscribe(MOD, ML_TICK, (void*)&OnTick);
    // without the loader's engine no tick would come, so reverse would never be noticed
    g_build = ml->engine ? FindBuild(ml->game_id) : nullptr;
    g_hooked = tick && g_build && ml->HookCall(MOD, g_build->callSite, g_build->getRanges, (void*)&GetRangesHook, (void**)&g_getRanges);
    int heard = 0;
    for (int i = 0; g_hooked && i < kCommandCount; i++)
        heard += ml->HookCall(MOD, g_build->commandCalls[i], g_build->command, (void*)kCommandHooks[i], (void**)&g_command[i]);
    if (g_hooked && heard < kCommandCount)
        ml->Log(MOD, "%d of %d range key hooks are in: pressing the range you are already in may not count", heard, kCommandCount);
    ml->Log(MOD, "%s, %s", g_hooked ? "ready" : "off: this game build is not supported", g_enabled ? "on" : "switched off");
    return TRUE;
}

// Directional Ranges: one speed range going forward, another in reverse, for the machine you drive.
//
// The game asks one function for the driven machine's ranges and the one picked, every frame (kCallSite). The mod runs
// after it and puts the range for the current direction in, both in the answer and in the game's own table of picks,
// so the range keys, the range menu and the panel all keep working and show the truth. When the table holds another
// range than the mod left there, the player picked it. Pressing the range the machine is already in leaves the table
// alone, so the mod also listens to the game's command function, where every range key, button and menu row ends up.
//
// The addresses are for game build 5c25db8fe242 only. On another build the loader may still load the mod on trial, but
// HookCall checks the game's code first and refuses, and the mod then stays off.
#include "modloader.h"
#include "logic.h"
#include "range_memory.h"
#include "replace_file.h"
#include <cstring>
#include <string>

namespace {

const char* const MOD = "directional_ranges";
const MLApi* ml = nullptr;

// ---- the game
constexpr uint32_t kCallSite = 0x8A0BBE, kGetRanges = 0x8940D0;
constexpr size_t kSiteSeat = 0x15B5C, kSiteInputs = 0x15978;          // the driven machine's index; input records
constexpr size_t kInputSize = 0xE4, kDrive = 0x00, kTrackLeft = 0x30, kTrackRight = 0x34;

struct FloatVec { const float *begin, *end; };
struct RangeInfo { const FloatVec* ranges; float topSpeed; int start; int current; };
struct Pick { Pick* next; uintptr_t machine; int index; };            // a node of the game's unordered_map
struct PickTable { void* buckets; size_t bucketCount; Pick* first; size_t count; };
struct RangeCtx { uintptr_t site; PickTable* picks; };
using GetRangesFn = RangeInfo* (*)(RangeInfo* out, RangeCtx* ctx);
GetRangesFn g_getRanges = nullptr;

// The calls of the command function that can carry a range; the others only ever send one fixed command.
constexpr uint32_t kCommand = 0x894250, kCommandCalls[] = { 0x896590, 0x897050, 0x8AD255, 0x8ADC3F, 0x8AE33C };
constexpr int kCommandCount = sizeof kCommandCalls / sizeof kCommandCalls[0];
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
// Machines in the game's mod format are all of one class. Their levers are a list each mod names and orders its own
// way, so their direction comes from their motion, the way the game's own forward_speed reading works it out: the
// speed along the facing of the first body.
constexpr size_t kModMachineClass = 0x1DC18C0, kBodies = 0x1058, kBodyFacing = 0x40;
bool IsModMachine(uintptr_t machine) { return *(const uintptr_t*)machine == (uintptr_t)ml->game + kModMachineClass; }
double ForwardSpeed(uintptr_t machine, Vec2 v) {
    const float* facing = (const float*)(*(const uintptr_t*)(machine + kBodies) + kBodyFacing);
    return v.x * facing[0] + v.z * facing[2];
}
// The blade, for the full speed with the blade up: where its lift stands, how far up it goes, and the grade hold.
constexpr size_t kGradeHold = 0x5BC;                                   // any machine: 1 while its grade hold is on
constexpr size_t kDozerClass = 0x1DC2640, kDozerLift = 0x1410, kDozerSpec = 0x1008, kSpecLiftMax = 0x480;
constexpr size_t kModSpec = 0x1048, kSpecJoints = 0x38, kJointSize = 0xC0, kSpecMounts = 0x50, kMountSize = 0x60;
constexpr size_t kJointSlides = 0x20, kJointBodies = 0x24, kJointMax = 0x54, kJointMount = 0x58, kMountBodies = 0x20;
constexpr size_t kSpecHasHold = 0x930, kSpecHoldEdge = 0x8F4;   // the blade; the body before it is the hull
constexpr uint32_t kJointAngle = 0x1AB7C0;                             // reads a joint: radians for a hinge
constexpr unsigned char kJointAngleStart[] = { 0x56, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x8D, 0x1C, 0x52 };
constexpr double kDegrees = 57.29577951308232;

struct Lift { bool known = false; int joint = -1; double maxDeg = 0; };  // joint -1: the game's own dozer
Lift FindLift(uintptr_t machine) {
    if (*(const uintptr_t*)machine == (uintptr_t)ml->game + kDozerClass)
        return {true, -1, *(const float*)(*(const uintptr_t*)(machine + kDozerSpec) + kSpecLiftMax)};
    if (!IsModMachine(machine) || std::memcmp(ml->game + kJointAngle, kJointAngleStart, sizeof kJointAngleStart)) return {};
    const uintptr_t spec = *(const uintptr_t*)(machine + kModSpec);
    if (!*(const char*)(spec + kSpecHasHold)) return {};
    JointShape joints[64], mounts[16];
    int jointCount = 0, mountCount = 0;
    const uintptr_t j0 = *(const uintptr_t*)(spec + kSpecJoints), j1 = *(const uintptr_t*)(spec + kSpecJoints + 8);
    for (uintptr_t j = j0; j < j1 && jointCount < 64; j += kJointSize) {
        const int* bodies = (const int*)(j + kJointBodies);
        // a mount's axes are listed as joints as well; those are not hinges
        joints[jointCount++] = {!*(const char*)(j + kJointSlides) && *(const int*)(j + kJointMount) < 0, bodies[0], bodies[1]};
    }
    const uintptr_t m0 = *(const uintptr_t*)(spec + kSpecMounts), m1 = *(const uintptr_t*)(spec + kSpecMounts + 8);
    for (uintptr_t m = m0; m < m1 && mountCount < 16; m += kMountSize) {
        const int* bodies = (const int*)(m + kMountBodies);
        mounts[mountCount++] = {false, bodies[0], bodies[1]};
    }
    const int j = liftJoint(joints, jointCount, mounts, mountCount, *(const int*)(spec + kSpecHoldEdge));
    if (j < 0) return {};
    return {true, j, *(const float*)(j0 + j * kJointSize + kJointMax) * kDegrees};
}
double LiftDegrees(uintptr_t machine, const Lift& lift) {
    if (lift.joint < 0) return *(const float*)(machine + kDozerLift) * kDegrees;
    return ((float (*)(uintptr_t, size_t))(ml->game + kJointAngle))(machine, (size_t)lift.joint) * kDegrees;
}
bool GradeHold(uintptr_t machine) { return *(const char*)(machine + kGradeHold) != 0; }

float Lever(uintptr_t site) {
    const int seat = *(const int*)(site + kSiteSeat);
    const uintptr_t inputs = *(const uintptr_t*)(site + kSiteInputs);
    if (seat < 0 || !inputs) return 0;
    const uintptr_t in = inputs + (size_t)seat * kInputSize;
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
        pressed = -1;                                                  // meant for what was driven before
        ml->Log(MOD, "in %s: %d ranges, direction from its %s", name, count, IsModMachine(machine) ? "motion" : "lever");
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
    g_dir = IsModMachine(g_machine) ? g_direction.updateByMotion(ForwardSpeed(g_machine, v), kStep)
                                    : g_direction.update(Lever(site), v, kStep);
    if (!g_bladeSpeed) g_blade.reset();
    else if (g_lift.known) {
        const double lift = LiftDegrees(g_machine, g_lift);
        const bool hold = GradeHold(g_machine), was = g_blade.up();
        g_blade.update(lift, g_lift.maxDeg, hold);
        // TEST BUILD, remove before release: the readings, to compare with what is on screen
        static double seen = 1e9; static bool seenHold = false;
        if (was != g_blade.up() || hold != seenHold || std::abs(lift - seen) >= 5) {
            ml->Log(MOD, "blade %.1f of %.1f, grade hold %s: %s", lift, g_lift.maxDeg, hold ? "on" : "off",
                    g_blade.up() ? "full speed" : "own ranges");
            seen = lift; seenHold = hold;
        }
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
    if (!(ml = MLBind()) || ml->version < 2) { ml = nullptr; return TRUE; }
    FindPaths();
    LONGLONG size;
    g_memory.parse(ReadFrom(g_memoryPath, 0, &size));
    g_memory.forget(SaveTracker::kNew);                                // a new game that was never written
    g_enabled = SettingOn("enabled");
    g_bladeSpeed = SettingOn("blade up full speed");
    const int tick = ml->Subscribe(MOD, ML_TICK, (void*)&OnTick);
    g_hooked = tick && ml->HookCall(MOD, kCallSite, kGetRanges, (void*)&GetRangesHook, (void**)&g_getRanges);
    int heard = 0;
    for (int i = 0; g_hooked && i < kCommandCount; i++)
        heard += ml->HookCall(MOD, kCommandCalls[i], kCommand, (void*)kCommandHooks[i], (void**)&g_command[i]);
    if (g_hooked && heard < kCommandCount)
        ml->Log(MOD, "%d of %d range key hooks are in: pressing the range you are already in may not count", heard, kCommandCount);
    ml->Log(MOD, "%s, %s", g_hooked ? "ready" : "off: this game build is not supported", g_enabled ? "on" : "switched off");
    return TRUE;
}

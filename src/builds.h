// What differs between the game builds the mod runs on. Addresses are offsets from the start of dirttown.exe.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

constexpr int kCommandCount = 5;

struct Build {
    const char* id;                          // the 12 hex digits in the game's main menu
    uint32_t callSite, getRanges;            // the call that asks for the driven machine's ranges, and its function
    uint32_t command;                        // the function every range key, button and menu row ends up in
    uint32_t commandCalls[kCommandCount];    // its calls that can carry a range; the others only send one fixed command
    size_t siteSeat, siteInputs;             // in the site: the driven machine's index, the input records
    size_t modMachineClass;                  // the class of machines in the game's mod format
    size_t bodies;                           // in such a machine: its bodies
    // the blade, for the full speed with the blade up
    size_t dozerClass, dozerLift, dozerSpec; // the game's own dozer: its class, its lift in radians, its spec
    size_t modSpec;                          // in a mod machine: its definition
    size_t specControls;                     // in the definition: the list of controls (name, kind, ends, keys)
    size_t jointSize;                        // one joint in the definition's list of joints
    size_t specHasHold, specHoldEdge;        // in the definition: a grade hold, and the blade it holds (the body before is the hull)
    uint32_t jointAngle;                     // reads a joint of a mod machine: radians for a hinge
    unsigned char jointAngleStart[12];       // its first bytes, checked before it is called
    size_t jointAngleStartSize;
    // what else 8bc760ee0dcf changed; the values here are the older builds'
    unsigned firstRange = 0x1E;              // the command number of the first range; the ninth's is 8 on
    bool countLists = false;                 // a list is its start and a count, not its start and its end
    size_t specMounts = 0x50;                // in a mod machine's definition: the list of mounts
    size_t controlSize = 0xB0, controlToggle = 0xAC;   // one control in the definition, and whether it is a switch
    size_t gradeHold = 0x5BC;                // any machine: 1 while its grade hold is on
    size_t specLiftMax = 0x480;              // in the game dozer's spec: degrees
};

constexpr Build kBuilds[] = {
    { "5c25db8fe242", 0x8A0BBE, 0x8940D0, 0x894250, { 0x896590, 0x897050, 0x8AD255, 0x8ADC3F, 0x8AE33C },
      0x15B5C, 0x15978, 0x1DC18C0, 0x1058,
      0x1DC2640, 0x1410, 0x1008, 0x1048, 0x690, 0xC0, 0x930, 0x8F4,
      0x1AB7C0, { 0x56, 0x53, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x8D, 0x1C, 0x52 }, 10 },
    { "25c710534b58", 0x90FF2E, 0x8FD1F0, 0x9059A0, { 0x907D10, 0x9087D0, 0x91C068, 0x91CB11, 0x91D263 },
      0x154EC, 0x15308, 0x1E434E0, 0x12F8,
      0x1E44490, 0x1490, 0x1028, 0x12E8, 0x7F0, 0xE0, 0xB40, 0xAF4,
      0x1BE6A0, { 0x57, 0x56, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8D, 0x1C, 0x52 }, 11 },
    { "8bc760ee0dcf", 0x97274B, 0x951A80, 0x9669F0, { 0x968C47, 0x9695D5, 0x97B4A0, 0x97FF3E, 0x980872 },
      0x15B5C, 0x15958, 0x1F3F870, 0x1D80,
      0x1F40CD0, 0x1C10, 0x1090, 0x1D70, 0xD00, 0x100, 0x10D0, 0x1064,
      0x1DE920, { 0x53, 0x48, 0x83, 0xEC, 0x50, 0x4C, 0x8B, 0x89, 0x70, 0x1D, 0x00, 0x00 }, 12,
      0x1D, true, 0x68, 0xF8, 0xCC, 0x5EC, 0x4C0 },
};

inline const Build* FindBuild(const char* id) {
    for (const Build& b : kBuilds) if (id && !std::strcmp(id, b.id)) return &b;
    return nullptr;
}

// How many entries of `size` bytes a list in the game holds; `list` is where its start is kept.
inline size_t ListCount(const Build& b, uintptr_t list, size_t size) {
    const uintptr_t start = ((const uintptr_t*)list)[0], second = ((const uintptr_t*)list)[1];
    if (!start) return 0;
    return b.countLists ? (uint32_t)second : second > start ? (second - start) / size : 0;
}

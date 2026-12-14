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
};

constexpr Build kBuilds[] = {
    { "5c25db8fe242", 0x8A0BBE, 0x8940D0, 0x894250, { 0x896590, 0x897050, 0x8AD255, 0x8ADC3F, 0x8AE33C },
      0x15B5C, 0x15978, 0x1DC18C0, 0x1058 },
    { "25c710534b58", 0x90FF2E, 0x8FD1F0, 0x9059A0, { 0x907D10, 0x9087D0, 0x91C068, 0x91CB11, 0x91D263 },
      0x154EC, 0x15308, 0x1E434E0, 0x12F8 },
};

inline const Build* FindBuild(const char* id) {
    for (const Build& b : kBuilds) if (id && !std::strcmp(id, b.id)) return &b;
    return nullptr;
}

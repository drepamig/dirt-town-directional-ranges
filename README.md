# Directional Ranges

A Dirt Town mod by drepamig: one speed range going forward and another in reverse, remembered for each machine in each
save. What it does and how to use it is in [mod/README.md](mod/README.md).

**[Download it from Nexus Mods](https://www.nexusmods.com/dirttown/mods/299)**

## Build

Needs Windows and Visual Studio with the C++ tools.

    build.bat test    the tests of the rules, no game needed
    build.bat mod     build\directional_ranges, ready to copy into the game's mods folder
    build.bat zip     both, then dist\Directional Ranges 1.1.0.zip

- `src/logic.h`: direction, range choice and note text
- `src/range_memory.h`: the remembered ranges, and which save is being played
- `src/replace_file.h`: writing a file safely
- `src/builds.h`: the game builds the mod runs on, and their addresses
- `src/directional_ranges.cpp`: the part that touches the game
- `sdk/modloader.h`: from the [Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader) by veilednet, MIT

MIT license, see [LICENSE](LICENSE).

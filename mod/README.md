# Directional Ranges 1.1.1

by drepamig

Use one speed range going forward and another in reverse. Push in range 1 and back up in range 3 without touching a
number key on every pass. The mod remembers both ranges for each machine, separately in each save.

## What you need

- Dirt Town 0.2.0, build 8bc760ee0dcf (December 20, 2026), 25c710534b58 (December 13, 2026) or 5c25db8fe242
  (December 10, 2026). The game's main menu shows the build. On any other build the mod stays off and the game runs as
  usual.
- The Dirt Town Mod Loader by veilednet: https://www.nexusmods.com/dirttown/mods/87. Build 8bc760ee0dcf needs 4.1.0 or
  newer, 25c710534b58 needs 4.0.1 or newer, and 5c25db8fe242 needs 3.0.0 or newer.

## Install

Close the game. Open the zip and drag its `mods` folder into the Dirt Town folder, next to `dirttown.exe`.

## How to use it

1. Drive forward and press the number of the range you want, the way you always do.
2. Back up and press the range you want in reverse.

A note shows what is set, such as `Dozer: forward 1, reverse 3`. From then on the range changes by itself when you
change direction. Climb in again later and the note shows what the machine remembers.

- It works with whatever keys, buttons or menu you pick ranges with.
- Holding the drive control back counts as reverse straight away, even before the machine moves.
- Standing still with the controls let go keeps the way you drove last, so a range you pick after backing up and
  stopping is the reverse range.
- Until you set a reverse range, the machine uses one range both ways, as without the mod. The note says `reverse same`.
- The range does not change while the machine is still rolling the other way.
- Machines from mods are read from their own drive controls: an axis whose ends are reverse (or back) and forward, such
  as a throttle or two tracks. A machine from a mod that has no such control goes by the way it moves instead: its
  reverse range comes in just after it starts rolling back, rolling backward down a hill counts as reverse, and
  standing still counts as forward.
- Only the machine you sit in is changed.

## Full speed with the blade up

Press `Ctrl+0` to turn this on; it starts out off. A dozer then uses its top range, forward and reverse, whenever the
blade is all the way up and grade hold is off. Lower the blade a little or turn grade hold on and your own ranges are
back.

- A range key pressed with the blade up still sets the range for that direction. The dozer uses your ranges from then
  on, until you lower the blade and raise it again.
- It works in the game's own dozer and in dozers from mods that are built the same way, with a blade on a lift arm and
  a grade hold. Graders and loaders are left alone.

## Settings

`mod_configs\directional_ranges.ini` in the Dirt Town folder appears after the first start:

| Setting | Default | |
|---|---|---|
| `on off key` | `0` | Turns the mod on or off while you play |
| `enabled` | `true` | Whether the mod is on when the game starts |
| `blade up key` | `Ctrl+0` | Turns full speed with the blade up on or off |
| `blade up full speed` | `false` | Whether that is on when the game starts |
| `show notes` | `true` | The notes when you set a range or climb in |

The remembered ranges are in `mod_configs\directional_ranges.saved.txt`. Delete that file, with the game closed, to
forget them all.

## Good to know

- Only tested in single player, and not yet together with AutoDump routes.
- Your saves and the game's files are not changed.
- If something is wrong, `mods\modloader.log` has lines starting with `directional_ranges:`. Please include them when you
  report a problem.

## Remove

Close the game and delete `mods\directional_ranges`. You can also delete the two `directional_ranges` files in
`mod_configs`.

## License

MIT, copyright (c) 2026 drepamig. Built with the mod kit of the Dirt Town Mod Loader, MIT, copyright (c) 2026
veilednet. Both are in `LICENSE.txt`.

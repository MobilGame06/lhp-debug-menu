# Technical notes

## Target

`LEGOHarryPotter.exe`, PE32, image base `0x400000`, timestamp `0x4C051B18`.
Steam decrypts the code at runtime, before `Direct3DCreate9` is called.
The file on disk is not patched.

## Loading and rendering

The DLL exports only `Direct3DCreate9` and forwards it to the system `d3d9.dll`.
It patches `CreateDevice`, `Present` and `Reset` in the virtual tables and subclasses
the game window for input. Game functions are only called from the `Present` thread.

All used function entries are compared with expected bytes first. On a mismatch the
mod disables itself.

## Hooks

| Address | Purpose |
| --- | --- |
| `0x668350` | GUI input, ignored while the menu is open |
| `0x67CEC0` | Game menu input masks, zeroed while the menu is open |
| `0x536410` | Queued resume, suppressed while the menu is open |
| `0x88EDC0` | Video player; returns "not shown" when videos are skipped |
| `0x10DED30` | Import of `XInputGetState`, adds the virtual controllers |
| `0x10DED34` | Import of `XInputGetCapabilities` |

## Functions

| Address | Purpose |
| --- | --- |
| `0x78C9E0` | Resolve a level by name |
| `0x7910C0` | Level request at `0xE28F18`, without an unlock check |
| `0x536350` | Queued pause |
| `0x66FCA0`, `0x6FECD0` | Close the game menu, end the pause |
| `0x67E5A0` | "New game" main menu entry |
| `0x66FD80` | "Continue without saving", used to start levels from the title scene |
| `0x74D1E0` | Activate or deactivate an extra |
| `0x74D560` | Mark an extra as bought |
| `0x7DFC60` | Unlock a character; ignores ids that are not collectable |

Starting a level from the title scene without `0x66FD80` loads it, but no player can control
a character. The function sets up the new game and requests the first chapter; the mod then
replaces that pending request.

## Control pipe

`\\.\pipe\lhp-debug-menu`, one client at a time, only while enabled. A request is one line
with tab separated fields, the answer one line of JSON. Requests run on the `Present` thread,
except `focus`. Commands: `state`, `levels`, `load_level`, `new_game`, `skip`, `cheats`,
`cheat`, `studs`, `unlock`, `pause`, `debug_menu`, `input`, `release`, `screenshot`, `focus`.

A virtual controller is connected with its first input. The game needs a moment to detect it,
so that first input is delayed. Every input expires on its own, so a client that stops cannot
leave a button held.

## Data

| Address | Content |
| --- | --- |
| `*[0xF54CD8] + 0x148C` | Pause counter |
| `*[0xF72448] + 0x230` | Active level record, id at `+0x94`; id 57 is the title scene |
| `0xF761A4`, `0xF761B0` | Level table and count |
| `0xF762F8`, `0xF762F9` | Cutscene skipping allowed / forced |
| `0xF723E0`, `0xF723E4` | Extra entries (`0x14` bytes, active flag at `+0x12`) and count |
| `*[0xF15080] + 0x1A78` | Stud total, 64 bit |
| `*[0xF15080] + 0x1A48` | Redeemed gold brick codes, one bit each |
| `0xF718A4` | Number of gold brick codes |
| `*[0xF1507C]` | Learned spells, 64 bit mask |
| `0xE0F8D8` | Spell definitions (`0x28` bytes); byte `+7` marks shop spells |
| `0xF763E0`, `0xF763EC` | Character count and unlock state |

Active extras are not written to the save game; this was checked by saving with an
active extra and loading that save in a new process.

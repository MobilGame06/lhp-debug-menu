# LHP Debug Menu

A debug menu for the Windows Steam version of *LEGO Harry Potter: Years 1-4*.
It is a `d3d9.dll` proxy that draws its own menu inside the game. The game executable and
data archives are not modified. An optional [MCP server](#mcp-server) lets an AI assistant
use the menu and play the game.

## Features

**Menu**

- Open it anywhere with **F6**: title screen, main menu, during play and in the pause menu.
- Keyboard and mouse. Opening it during play pauses the game.

**Levels**

- Start any chapter, unlocked or not: all 24 story chapters of years 1 to 4.
- Hogwarts for every year, hub areas, lessons and the bonus level.
- Every internal level file of the game.
- With or without the level intro, also directly from the title screen and main menu.

**Game flow**

- Start a new game from the menu.
- Skip all cutscenes, including the story prologue.
- Skip all videos, including the intro.

**Cheats** (not stored in your save)

- All 24 extras without buying them: invincibility, stud multipliers up to x10, stud magnet,
  fast magic, fast dig, detectors, disguises and more.

**Unlocks** (stored in your save)

- Add 100,000, 1,000,000 or 100,000,000 studs.
- Unlock all extras, characters and shop spells, and redeem all gold brick codes.

**MCP server** (optional, off by default)

- Everything above for an AI assistant, plus game state and screenshots.
- Play the game: walk, jump, cast, build, switch characters, with one or two players.

## Screenshots

The **Debug menu [F6]** button on the title screen:

![Title screen with the debug menu button](docs/images/title-screen.jpg)

| Levels | Game |
| --- | --- |
| ![Levels page](docs/images/menu-levels.png) | ![Game page](docs/images/menu-game.png) |
| **Cheats** | **Unlocks** |
| ![Cheats page](docs/images/menu-cheats.png) | ![Unlocks page](docs/images/menu-unlocks.png) |

### What is saved

| | Stored in your save |
| --- | --- |
| Cheats | No. They are off again after restarting the game. |
| Skip and MCP settings | No. They are kept in `LHP-DebugMenu.ini` in the game folder. |
| Unlocks and studs | **Yes, and they cannot be undone.** Each one has to be confirmed by selecting it twice. |

Back up your save before using the Unlocks page. Saves are in
`%APPDATA%\WB Games\LEGO® Harry Potter™\SavedGames`.

## Installation

You need the Windows Steam version of the game. See [Compatibility](#compatibility).

1. Download `lhp-debug-menu-vX.Y.Z.zip` from the
   [latest release](https://github.com/MobilGame06/lhp-debug-menu/releases/latest).
2. Close the game.
3. Open the game folder: in Steam, right-click the game, then **Manage** and
   **Browse local files**. It is the folder with `LEGOHarryPotter.exe`.
4. Copy `d3d9.dll` from the zip into that folder.
5. Start the game through Steam as usual and press **F6**, or use the
   **Debug menu [F6]** button on the title screen.

If the folder already contains another `d3d9.dll`, back it up first. Using the mod together
with another `d3d9` mod such as DXVK or ReShade is not supported.

The DLL is not code signed, so Windows or antivirus software may warn about it. Each release
includes a SHA-256 checksum of the zip, and you can [build](#building) the DLL yourself:

```powershell
Get-FileHash lhp-debug-menu-vX.Y.Z.zip -Algorithm SHA256
```

**Updating:** close the game and replace `d3d9.dll`. Your settings are kept.

### Troubleshooting

| Problem | Check |
| --- | --- |
| F6 does nothing | `LHP-DebugMenu.log` must exist in the game folder. If it does not, `d3d9.dll` is in the wrong folder. |
| The log says `unsupported` | Your game version differs, see [Compatibility](#compatibility). |
| The game does not start | Remove `d3d9.dll` and any other overlay or graphics mods, then try again. |

## Controls

A **Debug menu [F6]** button is also shown on the title screen, main menu and pause menu.

| Input | Action |
| --- | --- |
| F6 | Open / close |
| Esc | Close |
| Up / Down | Select |
| Left / Right | Level group on the Levels page, otherwise page |
| Tab / Shift+Tab | Next / previous page |
| Page Up / Page Down, Home / End | Scroll |
| Enter | Start or toggle the selected entry |
| Space | Toggle the level intro on the Levels page, otherwise same as Enter |
| Mouse | Click pages, groups and entries, scroll with the wheel, double click starts a level |

Opening the menu during play pauses the game. Closing it leaves you in the pause menu.

## Notes

- Starting a level does not change unlock flags. Characters, spells and progress still come
  from the running game.
- A level started from the title screen or main menu begins a new game that is **not saved**,
  like "New game, continue without saving".
- The game may autosave as usual, so use a separate save slot for experiments.
- "New game" is available on the title screen and main menu. The game then asks for a save slot.
- The publisher and legal screens at startup are not videos or cutscenes and are not skipped.
- Skipping cutscenes affects the whole game, including the story. Turn it off to watch them.
- The "All Levels" group also contains test and helper scenes that may not be playable.

## MCP server

`mcp/server.mjs` is a [Model Context Protocol](https://modelcontextprotocol.io) server for the
running game. It needs [Node.js](https://nodejs.org) 18 or newer and no packages. It is part
of the release zip as `mcp/server.mjs`; copy it to any folder you like.

1. Install the mod, start the game, press F6 and enable **Allow control through MCP** on the
   Game page. It is off by default and remembered afterwards.
2. Register the server with your MCP client, for example with Claude Code:

   ```bat
   claude mcp add lhp-debug-menu -- node "C:\path\to\mcp\server.mjs"
   ```

   Other clients use the command `node` with the path to `server.mjs` as its argument.

| Tool | Does |
| --- | --- |
| `get_state`, `screenshot` | Level, title/pause state, saved studs, settings; a picture of the game |
| `focus_game` | Restore the game window and bring it to the front |
| `list_levels`, `load_level`, `new_game` | The Levels page and "New game" |
| `set_skip`, `list_cheats`, `set_cheat` | Skip settings and the Cheats page |
| `add_studs`, `unlock` | The Unlocks page. Requires `confirm: true`, because it changes the save |
| `pause_game`, `debug_menu` | Pause menu and debug menu |
| `move`, `action` | Walk; jump, cast, special, switch character, cycle spells, menu navigation |
| `input`, `release_input` | Any combination of buttons and sticks, also as a sequence |

The game is controlled through a virtual Xbox controller inside the game process, so no driver
is needed and your key bindings do not matter. Player 1 and 2 are supported. A second player
joins with the action `pause`. In a level that was started without any input device (for
example from the title screen with the mouse), the same action takes control.

The game only responds while it renders. In full screen it is minimized as soon as another
window gets the focus; use `focus_game` to bring it back.

The mod listens on the named pipe `\\.\pipe\lhp-debug-menu`, which is not reachable over the
network. While the setting is enabled, any program running under your user account can
control the game and change the running save.

## Compatibility

Made for the 32-bit Windows Steam executable with PE timestamp `4C051B18`
(SHA-256 `6EE3DC4C3062972545F9FF4C3F6707E5D493A42E8E15FAF1452ABBE509854B00`).
The mod checks the code it relies on before using it. On any other version it stays
disabled; see `LHP-DebugMenu.log` in the game folder for details.

## Building

Requires the Microsoft C++ Build Tools with the x86 toolset and a Windows SDK.

```bat
build.cmd
```

The result is `build\d3d9.dll`, with no additional runtime dependencies. Copy it into the
game folder.

## Releasing

Add a `## X.Y.Z` section to `CHANGELOG.md`, update the version in `src/game.cpp` and
`mcp/server.mjs`, then push the tag `vX.Y.Z`. The
[release workflow](.github/workflows/release.yml) builds the DLL and publishes the release.

## Uninstalling

Close the game and delete `d3d9.dll`, `LHP-DebugMenu.ini` and `LHP-DebugMenu.log`
from the game folder.

## Project layout

| Path | Content |
| --- | --- |
| `src/proxy.cpp` | Direct3D 9 proxy and device hooks |
| `src/game.cpp`, `src/game.h` | Everything that reads or changes the game |
| `src/menu.cpp`, `src/menu.h` | Menu pages, layout and input |
| `src/render.cpp`, `src/render.h` | Drawing |
| `src/bridge.cpp`, `src/bridge.h` | Named pipe used by the MCP server |
| `src/pad.cpp`, `src/pad.h` | Virtual controllers |
| `mcp/server.mjs` | MCP server |
| `src/destinations.h` | List of named destinations |
| `src/d3d9.def` | DLL export |
| `docs/TECHNICAL.md` | How the mod works |
| `docs/images/` | Screenshots used in this file |
| `.github/workflows/release.yml` | Build and release for version tags |

## Disclaimer

Unofficial fan project, not affiliated with or endorsed by the LEGO Group, Warner Bros.,
TT Games or the rights holders of Harry Potter. No game files are included; you need your
own copy of the game.

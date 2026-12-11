# <img src="https://media.moddb.com/images/mods/1/72/71909/ao_icon-radar.png" alt="" width="32" height="32"> CS 1.6 Steam GoldSrc Client

An experimental, open-source replacement for Counter-Strike 1.6's
`cstrike/cl_dlls/client.dll`, built specifically for the original 32-bit Steam
GoldSrc engine.

[![Latest GitHub release](https://img.shields.io/github/v/release/FuryBaM/cs16-goldsrc-client?sort=date&label=Release&logo=github&color=3a6f41&style=flat-square)](https://github.com/FuryBaM/cs16-goldsrc-client/releases/latest)
[![Steam GoldSrc for Win32](https://img.shields.io/badge/Steam_GoldSrc-Win32-1b2838?logo=steam&style=flat-square)](#install-a-release)
[![Download on GameBanana](https://img.shields.io/badge/GameBanana-Download-8b5b00?logo=gamebanana&style=flat-square)](https://gamebanana.com/mods/695054)
[![Download on ModDB](https://img.shields.io/badge/ModDB-Download-a12a36?style=flat-square)](https://www.moddb.com/mods/cs-16-steam-goldsrc-client/downloads)
[![Join the Discord community](https://img.shields.io/badge/Discord-Community-4752c4?logo=discord&style=flat-square)](https://discord.gg/MdNWANmans)

The DLL keeps the native GoldSrc client ABI while restoring Counter-Strike
client features such as the original VGUI, weapon prediction, the HUD,
scoreboard, radar, spectator interface, voice indicators, and weapon events.
It is **not** a Xash3D or mobile client build and does not depend on Xash-specific
engine, renderer, or UI APIs.

> **This is the only client that compiles for the original Steam GoldSrc engine
> and works on multiplayer servers without crashes.**

[Browse the source](https://github.com/FuryBaM/cs16-goldsrc-client)
· [View the roadmap](ROADMAP.md)
· [Report an issue](https://github.com/FuryBaM/cs16-goldsrc-client/issues)

## Gameplay previews

### Weapon bob and strafe lean

![The weapon model bobs and leans as the player runs and strafes with a rifle and a pistol](https://media.moddb.com/images/mods/1/72/71909/cs16-v2026.12.10-bob-and-lean.gif)

### Scoreboard controls

![The scoreboard shows mute shortcuts and the Steam profile options in the player menu](https://media.moddb.com/images/mods/1/72/71909/cs16-v2026.12.10-scoreboard.gif)

### Spectating from the scoreboard

![A spectator switches the player they are watching from the scoreboard menu](https://media.moddb.com/images/mods/1/72/71909/cs16-v2026.12.10-scoreboard-spectate.gif)

<details>
<summary>3D previews in the class selection and buy menus</summary>

https://github.com/user-attachments/assets/07759748-c6cf-4b6d-bda3-c577302865ab

</details>

## Steam Guides

If you prefer a step-by-step setup guide with screenshots, or want to rate and
share the project within the Steam Community, check out the official guides:

- 🇬🇧 [English Setup Guide on Steam](https://steamcommunity.com/sharedfiles/filedetails/?id=3767117515)
- 🇷🇺 [Russian Setup Guide on Steam](https://steamcommunity.com/sharedfiles/filedetails/?id=3767105222)

## Important safety notice

This project replaces a game binary. Back up the original `client.dll` before
installing anything.

Use `-insecure` while developing or testing this client. Do not join
VAC-secured servers with a modified client module. Test it locally first.

## Highlights

- Native PE32/x86 Steam GoldSrc ABI with all 44 expected client exports.
- No dependency on `xash.dll`, `mainui.dll`, or mobile/render APIs.
- Original Steam `vgui.dll` and `vgui2.dll` integration with a VGUI1 fallback.
- VGUI2 team, model, and buy menus using the original CS 1.6 resources.
- Client-side weapon prediction and reconciliation through `HUD_PostRunCmd`.
- Restored Counter-Strike studio renderer, gait animation, and weapon events.
- Original CS HUD sprites and glyphs, with a Unicode fallback per string.
- Vanilla HUD layout by default; the reworked look is opt-in per element.
- Optional Steam avatars in the scoreboard, top roster, and spectator HUD.
- Improved kill feed, voice speaker display, overview radar, and spectator UI.
- Correct widescreen sniper scope rendering.
- Steam Rich Presence and optional Discord RPC without an extra Discord DLL.
- Static MSVC runtime in Release builds.

## Install a release

### 1. Download the client

Download the newest Win32 release from the
[Releases page](https://github.com/FuryBaM/cs16-goldsrc-client/releases/latest)
and extract it to a temporary folder.

### 2. Locate Counter-Strike 1.6

In Steam:

1. Open **Library**.
2. Right-click **Counter-Strike** and select **Properties**.
3. Open **Installed Files**.
4. Select **Browse**.

The game directory is normally named `Half-Life`. The file being replaced is:

```text
Half-Life\cstrike\cl_dlls\client.dll
```

### 3. Back up the original client

Close Counter-Strike completely, then copy the existing file to a safe name:

```text
Half-Life\cstrike\cl_dlls\client.dll
    ->
Half-Life\cstrike\cl_dlls\client.dll.original
```

Do not skip this step. The backup provides the fastest way to return to Valve's
original client.

### 4. Install the replacement

Copy the downloaded `client.dll` to:

```text
Half-Life\cstrike\cl_dlls\client.dll
```

Confirm replacement when Windows asks.

Copy the included `resource/cs16_client_*.res` files to `Half-Life/cstrike/resource`.

Do not copy `vgui.dll`, `vgui2.dll`, or `SDL2.dll` from Xash3D. This client uses
the versions shipped with the Steam installation.

### 5. Test locally

Add these launch options in Steam:

```text
-insecure -dev -console
```

Start Counter-Strike and run this command in the console:

```text
map de_dust2
```

Check movement, mouse input, team selection, the buy menu, firing, weapon
switching, HUD, radar, scoreboard, spectator mode, and voice chat before joining
any multiplayer server.

## Restore the original Steam client

Close Counter-Strike before restoring the DLL.

### Restore from your backup

Delete or rename the replacement `client.dll`, then rename:

```text
client.dll.original -> client.dll
```

The final path must be:

```text
Half-Life\cstrike\cl_dlls\client.dll
```

Remove `-insecure -dev -console` from the Steam launch options if you no longer
need them.

### Restore without a backup

If the backup is missing:

1. Open **Steam → Library**.
2. Right-click **Counter-Strike → Properties**.
3. Open **Installed Files**.
4. Select **Verify integrity of game files**.

Steam will download the original client again. Verification may also restore
other modified game files.

## Clone the repository

Install [Git for Windows](https://git-scm.com/download/win), open PowerShell, and
run:

```powershell
git clone https://github.com/FuryBaM/cs16-goldsrc-client.git
cd cs16-goldsrc-client
```

The default `master` branch contains the stable public version. To work with the
current development branch instead:

```powershell
git switch cs16cldll
git pull --ff-only
```

There are no Git submodules. The required HLSDK, SDL2, and VGUI headers and
import libraries are already included in the repository.

To update an existing clone later:

```powershell
git switch master
git pull --ff-only
```

## Build from source

### Requirements

- Windows 10 or Windows 11.
- **Visual Studio Community 2026** (18.x).
- The **Desktop development with C++** workload.
- **MSVC v145 C++ x64/x86 build tools**.
- A Windows 10 or Windows 11 SDK.
- Git for Windows.

The project uses C++17 and must be built as Win32/x86. A 64-bit DLL cannot be
loaded by the original Steam GoldSrc engine.

You do not need to download a separate HLSDK, SDL2 SDK, or VGUI SDK. The headers,
`SDL2.lib`, and the VGUI import library used by the project are tracked in this
repository.

### Build from Developer PowerShell

Open **Developer PowerShell for VS 2026** in the repository directory and run:

```powershell
msbuild .\cs16cldll.sln /m /p:Configuration=Release /p:Platform=x86
```

The compiled DLL will be written to:

```text
build\Release\client.dll
```

Verify the result before installing it:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\verify-client.ps1 `
  -Path .\build\Release\client.dll
```

The verification script checks that the output:

- is a PE32/x86 DLL;
- exports all 44 functions expected by Steam GoldSrc;
- does not export unexpected client entry points;
- does not import Xash3D libraries;
- imports the expected Steam GoldSrc `SDL2.dll` and `vgui.dll` libraries.

It also prints the SHA-256 hash of the built DLL.

### Build in Visual Studio

1. Open `cs16cldll.sln`.
2. Select **Release** as the configuration.
3. Select **x86** as the solution platform.
4. Select **Build → Build Solution**.
5. Run `scripts/verify-client.ps1` against `build/Release/client.dll`.

Do not select x64. The solution's `x86` platform maps to the project's Win32
configuration.

### Install your local build

After a successful build and verification:

1. Close Counter-Strike.
2. Back up `Half-Life\cstrike\cl_dlls\client.dll`.
3. Copy `build\Release\client.dll` over the game's client DLL.
4. Copy `build\Release\resource\cs16_client_*.res` into `Half-Life\cstrike\resource`.
5. Launch with `-insecure -dev -console`.
6. Test locally with `map de_dust2`.

### Add a client UI translation

Copy `cs16_client_english.res` in `cstrike/resource` to `cs16_client_<language>.res`,
for example `cs16_client_french.res`. Edit the quoted text on the right inside
the `Tokens` block, keep the token names, and save the file as UTF-8. Use
lowercase letters, digits, underscores or hyphens in the filename's language code.

Select it in the console with `cs_ui_language french`. Untranslated settings
and scoreboard labels use the English file, with built-in English available
when that file or a label is missing. Run `cs_localize_reload` after editing a file and reopen
the menu. Restart the game to refresh labels cached by legacy VGUI1 panels.
Use `cs_localize_status #CS16_Setting_Title` to check which files were read
and what a token resolves to. `cs_ui_language auto` follows the game language.

## Useful console commands

```cfg
cs_vgui_team                 // open team selection
cs_vgui_class_t              // open Terrorist model selection
cs_vgui_class_ct             // open Counter-Terrorist model selection
cs_vgui_buy                  // open the buy menu
cs_vgui_hide                 // close the active VGUI panel
cs_vgui2_status              // print VGUI2 interface status
cs_vgui_reload_commandmenu   // reload commandmenu.txt
inspect                      // play the current weapon model's inspect sequence, if present
+lookatweapon                // CS2-style alias for weapon inspect
cl_viewmodel_blend 1         // smooth viewmodel transitions (0 = classic GoldSrc for non-inspect sequences)
viewmodel_offset_x 0         // viewmodel horizontal offset (-2.5 to 2.5, mirrors with cl_righthand)
viewmodel_offset_y 0         // viewmodel forward/depth offset (-2.0 to 2.0)
viewmodel_offset_z 0         // viewmodel vertical offset (-2.0 to 2.0)
cl_bob 0.01                  // viewmodel bob strength (0 = off, 0.002 = minimal, 0.01 = normal)
cl_bobcycle 0.8              // viewmodel bob period (0.8 = 100% frequency, lower is faster)
cl_viewmodel_bob_style 1     // viewmodel bob style (0 = classic, 1 = modern)
cl_viewmodel_strafe_lean 0   // independent viewmodel lean when strafing (0 = off, 1 = on)
cl_viewmodel_strafe_lean_angle 3.5 // maximum strafe lean in degrees (0 to 7)
cl_viewmodel_strafe_lean_speed 1   // strafe lean response speed multiplier (0.25 to 3)
cl_mute_all [0|1]            // toggle (or set) session-wide voice and chat mute
cl_mute_enemy_team 0         // 1 = mute opposing team voice and chat (archived)
cl_mute_chat 1               // 1 = hide text chat from muted players (archived)
cs_test_centertext           // test the centered text HUD layer
cs_test_centertext #Cant_buy 90  // replay a localized message with arguments
cs_localize_status Cant_buy  // list loaded resource files, resolve one token
cs_localize_reload           // re-read localization files
```

Bind weapon inspect with `bind "f" "inspect"` or `bind "f" "+lookatweapon"`.
Press the bound key in game to start inspecting. The local client owns the
inspect animation for viewmodels with named inspect sequences.
Reloading, firing, or switching weapons ends the animation. Press the key again
once the weapon is ready. Presses during inspect or reload are discarded.
Set `cl_viewmodel_blend 0` to keep classic unblended
non-inspect transitions while keeping inspect transitions smooth.

Right-click while holding Tab to unlock the scoreboard cursor and use `Mute all`,
`Mute enemies`, per-player `Mute player` / `Unmute player`, `Copy SteamID`,
Steam profile actions, and `Spectate player` while spectating.

Disable the new viewport and use classic text menus:

```cfg
cs_vgui_enable 0
```

Re-enable it with `cs_vgui_enable 1`.

### HUD style

The client starts with the vanilla Counter-Strike 1.6 layout. Everything this
port reworked is opt-in, either all at once or one element at a time:

```cfg
hud_modern      // switch every reworked element on
hud_vanilla     // back to the stock look (default)
hud_style       // print which style each element currently uses
```

`hud_modern` and `hud_vanilla` just move the cvars below, so they can be put in
`userconfig.cfg` or `autoexec.cfg` like any other setting:

```cfg
cl_hud_modern 0             // master switch, 0 = vanilla (default)

cl_radar_overview -1        // square overview map instead of the radar sprite
cl_radar_style -1           // rings and guide lines drawn over the radar
cl_team_roster -1           // top panel with the team roster and Steam avatars
cl_spectator_hud_modern -1  // reworked spectator layout and player card
cl_scoreboard_avatars -1    // Steam avatars in the scoreboard
cl_killfeed_modern -1       // kill feed row panels, fading and 6 slots
cl_voice_modern -1          // speaker list panels with Steam avatars
cl_hud_inventory -1         // persistent bottom-right weapon and grenade list
```

Each element cvar takes three values: `-1` follows `cl_hud_modern`, `0` forces
the vanilla version, `1` forces the reworked one. So a vanilla HUD with only
the overview radar is:

```cfg
cl_hud_modern 0
cl_radar_overview 1
```

These cvars are archived, so a `config.cfg` written by an earlier build still
carries the old `1` defaults. Run `hud_vanilla` once after upgrading to get the
stock look.

### HUD font

Every HUD string -- scoreboard, spectator panels, text menus, MOTD -- and the
buy, team and model menus use the fonts Counter-Strike defines in its own
`resource/ClientScheme.res`, so the client's text matches the rest of the game.

```cfg
cl_hud_font 0  // 0 = the game's own scheme font (default)
               // 1 = the engine's bitmap font, falling back to the scheme font
               //     for characters it has no glyph for
```

Escape (in the buy menu, the team menu or a text menu) closes that menu first;
the pause menu only opens once nothing of the client's is left on screen.

### Client settings

Open the in-game settings panel with `cs_settings`. The same binding closes it.

```cfg
bind "F9" "cs_settings"
```

- **Crosshair** previews edits immediately, imports CS:GO and CS2 codes from
  the clipboard, and copies CS2 codes.
- **Viewmodel** adjusts weapon hand and smooth animation blending, with
  `viewmodel_offset_x/y/z` sliders and `CS2 Desktop` and `CS2 Classic` presets.
  The bob strength slider sets `cl_bob` from 0 to 0.0200 in steps of 0.0001.
  The tab also controls bob style, running bob frequency (50% to 200%), and
  strafe lean. Scroll with the mouse wheel or drag the scrollbar to see the
  controls farther down.
- **Radar** switches between the round radar and square map, configures CS2
  teammate colors, overview size/zoom, guides, background, classic range,
  opacity, and the location label. Its visibility control applies to the
  current map, like `drawradar` and `hideradar`.
- **HUD** changes the default style, overrides individual elements (including
  `cl_hud_inventory`), and switches the HUD font.
- **Menus** controls 3D model previews for the team, class, and buy menus,
  along with the choice between graphical and text menus. The archived
  `cs_vgui_3d_preview` setting also works from the console.
- **Gameplay** toggles classic crosshair recoil tracking, uniform player models,
  enemy/chat mutes, scoreboard health/money columns, and Steam/Discord Rich
  Presence.

### Crosshair

The crosshair stays pinned to the centre of the screen, as it does in the stock
client. Set a positive scale to let it ride the recoil instead:

```cfg
cl_recoil_crosshair_scale 0  // 0 = never moves (default), 1 = follows the recoil
cl_dynamiccrosshair 1        // unrelated: the classic spread-driven gap
```

Import a CS:GO or CS2 crosshair code from the console. The imported profile is
saved in the client configuration. Export prints a current-format CS2 code,
and reset returns to the standard CS 1.6 crosshair.

```cfg
crosshair_import CSGO-wAD3c-ykt5L-zvZ98-vBisR-6sWPA
crosshair_export
crosshair_reset
```

The imported profile uses CS 1.6 weapon spread and recoil. Older CS:GO styles
are converted to the corresponding CS2 styles.

### Radar

```cfg
cl_radar_scale 32           // world units per radar pixel, 4-128; lower zooms in
cl_radar_alpha 180          // grid and marker intensity, 40-255
cl_radar_show_location 1    // show the current location below the radar
cl_radar_teammate_colors 1  // 1 = CS2 teammate palette on overview and roster
cl_radar_overview_size 100  // overview radar size percentage (70-160)
cl_radar_overview_zoom 1.0  // overview radar zoom centered on player (1.0-2.5)
```

HTML MOTD payloads sent to the legacy HUD are sanitized (stripping `<style>`,
`<script>`, and raw tags while keeping paragraphs, headings, lists, and entities)
so server welcome screens remain readable in plain HUD text.

### Spectator HUD

While spectating, duck (CTRL by default) hides and shows the spectator panels.
The same toggle is available as a command, so it can be bound elsewhere:

```cfg
bind "v" "_spec_toggle_menu"
```

### Steam and Discord presence

Steam Rich Presence is enabled by default and displays the current map:

```cfg
cl_steam_rich_presence 1 // 0 = disabled
```

Discord RPC requires an Application ID from the
[Discord Developer Portal](https://discord.com/developers/applications):

```cfg
cl_discord_appid "123456789012345678"
cl_discord_rpc 1
```

Discord must be running on the same computer. Disable the integration with
`cl_discord_rpc 0`.

## Troubleshooting

- **MSB8020 / v145 was not found:** install Visual Studio 2026 and the MSVC v145
  x64/x86 build tools through Visual Studio Installer.
- **Windows SDK was not found:** add a Windows 10 or Windows 11 SDK under
  **Visual Studio Installer → Individual components**.
- **The DLL has the wrong architecture:** build with `Platform=x86`; never use
  x64 for the Steam GoldSrc client.
- **Windows cannot replace the DLL:** close Counter-Strike and wait for the game
  process to exit before copying the file.
- **`SDL2.dll` or `vgui.dll` is missing:** verify the Counter-Strike files in
  Steam. Do not use DLLs copied from Xash3D.
- **The VGUI2 viewport does not start:** run `cs_vgui2_status`. The client keeps a
  VGUI1 fallback when the required Steam interfaces are unavailable.
- **An unimplemented `VGUIMenu` opens:** the client falls back to the classic
  text menu. Open the menu again after the fallback is applied.

Debug builds write startup and server-message traces to:

```text
%TEMP%\cs16_goldsrc_startup.log
```

## Technical notes

The DLL is based on the standard Half-Life client lifecycle, with Counter-Strike
HUD, event, and shared-weapon code adapted from
[Velaron/cs16-client](https://github.com/Velaron/cs16-client).

The VGUI2 client dynamically opens Steam's `vgui2.dll`, validates the required
GoldSrc interfaces, and publishes `VClientVGUI001`. It deliberately avoids a
hard `vgui2.dll` import so that VGUI1 remains available as a fallback. The VGUI2
panel is registered directly as an `IClientPanel`, without linking an
incompatible static `vgui_controls.lib`.

Server-only callbacks such as `PRECACHE_MODEL`, `PRECACHE_SOUND`, and `SET_MODEL`
are isolated from the client prediction adapter. This allows shared weapon code
to run through `HUD_PostRunCmd` without calling unavailable server functions.

## Support the project

If you find this project useful and would like to support ongoing development, bug fixes, and feature updates:

- 🌐 **[Open Collective](https://opencollective.com/cs16-goldsrc-client)** — Transparent recurring or one-time contributions.
- ⚡ **[Boosty](https://boosty.to/furybam)** — Support via cards (CIS / local payment options).
- 🪙 **USDT (TON):** `UQCXmlA7IMUDc-RKbj9nKP14AuF4OAVjqCJA6ukQNZVsrbfs`
- 🪙 **USDT (TRC20):** `TJZCmbbwVrtnTNtvoDTESReFqg1uQG6cAs`

## License and credits

This repository is distributed under the GNU General Public License v3.0. See
[`LICENSE.txt`](LICENSE.txt).

VGUI2 headers derived from the Source 1 SDK are stored under
`external/hl1_source_sdk` together with Valve's license and third-party notices.

Credits:

- Valve and the Half-Life SDK contributors.
- [Velaron/cs16-client](https://github.com/Velaron/cs16-client) for the
  Counter-Strike client code used as an upstream reference.

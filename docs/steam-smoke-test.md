# Steam GoldSrc smoke test

Use a Windows Steam installation of Counter-Strike 1.6 with `hl.exe` and
`hlds.exe`. Keep Steam running and close any open Counter-Strike or Half-Life
session. Build the Win32 client before running the test.

From the repository root in PowerShell:

```powershell
.\scripts\verify-client.ps1 -Path .\build\Release\client.dll
.\scripts\smoke-steam.ps1 -SteamGameDir 'C:\Program Files (x86)\Steam\steamapps\common\Half-Life'
```

The runner uses the Release client by default. Pass `-ClientDll` to test a
different build. It makes temporary copies of the game for the client and the
dedicated server. Allow roughly 2 GB of temporary disk space for a standard
installation. The client runs in windowed OpenGL at 800×600, with sound disabled.
The server listens on `127.0.0.1:27055` in LAN mode and both processes use
`-insecure`. Use `-ServerPort` if the port is occupied.

Use `-Resolution` to select the video mode and `-Fullscreen` to reproduce a
fullscreen session. For fullscreen, the runner temporarily switches the primary
display to the requested mode and restores it after the test. The display must
support the requested resolution.

```powershell
$gameDir = 'C:\Program Files (x86)\Steam\steamapps\common\Half-Life'
.\scripts\smoke-steam.ps1 -SteamGameDir $gameDir -Resolution 640x480 -Fullscreen
.\scripts\smoke-steam.ps1 -SteamGameDir $gameDir -Resolution 1280x720
```

| Step | Evidence checked by the runner |
| --- | --- |
| Startup | Steam GoldSrc prints its engine build and OpenGL renderer. |
| Local session | The client signs on to a listen server on `de_dust2`, and `status` reports one active player. |
| Dedicated connection | The client connects to the loopback address and signs on to the dedicated `de_dust2` session. |
| Scoreboard | The runner uses Tab's `+showscores` command and captures frames before, during, and after it. Every image must match the requested dimensions and contain visible pixels. |
| Map change | The dedicated server receives `changelevel de_inferno` and the client signs on to the new map. |
| Reconnect | The client disconnects, connects to the same address and signs on to `de_inferno` again. |
| Exit | The server logs the disconnect and the client shuts down normally with exit code zero. |

A pass prints `PASS` and exits with code zero. The runner prints the directory
containing `client.log`, `server.log`, `client-sha256.txt` and the three BMPs
(`connected`, `scoreboard`, and `scoreboard-closed`), and removes the temporary
game copies. Inspect the captures to check the frame and HUD visually. On failure,
use the logs to identify the stage that did not finish. If startup is slow, raise
`-TimeoutSeconds`. If map loading or sign-on outlasts the wait between commands,
raise `-StageFrames` and the overall timeout as needed.

## Run in GitHub Actions

Register a self-hosted Windows x64 runner with the custom label `steam-goldsrc`.
Run the runner in the logged-in desktop session with Steam running, Counter-Strike
1.6 installed, and OpenGL available. Close any running game before starting the job.

Once the workflow is on the repository's default branch, open **Actions → Smoke
test Steam GoldSrc → Run workflow** and select the branch to test. Leave
`steam_game_dir` blank for the default Steam library, or enter the absolute
path to the `Half-Life` directory on the runner.

The workflow builds and checks the Win32 DLL on a GitHub-hosted runner. On the
Steam machine, it runs one test at a time across fullscreen 640×480, windowed
800×600, and windowed 1280×720. The job output shows the result and path to the local logs.
Pushes and pull requests continue to run the build and ABI checks on
GitHub-hosted runners.

## Client unit tests

Run from a Visual Studio Developer PowerShell.

~~~powershell
msbuild .\tests\client_tests.vcxproj /m /p:Configuration=Release /p:Platform=Win32
.\build\tests\client_tests.exe
~~~

The tests cover message decoding, CS:GO import and CS2 share-code round trips,
resource localization and formatting, and saving and restoring voice mutes.
The Win32 CI workflow runs them after the ABI check.

## Bug reports

Run `cs_client_status` in the game console and include the output. It reports
the active menu renderer, VGUI availability, Steam and Discord integration,
HUD style overrides and crosshair profile settings. Use `cs_ui_language auto`,
`cs_ui_language english` or `cs_ui_language russian` to check the translations
in `cstrike/resource/cs16_client_*.res`. The `auto` setting follows the engine
language. `cs_localize_status` shows which translation files were loaded.

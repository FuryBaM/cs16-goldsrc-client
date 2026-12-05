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

| Step | Evidence checked by the runner |
| --- | --- |
| Startup | Steam GoldSrc prints its engine build. |
| Local session | The client signs on to a listen server on `de_dust2`, and `status` reports one active player. |
| Dedicated connection | The client connects to the loopback address and signs on to the dedicated `de_dust2` session. |
| Map change | The dedicated server receives `changelevel de_inferno` and the client signs on to the new map. |
| Reconnect | The client disconnects, connects to the same address and signs on to `de_inferno` again. |
| Exit | The server logs the disconnect and the client shuts down normally with exit code zero. |

A pass prints `PASS` and exits with code zero. The runner prints the directory
containing `client.log`, `server.log` and `client-sha256.txt`, and removes the
temporary game copies. On failure, use the logs to identify the stage that did
not finish. If startup is slow, raise `-TimeoutSeconds`. If map loading or
sign-on outlasts the wait between commands, raise `-StageFrames` and the overall
timeout as needed.

## Run in GitHub Actions

Register a self-hosted Windows x64 runner with the custom label `steam-goldsrc`.
Run the runner in the logged-in desktop session with Steam running, Counter-Strike
1.6 installed, and OpenGL available. Close any running game before starting the job.

Once the workflow is on the repository's default branch, open **Actions → Smoke
test Steam GoldSrc → Run workflow** and select the branch to test. Leave
`steam_game_dir` blank for the default Steam library, or enter the absolute
path to the `Half-Life` directory on the runner.

The workflow builds and checks the Win32 DLL on a GitHub-hosted runner, then
runs the smoke test with that artifact on the Steam machine. The job output
shows the result and the path to the local logs. Pushes and pull requests
continue to run the build and ABI checks on GitHub-hosted runners.

# Roadmap

This roadmap tracks the work required to turn the current experimental Steam
GoldSrc client replacement into a stable, maintainable release. It is ordered by
risk and dependency rather than by estimated completion date.

## Project boundaries

The project targets the original 32-bit Steam GoldSrc engine and preserves its
native client ABI. It remains a replacement for
`cstrike/cl_dlls/client.dll`, not a standalone game, server DLL, Xash3D port, or
mobile client.

Changes should preserve compatibility with stock Counter-Strike 1.6 resources
and servers. Optional integrations must fail gracefully when their runtime
interfaces are unavailable.

## Current foundation

The following foundation is already in place:

- [x] Native PE32/x86 build with all 44 expected Steam GoldSrc client exports.
- [x] CI build and ABI/import verification.
- [x] VGUI1 integration and a VGUI2 viewport with a VGUI1 fallback.
- [x] Team, class, and buy menus.
- [x] Shared movement and weapon prediction through `HUD_PostRunCmd`.
- [x] Counter-Strike weapon events and studio model rendering.
- [x] HUD, scoreboard, radar, spectator UI, voice indicators, and widescreen scope.
- [x] UTF-8/CP1251-aware HUD and menu text rendering.
- [x] Steam avatars and Rich Presence.
- [x] Optional Discord Rich Presence.
- [x] In-game client settings, including configurable weapon bob and
  independently adjustable strafe lean.

## Phase 1 — Stabilization

Goal: make the existing feature set dependable before expanding it.

- [x] Build a repeatable [Steam smoke test](docs/steam-smoke-test.md) covering
  startup, local play, dedicated connection, map change, reconnect, and shutdown.
- [ ] Test every stock weapon for firing, reload, recoil, animation, sound, and
  prediction reconciliation under latency and packet loss.
- [x] Restore `CL_MuzzleFlash` on Steam GoldSrc.
  [v2026.12.06 release notes](https://github.com/FuryBaM/cs16-goldsrc-client/releases/tag/v2026.12.06)
- [x] Fix the VGUI1 shutdown crash when applying a resolution change through
  Options → Video.
- [x] Audit active server-message readers for malformed or truncated payloads
  and make failure behavior deterministic.
- [x] Match the stock Steam client's `HudTextPro` and `HudTextArgs` behavior
  for HUD hints and formatted announcements.
- [x] Show unknown HUD text effects as static text for three seconds, using the
  standard effect 0 drawing path.
- [x] Document how `Health` drives the local HUD and life-state checks while
  `HealthInfo` supplies the scoreboard's HP column.
- [x] Remove the unused `numericalmenu`, `numericalmenu_clientonly`, and
  `checkscoreboard` client variables.
- [x] Release cached avatar and HUD textures on VGUI2 viewport shutdown.
- [ ] Verify repeated map changes and reconnects do not leak VGUI panels, Steam
  avatar textures, temporary entities, or Discord handles.

## Phase 2 — Stock UI completeness

Goal: make the replacement behave consistently across the complete stock client
flow.

- [ ] Inventory every stock `VGUIMenu` ID emitted by Counter-Strike 1.6.
- [ ] Implement the remaining stock VGUI menus or document why a text-menu
  fallback is required.
- [x] Keep an unsupported `VGUIMenu` fallback local to that menu ID and show
  legacy text when the server supplies it.
- [x] Load the team, class, and buy menus from stock resources and localization
  tokens.
- [x] Load client settings and scoreboard strings from editable EN/RU `.res`
  files and support custom translations. Keep built-in English for those
  client UI strings when a translation is missing.
- [ ] Replace remaining hard-coded labels, including those in the VGUI1
  command-menu fallback, with stock localization tokens where available.
- [x] Use right-click to go back in the buy menu and consume the click so it
  cannot trigger secondary fire.
- [ ] Validate mouse, keyboard, number-key, Escape, Back, autobuy, and rebuy
  behavior for every menu. Check unsupported `VGUIMenu` IDs with and without
  server-supplied fallback text.
- [ ] Test VGUI1 and VGUI2 layouts at 4:3, 16:9, 16:10, and ultrawide
  resolutions.
- [ ] Remove hard-coded HUD decoration colors and move them into a theme or
  resource definition.
- [x] Format plain-text and HTML MOTDs as readable text in the legacy HUD.
- [x] Check scoreboard and team roster layout in a local 16×16 bot match.
- [ ] Verify scoreboard, radar, spectator cards, voice indicators, and Steam
  avatars with 32 human players on a full server.

## Phase 3 — Compatibility and diagnostics

Goal: make failures diagnosable and isolate engine-version differences.

- [ ] Add a documented compatibility matrix for supported Steam GoldSrc builds,
  Windows versions, and common server configurations.
- [ ] Test clean installs with missing optional VGUI2, Steam, and Discord
  interfaces to confirm graceful fallback.
- [x] Add `cs_client_status` to report the viewport, active menu renderer,
  Steam, Discord, HUD styles, and crosshair settings.
  [Diagnostic commands](docs/steam-smoke-test.md#bug-reports)
- [ ] Extend runtime diagnostics to include the ABI and prediction state.
- [x] Compile startup tracing into Debug Win32 builds only.
- [ ] Bound debug trace log growth during long-running sessions.
- [ ] Validate localization with English, Russian, UTF-8, and CP1251 server text.
- [ ] Test demo recording/playback, spectator transitions, HLTV, and reconnects.
- [ ] Decide whether the CS:CZDS-only `EV_CreateExplo` event should be
  implemented, isolated as optional compatibility code, or removed from the
  CS 1.6 build.

## Phase 4 — Maintainability

Goal: reduce the cost and risk of future changes.

- [x] Build the client in a dedicated Win32 solution.
- [ ] Finish separating client-required code from inherited HLSDK server and
  tool sources, and document the shared build inputs.
- [x] Document the upstream revision, local file mapping, and Steam-specific
  adaptations for prediction. [Prediction upstream](docs/upstream-prediction.md)
- [ ] Document the ownership and adaptation status of the remaining
  upstream-derived files.
- [ ] Define a review procedure for syncing prediction and shared-weapon fixes
  without overwriting Steam-specific adaptations.
- [x] Fix Win32 compiler warnings, including `C4018` in
  `public/pman_triangleffect.h`. Release CI builds with zero warnings.
  [Win32 CI run](https://github.com/FuryBaM/cs16-goldsrc-client/actions/runs/48544887376)
- [ ] Enforce a warning baseline for project-owned code in CI.
- [x] Run focused unit tests for message decoding, crosshair codes,
  localization resources and formatting, and voice mute persistence in
  Release Win32 CI. [Client unit tests](docs/steam-smoke-test.md#client-unit-tests)
- [ ] Add coverage for menu routing and remaining VGUI resource parsers.
- [ ] Add Debug Win32 CI coverage alongside the required Release Win32
  build and ABI verification.
- [ ] Document contribution, coding-style, regression-report, and release
  procedures.

## Version 1.0 release criteria

Version 1.0 is ready when all of the following are true:

- [x] Release Win32 builds from a clean CI checkout and passes the
  export/import verifier.
- [ ] Confirm Release Win32 build reproducibility across independent clean builds.
- [ ] The release candidate completes the full smoke-test matrix without
  crashes or stuck input. The v2026.12.10 DLL passed startup, local play,
  loopback dedicated play, scoreboard, map change, reconnect, and shutdown
  on Steam GoldSrc build 10210.
- [ ] Stock weapons and grenades pass prediction and event regression testing.
- [ ] Stock team, class, buy, scoreboard, radar, voice, and spectator flows work.
- [ ] Unsupported optional interfaces fall back without breaking the session.
- [ ] Known compatibility limitations are documented.
- [ ] Installation, restoration, troubleshooting, and release notes are current.
- [ ] A release candidate has been tested on local play and multiple public or
  dedicated servers with `-insecure`.

## Suggested test matrix

| Area | Minimum coverage |
| --- | --- |
| Build | Debug x86, Release x86, clean checkout |
| Display | 4:3, 16:9, 16:10, ultrawide |
| Session | local map, listen server, dedicated server, reconnect, map change |
| Network | low latency, high latency, packet loss |
| UI | VGUI2 enabled, VGUI1 fallback, text-menu fallback |
| Gameplay | all weapons, grenades, buy flow, death, spectator, HLTV |
| Text | English, Russian, UTF-8, CP1251, long server messages |
| Optional APIs | Steam available/unavailable, Discord enabled/disabled |

## Backlog policy

Keep this file focused on milestones and release criteria. Concrete defects and
small implementation tasks should be tracked as GitHub issues and linked from
the relevant phase. Track implementation separately when runtime validation
is still pending. Mark runtime checks complete only after testing in the
original Steam GoldSrc engine.

# Verification matrix
Record PASS / FAIL / NOT RUN, evidence, configuration and date for each check.
No blank success claims. Build success does not verify the game's behavior.

## M0
- Verify supplied ROM SHA1 and upstream supported hash entry.
- Verify pinned checkout and recursively initialized submodule status.
- Configure and build Release x64; retain logs and executable/resource paths.
- Extract local ROM via ExtractAssets; verify nonempty oot.o2r and soh.o2r.
- Launch, create a disposable test save, enter Kokiri Forest, move/interact.
- Restart and reload that save without affecting existing real saves.

## M1-M2
- Switch Classic/Modern; restart; scale/reduced-motion settings persist.
- Health, magic, rupees and action prompts reflect actual state; no duplicate HUD.
- Verify no-game/title/file select, gameplay, pause, cutscene, shop, ocarina,
  damage/low health and death. Magic absent/unlocked must both behave correctly.
- Verify 4:3, 16:9, 21:9 and window resizing; 720p, 1080p, 4K where possible.
- Verify Windows DPI scaling; text/focus stays readable at UI scale extremes.
- Keyboard/mouse and available Xbox/PlayStation controller: focus, confirm/back,
  opening/closing menus and no input bleed or stuck keys. Mark absent hardware.
- Classic behavior remains faithful with Modern disabled.
- Compare performance in the same scene/configuration; record actual results.

## M3+
- Only owned/equippable items; actual equip action and restrictions respected.
- Inventory/map/equipment/back actions work, no fabricated or cosmetic state.
- Save backups restored in a disposable test profile before any migration.
- Missing optional mod assets fall back cleanly; no crash from absent packs.

If UI automation or gameplay cannot be performed, complete independent build
and code checks, then provide exact human steps and mark these items NOT RUN.

## Results — 2026-10-10, Release x64, DirectX 11, RTX 4070 Laptop, display 2560x1600
Automated runs use `scripts/qa/qa_run.py` (Warp Point boot into Kokiri Forest, debug save
context, isolated data dir); screenshots in `logs/qa-2026-10-10/`.

| Check | Result | Evidence / notes |
| --- | --- | --- |
| ROM SHA1 + supportedHashes | PASS | doctor.ps1, bootstrap.ps1, torch log |
| Pinned checkout + submodules | PASS | bootstrap.ps1 |
| Release x64 build | PASS | logs/build-release-run2.console.log |
| ExtractAssets, nonempty archives | PASS after upstream tool fix | oot.o2r 33,914,022 B; soh.o2r 4,447,537 B |
| Launch to title | PASS | 01-baseline-title |
| Disposable save, Kokiri Forest via file select, restart/reload | NOT RUN | needs a player; gameplay itself verified via warp boot |
| Classic/Modern switch + persistence across restart | PARTIAL | values in config applied on every restart; toggling via UI NOT RUN |
| HUD reflects real state, no duplicates | PASS | 14 hearts, magic 48/48, 150 rupees, A prompt after B |
| No-game/title | PASS | Modern mode on, title screen without Modern HUD (10-modern-title-no-hud) |
| Pause, cutscene, shop, ocarina, damage/low health, death | NOT RUN | inherited from Interface_Draw hooks; automated pause/ocarina/fall-damage runs were skipped because the game window opened minimized (key safety check refused to send input) |
| Magic absent / unlocked | PARTIAL | unlocked PASS; absent NOT RUN (same gate as original) |
| 4:3, 16:9, 21:9; 720p/1080p | PASS | 02–05, 07 |
| 4K, live window resize | NOT RUN | display limit; manual |
| DPI scaling, UI scale extremes | PARTIAL | 75%/200% PASS (07–09); Windows DPI not varied |
| Keyboard/mouse/controller in menu | NOT RUN | single key sent to game only; no controller attached during test |
| Classic faithful | PASS | 02 matches baseline HUD |
| Performance, same scene | PASS (coarse) | process CPU/10 s baseline 0.36–1.22 s vs Modern 0.56–0.67 s; ~270 MB both |

## Results — 2026-12-25/26, Release x64, DirectX 11, RTX 4070 Laptop, display 2560x1600
Sessions driven by `scripts/qa/qa_play.py` (keys and clicks sent to the game window only) and `scripts/qa/qa_remote.py`
(console commands), each with its own copy of the player's settings; captures in `runtime/_qa/play-*`. Details:
STATUS.md "Sessione 11" and BUG_HUNT.md entries 19-56.

| Check | Result | Evidence / notes |
| --- | --- | --- |
| Disposable save through the file selection: new game, opening, Kokiri Forest, talk, save from the pause | PASS | new file "AA", 3 hearts; `runtime/_qa/save-kokiri` |
| Restart and reload of that save without touching real saves | PASS | `--save` boots and the file selection use copies |
| Classic/Modern switch in the menu while playing, and back | PASS | original HUD, pause and Game Over in Classic |
| Scale 150% and 200%, transparent panels, reduced motion | PASS | HUD, pause, Game Over |
| HUD follows the real state, no duplicates | PASS | hearts, magic, rupees, keys, item buttons, ammunition, clock, archery score, carrots; pause filmed frame by frame: no original buttons for an instant |
| Pause, cutscene, shop, ocarina, damage, low health, death and "Continue playing?" | PASS | |
| Magic absent | PASS | new game with 3 hearts: no magic bar |
| 4:3, 16:9, 21:9, live window resize (640x360 to 2200x930, portrait) | PASS | |
| Keyboard and mouse in menus: focus, confirm, back, click, wheel, right click | PASS | posted input; captured mouse (camera, aiming) NOT RUN, needs a person |
| Physical controller | NOT RUN | none attached; only mappings and symbols checked |
| 4K, Windows DPI scaling | NOT RUN | display limit |
| Classic faithful | PASS | |
| Only owned items can be equipped; equip, map, quest status and back work | PASS | keys 1/2/3 and mouse |

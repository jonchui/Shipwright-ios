# Saved Sessions — plan (R12)

A list of the saved games (date/time, where the player was), tap one to load it, and a
**Save & Reload** button (save, then load from the last saved). Read-only research: nothing
below is implemented yet.

## 1. What a `.sav` file contains

Files live in the app container's `Documents/Save/`: `file1.sav`, `file2.sav`, `file3.sav`
(save slots 0, 1, 2 — `SaveManager::GetFileName`, `vendor/Shipwright/soh/soh/SaveManager.cpp:126`)
and `global.sav`. **They are plain JSON**, written atomically (temp + `fsync` + rename) by
`SaveManager::WriteFileSafely` (`SaveManager.cpp:63`). Top level: `version`, `fileType`,
`sections.{base, sohStats, trackerData, hintTrackerData, itemTrackerData}`.

Fields that matter, all under `sections.base.data` (written by `SaveManager::SaveBase`,
`SaveManager.cpp:2261`):

| Field | JSON key | Meaning |
| --- | --- | --- |
| Scene number | `savedSceneNum` | `SCENE_*` id; set to `play->sceneNum` at save time (`Play_PerformSave`, `vendor/Shipwright/soh/src/code/z_play.c:2344`; also kaleido save `z_kaleido_scope_PAL.c:4685`). This is the same value `GuideState_Read` reads live (`app/ios/guide-panel/Engine/GuideState.c:17`). **Use this for "where the player was".** |
| In-game clock | `dayTime` | `0..0xFFFF` = 00:00..24:00. Hour = `dayTime * 24 / 65536`, minute = `(dayTime * 1440 / 65536) % 60` (engine's own conversion, `vendor/Shipwright/soh/src/code/z_kankyo.c:885-893`). Night is `dayTime > 0xC000 || dayTime < 0x4555` (`z_play.c:479`). |
| Day count | `totalDays` | nights elapsed since the file began. Display as "Day N" = `totalDays + 1`. |
| Night flag | `nightFlag` | 1 when saved at night (corroborates `dayTime`). |
| Respawn entrance | `fw.entranceIndex`, `fw.roomIndex` | Last entrance used (Farore's Wind / respawn point). `fw.roomIndex` is the **entrance's** room, not the room the player stood in (0 in every backup here). |
| Misc | `playerName` (u8[8], not ASCII — 171,223,…), `linkAge`, `isMasterQuest`, `healthCapacity`, `deaths` | Not needed; don't show `playerName`. |

Under `sections.sohStats.data` (`gameplaystats.cpp:331`):

- `fileCreatedAt` — Unix **milliseconds** the file was created (e.g. `1797913403701`), not the
  last save. `firstInput` similar.
- `playTimer` — frames of play; seconds = `playTimer / 2` (`gameplaystats.h:33`). Good for
  "time played" on a row.
- `sceneTimestamps[]` + `tsIdx` — one entry per scene/room the player **left**
  (`z_play.c:654-677`, `z_room.c:699-707`). The last entry is the previous room, not the current
  one; `stats.roomNum` is not serialised. So **the current room cannot be read from the save.**
  Optional nicety: if the last entry's `scene == savedSceneNum`, its `room` is a good guess for
  the room the player was in a moment before saving (and `ResolveSceneID`,
  `gameplaystats.cpp:394`, turns grotto/windmill rooms into names).

**Timestamp.** The engine stores no wall-clock "last saved at" in the `.sav`. The save time is
the file's **modification time** — verified against the backups in `work/save-backup-*`: the
23:09 backup's `file1.sav` has mtime Dec 23 20:42, which matches `playTimer` having last moved
in the 20:42 backup. (`scripts/save-transfer.py:112` already uses `st_mtime` for the same
reason.) Optional hardening: a one-line overlay patch adding `SaveData("savedAt", GetUnixTimestamp() * 1000)`
in `SaveBase` — unknown keys are ignored by older loaders (`LoadData` only reads named keys,
`SaveManager.cpp:130`), so it is backward compatible — and read it when present, falling back
to mtime.

Worked example (latest backup, `work/save-backup-20261223-230951/Save/file1.sav`):
`savedSceneNum` 1 → "Dodongo's Cavern"; `dayTime` 56054 → 20:31; `totalDays` 13 → Day 14;
`nightFlag` 1; mtime Dec 23 20:42; `playTimer` 300701 → 41 h 46 m played.

## 2. Reading the saves in the app

Parse in **Swift** with `JSONSerialization` — the files are JSON, so no C is needed to read
them. One small Swift file, e.g. `app/ios/SaveSessions.swift` (next to `SohVisionApp.swift`,
or under `app/ios/guide-panel/Sources/GuideCore/` if it should join the flag-clean Swift
target via the same patch mechanism as 0077):

```
struct SavedSession { slot: Int; url: URL; savedAt: Date; scene: Int; sceneName: String;
                      hour: Int; minute: Int; day: Int; isNight: Bool; playSeconds: Int;
                      roomGuess: Int? }
func readSavedSessions(saveDirectory: URL) -> [SavedSession]   // pure, table-testable
```

- Directory: `FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)` + `Save`.
  (Engine side: `Ship::Context::GetPathRelativeToAppDirectory("Save")`, `SaveManager.cpp:127`.)
- Enumerate `file1.sav`…`file3.sav` only; ignore `*.temp`, `*.bak`, `global.sav`.
- Pure helpers, each with a doc comment and table tests: `inGameClock(dayTime:) -> (hour, minute)`
  and `sceneName(scene:) -> String`.

**Scene-name table.** The engine's canonical list is `sceneNames` in
`vendor/Shipwright/soh/soh/util.cpp:17-129` (111 entries, index = `SCENE_*` value; read via
`SohUtils::GetSceneName`, `util.cpp:693`). Copy it into Swift as `static let sceneNames: [String]`
(one array literal; comment citing `util.cpp:17`), plus the two special cases from
`ResolveSceneID` (`gameplaystats.cpp:394-435`): grottos (`SCENE_GROTTOS`) and
`SCENE_WINDMILL_AND_DAMPES_GRAVE` room 6 → "Windmill". Out-of-range → "Unknown place".
Alternative: a C function `SaveSessions_SceneName(int)` next to `GuideState.c` compiled into
`soh` — but `SohUtils` is C++, so it would need an `extern "C"` wrapper in an overlay patch;
the Swift table is simpler and testable.

No new engine read is needed for the list. One tiny engine read is useful for the UI: the
active slot (`gSaveContext.fileNum`, `0xFF` when no file is loaded). Either add
`SaveSessions_CurrentSlot()` beside `GuideState.c` (it reads `gSaveContext` the same way) or
infer "active" from the file just written. Recommend the helper: `int SaveSessions_CurrentSlot(void)`
returning `gSaveContext.fileNum` when `gPlayState != NULL`, else `-1`.

## 3. How loading works from the engine

- The in-game load function is **`Sram_OpenSave()`** (`vendor/Shipwright/soh/src/code/z_sram.c:79`).
  It calls `Save_LoadFile()` → `SaveManager::Instance->LoadFile(gSaveContext.fileNum)`
  (`SaveManager.cpp:2899`, `1358`), then picks `gSaveContext.entranceIndex` from
  `savedSceneNum` (dungeons → dungeon entrance; overworld → saved entrance if the
  `RememberSaveLocation` CVar is on, else Link's House / Temple of Time) and applies fixes
  (3 hearts minimum, scarecrow song, etc.).
- The **file-select** path (`FileChoose_LoadGame`, `z_file_choose.c:2705`) sets
  `gSaveContext.fileNum = slot`, calls `Sram_OpenSave()`, resets transient fields, then
  `SET_NEXT_GAMESTATE(&state, Play_Init, PlayState)`.
- The **in-game** path to copy is `BetterSaveMenu.cpp:126-200` (case 7): from inside a running
  `PlayState`, after `Sram_OpenSave()` it resets `respawnFlag`, `seqId`, magic/timer state,
  sets `play->state.running = false`, `SET_NEXT_GAMESTATE(&play->state, Play_Init, PlayState)`
  and fires `GameInteractor_ExecuteOnLoadGame(gSaveContext.fileNum)`.

**Safe shell-triggered load.** Mirror the Save Game button's design (overlay
`overlay/patches/0075-soh-ios-save-button.patch`: a `volatile int` request flag consumed on
`GameInteractor::OnGameFrameUpdate`, which runs every frame in every gamestate —
`vendor/Shipwright/soh/src/code/game.c:373`). New overlay patch
`overlay/patches/0078-soh-ios-load-save.patch` (same file, `Autosave.cpp`, or a new
`SohIosSaveLoad.cpp` added to the `soh` sources):

```
extern "C" volatile int gSohLoadRequested;   // -1 none, else slot 0..2
extern "C" volatile int gSohLoadResult;      // pending / loaded / refused

LoadRequest_Handle():                         // OnGameFrameUpdate, always registered
  read + clear gSohLoadRequested
  refuse unless: gPlayState != NULL, gSaveContext.fileNum != 0xFF,
                 !GameInteractor::IsGameplayPaused(), slot in 0..2,
                 SaveManager::Instance->SaveFile_Exist(slot)
  gSaveContext.fileNum = slot
  SaveManager::Instance->ThreadPoolWait()     // a save write may still be on the pool thread
  Sram_OpenSave()                             // same call the pause-menu reset and file select make
  reset transient fields as BetterSaveMenu case 7 does (respawnFlag=0, seqId disabled,
    timers, magicState, prevHudVisibilityMode …)
  play->state.running = false
  SET_NEXT_GAMESTATE(&play->state, Play_Init, PlayState)
  GameInteractor_ExecuteOnLoadGame(gSaveContext.fileNum)
  gSohLoadResult = LOADED
```

Do **not** fire `OnExitGame`: its autosave hook (`Autosave_SoftResetSave`, `Autosave.cpp:107`)
would write the current game over the file just loaded. `SaveManager::LoadFile` fires
`OnLoadFile` itself; `OnLoadGame` is fired by us as the engine's own paths do.

**Save & Reload** is two shell calls chained in Swift, reusing the existing Save Game path:
`SohIos_RequestSave()` → poll `SohIos_GetSaveResult()` until `SOH_SAVE_SAVED` → then
`SohIos_RequestLoad(currentSlot)`. Ordering is safe: `SaveFile` runs on `smThreadPool`
holding `saveMtx` (`SaveManager.cpp:1265, 1321`), and `LoadFile` takes `saveMtx`
(`SaveManager.cpp:1359`); `ThreadPoolWait()` in the load handler makes it explicit. The save
handler refuses when paused, so the button is only live while in gameplay.

Shell surface in `app/ios/SohIosShell.h` / `.m` (next to `SohIos_RequestSave`, line 3120):
`SohIos_RequestLoad(int slot)`, `SohIos_GetLoadResult()`, `SohIos_CancelLoad()`,
`SohLoadResult { PENDING, LOADED, REFUSED }`. In the bridging header already via `SohIosShell.h`.

**At the title screen / file select** (`gPlayState == NULL`): don't load directly. Either
disable the rows ("Start a game first") or route to the game's own file select with
`gSaveContext.gameMode = GAMEMODE_FILE_SELECT; SET_NEXT_GAMESTATE(gGameState, FileChoose_Init, FileChooseContext); gGameState->running = false`
(the `reset`/`file select` console commands do exactly this, `debugconsole.cpp:512-520`).
The in-game path is the one the feature is for.

## 4. UI

- **Where:** a new ornament button **"Saves"** (`clock.arrow.circlepath`) in the bottom
  ornament of `SohRootView` (`app/ios/SohVisionApp.swift:1040-1070`), next to Save Game,
  opening its own sheet `SohSavedSessionsSheet` (pattern: `SohControlsGuide`, same file
  line 941 — title + Done bar, `List`, `frame(minWidth: 860, minHeight: 680)`). A sheet
  works over 2D and the 3D panel; it is not a setting, so it does not belong in
  `SohSettingsSheet`. Add `@Published var showSaves = false` to `SohAppModel` (line 15) and
  `.sheet(isPresented: $model.showSaves) { SohSavedSessionsSheet() }` beside the other two
  sheets (line 1085).
- **Rows** (one per existing `fileN.sav`, newest first), e.g.:

  | | |
  | --- | --- |
  | **File 1** · current | Dodongo's Cavern |
  | Dec 23, 8:42 PM · in-game 20:31, night, Day 14 · 41 h 46 m played | **Load** |

  Date/time formatted with `Date.FormatStyle`; location = `sceneName(savedSceneNum)` (+ "Room N"
  only from the `sceneTimestamps` guess, marked "near" if unsure). A `.badge("In play")` on the
  slot equal to the current `fileNum`.
- **Load:** tap → confirmation alert "Load File 1? Progress since 8:42 PM will be lost." →
  `SohIos_RequestLoad(slot)` → wait for result → dismiss sheet; on REFUSED show "Can't load now".
- **Save & Reload:** a prominent button in the sheet header/footer: "Save, then reload" →
  save → reload → sheet dismisses. (This is the "save, then load from the last saved" action.)
- Rows refresh on `.task` / `.onAppear` (re-read the directory each time the sheet opens).

## 5. Slots and `global.sav`

- `file1.sav` = slot 0 (`gSaveContext.fileNum == 0`), `file2.sav` = slot 1, `file3.sav` = slot 2.
  Show only files that exist; in this container only `file1.sav` exists.
- `global.sav` (`SaveManager::SaveGlobal`, `SaveManager.cpp:1345`) holds only `audioSetting`,
  `language`, `zTargetSetting` — no player, place or date. It is not a session; never list it
  and never load it.
- Loading slot N sets `gSaveContext.fileNum = N`; every later Save Game / autosave writes to
  `fileN.sav`, so the loaded slot becomes the active one.
- Ignore `fileN.sav.temp` (write in progress) and `fileN-<unix>.bak` (corrupt-file rename,
  `SaveManager.cpp:1427`).

## 6. Risks and implementation steps

Risks

- **Unsaved progress is discarded on load.** Always confirm; offer Save & Reload as the safe
  path. Autosave every ~3 min (`Autosave.cpp:20`) bounds what is lost.
- **Autosave-on-exit overwriting the loaded file** — avoided by not firing `OnExitGame` (above).
- **Load while the save write is still on the pool thread** — `ThreadPoolWait()` + `saveMtx`.
- **Load from title/file select** (`gPlayState == NULL`, `fileNum == 0xFF`) — refuse; never call
  `Sram_OpenSave` there.
- **`LoadFile` asserts the file exists and renames it `.bak` on a parse error**
  (`SaveManager.cpp:1360, 1420`) — check `SaveFile_Exist` first.
- **Where you land is not always where you saved.** `Sram_OpenSave` sends dungeon saves to the
  dungeon entrance and overworld saves to Link's House / Temple of Time unless
  `RememberSaveLocation` is on. Label the row "saved in <place>", not "resumes at".
- **Date from mtime** changes if a save is copied without preserving times (the transfer tool
  copies between apps). Optional `savedAt` key in the save (Section 1) removes the dependency.
- **Room** is not in the save; only a guess from `sceneTimestamps`.
- **Swift table drift** if `util.cpp` scene names change — comment the source line; a unit test
  can spot-check known ids (`1 → Dodongo's Cavern`, `52 → Link's House`, `0 → Inside the Deku Tree`).

Steps

1. `app/ios/SaveSessions.swift` — `SavedSession`, `readSavedSessions(from:)`, `inGameClock`,
   `sceneNames` table (from `vendor/Shipwright/soh/soh/util.cpp:17`) + grotto/windmill cases
   (`gameplaystats.cpp:394`); Swift tests for the pure functions.
2. `overlay/patches/0078-soh-ios-load-save.patch` — request flags `gSohLoadRequested` /
   `gSohLoadResult` and `LoadRequest_Handle` on `OnGameFrameUpdate` in
   `soh/soh/Enhancements/QoL/Autosave.cpp` (next to `SaveButton_HandleRequest`, patch 0075),
   reusing the `BetterSaveMenu.cpp:126-200` reset sequence; optional `savedAt` in `SaveBase`.
3. `app/ios/SohIosShell.h` / `app/ios/SohIosShell.m` — `SohLoadResult`, `SohIos_RequestLoad`,
   `SohIos_GetLoadResult`, `SohIos_CancelLoad` beside line 3120.
4. `app/ios/guide-panel/Engine/GuideState.c` (or a new `SaveSessions.c` added in the same
   patch as `GuideState.c`, 0077) — `int SaveSessions_CurrentSlot(void)`; declare in
   `SohVision-Bridging-Header.h`.
5. `app/ios/SohVisionApp.swift` — `SohSavedSessionsSheet` view (rows, badges, Load confirm,
   Save & Reload), "Saves" ornament button, `showSaves` on `SohAppModel`, `.sheet` wiring.
6. Build, then verify on device: list shows File 1 with Dec 23 8:42 PM / Dodongo's Cavern;
   Save & Reload returns to the same place; loading from a second slot switches the active
   file; loading while paused/title is refused.

## Alignment with save-transfer.py (commit 64a9807)

The host CLI already defines the save summary the app shows. `describe_save(name, data)` in
`scripts/save-transfer.py` (commit 64a9807, branch `feature/diorama`) is the contract: the
Swift/C reader must produce the same field names and formula so `list --json` / `latest <target> --json`
output can be diffed against the app's list. Checked against the source of that commit.

| Field | Source in the `.sav` JSON | Rule |
| --- | --- | --- |
| `slot` | file name | `"file1.sav"`, `"file2.sav"`, `"file3.sav"` (slot index = name digit − 1) |
| `hearts` | `base.healthCapacity` | `healthCapacity // 16` |
| `rupees` | `base.rupees` | as stored |
| `age` | `base.linkAge` | `"adult"` if `linkAge == 1`, else `"child"` |
| `deaths` | `base.deaths` | as stored |
| `buildVersion` | `sohStats.buildVersion` | `"?"` if the stats section is missing |
| `scene` | `base.savedSceneNum` | as stored (`-1` if missing) |
| `sceneName` | `scene` | `sceneNames[scene]` from `vendor/Shipwright/soh/soh/util.cpp:17` (111 entries, index = scene id); out of range → `"Unknown"` |
| `day` | `base.totalDays` | `totalDays + 1` |
| `time` | `base.dayTime` | `"HH:MM"` 24 h; `minutes = clamp(dayTime, 0, 0xFFFF) * 1440 // 65536`, then `divmod(minutes, 60)` |
| `percentFinished` | `progress` | `(points + 54) // 108` (round half up) |
| `progress` | see below | six `{earned, total}` objects |

`progress` (each category worth 1800 points; 10 800 total):

| Category | `earned` | `total` | Weight |
| --- | --- | --- | --- |
| `stonesAndMedallions` | popcount of `inventory.questItems` bits 0x00–0x05 (6 medallions) + 0x12–0x14 (3 stones) | 9 | 200 |
| `songs` | popcount of `questItems` bits 0x06–0x11 | 12 | 150 |
| `hearts` | `min(healthCapacity // 16, 20)` | 20 | 90 |
| `goldSkulltulas` | `min(inventory.gsTokens, 100)` | 100 | 18 |
| `inventory` | count of `inventory.items[0..23] != 0xFF` | 24 | 75 |
| `gameComplete` | `1` if `sohStats.gameComplete`, else `0` | 1 | 1800 |

`points = 200*stonesAndMedallions + 150*songs + 90*hearts + 18*goldSkulltulas + 75*inventory + 1800*gameComplete`;
`percentFinished = (points + 54) // 108`. `questItems` bits 0x15–0x18 are not counted. Missing keys
default as in the CLI (`healthCapacity` 0, `dayTime` 0, `totalDays` 0, `linkAge` 0, `savedSceneNum` −1,
empty `inventory`); `global.sav` and unreadable files return nothing, as in Section 5.

`describe_save` has no date: the CLI carries the save date separately on its `Entry` (`modified`,
from file mtime), which matches Section 1. The row's date/time still comes from mtime; the other
columns (`hearts`, `rupees`, `age`, `sceneName`, `Day N, HH:MM`, `percentFinished`) come from
`describe_save` unchanged. `history --json` rows (`{timestamp, kind: save|backup, target, backup, save}`)
are a host-side view across targets and backups, not something the on-device list needs; `sync`
and `latest` stay CLI-only.

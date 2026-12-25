# Moving saves between the Ocarina apps

Every app keeps the same files in its `Documents/Save` folder: `file1.sav`, `file2.sav`,
`file3.sav` (one per save slot, plain JSON) and `global.sav` (settings). So a save made in
one app opens in any other — the tool copies that folder.

This script is the Mac/CLI side of the save model. The guide panel on Vision Pro reads the
same files directly in Swift; both sides use the same field names, scene names and
`percentFinished` formula below so the app and the CLI always agree.

## Quick use

```bash
scripts/save-transfer.py list              # what every app has saved
scripts/save-transfer.py copy diorama mac  # every slot on the Diorama -> Mac app
scripts/save-transfer.py latest diorama    # the newest slot on one app
scripts/save-transfer.py sync diorama mac  # copy the newest slot only -> Mac app
scripts/save-transfer.py history           # every save and backup, newest first
scripts/save-transfer.py backup vision     # keep a copy in ~/OcarinaSaves/<name>
scripts/save-transfer.py backups           # what backups exist
scripts/save-transfer.py restore vision-20261223-183000 sim
```

`list`, `latest` and `history` take `--json` for machine-readable output.

**Close the game in the destination app before copying into it** — a running game can
write its old save over the new one when it saves or quits. The tool backs up the
destination's saves into `~/OcarinaSaves/auto/` before it overwrites anything, and it
refuses to write to the Mac or simulator app while that game is running.

## Targets

| Name | App | Where its saves live |
| --- | --- | --- |
| `mac` | Ship of Harkinian.app on this Mac | `~/Library/Application Support/com.shipofharkinian.soh/Save` |
| `sim` | Ship of Harkinian in the iPhone Air simulator | the simulator app's `Documents/Save` |
| `vsim` | Ocarina Diorama in the visionOS simulator | the simulator app's `Documents/Save` |
| `vision` | Ship of Harkinian on Vision Pro | `Documents/Save` in `io.wonderandwander.ocarina` |
| `diorama` | Ocarina Diorama on Vision Pro | `Documents/Save` in `io.wonderandwander.ocarina.diorama` |
| `iphone` | Ship of Harkinian on the iPhone 17 Pro | `Documents/Save` in `io.wonderandwander.ocarina` |

Device ids live at the top of the script; change them there if a device is replaced.
`--with-settings` also copies `global.sav` (audio, language and other settings).
The `mac` "game is running" check ignores simulator copies of `soh` (their paths are
under CoreSimulator), so a running `sim` or `vsim` game no longer blocks writes to `mac`.
A simulator target whose app is not installed shows as not reachable instead of failing
the whole command.

## Save fields (`describe_save`)

The same JSON object is printed by `list --json` (under `save`), `latest --json` (under
`save`) and each `history --json` row (under `save`). The Swift reader in the guide panel
uses these names.

| Field | Type | Source in the `.sav` JSON | Meaning |
| --- | --- | --- | --- |
| `slot` | string | file name | `file1.sav` … `file3.sav` |
| `hearts` | int | `base.healthCapacity // 16` | heart containers |
| `rupees` | int | `base.rupees` | |
| `age` | string | `base.linkAge` | `"adult"` when 1, else `"child"` |
| `deaths` | int | `base.deaths` | |
| `buildVersion` | string | `sohStats.buildVersion` | e.g. `Dewey Charlie (9.3.2)` |
| `scene` | int | `base.savedSceneNum` | the engine's scene number (`play->sceneNum`, what `GuideState.c` reads) |
| `sceneName` | string | `scene` | the engine's own `sceneNames` table (`vendor/Shipwright/soh/soh/util.cpp`); out of range → `"Unknown"` |
| `day` | int | `base.totalDays + 1` | the day shown to the player (`totalDays` counts nights elapsed) |
| `time` | string | `base.dayTime` | `HH:MM` 24-hour: `minutes = dayTime * 1440 // 65536`, so `0x8000` is `12:00` |
| `percentFinished` | int | formula below | 0–100 |
| `progress` | object | below | `{category: {"earned": int, "total": int}}` for the six categories |

`global.sav` and unreadable files have no description (`null`).

The one-line text summary (`list`, `latest`, `sync`) is:
`<hearts> hearts · <rupees> rupees · <age> · <deaths> deaths · <sceneName> · Day <day>, <time> · <percentFinished>% · <buildVersion>`.

## `percentFinished`

Six equal-weight categories, 1800 points each out of 10800:

| Category | Earned from | Points each | Max |
| --- | --- | --- | --- |
| `stonesAndMedallions` | `inventory.questItems` bits `0x00–0x05` (6 medallions) and `0x12–0x14` (3 spiritual stones) | 200 | 9 → 1800 |
| `songs` | `inventory.questItems` bits `0x06–0x11` (12 songs) | 150 | 12 → 1800 |
| `hearts` | `min(healthCapacity // 16, 20)` | 90 | 20 → 1800 |
| `goldSkulltulas` | `min(inventory.gsTokens, 100)` | 18 | 100 → 1800 |
| `inventory` | `inventory.items[0..23]` entries that are not `0xFF` (24 item slots: sticks through bottles and trade items) | 75 | 24 → 1800 |
| `gameComplete` | `sohStats.gameComplete` is true | 1800 | 1 → 1800 |

```
points = 200*stonesAndMedallions + 150*songs + 90*hearts + 18*goldSkulltulas + 75*inventory + 1800*gameComplete
percentFinished = (points + 54) // 108        # integer division: round half up
```

All integer arithmetic, so Swift reproduces it exactly. A fresh file (3 hearts, nothing
else) is 3%; a file with all items, 20 hearts, 100 skulltulas and Ganon beaten is 100%.
Other `questItems` bits (Stone of Agony `0x15`, Gerudo Card `0x16`, Skull Token `0x17`,
Heart Piece `0x18`) are not counted.

## `history`

Every save slot on every reachable target and every backup under `~/OcarinaSaves` (`auto/`
and named), newest first. Rows are JSON objects:

```json
{"timestamp": "2026-12-23T18:44:00", "kind": "save", "target": "mac", "backup": null, "save": {…describe_save…}}
{"timestamp": "2026-12-24T17:03:14", "kind": "backup", "target": "mac", "backup": "history-check", "save": {…describe_save…}}
```

- `timestamp` — the slot file's modification time (the game writes the file when it saves;
  on iPhone/Vision Pro it comes from `devicectl device info files`). `null` if unknown.
- `target` — target name, or for a backup the target recorded in its `about.txt`.
- `backup` — backup folder under `~/OcarinaSaves` (`auto/mac-20261224-170314`,
  `before-ganon`), or `null` for a live save.
- `save` — the fields above.

Unreachable devices are skipped. Restore an old row with `restore <backup> <target>`.

`latest <target>` prints the newest slot on one target; `sync <from> <to>` copies that one
slot to the other app (backing up the destination first, refusing while the game runs).
The newest slot is the one whose file time is latest.

## Backups

`~/OcarinaSaves/<name>/` holds the `.sav` files and an `about.txt`:

```
from: Ship of Harkinian on this Mac
target: mac
when: 2026-12-24 17:03:14
file1.sav: 64 KB · 3 hearts · 99 rupees · adult · 0 deaths · Dodongo's Cavern · Day 14, 20:31 · 15% · Dewey Charlie (9.3.2)
```

Older backups without a `target:` line are matched by their `from:` label or name.

## Checked on Dec 24 2026

- QA pass on the visionOS simulator (report: `guide-panel-qa-report.md` in the QA scratch
  folder): `restore <folder> mac`, `sync mac sim`, `restore` back, `history`, `backups`
  all worked; found `MacApp.is_running()` refusing `mac` writes while only the simulator
  game ran, and the visionOS simulator not being a target. Both fixed: `vsim` target
  added, running check now ignores CoreSimulator processes.
- `python3 -m unittest tests/test_save_transfer.py` — 26 tests pass (scene names, clock,
  progress %, `describe_save` fields, `latest`, `sync` with backup and refusal, `history`
  across targets and backups, JSON field names, running-process check, missing simulator app).
- `list` read `mac`, `sim` and `iphone` (Vision Pro was offline); `history` listed the three
  live saves newest first; `backup mac` + `history` + `backups` showed the backup row with
  its new `about.txt`.
- `latest iphone --json` returned the canonical fields with the iPhone's save time from
  `devicectl` (Dec 23 13:08).

## Checked on Dec 23 2026

- `list` read all five targets (the iPhone and Vision Pro over Wi-Fi with `devicectl`).
- Vision Pro -> backup -> Vision Pro wrote back byte-identical (`shasum` match).
- Ocarina Diorama on Vision Pro -> `mac`: File 1 appears in the Mac app.
- Ocarina Diorama on Vision Pro -> `sim`: the simulator's file select showed File 1
  (3 hearts), and opening it loaded Hyrule Field as adult Link with 99 rupees — the
  Diorama save.

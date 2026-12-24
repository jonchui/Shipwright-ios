# Moving saves between the Ocarina apps

Every app keeps the same files in its `Documents/Save` folder: `file1.sav`, `file2.sav`,
`file3.sav` (one per save slot, plain JSON) and `global.sav` (settings). So a save made in
one app opens in any other — the tool copies that folder.

## Quick use

```bash
scripts/save-transfer.py list              # what every app has saved
scripts/save-transfer.py copy diorama mac  # newest Vision Pro Diorama save -> Mac app
scripts/save-transfer.py backup vision     # keep a copy in ~/OcarinaSaves/<name>
scripts/save-transfer.py backups           # what backups exist
scripts/save-transfer.py restore vision-20261223-183000 sim
```

**Close the game in the destination app before copying into it** — a running game can
write its old save over the new one when it saves or quits. The tool backs up the
destination's saves into `~/OcarinaSaves/auto/` before it overwrites anything, and it
refuses to write to the Mac or simulator app while that game is running.

## Targets

| Name | App | Where its saves live |
| --- | --- | --- |
| `mac` | Ship of Harkinian.app on this Mac | `~/Library/Application Support/com.shipofharkinian.soh/Save` |
| `sim` | Ship of Harkinian in the iPhone Air simulator | the simulator app's `Documents/Save` |
| `vision` | Ship of Harkinian on Vision Pro | `Documents/Save` in `io.wonderandwander.ocarina` |
| `diorama` | Ocarina Diorama on Vision Pro | `Documents/Save` in `io.wonderandwander.ocarina.diorama` |
| `iphone` | Ship of Harkinian on the iPhone 17 Pro | `Documents/Save` in `io.wonderandwander.ocarina` |

Device ids live at the top of the script; change them there if a device is replaced.
`--with-settings` also copies `global.sav` (audio, language and other settings).

## Checked on Dec 23 2026

- `list` read all five targets (the iPhone and Vision Pro over Wi-Fi with `devicectl`).
- Vision Pro -> backup -> Vision Pro wrote back byte-identical (`shasum` match).
- Ocarina Diorama on Vision Pro -> `mac`: File 1 appears in the Mac app.
- Ocarina Diorama on Vision Pro -> `sim`: the simulator's file select showed File 1
  (3 hearts), and opening it loaded Hyrule Field as adult Link with 99 rupees — the
  Diorama save.

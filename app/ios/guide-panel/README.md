# Guide panel

The walkthrough window beside the game. Copied from `jonchui/mvps`, `guide-panel/`, branch
`claude/focused-shannon-q7r2jl` (commit 6ba7f8a). Fixes go back there first; this copy follows.

| File | What |
|---|---|
| `Sources/GuideCore/GuideBook.swift` | Which page for which place, following, the button hold, the window anchor. Plain Swift |
| `Sources/GuideCore/GuideSync.swift` | The shared place between devices: the state both keep, the rule that picks the same winner on both, the text codec, the store protocol, the iPhone/iPad layout planner. Plain Swift |
| `Sources/GuidePanel/GuideModel.swift` | The browser, the hold watcher, the page memory, re-placing beside the window, taking and reading back a place for sync |
| `Sources/GuidePanel/GuidePanelView.swift` | The visionOS window, its toolbar, the Guide button, the host modifier |
| `Sources/GuidePanel/GuideSyncController.swift` | Samples the guides, publishes changes, applies the other device's place, the sync sheet |
| `Sources/GuidePanel/GuideUbiquitousStore.swift` | The store in iCloud's key-value store (`NSUbiquitousKeyValueStore`) |
| `Sources/GuidePanel/GuideIosView.swift` | The iPhone/iPad panel: Guide button, written/video tabs, side-by-side on iPad |
| `Sources/GuidePanel/GuideIosShell.swift` | The iOS host over the game window, and the console's `guide` entry points |
| `Support/GuidePanel.entitlements` | Names the iCloud key-value store the shared place travels through |
| `Engine/GuideState.c`, `.h` | Reads the scene and progress from the engine. Reads only |
| `Tests/GuideCoreTests/` | Table tests for GuideCore (`swift test --package-path app/ios/guide-panel`) |

How it joins the build: overlay patch `0077-soh-visionos-guide-panel.patch` adds the Swift files
to `sohvisionswift` and `GuideState.c` to `soh`. `SohVision-Bridging-Header.h` imports
`GuideState.h`; `SohVisionApp.swift` owns the `GuideModel`, gives the game window the id `Game`,
hosts the panel, puts `GuideButton` in the ornament and adds `GuideScene` among the scenes.

On iPhone and iPad, overlay patch `0079-soh-ios-guide-panel-and-sync.patch` builds the same guide
sources into `sohiosshellswift` (with `SohIos-Bridging-Header.h` for `GuideState.h`) and links it
into `soh`; `GuideState.c` joins the iOS `soh` target. `SohIosShell.m` calls `SohGuideIos_Install`
when the touch overlay is in. A **Guide** button sits over the game at the top left; it opens the
panel over the game: one guide at a time with a Guide / Video guide switch on an iPhone, and the
written guide left with the video right on an iPad when both are on. `guide on`, `guide video on`
and `guide status` work from the remote console on iOS too.

The guide is loaded live from zeldadungeon.net, the N64 walkthrough (not the Switch 2 remake's
wiki walkthrough); nothing of its text or pictures is stored here.

Two guides, each with its own window and ornament button:

- **Guide** — the written walkthrough, following the game.
- **Video guide** — the YouTube full-game walkthrough (`q6B5_uvF9IM`, 100% with 41 chapters),
  the video filling the window with only its controls over the corner. It makes sound, pauses
  when hidden, and does not follow the game. Its **Chapters** menu is the video's own table of
  contents (`VideoGuide.chapters`, from the description). When the guide is following the game,
  the video jumps to the chapter of the dungeon the player is in (`VideoGuide.chapter(for:)`
  on the page `GuidePage.current(for:)` picked), and **Where I am** jumps back there.

Both have an **Address** button: type or paste any web address (https:// is assumed), it opens
there and stops following the game. The address is remembered like any other page. Chapters and
auto-seek only apply while the video guide is showing that video.

Changes from the first copy, all on the mvps branch too:

- `GuideScene` uses `WindowGroup("Guide", id:for:)` opened with one value instead of `Window`,
  which needs visionOS 26 (the app targets visionOS 2), and so a second open brings the panel
  forward rather than adding another window.
- `GuideState_Read` tests `gPlayState` only: `gameMode` can still read `TITLE_SCREEN` while a
  file is being played, which kept the panel from knowing the level.
- The host watches the game window's place in the room (`onGeometryChange3D`, visionOS 26+). When
  the window has moved and settled, the panel is closed and reopened, which places it on the
  window's right again.
- Switching to another app and back keeps the game as the main screen: the guide is kept out of
  state restoration (`restorationBehavior(.disabled)`), moves are ignored while the app is in the
  background, and on return the panel is placed beside the game window again.
- Closing the panel with the system's own button clears the wanted state, so the next tap opens it.
- `SohIosShell.m` (not a panel file): opening the guide used to move the game's SDL window into the
  guide window's scene, which blanked the game window and showed the game where the guide belongs.
  The scene handler now only re-attaches a window whose own scene is gone (a real reconnect).
- YouTube's embed refuses WKWebView with Error 153 (no Referer) or 152 (Referer youtube.com); the
  video guide's loads carry a Referer from zeldadungeon.net, and the video plays.
- The written guide stands left of the game window and the video guide stands right of it; both are
  placed off the game window, not chained off each other (which pushed the video off screen).

## Sharing the guide's place between devices (iPhone / iPad)

Off by default. The **Sync** button (the cloud icon in the guide's toolbar, on Vision Pro and on
iPhone/iPad) opens a switch: **Sync the guide and video position**. While it is on, each device
looks at its guides once a second:

- the written guide shares a new page (following the game counts) and its scroll, when the scroll
  moved more than 24 points;
- the video shares a jump — a chapter picked, the scrubber dragged, the game following — not
  ordinary playback or a pause.

Every change is written as a new revision of one value in iCloud's key-value store
(`NSUbiquitousKeyValueStore`, key `guide.sync.state`). Both devices apply the same rule
(`GuideSyncRule.order`): the higher revision wins, then the later write, then the device id. Either
device can move either guide. A device that receives a newer copy opens that page and scrolls or
seeks to its place and stops following its own game. With no iCloud account the switch still turns
on and says so; the place then stays on that device.

Both devices must be signed in to the **same iCloud account** (key-value storage is per Apple ID)
and both builds must carry the `guide-panel/Support/GuidePanel.entitlements` iCloud key-value
store entitlement with the same store name. That entitlement needs the iCloud capability on the
team's App ID and provisioning profile, which automatic signing cannot add headlessly, so builds
leave it off unless asked: pass `SOH_GUIDE_ICLOUD=ON` to `scripts/build-ios.sh` (or
`-DSOH_GUIDE_ICLOUD=ON` to CMake for visionOS) once the capability is enabled. Without it the
switch still turns on and the guide stays on that device. `guide sync on|off` and the `syncEnabled`,
`syncRevision`, `syncStatus` lines of `guide status` do the same from the console.

Tests: `scripts/test-guide-core.sh` (GuideCore, including the sync rules and layout planner).

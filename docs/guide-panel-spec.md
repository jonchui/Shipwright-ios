# Guide panel — spec

The Ocarina Diorama visionOS app shows the game in a window. Two guide windows stand beside it:
the **written guide** (zeldadungeon.net walkthrough, N64 version) and the **video guide**
(YouTube full-game 100% walkthrough `q6B5_uvF9IM`, 41 chapters). Sources live in
`app/ios/guide-panel/` (copied from `jonchui/mvps` `guide-panel/`); the app shell is
`app/ios/SohVisionApp.swift` and `app/ios/SohIosShell.m`.

## Requirements

- **R1 Game window is the main screen.** The game window stays visible and rendering; opening,
  closing, moving or hiding a guide never blanks it, never takes its place, and never becomes the
  main window after switching apps and back.
- **R2 Written guide on the left.** The written guide window is placed left of the game window
  (`WindowPlacement(.leading(game))`).
- **R3 Video guide on the right.** The video guide window is placed right of the game window
  (`WindowPlacement(.trailing(game))`), not chained off the written guide.
- **R4 Written guide follows the game.** It opens on the page for the scene the player is in
  (e.g. Forest Temple → `forest-temple/`), not the Switch 2 remake guide; "Where I am" returns to it.
- **R5 Video plays.** The YouTube embed loads and plays in the video guide window (loads to
  youtube.com carry a third-party `Referer`, otherwise YouTube returns Error 152/153).
- **R6 Video chapters.** A Chapters menu lists the 41 chapters; picking one seeks the video there
  and stops following the game.
- **R7 Video follows the game.** When the guide is following the game, the video seeks to the
  chapter for the player's current page (`VideoGuide.chapter(for:)`); "Where I am" seeks back.
- **R8 Remember place.** The written guide reopens on the last page and scroll; the video guide
  reopens at the last playback time (saved to `UserDefaults` `guide.video.time`) when the game
  isn't choosing the chapter.
- **R9 Hide/show and close/minimize.** The ornament buttons toggle each guide. Closing or
  minimizing the game window, or backgrounding the app and returning, must not leave a guide
  gone while its button still says "Hide guide". A window request the system ignores is retried.
- **R10 Snap to the game window.** visionOS has no API to attach one window to another; the guide
  is placed beside the game window when it opens and re-placed (close + reopen, with retries) when
  the game window moves more than 0.25 m. Continuous live snapping is not possible.

## How to test

Simulator (UDID `401A4041-6375-4451-BBA2-17050AF59571`, visionOS 27.2):

```bash
cmake --build spikes/soh-vision-sim-build --config Release --target soh --parallel 10
xcrun simctl install 401A4041-6375-4451-BBA2-17050AF59571 spikes/soh-vision-sim-build/soh/Release-xrsimulator/soh.app
SIMCTL_CHILD_SOH_CONSOLE=1 SIMCTL_CHILD_SOH_CONSOLE_PORT=28765 xcrun simctl launch 401A4041-6375-4451-BBA2-17050AF59571 com.harbourmasters.soh
```

The app needs a ROM and save in its container (`Documents/oot-usa-1.2.z64`, `Documents/oot.o2r`,
`Documents/Save/*.sav`); `work/gamedata/oot-usa.z64`, `oracle/shiphome/oot.o2r` and the newest
`work/save-backup-*/Save` have them. Without them the game window shows "Ocarina of Time ROM needed".

Console helper: `python3 "<scratch>/console.py" 28765 "guide on" "guide video on" "guide status"`.
`guide status` prints shown/following/here/page/masterQuest/problem/read scene adult mq quest and
videoShown/videoPage/videoProblem. `guide off`, `guide video off` hide them. Do not turn on the
diorama (`diorama on`) for layout checks: its immersive space hides the windows.

Screenshots: `xcrun simctl io <udid> screenshot out.png`. The simulator camera is fixed and
centered: the game window is centred, the written guide at the left edge, the video guide at the
right edge, and the edges are clipped. Judge by what is visible, not by the clipping.

Tests: `swift test` in `/Users/jonchui/code/mvps-guide-panel/guide-panel` (GuideCore, 14 tests)
and `scripts/test-diorama.sh` (312 checks). Device build:
`SOH_IOS_TEAM=RN74358844 SOH_BUNDLE_ID=io.wonderandwander.ocarina.diorama scripts/build-visionos.sh`.

## Acceptance checklist

1. Fresh launch → game window shows the title screen (after ~30 s in the simulator).
2. `guide on` → written guide appears left of the game; game keeps rendering; page matches the
   save's scene.
3. `guide video on` → video window appears right of the game; YouTube video plays (no Error 152/153).
4. With the video shown, `guide status` shows `videoPage=https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1`
   and `videoProblem=-`.
5. After the video has played ≥ 10 s, `guide.video.time` is set in the app's preferences.
6. Hiding and reopening a guide brings it back in the same place; the game window never blanks.
7. No `Unable to present a WindowGroup` / `ignored the request` errors in the simulator log after
   toggling the guides (`xcrun simctl spawn <udid> log show --last 2m --predicate 'process == "soh"'`).

- **R13 iPhone and iPad.** The same guide panel (written guide and video guide, same pages and
  video links) shows on iPhone and iPad, laid out for the screen: one guide at a time with a
  Guide / Video guide switch on an iPhone; the written guide left and the video right on an iPad
  when both are on. A Guide button over the game opens it; with no guide open the game keeps every
  touch.
- **R14 Optional two-way guide-position sync.** A switch (off by default) shares the written
  guide's page and scroll and the video's page and playback time between devices through iCloud's
  key-value store. Either device can move either guide; both settle on the same place by the
  shared rule in `GuideCore/GuideSync.swift`. Degrades to local-only with no iCloud account.

## Planned (P2)

- **R11 Quit from the main screen.** A Quit (X) button in the game window's ornament ends the
  session cleanly: flush config, write the clean-exit marker, stop the engine, terminate the app.
- **R12 Saved sessions list.** A list of the saved games with date/time and where the player was
  (scene / dungeon), read from the save files, with the ability to load a chosen save — and to
  save, then load from the last saved. Plan: `docs/save-sessions-plan.md`.

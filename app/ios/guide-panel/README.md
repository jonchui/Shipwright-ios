# Guide panel

The walkthrough window beside the game. Copied from `jonchui/mvps`, `guide-panel/`, branch
`claude/focused-shannon-q7r2jl` (commit a1e426b). Fixes go back there first; this copy follows.

| File | What |
|---|---|
| `Sources/GuideCore/GuideBook.swift` | Which page for which place, following, the button hold. Plain Swift |
| `Sources/GuidePanel/GuideModel.swift` | The browser, the hold watcher, the page memory |
| `Sources/GuidePanel/GuidePanelView.swift` | The window, its toolbar, the Guide button, the host modifier |
| `Engine/GuideState.c`, `.h` | Reads the scene and progress from the engine. Reads only |

How it joins the build: overlay patch `0077-soh-visionos-guide-panel.patch` adds the Swift files
to `sohvisionswift` and `GuideState.c` to `soh`. `SohVision-Bridging-Header.h` imports
`GuideState.h`; `SohVisionApp.swift` owns the `GuideModel`, gives the game window the id `Game`,
hosts the panel, puts `GuideButton` in the ornament and adds `GuideScene` among the scenes.

The guide is loaded live from zeldadungeon.net; nothing of its text or pictures is stored here.

Change from the mvps copy: `GuideScene` uses `WindowGroup("Guide", id:)` instead of `Window`,
because `Window` needs visionOS 26 and the app's deployment target is visionOS 2.

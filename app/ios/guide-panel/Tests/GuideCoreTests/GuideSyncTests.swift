import Foundation
import Testing
@testable import GuideCore

private func state(revision: Int, at time: Double = 100, device: String = "vision",
                   page: String? = "https://www.zeldadungeon.net/ocarina-of-time-walkthrough/forest-temple/",
                   scroll: Double = 0, videoTime: Int = 0) -> GuideSyncState {
    GuideSyncState(revision: revision, updatedAt: time, deviceID: device,
                   walkthrough: .init(page: page, scroll: scroll),
                   video: .init(page: "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1", time: videoTime))
}

@Test(arguments: [
    // Higher revision wins, whichever device wrote it
    (state(revision: 2), state(revision: 1), GuideSyncOrder.localIsNewer),
    (state(revision: 1), state(revision: 2), GuideSyncOrder.remoteIsNewer),
    // Same revision: the later write wins
    (state(revision: 3, at: 200), state(revision: 3, at: 150), GuideSyncOrder.localIsNewer),
    (state(revision: 3, at: 150), state(revision: 3, at: 200), GuideSyncOrder.remoteIsNewer),
    // Same revision and time: the device id that sorts last ("vision" > "ipad") wins, on both devices
    (state(revision: 3, at: 200, device: "vision"), state(revision: 3, at: 200, device: "ipad"), GuideSyncOrder.localIsNewer),
    (state(revision: 3, at: 200, device: "ipad"), state(revision: 3, at: 200, device: "vision"), GuideSyncOrder.remoteIsNewer),
    // Identical copies are the same
    (state(revision: 4, at: 200, device: "ipad"), state(revision: 4, at: 200, device: "ipad"), GuideSyncOrder.same),
    // Same revision, time and device id but different content (a device reading a stale copy of its own write):
    // the copy whose text sorts last wins, and swapping the copies swaps the answer like any other case
    (state(revision: 4, at: 200, device: "ipad", scroll: 400), state(revision: 4, at: 200, device: "ipad", scroll: 100),
     GuideSyncRule.order(local: state(revision: 4, at: 200, device: "ipad", scroll: 400),
                         remote: state(revision: 4, at: 200, device: "ipad", scroll: 100))),
])
func orderPicksOneWinnerForBothDevices(local: GuideSyncState, remote: GuideSyncState, expected: GuideSyncOrder) {
    #expect(GuideSyncRule.order(local: local, remote: remote) == expected)
    // Swapping the copies swaps the answer, so both devices agree on the same winner
    let swapped = GuideSyncRule.order(local: remote, remote: local)
    switch expected {
    case .localIsNewer: #expect(swapped == .remoteIsNewer)
    case .remoteIsNewer: #expect(swapped == .localIsNewer)
    case .same: #expect(swapped == .same)
    }
}

@Test(arguments: [
    (state(revision: 0), nil as GuideSyncState?, 1),
    (state(revision: 5), nil, 6),
    (state(revision: 5), state(revision: 2), 6),
    (state(revision: 2), state(revision: 9), 10),
    (state(revision: 9), state(revision: 9), 10),
])
func nextRevisionIsOnePastTheNewestSeen(local: GuideSyncState, remote: GuideSyncState?, expected: Int) {
    #expect(GuideSyncRule.nextRevision(local: local, remote: remote) == expected)
}

@Test(arguments: [
    ("https://www.zeldadungeon.net/ocarina-of-time-walkthrough/forest-temple/",
     "https://www.zeldadungeon.net/ocarina-of-time-walkthrough/forest-temple/", true),
    ("https://www.zeldadungeon.net/ocarina-of-time-walkthrough/forest-temple/",
     "https://www.zeldadungeon.net/ocarina-of-time-walkthrough/fire-temple/", false),
    // YouTube's autoplay and start only say how the video page was opened
    ("https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1",
     "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1&autoplay=1&start=19342", true),
    ("https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1&start=19342",
     "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1&start=49389", true),
    ("https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1",
     "https://www.youtube.com/embed/anotherVideo?playsinline=1", false),
    (nil, nil, true),
    (nil, "https://www.zeldadungeon.net/", false),
    ("https://www.zeldadungeon.net/", nil, false),
])
func samePageIgnoresOnlyHowTheVideoWasOpened(first: String?, second: String?, expected: Bool) {
    #expect(GuideSyncRule.samePage(first, second) == expected)
}

@Test(arguments: [
    // Ordinary playback between one-second samples is not a jump
    (19342.0, 19343.0, 1.0, false),
    // A paused video stays put: not a jump, however long the pause
    (19342.0, 19342.0, 1.0, false),
    (19342.0, 19342.0, 5.0, false),
    // A stalled sample is still not a jump
    (19342.0, 19345.0, 1.0, false),
    // Picking a chapter, dragging the scrubber or following the game is
    (19342.0, 27089.0, 1.0, true),
    (19342.0, 19320.0, 1.0, true),
    (19342.0, 0.0, 1.0, true),
    // A small backward correction is not
    (19342.0, 19339.0, 1.0, false),
])
func isJumpTellsASeekFromPlayback(last: Double, observed: Double, elapsed: Double, jump: Bool) {
    #expect(GuideSyncRule.isJump(from: last, to: observed, elapsed: elapsed) == jump)
}

@Test(arguments: [
    // Same page, tiny scroll: nothing to share
    (GuideSyncState.Walkthrough(page: "https://www.zeldadungeon.net/a/", scroll: 400),
     GuidePosition(page: "https://www.zeldadungeon.net/a/", scroll: 410), false),
    // Same page, scrolled far enough
    (GuideSyncState.Walkthrough(page: "https://www.zeldadungeon.net/a/", scroll: 400),
     GuidePosition(page: "https://www.zeldadungeon.net/a/", scroll: 500), true),
    // Another page, whatever the scroll
    (GuideSyncState.Walkthrough(page: "https://www.zeldadungeon.net/a/", scroll: 400),
     GuidePosition(page: "https://www.zeldadungeon.net/b/", scroll: 0), true),
    // Nothing loaded yet: nothing to share
    (GuideSyncState.Walkthrough(page: nil, scroll: 0), GuidePosition(page: nil, scroll: 0), false),
])
func placeMovedSharesPageChangesAndScrolls(shared: GuideSyncState.Walkthrough, now: GuidePosition, moved: Bool) {
    #expect(GuideSyncRule.placeMoved(shared: shared, now: now) == moved)
}

@Test func codecRoundTripsAndRefusesJunk() {
    let original = state(revision: 7, at: 1234.5, device: "vision", scroll: 820, videoTime: 19350)
    let text = GuideSyncCodec.encode(original)
    #expect(text != nil)
    #expect(GuideSyncCodec.decode(text) == original)
    #expect(GuideSyncCodec.decode(nil) == nil)
    #expect(GuideSyncCodec.decode("") == nil)
    #expect(GuideSyncCodec.decode("not json") == nil)
    #expect(GuideSyncCodec.decode("{\"revision\":1}") == nil)
}

@Test(arguments: [
    // Nothing on: nothing to lay out
    (false, false, false, GuideKind.walkthrough, GuideLayout.none),
    (true, false, false, .walkthrough, GuideLayout.none),
    // One guide on: it fills the screen on any screen
    (false, true, false, .walkthrough, GuideLayout.single(.walkthrough)),
    (true, true, false, .walkthrough, GuideLayout.single(.walkthrough)),
    (false, false, true, .walkthrough, GuideLayout.single(.video)),
    (true, false, true, .walkthrough, GuideLayout.single(.video)),
    // Both on: side by side on an iPad, the chosen one on an iPhone
    (true, true, true, .walkthrough, GuideLayout.sideBySide),
    (true, true, true, .video, GuideLayout.sideBySide),
    (false, true, true, .walkthrough, GuideLayout.single(.walkthrough)),
    (false, true, true, .video, GuideLayout.single(.video)),
])
func layoutFitsTheScreen(isRegularWidth: Bool, walkthroughShown: Bool, videoShown: Bool, selected: GuideKind,
                         expected: GuideLayout) {
    #expect(GuideLayoutPlanner.plan(isRegularWidth: isRegularWidth, walkthroughShown: walkthroughShown,
                                    videoShown: videoShown, selected: selected) == expected)
}

@Test func twoDevicesTakeTurnsAndConverge() {
    // Both devices start with the same shared place.
    let store = GuideSyncMemoryStore()
    var vision = state(revision: 1, at: 100, device: "vision", scroll: 100, videoTime: 19342)
    store.write(vision)

    // The iPad moves the written guide: it bumps the revision past what it has seen.
    var ipad = store.read()!
    ipad.revision = GuideSyncRule.nextRevision(local: ipad, remote: vision)
    ipad.updatedAt = 200
    ipad.deviceID = "ipad"
    ipad.walkthrough = .init(page: ipad.walkthrough.page, scroll: 900)
    store.write(ipad)

    // The Vision Pro reads the store: the iPad's copy is newer, so it takes it.
    let remote = store.read()!
    #expect(GuideSyncRule.order(local: vision, remote: remote) == .remoteIsNewer)
    vision = remote
    #expect(vision.walkthrough.scroll == 900)

    // Now the Vision Pro moves the video: its revision is past the iPad's.
    vision.revision = GuideSyncRule.nextRevision(local: vision, remote: store.read())
    vision.updatedAt = 300
    vision.deviceID = "vision"
    vision.video.time = 27089
    store.write(vision)
    #expect(vision.revision == 3)

    // The iPad reads: the Vision Pro's copy wins, so both devices now hold the same place.
    let fromVision = store.read()!
    #expect(GuideSyncRule.order(local: ipad, remote: fromVision) == .remoteIsNewer)
    ipad = fromVision
    #expect(ipad == vision)
    #expect(ipad.walkthrough.scroll == 900)
    #expect(ipad.video.time == 27089)
}

@Test func twoDevicesWritingAtOnceAgreeOnTheSameWinner() {
    // Both moved a guide before hearing from the other: same revision, different times.
    let vision = state(revision: 5, at: 500, device: "vision", scroll: 300)
    let ipad = state(revision: 5, at: 480, device: "ipad", scroll: 700)
    #expect(GuideSyncRule.order(local: vision, remote: ipad) == .localIsNewer)
    #expect(GuideSyncRule.order(local: ipad, remote: vision) == .remoteIsNewer)
}

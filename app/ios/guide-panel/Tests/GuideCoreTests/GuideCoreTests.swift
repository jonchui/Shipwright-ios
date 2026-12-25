import Foundation
import Testing
@testable import GuideCore

private let stones: GameProgress.Quest = [.emerald, .ruby, .sapphire, .lullaby]
private let field = 0x51

@Test func noGameNoPage() {
    #expect(GuidePage.current(for: .init(scene: -1)) == nil)
    #expect(GuidePage.current(for: .init(scene: 0x6E)) == nil)
}

@Test func everySceneHasAPage() {
    for scene in 0...0x6D {
        for adult in [false, true] {
            #expect(GuidePage.current(for: .init(scene: scene, isAdult: adult)) != nil)
        }
    }
}

@Test(arguments: [
    (0x00, GuidePage.dekuTree), (0x11, .dekuTree), (0x01, .dodongo), (0x12, .dodongo), (0x02, .jabuJabu),
    (0x13, .jabuJabu), (0x03, .forest), (0x14, .forest), (0x04, .fire), (0x15, .fire), (0x05, .water),
    (0x16, .water), (0x06, .spirit), (0x17, .spirit), (0x07, .shadow), (0x18, .shadow), (0x08, .well),
    (0x09, .iceCavern), (0x0D, .ganon), (0x4F, .ganon),
])
func dungeonsWinOverProgress(scene: Int, page: GuidePage) {
    #expect(GuidePage.current(for: .init(scene: scene)) == page)
    #expect(GuidePage.current(for: .init(scene: scene, isAdult: true, quest: stones)) == page)
}

@Test(arguments: [
    (GameProgress(scene: field), GuidePage.dekuTree),
    (GameProgress(scene: field, quest: [.emerald]), .index),
    (GameProgress(scene: field, quest: [.emerald, .lullaby]), .dodongo),
    (GameProgress(scene: 0x63, quest: [.emerald, .lullaby]), .sideTrips),
    (GameProgress(scene: 0x63, quest: [.emerald, .lullaby, .ruby]), .jabuJabu),
    (GameProgress(scene: field, quest: stones), .templeOfTime),
    (GameProgress(scene: field, isAdult: true, quest: stones.union(.light)), .forest),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest]), .fire),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest, .fire]), .iceCavern),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest, .fire], hasIronBoots: true), .water),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest, .fire, .water]), .well),
    // Back to being a child for the well: still the well, not the child's chapters
    (GameProgress(scene: 0x52, quest: [.light, .forest, .fire, .water]), .well),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest, .fire, .water], hasLens: true), .shadow),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest, .fire, .water, .shadow]), .spirit),
    (GameProgress(scene: 0x5D, isAdult: true, quest: [.light, .forest]), .spirit),
    (GameProgress(scene: field, isAdult: true, quest: [.light, .forest, .fire, .water, .shadow, .spirit]), .ganon),
])
func elsewhereItIsTheNextGoal(game: GameProgress, page: GuidePage) {
    #expect(GuidePage.current(for: game) == page)
}

@Test func masterQuestAddresses() {
    #expect(GuidePage.forest.url().absoluteString.hasSuffix("/forest-temple/"))
    #expect(GuidePage.forest.url(masterQuest: true).absoluteString.hasSuffix("/master-quest-forest-temple/"))
    #expect(GuidePage.jabuJabu.url(masterQuest: true) == GuidePage.jabuJabu.url()) // none known
    #expect(!GuidePage.menu(masterQuest: false).contains(.training))
}

@Test func followsUntilTheReaderLeaves() {
    var follower = GuideFollower()
    let tree = GameProgress(scene: 0), cavern = GameProgress(scene: 1), belly = GameProgress(scene: 2)
    let r1 = follower.update(tree)
    #expect(r1 == GuidePage.dekuTree.url())
    let r2 = follower.update(tree)
    #expect(r2 == nil) // the same place doesn't reload
    follower.readerWentElsewhere()
    let r3 = follower.update(cavern)
    #expect(r3 == nil)
    let r4 = follower.resume()
    #expect(r4 == GuidePage.dodongo.url())
    let r5 = follower.update(belly)
    #expect(r5 == GuidePage.jabuJabu.url())
}

@Test func windowAnchorNoticesAMove() {
    var anchor = WindowAnchor(tolerance: 0.25)
    #expect(!anchor.needsPlacing(at: .init(x: 0, y: 0, z: 0))) // nothing placed yet
    anchor.place(at: .init(x: 1, y: 1, z: -1))
    #expect(!anchor.needsPlacing(at: .init(x: 1.1, y: 1, z: -1))) // a nudge is the same place
    #expect(anchor.needsPlacing(at: .init(x: 1.5, y: 1, z: -1))) // half a metre away: moved
    #expect(!anchor.needsPlacing(at: .init(x: 1, y: 1, z: -1))) // back where it was placed
}

@Test func typedAddresses() {
    #expect(GuideAddress.url(from: "zeldadungeon.net/ocarina-of-time-walkthrough/")?.absoluteString
        == "https://zeldadungeon.net/ocarina-of-time-walkthrough/")
    #expect(GuideAddress.url(from: "  https://www.youtube.com/watch?v=q6B5_uvF9IM ")?.absoluteString
        == "https://www.youtube.com/watch?v=q6B5_uvF9IM")
    #expect(GuideAddress.url(from: "http://example.com")?.absoluteString == "http://example.com")
    #expect(GuideAddress.url(from: "") == nil)
    #expect(GuideAddress.url(from: "not a url") == nil)
    #expect(GuideAddress.url(from: "javascript:alert(1)") == nil)
    #expect(GuideAddress.url(from: "hello") == nil)
}

@Test func theVideoGuideIsItsOwnGuide() {
    #expect(GuideKind.walkthrough.windowID != GuideKind.video.windowID)
    #expect(GuideKind.walkthrough.followsGame)
    #expect(!GuideKind.video.followsGame)
    #expect(GuideKind.video.firstPage.absoluteString.contains("youtube.com"))
}

@Test func eachGuideRemembersItsOwnPlace() {
    #expect(GuideKind.walkthrough.pageKey != GuideKind.video.pageKey)
    #expect(GuideKind.video.timeKey == "guide.video.time")
    #expect(GuideKind.video.timeKey != GuideKind.video.pageKey)
    #expect(GuideKind.video.timeKey != GuideKind.video.scrollKey)
}

@Test func theVideoGuideAutoplaysOnlyTheWalkthrough() {
    let embed = URL(string: "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1")!
    #expect(VideoGuide.autoplaying(embed).absoluteString
        == "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1&autoplay=1")
    #expect(VideoGuide.autoplaying(VideoGuide.autoplaying(embed)) == VideoGuide.autoplaying(embed)) // never twice
    #expect(VideoGuide.autoplaying(embed, from: 7886).absoluteString
        == "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1&autoplay=1&start=7886")
    #expect(VideoGuide.autoplaying(VideoGuide.autoplaying(embed, from: 7886), from: 49389).absoluteString
        == "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1&autoplay=1&start=49389") // one start only
    #expect(VideoGuide.autoplaying(embed, from: 0) == VideoGuide.autoplaying(embed)) // no start when resuming from the top
    let other = URL(string: "https://www.youtube.com/embed/dQw4w9WgXcQ?playsinline=1")!
    #expect(VideoGuide.autoplaying(other) == other)
    let page = URL(string: "https://zeldadungeon.net/ocarina-of-time-walkthrough/")!
    #expect(VideoGuide.autoplaying(page) == page)
}

@Test func theVideoChaptersAreInOrderAndCoverEveryDungeon() {
    let starts = VideoGuide.chapters.map(\.start)
    #expect(starts == starts.sorted())
    #expect(Set(starts).count == starts.count) // no chapter starts twice
    #expect(starts.first == 0)
    #expect(VideoGuide.chapters.count == 41)
    for page in [GuidePage.dekuTree, .dodongo, .jabuJabu, .templeOfTime, .forest, .fire, .iceCavern,
                 .water, .well, .shadow, .spirit, .training, .ganon] {
        #expect(VideoGuide.chapter(for: page) != nil, "\(page.label) has no video chapter")
    }
    #expect(VideoGuide.chapter(for: .sideTrips) == nil)
    #expect(VideoGuide.chapter(for: .index) == nil)
}

@Test func theChapterForAPageIsTheDungeonsOwnChapter() {
    #expect(VideoGuide.chapter(for: .dekuTree)?.title == "Inside the Deku Tree")
    #expect(VideoGuide.chapter(for: .dekuTree)?.start == 1063)
    #expect(VideoGuide.chapter(for: .forest)?.start == 19342)
    #expect(VideoGuide.chapter(for: .water)?.start == 31290)
    #expect(VideoGuide.chapter(for: .ganon)?.start == 49389)
    #expect(VideoGuide.chapter(for: .training)?.title == "Gerudo Training Ground")
}

@Test func spiritTemplePicksTheChildOrAdultChapterByAge() {
    #expect(VideoGuide.chapter(for: .spirit)?.title == "Spirit Temple (Child)")
    #expect(VideoGuide.chapter(for: .spirit)?.start == 42522)
    #expect(VideoGuide.chapter(for: .spirit, adult: true)?.title == "Spirit Temple (Adult)")
    #expect(VideoGuide.chapter(for: .spirit, adult: true)?.start == 46228)
    // Only Spirit Temple has two chapters, so every other page ignores age
    #expect(VideoGuide.chapter(for: .forest, adult: true)?.start == 19342)
    #expect(VideoGuide.chapter(for: .ganon, adult: true)?.start == 49389)
}

@Test func onlyThisVideoIsChaptered() {
    #expect(VideoGuide.isChaptered(URL(string: "https://www.youtube.com/embed/q6B5_uvF9IM?playsinline=1")))
    #expect(VideoGuide.isChaptered(URL(string: "https://www.youtube.com/watch?v=q6B5_uvF9IM")))
    #expect(!VideoGuide.isChaptered(URL(string: "https://www.youtube.com/watch?v=dQw4w9WgXcQ")))
    #expect(!VideoGuide.isChaptered(URL(string: "https://zeldadungeon.net/ocarina-of-time-walkthrough/")))
    #expect(!VideoGuide.isChaptered(nil))
}

@Test func aHoldFiresOnceAndATapNever() {
    var hold = HoldDetector(duration: 0.6)
    let r6 = hold.update(pressed: true, at: 0)
    #expect(!r6)
    let r7 = hold.update(pressed: false, at: 0.3)
    #expect(!r7)
    let r8 = hold.update(pressed: true, at: 1)
    #expect(!r8)
    let r9 = hold.update(pressed: true, at: 1.7)
    #expect(r9)
    let r10 = hold.update(pressed: true, at: 3)
    #expect(!r10)
    let r11 = hold.update(pressed: false, at: 3.1)
    #expect(!r11)
    let r12 = hold.update(pressed: true, at: 4)
    #expect(!r12)
    let r13 = hold.update(pressed: true, at: 4.7)
    #expect(r13)
}

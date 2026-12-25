import Foundation

/// A page of the online walkthrough. Only its address is kept here: the page itself is loaded live from its site.
public enum GuidePage: String, CaseIterable, Identifiable, Sendable {
    case index
    case dekuTree, sideTrips, dodongo, jabuJabu, templeOfTime
    case forest, fire, iceCavern, water, well, shadow, spirit, ganon
    case training // Master Quest only: the standard guide covers it in the last chapter

    public var id: String { rawValue }

    /// The panel's own name for the page, in its menu
    public var label: String {
        switch self {
        case .index: "All chapters"
        case .dekuTree: "Deku Tree"
        case .sideTrips: "Side trips as a child"
        case .dodongo: "Dodongo's Cavern"
        case .jabuJabu: "Jabu-Jabu"
        case .templeOfTime: "Temple of Time"
        case .forest: "Forest Temple"
        case .fire: "Fire Temple"
        case .iceCavern: "Ice Cavern"
        case .water: "Water Temple"
        case .well: "Bottom of the Well"
        case .shadow: "Shadow Temple"
        case .spirit: "Desert and Spirit Temple"
        case .ganon: "Ganon's Castle"
        case .training: "Gerudo Training Ground"
        }
    }

    private var path: String {
        switch self {
        case .index: ""
        case .dekuTree: "inside-the-great-deku-tree/"
        case .sideTrips: "the-mighty-collection/"
        case .dodongo: "dodongos-cavern/"
        case .jabuJabu: "inside-jabu-jabus-belly/"
        case .templeOfTime: "timely-appearance/"
        case .forest: "forest-temple/"
        case .fire: "fire-temple/"
        case .iceCavern: "ice-cavern/"
        case .water: "water-temple/"
        case .well: "bottom-of-the-well/"
        case .shadow: "shadow-temple/"
        case .spirit: "spirit-temple/"
        case .ganon, .training: "ganons-castle/"
        }
    }

    /// The Master Quest version, for the pages known to have one
    private var masterQuestPath: String? {
        switch self {
        case .dekuTree, .dodongo, .forest, .fire, .iceCavern, .water, .well, .shadow, .spirit, .ganon:
            "master-quest-" + path
        case .training: "master-quest-gerudo-training-grounds/"
        case .index, .sideTrips, .jabuJabu, .templeOfTime: nil
        }
    }

    public static let site = "https://www.zeldadungeon.net/ocarina-of-time-walkthrough/"

    public func url(masterQuest: Bool = false) -> URL {
        URL(string: Self.site + ((masterQuest ? masterQuestPath : nil) ?? path))!
    }

    /// What the menu lists
    public static func menu(masterQuest: Bool) -> [GuidePage] {
        allCases.filter { $0 != .training || masterQuest }
    }
}

/// The two guides beside the game: the written walkthrough, which follows the player, and the full-game video.
public enum GuideKind: String, CaseIterable, Sendable {
    case walkthrough
    case video

    /// The window's id
    public var windowID: String {
        switch self {
        case .walkthrough: "Guide"
        case .video: "VideoGuide"
        }
    }

    /// The guide's name on its button and window
    public var title: String {
        switch self {
        case .walkthrough: "Guide"
        case .video: "Video guide"
        }
    }

    public var icon: String {
        switch self {
        case .walkthrough: "book"
        case .video: "play.rectangle"
        }
    }

    /// The page opened the first time, before the reader sets an address of their own
    public var firstPage: URL {
        switch self {
        case .walkthrough:
            GuidePage.index.url()
        case .video:
            URL(string: "https://www.youtube.com/embed/\(VideoGuide.videoID)?playsinline=1")!
        }
    }

    /// The written walkthrough picks its page from where the player is; the video keeps its address and jumps to a chapter
    public var followsGame: Bool { self == .walkthrough }

    var pageKey: String { "guide.\(rawValue).page" }
    var scrollKey: String { "guide.\(rawValue).scroll" }
    /// Where the video was left, in seconds from its start
    var timeKey: String { "guide.\(rawValue).time" }
}

/// Reads an address a reader typed: with or without https://
public enum GuideAddress {
    public static func url(from text: String) -> URL? {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return nil }
        let typed = trimmed.contains("://") ? trimmed : "https://" + trimmed
        guard let url = URL(string: typed), let scheme = url.scheme?.lowercased(),
              scheme == "http" || scheme == "https", let host = url.host(), host.contains(".") else { return nil }
        return url
    }
}

/// Where the player is and how far they have got, as the engine reports it (see Engine/GuideState.h)
public struct GameProgress: Equatable, Sendable {
    public struct Quest: OptionSet, Sendable {
        public let rawValue: UInt32
        public init(rawValue: UInt32) { self.rawValue = rawValue }
        // The engine's own bit order (QUEST_* in z64item.h)
        public static let forest = Quest(rawValue: 1 << 0), fire = Quest(rawValue: 1 << 1)
        public static let water = Quest(rawValue: 1 << 2), spirit = Quest(rawValue: 1 << 3)
        public static let shadow = Quest(rawValue: 1 << 4), light = Quest(rawValue: 1 << 5)
        public static let lullaby = Quest(rawValue: 1 << 12)
        public static let emerald = Quest(rawValue: 1 << 18), ruby = Quest(rawValue: 1 << 19)
        public static let sapphire = Quest(rawValue: 1 << 20)
    }

    public var scene: Int
    public var isAdult: Bool
    public var isMasterQuest: Bool
    public var quest: Quest
    public var hasIronBoots: Bool
    public var hasLens: Bool

    public init(scene: Int, isAdult: Bool = false, isMasterQuest: Bool = false, quest: Quest = [],
                hasIronBoots: Bool = false, hasLens: Bool = false) {
        self.scene = scene
        self.isAdult = isAdult
        self.isMasterQuest = isMasterQuest
        self.quest = quest
        self.hasIronBoots = hasIronBoots
        self.hasLens = hasLens
    }
}

extension GuidePage {
    /// The page for where the player is. A dungeon has its own; anywhere else it is the next thing they have to do.
    /// Nil when no game is being played.
    public static func current(for game: GameProgress) -> GuidePage? {
        guard (0...0x6D).contains(game.scene) else { return nil }
        return dungeon(game) ?? place(game) ?? nextGoal(game)
    }

    private static func dungeon(_ game: GameProgress) -> GuidePage? {
        switch game.scene {
        case 0x00, 0x11: .dekuTree
        case 0x01, 0x12: .dodongo
        case 0x02, 0x13: .jabuJabu
        case 0x03, 0x14: .forest
        case 0x04, 0x15: .fire
        case 0x05, 0x16: .water
        case 0x06, 0x17: .spirit
        case 0x07, 0x18: .shadow
        case 0x08: .well
        case 0x09: .iceCavern
        case 0x0B: game.isMasterQuest ? .training : .ganon
        case 0x0A, 0x0D, 0x0E, 0x0F, 0x19, 0x1A, 0x4F, 0x64: .ganon
        default: nil
        }
    }

    /// Places that belong to one part of the game, however far the player has got
    private static func place(_ game: GameProgress) -> GuidePage? {
        switch game.scene {
        // The hideout, the fortress, the wasteland and the colossus
        case 0x0C, 0x5C, 0x5D, 0x5E: game.isAdult && !game.quest.contains(.spirit) ? .spirit : nil
        // The ranch, the graveyard and the lake, once the castle has been visited
        case 0x36, 0x4C, 0x53, 0x57, 0x63:
            !game.isAdult && game.quest.contains(.lullaby) && !game.quest.contains(.ruby) ? .sideTrips : nil
        default: nil
        }
    }

    private static func nextGoal(_ game: GameProgress) -> GuidePage {
        let has = game.quest.contains
        // Seven years on (the light medallion comes with it), the temples, whichever age the player is now
        if game.isAdult || has(.light) {
            if !has(.forest) { return .forest }
            if !has(.fire) { return .fire }
            if !has(.water) { return game.hasIronBoots ? .water : .iceCavern }
            if !has(.shadow) { return game.hasLens ? .shadow : .well }
            if !has(.spirit) { return .spirit }
            return .ganon
        }
        if !has(.emerald) { return .dekuTree }
        if !has(.lullaby) { return .index } // the castle's chapter: its address isn't confirmed, so the list
        if !has(.ruby) { return .dodongo }
        if !has(.sapphire) { return .jabuJabu }
        return .templeOfTime
    }
}

/// Decides when the panel changes page by itself: when the current page changes, never while the reader has gone
/// somewhere of their own.
public struct GuideFollower: Equatable, Sendable {
    public private(set) var isFollowing = true
    /// The page for where the player is now
    public private(set) var here: URL?

    public init() {}

    /// The address to open, if the panel should move
    public mutating func update(_ game: GameProgress) -> URL? {
        guard let page = GuidePage.current(for: game) else { return nil }
        let url = page.url(masterQuest: game.isMasterQuest)
        guard url != here else { return nil }
        here = url
        return isFollowing ? url : nil
    }

    /// The reader opened a page themselves
    public mutating func readerWentElsewhere() { isFollowing = false }

    /// The reader asked for the page for where they are
    public mutating func resume() -> URL? {
        isFollowing = true
        return here
    }
}

/// Where the game window stood when the panel was last put beside it, in the room's metres. A move further than
/// `tolerance` means the panel has to be placed again so it stays on the window's right.
public struct WindowAnchor: Equatable, Sendable {
    public struct Point: Equatable, Sendable {
        public var x: Double, y: Double, z: Double
        public init(x: Double, y: Double, z: Double) { self.x = x; self.y = y; self.z = z }
    }

    public let tolerance: Double
    public private(set) var placedAt: Point?

    public init(tolerance: Double = 0.25) { self.tolerance = tolerance }

    /// The panel has just been put beside the window at this point
    public mutating func place(at point: Point) { placedAt = point }

    /// True when the window is somewhere else than where the panel was placed. False before the first placing
    public func needsPlacing(at point: Point) -> Bool {
        guard let placedAt else { return false }
        let dx = point.x - placedAt.x, dy = point.y - placedAt.y, dz = point.z - placedAt.z
        return dx * dx + dy * dy + dz * dz > tolerance * tolerance
    }
}

/// A chapter of the video walkthrough: where it starts, and the written guide's page it answers when it is one
public struct VideoChapter: Identifiable, Equatable, Sendable {
    public let title: String
    /// Seconds from the start of the video
    public let start: Int
    public let page: GuidePage?

    public var id: Int { start }

    public init(_ title: String, _ start: Int, page: GuidePage? = nil) {
        self.title = title
        self.start = start
        self.page = page
    }
}

/// The full-game video walkthrough on YouTube ("Zelda: Ocarina of Time - Full Game 100% Walkthrough") and its
/// chapters, as listed in the video's description. Only titles, times and the video's id are kept here.
public enum VideoGuide {
    public static let videoID = "q6B5_uvF9IM"

    public static let chapters: [VideoChapter] = [
        VideoChapter("Startup & Intro", 0),
        VideoChapter("Kokiri Forest", 298),
        VideoChapter("Inside the Deku Tree", 1063, page: .dekuTree),
        VideoChapter("Hyrule Field", 2278),
        VideoChapter("Market and Hyrule Castle", 2731),
        VideoChapter("Kakariko Village", 4701),
        VideoChapter("Lon Lon Ranch", 5616),
        VideoChapter("Goron City", 6557),
        VideoChapter("Lost Woods and Sacred Forest Meadow", 6765),
        VideoChapter("Dodongo's Cavern", 7886, page: .dodongo),
        VideoChapter("Death Mountain Trail", 9439),
        VideoChapter("Zora's River", 10546),
        VideoChapter("Zora's Domain", 10989),
        VideoChapter("Inside Jabu-Jabu's Belly", 13531, page: .jabuJabu),
        VideoChapter("Temple of Time", 16315, page: .templeOfTime),
        VideoChapter("Graveyard", 16997),
        VideoChapter("Kokiri Forest (Adult)", 18580),
        VideoChapter("Forest Temple", 19342, page: .forest),
        VideoChapter("Child Collectibles", 22320),
        VideoChapter("Big Poe Collection", 24103),
        VideoChapter("Dodongo's Cavern (Adult)", 26243),
        VideoChapter("Death Mountain Crater", 26956),
        VideoChapter("Fire Temple", 27089, page: .fire),
        VideoChapter("Zora's Domain (Adult)", 29893),
        VideoChapter("Ice Cavern", 30137, page: .iceCavern),
        VideoChapter("Water Temple", 31290, page: .water),
        VideoChapter("Nocturne of Shadow", 34080),
        VideoChapter("Bottom of the Well", 36345, page: .well),
        VideoChapter("Shadow Temple", 37488, page: .shadow),
        VideoChapter("Gerudo Valley", 39536),
        VideoChapter("Gerudo's Fortress", 39652),
        VideoChapter("Haunted Wasteland", 41205),
        VideoChapter("Desert Colossus", 41385),
        VideoChapter("Spirit Temple (Child)", 42522, page: .spirit),
        VideoChapter("Gerudo Training Ground", 45330, page: .training),
        VideoChapter("Spirit Temple (Adult)", 46228, page: .spirit),
        VideoChapter("Light Arrows", 48012),
        VideoChapter("Ganon's Castle", 49389, page: .ganon),
        VideoChapter("Ganondorf", 51238),
        VideoChapter("Ganon", 51809),
        VideoChapter("Ending and Credits", 52210),
    ]

    /// The chapter for a page of the written guide; nil when the video has none for it.
    /// Spirit Temple has a child and an adult chapter, so `adult` picks between them.
    public static func chapter(for page: GuidePage, adult: Bool = false) -> VideoChapter? {
        let matches = chapters.filter { $0.page == page }
        let childChapter = matches.first { !$0.title.contains("(Adult)") }
        let adultChapter = matches.first { $0.title.contains("(Adult)") }
        return adult ? (adultChapter ?? childChapter) : (childChapter ?? adultChapter)
    }

    /// True when an address is this chaptered video (its embed or watch page)
    public static func isChaptered(_ url: URL?) -> Bool {
        url?.absoluteString.contains(videoID) ?? false
    }

    /// The address with YouTube's autoplay on, so the embed plays without a tap: without it the
    /// player waits on its poster and never loads the video, so there is nothing to seek or remember.
    /// `start`, when positive, is where playback begins, in seconds; the player takes it from the
    /// address itself, so it needs no script once the video appears. Anything that isn't the
    /// chaptered video comes back unchanged.
    public static func autoplaying(_ url: URL, from start: Int = 0) -> URL {
        guard isChaptered(url), var parts = URLComponents(url: url, resolvingAgainstBaseURL: false) else { return url }
        var items = (parts.queryItems ?? []).filter { $0.name != "autoplay" && $0.name != "start" }
        items.append(URLQueryItem(name: "autoplay", value: "1"))
        if start > 0 { items.append(URLQueryItem(name: "start", value: String(start))) }
        parts.queryItems = items
        return parts.url ?? url
    }
}

/// A button held down: true once per hold, so a tap keeps doing what it does in the game
public struct HoldDetector: Sendable {
    private let duration: TimeInterval
    private var since: TimeInterval?
    private var fired = false

    public init(duration: TimeInterval = 0.6) { self.duration = duration }

    public mutating func update(pressed: Bool, at time: TimeInterval) -> Bool {
        guard pressed else { since = nil; fired = false; return false }
        let start = since ?? time
        since = start
        guard !fired, time - start >= duration else { return false }
        fired = true
        return true
    }
}

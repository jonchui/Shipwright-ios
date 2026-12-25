import Foundation

/// Where the two guides are, as one value that travels between devices through iCloud's key-value store.
/// Each guide keeps its page; the written guide also keeps its scroll and the video guide its playback time.
public struct GuideSyncState: Codable, Equatable, Sendable {
    public struct Walkthrough: Codable, Equatable, Sendable {
        /// The page's address; nil before anything was loaded
        public var page: String?
        /// How far down the page is scrolled, in points
        public var scroll: Double

        public init(page: String? = nil, scroll: Double = 0) {
            self.page = page
            self.scroll = scroll
        }
    }

    public struct Video: Codable, Equatable, Sendable {
        /// The video's address; nil before anything was loaded
        public var page: String?
        /// Playback position, in seconds from the start of the video
        public var time: Int

        public init(page: String? = nil, time: Int = 0) {
            self.page = page
            self.time = time
        }
    }

    /// Bumped by whoever writes; a later write always has the higher number
    public var revision: Int
    /// When it was written, in seconds since 1970
    public var updatedAt: Double
    /// Which device wrote it, to break a tie between two writes at the same revision and time
    public var deviceID: String
    public var walkthrough: Walkthrough
    public var video: Video

    public init(revision: Int = 0, updatedAt: Double = 0, deviceID: String = "",
                walkthrough: Walkthrough = .init(), video: Video = .init()) {
        self.revision = revision
        self.updatedAt = updatedAt
        self.deviceID = deviceID
        self.walkthrough = walkthrough
        self.video = video
    }
}

/// One guide's place right now, read from its browser. Only the fields for the guide's kind are used.
public struct GuidePosition: Equatable, Sendable {
    public var page: String?
    public var scroll: Double
    public var time: Int

    public init(page: String? = nil, scroll: Double = 0, time: Int = 0) {
        self.page = page
        self.scroll = scroll
        self.time = time
    }
}

/// Which of two copies of the shared place both devices keep
public enum GuideSyncOrder: Equatable, Sendable {
    case same
    case localIsNewer
    case remoteIsNewer
}

/// The rules for sharing the guide's place. Every device applies the same rule to the same two copies, so
/// both settle on the same one without talking to each other.
public enum GuideSyncRule {
    /// Which copy wins: the higher revision; on a tie the later write; on a tie after that the device whose
    /// id sorts last; on a tie after that the copy whose text sorts last. The last two only matter when two
    /// devices wrote at the same moment, and comparing the text keeps the answer the same on both devices.
    /// `same` when the two copies are identical.
    public static func order(local: GuideSyncState, remote: GuideSyncState) -> GuideSyncOrder {
        if local == remote { return .same }
        if local.revision != remote.revision { return local.revision > remote.revision ? .localIsNewer : .remoteIsNewer }
        if local.updatedAt != remote.updatedAt { return local.updatedAt > remote.updatedAt ? .localIsNewer : .remoteIsNewer }
        if local.deviceID != remote.deviceID { return local.deviceID > remote.deviceID ? .localIsNewer : .remoteIsNewer }
        let left = GuideSyncCodec.encode(local) ?? "", right = GuideSyncCodec.encode(remote) ?? ""
        return left >= right ? .localIsNewer : .remoteIsNewer
    }

    /// The revision a device gives its next write: one past the newest revision it has seen, so a device that
    /// has received the other's change still writes after it.
    public static func nextRevision(local: GuideSyncState, remote: GuideSyncState?) -> Int {
        max(local.revision, remote?.revision ?? 0) + 1
    }

    /// True when two addresses are the same page. YouTube's autoplay and start parameters only say how the
    /// page was opened, so they are ignored; everything else is compared as written.
    public static func samePage(_ first: String?, _ second: String?) -> Bool {
        guard let first, let second else { return first == second }
        if first == second { return true }
        guard let left = URL(string: first), let right = URL(string: second) else { return false }
        return opening(left) == opening(right)
    }

    /// The address without the parameters that only say how the page was opened
    private static func opening(_ url: URL) -> URL {
        guard var parts = URLComponents(url: url, resolvingAgainstBaseURL: false),
              parts.queryItems?.contains(where: { $0.name == "autoplay" || $0.name == "start" }) == true else {
            return url
        }
        parts.queryItems = parts.queryItems?.filter { $0.name != "autoplay" && $0.name != "start" }
        return parts.url ?? url
    }

    /// True when the video has jumped: since the last sample `elapsed` seconds ago it moved neither as far as
    /// playback would have (about `elapsed` seconds) nor stayed put (a paused video), but further than
    /// `tolerance` seconds from both. Picking a chapter, dragging the scrubber and following the game all jump;
    /// ordinary playback and a pause do not.
    public static func isJump(from last: Double, to observed: Double, elapsed: Double, tolerance: Double = 4) -> Bool {
        let moved = observed - last
        return abs(moved) > tolerance && abs(moved - elapsed) > tolerance
    }

    /// True when the written guide's place has moved enough to be worth sharing: another page, or a scroll
    /// more than `tolerance` points from the shared one.
    public static func placeMoved(shared: GuideSyncState.Walkthrough, now: GuidePosition, tolerance: Double = 24) -> Bool {
        guard let page = now.page else { return false }
        if !samePage(shared.page, page) { return true }
        return abs(now.scroll - shared.scroll) > tolerance
    }
}

/// The shared place as text, the way it sits in iCloud's key-value store
public enum GuideSyncCodec {
    public static func encode(_ state: GuideSyncState) -> String? {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys]
        guard let data = try? encoder.encode(state) else { return nil }
        return String(data: data, encoding: .utf8)
    }

    public static func decode(_ text: String?) -> GuideSyncState? {
        guard let text, let data = text.data(using: .utf8) else { return nil }
        return try? JSONDecoder().decode(GuideSyncState.self, from: data)
    }
}

/// Where the shared place is kept. The app uses iCloud's key-value store; tests use `GuideSyncMemoryStore`.
public protocol GuideSyncStore: AnyObject {
    func read() -> GuideSyncState?
    func write(_ state: GuideSyncState)
    /// Ask the store to catch up with the other devices now
    func synchronize()
}

extension GuideSyncStore {
    public func synchronize() {}
}

/// A store in memory, for tests and for running without iCloud.
public final class GuideSyncMemoryStore: GuideSyncStore {
    public private(set) var state: GuideSyncState?
    public private(set) var writes = 0

    public init(state: GuideSyncState? = nil) { self.state = state }

    public func read() -> GuideSyncState? { state }

    public func write(_ state: GuideSyncState) {
        self.state = state
        writes += 1
    }

    /// Another device wrote this copy, as iCloud's change notification would deliver it
    public func deliver(_ state: GuideSyncState) { self.state = state }
}

/// How the guide is laid out for the screen it is on
public enum GuideLayout: Equatable, Sendable {
    /// Neither guide is on
    case none
    /// One guide fills the screen
    case single(GuideKind)
    /// Both guides side by side: the written guide left, the video right
    case sideBySide
}

/// Chooses the layout for the screen: one guide at a time on a compact screen (an iPhone), both side by side
/// on a regular one (an iPad) when both are on.
public enum GuideLayoutPlanner {
    public static func plan(isRegularWidth: Bool, walkthroughShown: Bool, videoShown: Bool,
                            selected: GuideKind) -> GuideLayout {
        switch (walkthroughShown, videoShown) {
        case (false, false): .none
        case (true, false): .single(.walkthrough)
        case (false, true): .single(.video)
        case (true, true): isRegularWidth ? .sideBySide : .single(selected)
        }
    }
}

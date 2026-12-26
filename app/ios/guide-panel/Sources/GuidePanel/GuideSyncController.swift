#if os(visionOS) || os(iOS)
import Foundation
import Observation
import SwiftUI
#if canImport(GuideCore)
import GuideCore
#endif

/// Shares where the two guides are between devices through a `GuideSyncStore` (iCloud's key-value store in
/// the app). Off until the reader turns it on. While on, it looks at the guides once a second: a new page or
/// a scroll, or the video jumping to a chapter or a time, is written as a new revision; a newer copy written
/// by another device is applied to the guides here. Both devices follow the same rule (`GuideSyncRule`), so
/// either one can move either guide and both settle on the same place. With no iCloud account, or no
/// entitlement, the store simply keeps the copy on this device and sharing degrades to nothing.
@available(iOS 17.0, visionOS 2.0, *)
@MainActor @Observable
public final class GuideSyncController {
    public enum Status: Equatable, Sendable {
        /// Not sharing; the guides stay on this device
        case off
        /// Sharing; `iCloud` is false when no iCloud account is signed in, so the place stays on this device
        case sharing(iCloud: Bool)
    }

    public private(set) var isEnabled = false
    public private(set) var status: Status = .off
    public private(set) var revision = 0
    public private(set) var lastSharedAt: Date?

    @ObservationIgnored private let store: any GuideSyncStore
    @ObservationIgnored private let walkthrough: GuideModel
    @ObservationIgnored private let video: GuideModel
    @ObservationIgnored private let defaults: UserDefaults
    @ObservationIgnored private let deviceID: String
    @ObservationIgnored private let iCloudAvailable: () -> Bool
    @ObservationIgnored private let now: () -> Double
    /// The shared place this device last wrote or took
    @ObservationIgnored private var state = GuideSyncState()
    @ObservationIgnored private var lastVideoSample: Double?
    @ObservationIgnored private var lastVideoSampleAt: Double?
    @ObservationIgnored private var sampler: Task<Void, Never>?
    @ObservationIgnored private var observer: NSObjectProtocol?
    /// Local samples are ignored until then after another device's place was applied, while the pages catch up
    @ObservationIgnored private var settleUntil: [GuideKind: Double] = [:]
    @ObservationIgnored private var lastPublishedAt = 0.0

    static let enabledKey = "guide.sync.enabled"
    static let deviceKey = "guide.sync.device"
    /// How long after applying another device's place this device stops noticing its own page catching up
    static let walkthroughSettleSeconds = 5.0
    static let videoSettleSeconds = 10.0
    /// The shortest gap between two writes that only move the scroll
    static let scrollPublishGap = 2.0

    public init(store: any GuideSyncStore, walkthrough: GuideModel, video: GuideModel,
                defaults: UserDefaults = .standard, deviceID: String? = nil,
                iCloudAvailable: @escaping () -> Bool = { FileManager.default.ubiquityIdentityToken != nil },
                now: @escaping () -> Double = { Date().timeIntervalSince1970 }) {
        self.store = store
        self.walkthrough = walkthrough
        self.video = video
        self.defaults = defaults
        self.iCloudAvailable = iCloudAvailable
        self.now = now
        if let deviceID {
            self.deviceID = deviceID
        } else if let saved = defaults.string(forKey: Self.deviceKey) {
            self.deviceID = saved
        } else {
            let made = UUID().uuidString
            defaults.set(made, forKey: Self.deviceKey)
            self.deviceID = made
        }
        isEnabled = defaults.bool(forKey: Self.enabledKey)
        state = store.read() ?? GuideSyncState()
        revision = state.revision
        status = isEnabled ? .sharing(iCloud: iCloudAvailable()) : .off
    }

    /// Starts listening for the other devices' changes and, when sharing is on, catches up with them.
    /// Call once when the guide is hosted.
    public func start() {
        guard observer == nil else { return }
        observer = NotificationCenter.default.addObserver(forName: NSUbiquitousKeyValueStore.didChangeExternallyNotification,
                                                          object: NSUbiquitousKeyValueStore.default,
                                                          queue: .main) { [weak self] _ in
            Task { @MainActor in self?.receiveExternal() }
        }
        guard isEnabled else { return }
        catchUp()
    }

    /// Turns sharing on or off. Off keeps whatever is already shared and leaves the guides on this device.
    public func setEnabled(_ enabled: Bool) {
        guard enabled != isEnabled else { return }
        isEnabled = enabled
        defaults.set(enabled, forKey: Self.enabledKey)
        if enabled {
            status = .sharing(iCloud: iCloudAvailable())
            catchUp()
        } else {
            sampler?.cancel()
            sampler = nil
            settleUntil = [:]
            status = .off
        }
    }

    /// The app came back to the front: catch up with iCloud now
    public func refresh() {
        guard isEnabled else { return }
        store.synchronize()
        receiveExternal()
    }

    /// Another device wrote a copy, or iCloud caught up: take it when it is newer than this device's,
    /// and write this device's again when it is the newer one.
    public func receiveExternal() {
        guard isEnabled else { return }
        if applyRemoteIfNewer() { return }
        if let remote = store.read(), GuideSyncRule.order(local: state, remote: remote) == .localIsNewer {
            store.write(state)
        }
    }

    /// One line for the sheet and the console: whether sharing is on and whether iCloud is there
    public var statusLine: String {
        switch status {
        case .off: "Off — the guide stays on this device"
        case .sharing(iCloud: true): "On — shared through iCloud (revision \(revision))"
        case .sharing(iCloud: false): "On — no iCloud account here, so the guide stays on this device"
        }
    }

    // MARK: Sampling this device's guides

    private func catchUp() {
        store.synchronize()
        if applyRemoteIfNewer() { return }
        beginSampling()
    }

    private func beginSampling() {
        sampler?.cancel()
        sampler = Task { [weak self] in
            guard let self else { return }
            await self.publishCurrentIfAny()
            while !Task.isCancelled {
                try? await Task.sleep(for: .seconds(1))
                guard !Task.isCancelled else { return }
                await self.sampleOnce()
            }
        }
    }

    /// What is showing now, written as this device's place when sharing is turned on
    private func publishCurrentIfAny() async {
        let walk = await walkthrough.snapshot()
        let vid = await video.snapshot()
        guard walk.page != nil || vid.page != nil || state.revision == 0 else { return }
        var next = state
        if let page = walk.page { next.walkthrough = .init(page: page, scroll: walk.scroll) }
        if let page = vid.page { next.video = .init(page: page, time: vid.time) }
        lastVideoSample = vid.page != nil ? Double(vid.time) : nil
        lastVideoSampleAt = vid.page != nil ? now() : nil
        guard next.walkthrough != state.walkthrough || next.video != state.video || state.revision == 0 else { return }
        publish(next)
    }

    private func sampleOnce() async {
        let time = now()
        let walk = await walkthrough.snapshot()
        let vid = await video.snapshot()
        var next = state
        var scrollOnly = true

        // Written guide: a new page, or the scroll moved far enough on the same page
        if (settleUntil[.walkthrough] ?? 0) <= time, let page = walk.page {
            if !GuideSyncRule.samePage(state.walkthrough.page, page) {
                next.walkthrough = .init(page: page, scroll: walk.scroll)
                scrollOnly = false
            } else if GuideSyncRule.placeMoved(shared: state.walkthrough, now: walk) {
                next.walkthrough = .init(page: page, scroll: walk.scroll)
            }
        }

        // Video: a jump (a chapter picked, the scrubber dragged, the game moved) is shared; playback is not
        if (settleUntil[.video] ?? 0) <= time, let page = vid.page {
            let observed = Double(vid.time)
            let elapsed = lastVideoSampleAt.map { time - $0 } ?? 0
            let pageChanged = !GuideSyncRule.samePage(state.video.page, page)
            let jumped = lastVideoSample.map {
                GuideSyncRule.isJump(from: $0, to: observed, elapsed: elapsed)
            } ?? false
            if pageChanged || jumped {
                next.video = .init(page: page, time: vid.time)
                scrollOnly = false
            }
            lastVideoSample = observed
            lastVideoSampleAt = time
        }

        guard next.walkthrough != state.walkthrough || next.video != state.video else { return }
        if scrollOnly, time - lastPublishedAt < Self.scrollPublishGap { return }
        publish(next)
    }

    private func publish(_ next: GuideSyncState) {
        var updated = next
        updated.revision = GuideSyncRule.nextRevision(local: state, remote: store.read())
        updated.updatedAt = now()
        updated.deviceID = deviceID
        state = updated
        revision = updated.revision
        lastPublishedAt = updated.updatedAt
        lastSharedAt = Date(timeIntervalSince1970: updated.updatedAt)
        store.write(updated)
        status = .sharing(iCloud: iCloudAvailable())
    }

    // MARK: Taking the other device's place

    /// Applies the store's copy when it is newer than this device's. True when it did.
    @discardableResult
    private func applyRemoteIfNewer() -> Bool {
        guard let remote = store.read() else { return false }
        guard GuideSyncRule.order(local: state, remote: remote) == .remoteIsNewer else { return false }
        state = remote
        revision = remote.revision
        lastSharedAt = Date(timeIntervalSince1970: now())
        settleUntil[.walkthrough] = now() + Self.walkthroughSettleSeconds
        settleUntil[.video] = now() + Self.videoSettleSeconds
        lastVideoSample = Double(remote.video.time)
        lastVideoSampleAt = now()
        walkthrough.apply(GuidePosition(page: remote.walkthrough.page, scroll: remote.walkthrough.scroll))
        video.apply(GuidePosition(page: remote.video.page, time: remote.video.time))
        status = .sharing(iCloud: iCloudAvailable())
        return true
    }
}

/// The switch for sharing the guide's place between devices, shown from the guide's toolbar on every platform
@available(iOS 17.0, visionOS 2.0, *)
public struct GuideSyncSheet: View {
    let sync: GuideSyncController
    @Environment(\.dismiss) private var dismiss

    public init(sync: GuideSyncController) { self.sync = sync }

    public var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Share the guide's place").font(.title3.weight(.semibold))
            Toggle("Sync the guide and video position", isOn: Binding(get: { sync.isEnabled },
                                                                     set: { sync.setEnabled($0) }))
            Text(sync.statusLine).font(.footnote).foregroundStyle(.secondary)
            Text("When on, moving the written guide, scrolling it or jumping in the video on one device moves it "
                 + "on the other, and either device can move it. Both devices need to be signed in to the same "
                 + "iCloud account and have this app.")
                .font(.footnote).foregroundStyle(.secondary)
            HStack {
                Spacer()
                Button("Done") { dismiss() }.buttonStyle(.borderedProminent)
            }
        }
        .padding(24)
        .frame(minWidth: 360, maxWidth: 480)
    }
}
#endif

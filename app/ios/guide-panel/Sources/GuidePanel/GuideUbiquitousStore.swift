#if os(visionOS) || os(iOS)
import Foundation
#if canImport(GuideCore)
import GuideCore
#endif

/// The guide's shared place in iCloud's key-value store: one text value under `guide.sync.state`.
/// Both apps (Vision Pro and iPhone/iPad) use the same key-value store identifier (see
/// `guide-panel/Support/GuidePanel.entitlements`), so they see each other's value. Without an iCloud
/// account or the entitlement, the store keeps the value on this device and shares nothing.
@available(iOS 17.0, visionOS 2.0, *)
public final class UbiquitousGuideSyncStore: GuideSyncStore {
    public static let stateKey = "guide.sync.state"

    private let store: NSUbiquitousKeyValueStore

    public init(store: NSUbiquitousKeyValueStore = .default) { self.store = store }

    public func read() -> GuideSyncState? {
        store.synchronize()
        return GuideSyncCodec.decode(store.string(forKey: Self.stateKey))
    }

    public func write(_ state: GuideSyncState) {
        guard let text = GuideSyncCodec.encode(state) else { return }
        store.set(text, forKey: Self.stateKey)
        store.synchronize()
    }

    public func synchronize() {
        store.synchronize()
    }
}
#endif

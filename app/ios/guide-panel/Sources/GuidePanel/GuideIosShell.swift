#if os(iOS)
import Observation
import SwiftUI
import UIKit
#if canImport(GuideCore)
import GuideCore
#endif

/// The guide on iPhone and iPad, as the app shell sees it: the two guide models (the same ones Vision Pro
/// uses), the sync controller, and the host that grows the panel over the game and shrinks it back to the
/// Guide button. Statics so the remote console's `guide` command can open them too.
@available(iOS 17.0, *)
@MainActor
enum SohIosGuide {
    /// The written guide, following the game played on this device
    static let model = GuideModel(kind: .walkthrough) {
        var state = GuideState()
        guard GuideState_Read(&state) != 0 else { return nil }
        return GameProgress(scene: Int(state.scene), isAdult: state.isAdult != 0,
                            isMasterQuest: state.isMasterQuest != 0,
                            quest: .init(rawValue: state.questItems), hasIronBoots: state.hasIronBoots != 0,
                            hasLens: state.hasLens != 0)
    }
    /// The full-game video guide
    static let video = GuideModel(kind: .video)
    /// Shares the guides' place with the other device when the reader turns it on
    static let sync = GuideSyncController(store: UbiquitousGuideSyncStore(), walkthrough: model, video: video)
    static var host: GuideIosHost?

    static func install(in window: UIWindow) {
        guard host == nil, let root = window.rootViewController else { return }
        let host = GuideIosHost(root: root)
        self.host = host
        host.attach()
    }
}

/// Lets the hosted SwiftUI panel tell the host whether it needs the whole window (a guide is open) or only
/// the Guide button's corner (no guide open)
@available(iOS 17.0, *)
@MainActor @Observable
public final class GuideIosPresenter {
    @ObservationIgnored var onExpandedChange: ((Bool) -> Void)?

    func setExpanded(_ expanded: Bool) { onExpandedChange?(expanded) }
}

/// Hosts the guide panel's SwiftUI view over the game window. With no guide open the hosted view is only
/// the Guide button's small corner, so every other touch still reaches the game's own controls.
@available(iOS 17.0, *)
@MainActor
final class GuideIosHost {
    /// Where the Guide button sits over the game: top-left, clear of the hearts and the L button, and left of
    /// the game's ≡ button at the top centre
    static let pillFrame = CGRect(x: 176, y: 6, width: 132, height: 40)

    private let root: UIViewController
    private let hosting: UIHostingController<GuideIosRootView>
    private let presenter = GuideIosPresenter()
    private var expanded = false

    init(root: UIViewController) {
        self.root = root
        hosting = UIHostingController(rootView: GuideIosRootView(walkthrough: SohIosGuide.model,
                                                                 video: SohIosGuide.video,
                                                                 sync: SohIosGuide.sync,
                                                                 presenter: presenter))
        presenter.onExpandedChange = { [weak self] expanded in self?.setExpanded(expanded) }
    }

    func attach() {
        hosting.view.backgroundColor = .clear
        hosting.view.frame = Self.pillFrame
        root.addChild(hosting)
        root.view.addSubview(hosting.view)
        hosting.didMove(toParent: root)
        // Opening or closing a guide asks the host for room; the panel itself appears and disappears with
        // the guides' wanted state
        SohIosGuide.model.setWindow = { [weak self] _ in self?.followWanted() }
        SohIosGuide.video.setWindow = { [weak self] _ in self?.followWanted() }
        SohIosGuide.sync.start()
        SohIosGuide.model.start()
        SohIosGuide.video.start()
    }

    private func followWanted() {
        setExpanded(SohIosGuide.model.isWanted || SohIosGuide.video.isWanted)
    }

    private func setExpanded(_ expanded: Bool) {
        guard expanded != self.expanded else { return }
        self.expanded = expanded
        if expanded {
            hosting.view.frame = root.view.bounds
            hosting.view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
            root.view.bringSubviewToFront(hosting.view)
        } else {
            hosting.view.autoresizingMask = []
            hosting.view.frame = Self.pillFrame
        }
    }
}

// MARK: The app shell's entry points

/// Installs the guide panel over the game window. Called from SohIosShell.m once the touch overlay is in.
@_cdecl("SohGuideIos_Install")
public func SohGuideIos_Install(_ window: UnsafeMutableRawPointer?) {
    guard let window else { return }
    let uiWindow = Unmanaged<UIWindow>.fromOpaque(window).takeUnretainedValue()
    if #available(iOS 17.0, *) {
        Task { @MainActor in SohIosGuide.install(in: uiWindow) }
    }
}

/// The remote console's `guide on|off`: opens or closes the written guide
@_cdecl("SohGuide_Show")
public func SohGuide_Show(_ on: Int32) {
    if #available(iOS 17.0, *) {
        Task { @MainActor in
            if on != 0 { SohIosGuide.model.show() } else { SohIosGuide.model.hide() }
        }
    }
}

/// The remote console's `guide video on|off`: opens or closes the video guide
@_cdecl("SohGuide_ShowVideo")
public func SohGuide_ShowVideo(_ on: Int32) {
    if #available(iOS 17.0, *) {
        Task { @MainActor in
            if on != 0 { SohIosGuide.video.show() } else { SohIosGuide.video.hide() }
        }
    }
}

/// The remote console's `guide sync on|off`: turns sharing the guide's place between devices on or off
@_cdecl("SohGuide_SetSync")
public func SohGuide_SetSync(_ on: Int32) {
    if #available(iOS 17.0, *) {
        Task { @MainActor in SohIosGuide.sync.setEnabled(on != 0) }
    }
}

/// The remote console's `guide status`: writes what the panel is showing to Documents/guide-status.txt.
@_cdecl("SohGuide_WriteStatus")
public func SohGuide_WriteStatus() {
    if #available(iOS 17.0, *) {
        Task { @MainActor in
            let guide = SohIosGuide.model
            let video = SohIosGuide.video
            let sync = SohIosGuide.sync
            var state = GuideState()
            let read = GuideState_Read(&state)
            let text = [
                "shown=\(guide.isShown ? 1 : 0)",
                "following=\(guide.follower.isFollowing ? 1 : 0)",
                "here=\(guide.follower.here?.absoluteString ?? "-")",
                "page=\(guide.webView.url?.absoluteString ?? "-")",
                "masterQuest=\(guide.isMasterQuest ? 1 : 0)",
                "problem=\(guide.problem ?? "-")",
                "read=\(read) scene=\(state.scene) adult=\(state.isAdult) mq=\(state.isMasterQuest) quest=\(state.questItems)",
                "videoShown=\(video.isShown ? 1 : 0)",
                "videoPage=\(video.webView.url?.absoluteString ?? "-")",
                "videoProblem=\(video.problem ?? "-")",
                "syncEnabled=\(sync.isEnabled ? 1 : 0)",
                "syncRevision=\(sync.revision)",
                "syncStatus=\(sync.statusLine)",
            ].joined(separator: "\n") + "\n"
            try? text.write(to: URL.documentsDirectory.appending(path: "guide-status.txt"),
                            atomically: true, encoding: .utf8)
        }
    }
}
#endif

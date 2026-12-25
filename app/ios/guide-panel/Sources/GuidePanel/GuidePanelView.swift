#if os(visionOS)
import Spatial
import SwiftUI
import WebKit
#if canImport(GuideCore)
import GuideCore
#endif

/// A guide's window. Add it to the app's scenes; `beside` is the id of the game's window.
public struct GuideScene: Scene {
    let guide: GuideModel
    let sync: GuideSyncController
    let gameWindow: String

    public init(guide: GuideModel, sync: GuideSyncController, beside gameWindow: String) {
        self.guide = guide
        self.sync = sync
        self.gameWindow = gameWindow
    }

    public var body: some Scene {
        // WindowGroup, not Window: Window needs visionOS 26, and the app runs on visionOS 2.
        // Always opened with the same value, so a second open brings the panel forward instead of adding another.
        WindowGroup(guide.kind.title, id: guide.kind.windowID, for: String.self) { _ in
            GuidePanelView(guide: guide, sync: sync)
        }
        .defaultSize(width: guide.kind == .video ? 1280 : 520, height: guide.kind == .video ? 720 : 760)
        .defaultWindowPlacement { _, context in
            // The written guide stands left of the game window, the video guide right of it.
            // Neither chains off the other: that pushed the video off the wearer's right, out of view.
            if let game = context.windows.first(where: { $0.id == gameWindow }) {
                return WindowPlacement(guide.kind == .video ? .trailing(game) : .leading(game))
            }
            if guide.kind == .video,
               let walkthrough = context.windows.first(where: { $0.id == GuideKind.walkthrough.windowID }) {
                return WindowPlacement(.trailing(walkthrough))
            }
            return WindowPlacement(.utilityPanel) // the diorama: no window to stand beside, so within reach
        }
        // Never restored on its own: coming back to the app brings the game back, not the guide
        .restorationBehavior(Self.restoration)
    }

    /// The guide stays out of state restoration from visionOS 26
    private static var restoration: SceneRestorationBehavior {
        if #available(visionOS 26.0, *) { return .disabled }
        return .automatic
    }
}

struct GuidePanelView: View {
    let guide: GuideModel
    let sync: GuideSyncController
    @State private var editingAddress = false
    @State private var showingSync = false

    var body: some View {
        Group {
            if guide.kind == .video {
                // The video fills the window; its two controls float over the corner
                ZStack(alignment: .topTrailing) {
                    browser
                    HStack(spacing: 8) {
                        if guide.hasChapters {
                            Menu("Chapters", systemImage: "list.bullet") {
                                ForEach(VideoGuide.chapters) { chapter in
                                    Button(chapter.title) { guide.open(chapter) }
                                }
                            }
                            .help("Jump to a chapter of the walkthrough")
                            Button("Where I am", systemImage: guide.follower.isFollowing ? "location.fill" : "location") {
                                guide.goHere()
                            }
                            .disabled(guide.follower.here == nil)
                            .help("Jump to the chapter for where you are, and follow you from there")
                        }
                        Button("Address", systemImage: "link") { editingAddress = true }
                            .help("Open a web address of your own")
                        GuideSyncButton(sync: sync) { showingSync = true }
                        Button("Hide", systemImage: "xmark") { guide.hide() }
                    }
                    .labelStyle(.iconOnly)
                    .padding(10)
                    .background(.regularMaterial, in: Capsule())
                    .padding(12)
                }
            } else {
                VStack(spacing: 0) {
                    bar
                    browser
                }
            }
        }
        .frame(minWidth: guide.kind == .video ? 640 : 420, minHeight: guide.kind == .video ? 360 : 480)
        // Without this visionOS takes the pad for the window in focus, and the game stops hearing it
        .handlesGameControllerEvents(matching: .gamepad)
        .onAppear { guide.appeared() }
        .onDisappear { guide.disappeared() }
        .sheet(isPresented: $editingAddress) {
            GuideAddressSheet(guide: guide)
        }
        .sheet(isPresented: $showingSync) {
            GuideSyncSheet(sync: sync)
        }
    }

    private var browser: some View {
        ZStack {
            GuideBrowser(webView: guide.webView)
            if let problem = guide.problem {
                ContentUnavailableView {
                    Label("Can't open the guide", systemImage: "wifi.slash")
                } description: {
                    Text(problem)
                } actions: {
                    Button("Try again") { guide.reload() }
                }
                .background(.regularMaterial)
            }
        }
    }

    /// Every control keeps its place; those that can't be used are dimmed
    private var bar: some View {
        HStack(spacing: 8) {
            Button("Back", systemImage: "chevron.backward") { guide.goBack() }
                .disabled(!guide.canGoBack)
            Button("Forward", systemImage: "chevron.forward") { guide.goForward() }
                .disabled(!guide.canGoForward)
            if guide.kind.followsGame {
                Menu("Chapters", systemImage: "list.bullet") {
                    ForEach(GuidePage.menu(masterQuest: guide.isMasterQuest)) { page in
                        Button(page.label) { guide.open(page) }
                    }
                }
            }
            Button("Address", systemImage: "link") { editingAddress = true }
                .help("Open a web address of your own")
            GuideSyncButton(sync: sync) { showingSync = true }
            ProgressView().opacity(guide.isLoading ? 1 : 0)
            Spacer()
            if guide.kind.followsGame {
                Button("Where I am", systemImage: guide.follower.isFollowing ? "location.fill" : "location") {
                    guide.goHere()
                }
                .disabled(guide.follower.here == nil)
                .help("Open the page for where you are, and follow you from there")
            }
            Button("Hide", systemImage: "xmark") { guide.hide() }
        }
        .labelStyle(.iconOnly)
        .padding(12)
    }
}

/// Where the reader types an address of their own for the guide to open
private struct GuideAddressSheet: View {
    let guide: GuideModel
    @Environment(\.dismiss) private var dismiss
    @State private var text = ""
    @State private var refused = false

    var body: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Open a web address").font(.title3.weight(.semibold))
            TextField("https://", text: $text)
                .textFieldStyle(.roundedBorder)
                .autocorrectionDisabled()
                .textInputAutocapitalization(.never)
                .onSubmit(open)
            if refused {
                Text("That isn't a web address.").font(.footnote).foregroundStyle(.red)
            }
            HStack {
                Spacer()
                Button("Cancel") { dismiss() }
                Button("Open", action: open)
                    .buttonStyle(.borderedProminent)
            }
        }
        .padding(24)
        .frame(minWidth: 460)
        .onAppear { text = guide.webView.url?.absoluteString ?? guide.kind.firstPage.absoluteString }
    }

    private func open() {
        guard guide.openAddress(text) else { refused = true; return }
        dismiss()
    }
}

private struct GuideBrowser: UIViewRepresentable {
    let webView: WKWebView
    func makeUIView(context: Context) -> WKWebView { webView }
    func updateUIView(_ view: WKWebView, context: Context) {}
}

/// Turns sharing the guide's place between devices on and off; tinted while it is on
private struct GuideSyncButton: View {
    let sync: GuideSyncController
    let action: () -> Void

    var body: some View {
        Button("Sync", systemImage: sync.isEnabled ? "checkmark.icloud" : "icloud", action: action)
            .foregroundStyle(sync.isEnabled ? Color.accentColor : Color.primary)
            .help("Share the guide's place between devices")
    }
}

/// Shows and hides a guide
public struct GuideButton: View {
    let guide: GuideModel
    public init(guide: GuideModel) { self.guide = guide }

    public var body: some View {
        let name = guide.kind.title
        Button(guide.isShown ? "Hide \(name.lowercased())" : name, systemImage: guide.kind.icon) { guide.toggle() }
    }
}

extension View {
    /// Put on the game's window: lets the guide open and close its own, and starts it following the game
    public func guidePanelHost(_ guide: GuideModel) -> some View { modifier(GuideHost(guide: guide)) }
}

private struct GuideHost: ViewModifier {
    let guide: GuideModel
    @Environment(\.openWindow) private var openWindow
    @Environment(\.dismissWindow) private var dismissWindow
    @Environment(\.scenePhase) private var scenePhase

    func body(content: Content) -> some View {
        content
            // The panel opens to the window's right; when the window moves, the panel is placed there again
            .onGeometryChange3D(for: Point3D?.self) { proxy in
                gameWindowPosition(proxy)
            } action: { _, position in
                guard let position else { return }
                guide.gameWindowMoved(to: .init(x: position.x, y: position.y, z: position.z))
            }
            // Only the game window moves the panel, and only while the app is in front
            .onChange(of: scenePhase) { _, phase in
                guide.appActiveChanged(phase == .active)
                if phase == .active { guide.sync?.refresh() }
            }
            .onAppear {
                // Kept after this window closes, so the gamepad can still open the guide in the diorama
                let (openWindow, dismissWindow) = (openWindow, dismissWindow)
                let id = guide.kind.windowID
                guide.setWindow = { shown in
                    if shown { openWindow(id: id, value: id) } else { dismissWindow(id: id) }
                }
                guide.appActiveChanged(scenePhase == .active)
                guide.start()
                guide.sync?.start()
            }
    }
}

/// The game window's place in the room. Nil before visionOS 26, which cannot report it.
private func gameWindowPosition(_ proxy: GeometryProxy3D) -> Point3D? {
    guard #available(visionOS 26.0, *) else { return nil }
    return try? proxy.coordinateSpace3D().convert(value: Point3D.zero, to: .worldReference)
}
#endif

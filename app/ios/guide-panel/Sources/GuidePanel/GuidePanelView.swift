#if os(visionOS)
import Spatial
import SwiftUI
import WebKit
#if canImport(GuideCore)
import GuideCore
#endif

/// The guide's window. Add it to the app's scenes; `beside` is the id of the game's window.
public struct GuideScene: Scene {
    let guide: GuideModel
    let gameWindow: String

    public init(guide: GuideModel, beside gameWindow: String) {
        self.guide = guide
        self.gameWindow = gameWindow
    }

    public var body: some Scene {
        // WindowGroup, not Window: Window needs visionOS 26, and the app runs on visionOS 2.
        // Always opened with the same value, so a second open brings the panel forward instead of adding another.
        WindowGroup("Guide", id: GuideModel.windowID, for: String.self) { _ in
            GuidePanelView(guide: guide)
        }
        .defaultSize(width: 520, height: 760)
        .defaultWindowPlacement { _, context in
            if let game = context.windows.first(where: { $0.id == gameWindow }) {
                WindowPlacement(.trailing(game))
            } else {
                WindowPlacement(.utilityPanel) // the diorama: no window to stand beside, so within reach
            }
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

    var body: some View {
        VStack(spacing: 0) {
            bar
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
        .frame(minWidth: 420, minHeight: 480)
        // Without this visionOS takes the pad for the window in focus, and the game stops hearing it
        .handlesGameControllerEvents(matching: .gamepad)
        .onAppear { guide.appeared() }
        .onDisappear { guide.disappeared() }
    }

    /// Every control keeps its place; those that can't be used are dimmed
    private var bar: some View {
        HStack(spacing: 8) {
            Button("Back", systemImage: "chevron.backward") { guide.goBack() }
                .disabled(!guide.canGoBack)
            Button("Forward", systemImage: "chevron.forward") { guide.goForward() }
                .disabled(!guide.canGoForward)
            Menu("Chapters", systemImage: "list.bullet") {
                ForEach(GuidePage.menu(masterQuest: guide.isMasterQuest)) { page in
                    Button(page.label) { guide.open(page) }
                }
            }
            ProgressView().opacity(guide.isLoading ? 1 : 0)
            Spacer()
            Button("Where I am", systemImage: guide.follower.isFollowing ? "location.fill" : "location") {
                guide.goHere()
            }
            .disabled(guide.follower.here == nil)
            .help("Open the page for where you are, and follow you from there")
            Button("Hide", systemImage: "xmark") { guide.hide() }
        }
        .labelStyle(.iconOnly)
        .padding(12)
    }
}

private struct GuideBrowser: UIViewRepresentable {
    let webView: WKWebView
    func makeUIView(context: Context) -> WKWebView { webView }
    func updateUIView(_ view: WKWebView, context: Context) {}
}

/// Shows and hides the guide
public struct GuideButton: View {
    let guide: GuideModel
    public init(guide: GuideModel) { self.guide = guide }

    public var body: some View {
        Button(guide.isShown ? "Hide guide" : "Guide", systemImage: "book") { guide.toggle() }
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
            }
            .onAppear {
                // Kept after this window closes, so the gamepad can still open the guide in the diorama
                let (openWindow, dismissWindow) = (openWindow, dismissWindow)
                guide.setWindow = { shown in
                    if shown { openWindow(id: GuideModel.windowID, value: GuideModel.windowID) } else { dismissWindow(id: GuideModel.windowID) }
                }
                guide.appActiveChanged(scenePhase == .active)
                guide.start()
            }
    }
}

/// The game window's place in the room. Nil before visionOS 26, which cannot report it.
private func gameWindowPosition(_ proxy: GeometryProxy3D) -> Point3D? {
    guard #available(visionOS 26.0, *) else { return nil }
    return try? proxy.coordinateSpace3D().convert(value: Point3D.zero, to: .worldReference)
}
#endif

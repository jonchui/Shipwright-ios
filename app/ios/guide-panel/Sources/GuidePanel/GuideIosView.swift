#if os(iOS)
import SwiftUI
import WebKit
#if canImport(GuideCore)
import GuideCore
#endif

/// The guide panel on iPhone and iPad: a panel over the game, laid out for the screen (one guide at a time
/// on an iPhone; the written guide left and the video right on an iPad when both are on). When no guide is
/// on, only a small Guide button is shown and the rest of the screen is the game's own touch controls.
@available(iOS 17.0, *)
public struct GuideIosRootView: View {
    let walkthrough: GuideModel
    let video: GuideModel
    let sync: GuideSyncController
    let presenter: GuideIosPresenter

    @State private var selected: GuideKind = .walkthrough
    @State private var addressKind: GuideKind = .walkthrough
    @State private var editingAddress = false
    @State private var showingSync = false
    @Environment(\.horizontalSizeClass) private var horizontalSizeClass
    @Environment(\.scenePhase) private var scenePhase

    public init(walkthrough: GuideModel, video: GuideModel, sync: GuideSyncController, presenter: GuideIosPresenter) {
        self.walkthrough = walkthrough
        self.video = video
        self.sync = sync
        self.presenter = presenter
    }

    /// Either guide is asked for: the panel is shown rather than the Guide button
    private var anyWanted: Bool { walkthrough.isWanted || video.isWanted }

    public var body: some View {
        Group {
            if anyWanted {
                panel
            } else {
                pill
            }
        }
        // The hosted view is only as big as the Guide button until a guide opens, so the game keeps every touch
        .onChange(of: anyWanted) { _, wanted in presenter.setExpanded(wanted) }
        .onChange(of: scenePhase) { _, phase in
            if phase == .active { sync.refresh() }
        }
        .sheet(isPresented: $editingAddress) {
            GuideIosAddressSheet(guide: addressKind == .video ? video : walkthrough)
        }
        .sheet(isPresented: $showingSync) {
            GuideSyncSheet(sync: sync)
        }
    }

    private var pill: some View {
        Button {
            selected = .walkthrough
            walkthrough.show()
        } label: {
            Label("Guide", systemImage: "book")
                .font(.subheadline.weight(.semibold))
                .padding(.horizontal, 12)
                .padding(.vertical, 8)
                .background(.regularMaterial, in: Capsule())
        }
        .buttonStyle(.plain)
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    private var panel: some View {
        let layout = GuideLayoutPlanner.plan(isRegularWidth: horizontalSizeClass == .regular,
                                             walkthroughShown: walkthrough.isWanted,
                                             videoShown: video.isWanted,
                                             selected: selected)
        return VStack(spacing: 0) {
            header(layout)
            Divider()
            content(layout)
        }
        .background(Color(.systemBackground))
        .ignoresSafeArea()
    }

    private func header(_ layout: GuideLayout) -> some View {
        HStack(spacing: 12) {
            Button { close() } label: { Label("Close the guide", systemImage: "xmark") }
                .labelStyle(.iconOnly)
                .help("Close the guide")
            if layout == .sideBySide {
                Text("Guide and video guide").font(.headline)
            } else {
                Picker("Guide", selection: Binding(get: { selected }, set: { select($0) })) {
                    Label("Guide", systemImage: "book").tag(GuideKind.walkthrough)
                    Label("Video guide", systemImage: "play.rectangle").tag(GuideKind.video)
                }
                .pickerStyle(.segmented)
                .frame(maxWidth: 320)
            }
            Spacer()
            Button { showingSync = true } label: {
                Label(sync.isEnabled ? "Sync on" : "Sync off",
                      systemImage: sync.isEnabled ? "checkmark.icloud" : "icloud")
            }
            .labelStyle(.iconOnly)
            .foregroundStyle(sync.isEnabled ? Color.accentColor : Color.primary)
            .help("Share the guide's place between devices")
        }
        .font(.title3)
        .padding(.horizontal, 14)
        .padding(.vertical, 8)
    }

    @ViewBuilder
    private func content(_ layout: GuideLayout) -> some View {
        switch layout {
        case .none:
            Color.clear
        case .single(let kind):
            pane(kind)
        case .sideBySide:
            HStack(spacing: 0) {
                pane(.walkthrough)
                Divider()
                pane(.video)
            }
        }
    }

    private func pane(_ kind: GuideKind) -> some View {
        GuideIosPane(guide: kind == .video ? video : walkthrough) {
            addressKind = kind
            editingAddress = true
        }
        .id(kind)
    }

    /// Switches the panel to one guide: the other is hidden, this one shown
    private func select(_ kind: GuideKind) {
        selected = kind
        switch kind {
        case .walkthrough:
            if video.isWanted { video.hide() }
            if !walkthrough.isWanted { walkthrough.show() }
        case .video:
            if walkthrough.isWanted { walkthrough.hide() }
            if !video.isWanted { video.show() }
        }
    }

    private func close() {
        if walkthrough.isWanted { walkthrough.hide() }
        if video.isWanted { video.hide() }
    }
}

/// One guide inside the iOS panel: the browser with its controls. The video fills its pane with only its
/// controls floating over the corner, as on Vision Pro.
@available(iOS 17.0, *)
private struct GuideIosPane: View {
    let guide: GuideModel
    let onAddress: () -> Void

    var body: some View {
        Group {
            if guide.kind == .video {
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
                        Button("Address", systemImage: "link") { onAddress() }
                            .help("Open a web address of your own")
                    }
                    .labelStyle(.iconOnly)
                    .padding(8)
                    .background(.regularMaterial, in: Capsule())
                    .padding(10)
                }
            } else {
                VStack(spacing: 0) {
                    bar
                    browser
                }
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .onAppear { guide.appeared() }
        .onDisappear { guide.disappeared() }
    }

    private var browser: some View {
        ZStack {
            GuideIosBrowser(webView: guide.webView)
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
        HStack(spacing: 10) {
            Button("Back", systemImage: "chevron.backward") { guide.goBack() }
                .disabled(!guide.canGoBack)
            Button("Forward", systemImage: "chevron.forward") { guide.goForward() }
                .disabled(!guide.canGoForward)
            Menu("Chapters", systemImage: "list.bullet") {
                ForEach(GuidePage.menu(masterQuest: guide.isMasterQuest)) { page in
                    Button(page.label) { guide.open(page) }
                }
            }
            Button("Address", systemImage: "link") { onAddress() }
                .help("Open a web address of your own")
            ProgressView().opacity(guide.isLoading ? 1 : 0)
            Spacer()
            Button("Where I am", systemImage: guide.follower.isFollowing ? "location.fill" : "location") {
                guide.goHere()
            }
            .disabled(guide.follower.here == nil)
            .help("Open the page for where you are, and follow you from there")
        }
        .labelStyle(.iconOnly)
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
    }
}

/// Where the reader types an address of their own for the guide to open
@available(iOS 17.0, *)
private struct GuideIosAddressSheet: View {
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
        .onAppear { text = guide.webView.url?.absoluteString ?? guide.kind.firstPage.absoluteString }
    }

    private func open() {
        guard guide.openAddress(text) else { refused = true; return }
        dismiss()
    }
}

@available(iOS 17.0, *)
private struct GuideIosBrowser: UIViewRepresentable {
    let webView: WKWebView
    func makeUIView(context: Context) -> WKWebView { webView }
    func updateUIView(_ view: WKWebView, context: Context) {}
}
#endif

#if os(visionOS)
import GameController
import Observation
import SwiftUI
import WebKit
#if canImport(GuideCore)
import GuideCore
#endif

/// A guide's browser and whether it is showing. The browser stays alive while the panel is hidden, so it comes
/// back on the same line of the same page. There are two: the written walkthrough, which follows the game, and
/// the video guide, which shows whatever address the reader set.
@MainActor @Observable
public final class GuideModel: NSObject {
    public let kind: GuideKind

    public private(set) var isShown = false
    public private(set) var isMasterQuest = false
    public private(set) var follower = GuideFollower()
    public private(set) var isLoading = false
    public private(set) var canGoBack = false
    public private(set) var canGoForward = false
    public private(set) var problem: String?

    /// Asks the app to open or close the panel; set by `guidePanelHost`
    @ObservationIgnored var setWindow: ((Bool) -> Void)?
    @ObservationIgnored private let readGame: @MainActor () -> GameProgress?
    @ObservationIgnored private var ticker: Task<Void, Never>?
    @ObservationIgnored private var hold = HoldDetector()
    @ObservationIgnored private var observations: [NSKeyValueObservation] = []
    @ObservationIgnored private var restoreScroll: Double?
    @ObservationIgnored private var requested: URL?
    @ObservationIgnored private var anchor = WindowAnchor()
    @ObservationIgnored private var latestWindowPoint: WindowAnchor.Point?
    @ObservationIgnored private var replaceTask: Task<Void, Never>?
    @ObservationIgnored private var wantsShown = false
    @ObservationIgnored private var closingToMove = false
    @ObservationIgnored private var lastReplace: TimeInterval = 0
    @ObservationIgnored private var isActive = true
    @ObservationIgnored private var activeSince: TimeInterval = 0
    /// The written guide's page for where the player is now
    @ObservationIgnored private var herePage: GuidePage?

    @ObservationIgnored let webView: WKWebView

    /// - Parameters:
    ///   - kind: the written walkthrough or the video guide
    ///   - readGame: where the player is; nil when no game is being played
    public init(kind: GuideKind = .walkthrough, readGame: @escaping @MainActor () -> GameProgress? = { nil }) {
        self.kind = kind
        self.readGame = readGame
        let configuration = WKWebViewConfiguration()
        configuration.allowsInlineMediaPlayback = true
        // The walkthrough makes no sound over the game; the video guide is for watching
        configuration.mediaTypesRequiringUserActionForPlayback = kind == .video ? [] : .all
        webView = WKWebView(frame: .zero, configuration: configuration)
        super.init()
        webView.navigationDelegate = self
        webView.uiDelegate = self
        webView.allowsBackForwardNavigationGestures = true
        observations = [
            webView.observe(\.isLoading) { [weak self] _, _ in Task { @MainActor in self?.refresh() } },
            webView.observe(\.canGoBack) { [weak self] _, _ in Task { @MainActor in self?.refresh() } },
            webView.observe(\.canGoForward) { [weak self] _, _ in Task { @MainActor in self?.refresh() } },
        ]
    }

    private func refresh() {
        isLoading = webView.isLoading
        canGoBack = webView.canGoBack
        canGoForward = webView.canGoForward
    }

    // MARK: Showing

    public func toggle() { wantsShown ? hide() : show() }

    public func show() {
        wantsShown = true
        setWindow?(true)
    }

    public func hide() {
        wantsShown = false
        rememberPlace()
        setWindow?(false)
    }

    /// The game window's place in the room, as the system reports it. Once it settles, the panel is put beside it
    /// again, so it stays on the window's right when the window is moved. Ignored while the app is in the background.
    func gameWindowMoved(to point: WindowAnchor.Point) {
        latestWindowPoint = point
        guard anchor.placedAt != nil else { return anchor.place(at: point) }
        guard isActive else { return }
        replaceTask?.cancel()
        replaceTask = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(350)) // the window is still being dragged
            guard !Task.isCancelled, let self else { return }
            self.replace(force: false)
        }
    }

    /// The app went to another app, or came back. Coming back puts the panel beside the game window once more,
    /// so the guide never stays where the system left it, in front of the game.
    func appActiveChanged(_ active: Bool) {
        isActive = active
        replaceTask?.cancel()
        guard active else { return }
        activeSince = ProcessInfo.processInfo.systemUptime
        replaceTask = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(1200)) // let the system settle the app's windows first
            guard !Task.isCancelled, let self else { return }
            self.replace(force: true)
        }
    }

    /// Closes and reopens the panel, which places it to the game window's right again. Only while the app is in
    /// front, and not right after a placing that itself nudged the window.
    private func replace(force: Bool) {
        let now = ProcessInfo.processInfo.systemUptime
        let moved = latestWindowPoint.map { point in
            let needs = anchor.needsPlacing(at: point)
            anchor.place(at: point)
            return needs
        } ?? false
        guard force || moved, isActive, now - activeSince >= 1, wantsShown, isShown, now - lastReplace > 2 else { return }
        lastReplace = now
        closingToMove = true
        setWindow?(false)
        // Not replaceTask: another move would cancel it, and the panel would stay closed
        Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(150)) // let the old window go before the new one opens
            guard let self else { return }
            if self.wantsShown { self.setWindow?(true) } else { self.isShown = false; self.pauseVideo() } // hidden meanwhile
        }
    }

    func appeared() {
        wantsShown = true
        isShown = true
        if let point = latestWindowPoint { anchor.place(at: point) }
        look()
        guard webView.url == nil, requested == nil else { return }
        // follower.here is a page of the written guide, so never the video's address
        if kind.followsGame, let here = follower.here {
            restoreScroll = here.absoluteString == UserDefaults.standard.string(forKey: kind.pageKey)
                ? UserDefaults.standard.double(forKey: kind.scrollKey) : nil
            load(here)
        } else if let saved = UserDefaults.standard.string(forKey: kind.pageKey).flatMap(URL.init(string:)) {
            restoreScroll = UserDefaults.standard.double(forKey: kind.scrollKey)
            load(saved)
        } else {
            load(kind.firstPage)
        }
    }

    func disappeared() {
        rememberPlace()
        // Closed only to open again beside the game window
        if closingToMove { closingToMove = false; return }
        pauseVideo() // a hidden panel makes no sound
        isShown = false
        wantsShown = false // also when closed with the system's own button
    }

    /// True when the video guide is showing the chaptered full-game walkthrough
    public var hasChapters: Bool { kind == .video && VideoGuide.isChaptered(webView.url) }

    /// Watches the game and the gamepad for as long as the app runs. Both guides follow the game: the written
    /// one to its page, the video to its chapter. Only the written guide answers the gamepad hold.
    func start() {
        guard ticker == nil else { return }
        ticker = Task { [weak self] in
            var tick = 0
            while !Task.isCancelled {
                guard let self else { return }
                if tick % 10 == 0 { self.look() }
                if self.kind.followsGame { self.watchPad() }
                tick += 1
                try? await Task.sleep(for: .milliseconds(100))
            }
        }
    }

    /// Hold Create / Share / View on the gamepad to show or hide the guide
    private func watchPad() {
        let pressed = GCController.controllers().contains { $0.extendedGamepad?.buttonOptions?.isPressed == true }
        if hold.update(pressed: pressed, at: ProcessInfo.processInfo.systemUptime) { toggle() }
    }

    private func look() {
        guard let game = readGame() else { return }
        if isMasterQuest != game.isMasterQuest { isMasterQuest = game.isMasterQuest }
        herePage = GuidePage.current(for: game)
        var next = follower
        let moved = next.update(game) != nil
        if next != follower { follower = next }
        guard moved else { return }
        switch kind {
        case .walkthrough:
            // Hidden and never opened, it loads nothing: opening it does (appeared)
            if let url = follower.here, isShown || webView.url != nil { load(url) }
        case .video:
            // The video keeps its own address; the chapter for the player's page is where it goes
            seekHere()
        }
    }

    /// Jumps to a chapter the reader picked, and stops following the game
    func open(_ chapter: VideoChapter) {
        follower.readerWentElsewhere()
        seek(to: chapter.start)
    }

    /// Jumps the video to a time, in seconds from its start. It does not start playing by itself.
    private func seek(to seconds: Int) {
        webView.evaluateJavaScript("(function () { var v = document.querySelector('video'); if (v) v.currentTime = \(seconds); })()")
    }

    /// Jumps the video guide to the chapter for where the player is
    private func seekHere() {
        // The times belong to this one video, not to an address the reader set
        guard hasChapters, follower.isFollowing, let page = herePage, let chapter = VideoGuide.chapter(for: page) else { return }
        seek(to: chapter.start)
    }

    // MARK: Pages

    public func open(_ page: GuidePage) {
        if kind == .video {
            follower.resume()
            herePage = page
            seekHere()
            return
        }
        let url = page.url(masterQuest: isMasterQuest)
        if url == follower.here { return goHere() }
        follower.readerWentElsewhere()
        load(url)
    }

    public func goHere() {
        if kind == .video {
            follower.resume()
            seekHere()
            return
        }
        if let url = follower.resume() { load(url) }
    }

    /// Opens an address the reader typed. False when it isn't a web address. The guide stops following the game.
    @discardableResult
    public func openAddress(_ text: String) -> Bool {
        guard let url = GuideAddress.url(from: text) else { return false }
        follower.readerWentElsewhere()
        load(url)
        return true
    }

    func goBack() { follower.readerWentElsewhere(); webView.goBack() }
    func goForward() { follower.readerWentElsewhere(); webView.goForward() }

    func reload() {
        if problem != nil, let requested { load(requested) } else { webView.reload() }
    }

    private func load(_ url: URL) {
        guard webView.url != url || problem != nil else { return }
        rememberPlace()
        problem = nil
        requested = url
        var request = URLRequest(url: url)
        // YouTube refuses its embed in WKWebView ("Error 153/152: Video player configuration
        // error") unless the request carries a Referer from a third-party site: none gave 153,
        // youtube.com itself gave 152.
        if let host = url.host, host.contains("youtube.com") || host.contains("youtu.be") {
            request.setValue("https://www.zeldadungeon.net/", forHTTPHeaderField: "Referer")
        }
        webView.load(request)
    }

    private func rememberPlace() {
        guard let url = webView.url else { return }
        webView.evaluateJavaScript("window.scrollY") { [kind] value, _ in
            guard let y = value as? Double else { return }
            UserDefaults.standard.set(url.absoluteString, forKey: kind.pageKey)
            UserDefaults.standard.set(y, forKey: kind.scrollKey)
        }
    }

    private func pauseVideo() {
        guard kind == .video else { return }
        webView.evaluateJavaScript("document.querySelectorAll('video').forEach(v => v.pause())")
    }
}

extension GuideModel: WKNavigationDelegate, WKUIDelegate {
    public func webView(_ webView: WKWebView, decidePolicyFor action: WKNavigationAction,
                        decisionHandler: @escaping @MainActor (WKNavigationActionPolicy) -> Void) {
        if action.navigationType == .linkActivated { follower.readerWentElsewhere() }
        decisionHandler(.allow)
    }

    public func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
        problem = nil
        if let y = restoreScroll { webView.evaluateJavaScript("window.scrollTo(0, \(y))") }
        restoreScroll = nil
        // A video opened on the chaptered walkthrough starts at the chapter for where the player is
        if kind == .video { seekHere() }
    }

    public func webView(_ webView: WKWebView, didFail navigation: WKNavigation!, withError error: Error) {
        report(error)
    }

    public func webView(_ webView: WKWebView, didFailProvisionalNavigation navigation: WKNavigation!,
                        withError error: Error) {
        report(error)
    }

    private func report(_ error: Error) {
        // Cancelled only means another page was asked for first
        if (error as NSError).code != NSURLErrorCancelled { problem = error.localizedDescription }
    }

    public func webViewWebContentProcessDidTerminate(_ webView: WKWebView) { webView.reload() }

    /// Links that want a new tab open here instead
    public func webView(_ webView: WKWebView, createWebViewWith configuration: WKWebViewConfiguration,
                        for action: WKNavigationAction, windowFeatures: WKWindowFeatures) -> WKWebView? {
        if action.navigationType == .linkActivated, let url = action.request.url {
            follower.readerWentElsewhere()
            load(url)
        }
        return nil
    }
}
#endif

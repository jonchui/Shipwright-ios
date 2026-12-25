#if os(visionOS) || os(iOS)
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
@available(iOS 17.0, *)
@MainActor @Observable
public final class GuideModel: NSObject {
    public let kind: GuideKind

    public private(set) var isShown = false
    /// True from the moment the reader asks for the guide until they hide it. On visionOS a window opens in
    /// between (`isShown`); on iPhone and iPad the panel is part of the same view, so it is laid out on this.
    public var isWanted: Bool { wantsShown }
    public private(set) var isMasterQuest = false
    public private(set) var follower = GuideFollower()
    public private(set) var isLoading = false
    public private(set) var canGoBack = false
    public private(set) var canGoForward = false
    public private(set) var problem: String?

    /// Asks the app to open or close the panel; set by `guidePanelHost`
    @ObservationIgnored var setWindow: ((Bool) -> Void)?
    /// The controller sharing this guide's place with other devices, when sharing is set up; weak because it
    /// already holds this model
    @ObservationIgnored public weak var sync: GuideSyncController?
    @ObservationIgnored private let readGame: @MainActor () -> GameProgress?
    @ObservationIgnored private var ticker: Task<Void, Never>?
    @ObservationIgnored private var hold = HoldDetector()
    @ObservationIgnored private var observations: [NSKeyValueObservation] = []
    @ObservationIgnored private var restoreScroll: Double?
    @ObservationIgnored private var requested: URL?
    @ObservationIgnored private var anchor = WindowAnchor()
    @ObservationIgnored private var latestWindowPoint: WindowAnchor.Point?
    @ObservationIgnored private var replaceTask: Task<Void, Never>?
    private var wantsShown = false
    @ObservationIgnored private var closingToMove = false
    @ObservationIgnored private var lastReplace: TimeInterval = 0
    @ObservationIgnored private var isActive = true
    @ObservationIgnored private var activeSince: TimeInterval = 0
    /// The written guide's page for where the player is now
    @ObservationIgnored private var herePage: GuidePage?
    /// Whether the player is adult where they are now, to pick between chapters that have two
    @ObservationIgnored private var hereAdult = false

    @ObservationIgnored let webView: WKWebView

    /// - Parameters:
    ///   - kind: the written walkthrough or the video guide
    ///   - readGame: where the player is; nil reads the game the app is running
    public init(kind: GuideKind = .walkthrough, readGame: (@MainActor () -> GameProgress?)? = nil) {
        self.kind = kind
        self.readGame = readGame ?? Self.readEngineGame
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

    /// Where the player is, read from the engine. Both guides follow the game, so a guide made without
    /// a reader of its own (the video guide) reads the game directly; nil when no game is being played.
    private static func readEngineGame() -> GameProgress? {
        var state = GuideState()
        guard GuideState_Read(&state) != 0 else { return nil }
        return GameProgress(scene: Int(state.scene), isAdult: state.isAdult != 0,
                            isMasterQuest: state.isMasterQuest != 0,
                            quest: .init(rawValue: state.questItems), hasIronBoots: state.hasIronBoots != 0,
                            hasLens: state.hasLens != 0)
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
        reopen(attempt: 1) // a request the system ignores is tried again
    }

    public func hide() {
        wantsShown = false
        rememberPlace()
        rememberVideoTime()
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
            self.replace()
        }
    }

    /// The app went to another app, or came back, or the game window was closed and opened again. Coming back
    /// does not close the panel: the system keeps it beside the game window. Only a panel the system dropped
    /// while the app was away is opened again.
    func appActiveChanged(_ active: Bool) {
        isActive = active
        replaceTask?.cancel()
        guard active else { return }
        activeSince = ProcessInfo.processInfo.systemUptime
        replaceTask = Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(1200)) // let the system settle the app's windows first
            guard !Task.isCancelled, let self else { return }
            if self.wantsShown, !self.isShown { self.reopen(attempt: 1) }
        }
    }

    /// Closes and reopens the panel, which places it beside the game window again. Only while the app is in
    /// front, and not right after a placing that itself nudged the window.
    private func replace() {
        let now = ProcessInfo.processInfo.systemUptime
        let moved = latestWindowPoint.map { point in
            let needs = anchor.needsPlacing(at: point)
            anchor.place(at: point)
            return needs
        } ?? false
        guard moved, isActive, now - activeSince >= 1, wantsShown, isShown, now - lastReplace > 2 else { return }
        lastReplace = now
        closingToMove = true
        isShown = false
        setWindow?(false)
        reopen()
    }

    /// Opens the panel again after a close, retrying while the system is still settling: a window request
    /// made too soon after a scene change is ignored, which left the panel gone while its button still said
    /// "Hide guide". Attempt 0 is the quick reopen after a move; later attempts are the retries.
    private func reopen(attempt: Int = 0) {
        Task { [weak self] in
            try? await Task.sleep(for: .milliseconds(attempt == 0 ? 150 : 1000))
            guard let self else { return }
            guard self.wantsShown else { self.isShown = false; self.pauseVideo(); return } // hidden meanwhile
            if !self.isShown { self.setWindow?(true) }
            guard !self.isShown, attempt < 4 else { return }
            self.reopen(attempt: attempt + 1)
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
        rememberVideoTime()
        // Closed only to open again beside the game window. replace() has marked it closed already, and the new
        // panel may have appeared by now, so isShown is left alone
        if closingToMove { closingToMove = false; return }
        isShown = false
        pauseVideo() // a hidden panel makes no sound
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
                if self.kind == .video, tick % 20 == 0, self.isShown { self.rememberVideoTime() }
                // Hidden while still loading, the video would start by itself later, with sound
                if self.kind == .video, tick % 10 == 0, !self.wantsShown, self.webView.url != nil { self.pauseVideo() }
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
        // No game being played: nothing is choosing the video's chapter
        guard let game = readGame() else { herePage = nil; return }
        if isMasterQuest != game.isMasterQuest { isMasterQuest = game.isMasterQuest }
        herePage = GuidePage.current(for: game)
        hereAdult = game.isAdult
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
    func seek(to seconds: Int) {
        // The embed's player appears some time after the page finishes loading (the simulator takes
        // about 15 s), and only then loads the video; a time set before its metadata is in is lost,
        // and the player can reset it once more as it starts. So keep checking for up to two minutes:
        // set the time whenever it is behind the target, and stop once it has held near it for 2 s.
        // A newer seek replaces the one still running, so two never fight over the player.
        let script = """
        (function () {
          if (window.guideSeek) clearInterval(window.guideSeek);
          var t = \(seconds);
          var settled = 0;
          var tries = 0;
          function stop() {
            clearInterval(window.guideSeek);
            window.guideSeek = 0;
          }
          window.guideSeek = setInterval(function () {
            var v = document.querySelector('video');
            if (v && v.readyState >= 1) {
              var ahead = v.currentTime - t;
              if (ahead < -2 || ahead > 30) {
                v.currentTime = t;
                settled = 0;
              } else {
                settled += 1;
                if (settled >= 8) { stop(); return; }
              }
            }
            if (++tries > 480) stop();
          }, 250);
        })()
        """
        webView.evaluateJavaScript(script)
    }

    /// Saves where the video is, so the next opening picks it up there
    private func rememberVideoTime() {
        guard kind == .video, hasChapters else { return }
        webView.evaluateJavaScript("(function () { var v = document.querySelector('video'); return v ? v.currentTime : null; })()") { [kind] value, _ in
            guard let time = value as? Double, time >= 1 else { return }
            UserDefaults.standard.set(Int(time), forKey: kind.timeKey)
        }
    }

    /// Puts the video back where it was left, when the game isn't the one choosing the chapter
    private func resumeVideoTime() {
        guard hasChapters else { return }
        let time = UserDefaults.standard.integer(forKey: kind.timeKey)
        guard time > 0 else { return }
        seek(to: time)
    }

    /// Jumps the video guide to the chapter for where the player is
    private func seekHere() {
        // The times belong to this one video, not to an address the reader set
        guard hasChapters, follower.isFollowing, let page = herePage, let chapter = VideoGuide.chapter(for: page, adult: hereAdult) else { return }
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

    /// Where the video was left, in seconds; 0 when the game is choosing the chapter or nothing was saved
    private func videoResumeTime() -> Int {
        let gameChooses = follower.isFollowing && herePage.flatMap { VideoGuide.chapter(for: $0, adult: hereAdult) } != nil
        guard !gameChooses else { return 0 }
        return max(0, UserDefaults.standard.integer(forKey: kind.timeKey))
    }

    private func load(_ url: URL) {
        // The video guide plays on its own; the embed stays on its poster without autoplay. When the
        // game isn't choosing the chapter, the address starts where the video was left, so the
        // player begins there itself instead of waiting for a script after it appears.
        let target = kind == .video ? VideoGuide.autoplaying(url, from: videoResumeTime()) : url
        guard webView.url != target || problem != nil else { return }
        rememberPlace()
        problem = nil
        requested = target
        var request = URLRequest(url: target)
        // YouTube refuses its embed in WKWebView ("Error 153/152: Video player configuration
        // error") unless the request carries a Referer from a third-party site: none gave 153,
        // youtube.com itself gave 152.
        if let host = target.host, host.contains("youtube.com") || host.contains("youtu.be") {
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

    // MARK: Sharing the place between devices

    /// Where the guide is right now, for sharing with another device: the written guide's page and scroll, or
    /// the video's page and playback time. Nil fields when nothing is loaded yet.
    func snapshot() async -> GuidePosition {
        guard let url = webView.url else { return GuidePosition() }
        switch kind {
        case .walkthrough:
            let scroll = await javaScriptNumber("window.scrollY") ?? 0
            return GuidePosition(page: url.absoluteString, scroll: scroll, time: 0)
        case .video:
            let script = "(function () { var v = document.querySelector('video'); return v ? v.currentTime : null; })()"
            let time = await javaScriptNumber(script) ?? 0
            return GuidePosition(page: url.absoluteString, scroll: 0, time: Int(time))
        }
    }

    /// Puts the guide where another device left it: opens its page and scrolls or seeks to its place. The
    /// guide stops following the game, because the other device is now the one choosing.
    func apply(_ position: GuidePosition) {
        guard let page = position.page, let url = URL(string: page) else { return }
        follower.readerWentElsewhere()
        switch kind {
        case .walkthrough:
            if GuideSyncRule.samePage(url.absoluteString, webView.url?.absoluteString), !webView.isLoading {
                webView.evaluateJavaScript("window.scrollTo(0, \(position.scroll))")
            } else {
                restoreScroll = position.scroll
                load(url)
            }
        case .video:
            UserDefaults.standard.set(position.time, forKey: kind.timeKey)
            if GuideSyncRule.samePage(url.absoluteString, webView.url?.absoluteString), !webView.isLoading {
                seek(to: position.time)
            } else {
                load(url)
            }
        }
    }

    /// Runs a script in the page and reads back a number; nil when the page has none (no video yet, no page yet)
    private func javaScriptNumber(_ script: String) async -> Double? {
        await withCheckedContinuation { continuation in
            webView.evaluateJavaScript(script) { value, _ in
                if let number = value as? NSNumber {
                    continuation.resume(returning: number.doubleValue)
                } else {
                    continuation.resume(returning: nil)
                }
            }
        }
    }

    private func pauseVideo() {
        guard kind == .video else { return }
        webView.evaluateJavaScript("document.querySelectorAll('video').forEach(v => v.pause())")
    }
}

@available(iOS 17.0, *)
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
        // A video opened on the chaptered walkthrough starts at the chapter for where the player is;
        // otherwise it goes back to where it was left
        if kind == .video {
            if follower.isFollowing, let page = herePage, VideoGuide.chapter(for: page, adult: hereAdult) != nil {
                seekHere()
            } else {
                resumeVideoTime()
            }
        }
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

// swift-tools-version: 6.0
import PackageDescription

// GuideCore is plain Foundation, so its tests run on any machine. GuidePanel is the visionOS interface.
let package = Package(
    name: "GuidePanel",
    platforms: [.visionOS(.v2), .macOS(.v14)],
    products: [.library(name: "GuidePanel", targets: ["GuideCore", "GuidePanel"])],
    targets: [
        .target(name: "GuideCore"),
        .target(name: "GuidePanel", dependencies: ["GuideCore"]),
        .testTarget(name: "GuideCoreTests", dependencies: ["GuideCore"]),
    ],
    swiftLanguageModes: [.v5]
)

#!/bin/bash
# Runs the guide panel's table tests (GuideCore: pages, chapters, following, the shared place between devices).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
swift test --package-path "$ROOT/app/ios/guide-panel" "$@"

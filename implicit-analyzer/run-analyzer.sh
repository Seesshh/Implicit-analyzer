#!/usr/bin/env bash
# run-analyzer.sh
#
# Convenience wrapper around ./build/implicit-analyzer that injects the
# macOS SDK paths Homebrew's clang needs to find <stdio.h>, <cstdlib>, etc.
# Without this, parsing user code fails with "no such file or directory"
# errors on system headers.
#
# Usage:  ./run-analyzer.sh <source-file> [analyzer flags]
#
# The script:
#   1. Locates the analyzer binary in ./build/.
#   2. Detects whether we're on macOS and, if so, adds:
#        -isysroot <SDK>
#        -resource-dir <homebrew clang resource dir>
#        the appropriate C++ standard library include paths
#   3. Forwards everything to the analyzer.

set -e

# ---------------------------------------------------------------------------
# Find the analyzer binary.
# ---------------------------------------------------------------------------
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ANALYZER="$SCRIPT_DIR/build/implicit-analyzer"

if [[ ! -x "$ANALYZER" ]]; then
    echo "error: analyzer binary not found at $ANALYZER" >&2
    echo "       run: cmake --build build -j" >&2
    exit 1
fi

if [[ $# -lt 1 ]]; then
    echo "Usage: $0 <source-file> [extra analyzer flags]" >&2
    echo "Example: $0 examples/dangerous.cpp" >&2
    exit 1
fi

SRC="$1"
shift

# ---------------------------------------------------------------------------
# Build the compile-flag list.
#
# Everything after `--` is forwarded to clang verbatim.  On macOS we need to
# point clang at the right SDK and resource directory.
# ---------------------------------------------------------------------------
EXTRA_FLAGS=(-std=c++17)

if [[ "$(uname -s)" == "Darwin" ]]; then
    SDK_PATH="$(xcrun --show-sdk-path 2>/dev/null || true)"
    if [[ -n "$SDK_PATH" ]]; then
        EXTRA_FLAGS+=(-isysroot "$SDK_PATH")
    fi

    # Find Homebrew clang's resource dir so __stddef_max_align_t.h etc. resolve.
    if command -v clang >/dev/null 2>&1; then
        RESOURCE_DIR="$(clang -print-resource-dir 2>/dev/null || true)"
        if [[ -n "$RESOURCE_DIR" ]]; then
            EXTRA_FLAGS+=(-resource-dir "$RESOURCE_DIR")
        fi
    fi
fi

# ---------------------------------------------------------------------------
# Run.
# ---------------------------------------------------------------------------
exec "$ANALYZER" "$SRC" "$@" -- "${EXTRA_FLAGS[@]}"

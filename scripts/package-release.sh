#!/bin/sh
# Build a hardened native release binary for a Hemora entry point.
#
# Blood AOT-compiles every build to native machine code through LLVM, and its release
# mode already strips symbols. This script pins release + -O3 + full LTO, strips the
# result again, and fails if any symbol table or debug section survives.
#
# Usage: scripts/package-release.sh <entry> [output]
#   scripts/package-release.sh hemora.editorapp.main out/release/hemora_editor
#   scripts/package-release.sh hemora.demo.main out/release/hemora_demo
set -eu

if [ "$#" -lt 1 ]; then
    echo "usage: scripts/package-release.sh <entry> [output]" >&2
    echo "  e.g. scripts/package-release.sh hemora.editorapp.main out/release/hemora_editor" >&2
    exit 2
fi

ENTRY="$1"
OUT="${2:-out/release/$(printf '%s' "$ENTRY" | tr '.' '_')}"

BLOOD="${BLOOD:-}"
if [ -z "$BLOOD" ]; then
    BLOOD="$(command -v blood || true)"
fi
if [ -z "$BLOOD" ] && [ -x "$HOME/.blood/bin/blood" ]; then
    BLOOD="$HOME/.blood/bin/blood"
fi
if [ -z "$BLOOD" ]; then
    echo "package-release: blood not found (set BLOOD=/path/to/blood)" >&2
    exit 1
fi

mkdir -p "$(dirname "$OUT")"
"$BLOOD" build "$ENTRY" --release --opt 3 --lto full -o "$OUT"

if command -v strip >/dev/null 2>&1; then
    strip --strip-all "$OUT" 2>/dev/null || true
fi

if command -v readelf >/dev/null 2>&1; then
    if readelf -S "$OUT" | grep -Eq '\.(symtab|debug_)'; then
        echo "package-release: FAILED: $OUT still has a symbol table or debug sections" >&2
        exit 1
    fi
fi
if command -v nm >/dev/null 2>&1; then
    if nm "$OUT" 2>/dev/null | grep -q .; then
        echo "package-release: FAILED: $OUT has a symbol table" >&2
        exit 1
    fi
fi

SIZE="$(wc -c < "$OUT" | tr -d ' ')"
HASH="$(sha256sum "$OUT" | cut -d' ' -f1)"
echo "package-release: $OUT"
echo "  size:   $SIZE bytes"
echo "  sha256: $HASH"
echo "  native AOT machine code, no symbol table or debug sections"
echo "  note: string literals, asset paths, and panic locations remain readable;"
echo "        native code raises the reverse-engineering bar but is not anti-tamper protection"

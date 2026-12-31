#!/usr/bin/env bash
# Reproducible benchmark for the Hemora cross-platform build system.
# Usage: scripts/bench-build.sh [path-to-hemora_cli]
# Creates a disposable project under out/bench_project and measures clean,
# incremental, asset-parallel, and packaging builds. Prints a Markdown table.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
CLI="${1:-$ROOT/out/hemora_cli}"
if [ ! -x "$CLI" ]; then
    blood build hemora.cli.main -o out/hemora_cli >/dev/null
    CLI="$ROOT/out/hemora_cli"
fi

PROJ="$ROOT/out/bench_project"
rm -rf "$PROJ"
mkdir -p "$PROJ/assets" "$PROJ/shaders"

cat > "$PROJ/package.blood" <<'PKG'
Package {
    name: "bench_game"
    version: "0.1.0"
    entry: "bench_game.main"
    caps: [.Stdio]
}
PKG
cat > "$PROJ/main.blood" <<'MAIN'
namespace bench_game
pub fn main() needs { std.sys.Stdio } fails { std.sys.IoError } {
    std.sys.Stdio.write_out("bench_game ok\n")?
}
MAIN
cat > "$PROJ/hemora.json" <<'JSON'
{"name":"bench_game","version":"0.1.0","template":"2d","entry":"bench_game.main","graph":"assets/patrol.json","cache_dir":".hemora/bench_game","modules":[]}
JSON
printf '{"entry":0,"nodes":[{"op":{"Move":{"entity":0,"dx":1.0,"dy":0.0}},"next":-1}]}\n' > "$PROJ/assets/patrol.json"
cp shaders/common.wgsl shaders/sprite.wgsl "$PROJ/shaders/"

# Generate one non-trivial 512x512 PNG, then create several distinct textures.
if command -v magick >/dev/null 2>&1; then
    magick -size 512x512 plasma:fractal -depth 8 "PNG32:$PROJ/assets/tex0.png"
else
    cp examples/demo/assets/circle.png "$PROJ/assets/tex0.png"
fi
for i in 1 2 3 4 5 6 7; do cp "$PROJ/assets/tex0.png" "$PROJ/assets/tex$i.png"; done
# Make each texture distinct so content hashes differ.
if command -v magick >/dev/null 2>&1; then
    for i in 1 2 3 4 5 6 7; do
        magick "$PROJ/assets/tex0.png" -modulate "$((100 + i * 5)),100,100" "PNG32:$PROJ/assets/tex$i.png"
    done
fi

CACHE="$PROJ/.hemora/bench_game"
OUT="$PROJ/out/build"
JQ() { python3 -c "import json,sys; d=json.load(sys.stdin); print($1)"; }
now_ms() { date +%s%N | awk '{printf "%d", ($1/1000000)}'; }
rss_kb() {
    local log="$1"
    awk '/Maximum resident set size/ {print $6}' "$log" 2>/dev/null || echo 0
}

echo "## Environment"
echo "- Host: $(uname -sm)"
echo "- CPU: $(grep -m1 'model name' /proc/cpuinfo 2>/dev/null | cut -d: -f2- | xargs || echo unknown)"
echo "- Logical CPUs: $(nproc 2>/dev/null || echo unknown)"
echo "- Memory: $(awk '/MemTotal/ {printf "%.1f GiB", $2/1048576}' /proc/meminfo 2>/dev/null || echo unknown)"
echo "- Blood: $(blood --version 2>/dev/null | head -n1)"
echo "- Clang: $(clang --version 2>/dev/null | head -n1)"
echo "- Node: $(node --version 2>/dev/null || echo unavailable)"
echo

run_build() { # label, extra args...
    local label="$1"; shift
    local t0 t1 total
    t0=$(now_ms)
    "$CLI" build "$PROJ" --target linux-x64 --json "$@" > "/tmp/bench_${label}.json"
    t1=$(now_ms)
    total=$((t1 - t0))
    echo "{\"label\":\"$label\",\"wall_ms\":$total,\"report\":$(cat "/tmp/bench_${label}.json")}"
}

# 1. Clean build with memory measurement.
rm -rf "$CACHE" "$OUT"
/usr/bin/time -v "$CLI" build "$PROJ" --target linux-x64 --json > /tmp/bench_clean.json 2> /tmp/bench_clean.time
CLEAN_RSS=$(rss_kb /tmp/bench_clean.time)
CLEAN_WALL=$(now_ms) # placeholder overwritten below
# Re-time clean build for a comparable wall clock (cache is now warm, so measure clean
# timing from a second clean run; RSS above is from the first clean run).
rm -rf "$CACHE" "$OUT"
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --json > /tmp/bench_clean.json
T1=$(now_ms)
CLEAN_WALL=$((T1 - T0))

# 2. No-op incremental.
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --json > /tmp/bench_noop.json
T1=$(now_ms)
NOOP_WALL=$((T1 - T0))

# 3. Shader change (asset-only recompile, native cache hit).
echo '// benchmark change' >> "$PROJ/shaders/sprite.wgsl"
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --json > /tmp/bench_shader.json
T1=$(now_ms)
SHADER_WALL=$((T1 - T0))

# 4. Source change (native rebuild + package).
echo '// benchmark source change' >> "$PROJ/main.blood"
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --json > /tmp/bench_source.json
T1=$(now_ms)
SOURCE_WALL=$((T1 - T0))

# 5. Parallel asset compile: clear only the asset cache (native stays cached).
ASSET_CACHE="$CACHE/targets/linux-x64/debug/assets"
rm -rf "$ASSET_CACHE"
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --jobs 1 --json > /tmp/bench_jobs1.json
T1=$(now_ms)
JOBS1_WALL=$((T1 - T0))
rm -rf "$ASSET_CACHE"
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --jobs 4 --json > /tmp/bench_jobs4.json
T1=$(now_ms)
JOBS4_WALL=$((T1 - T0))

# 6. Full rebuild (forced, cache entries retained for stats).
T0=$(now_ms)
"$CLI" build "$PROJ" --target linux-x64 --force --json > /tmp/bench_force.json
T1=$(now_ms)
FORCE_WALL=$((T1 - T0))

"$CLI" cache stats --cache-dir "$CACHE" --json > /tmp/bench_stats.json

python3 - "$CLEAN_WALL" "$NOOP_WALL" "$SHADER_WALL" "$SOURCE_WALL" "$JOBS1_WALL" "$JOBS4_WALL" "$FORCE_WALL" "$CLEAN_RSS" <<'PY'
import json, sys
clean_wall, noop_wall, shader_wall, source_wall, jobs1_wall, jobs4_wall, force_wall, clean_rss = map(int, sys.argv[1:9])
def load(name):
    return json.load(open(f'/tmp/bench_{name}.json'))
def phase(d, name):
    for p in d['phases']:
        if p['name'] == name:
            return p['duration_ms']
    return 0
clean = load('clean')
noop = load('noop')
shader = load('shader')
source = load('source')
jobs1 = load('jobs1')
jobs4 = load('jobs4')
force = load('force')
stats = load('stats')
print('| Scenario | Wall ms | Report ms | Assets phase ms | Compile phase ms | Package ms | Native cache | Asset compiled/skipped |')
print('|---|---:|---:|---:|---:|---:|---|---|')
rows = [
    ('Clean build', clean_wall, clean),
    ('Incremental no-op', noop_wall, noop),
    ('Shader change', shader_wall, shader),
    ('Source change', source_wall, source),
    ('Asset rebuild, jobs=1', jobs1_wall, jobs1),
    ('Asset rebuild, jobs=4', jobs4_wall, jobs4),
    ('Forced full rebuild', force_wall, force),
]
for label, wall, d in rows:
    print(f"| {label} | {wall} | {d['duration_ms']} | {phase(d,'assets')} | {phase(d,'compile')} | {phase(d,'package')} | {'hit' if d['native_cache_hit'] else 'miss'} | {d['asset_compiled']}/{d['asset_skipped']} |")
print()
print(f"- Clean build max RSS (KiB): {clean_rss}")
print(f"- Cache stats: builds={stats['builds']} native_entries={stats['native_entries']} asset_entries={stats['asset_entries']} files={stats['files']} bytes={stats['bytes']} hit_rate={stats['hit_rate']:.3f}")
print(f"- Asset parallel speedup (assets phase, jobs=4 vs jobs=1): {phase(jobs1,'assets')} ms -> {phase(jobs4,'assets')} ms")
PY

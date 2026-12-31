# Cross-Platform Build Benchmarks

Measured on the Linux x86_64 orb used for development on 2026-12-31 with
`scripts/bench-build.sh` (single run per scenario; timings are millisecond-resolution
wall clocks plus the orchestrator's own phase timers). Numbers are reported as
observed; they are not extrapolated.

## Environment

- Host: Linux x86_64
- CPU: Intel(R) Xeon(R) Processor @ 2.60GHz (4 logical CPUs)
- Memory: 7.8 GiB
- Blood: 0.0.28 (`#de7e0ab5`, store vintage `#b6a0044a`)
- Clang: Debian clang version 19.1.7 (3+b1)
- Node: v26.15.1
- Disk: local orb filesystem

## Benchmark project

`scripts/bench-build.sh` creates `out/bench_project`:

- one standalone Blood package (`bench_game.main`, caps `[.Stdio]`)
- `assets/patrol.json` (graph JSON)
- 8 distinct 512x512 PNG textures (`tex0.png`..`tex7.png`, generated with
  ImageMagick `plasma:fractal` + modulate when available)
- `shaders/sprite.wgsl` with `#include "common.wgsl"` and `shaders/common.wgsl`
- total asset targets: 10 (1 graph, 1 entry shader, 8 textures)

Sequence:

1. Clean build (cold Blood compiler store, empty project cache/output)
2. Incremental no-op build
3. Shader change (append comment to `sprite.wgsl`)
4. Source change (append comment to `main.blood`)
5. Asset rebuild with `--jobs 1` after clearing only the asset cache (native binary
   remains cached)
6. Asset rebuild with `--jobs 4` after clearing only the asset cache
7. Forced full rebuild (`--force`, cache entries retained for stats)

## Results

| Scenario | Wall ms | Report ms | Assets phase ms | Compile phase ms | Package ms | Native cache | Asset compiled/skipped |
|---|---:|---:|---:|---:|---:|---|---|
| Clean build | 186 | 180 | 17 | 114 | 13 | miss | 10/0 |
| Incremental no-op | 65 | 59 | 6 | 2 | 17 | hit | 0/10 |
| Shader change | 62 | 56 | 5 | 1 | 17 | hit | 1/9 |
| Source change | 110 | 103 | 5 | 45 | 18 | miss | 1/9 |
| Asset rebuild, jobs=1 | 114 | 108 | 52 | 1 | 17 | hit | 10/0 |
| Asset rebuild, jobs=4 | 87 | 79 | 21 | 2 | 19 | hit | 10/0 |
| Forced full rebuild | 94 | 88 | 26 | 11 | 16 | miss | 10/0 |

Additional measurements from the same run:

- Clean build maximum resident set size (`/usr/bin/time -v`, KiB): **117036** (~114 MiB)
- Cache stats after the sequence: `builds=7`, `native_entries=1`, `asset_entries=10`,
  `files=19`, `bytes=8939525`, aggregate `hit_rate=0.416`
- Asset parallel speedup (assets phase, jobs=4 vs jobs=1): **52 ms → 21 ms**
  (about 2.5x on 4 logical CPUs; wall time includes process startup, toolchain
  probing, and packaging)
- Clean build report phases: validate 0 ms, toolchain 34 ms, assets 17 ms,
  compile 114 ms, package 13 ms, done at 180 ms

## Observations

- **No-op incremental builds skip both compilation stages**: assets are reported as
  `0 compiled, 10 skipped`, the native binary is a cache hit, and the only work left
  is fingerprinting, cache validation, and repackaging (~59 ms report time).
- **A shader edit recompiles only the shader**: 1 asset compiled, 9 skipped, native
  cache hit, package rebuilt.
- **A source edit recompiles the native binary** (compile phase 45 ms with a warm
  Blood compiler store; 114 ms on the first cold build) while assets stay cached.
- **Parallel asset sharding helps when the asset cache is cold**: 10 asset targets
  compiled in 52 ms with `--jobs 1` versus 21 ms with `--jobs 4` on 4 logical CPUs.
- **Packaging is deterministic and fast** (~13–19 ms for a small binary + 10 assets):
  uncompressed stored ZIP and deterministic tar writers in Blood, no external `tar`
  or `zip` process.

## Caveats

- Single-run measurements; no statistical repetition or confidence intervals.
- The clean build was the first Blood invocation and included a cold Blood compiler
  store; subsequent compile phases benefit from Blood's own warm store cache, which
  is why the forced rebuild's compile phase is much lower than the clean build's.
  The project cache (`hemora.build`) was genuinely cleared before the clean build and
  before the `--force` run was triggered only by `--force` (all targets recompiled,
  cache retained for stats).
- The benchmark fixture has no FFI/C shim sources; real game projects with wgpu/SDL
  dependencies will have longer native compile times dominated by Blood/LLVM.
- Wall time includes process startup and CLI argument parsing; the report and phase
  times come from the orchestrator's timers.
- The asset pipeline in this repository validates/decodes assets in pure Blood; the
  fixture's 512x512 PNGs are small relative to production game textures.
- The benchmark was not run on Windows, macOS, Android, or other hardware; those
  targets are unverified (see `docs/build-system.md` implementation matrix).

## Reproduce

```sh
blood build hemora.cli.main -o out/hemora_cli
scripts/bench-build.sh
```

The script writes disposable files under `out/bench_project` and temporary JSON
reports under `/tmp/bench_*.json`; it prints the environment block and Markdown table
shown above.

# Hemora Cross-Platform Build System

`hemora.build` turns one game project into target-specific output through one
workflow:

```sh
hemora targets
hemora toolchain check --target linux-x64
hemora build games/mygame --target linux-x64
hemora build games/mygame --target web-wasm
hemora build games/mygame --target web-browser
hemora deploy games/mygame --target linux-x64
hemora clean games/mygame --target linux-x64
hemora cache stats --cache-dir games/mygame/.hemora/mygame
```

The package is implemented in Blood (`pkg/build/`) and depends on
`hemora.core`, `hemora.script`, and `hemora.live`. It needs no GPU and adds no
external build-tool dependency; it invokes `blood` and the host toolchain that Blood
already uses.

## 1. Existing architecture assessment (before this work)

| Area | Existing capability | Gap addressed here |
|---|---|---|
| Language/compiler | Blood 0.0.28 ahead-of-time compilation through LLVM/Clang; `blood build` supports `--target`, `--emit dylib/cdylib/staticlib`, `--release/--dev`, `--opt`, `--lto`, `--wasm-stack-size` | No target registry, toolchain preflight, native build cache, packaging, or deploy workflow in the CLI |
| Packages | Workspace members `pkg/core`, `gpu`, `sdl`, `script`, `components`, `live`, `hotplay`, `native`, `cli`, `mcp`, `editor`, `examples/demo`, `examples/editor` | Added `pkg/build` as a reusable orchestration library |
| CLI | `new`, `build` (asset-only incremental compile), `deps`, `shader`, `state`, `graph`, `check`, `test`, `run`, `editor`, `open`, `install`, `modules`, `doctor`, `mcp`, `info`, `version`, `completions` | Added `targets`, `toolchain check`, target-aware `build`, `deploy`, `clean`, `cache stats/clear` |
| Live pipeline (`hemora.live`) | Dependency graph, WGSL `#include` preprocessing, incremental compiler for graph/shader/texture/mesh, content-addressed artifacts, persistent build cache, background thread compiler, hot reload, runtime snapshots | Reused for the asset phase with per-target/per-profile cache separation; added dependency-stamp awareness to watch fingerprints |
| Assets | PNG→RGBA8, OBJ→mesh, graph JSON→HGR1, WGSL preprocess/validate; runtime glTF 2.0/GLB loader | Kept as the asset pipeline; target-scoped cache and package inclusion; KTX2/audio/mesh optimization documented as future work |
| Platform layer | `hemora.core` pure; `hemora.sdl` window/input/audio FFI; `hemora.gpu` wgpu-native FFI; `hemora.script`/`components` pure | Documented boundaries and gaps; no new platform abstraction pretending to cover missing networking/threads/timers |
| Packaging | `scripts/package-release.sh` builds a hardened single native binary | Added deterministic tar/zip packaging, web bundles with runners, Android staging, package manifests |
| CI/tests | Blood tests for all packages, CLI integration test, `scripts/package-release.sh` | Added `hemora.build` unit tests and CLI integration coverage for targets/toolchain/builds/cache/clean/deploy |
| Editor | Panel editor with live play previews, graph editor, console | Added build UI state/rendering in `hemora.editor` and background/headless build execution in `hemora.editorapp` (target picker, profile toggle, phase progress card) |

The pre-existing build had three technical limitations for cross-platform work:
`hemora build` only compiled assets and did not compile a game binary; there was no
way to inspect target capabilities or validate SDKs before invoking Blood; and
native builds had no content-addressed cache or packaging step.

## 2. Architecture

```
CLI (pkg/cli/buildcmd.blood)
  |  parses flags, resolves hemora.json/package.blood, formats text/json/tsv
  v
BuildOrchestrator (pkg/build/orchestrator.blood)
  |  validate -> toolchain -> assets -> compile -> package -> done
  |
  +--> Target registry      (pkg/build/targets.blood)      target metadata + honest status
  +--> Toolchain manager    (pkg/build/toolchain.blood)    probes + actionable hints
  +--> Dependency graph     (pkg/build/graph.blood)        package closure, source tree, topo/affected
  +--> Asset scheduler      (pkg/build/orchestrator.blood) parallel shards via hemora.live
  +--> Native cache         (pkg/build/cache.blood)        content-addressed artifact cache + stats
  +--> Packager             (pkg/build/packager.blood)     tar/zip/web/Android staging + manifests
  +--> Watch helpers        (pkg/build/watch.blood)        input fingerprint polling
```

### A. Build orchestrator

`run_build(config, control)` runs six phases and records a structured `BuildPhase`
(name, ok, duration_ms, detail, command) for each:

1. **validate** — `BuildConfig.validate`: non-empty root/name/entry, known and
   buildable target, jobs in 1..32.
2. **toolchain** — `detect_toolchain(target)`: required checks must pass; failure
   returns the missing checks plus setup hints and never invokes Blood.
3. **assets** — discovers graph/shader/texture/mesh targets with
   `hemora.live.project_targets` and compiles them with target/profile-scoped caches.
4. **compile** — computes the project source closure, source-tree hash, and cache key;
   restores a cached native binary or invokes `blood build`.
5. **package** — writes the target's package (or staging directory) and manifest.
6. **done** — records aggregate stats and returns the result.

`BuildOrchestrator` wraps the config with a `BuildControl` cancellation flag
(`cancel()` sets it). For callers sharing live state across threads (such as the
editor), `BuildProgress.cancel_requested` and `request_cancel(progress)` provide the
same cooperative flag through the shared progress channel; the orchestrator checks
both. Cancellation is checked before each phase, before and after asset scheduling,
and after compilation; it does not forcibly kill an in-flight `blood` child process.
The result reports `cancelled = true` and `ok = false`.

`--dry-run` runs validation/toolchain/asset discovery and reports planned commands and
package paths without writing outputs.

### B. Target platform registry

Every target is a `TargetPlatform` with id, display name, OS, architecture, ABI,
target triple, executable suffix, package format, graphics backend list, support
status, verified flag, toolchain requirement id, description, requirement text, and
notes. Aliases are normalized (`linux`, `x86_64-unknown-linux-gnu`, `win-x64`,
`wasm32-wasip1`, `quest`, ...). `is_buildable` is false for `blocked-by-sdk` and
`research-required` entries, and the orchestrator rejects them during validation.

## 3. Implementation matrix

| Platform | Architecture | Toolchain | Compilation | Packaging | Tested | Status |
|---|---|---|---|---|---|---|
| Linux x86_64 (`linux-x64`) | x86_64 | Blood + host Clang/LLD (`host-clang`) | `blood build --target x86_64-unknown-linux-gnu` | deterministic `.tar` (`bin/`, assets, shaders, manifest) | Yes, on this Linux x86_64 orb | Implemented and verified |
| Linux ARM64 (`linux-arm64`) | aarch64 | aarch64 glibc sysroot + Clang/LLD or `BLOOD_CC` (`arm64-linux-sysroot`) | `blood build --target aarch64-unknown-linux-gnu` | deterministic `.tar` | No: sysroot not installed; toolchain check reports the gap | Implemented but not verified |
| Windows x86_64 (`windows-x64`) | x86_64 | MSVC CRT + Windows SDK libs via VS Build Tools, `xwin` + `BLOOD_CC`, or `HEMORA_WINDOWS_SDK` (`windows-sdk`) | `blood build --target x86_64-pc-windows-msvc` | deterministic stored `.zip` (`bin/<name>.exe`, assets, manifest) | No: SDK libs absent; Blood link error confirmed and toolchain check matches | Implemented but not verified |
| Windows ARM64 (`windows-arm64`) | aarch64 | ARM64 MSVC CRT + Windows SDK (`windows-sdk`) | `blood build --target aarch64-pc-windows-msvc` | deterministic `.zip` | No: SDK libs absent | Implemented but not verified |
| macOS Apple Silicon (`macos-arm64`) | aarch64 | macOS host + Xcode SDK (`apple-sdk`) | `blood build --target aarch64-apple-darwin` | deterministic `.tar` (no `.app` bundle) | No: Apple SDK not available on Linux | Implemented but not verified |
| macOS Intel (`macos-x64`) | x86_64 | macOS host + Xcode SDK (`apple-sdk`) | `blood build --target x86_64-apple-darwin` | deterministic `.tar` | No: Apple SDK not available | Implemented but not verified |
| Android ARM64 (`android-arm64`) | aarch64 | Android NDK r25+ API 28 (`android-ndk`) | `blood build --target aarch64-unknown-linux-android28` | staging dir (manifest, binary, assets); APK assembly/signing not implemented | No: NDK absent | Partially implemented |
| Android x86_64 (`android-x64`) | x86_64 | Android NDK r25+ API 28 (`android-ndk`) | `blood build --target x86_64-unknown-linux-android28` | staging dir; APK assembly/signing not implemented | No: NDK absent | Partially implemented |
| Web WASI (`web-wasm`) | wasm32 | Clang wasm32 backend + `wasm-ld` (`wasm-llvm`) | `blood build --target wasm32-wasip1` | web bundle dir + `.zip`: wasm, Node WASI `run.mjs`, `index.html`, manifest | Yes: built and ran under Node 26 WASI | Implemented and verified |
| Web browser module (`web-browser`) | wasm32 | Clang wasm32 + `wasm-ld` + at least one `@export` (`wasm-llvm`) | `blood build --target wasm32-unknown-unknown --emit cdylib` | web bundle dir + `.zip`: wasm, `loader.js`, `index.html`, manifest | Yes: built and instantiated via generated loader under Node | Implemented and verified (build/loader; no browser GPU backend) |
| PC VR (`pcvr-openxr`) | x86_64 | OpenXR loader/runtime + engine XR integration (`openxr-sdk`) | Not implemented | none | No | Research required |
| Meta Quest (`meta-quest`) | aarch64 | Android NDK + Khronos OpenXR Android loader + device (`openxr-sdk`) | Not implemented | none | No | Blocked by SDK access |
| PlayStation 4 (`ps4`) | x86_64 | Authorized PlayStation SDK (`console-sdk`) | Not implemented | none | No | Blocked by SDK access |
| PlayStation 5 (`ps5`) | x86_64 | Authorized PlayStation SDK (`console-sdk`) | Not implemented | none | No | Blocked by SDK access |
| Xbox (`xbox`) | x86_64 | ID@Xbox / Partner Center + GDK (`console-sdk`) | Not implemented | none | No | Blocked by SDK access |
| Nintendo Switch (`nintendo`) | aarch64 | Nintendo developer registration + SDK (`console-sdk`) | Not implemented | none | No | Blocked by SDK access |

Runtime caveats for web targets: `hemora.gpu` uses wgpu-native C FFI and `hemora.sdl`
uses SDL3, so browser rendering is not wired. Pure-Blood projects (including the
`hemora new` starter) compile and run under WASI; projects with `@export` entry points
can build as browser modules. The build system reports this limitation in target
notes and does not claim browser GPU support.

## 4. Toolchain manager

`detect_toolchain(target)` returns `ToolchainReport { target, ok, checks, missing }`
where each `ToolchainCheck` has name, ok, detail, hint, required. Checks:

- **blood** — `blood --version` (required).
- **clang** / **lld** — `clang --version`, `ld.lld --version` (required; `BLOOD_CC`
  can satisfy clang).
- **wasm-llvm** — `wasm-ld` (or `BLOOD_WASM_LD`), and `clang --print-targets`
  contains `wasm32`.
- **arm64-linux-sysroot** — `HEMORA_SYSROOT_ARM64`, `/usr/aarch64-linux-gnu`,
  `aarch64-linux-gnu-gcc`, or a `BLOOD_CC` wrapper.
- **windows-sdk** — `HEMORA_WINDOWS_SDK`, `BLOOD_CC` wrapper, or xwin cache
  (`XWIN_CACHE_DIR` / `~/.cache/xwin`).
- **apple-sdk** — `HEMORA_MACOS_SDK` or `xcrun --sdk macosx --show-sdk-path`.
- **android-ndk** — `ANDROID_NDK_HOME`, `ANDROID_NDK`, or `$ANDROID_HOME/ndk/<ver>`
  with `sysroot/usr/include`.
- **openxr-sdk** / **console-sdk** — always report the missing integration/SDK;
  these targets cannot silently build.

`missing_guidance(report)` renders bullet lines with each failure's hint. `hemora
toolchain check [--target ID]` prints checks and returns exit 1 when any required
check fails. `hemora doctor` appends optional host checks (wasm-ld, NDK, Windows SDK)
without changing its required health criteria.

## 5. Dependency graph and incremental builds

`load_package_graph` parses `workspace.blood` members and each member's
`package.blood` name/entry/`Dep` list. For a project, `root_package` reads the local
`package.blood` first, else finds the workspace package whose `entry` matches the
configured entry. `transitive_closure` walks dependencies within the workspace, so a
game that depends on `hemora.core`/`hemora.script` does not rebuild when
`pkg/editor` changes. `source_files_for` collects `.blood`, `.c`, `.h`, `.cc`, and
`.cpp` files from the closure plus `workspace.blood` and `package.lock`, deduplicated
and sorted.

`hash_source_tree` hashes sorted paths and per-file BLAKE3 content hashes. The native
cache key is:

```
BLAKE3(
  hemora.build/1
  target, profile, entry, name, lto
  compiler version (from blood --version)
  toolchain fingerprint (required check states + details)
  source tree hash
)
```

Consequences:

- Editing, adding, or deleting a source file changes the source tree hash and rebuilds.
- Editing an unrelated workspace package outside the dependency closure does not
  change the hash and reuses the cached binary.
- Changing target, profile, flags, Blood version, or toolchain details changes the key.
- Editing an asset or shader does not change the native key; the native binary is
  reused and only the affected asset target recompiles.

`build_project_graph` creates nodes for each asset (`asset:<kind>:<path>`), native
compilation (`native:<entry>`), and packaging (`package:<name>` depending on the
native node and all asset nodes). `topo_order` performs deterministic Kahn ordering
and detects cycles; `affected(changed)` computes transitive dependents for reports and
tooling. `BuildGraph.fingerprint` hashes every input file plus config fields; watch
mode augments it with dependency stamps recorded by the asset cache so include-only
shader changes (`common.wgsl`) trigger rebuilds.

## 6. Build cache

Cache layout (per project, defaults to the manifest's `cache_dir` or
`<root>/.hemora/build`):

```
<cache>/
  stats.json                                  aggregate builds/hits/misses/durations
  targets/<target>/<profile>/
    native-cache.json                         NativeBuildCache entries
    artifacts/<key>/<binary>                  content-addressed native binary
    assets/
      build-cache.json                        hemora.live asset cache
      artifacts/<kind>_<hash>.<ext>           compiled graph/shader/texture/mesh
      shards/shard-<n>.json                   per-shard cache files during parallel builds
```

- `NativeBuildCache` has schema/version (`hemora.build.cache/1`), rejects mismatched
  versions, validates the artifact content hash before reuse, and keeps one current
  artifact per (entry, target, profile) scope.
- Asset caches are separated by target and profile so incompatible outputs are never
  reused across targets.
- `stats.json` aggregates build count, native hits/misses, asset compiled/skipped/
  failed, last/total duration; `hemora cache stats` scans the cache for entry counts,
  files, bytes, targets, and computes hit rate.
- `hemora cache clear` and `hemora clean [--target ID | --all]` remove cache/output
  directories.
- Remote build caching is not implemented. The content-addressed key and artifact
  layout are compatible with adding an HTTP CAS layer later (see research report).

## 7. Parallel build execution

Asset targets are sorted by `kind:path` and distributed round-robin across up to
`min(jobs, targets, 16)` shards. Workers run through `std.tasks.for_n_bounded`, which
preserves result order and bounds concurrency. Each shard:

- loads the current main asset cache so prior results are visible regardless of
  shard assignment;
- writes its own shard cache file and shares the content-addressed artifacts
  directory (atomic writes; identical hashes have identical content);
- returns its `BuildReport` and serialized cache.

The main thread merges shard caches into the main cache in shard order, so the merged
cache and report are deterministic. Failures are counted and propagated as build
failure; the first diagnostic is included in the error message. `--jobs` defaults to
4 and is validated to 1..32. Native compilation is a single `blood build` process;
Blood's own parallel worker setting (`BLOOD_JOBS`) applies there.

## 8. Asset and shader pipeline

Current pipeline (shared with the live development pipeline):

- **Graphs**: JSON → validated graph → packed `HGR1` binary artifact.
- **Shaders**: WGSL with `#include` preprocessing, cycle/missing-file errors, entry
  detection, validation, and include dependency stamps.
- **Textures**: PNG decode → RGBA8 artifact (`[width][height][rgba]`).
- **Meshes**: OBJ parse → mesh artifact (vertices + indices).
- **Shaders at runtime**: WGSL is the single source consumed by wgpu-native/naga on
  Vulkan/D3D12/Metal; no offline SPIR-V/MSL/HLSL translation step is needed for the
  current renderer. Include-only files are tracked as dependencies, not targets.

Not implemented (documented, not faked): KTX2/Basis Universal texture compression and
mipmap generation, audio conversion/compression, glTF build targets (glTF is parsed at
runtime), mesh optimization/material conversion/animation processing, and offline
shader cross-compilation. The research report covers the relevant technologies and
sources.

## 9. Platform abstraction layer analysis

Existing boundaries already keep game logic independent of platform code:

- `hemora.core`, `hemora.script`, `hemora.components` are pure Blood with no FFI.
- `hemora.sdl` isolates window, input, audio, and clipboard FFI.
- `hemora.gpu` isolates wgpu-native FFI and accepts plain surface handles.
- `hemora.live`/`hemora.native` isolate filesystem/process/thread-backed dev tooling
  and `dlopen` hot reload.

Gaps relative to the brief's PAL checklist: networking is not abstracted (engine has
none), threading/timers are provided by Blood `std.tasks`/`std.sys` services rather
than an engine PAL, filesystem access is direct `std.sys.Fs`, and window creation is
X11-specific in `Renderer.create_x11` (README known limitation). These are real
engine limitations; the build system records target graphics backends and notes but
does not add fake platform implementations. Future platform work should keep the
same pattern: pure interfaces in core, platform backends behind stable services.

## 10. Fast developer iteration

- `--debug` (default) passes `--dev` for fast compiles; `--release` passes
  `--release --opt 3`, with optional `--lto` for `--lto full`.
- Native builds are skipped when the source closure and toolchain are unchanged;
  assets use the existing incremental compiler with content hashes and dependency
  stamps.
- `--watch` polls input fingerprints (sources, assets, shader include dependencies,
  config) and rebuilds on change; `--watch-runs N` stops after N builds (useful for
  scripted checks).
- The existing live pipeline still handles graph/asset/shader hot reload and native
  Blood code hot reload at runtime; the build system complements it rather than
  replacing it.

| Change | What happens |
|---|---|
| Shader/graph/texture/mesh edit | Asset target recompiles; native binary cache hit; package rebuilt |
| Include-only shader edit | Dependent shader recompiles (dependency stamp + watch fingerprint) |
| Gameplay `.blood` edit | Native binary recompiles; assets cache hit; package rebuilt |
| Unrelated workspace package edit | Native cache hit (not in dependency closure) |
| Target/profile/flags/compiler change | New cache key; rebuild for that scope |
| Adding/deleting source or asset | File list/hash changes; affected targets rebuild |

## 11. CLI reference

Global formats/flags from `hemora` apply: `--format text|json|tsv`, `--json`, `--tsv`,
`--quiet`, `--help`, `--` passthrough.

```sh
hemora targets [--json|--tsv]
hemora toolchain check [--target ID] [--json|--tsv]
hemora build [root] [--target ID] [--release|--debug|--profile debug|release]
             [--out DIR] [--cache-dir DIR] [--jobs N] [--force] [--lto]
             [--no-package] [--package] [--dry-run] [--watch [--watch-runs N]]
             [--entry ENTRY] [--name NAME] [--json|--tsv]
hemora deploy [root] --target ID [--release|--debug] [--out DIR]
              [--cache-dir DIR] [--dry-run] [--json|--tsv]
hemora clean [root] [--target ID] [--cache-dir DIR] [--out DIR] [--all] [--dry-run]
hemora cache stats [--cache-dir DIR] [--json|--tsv]
hemora cache clear [--cache-dir DIR] [--json|--tsv]
```

- Without `--target`/target flags, `hemora build [root]` keeps the original asset-only
  incremental build and JSON shape (`root`, `cache_dir`, `force`, `targets`,
  `compiled`, `skipped`, `failed`, `cache_hits`, `errors`, `keys`).
- With target flags, `build` runs the orchestrator. JSON includes `target`, `profile`,
  `entry`, `name`, `root`, `cache_dir`, `binary`, `package`, `package_dir`,
  `package_bytes`, `cache_key`, `source_hash`, `source_files`, `native_cache_hit`,
  `targets` (asset count), `compiled`/`skipped`/`failed`/`cache_hits` (asset counts),
  `asset_*` aliases, `duration_ms`, `planned_command`, `planned_package`, `phases:
  [{name, ok, duration_ms, detail, command}]`, `errors`, `warnings`, `dry_run`,
  `cancelled`.
- Default target is the host (`HEMORA_HOST_TARGET` overrides); default profile is
  `debug`; default output is `<root>/out/build/<target>/<profile>/`.
- Default cache is the manifest's `cache_dir` relative to the project, else
  `<root>/.hemora/build`.
- `deploy` builds and copies the package (and web directory when present) to
  `<out>/deploy/<target>/<profile>/`; Android requires a signed APK (not implemented
  yet) and refuses to treat a staging directory as installable.
- Exit codes: 0 success, 1 build/toolchain/deploy failure, 2 usage/I/O error.

## 12. Editor integration

The editor build UI is implemented in the pure-Blood editor shell (`hemora.editor`)
with build execution in the runnable editor app (`hemora.editorapp`):

- **Toolbar controls** — `Build`, a target picker button (`<target> v`), a
  `Debug`/`Release` profile toggle, and a compact build status (`idle`, `n/6`,
  `ok`, `failed`). The picker opens a dropdown of all 16 registry targets with their
  status colors; blocked targets (`blocked-by-sdk`, `research-required`) are shown
  but cannot start a build, and clicking outside the dropdown closes it without
  triggering underlying controls.
- **Phase progress card** — while a build runs or after it finishes, a floating card
  in the lower-right of the Viewport shows the target/profile, a `n/6` counter, a
  progress bar, one row per build phase (`validate`, `toolchain`, `assets`, `compile`,
  `package`, `done`) with `[  ]`/`[..]`/`[ok]`/`[!!]` status tags and durations or
  details, and a footer with the live phase detail, package file name, or error.
- **Model and rendering** — `pkg/editor/build_ui.blood` provides `BuildUi`,
  `BuildTargetOption`, `BuildPhaseView`, `BuildOutcome`, target selection, profile
  toggling, phase sync, and result application; `Editor` exposes the control/picker/
  progress rects, mouse handling, and `set_build_targets`/`select_build_target`/
  `sync_build_progress`/`finish_build`. Build overlays render on a separate canvas
  layer appended after the base UI so their backgrounds cover underlying panel text.
- **Background builds** — the windowed editor spawns one worker thread per build via
  `hemora.build.run_build_with_progress`; live `BuildProgress` is shared with the UI
  through `Shared<Mutex<BuildProgress>>` and polled every frame, so the frame loop
  stays responsive. Results and errors are also logged to the editor Console.
- **Cancel running builds** — while a build runs, the toolbar Build button becomes a
  warning-colored **Cancel** button and the progress card footer shows a **Cancel**
  button. Clicking either calls `hemora.build.request_cancel(build_progress)`, sets
  the UI to a `cancelling...` state (`...` labels, `cancel` compact status), and
  leaves the request bit set until the worker returns. The orchestrator stops at its
  next cancellation checkpoint (it does not kill an in-flight child process), and the
  result card shows a warning-colored `build cancelled` state with the completed
  phases counted in the header; the Console logs the request and final cancelled
  result.
- **Toolchain diagnostics panel** — the toolbar **Toolchain** button opens a floating
  panel for the selected build target showing every required/optional check from
  `hemora.build.detect_toolchain` with `[ok]` / `[!!]` / `[--]` status, details, and
  wrapped actionable hints for missing checks, plus an overall ready/incomplete
  summary. **Refresh** re-runs the probes, **x** closes the panel, and selecting a
  different target while the panel is open clears the old report and checks the new
  target automatically. `pkg/editor/toolchain_ui.blood` holds the pure-Blood
  `ToolchainUi`/`ToolchainCheckView` state (including stale-report rejection); the
  windowed app runs probes on a background thread and the headless app runs them
  synchronously. Results are also logged to the Console.
- **Launch flags** — `--project DIR` resolves `hemora.json` or `package.blood` for the
  project name/entry and cache directory, `--build-target ID` preselects a target
  (aliases normalized), `--build` starts a build immediately, and `--show-toolchain`
  opens the toolchain diagnostics panel at startup. Headless `--headless --build` and
  `--headless --show-toolchain` run synchronously before rendering; windowed runs
  queue background workers. `hemora open <project>` and `hemora editor <project>`
  forward `--project <project>` (and `--graph` when the manifest has a graph) to the
  editor.

Remaining gaps: there is no deployment panel; blocked targets are rejected before a
build starts and toolchain failures appear in the diagnostics panel, progress card,
and Console. Cancellation is cooperative and cannot interrupt an in-flight `blood`
child process, so a long compile finishes before the build reports cancelled.

## 13. Troubleshooting

| Symptom | Cause / fix |
|---|---|
| `toolchain: blood not found on PATH` | Install Blood 0.0.28+ from https://blood-lang.org or add its directory to `PATH`. |
| `clang`/`ld.lld` missing | Install Clang 19+ and LLD (`apt-get install clang lld`), or set `BLOOD_CC` to a compatible clang. |
| `wasm-ld not found` | Install `lld` (provides `wasm-ld`) or set `BLOOD_WASM_LD=/path/to/wasm-ld`; `clang --print-targets` must include `wasm32`. |
| `linux-arm64`: no aarch64 sysroot | Install `gcc-aarch64-linux-gnu` + arm64 libc, or set `HEMORA_SYSROOT_ARM64` to a sysroot, or create a clang wrapper with `--sysroot` and set `BLOOD_CC`. |
| `windows-x64`/`windows-arm64`: MSVC CRT/SDK missing | Build on Windows with Visual Studio Build Tools, or download the SDK with `xwin` and point `BLOOD_CC` at a clang wrapper, or set `HEMORA_WINDOWS_SDK`. |
| `macos-*`: macOS SDK unavailable | Build on a Mac with Xcode command line tools (`xcode-select --install`); Apple SDKs cannot be redistributed. `HEMORA_MACOS_SDK` can point at an SDK directory on a Mac. |
| `android-*`: NDK missing | Install Android NDK r25+ (API 28+) and set `ANDROID_NDK_HOME` (or `ANDROID_NDK` / `ANDROID_HOME` with `ndk/<version>`). Blood requires Clang, `ld.lld`, sysroot headers, and API 28 `crtbegin_so.o`. |
| `ps4`/`ps5`/`xbox`/`nintendo`/`meta-quest`/`pcvr-openxr` rejected | These targets are blocked by proprietary SDK/authorization or missing engine integration. They cannot build; the error states why. |
| `web-browser` fails with "no @export functions" | Add at least one `@export("name") pub fn ...` and list its symbol in `ffi.symbols` in `package.blood`. |
| `web-browser`/`web-wasm` rendering does not work | `hemora.gpu`/`hemora.sdl` have no browser backend; pure-Blood gameplay/logic builds and runs, GPU apps need a future WebGPU/WebGL backend. |
| Node prints `ExperimentalWarning: WASI` | Node's WASI preview1 API is experimental in Node 26; the generated `run.mjs` still runs. Suppress with `node --no-warnings run.mjs` if desired. |
| Build seems to ignore a shader include | Watch fingerprints include recorded dependency stamps; run one normal build after editing so the include is recorded, or touch the entry shader. `--force` rebuilds all assets. |
| Native binary always rebuilds | Check that no file in the dependency closure changes between runs; `.hemora`/`out` are excluded, but editing `workspace.blood`/`package.lock` or any closure source changes the key. Use `--json` to compare `cache_key`/`source_hash`. |
| Cache stats show stale entries | `hemora clean --target ID` removes one target's cache/out; `hemora clean --all` removes the cache and out dirs; `hemora cache clear` removes the cache. |
| Cached binary not executable after restore | The orchestrator runs `chmod 755` on Unix targets after restoring a cache hit; if `chmod` is unavailable, check file permissions manually. |
| Android deploy fails | Packaging only stages files; APK assembly/signing via Android SDK tools is not implemented, so deploy refuses staged output. |
| Builds not bit-identical | Archives are deterministic (sorted entries, fixed timestamps, `SOURCE_DATE_EPOCH` for tar). Blood binary reproducibility across build paths is not verified; do not assume bit-identical native binaries. |

## 14. Implementation status by phase

| Phase | Status | Notes |
|---|---|---|
| 0 — Repository assessment and research | Complete | `docs/research/cross-platform-build-research.md`, this assessment |
| 1 — Build system foundation | Complete | `hemora.build` package: registry, config, toolchain detection, dependency graph, structured phases, cache stats, CLI commands |
| 2 — Native desktop builds | Linux x86_64 verified; Windows/macOS implemented but unverified | Toolchain checks surface missing SDKs; Linux build/package/run tested |
| 3 — Incremental build and caching | Complete | Content-addressed native cache, target/profile asset caches, dependency closure, deletion/config invalidation, deterministic parallel shards, cache stats/clean |
| 4 — Android and Web | Web WASI + browser module verified; Android partial/gated | WASM build, Node WASI runner, browser loader verified; Android NDK build path wired but untested, APK assembly/signing not implemented |
| 5 — Asset and shader pipeline | Partial | Existing graph/WGSL/PNG/OBJ pipeline integrated with target-scoped cache; KTX2/Basis, audio, mesh optimization, offline shader translation not implemented |
| 6 — VR/XR | Not implemented / blocked | Registry entries only; OpenXR runtime integration required |
| 7 — Console integration | Blocked by SDK access | Registry entries marked blocked; no SDK access assumed |
| 8 — Editor integration | Implemented (core UI) | Toolbar Build/Cancel/target/profile/Toolchain controls, 16-target picker with status gating, phase progress card with Cancel button, toolchain diagnostics panel with hints and background probes, background build worker with shared live progress and cooperative cancellation, headless `--build`/`--show-toolchain`, project forwarding; no deploy panel yet |

## 15. Verification

```sh
blood check
blood lint                                  # 0 findings
blood test hemora.build                    # unit tests: targets, toolchain, config, graph, cache, packager, orchestrator, watch
blood test hemora.editor -k "editor build ui" # target picker, profile, start, progress, and result UI tests
blood test hemora.editor -k "toolchain"   # toolchain diagnostics model and panel interaction tests
blood test hemora.cli -k "cli integration" # builds CLI, exercises new commands and real builds
scripts/bench-build.sh                     # reproducible benchmark (see docs/benchmarks)
# Editor build UI smoke run (fixture project with package.blood/entry):
./out/hemora_editor --headless --project <project> --build --build-target linux-x64
```

The build-package tests cover target metadata/aliases/gating, toolchain detection on
the host and blocked targets, cache key/path/flag computation, package graph parsing
and source closure, topological ordering and cycle detection, native cache
persistence/validation/stats/cleanup, deterministic tar/zip checksums, orchestrator
build/cache/rebuild/delete/profile/cancel/dry-run behavior, and watch fingerprint
changes. The CLI integration test verifies `targets`, `toolchain check`, Linux and
web builds, parallel asset compilation, incremental reuse (shader change recompiles
only the shader while native stays cached), cache stats, watch `--watch-runs 1`,
clean, and deploy. Node-based execution of the generated WASI runner and browser
loader was verified manually in this environment (see the research/benchmark notes);
the Blood test suite does not require Node.

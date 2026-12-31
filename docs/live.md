# Live development pipeline

`hemora.live` adds a live iteration pipeline to Hemora: dependency-tracked incremental
compilation, a persistent build cache, background compilation, graph/asset/shader hot
reload, native Blood engine-code hot reload (`hemora.hotplay` + `hemora.native`), live
runtime patching, and a persistent runtime state cache. The design follows
the build-graph and hot-reload architecture used by game engines and build systems:

- [Cutting the Pipe: Achieving Sub-Second Iteration Times](https://gwern.net/doc/cs/algorithm/2012-frykholm.pdf)
  describes per-resource compilation, a persistent compile database with recorded
  dependencies, binary-format versions in the cache, and reloading resources while the
  game runs.
- [Unity: Accelerating player builds with an incremental build pipeline](https://blog.unity.com/en/engine-platform/accelerating-player-builds-with-incremental-build-pipeline)
  models builds as a DAG of nodes with inputs/outputs, checks which inputs changed since
  the last build, and reuses cached player data when nothing changed.
- [Bevy: Hot Reloading Assets](https://bevy.org/learn/book/development-practices/hot-reloading)
  watches asset files and swaps changed asset data into the running game without losing
  state.
- [Pulsar: Hot reload of a game's Rust code](https://pulsarnative.com/docs/engine-dev/building/hot-reload)
  patches code between ticks, keeps the old code running when a patch does not compile,
  and falls back to a state-preserving restart for changes a patch cannot apply.
- The 2026 runtime hot-reload engineering write-ups
  ([unified shader/ECS assembly](https://blog.lonae.com/posts/2026-shader-ecs-S-3Kwy),
  [Live++/shader hot reload and rollback](https://blog.lonae.com/posts/2026liveshader-hot-reload-iSI-qy))
  emphasize tick-boundary swaps, keeping the previous good version on failure, versioned
  asset/PSO handles, and shader include/permutation caches.

## Feature map

| Feature | Implementation | Entry points |
|---|---|---|
| Dependency tracking | `pkg/live/deps.blood` (`DepGraph`, `#include` preprocessor) | `DepGraph.record/dependencies/affected/closure`, `preprocess_shader`, `validate_wgsl` |
| Incremental compilation | `pkg/live/build.blood` (`IncrementalCompiler`) | `compile_graph/shader/texture/mesh`, `build`, `project_targets` |
| Persistent build cache | `pkg/live/cache.blood` (`BuildCache`, `CacheEntry`, `DepStamp`) | `.hemora/<app>/build-cache.json` + `artifacts/` |
| Background compilation | `pkg/live/build.blood` (`BackgroundCompiler`), `pkg/native/native.blood` (`NativeCodeReloader`) | `submit`, `poll`, `drain`, `wait_all`, `close`; native image builds on an OS thread |
| Hot reload (scripts) | `pkg/live/runtime.blood` (`GraphRuntime`, `GraphReloader`) | `GraphReloader.poll/apply/step` |
| Native Blood code hot reload | `pkg/hotplay/hot.blood` (`PlayState`, `hemora_hot_step`), `pkg/native/native.blood` + `native_shim.c` (`NativeCodeReloader`) | `--export-rt --state-type` host, background `--emit dylib` builds, `.state-abi.json` checks, `std.hot` state box |
| Live runtime patching | `pkg/live/runtime.blood` (`diff_graphs`, `GraphRuntime.patch_op`) | tick-boundary `apply_pending`, `Editor.apply_live_graph` |
| Asset hot reload | `pkg/live/assets.blood` (`FileWatcher`, `AssetReloader`) | texture/mesh/glTF/graph updates with version numbers |
| Shader hot reload | `pkg/live/assets.blood` (`ShaderReloader`), `pkg/gpu/gpu.blood` | `Renderer.reload_sprite_shader`, `reload_mesh_shader` |
| Persistent runtime state cache | `pkg/live/cache.blood`, `pkg/live/runtime.blood`, `World.export_state` | `RuntimeSnapshot.capture/save/load/compatible`, `save_runtime_state`, `load_compatible_snapshot` |

## How it works

### Dependency tracking and shader includes

`DepGraph` stores `path -> deps` edges and answers direct dependencies, transitive
closure, and the transitive dirty set for a changed file (`affected`). Shader sources
support `#include "relative.wgsl"` lines, resolved relative to the including file;
`preprocess_shader` expands them recursively, rejects include cycles and missing files,
and returns the included paths alongside the expanded source and its BLAKE3 hash. The
preprocessor is used by both the incremental compiler and `ShaderReloader`, so editing
`shaders/common.wgsl` reloads `sprite.wgsl` and `mesh.wgsl` even though their own files
did not change.

`validate_wgsl` performs a lightweight CPU check (balanced delimiters, no unresolved
`#include`, at least one entry point) before source is handed to wgpu, so a bad edit is
reported by the reloader and the previous GPU pipeline keeps rendering.

### Incremental compilation and persistent build cache

Targets are `graph`, `shader`, `texture`, and `mesh`:

- **graph**: decodes Node Code JSON, validates entry/links/Jump targets, packs HGR1.
- **shader**: preprocesses `#include` dependencies and validates WGSL.
- **texture**: decodes PNG to RGBA8.
- **mesh**: parses OBJ into vertices/indices.

Each target's output is stored as a content-addressed artifact under
`<cache>/artifacts/` (`<kind>_<output_hash>.<ext>`), and `build-cache.json` stores one
`CacheEntry` per target: source path, source hash, dependency stamps (path + hash),
compiler version, output hash, artifact path/len, and metadata. A build skips a target
only when the source hash, every dependency hash, the compiler version, and the
artifact's own hash all match. Corrupting or deleting an artifact forces a rebuild;
malformed or version-mismatched cache files reset to an empty cache.

`project_targets(root)` discovers the repository's conventional targets:
`examples/demo/assets/patrol.json`, entry-point WGSL files in `shaders/`, and PNG/OBJ
assets in `examples/demo/assets` and `examples/editor/assets`.

### Background compilation

`BackgroundCompiler` owns a pending job queue and at most one OS thread
(`std.sys.Thread`). `submit(kind, path, targets, force)` coalesces older pending jobs for
the same target and starts a worker; `poll()` is non-blocking and joins a finished worker
into `completed`; `drain()` returns finished outcomes; `wait_all()` blocks for tests and
shutdown; `close()` joins the active worker. Because it owns a joinable thread,
`BackgroundCompiler` is linear and consumed with `defer bg.close()`.

`GraphReloader` uses the background compiler when `use_background` is true: a changed
graph file is submitted for compilation, and the result is queued only if its source hash
still matches the file on disk (stale results are dropped). Graph, shader, texture, mesh,
and multi-target build jobs are all supported by the background worker.

### Hot reload and live runtime patching

`GraphRuntime` owns the active `Graph`, its compiled hash, a version counter, and a
`pending` replacement. `queue`/`queue_json`/`queue_binary` validate the new graph and set
`pending`; nothing changes until `apply_pending` runs at the next tick boundary
(`step` does both). Applying a patch preserves the entire `World` (entity indices,
generations, positions, velocities, sprites), logs a `PatchRecord` with added/removed/
changed/relinked node counts, and increments the graph version. Invalid graphs are
rejected and never replace the last good graph.

`patch_op(index, op)` live-patches a single op in the active graph, validates the result,
reverts on failure, and logs the patch. The editor's `Editor.apply_live_graph` does the
same for externally reloaded graphs while keeping the 2D preview world, tick counters,
and 3D actors untouched; it also applies the editor's default node layout when incoming
nodes have no canvas positions, so the graph hash is stable across restarts.

`GraphReloader` watches a JSON graph and an optional packed `.hgr` alternative. File
changes are compiled (synchronously or on the background worker) and queued for the next
tick boundary. The editor skips applying external reloads while the graph has unsaved
edits.

### Native Blood code hot reload

`hemora.hotplay` and `hemora.native` hot-reload Blood engine code itself (not just
graphs/assets/shaders) through Blood's native hot-reload ABI:

- Build the host once with `blood build hemora.demo.main --export-rt --state-type
  hemora.hotplay.PlayState -o out/hemora_demo`. This writes
  `out/hemora_demo.state-abi.json` with the state layout hash and exports the runtime
  symbols the hot image binds to. A normal build has no sidecar, so the reloader stays
  disabled and the app steps in-process.
- `hemora.hotplay.PlayState` owns the live `World`, both script graphs, and tick/time.
  `step_play` runs world physics, arena bounce, the Code graph, and the Node Code graph.
  `hemora_hot_step` is `@export`ed and runs `step_play` on a `std.hot` box handle
  (`try_with_box_mut<PlayState>`), returning the image version (0 for an invalid
  handle); `hemora_hot_version` reports `HOT_CODE_VERSION`.
- The demo boxes its state with `std.hot.try_box_new` and, while a hot image is active,
  calls its exported `hemora_hot_step` through `hemora.native`'s C shim
  (`dlopen(RTLD_NOW | RTLD_LOCAL)` / `dlsym`). After each native tick the world is
  copied back into the host `World` for drawing, input, and snapshots; host-side changes
  (spawn/remove, graph hot reload, state restore) are copied into the box before the
  next tick.
- `NativeCodeReloader` watches `.blood` sources under `pkg/` and `examples/demo/`
  (content fingerprints rescanned every 200 ms), starts a background `blood build
  hemora.hotplay.hemora_hot_step --dev --emit dylib --state-type hemora.hotplay.PlayState
  -o <cache>/native/hot_<fingerprint>.dylib` when the fingerprint changes, and swaps the
  new image at a frame boundary only after the image's `.state-abi.json` hash matches
  the host's sidecar. Images are cached by source fingerprint and reused on restart.
  Failed builds surface the compiler output and keep the previous image active.
- Because the box lives in the host runtime and is shared by every image, entities,
  velocities, graph progress, and tick counters survive a code swap. Edits that change
  the layout of `PlayState` (or a nested type such as `World` or `Graph`) change the
  state ABI hash; the reloader rejects them with `state ABI changed: rebuild host with
  --export-rt` and keeps the old image running until the host is rebuilt.
- `NativeReloaderConfig` and `NativeCodeReloader.new/poll/step/close` are generic for
  any host with its own exported entry and state type. The windowed 2D demo host wires
  the native engine-code path; the editor's windowed app uses the graph/asset/shader
  live pipeline by default.

### Asset hot reload

`FileWatcher` polls watched files by content hash (so same-size or same-timestamp edits
are detected) and reports `created`, `modified`, and `removed` changes. `AssetReloader`
maps changed paths to versioned slots for textures, meshes, glTF scenes, and graphs. A
successful reload bumps the slot version and returns decoded data in an `AssetUpdate`; an
invalid edit returns `ok: false` with the error, leaves the slot on its previous version,
and never replaces the live GPU resource. Demo and editor upload the new texture/mesh/
glTF into new GPU handles, swap the handles, and close the old ones.

### Shader hot reload

`ShaderReloader` watches each WGSL entry shader and all of its include dependencies. On
a valid change it returns a `ShaderUpdate` with the preprocessed source, new version,
hash, and dependencies. The GPU package adds source-parameterized pipeline builders
(`create_sprite_pipeline_from_source`, `create_mesh_pipeline_from_source`,
`Gpu.create_*_from_source`) and renderer swap methods
(`Renderer.reload_sprite_shader`, `Renderer.reload_mesh_shader`) that create the new
pipeline first, swap the handle, and release the old pipeline. Invalid edits keep the
previous source and pipeline active.

### Persistent runtime state build cache

Runtime state is persisted alongside the build cache as `<cache>/state.json`
(`RuntimeSnapshot`): schema, build fingerprint, graph path/hash, tick, time, the complete
`WorldState` (including dead slots and the free list so entity indices stay stable),
asset stamps, shader stamps, and an `extra` JSON string for app-specific state (the
editor stores its `Preview3DState` there). The fingerprint is a BLAKE3 hash of the graph
hash plus asset and shader stamps. On startup the app loads a snapshot only when the
current graph, assets, and shaders match; otherwise it starts fresh and can report why
(`snapshot_mismatch` returns `graph changed`, `assets changed`, `shaders changed`, or
`fingerprint mismatch`).

`World.export_state`/`World.from_state`/`World.restore_state` round-trip the ECS state,
and the editor's `Preview.export_state`/`Preview3D.export_state` round-trip both preview
scenes. Tests verify that resuming from a snapshot and continuing matches an
uninterrupted simulation tick for tick.

## Using it

### CLI

`--live` is the default for windowed demo and editor runs; pass `--no-live` to disable
hot reload, background compilation, and the runtime state cache.

```sh
# windowed demo: live by default (graph/assets/shaders + state resume)
./out/hemora_demo --frames 600
./out/hemora_demo --cache-dir .hemora/demo
./out/hemora_demo --3d
./out/hemora_demo --no-live --frames 600

# native Blood code hot reload host: edit pkg/core, pkg/script, or pkg/hotplay while it runs
blood build hemora.demo.main --export-rt --state-type hemora.hotplay.PlayState -o out/hemora_demo
./out/hemora_demo

# editor: live by default for the graph, preview assets, crate.glb, and shaders
./out/hemora_editor
./out/hemora_editor --play2d --cache-dir .hemora/editor
./out/hemora_editor --no-live

# CLI equivalents with structured JSON/TSV output for CI and automation
./out/hemora_cli build --json
./out/hemora_cli deps --changed shaders/common.wgsl --json
./out/hemora_cli shader shaders/sprite.wgsl --json
./out/hemora_cli state .hemora/demo/state.json --json
```

See [docs/cli.md](cli.md) for the full CLI reference.

Default cache directories are `.hemora/demo` and `.hemora/editor`. Each contains
`build-cache.json`, `artifacts/`, and `state.json`; the native demo host also caches hot
images under `<cache>/native/`. Shader sources live in `shaders/sprite.wgsl`,
`shaders/mesh.wgsl`, and `shaders/common.wgsl`; if they are missing or invalid the apps
fall back to the built-in WGSL constants in `hemora.core`.

### MCP tools

The MCP server (`out/hemora_mcp`) exposes the live pipeline to agents:

- `live_build` — run the incremental build over `root` with a persistent `cache_dir`
  (optional `force`); returns compiled/skipped/failed counts, cache hits, and diagnostics.
- `live_deps` — report affected targets, direct dependencies, and transitive closure for
  a changed file from the persisted dependency graph.
- `live_shader` — preprocess and validate a WGSL file, returning its hash and includes.
- `live_state_info` — inspect a persisted runtime snapshot (fingerprint, graph hash,
  tick, entity counts, asset/shader stamps).

See [docs/mcp.md](mcp.md) for schemas and examples.

## Verification

```sh
blood test
blood test hemora.live
blood test hemora.hotplay
blood test hemora.native
blood build hemora.demo.main -o out/hemora_demo
blood build hemora.demo.main --export-rt --state-type hemora.hotplay.PlayState -o out/hemora_demo
blood build hemora.editorapp.main -o out/hemora_editor
blood build hemora.mcp.main -o out/hemora_mcp
```

`hemora.live` tests cover: dependency graph traversal and cycles; shader include
preprocessing, dependency tracking, cycle/missing-include errors, and WGSL validation;
persistent cache round-trip, freshness, dependency invalidation, corrupt artifacts, and
malformed cache files; incremental builds across graph/texture/mesh/shader; background
graph compilation on a thread; live graph patching (tick-boundary apply, preserved world
state, invalid rejection, op patch rollback); JSON and packed HGR1 hot reload; asset
reload of textures/meshes with bad-edit rollback; shader reload through includes with bad
WGSL rollback; and persistent runtime state resume matching an uninterrupted simulation.

`hemora.gpu` adds a headless test that renders with the built-in sprite shader, swaps to a
solid-red WGSL source, and verifies the rendered pixels change. `hemora.mcp` tests the
four live tools end to end, including a second build that hits the persistent cache.
`hemora.hotplay` tests the shared `std.hot` PlayState box and exported step entry;
`hemora.native` tests `.state-abi.json` parsing/mismatch detection, Blood source
fingerprinting/watcher changes, and two automated end-to-end native hot-reload tests:
one compiles stub shared libraries and verifies `NativeCodeReloader` loads cached images
and swaps versions at a poll boundary; the other generates a temporary Blood package,
builds a `--export-rt --state-type` host plus two `--dev --emit dylib` images, runs the
host to confirm state survives the image swap (v1 then v2 with the shared `std.hot` box),
and verifies that changing the state layout changes the sidecar hash so
`sidecar_mismatch` rejects the image. The demo host path was additionally verified under
Xvfb by editing `pkg/hotplay/hot.blood` while the windowed demo ran and observing
background builds swap v1 to v2 with the world tick preserved.

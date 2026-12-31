# Hemora Engine

A small 2D + 3D game engine written in [Blood](https://blood-lang.org), split into reusable packages over SDL3 and wgpu-native, with a panel-based editor, a node-graph script editor, a component library, and an MCP server so AI agents can drive the engine.

**Status: v0.1 prototype.** The engine core (ECS, fixed-step loop, camera, batching, sprite pipeline, 3D mesh pipeline, input, audio), the script runtime, and the editor UI are written in Blood; SDL3 and wgpu-native are called through Blood's C FFI.

## Packages

| Package | Folder | Depends on | What it provides |
|---|---|---|---|
| `hemora.core` | `pkg/core/` | `math`, `audio` | ECS (`World`, `Entity`, `Sprite`) with 2D rigid-body rotation (per-entity angle/angular velocity, `set_angular_velocity`, `apply_impulse`, `apply_torque`, `rotate_by`), fixed-step time, 2D camera, `Rect`, culling, texture batching (`Batch`, `batch_ranges`), sprite vertices with per-item UV sub-rects (`Item.u0..v1`) and rotation (`Item.angle`), textured WGSL source, PNG decoder (`decode_png`), 3D `Mesh`/`MeshVertex`, OBJ parser (`parse_obj`), glTF 2.0 / GLB loader (`parse_glb`, `parse_gltf_json`), `Camera3D`, `DirectionalLight`, scene-uniform packing, textured + normal-mapped mesh WGSL source, chiptune synth. Pure Blood, no FFI, no host access (`caps: []`). |
| `hemora.gpu` | `pkg/gpu/` | `math`, `hemora.core` | wgpu-native bindings and `@repr(C)` descriptors, `Gpu` context, `GpuTexture` upload (sampler + bind group), textured/alpha-blended sprite pipeline, depth-tested 3D mesh pipeline with material textures + normal maps (`MeshDraw`, scene uniform bind group, material bind group, `render_meshes_offscreen`, `Renderer.draw_meshes`), offscreen render/readback, combined 3D + 2D editor frame (`render_editor_offscreen`, `Renderer.draw_editor_frame`), linear `Renderer` for GPU surfaces, C shim for callbacks/nested descriptors, vendored webgpu headers. |
| `hemora.sdl` | `pkg/sdl/` | none | SDL3 bindings: window lifecycle, events, X11 handles, keyboard/mouse `Input`, modifier state (`ctrl_down`, `shift_down`), SDL text input (`start_text_input`, `take_text_input`), clipboard (`clipboard_set`, `clipboard_get`), `AudioDevice` playback stream, small C shim for key state, event polling, text buffering, and clipboard access. |
| `hemora.script` | `pkg/script/` | `hemora.core` | Shared script runtime: `Graph`/`Node`/`Op` IR (nodes carry editor `x`/`y` with defaults so legacy JSON still loads), `Builder` (Code mode), `set_next`/`remove_node` graph edits, JSON serialization (Node Code), compact binary graph assets (`encode_binary`/`decode_binary`, `HGR1` magic with a scrambled payload), `validate_graph`/`unreachable_nodes` structural checks shared by the editor and MCP server, `step` runtime against `World`. Pure Blood, no FFI. |
| `hemora.components` | `pkg/components/` | `math`, `hemora.core` | Reusable gameplay components (pure Blood, no FFI): `InputMap`/`RawInput` named actions with pressed/down/released/axis and mouse/analog bindings; `EventBus` publish/subscribe with per-subscriber inboxes and wildcard topics; `Effects` timed shake/flash/fade pool with decaying offsets and alphas; `Localization` locale tables with default fallback and JSON merge; `CameraRig` Cinemachine-style follow (damping, dead zone, look-ahead, clamped zoom, offset, shake); `Easing`/`Tween`/`SpriteAnimation`/`KeyframeTrack`; `Timer`; deterministic `Random`. |
| `hemora.live` | `pkg/live/` | `math`, `hemora.core`, `hemora.script` | Live development pipeline: dependency graph (`DepGraph`, shader `#include` preprocessing, WGSL validation), incremental compiler (`IncrementalCompiler`) for graph JSON→HGR1, WGSL, PNG, and OBJ with content-addressed artifacts, persistent build cache (`BuildCache`, `CacheEntry`), thread-backed background compiler (`BackgroundCompiler`), graph hot reload and tick-boundary live runtime patching (`GraphRuntime`, `GraphReloader`, `diff_graphs`, `patch_op`), content-hash file watcher and versioned asset reload (`FileWatcher`, `AssetReloader`), shader reload with include dependency tracking (`ShaderReloader`), and persistent runtime state snapshots (`RuntimeSnapshot`) with build-fingerprint validation. Requires `.Fs` and `.Scheduler`. |
| `hemora.hotplay` | `pkg/hotplay/` | `math`, `hemora.core`, `hemora.script` | Native hot-reload play state and exports: `PlayState` (live `World`, Code graph, Node Code graph, tick/time), `step_play`, and `@export`ed `hemora_hot_step`/`hemora_hot_version` for `--emit dylib` images sharing a `std.hot` box. Pure Blood; FFI manifest only admits its own `@export` symbols. |
| `hemora.native` | `pkg/native/` | `math`, `hemora.core`, `hemora.live` | Native Blood code hot reload: `NativeReloaderConfig`, `NativeCodeReloader` (watch Blood sources, background `blood build --dev --emit dylib --state-type`, `.state-abi.json` host/image layout check, tick-boundary image swap, cached images), `NativeImage`, sidecar parsing, and the Linux `dlopen`/`dlsym` C shim. Requires `.Fs`, `.Scheduler`, `.Process`, `.Env`. |
| `hemora.cli` | `pkg/cli/` | `math`, `hemora.core`, `hemora.script`, `hemora.live` | Command-line interface (`hemora.cli.main` → `out/hemora_cli`) for game projects, CI, and scripting: `new` project scaffolding, `build` live incremental builds, `run`, `open`/`editor` launch and `install` binaries, `modules list/add/remove`, `deps`, `shader`, `state`, `graph validate/pack`, `check`, `test`, `doctor`, `mcp`, `info`, and `version`. Supports `--format text|json|tsv` (aliases `--json`/`--tsv`), `--quiet`, `--` passthrough, and stable exit codes (0 success, 1 command failure, 2 usage/IO). Requires `.Env`, `.Fs`, `.Stdio`, `.Process`, `.Scheduler`. See [docs/cli.md](docs/cli.md). |
| `hemora.mcp` | `pkg/mcp/` | `math`, `hemora.core`, `hemora.script`, `hemora.components`, `hemora.editor`, `hemora.live` | Model Context Protocol stdio server (`hemora.mcp.main` → `out/hemora_mcp`) for AI agents: `hemora_info`, `components_list`, `graph_inspect`, `graph_validate`, `graph_edit` (add/remove/set_next/set_op/move/set_entry with validation before saving), `graph_pack` (JSON → HGR1), `preview_simulate` (headless 2D/3D physics preview state), `localization_lookup`, `console_read` (reads the editor console log so agents can diagnose and fix issues), and the live pipeline tools `live_build`, `live_deps`, `live_shader`, `live_state_info`. JSON-RPC 2.0 over newline-delimited stdin/stdout; no GPU required. See `docs/mcp.md`. |
| `hemora.editor` | `pkg/editor/` | `math`, `hemora.core`, `hemora.script`, `hemora.components` | Editor shell: `Layout` (toolbar, Hierarchy, Tools/Inspector, Viewport, Console, Node Graph, status bar), bitmap `Font` + `Canvas` draw list, `Console` (info/warning/error log with per-level counts, severity filters, case-insensitive search field, row selection, scrollback with Up/Down/PageUp/PageDown/mouse wheel/scrollbar, click-to-jump to node/field targets, plain-text export), resizable Console/Viewport and Hierarchy/Tools splits (`Layout.compute_panels`, `Editor.set_console_height`, `Editor.set_hierarchy_height`), `GraphEditor` (select, drag, port-to-port linking, add/delete nodes, per-field `-`/`+` and typed editing with caret/selection/clipboard/double-click word selection, undo/redo snapshots, JSON output), `Preview` (live 2D play scene mirroring the demo, with spinning sprites and a `CameraRig` viewport camera that follows entity 97 with damping and a dead zone; `PreviewState` export/restore for runtime state snapshots) and `Preview3D` (live 3D play scene with gravity, floor/wall bounce, sphere-sphere collisions, quaternion rigid-body rotation, contact friction, and floor rolling; graph-driven hero crate plus five physics actors), `Editor` state with mouse/keyboard input (timestamped clicks for double-click) and drawing. Pure Blood, no FFI, no host access (`caps: []`). |
| `hemora.demo` | `examples/demo/` | `math`, `hemora.core`, `hemora.script`, `hemora.components`, `hemora.live`, `hemora.hotplay`, `hemora.native`, `hemora.gpu`, `hemora.sdl` | Runnable demo (`hemora.demo.main`): 2D spinning textured sprites plus two scripted sprites (one Code-built, one Node Code loaded from `patrol.hgr` when present, else `patrol.json`), 3D mesh scene from OBJ files, edge-triggered input actions and camera-shake effects via `hemora.components`, mouse/keyboard input, audio, headless capture, live-by-default graph/asset/shader reload with state resume, and native Blood code hot reload when built as an `--export-rt --state-type hemora.hotplay.PlayState` host. |
| `hemora.editorapp` | `examples/editor/` | `math`, `hemora.core`, `hemora.script`, `hemora.editor`, `hemora.live`, `hemora.gpu`, `hemora.sdl` | Runnable editor (`hemora.editorapp.main`): panel layout, hierarchy/inspector, 3D viewport showing `crate.glb` with base + normal textures, play-in-editor previews (3D physics scene with crate, cube, and pyramid meshes, and a 2D sprite scene with a `CameraRig` follow camera) driven by the edited graph, interactive node graph editor with undo/redo, typed fields, caret/selection (double-click words, mouse drag, Shift+arrows), and clipboard that saves `examples/demo/assets/patrol.json`, `--pack-graph IN OUT` to write a compact binary graph asset, Console panel with scrollback, search filtering, a draggable resize divider, and click-to-jump to the offending node/field, draggable Hierarchy/Tools divider, messages persisted to `out/hemora_console.log` (readable by the MCP `console_read` tool), live-by-default graph/asset/shader reload and runtime state resume (`--no-live` disables), `--headless` / `--headless --play` / `--headless --play2d` screenshots, `--selftest` scripted edit/save/reload check. |

Dependency graph: `demo -> core, gpu, sdl, script, components, live, hotplay, native`; `editorapp -> editor, core, gpu, sdl, script, live`; `mcp -> core, script, components, editor, live, math`; `cli -> core, script, live, math`; `editor -> core, script, components, math`; `live -> core, script, math`; `native -> live, core, math`; `hotplay -> core, script, math`; `components -> core, math`; `gpu -> core, math`; `script -> core`; `sdl` is standalone, so a different windowing layer (Wayland, macOS, Windows) can replace it while `hemora.gpu.Renderer` keeps taking plain surface handles.

## What works today

- **ECS** (`hemora.core`): generational entity handles, structure-of-arrays storage, spawn/despawn with slot reuse, sprite components, world bounce, draw-item extraction, property test.
- **2D rigid-body rotation** (`hemora.core` + `hemora.gpu`): every entity carries an angle (radians) and angular velocity; `World.step` integrates angle, `apply_impulse(index, jx, jy, rx, ry)` adds linear impulse plus 2D torque `rx*jy - ry*jx` (unit mass/inertia), `apply_torque` adds torque over time, and `set_angular_velocity` / `angular_velocity` / `angle` / `rotate_by` expose state. `World.draw_items` copies the angle into `Item.angle`; the vertex builder rotates each quad corner and culling expands the rotated AABB via `item_half_extents`. The 2D play preview and demo give every sprite its own spin.
- **Fixed-step time** (`hemora.core`): accumulator with spiral-of-death cap and interpolation alpha; time comes from `std.sys.Clock` so tests inject `Clock.Test`.
- **Textured sprites** (`hemora.core` + `hemora.gpu`): UV-mapped quads with per-item UV sub-rects (`Item.u0..v1`, usable for atlases and bitmap fonts), per-texture batching (`batch_ranges`), GPU textures uploaded from RGBA8 pixels, linear/clamp samplers, bind groups, alpha blending, WGSL `textureSample` shader, offscreen readback, and windowed present through an X11 surface.
- **PNG loader** (`hemora.core`): pure-Blood decoder using `std.compress.deflate.inflate_zlib`, supporting non-interlaced 8-bit gray/RGB/RGBA/gray+alpha and 1/2/4/8-bit palette/gray PNGs with all five scanline filters.
- **3D pipeline** (`hemora.core` + `hemora.gpu`): `Camera3D` (perspective + look-at), `DirectionalLight`, 32-byte mesh vertices, indexed mesh buffers, OBJ parser (fan triangulation, `v/vt/vn`, negative indices), depth-tested mesh pipeline (`Depth32Float`), per-object scene uniform (`view_proj`, `model`, light, ambient, tint, normal strength) with bind groups, textured + normal-mapped Lambert lighting in WGSL, offscreen readback, and windowed `Renderer.draw_meshes`.
- **Textured 3D materials** (`hemora.core` + `hemora.gpu`): per-object base color texture and tangent-space normal map via a material bind group (base texture, normal map, sampler); meshes without textures fall back to the GPU's 1x1 white / flat-normal textures. Tangents come from screen-space derivatives (`dpdx`/`dpdy`), so meshes only need position, normal, and UV. `MeshDraw.normal_scale` scales or disables the normal map.
- **glTF 2.0 / GLB loader** (`hemora.core`): parses binary `.glb` (JSON + BIN chunks) and text glTF JSON with an external or base64 `data:` buffer; reads `bufferViews`/`accessors` (float VEC2/VEC3, u8/u16/u32 indices, interleaved strides), builds `Mesh` primitives (flat normals when `NORMAL` is missing), flattens node hierarchies with matrix or TRS transforms, reads PBR materials (`baseColorFactor`, `baseColorTexture`, `normalTexture`, metallic/roughness), and decodes embedded PNG images (`decode_png`).
- **Scripting, both modes** (`hemora.script`): one shared IR (`Graph` of `Op` nodes with `next` pointers). **Code mode** builds graphs with `Builder` in Blood; **Node Code** loads the same graph from JSON (`std.json`) while editing, or from a compact binary asset (`encode_binary`/`decode_binary`: `HGR1` magic + little-endian payload scrambled with a rolling XOR keystream) when shipping. Both run through `step(graph, world)` each tick. Graphs saved by the editor include node canvas positions; older JSON without positions still decodes.
- **Editor shell** (`hemora.editor`): window layout with a top toolbar (title, mode, Undo, Redo, Play/Stop, save state, Save button), Hierarchy panel, Tools/Inspector panel (scene object details + selected graph node fields), Viewport panel, Console panel, Node Graph panel, and status bar. Draggable divider grips resize the Console/Viewport split and the Hierarchy/Tools split independently (the other panels and the column widths stay fixed). Bitmap ASCII font atlas (8x16 cells) drawn with the sprite pipeline; the 3D scene (or the play preview) is rendered inside the Viewport rect and the UI is composited on top in a second pass.
- **Node graph editor** (`hemora.editor`): click to select, drag to move (positions persist in JSON), drag from an output port onto another node to set its `next`, add `Move` / `Jump` nodes (auto-links from the selected node when it has no successor), delete nodes (rewires links, `Jump` targets, and entry), edit every op field with `-`/`+` buttons or by clicking the field row and typing a value (Enter applies, Esc cancels; numbers and `#rrggbb` colors are parsed and invalid values are rejected). Text fields support caret movement (**Left** / **Right** / **Home** / **End**), click-to-place-caret, **double-click word selection** (selects the whole numeric/hex token, including `.`, `-`, `_`), mouse-drag selection (press in the field row and drag across the text), keyboard selection (**Shift+arrows**, **Ctrl+A**), **Delete** / **Backspace**, and clipboard (**Ctrl+C** / **Ctrl+X** / **Ctrl+V**; with no selection, copy/cut act on the whole value). Arrow keys nudge the selected node when not editing. Undo/redo over JSON snapshots (toolbar buttons, **Ctrl+Z**, **Ctrl+Shift+Z** / **Ctrl+Y**, 64-step history), and Save to the graph JSON path.
- **Editor console** (`hemora.editor`): a Unity-style Console panel below the Viewport logs info, warning, and error messages with timestamps (`Loaded patrol.json (2 nodes)`, `Set dx = 2.25`, `Invalid dx - kept previous value`, `Save failed: ...`, graph validation errors and unreachable-node warnings). The header shows live error/warning/info counts; toolbar buttons clear the log, toggle **Info** / **Warn** / **Error** filters, and **Copy** the full log to the clipboard for an AI assistant. Clicking a message selects it, shows its timestamp, severity, and full text in the detail strip, and jumps to its source: messages tagged with a node/field (validation errors, invalid field values, edits) show `>` and open that node and field for editing when clicked. Scroll older messages with **Up** / **Down**, **PageUp** / **PageDown**, the mouse wheel over the Console, or the scrollbar; the view stays on the rows you are reading when new messages arrive, and toggling a filter returns to the newest message. The **Search messages...** field filters rows by case-insensitive substring (matching with the severity filters, with the header showing how many messages are shown); it supports typing, **Backspace** / **Delete**, **Left** / **Right** / **Home** / **End**, **Ctrl+V**, a small `x` clear button, **Enter** to leave the field, and **Esc** to clear then leave. Drag the grip on the Console's top edge to resize the Console and Viewport together (clamped so the Viewport keeps at least 160 px and the Console keeps room for one row). Messages are persisted to `out/hemora_console.log` whenever they change, and the MCP `console_read` tool reads that file so an agent can see what happened and fix the graph with `graph_edit`.
- **Play-in-editor preview** (`hemora.editor` + `hemora.gpu`): Play/Stop (button or **Space**) runs the live preview inside the Viewport panel, with a **View: 3D / 2D** toolbar button switching scenes:
  - **3D scene (default)**: six rigid-body actors built from three meshes — two textured, normal-mapped crates (`crate.glb`), two tinted cubes (`cube.obj`), and two tinted pyramids (`pyramid.obj`). 3D rigid-body physics runs every tick: gravity pulls actors onto a floor at y = -1.0, they bounce with restitution (coming to rest below a velocity threshold), a cylindrical arena wall reflects them, and actors collide as spheres with inverse-mass position correction and restitution impulses. Each actor has a quaternion orientation and world-space angular velocity integrated with `Quat.integrate`; contact friction uses the contact-point velocity (linear + angular), Coulomb clamping (`PREVIEW3D_FRICTION = 0.4`), and sphere inertia `2/5 m r^2`, and floor contact blends horizontal velocity into rolling spin `w = (v × up) / r`. The hero crate is kinematic (`inv_mass = inv_inertia = 0`) on the ground plane: entity 97's 2D position drives its world x/z, clamped to the arena wall when the graph moves the entity past it (tint still comes from the entity color), while gravity and floor bounce drive its y; it spins around Y and shoves and spins other actors through contact friction. The other five actors spawn above the floor with initial velocities and angular velocities, then bounce, roll, and collide on their own, viewed through a slowly orbiting camera. Rendered through the existing viewport-scissored 3D pass.
  - **2D scene**: the 96 deterministic bouncing sprites plus two scripted sprites (each with its own angular velocity, so they spin as they bounce), with entity 97 driven by the graph. The viewport camera is a `hemora.components.CameraRig` (damping 3.5, dead zone 36x20, zoom 1.0) that follows entity 97, clamped to a pan of 20% of the 320x180 world; the rig resets to the origin when play starts.
  Both simulations advance together in fixed 60 Hz steps, graph edits apply on the next tick, and Stop returns to the editor's 3D crate view.
- **Live development pipeline** (`hemora.live`): **dependency tracking** records file edges and computes transitive affected sets; WGSL `#include` directives are preprocessed with cycle/missing-file errors and the include list is stored as dependencies. **Incremental compilation** compiles graph JSON→HGR1, WGSL (preprocessed/validated), PNG→RGBA8, and OBJ→mesh, writing content-addressed artifacts and `build-cache.json`; a target is skipped only when source hash, dependency hashes, compiler version, and artifact hash all match. **Background compilation** runs graph/shader/texture/mesh/build jobs on an OS thread (`BackgroundCompiler.submit/poll/drain/close`, `defer bg.close()`). **Hot reload** watches a graph JSON plus optional packed `.hgr` alternative, compiles changes (synchronously or in the background), and queues them for the next tick boundary; invalid edits keep the last good graph. **Live runtime patching** applies queued graphs at tick boundaries while preserving the full `World`, logs added/removed/changed/relinked node counts, supports single-op live patches with rollback, and lets the editor apply external graph reloads without resetting its 2D/3D previews. **Asset hot reload** polls content hashes and returns versioned texture/mesh/glTF/graph updates; invalid edits keep the previous version and the app swaps GPU handles only on success. **Shader hot reload** tracks includes and swaps GPU pipelines through `Renderer.reload_sprite_shader`/`reload_mesh_shader`; built-in fallback sources live in `shaders/sprite.wgsl`, `shaders/mesh.wgsl`, and `shaders/common.wgsl`. **Persistent runtime state build cache** saves `WorldState` (including dead slots/free list) plus preview state and graph/asset/shader stamps to `<cache>/state.json`; snapshots resume only when the build fingerprint matches, and report why when stale. See [docs/live.md](docs/live.md) for architecture, references, and CLI/MCP usage.
- **Native Blood code hot reload** (`hemora.hotplay` + `hemora.native`): build the demo host with `blood build hemora.demo.main --export-rt --state-type hemora.hotplay.PlayState -o out/hemora_demo`. The host owns a `std.hot` box with `PlayState` (world, graphs, tick/time) and calls the active image's exported `hemora_hot_step` through a `dlopen`/`dlsym` shim. `NativeCodeReloader` fingerprints `.blood` sources under `pkg/` and `examples/demo/`, builds changed code in the background with `blood build hemora.hotplay.hemora_hot_step --dev --emit dylib --state-type hemora.hotplay.PlayState`, validates the `.state-abi.json` layout hash, and swaps images at a frame boundary while the state box keeps the simulation running. Images are cached under `<cache>/native/`; layout-changing edits are rejected with a clear error and keep the old image active. A normal (non-`--export-rt`) build has no sidecar, so the reloader disables itself and the demo steps in-process. See [docs/live.md](docs/live.md).
- **Components** (`hemora.components`, pure Blood): **Input** (`RawInput` snapshot + `InputMap` with key/mouse/axis-key/analog bindings and `pressed`/`down`/`released`/`axis`), **Events** (`EventBus` with wildcard topics and per-subscriber inboxes), **Effects** (timed shake/flash/fade with decayed offsets/alphas), **Localization** (locale tables, default fallback, JSON merge, locale/key listing), **Cinemachine-style camera rig** (`CameraRig` with exponential damping, dead zone, look-ahead, clamped zoom, offset, shake), **Animation** (7 easing curves, `Tween`, atlas `SpriteAnimation` with UV rects, `KeyframeTrack`), **Timer** (one-shot/repeating), and deterministic **Random** (SplitMix64). The demo uses `InputMap` + `Effects` for edge-triggered controls and camera shake; tests cover every module.
- **MCP server** (`hemora.mcp`): a provider-agnostic stdio Model Context Protocol server (`out/hemora_mcp`) that lets AI agents (Opencode, Claude Code, Cursor, Codex, custom agents) inspect, validate, edit, and pack Node Code graphs, simulate the 2D/3D physics preview headlessly, look up localization keys, read the editor console log (`console_read`), and query engine/component APIs. See [docs/mcp.md](docs/mcp.md); `opencode.json` and `.mcp.json` are checked in at the repo root.
- **CLI** (`hemora.cli`): build `out/hemora_cli` for terminal, CI, and scripting workflows. Commands cover project scaffolding (`new` with 2D/3D templates, workspace registration, `hemora.json` manifest, starter graph and shaders), incremental live builds (`build`), dependency queries (`deps`), shader validation (`shader`), runtime snapshot inspection (`state`), graph validation/packing (`graph validate`, `graph pack`), `blood check`/`blood test` wrappers, `run`, editor installation/launch (`install`, `editor`, `open` with `--graph` project support), module management (`modules list/add/remove`), environment diagnostics (`doctor`), shell completion generation (`completions bash|zsh|fish|powershell`), and the MCP server (`mcp`). Every command supports `--format text|json|tsv` (plus `--json`/`--tsv`), `--quiet`, `--` passthrough, and documented exit codes (0 success, 1 command failure, 2 usage/IO). See [docs/cli.md](docs/cli.md).
- **Platform** (`hemora.sdl`): SDL3 window and events, keyboard/mouse input, modifier state, SDL text input events, SDL3 audio stream playback; offline chiptune synthesis lives in `hemora.core`.
- **Apps**: `hemora.demo` (2D/3D demo) and `hemora.editorapp` (editor) with `--headless` / `--frames N` modes; the editor also has `--selftest` and `--play`.

## Using the packages in a game

```blood
namespace my_game

pub fn main() needs { std.sys.Stdio, std.sys.Fs, std.sys.Env } fails { std.sys.IoError } {
    provide { hemora.sdl.Sdl3, hemora.sdl.SdlShim, hemora.gpu.Wgpu, hemora.gpu.WgpuShim } {
        // hemora.core.World, hemora.core.Camera, hemora.core.FixedStep
        // hemora.gpu.Renderer.create_x11(display, xwindow, width, height)
        // hemora.sdl.create_window(c"Game", 640, 360)
    }
}
```

Package manifest for a game:

```blood
Package {
    name: "my_game"
    entry: "my_game.main"
    caps: [.Env, .Fs, .Stdio]
    deps: [
        Dep { name: "math", source: .Blood },
        Dep { name: "hemora.core" },
        Dep { name: "hemora.components" },
        Dep { name: "hemora.gpu", allow_ffi: true },
        Dep { name: "hemora.sdl", allow_ffi: true },
    ]
}
```

## Requirements (Linux)

| Need | Notes |
|---|---|
| [Blood](https://blood-lang.org) 0.0.28+ | `curl -fsSL https://blood-lang.org/install.sh \| sh` |
| Clang 19+ | Debian 13: `clang lld` |
| SDL3 development files | Debian 13: `libsdl3-dev` |
| wgpu-native v29 | `libwgpu_native.so` in `/usr/local/lib`; headers vendored in `pkg/gpu/vendor/include/webgpu/` |
| Vulkan driver | A GPU driver, or Mesa lavapipe (`mesa-vulkan-drivers`) for software rendering |
| X11 | `xvfb` for running windowed tests headlessly |
| ImageMagick + DejaVu Sans Mono | Only to regenerate the editor font atlas (`scripts/gen_font_atlas.sh`); the PNG is checked in |

`scripts/setup-linux.sh` installs the packages, fetches wgpu-native v29 into `/usr/local/lib`, and refreshes `pkg/gpu/vendor/include/webgpu/`. For Amp orbs, the committed `.agents/setup` script does the same non-interactively and idempotently: it installs any missing packages, pins Blood 0.0.28 (via the official installer) with `/usr/local/bin/blood`, and fetches wgpu-native v29 if absent.

## Quick start

```sh
blood test                              # workspace tests (core, gpu, sdl, script, components, live, hotplay, native, cli, mcp, editor): 115 tests
blood build hemora.demo.main -o out/hemora_demo
./out/hemora_demo                       # windowed demo (--live is the default)
./out/hemora_demo --frames 120          # windowed demo, exit after 120 frames
./out/hemora_demo --no-live --frames 120 # disable live hot reload and state cache
./out/hemora_demo --headless            # offscreen 512x288 render -> out/hemora_demo.ppm
blood run hemora.demo.main -- --headless

# native Blood code hot reload host: edit pkg/core, pkg/script, or pkg/hotplay while running
blood build hemora.demo.main --export-rt --state-type hemora.hotplay.PlayState -o out/hemora_demo
./out/hemora_demo

blood build hemora.mcp.main -o out/hemora_mcp   # MCP server for AI agents (see docs/mcp.md)
blood build hemora.cli.main -o out/hemora_cli   # Hemora CLI (see docs/cli.md)
./out/hemora_cli new games/mygame --template 2d # scaffold and register a game project
./out/hemora_cli build games/mygame --json      # CI-friendly incremental build report
./out/hemora_cli doctor --json                  # check blood, clang, and built binaries
./out/hemora_cli completions bash               # shell completion script (bash/zsh/fish/powershell)
```

Run the demo from the repository root so it can load `examples/demo/assets/*.png`. 3D demo modes:

```sh
./out/hemora_demo --3d --headless     # offscreen 512x288 3D render -> out/hemora_3d.ppm
./out/hemora_demo --3d --frames 120   # windowed rotating cube + pyramid scene
```

Demo assets live in `examples/demo/assets/`: sprite PNGs, `cube.obj`, `pyramid.obj`, `patrol.json` (the editable Node Code graph), and `patrol.hgr` (the packed binary graph the demo prefers when present; regenerate it with `hemora_editor --pack-graph examples/demo/assets/patrol.json examples/demo/assets/patrol.hgr`). 2D controls: **Space** spawns a sprite at the mouse, **R** removes the last spawned sprite, **Esc** or the window close button quits.

### Editor

```sh
blood build hemora.editorapp.main -o out/hemora_editor
./out/hemora_editor                    # interactive 1280x720 editor window (--live is the default)
./out/hemora_editor --play             # start with the 3D play preview running
./out/hemora_editor --play2d           # start with the 2D play preview running
./out/hemora_editor --no-live          # disable hot reload, asset/shader reload, background compile, and state resume
./out/hemora_editor --play2d --cache-dir .hemora/editor  # explicit cache directory
./out/hemora_editor --headless         # offscreen editor frame -> out/editor.ppm
./out/hemora_editor --headless --play  # offscreen 3D play-preview frame -> out/editor_play.ppm
./out/hemora_editor --headless --play2d # offscreen 2D play-preview frame -> out/editor_play2d.ppm
./out/hemora_editor --selftest         # scripted drag/edit/undo/redo/play/save/reload check
./out/hemora_editor --pack-graph examples/demo/assets/patrol.json examples/demo/assets/patrol.hgr
./out/hemora_editor --frames 120       # windowed editor, exit after 120 frames
```

Shared shader sources live in `shaders/` (`sprite.wgsl`, `mesh.wgsl`, `common.wgsl`, included via `#include "common.wgsl"`); missing or invalid files fall back to the built-in WGSL constants.

Editor assets live in `examples/editor/assets/`:

- `font.png` — 128x96 bitmap atlas (16x6 cells of 8x16) generated by `scripts/gen_font_atlas.sh` from DejaVu Sans Mono.
- `crate.glb` — 1x1x1 crate with a procedural base-color texture and matching normal map embedded as PNGs, generated by `scripts/gen_crate_glb.py`.

Editor controls: click a Hierarchy row to select a scene object; click a graph node to select it; drag nodes to move them; drag from a node's right output port onto another node to link `next`; use the `+ Move`, `+ Jump`, `Delete`, and `Save` buttons; edit the selected node's fields with the `-` / `+` buttons or by clicking a field row and typing a value (**Enter** applies, **Esc** cancels, **Left** / **Right** / **Home** / **End** move the caret, **double-click** a word in a field to select it, drag the mouse across a field to select, **Shift+arrows** select, **Ctrl+A** selects all, **Ctrl+C** / **Ctrl+X** / **Ctrl+V** copy/cut/paste); arrow keys nudge the selected node when not editing; **Delete** removes it; **Ctrl+Z** / **Ctrl+Shift+Z** (or **Ctrl+Y**) undo and redo, also available as toolbar buttons; **Play** / **Space** toggles the live preview, **View: 3D / 2D** switches the play scene, and **Stop** returns to the edit viewport; **Esc** quits. **Save** writes the graph JSON (including node positions) to `examples/demo/assets/patrol.json`, the same file the demo loads as Node Code.

Editor controls (console): **Clear** empties the Console; **Info** / **Warn** / **Error** toggle severity filters (and reset to the newest message); **Copy** copies every message (with timestamps and severity) to the clipboard; clicking a message shows its details and jumps to its node/field when it has a target (the row is marked `>` and the detail strip shows `-> node N field M`); **Up** / **Down**, **PageUp** / **PageDown** (when not typing in a field), and the mouse wheel over the Console scroll the backlog, with a scrollbar when the log is longer than the window. Click the **Search messages...** field and type to filter rows case-insensitively (**Backspace** / **Delete**, **Left** / **Right** / **Home** / **End**, **Ctrl+V** paste; **Enter** leaves the field; **Esc** clears the query, then leaves the field on a second press; the `x` button clears it with the mouse); the query combines with the severity filters and resets scrollback to the newest match. Drag the grip on the Console's top edge to resize the Console and Viewport together, or the grip between Hierarchy and Tools to resize those two panels (Hierarchy keeps at least 112 px and Tools at least 240 px). The editor writes the full log (independent of filters and search) to `out/hemora_console.log` on every change, and an AI agent can read it with the MCP `console_read` tool.

AI agent access: build `out/hemora_mcp` and point any MCP client at it; `opencode.json` (Opencode 2) and `.mcp.json` (Claude Code, Cursor, Copilot CLI) are checked in, and `docs/mcp.md` lists every tool and config format.

Headless windowed run (CI / servers):

```sh
xvfb-run -a env SDL_VIDEODRIVER=x11 SDL_AUDIODRIVER=dummy \
  VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
  ./out/hemora_demo --frames 120
```

## Architecture notes

**Why a C shim?** Blood's FFI has no address-of for nested descriptor arrays, cannot pass C function pointers to wgpu callbacks, and rejects `mut` out-structs containing handles. `pkg/gpu/wgpu_shim.c` (~500 lines) covers those cases: synchronous adapter/device/buffer-map trampolines, surface-from-Xlib, format pick, pipeline/render-pass/shader-module/material bind group descriptor assembly, and `next_texture`. Everything else (instance, buffers, textures, passes, copies, submit, present, readback) is driven from Blood. `pkg/sdl/sdl_shim.c` is ~15 lines for keyboard state and error strings.

**Linear renderer:** `hemora.gpu.Renderer` is a `linear` struct, so every code path must consume it with `Renderer.close()`, which releases the pipelines, surface, and GPU context.

**Editor frame:** `Renderer.draw_editor_frame` (and `Gpu.render_editor_offscreen`) records two render passes in one command buffer: a depth-tested 3D pass with its viewport/scissor set to the Viewport panel's content rect, then a 2D sprite pass with `loadOp = Load` that draws the UI on top. The UI draw list is built as white quads first, then glyph quads, so the renderer's per-texture batching paints text over panels.

**Normal mapping without tangents:** the mesh shader builds a cotangent frame from screen-space derivatives of world position and UV. WebGPU's `dpdy` points down the framebuffer, which flips both axes of the usual GL-style frame, so the shader negates `T` and `B`; glTF normal maps use +Y up, so the sampled normal's Y is negated against the +v (image-down) bitangent. `scene.params.x` scales the normal map.

**wgpu-native v29 notes:** `wgpuInstanceWaitAny` is an unimplemented stub; adapter/device callbacks fire synchronously inside the request calls, and buffer-map completion fires during `wgpuDevicePoll`. `SDL_PollEvent(NULL)` leaves events queued, so the frame loop uses `SDL_PumpEvents` plus a real event struct. `copyTextureToBuffer` needs a 256-byte-aligned row pitch (512x288 and 1280x720 satisfy it).

## Shipping and code protection

Every Blood build is ahead-of-time compiled through LLVM to native machine code; there is no bytecode VM or JIT layer like Unity's Mono. Release builds (`blood build <entry>`, the default without `--dev`) also strip symbols and debug info. `scripts/package-release.sh <entry> <output>` pins `--release --opt 3 --lto full`, strips the binary, and fails if a symbol table or debug section survives:

```sh
scripts/package-release.sh hemora.editorapp.main out/release/hemora_editor
scripts/package-release.sh hemora.demo.main out/release/hemora_demo
```

This is the same kind of protection Unity gets from IL2CPP and Unreal gets from shipping compiled C++: it raises the cost of reading your game, and it is not a security boundary. Native code can still be disassembled, and string literals stay in the binary. In a release build of the editor, `nm` reports no symbols and `readelf` shows no `.symtab` or `.debug_*` sections, yet `strings` still finds asset paths and hundreds of panic source locations (`pkg/editor/preview.blood:176`). Unity's IL2CPP has the same shape: it is a compiler, not a security feature, and its `global-metadata.dat` is readable in nearly all shipped games ([USENIX Security 2022](https://www.usenix.org/system/files/sec22-zuo.pdf)); encrypting or obfuscating that metadata raises the bar against off-the-shelf dumpers but does not stop a determined analyst ([Sharp Edges](https://sharpedges.dev/il2cpp-metadata-encryption), [Guardsquare](https://www.guardsquare.com/blog/securing-unity-games-dexguard-and-ixguard-how-it-works)).

For Node Code, the script asset is the remaining plaintext piece. `hemora.script.encode_binary` writes a compact `HGR1` binary asset with a scrambled payload; the editor packs JSON into it with `--pack-graph`, and `hemora.demo` loads `patrol.hgr` before `patrol.json`. This is obfuscation, not encryption (the decoder ships in `hemora.script`), so keep real secrets on the server and treat anything shipped to players as inspectable.

## Roadmap

- 3D: box/capsule colliders and mesh collision, shadow maps, frustum culling, PBR metallic/roughness shading, alpha-blended materials, glTF animations/skins/cameras, JPEG/WebP images, external `.bin` buffers resolved automatically
- Editor: multiple graphs/scenes, asset browser, viewport camera controls, larger font sizes, panel resizing, play preview with box/mesh colliders, and more glTF meshes
- Script ops with conditionals, variables, and timers
- MCP: resources/prompts for engine docs and assets, preview screenshots, and a `project_check` tool that runs `blood check`
- Components: 2D entity-entity collision impulses, scene/state machine, audio mixer, save system
- Multiple audio voices, music streaming, volume control
- Input action mapping and gamepad support via SDL3
- Window resize handling and Wayland/macOS/Windows surface sources (replacing the X11-only `Renderer.create_x11`)

## Known limitations

- X11 only (Wayland/macOS/Windows need additional surface sources and SDL window properties).
- 2D: one bind group per texture; per-item UV sub-rects are supported, but mipmaps are not. One vertex buffer per frame (batched draw calls per texture). 2D rigid bodies have rotation, impulses, and torque, but `World` has no entity-entity collision solver (only arena bounce) and inertia is unit for every entity.
- 3D: one directional light, Lambert lighting (glTF metallic/roughness factors are parsed but not shaded), no shadows, no frustum culling, one uniform block per object (256-byte stride), depth format `Depth32Float`, model normals assume uniform scale.
- glTF loader: triangles only, a single buffer, embedded PNG images only (no external image URIs, no JPEG), no sparse accessors, no animations/skins/cameras/lights.
- Scripts: linear node chains plus `Jump`, no conditionals/variables/timers yet, and at most 64 nodes execute per tick. Binary graph assets use a fixed XOR keystream, so they are obfuscation rather than encryption.
- MCP: tools only (no resources/prompts), synchronous file access relative to the server's working directory, `preview_simulate` capped at 3600 ticks; it does not compile or run `blood` itself.
- Components: `hemora.components` is a pure-Blood library (no FFI); `RawInput` must be filled from the platform layer (`hemora.sdl` or a custom backend), `Localization` has no pluralization/formatting yet, and `CameraRig` is 2D only.
- Editor: ASCII-only 8x16 bitmap font, fixed 1280x720-friendly layout (the Console/Viewport and Hierarchy/Tools splits resize; panel widths and the Node Graph stay fixed), node positions are clamped to the graph canvas, and one graph at a time. The Console defaults to 5 rows at 720p (newest at the bottom; resizable from 96 px up to leaving 160 px for the Viewport) with row-step scrollback (**Up** / **Down**, **PageUp** / **PageDown**, mouse wheel, scrollbar), a 40-character case-insensitive search field, and relative timestamps; its log file is overwritten by the editor. Typed fields accept up to 16 printable ASCII bytes (numbers or `#rrggbb` / `#rrggbbaa` colors); selection works with double-click words, mouse drag, or Shift+arrows, and the clipboard shim truncates at 512 bytes. Undo/redo keeps the last 64 JSON snapshots. The 3D play preview uses sphere colliders (a per-actor radius) with gravity, floor/wall restitution, floor friction, contact friction, quaternion rotation, and rolling: there is no box/capsule collision, no collision against scene meshes, and angular response uses a solid-sphere inertia tensor. The hero's x/z stays graph-driven rather than force-driven, the cube/pyramid actors are untextured OBJ meshes with flat normals, and all actors reuse the three loaded meshes.
- PNG decoder handles non-interlaced 8-bit images only (no 16-bit, no Adam7).
- Live pipeline: file watching is content-hash polling (not OS inotify/FSEvents; native source scans are throttled to every 200 ms), background compilation runs one job at a time on one OS thread, and WGSL validation is a CPU pre-check plus wgpu compilation. `--live` is the default for windowed demo/editor runs (`--no-live` disables it). Hot reload covers graph scripts, assets, and shaders in both apps, plus native Blood engine-code images in the 2D demo `--export-rt` host (`hemora.hotplay`/`hemora.native`); images that change the state layout are rejected until the host is rebuilt, and the editor's preview engine code is not yet wired to the native reloader. Cache directories default to `.hemora/<app>` and are disposable.
- CLI: `hemora new` scaffolds projects inside the engine checkout (Blood workspace members) and registers them in `workspace.blood`; `modules add/remove` regenerate `package.blood` from `hemora.json`; `open` launches the editor from the engine root with the project's graph via `--graph` while editor assets still come from the engine checkout. `run`/`check`/`test`/`install` require `blood` on PATH and Clang for builds. See [docs/cli.md](docs/cli.md).
- Linux-only FFI link blocks in the package manifests.

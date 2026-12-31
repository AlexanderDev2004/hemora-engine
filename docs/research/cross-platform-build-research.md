# Cross-Platform Build System Research

This document records the external research that informed the Hemora cross-platform
build system (`hemora.build`). It separates facts verified in official documentation
from engineering assumptions made for this repository. Sources were consulted in
December 2026; documentation URLs are listed inline and in the reference index.

## Scope and method

Hemora is a Blood-language engine compiled ahead of time through LLVM, with
wgpu-native (Vulkan/D3D12/Metal backends through WebGPU), SDL3, and a pure-Blood
2D/3D core. Its build system needs to:

1. turn one game project into native or packaged output for several targets;
2. validate the host/target toolchain and SDK before compiling;
3. compile assets and shaders incrementally with a target-aware cache;
4. parallelize independent work without making results nondeterministic;
5. keep platform-specific concerns isolated and never claim unverified platform support.

The research compared six game engines and the common compiler/build technologies
listed in the brief. Findings below are grouped by architectural concern, followed by
the decision taken for Hemora.

## 1. Cross-compilation: host, target, triple, sysroot

Clang describes a target triple as `<arch><sub>-<vendor>-<sys>-<env>` and requires
`-target <triple>` to produce code for a different architecture. It also documents
that `--sysroot`, `-I`, and `-L` are needed because a cross-compiler's headers and
libraries may not share one directory layout
([Clang CrossCompilation](https://clang.llvm.org/docs/CrossCompilation.html)).
LLD is a drop-in, multi-architecture linker whose ELF port is always built as a
cross-linker, and it supports ELF, PE/COFF, Mach-O, and WebAssembly
([LLD documentation](https://lld.llvm.org/)). LLVM's own cross-build guide uses a
Debian sysroot plus a CMake toolchain file (`CMAKE_SYSROOT`, compiler target, LLD)
([How to cross-compile Clang/LLVM](https://www.llvm.org/docs/HowToCrossCompileLLVM.html)).

Rust/Cargo expresses the same model with target triples and per-target linkers in
`.cargo/config.toml`; `build.target` accepts any target in `rustc --print target-list`,
and `target.<triple>.linker` selects the linker
([Cargo configuration](https://doc.rust-lang.org/cargo/reference/config.html)).
Bevy's documentation recommends `lld` and per-target Cargo configuration for faster
linking, and `sccache` when sharing build artifacts across target directories or
containers ([Bevy fast compiles](https://bevy.org/learn/book/development-practices/fast-compiles),
[Bevy setup](https://bevyengine.org/learn/book/getting-started/setup)). Community
tooling shows the practical patterns: `rustup target add` plus a cross linker for
GNU targets, `cargo-xwin` for Windows MSVC SDKs, and containers for reproducible
Linux builds ([bevy-build-release](https://github.com/briancain/bevy-build-release)).

CMake makes cross-compilation explicit through toolchain files that set
`CMAKE_SYSTEM_NAME`, compilers, `CMAKE_SYSROOT`, and find-root policies
([CMake cross-compiling](https://cmake.org/cmake/help/book/mastering-cmake/chapter/Cross%20Compiling%20With%20CMake.html),
[cmake-toolchains(7)](https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html)).
O3DE uses CMake for both engine and projects, with a host toolchain for editor/tools
and a target toolchain for the game; supported toolchains are Visual Studio on
Windows, Clang/LLVM on Linux, Xcode on Apple platforms, and Android Clang/LLVM
([O3DE Configure and Build](https://docs.o3de.org/docs/user-guide/build/configure-and-build),
[O3DE Build](https://docs.o3de.org/docs/user-guide/build)).

Stride documents host and target platforms separately: Windows, Linux, and macOS as
development hosts (with partial support for some), and Windows, Linux, macOS, Android,
and iOS as target platforms, with platform-specific project packages for entry points
([Stride platforms](https://doc.stride3d.net/latest/en/manual/platforms/index.html)).
Its MSBuild SDK separates `StrideHostPlatform` (what runs the build/asset compiler)
from `StridePlatform`/`StridePlatforms` (what the game targets), and its native C++
projects can select MSVC or Clang/LLD
([Stride SDK guide](https://github.com/stride3d/stride/blob/master/docs/build/SDK-GUIDE.md)).

**Hemora decision.** Blood already accepts `--target <triple>` and invokes Clang/LLD;
the build system models targets as explicit registry entries with OS, architecture,
ABI, triple, toolchain requirement, package format, graphics backends, and honest
support status. Host and target are separate concepts. Cross targets fail during
toolchain validation with actionable guidance unless the required sysroot/SDK is
present; Blood is never allowed to silently link with host libraries.

## 2. Build orchestration and dependency graphs

Unity documents an incremental player build pipeline that rebuilds only changed parts
of an application, including content, code compilation, compression, and signing
([Unity building introduction](https://docs.unity.com/en-us/engine/6000.7/manual/building-and-publishing/building-introduction)).
Unity's engineering blog describes the Bee build system: build programs generate a
graph of build nodes and commands, store it in a `.dag.json`, and `bee_backend`
checks which input files changed to decide which nodes rebuild. It explicitly notes
that Unity's data build layout limited full incrementality and that Addressables
replaced that path with independently built AssetBundles
([Unity incremental build pipeline](https://unity.com/blog/engine-platform/accelerating-player-builds-with-incremental-build-pipeline),
[Unity AssetBundles](https://docs.unity.com/en-us/engine/6000.6/manual/assets-and-media/assets-managing-runtime/assetbundles-section/asset-bundles-intro)).

Unreal Engine's UnrealBuildTool (UBT) manages compilation across build configurations;
modules declare dependencies in `.build.cs` files and targets in `.target.cs` files
([UBT](https://dev.epicgames.com/documentation/unreal-engine/unreal-build-tool-in-unreal-engine),
[UBT targets](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-build-tool-target-reference)).
The Automation Tool's `BuildCookRun` command sequences Build, Cook, Stage, Package,
Deploy, and Run; packaging can be driven from the editor or the command line
([Unreal build operations](https://dev.epicgames.com/documentation/unreal-engine/build-operations-cooking-packaging-deploying-and-running-projects-in-unreal-engine),
[Unreal packaging](https://dev.epicgames.com/documentation/unreal-engine/packaging-your-project)).

Godot uses SCons. Its documentation explains the choice partly because Godot can be
compiled for many platforms and developers need to build several platforms or targets
at the same time without reconfiguring
([Godot build system](https://docs.godotengine.org/en/stable/engine_details/development/compiling/introduction_to_the_buildsystem.html),
[Godot FAQ](https://docs.godotengine.org/en/stable/about/faq.html)). Exporting a game
uses installed export templates and per-platform presets; missing SDKs are reported
before export proceeds
([Godot exporting projects](https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html)).

Bazel models builds as a dependency DAG of actions with explicitly declared inputs,
output names, command lines, and environment variables. Remote caching stores action
results (action cache) and output contents (content-addressable store), and disk cache
shares artifacts across checkouts
([Bazel dependencies](https://bazel.build/concepts/dependencies),
[Bazel remote caching](https://bazel.build/remote/caching)). Ninja evaluates a
file-dependency graph and runs only commands needed to make targets up to date
([Ninja manual](https://ninja-build.org/manual.html)).

Stride's asset build pipeline uses build steps that run in parallel, with a command
database keyed by input URL and hashed command parameters, and records generated
output hashes so later commands can reuse them
([Stride build pipeline](https://doc.stride3d.net/latest/en/manual/engine/build-pipeline.html)).

**Hemora decision.** The orchestrator runs an explicit phase pipeline (validate,
toolchain, assets, native compile, package, done) and builds a project dependency
graph from workspace `package.blood` files, project sources, asset targets, and
recorded shader includes. The graph produces a deterministic topological order and
an affected-node closure for `deps`/watch. Native compilation is cached by a
content-addressed key derived from the source closure; asset compilation reuses the
existing `hemora.live` incremental compiler with target/profile-scoped cache
directories. The full Bazel-style remote execution service is out of scope; the
local cache is designed so a remote CAS can be layered on later.

## 3. Toolchain and SDK management

Unity requires a platform-specific build support module for each target and reports
missing modules before building
([Unity building introduction](https://docs.unity.com/en-us/engine/6000.7/manual/building-and-publishing/building-introduction)).
Godot requires export templates and platform SDKs; its export menu refuses to export
until missing pieces are installed
([Godot exporting projects](https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html)).
O3DE lists required host/target toolchains and platform prerequisites per platform
([O3DE prerequisites](https://docs.o3de.org/docs/welcome-guide/requirements/)).

The Android NDK defines four supported ABIs: `armeabi-v7a`, `arm64-v8a`, `x86`, and
`x86_64`, and documents Clang target triples such as `aarch64-linux-android` and
`x86_64-linux-android` ([Android ABIs](https://developer.android.com/ndk/guides/abis),
[NDK other build systems](https://developer.android.com/ndk/guides/other_build_systems)).
The NDK recommends its CMake toolchain file and notes CMake builds one ABI at a time
([NDK CMake](https://developer.android.com/ndk/guides/cmake.html)). Blood's own
Android support requires a complete NDK (Clang, `ld.lld`, sysroot headers, and API 28
`crtbegin_so.o`), which matches the toolchain check implemented in `hemora.build`.

Apple SDKs cannot be redistributed; macOS/iOS targets require a Mac host with Xcode
command line tools, as reflected by Blood's own requirement to build Apple targets on
macOS and by Stride's platform guidance
([Stride platforms](https://doc.stride3d.net/latest/en/manual/platforms/index.html)).
For Windows, Blood targets `x86_64-pc-windows-msvc` / `aarch64-pc-windows-msvc` and
needs MSVC CRT and Windows SDK import libraries; on non-Windows hosts the documented
approach is a clang wrapper pointing at an SDK (for example downloaded with `xwin`),
or building on Windows with Visual Studio Build Tools
([Bevy fast compiles](https://bevy.org/learn/book/development-practices/fast-compiles),
[bevy-build-release](https://github.com/briancain/bevy-build-release)).

Console development is gated. Epic's console guide states that Xbox, PlayStation, and
Nintendo console resources are gated behind registered developer programs and NDAs,
and points to ID@Xbox, PlayStation Partners, and Nintendo Developer registration
([Epic console development](https://dev.epicgames.com/community/learning/knowledge-base/B9xk/getting-started-with-console-development-for-unreal-engine-and-epic-online-services)).
Microsoft's SDK access page similarly states that access to secured Xbox GDK and
console SDKs requires registered developer authorization
([Xbox secured SDK access](https://docs.xbox.com/services/playfab/sdks/request-access-for-sdks-samples)).
Meta Quest native development uses Android plus the Khronos OpenXR Android loader and
an Android manifest intent filter with the `org.khronos.openxr.intent.category.IMMERSIVE_HMD`
category; Meta documents the loader version requirement and Android build setup
([Meta OpenXR](https://developers.meta.com/horizon/documentation/native/android/mobile-openxr),
[Meta mobile SDK](https://developers.meta.com/horizon/documentation/native/android/mobile-intro)).
Android XR likewise documents OpenXR and manifest requirements
([Android XR OpenXR](https://developer.android.com/develop/xr/openxr)).

**Hemora decision.** `detect_toolchain` probes Blood, Clang, LLD, WASM tools, sysroots,
Windows SDK indicators, Apple SDK availability, and Android NDK layout, returning
required vs optional checks with actionable hints. Console and XR targets are present
in the registry for planning, but are marked `blocked-by-sdk` or `research-required`
and are rejected before compilation. No SDK paths are hardcoded beyond standard
environment variables and conventional SDK layouts.

## 4. Incremental builds, content-addressed caching, and reproducibility

Unity's Bee checks input file changes against a build graph; Stride's asset pipeline
hashes command parameters and generated outputs; Bazel uses action hashes plus a
content-addressable store; Cargo documents its target/build directory cache and
supports compiler wrappers such as `sccache` for cross-target reuse
([Unity incremental pipeline](https://unity.com/blog/engine-platform/accelerating-player-builds-with-incremental-build-pipeline),
[Stride build pipeline](https://doc.stride3d.net/latest/en/manual/engine/build-pipeline.html),
[Bazel remote caching](https://bazel.build/remote/caching),
[Cargo build cache](https://doc.rust-lang.org/cargo/reference/build-cache.html)).
The common requirements are: hash actual inputs, record every dependency, include
compiler/toolchain identity in the cache key, separate caches by target/configuration,
verify cached artifacts before reuse, and never reuse incompatible outputs.

Reproducible-builds.org standardizes `SOURCE_DATE_EPOCH` for build tools to use as a
deterministic timestamp ([SOURCE_DATE_EPOCH](https://reproducible-builds.org/docs/source-date-epoch),
[deterministic build systems](https://reproducible-builds.org/docs/deterministic-build-systems)).
LLVM's engineering blog explains that deterministic builds require deterministic
tools, complete dependency declarations for incremental determinism, and outputs that
do not depend on checkout/build paths; it also recommends pinning compiler, linker,
and SDK versions ([Deterministic builds with clang and lld](http://blog.llvm.org/2019/11/deterministic-builds-with-clang-and-lld.html)).
Docker's documentation shows `SOURCE_DATE_EPOCH` used to normalize timestamps in
exported artifacts ([Docker reproducible builds](https://docs.docker.com/build/building/reproducible-builds)).

**Hemora decision.** The native cache key includes the build-system version, target,
profile, entry, name, LTO flag, Blood compiler version, toolchain fingerprint, and a
BLAKE3 hash of the sorted source-file closure (project package plus transitive
workspace dependencies). The cache stores the artifact by key and verifies its
content hash before reuse. Asset caches live under
`<cache>/targets/<target>/<profile>/assets` and use the existing `hemora.live`
compiler (source hash + dependency stamps + compiler version + artifact hash).
Deleted files change the sorted file list and therefore the key; configuration,
profile, or toolchain changes change the key. Tar and ZIP writers sort entries and
use fixed timestamps (`SOURCE_DATE_EPOCH` for tar, 1980-01-01 for ZIP), zero uid/gid,
and no user names. We do not claim the Blood compiler itself produces bit-identical
binaries across build paths; that would require compiler-level verification.

## 5. Parallel build execution

Ninja, Bazel, Godot's SCons build, and Stride's Builder all schedule independent
actions concurrently while preserving dependency ordering
([Ninja manual](https://ninja-build.org/manual.html),
[Bazel dependencies](https://bazel.build/concepts/dependencies),
[Godot FAQ](https://docs.godotengine.org/en/stable/about/faq.html),
[Stride build pipeline](https://doc.stride3d.net/latest/en/manual/engine/build-pipeline.html)).
The design risk is nondeterminism: output order, shared cache writes, and failure
propagation must not depend on which worker finishes first. Bazel solves this with
declared actions and content-addressed outputs; Unity's Bee backend computes a DAG
and schedules nodes with dependency checks.

**Hemora decision.** Independent asset targets are sorted deterministically and
round-robin sharded across up to `--jobs` workers (capped at 16 shards) using
`std.tasks.for_n_bounded`, which preserves index order. Each shard writes to its own
cache file while sharing a content-addressed artifact directory; the main thread
merges shard caches in shard order after all workers finish. Reports and cache
contents are therefore independent of thread completion order. `--jobs` is validated
to 1..32. Native compilation remains one Blood invocation (Blood itself parallelizes
internally); packaging depends on the binary and all asset outputs. Cancellation is
checked at phase and scheduling boundaries and returns a structured cancelled result.

## 6. Platform abstraction and graphics/shader pipelines

Hemora already separates pure-Blood logic (`hemora.core`, `hemora.script`,
`hemora.components`) from platform layers: `hemora.sdl` owns window/input/audio FFI,
`hemora.gpu` owns wgpu-native bindings, `hemora.live` owns hot reload/build caches,
and `hemora.native` owns `dlopen` hot images. Stride and Godot similarly isolate
platform-specific entry points and use graphics-API multi-targeting
([Stride platforms](https://doc.stride3d.net/latest/en/manual/platforms/index.html),
[Stride SDK guide](https://github.com/stride3d/stride/blob/master/docs/build/SDK-GUIDE.md),
[Godot FAQ](https://docs.godotengine.org/en/stable/about/faq.html)).

Shaders: WGSL is the W3C WebGPU shading language
([WGSL specification](https://www.w3.org/TR/WGSL/)). wgpu uses naga, a shader
translator that reads WGSL/SPIR-V/GLSL and writes WGSL, SPIR-V, MSL, HLSL, and GLSL
([naga crate](https://crates.io/crates/naga),
[wgpu naga README](https://github.com/gfx-rs/wgpu/blob/trunk/naga/README.md)).
Because Hemora's renderer is wgpu-native, one WGSL source is parsed/validated and
translated by the backend at pipeline creation time; an offline GLSL/HLSL/SPIR-V
cross-compilation step is not required for the current backends. Other engines use
different pipelines: Godot's Web export requires Emscripten and WebGL 2, and its docs
note WebGPU is not supported by Godot's Forward+/Mobile renderers
([Godot compiling for web](https://docs.godotengine.org/en/stable/engine_details/development/compiling/compiling_for_web.html),
[Godot exporting for web](https://docs.godotengine.org/en/stable/tutorials/export/exporting_for_web.html)).
The shader compiler survey documents alternatives (Tint, glslang+SPIRV-Tools,
DXC, Slang, FXC, Metal compiler) and notes translation costs and language gaps
([Shader compiler survey](https://bkaradzic.github.io/posts/ideal-shader-compiler),
[glslang](https://github.com/KhronosGroup/glslang)).

Textures: KTX 2.0 is a Khronos container with Basis Universal supercompression
(ETC1S/BasisLZ and UASTC, optionally Zstandard), and `KHR_texture_basisu` lets glTF
reference KTX2 textures that are transcoded at runtime to GPU formats
([KTX 2.0 spec](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html),
[KTX developer guide](https://github.com/KhronosGroup/3D-Formats-Guidelines/blob/main/KTXDeveloperGuide.md),
[KHR_texture_basisu](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_texture_basisu/README.md),
[Basis Universal](https://github.com/BinomialLLC/basis_universal)). Hemora currently
decodes PNG to RGBA8 and OBJ/glTF to meshes; KTX2/Basis transcoding, mipmaps,
audio conversion, and mesh optimization are not implemented. The asset pipeline is
therefore target-scoped and cache-aware, while codec work remains a documented
extension point.

**Hemora decision.** Keep WGSL as the single shader source for wgpu-native; validate
and preprocess includes in the asset pipeline and record include dependencies.
Expose target-scoped asset caches and package compiled/source assets. Document KTX2,
audio, and model optimization as future work rather than pretending they exist.

## 7. Packaging, signing, and deployment

Unreal's BuildCookRun stages cooked content and packages it into the platform's
native distribution format before deploying; Godot uses export presets and templates
and supports `--export-release`/`--export-debug` from the command line
([Unreal packaging](https://dev.epicgames.com/documentation/unreal-engine/packaging-your-project),
[Godot command line](https://docs.godotengine.org/en/stable/tutorials/editor/command_line_tutorial.html)).
Unity Build Automation builds for multiple platforms in the cloud and uploads
artifacts; credentials are used for Android, iOS, macOS, and UWP signing
([Unity Build Automation](https://docs.unity3d.com/en-us/build-automation/),
[Unity Build Automation CLI](https://docs.unity.com/en-us/unity-cli/cli-build-automation/command-reference)).

Android: APKs are installable and must be signed; AABs are a publishing format that
Google Play (or bundletool) converts to APKs and cannot be installed directly. Signing
uses `apksigner` for APKs and `jarsigner` for AABs; `zipalign` aligns APKs, and `adb
install` deploys APKs
([Android build from command line](https://developer.android.com/build/building-cmdline),
[About app bundles](https://developer.android.com/guide/app-bundle),
[App signing](https://developer.android.com/studio/publish/app-signing),
[APK signing schemes](https://source.android.com/docs/security/features/apksigning)).
WebAssembly toolchains include Emscripten's CMake toolchain and `emcc`
([Emscripten CMake](http://emscripten.org/docs/compiling/CMake.html),
[Emscripten WebAssembly](https://emscripten.org/docs/compiling/WebAssembly.html)),
while Blood targets WASI directly with `wasm32-wasip1` and exports cdylibs for
`wasm32-unknown-unknown` with `--emit cdylib --export-memory` (Blood FFI guide, built
into the compiler).

**Hemora decision.** Linux/macOS packages are deterministic tar archives containing
`bin/<name>`, runtime `assets/`/`shaders/`, and `hemora-build.json`. Windows uses a
deterministic stored ZIP. Web bundles include the wasm module, a generated Node WASI
runner (`run.mjs`), `index.html`, `package.json`, and a ZIP archive; browser target
bundles include a generated `loader.js` that instantiates exported cdylib functions.
Android currently stages a native binary, manifest template, and assets and reports
honestly that APK assembly/signing is not implemented; deploy refuses to pretend a
staged directory is an installable APK. Consoles and OpenXR remain gated.

## 8. Recommendations adopted for Hemora

| Decision | Alternatives considered | Why selected for Hemora |
|---|---|---|
| Dedicated `hemora.build` package with target registry | Hard-coded CLI switch statements; external CMake/Ninja | Keeps orchestration typed and testable in Blood, reuses `hemora.live` caches, no new external dependency, extensible registry entries |
| Explicit target triples and toolchain probes | Let Blood/Clang fail at link time | Actionable preflight errors (sysroot/SDK/NDK hints), prevents accidental host linking, enables `doctor`/`toolchain check` |
| Content-addressed native cache keyed by source closure | Time stamps / always rebuild | Detects changed and deleted files, config/toolchain changes, avoids rebuilding unrelated packages (closure excludes packages the project does not depend on) |
| Target/profile-scoped asset caches via `hemora.live` | One shared asset cache | Satisfies cache separation by target/profile; reuses proven dependency/include tracking and atomic writes |
| Deterministic parallel sharding with ordered merge | Unordered worker writes | Reproducible reports/cache; `for_n_bounded` preserves order and bounds concurrency |
| WGSL single source through wgpu/naga | Offline SPIR-V/MSL/HLSL translation | Current renderer is wgpu-native; avoids a second shader toolchain and keeps validation in one place |
| Deterministic tar/ZIP writers with fixed timestamps | External `tar`/`zip` tools | No new runtime dependency, cross-platform behavior, reproducible archives; `SOURCE_DATE_EPOCH` supported |
| Honest status gating for blocked targets | Listing identifiers as "supported" | Console/XR SDKs require authorization; Android APK signing needs SDK tools; never claim unverified builds |
| Gated toolchain checks for cross targets | Bundling sysroots/SDKs | SDKs are large or license-restricted; environment variables and standard layouts keep builds portable |

## 9. Verified facts vs engineering assumptions

Verified in this repository's Linux x86_64 orb (December 2026):

- Blood 0.0.28 compiles native `x86_64-unknown-linux-gnu` binaries and
  `wasm32-wasip1` modules; `wasm32-unknown-unknown --emit cdylib` produces modules with
  exported functions.
- The generated WASI bundle runs under Node.js 26 (`node:wasi`, preview1).
- The generated browser loader instantiates a cdylib with Node's `WebAssembly` API.
- Cross-target attempts for `aarch64-unknown-linux-gnu`, `x86_64-pc-windows-msvc`,
  and Android fail with missing sysroot/MSVC/NDK errors, matching the toolchain
  manager's checks.
- The benchmark numbers in `docs/benchmarks/cross-platform-build-benchmarks.md` were
  measured on this orb.

Assumptions / unverified items:

- Windows ARM64 and macOS Intel paths rely on Blood's documented target support and
  linker requirements; they have not been compiled here because the SDKs are absent.
- Android NDK cross-compilation and APK assembly/signing are not verified; the NDK
  is not installed and Android packaging is intentionally partial.
- OpenXR/Meta Quest and console targets have no runtime integration in Hemora; they
  are registry placeholders gated by status.
- Browser GPU rendering is not wired: `hemora.gpu` uses wgpu-native C FFI and
  `hemora.sdl` uses SDL3; a WASM WebGPU/WebGL backend does not exist yet.
- Bit-for-bit reproducibility of Blood-compiled binaries across build paths has not
  been tested; only archive determinism is implemented and tested.

## Reference index

Game engines and build tools:

- Unity building introduction — https://docs.unity.com/en-us/engine/6000.7/manual/building-and-publishing/building-introduction
- Unity incremental build pipeline (Bee) — https://unity.com/blog/engine-platform/accelerating-player-builds-with-incremental-build-pipeline
- Unity Build Automation — https://docs.unity3d.com/en-us/build-automation/
- Unity scripting backends (Mono/IL2CPP) — https://docs.unity.com/en-us/engine/6000.7/manual/programming-environment/scripting-backends/intro
- Unity AssetBundles — https://docs.unity.com/en-us/engine/6000.6/manual/assets-and-media/assets-managing-runtime/assetbundles-section/asset-bundles-intro
- UnrealBuildTool — https://dev.epicgames.com/documentation/unreal-engine/unreal-build-tool-in-unreal-engine
- Unreal UBT targets — https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-build-tool-target-reference
- Unreal build operations — https://dev.epicgames.com/documentation/unreal-engine/build-operations-cooking-packaging-deploying-and-running-projects-in-unreal-engine
- Unreal packaging — https://dev.epicgames.com/documentation/unreal-engine/packaging-your-project
- Godot build system — https://docs.godotengine.org/en/stable/engine_details/development/compiling/introduction_to_the_buildsystem.html
- Godot exporting projects — https://docs.godotengine.org/en/stable/tutorials/export/exporting_projects.html
- Godot FAQ (SCons/platforms) — https://docs.godotengine.org/en/stable/about/faq.html
- Godot compiling for web — https://docs.godotengine.org/en/stable/engine_details/development/compiling/compiling_for_web.html
- Godot exporting for web — https://docs.godotengine.org/en/stable/tutorials/export/exporting_for_web.html
- Godot command line — https://docs.godotengine.org/en/stable/tutorials/editor/command_line_tutorial.html
- Bevy fast compiles — https://bevy.org/learn/book/development-practices/fast-compiles
- Bevy setup (LLD) — https://bevyengine.org/learn/book/getting-started/setup
- bevy-build-release — https://github.com/briancain/bevy-build-release
- O3DE configure and build — https://docs.o3de.org/docs/user-guide/build/configure-and-build
- O3DE build — https://docs.o3de.org/docs/user-guide/build
- O3DE CMake settings — https://docs.o3de.org/docs/user-guide/build/reference
- Stride platforms — https://doc.stride3d.net/latest/en/manual/platforms/index.html
- Stride build pipeline — https://doc.stride3d.net/latest/en/manual/engine/build-pipeline.html
- Stride SDK guide — https://github.com/stride3d/stride/blob/master/docs/build/SDK-GUIDE.md

Compilers, build systems, and toolchains:

- Clang cross-compilation — https://clang.llvm.org/docs/CrossCompilation.html
- LLVM cross-compiling guide — https://www.llvm.org/docs/HowToCrossCompileLLVM.html
- LLD linker — https://lld.llvm.org/
- LLVM deterministic builds blog — http://blog.llvm.org/2019/11/deterministic-builds-with-clang-and-lld.html
- Rust/Cargo configuration — https://doc.rust-lang.org/cargo/reference/config.html
- Cargo build cache — https://doc.rust-lang.org/cargo/reference/build-cache.html
- CMake cross-compiling — https://cmake.org/cmake/help/book/mastering-cmake/chapter/Cross%20Compiling%20With%20CMake.html
- cmake-toolchains(7) — https://cmake.org/cmake/help/latest/manual/cmake-toolchains.7.html
- Ninja manual — https://ninja-build.org/manual.html
- Bazel dependencies — https://bazel.build/concepts/dependencies
- Bazel remote caching — https://bazel.build/remote/caching
- Android NDK ABIs — https://developer.android.com/ndk/guides/abis
- Android NDK CMake — https://developer.android.com/ndk/guides/cmake.html
- Android NDK other build systems — https://developer.android.com/ndk/guides/other_build_systems
- Android build from command line — https://developer.android.com/build/building-cmdline
- Android App Bundles — https://developer.android.com/guide/app-bundle
- Android app signing — https://developer.android.com/studio/publish/app-signing
- Android APK signing schemes — https://source.android.com/docs/security/features/apksigning
- bundletool — https://developer.android.com/tools/bundletool
- Emscripten CMake — http://emscripten.org/docs/compiling/CMake.html
- Emscripten WebAssembly — https://emscripten.org/docs/compiling/WebAssembly.html
- Emscripten building projects — https://emscripten.org/docs/compiling/Building-Projects.html
- SOURCE_DATE_EPOCH — https://reproducible-builds.org/docs/source-date-epoch
- Deterministic build systems — https://reproducible-builds.org/docs/deterministic-build-systems
- Docker reproducible builds — https://docs.docker.com/build/building/reproducible-builds

Shaders, textures, XR, and console access:

- WGSL specification — https://www.w3.org/TR/WGSL/
- naga crate — https://crates.io/crates/naga
- wgpu naga README — https://github.com/gfx-rs/wgpu/blob/trunk/naga/README.md
- glslang — https://github.com/KhronosGroup/glslang
- Shader compiler survey — https://bkaradzic.github.io/posts/ideal-shader-compiler
- KTX 2.0 specification — https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html
- KTX developer guide — https://github.com/KhronosGroup/3D-Formats-Guidelines/blob/main/KTXDeveloperGuide.md
- KHR_texture_basisu — https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_texture_basisu/README.md
- Basis Universal — https://github.com/BinomialLLC/basis_universal
- Meta OpenXR for Quest — https://developers.meta.com/horizon/documentation/native/android/mobile-openxr
- Meta OpenXR Mobile SDK — https://developers.meta.com/horizon/documentation/native/android/mobile-intro
- Android XR OpenXR — https://developer.android.com/develop/xr/openxr
- Xbox secured SDK access — https://docs.xbox.com/services/playfab/sdks/request-access-for-sdks-samples
- Xbox Partner onboarding — https://docs.xbox.com/home/onboarding
- Epic console development access — https://dev.epicgames.com/community/learning/knowledge-base/B9xk/getting-started-with-console-development-for-unreal-engine-and-epic-online-services

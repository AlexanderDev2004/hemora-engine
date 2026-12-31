# Hemora CLI

`hemora.cli` is the command-line interface for Hemora game projects, CI pipelines, and
scripted automation. It is written in Blood, depends on `hemora.live` and
`hemora.script`, and needs no GPU. Build it from the engine checkout:

```sh
blood build hemora.cli.main -o out/hemora_cli
./out/hemora_cli help
```

The CLI finds the engine checkout through `HEMORA_HOME`, the current directory (when it
contains `workspace.blood` and `pkg/core`), or the `out/` directory next to the
`hemora_cli` executable.

## Global options and exit codes

```text
hemora <command> [options] [-- program args]

--format text|json|tsv   Structured output (aliases: --json, --tsv)
--quiet, -q              Suppress human text output
--help, -h               Show help
--                       Pass remaining arguments to run/editor/open
```

Every command uses the same exit codes:

| Code | Meaning |
|---|---|
| `0` | Success |
| `1` | Command failure: build errors, invalid shader/graph, failed `check`/`test`, missing cache/state, child process failure |
| `2` | Usage error (unknown command/flag/missing argument), invalid format, or I/O error |

`--format json` prints one compact JSON object per invocation. It always includes
`"command"` and `"ok"`; failures include `"exit_code"` and `"error"`. Command-specific
fields are documented below. `--format tsv` prints a header row and tab-separated rows
using `field<TAB>value` (or a command-specific table for `modules list` and `doctor`),
with tabs/newlines escaped inside values. `text` is the human-readable default.

## Project and game development

### `new`

```sh
./out/hemora_cli new games/mygame --name mygame --template 2d
./out/hemora_cli new games/arena --template 3d --json
```

Scaffolds a game project inside the engine checkout and registers it in the root
`workspace.blood` members list. It creates:

- `hemora.json` — project manifest (`name`, `version`, `template`, `entry`, `graph`,
  `cache_dir`, `modules`)
- `package.blood` — generated from the module list
- `main.blood` — runnable 2D or 3D starter using `hemora.core`/`hemora.script`
- `assets/patrol.json` — starter Node Code graph
- `shaders/` — copied engine WGSL entry shaders (`sprite.wgsl`, `mesh.wgsl`,
  `common.wgsl`) when present
- `.gitignore` — ignores Hemora build output and caches (`/out/`, `.hemora/`,
  `.blood/`) plus local tooling/OS files (`.amp/`, `.DS_Store`, `Thumbs.db`, swap
  files)

It also initializes a Git repository in the new project (`git init -q`), so 2D and 3D
projects start ready for version control. Git initialization is best-effort: if `git`
is unavailable or fails, the project still scaffolds with `.gitignore` and the output
reports `git_initialized: false`.

Options: `--name NAME` (sanitized to a Blood identifier), `--template 2d|3d`.
JSON/TSV output includes `git_initialized` and `gitignore` fields. Exit `1` if the
directory already contains a project or is non-empty.

### `targets`

```sh
./out/hemora_cli targets [--json|--tsv]
```

Lists the cross-platform target registry: id, display name, OS, architecture, ABI,
target triple, toolchain requirement, support status, verified flag, buildable flag,
package format, graphics backends, description, requirement, and notes. Blocked
targets (consoles, Meta Quest, PC VR/OpenXR) are listed with honest statuses and are
rejected by `build`/`toolchain check`.

### `toolchain`

```sh
./out/hemora_cli toolchain check [--target ID] [--json|--tsv]
```

Validates the host compiler (`blood`, `clang`, `ld.lld`) and target-specific
requirements: `wasm-ld`/`clang --print-targets` for web targets, ARM64 sysroot,
Windows SDK/MSVC libraries, Apple SDK, Android NDK, and blocked XR/console
integration. Defaults to the host target (`HEMORA_HOST_TARGET` overrides). Reports
`checks: [{name, ok, detail, hint, required}]` and `missing`; exit `1` when a
required check fails. Never silently uses an incompatible toolchain.

### `build`

```sh
# Asset-only incremental build (legacy behavior, preserved)
./out/hemora_cli build [root] [--cache-dir DIR] [--force] [--json]

# Cross-platform target build
./out/hemora_cli build [root] --target linux-x64 [--release|--debug|--profile P]
                       [--out DIR] [--cache-dir DIR] [--jobs N] [--force] [--lto]
                       [--no-package] [--dry-run] [--watch [--watch-runs N]]
                       [--entry ENTRY] [--name NAME] [--json|--tsv]
```

Without target-related flags, `build` keeps the original live incremental compiler
over graph JSON (`assets/patrol.json`, `assets/graph.json`, or
`examples/demo/assets/patrol.json`), WGSL entry shaders in `shaders/`, and PNG/OBJ
assets in `assets/`, `examples/demo/assets/`, and `examples/editor/assets/`. The
persistent cache defaults to the manifest's `cache_dir` or `<root>/.hemora/cache`.
JSON fields: `root`, `cache_dir`, `force`, `targets`, `compiled`, `skipped`, `failed`,
`cache_hits`, `errors: [{target, error}]`, `keys`.

With `--target` (or `--release`/`--debug`/`--jobs`/`--out`/etc.), `build` runs the
cross-platform orchestrator: validate → toolchain → assets → native compile →
package. Defaults: target = host, profile = `debug`, output =
`<root>/out/build/<target>/<profile>/`, cache = manifest `cache_dir` or
`<root>/.hemora/build`. Flags:

- `--release` / `--debug` / `--profile debug|release`: debug passes `--dev`; release
  passes `--release --opt 3` (add `--lto` for `--lto full`).
- `--jobs N` (1..32, default 4): parallel asset shards.
- `--force`: ignore cached native/asset artifacts.
- `--no-package`: skip packaging; `--package` restores the default.
- `--dry-run`: validate/plan commands and package paths without writing outputs.
- `--watch` / `--watch-runs N`: poll input fingerprints (sources, assets, recorded
  shader includes, config) and rebuild on change; `--watch-runs` stops after N builds.
- `--entry` / `--name`: override `hemora.json`/`package.blood` metadata.

Target build JSON adds `target`, `profile`, `entry`, `name`, `root`, `cache_dir`,
`binary`, `package`, `package_dir`, `package_bytes`, `cache_key`, `source_hash`,
`source_files`, `native_cache_hit`, `targets` (asset count), `compiled`/`skipped`/
`failed`/`cache_hits` (asset counts), `asset_*` aliases, `duration_ms`,
`planned_command`, `planned_package`, `phases: [{name, ok, duration_ms, detail,
command}]`, `errors`, `warnings`, `dry_run`, and `cancelled`. Exit `1` if any phase
fails.

Packages: Linux/macOS deterministic `.tar` (`bin/<name>`, `assets/`, `shaders/`,
`hemora-build.json`); Windows deterministic stored `.zip`; `web-wasm`/`web-browser`
web bundle directory plus `.zip` (WASM module, generated Node WASI `run.mjs` or
browser `loader.js`, `index.html`, manifest); Android staging directory (APK
assembly/signing not implemented). See [docs/build-system.md](build-system.md).

### `deploy`

```sh
./out/hemora_cli deploy [root] --target linux-x64 [--release|--debug] [--out DIR]
                        [--cache-dir DIR] [--dry-run] [--json|--tsv]
```

Builds the target with packaging enabled and copies the package (and web directory
when present) to `<out>/deploy/<target>/<profile>/`. `--dry-run` reports the planned
build/deploy paths without running. Android deploy requires a signed APK; because APK
assembly/signing is not implemented, it fails with an explicit message rather than
installing staged files.

### `clean`

```sh
./out/hemora_cli clean [root] [--target ID] [--cache-dir DIR] [--out DIR]
                       [--all] [--dry-run] [--json]
```

Removes the target's cache (`<cache>/targets/<target>`) and output
(`<out>/<target>`), or the whole cache and output directories with `--all`. Reports
the paths it removed (or would remove with `--dry-run`).

### `cache`

```sh
./out/hemora_cli cache stats [--cache-dir DIR] [--json|--tsv]
./out/hemora_cli cache clear [--cache-dir DIR] [--json|--tsv]
```

`cache stats` scans the cache for native/asset entry counts, files, bytes, target
list, aggregate builds, native hits/misses, asset compiled/skipped/failed, hit rate,
and last/total durations. `cache clear` removes the cache directory.

### `run`

```sh
./out/hemora_cli run --project games/mygame
./out/hemora_cli run hemora.demo.main -- --headless
./out/hemora_cli run --project games/mygame --json -- --frames 60
```

Runs `blood run <entry> -- <passthrough args>` in the project directory. The entry comes
from the positional argument or the manifest. In text mode the child inherits
stdin/stdout/stderr; with `--json`/`--tsv` the child output is captured and returned with
`exit_code`, `executable`, `args`, `cwd`, `stdout`, and `stderr`. Exit `1` if the child
fails.

### `editor`, `open`, `install`

```sh
./out/hemora_cli install editor                 # build out/hemora_editor
./out/hemora_cli install demo                   # build out/hemora_demo
./out/hemora_cli install all --dry-run --json
./out/hemora_cli editor --build
./out/hemora_cli editor --dry-run --json
./out/hemora_cli open games/mygame --dry-run --json
./out/hemora_cli open games/mygame --play2d
```

`install` builds the requested engine binary with `blood build` in the engine checkout.
`editor` launches `out/hemora_editor` (or `HEMORA_EDITOR`), building it first if missing
or when `--build` is passed. `open [project]` does the same and, for a project outside
the engine checkout, passes `--project <project>` so the editor can build that project
from its build UI; when the project has a `hemora.json` with a `graph`, it also passes
`--graph <project>/<graph>` so the project's graph is opened instead of the default
`examples/demo/assets/patrol.json`.

The editor toolbar exposes a **Build** button, a target picker listing all 16 registry
targets (blocked targets are visible but disabled), a **Debug/Release** profile toggle,
a compact status, and a **Toolchain** button that opens a diagnostics panel with each
required/optional toolchain check, details, and wrapped setup hints (with Refresh,
Close, and automatic refresh when the selected target changes). A floating card in the
Viewport shows the six build phases and live progress; while a build runs, the Build
button becomes **Cancel** and the card footer shows a **Cancel** button that requests
cooperative cancellation (an in-flight `blood` child process finishes before the build
reports cancelled). Editor launch flags include
`--project DIR`, `--build-target ID`, `--build` (start a build immediately; headless
builds run synchronously), `--show-toolchain` (open the diagnostics panel at startup),
`--graph PATH`, `--cache-dir DIR`, `--play`, `--play2d`, `--no-live`, `--frames N`,
`--headless`, `--selftest`, and `--pack-graph IN OUT`. Editor flags can be passed after
`--`; `--dry-run` reports the resolved command (including forwarded
`--project`/`--graph`) without executing it, and `--json`/`--tsv` capture output with
exit details.

### `completions`

```sh
./out/hemora_cli completions bash
./out/hemora_cli completions zsh --json
./out/hemora_cli completions fish
```

Prints a shell completion script for `bash`, `zsh`, `fish`, or `powershell` covering every
command, subcommand (`graph validate/pack`, `modules list/add/remove`,
`install editor/demo/all`), and global/command option. Install it with:

```sh
# bash
source <(./out/hemora_cli completions bash)
# or: ./out/hemora_cli completions bash > ~/.local/share/bash-completion/completions/hemora

# zsh (with ~/.zfunc in fpath)
./out/hemora_cli completions zsh > ~/.zfunc/_hemora

# fish
./out/hemora_cli completions fish > ~/.config/fish/completions/hemora.fish

# PowerShell (add once to your profile, or run per session)
./out/hemora_cli completions powershell | Out-File -Append -Encoding utf8 $PROFILE
# or: Invoke-Expression (./out/hemora_cli completions powershell)
```

`--format json` returns `{"command":"completions","ok":true,"shell":"...","script":"..."}`;
an unknown shell exits `2`.

### `modules`

```sh
./out/hemora_cli modules list
./out/hemora_cli modules list --json
./out/hemora_cli modules add live --project games/mygame
./out/hemora_cli modules remove sdl --project games/mygame --json
```

`modules list` prints the engine modules (`core`, `script`, `components`, `gpu`, `sdl`,
`live`, `hotplay`, `native`, `editor`, `mcp`) with package, folder, and description.
`modules add/remove` update the project's `hemora.json` module list and regenerate
`package.blood` (including dependency lines, `allow_ffi`, `caps`, and `.Scheduler`/
`.Process` capabilities as needed). Projects created with `hemora new` use this managed
manifest layout.

## CI and automation

```sh
./out/hemora_cli build --json
./out/hemora_cli targets --json
./out/hemora_cli toolchain check --target linux-x64 --json
./out/hemora_cli build games/mygame --target linux-x64 --release --json
./out/hemora_cli build games/mygame --target web-wasm --json
./out/hemora_cli deploy games/mygame --target linux-x64 --json
./out/hemora_cli cache stats --json
./out/hemora_cli clean games/mygame --target linux-x64 --json
./out/hemora_cli deps --changed shaders/common.wgsl --json
./out/hemora_cli shader shaders/sprite.wgsl --json
./out/hemora_cli graph validate examples/demo/assets/patrol.json --json
./out/hemora_cli graph pack examples/demo/assets/patrol.json out/patrol.hgr --json
./out/hemora_cli state out/demo_cache/state.json --json
./out/hemora_cli check --json
./out/hemora_cli test --filter live --json
./out/hemora_cli doctor --json
```

- `deps --changed PATH [--cache-dir DIR]`: reads `<cache_dir>/build-cache.json` and
  reports `entries`, `affected`, `dependencies`, and `closure`. Fails with exit `1` when
  the build cache is missing.
- `shader PATH`: preprocesses `#include` dependencies and validates WGSL; reports
  `valid`, `hash`, `deps`, `error`; exit `1` when invalid.
- `state PATH`: inspects a persistent runtime snapshot (`RuntimeSnapshot`); reports
  `schema`, `fingerprint`, `graph_path`, `graph_hash`, `tick`, `time`, entity/alive
  counts, asset/shader stamps, and `extra_len`; exit `1` when missing or malformed.
- `graph validate PATH`: reports `valid`, `entry`, `nodes`, `errors`, `warnings`,
  `issues: [{message, node}]`, and `unreachable`; exit `1` when invalid.
- `graph pack IN OUT`: validates graph JSON and writes a compact `HGR1` binary asset;
  reports `nodes`, `bytes`, and `hash`.
- `check [project-dir]` and `test [project-dir] [-k SUBSTR] [--show-output]`: run
  `blood check` / `blood test` in the directory and return `ok`, `exit_code`, `stdout`,
  `stderr`; exit `1` if the Blood command fails.
- `doctor`: checks the engine checkout, `blood`, `clang`, and built `editor`/`demo`/`mcp`
  binaries. JSON has `engine_root` and `checks: [{name, ok, detail}]`; exit `1` if the
  engine checkout or `blood` is unavailable.
- `mcp [--build] [--dry-run]`: builds and launches the MCP stdio server (`out/hemora_mcp`).

Structured examples:

```sh
# fail the CI step when any target fails or a shader is invalid
./out/hemora_cli build --json > build.json || exit 1
./out/hemora_cli shader shaders/sprite.wgsl --json | jq -e '.valid'

# consume TSV in shell scripts
./out/hemora_cli modules list --tsv | tail -n +2 | cut -f1,2
./out/hemora_cli deps --changed shaders/common.wgsl --tsv | grep '^affected'

# inspect a runtime snapshot saved by the demo or editor
./out/hemora_cli state .hemora/demo/state.json --format json
```

## Project manifest (`hemora.json`)

```json
{
  "name": "mygame",
  "version": "0.1.0",
  "template": "2d",
  "entry": "mygame.main",
  "graph": "assets/patrol.json",
  "cache_dir": ".hemora/mygame",
  "modules": ["core", "script", "components", "gpu", "sdl"]
}
```

`entry` defaults to `<name>.main`; `cache_dir` is relative to the project directory.
Projects live inside the engine checkout because Blood resolves workspace dependencies
from the root `workspace.blood`. `hemora new` adds the member automatically.

## Verification

```sh
blood test hemora.cli
./out/hemora_cli --help
./out/hemora_cli build --cache-dir out/cli_test_cache --json
./out/hemora_cli doctor --json
```

The CLI tests cover argument/format parsing, JSON/TSV escaping, module metadata and
`package.blood` rendering, project manifest/workspace registration round-trips, and shell
completion scripts. The integration test builds `out/hemora_cli`, then exercises
`targets`, `toolchain check` (host + blocked + missing-SDK), Linux/Web target builds,
parallel asset caching, cache stats, watch `--watch-runs`, `clean`, and `deploy`, plus
`version`, `modules list`, `completions` (including PowerShell), `shader`,
`graph validate/pack`, incremental `build` + `deps`, `doctor`, `new`, `modules add`,
`run` (JSON/text capture and a failing child), `editor` (built and launched with
`--selftest` in JSON and text modes), and `open` (project graph/project launch plus
`--dry-run`) with structured output and exit-code assertions.

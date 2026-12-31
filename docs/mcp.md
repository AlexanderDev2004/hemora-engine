# Hemora MCP server

`hemora.mcp` is a stdio [Model Context Protocol](https://modelcontextprotocol.io) server written in Blood. It lets AI agents (Opencode, Claude Code, Cursor, Copilot CLI, Codex, Gemini CLI, or custom agents) inspect, validate, edit, pack, and simulate Hemora Node Code graphs and look up engine APIs. It needs no GPU, SDL window, or network: only the `hemora_mcp` binary and your project files.

## Build

```sh
blood build hemora.mcp.main -o out/hemora_mcp
# or a stripped release binary:
scripts/package-release.sh hemora.mcp.main out/release/hemora_mcp
```

## Tools

| Tool | Arguments | What it does |
|---|---|---|
| `hemora_info` | none | Engine overview: packages, script ops, 2D/3D physics constants, components, tools, build commands. |
| `components_list` | none | Lists `hemora.components` modules (input, events, effects, localization, camera_rig, animation, timer, random) with summaries and types. |
| `graph_inspect` | `path` | Reads a graph JSON file and returns entry, node count, and each node's op, fields, `next` link, and editor x/y. |
| `graph_validate` | `path` | Checks entry, `next` links, `Jump` targets, and finite positions; reports unreachable nodes as warnings. |
| `graph_edit` | `path`, `operations`, optional `save` (default true) | Applies edits in order: `add_node {kind, fields..., link_from?, next?, x?, y?}`, `remove_node {index}`, `set_next {from, to}`, `set_op {index, kind, fields...}`, `move_node {index, x, y}`, `set_entry {entry}`. Validates before saving; on any error the file is untouched. |
| `graph_pack` | `in`, `out` | Converts graph JSON into the compact binary `HGR1` asset (`hemora.script.encode_binary`). |
| `preview_simulate` | optional `mode` (`2d` default or `3d`), `path`, `ticks` (default 60, max 3600), `dt` (default 1/60) | Runs the headless 2D sprite preview or 3D physics preview with the graph and returns entity 97 state, sprite samples, or 3D actor positions, velocities, rotation quaternions, angular velocity, and tint. |
| `localization_lookup` | `path`, optional `locale`, `key` | Loads a `{locale: {key: text}}` table, optionally switches locale, returns the translated key (with default-locale fallback) or lists locales and key count. |
| `console_read` | optional `path` (default `out/hemora_console.log`), `limit` (default 200, max 2000) | Reads the Hemora editor console log — errors, warnings, and info messages — returning the last `limit` lines. Use it to see what the editor reported (invalid field values, graph validation errors, save failures, actions taken) and fix the cause with `graph_edit`. |
| `live_build` | optional `root` (default `.`), `cache_dir` (default `<root>/.hemora/cache`), `force` (default false) | Runs the incremental build pipeline over graph JSON, WGSL shaders (with `#include` preprocessing), PNG textures, and OBJ meshes; returns targets, compiled/skipped/failed counts, cache hits, and diagnostics. |
| `live_deps` | `cache_dir` (default `.hemora/cache`), `changed` | Reads the persisted dependency graph and reports affected targets, direct dependencies, and transitive closure for a changed source file. |
| `live_shader` | `path` | Preprocesses a WGSL file (resolving `#include` dependencies), validates it, and returns `valid`, `hash`, `deps`, and `error`. |
| `live_state_info` | `path` | Inspects a persistent runtime snapshot: schema, fingerprint, graph path/hash, tick/time, entity counts, and asset/shader stamps. |

Node kinds and fields: `Move {entity, dx, dy}`, `SetVel {entity, vx, vy}`, `SetColor {entity, color}`, `Spawn {x, y, vx, vy, tex, color}`, `Despawn {entity}`, `Jump {node}`.

Example tool call (JSON-RPC, one message per line):

```json
{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"preview_simulate","arguments":{"mode":"3d","path":"examples/demo/assets/patrol.json","ticks":60}}}
```

## Client configuration

The server speaks newline-delimited JSON-RPC 2.0 over stdin/stdout (`initialize`, `notifications/initialized`, `ping`, `tools/list`, `tools/call`). Any MCP client can run it. Relative commands assume the client starts the server in the repository root; use an absolute path to `out/hemora_mcp` otherwise.

### Opencode

OpenCode 2 (`opencode.json` at the repo root is checked in):

```json
{
  "$schema": "https://opencode.ai/config.json",
  "mcp": {
    "servers": {
      "hemora": {
        "type": "local",
        "command": ["./out/hemora_mcp"],
        "cwd": "."
      }
    }
  }
}
```

OpenCode 1 reads the same entry directly under `mcp` (`"mcp": {"hemora": {"type": "local", "command": ["./out/hemora_mcp"], "enabled": true}}`). You can also run `opencode mcp add hemora -- ./out/hemora_mcp`.

### Claude Code, Cursor, Copilot CLI, and other `mcpServers` clients

`.mcp.json` at the repo root is checked in:

```json
{
  "mcpServers": {
    "hemora": {
      "type": "stdio",
      "command": "./out/hemora_mcp",
      "args": []
    }
  }
}
```

Cursor reads the same `mcpServers` shape from `.cursor/mcp.json`; Gemini CLI from `.gemini/settings.json`.

### Codex

```toml
[mcp_servers.hemora]
command = "/absolute/path/to/hemora-engine/out/hemora_mcp"
```

### Any other provider or custom agent

Spawn `out/hemora_mcp` with stdin/stdout pipes and send one JSON object per line:

```sh
printf '%s\n' \
  '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"agent","version":"1"}}}' \
  '{"jsonrpc":"2.0","method":"notifications/initialized"}' \
  '{"jsonrpc":"2.0","id":2,"method":"tools/list"}' \
  | ./out/hemora_mcp
```

## Editor console workflow

The editor writes its Console messages to `out/hemora_console.log` (one line per message: `[12.34] ERROR: message`) whenever the log changes. The Console panel's **Copy** button copies the same text to the clipboard so you can paste it to an AI assistant, the MCP `console_read` tool reads the file directly, and clicking a message with a target (`>` marker, e.g. an invalid field or graph validation error) jumps to that node/field in the editor. Scroll older messages with **Up** / **Down**, **PageUp** / **PageDown**, the mouse wheel over the Console, or the scrollbar. The Console's **Search messages...** field filters the visible rows case-insensitively (combining with the **Info** / **Warn** / **Error** filters); dragging the divider above the Console resizes the Console and Viewport, and dragging the divider between Hierarchy and Tools resizes those panels. Search and filters change only the panel view: `out/hemora_console.log` and `console_read` always contain the full log. A typical loop:

1. The editor reports an error in the Console (for example `Invalid dx - kept previous value`, `Save failed: graph validation failed`, or `graph: node 2: jump target 9 is out of range`).
2. Ask the agent to call `console_read` (optionally with `limit`) to see the latest messages.
3. The agent calls `graph_inspect` / `graph_validate`, applies a fix with `graph_edit`, and re-runs `preview_simulate` to confirm.

## Notes

- File paths in tool arguments are resolved relative to the server process's working directory.
- `graph_edit` defaults to `save: true`; pass `"save": false` to inspect the result without writing.
- `preview_simulate` runs the same `Preview`/`Preview3D` physics as the editor's play preview, including 2D angular motion and 3D quaternion rotation, friction, and rolling.
- The server exposes tools only (no resources or prompts), reads only files you name, and executes no shell commands.
- `console_read` reads a plain-text file; it does not talk to a running editor. Run the editor (or `--selftest` / `--headless`) first so the log exists.

## Live development pipeline

`live_build` compiles the repository's conventional targets (`examples/demo/assets/patrol.json`, entry WGSL files in `shaders/`, and PNG/OBJ assets in the demo/editor asset folders) into `<cache_dir>/artifacts/` and `<cache_dir>/build-cache.json`. A second call with unchanged inputs reports `compiled: 0` and `skipped == targets` (`cache_hits`). Changing an included shader invalidates only the entry shaders that include it, which `live_deps` shows. See [docs/live.md](live.md) for the full architecture, runtime snapshot format, and CLI flags (`--live` is the default for windowed demo/editor runs; `--no-live` disables it).

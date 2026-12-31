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

## Notes

- File paths in tool arguments are resolved relative to the server process's working directory.
- `graph_edit` defaults to `save: true`; pass `"save": false` to inspect the result without writing.
- `preview_simulate` runs the same `Preview`/`Preview3D` physics as the editor's play preview, including 2D angular motion and 3D quaternion rotation, friction, and rolling.
- The server exposes tools only (no resources or prompts), reads only files you name, and executes no shell commands.

#!/usr/bin/env python3
"""Generates examples/editor/assets/crate.glb: a 1x1x1 cube with a procedural
crate base-color texture and matching normal map, both PNG-embedded in a GLB 2.0."""
import json
import math
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "examples/editor/assets/crate.glb"
SIZE = 64


def write_png(path, width, height, rgba):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + bytes(rgba[y * width * 4:(y + 1) * width * 4]) for y in range(height))
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    path.write_bytes(png)
    return png


def crate_base():
    px = [[(0, 0, 0, 255)] * SIZE for _ in range(SIZE)]
    for y in range(SIZE):
        for x in range(SIZE):
            # wood planks: 4 vertical boards with grain streaks
            board = x // 16
            grain = math.sin((x * 0.9 + y * 0.17 + board * 7.3)) * 0.5 + 0.5
            streak = math.sin(y * 0.55 + board * 1.9) * 0.5 + 0.5
            base = 0.42 + 0.10 * grain + 0.06 * streak + (board % 2) * 0.04
            r, g, b = int(200 * base), int(138 * base), int(74 * base)
            # plank seams
            if x % 16 == 0 or x % 16 == 15:
                r, g, b = int(r * 0.45), int(g * 0.45), int(b * 0.45)
            # iron frame: 7 px border
            edge = min(x, y, SIZE - 1 - x, SIZE - 1 - y)
            if edge < 7:
                shade = 0.36 + 0.10 * math.sin((x + y) * 0.5)
                if edge < 2 or edge == 6:
                    shade *= 0.7
                r, g, b = int(150 * shade), int(156 * shade), int(168 * shade)
            # rivets on the frame
            for cx, cy in ((3, 3), (SIZE - 4, 3), (3, SIZE - 4), (SIZE - 4, SIZE - 4), (SIZE // 2, 3), (SIZE // 2, SIZE - 4), (3, SIZE // 2), (SIZE - 4, SIZE // 2)):
                if (x - cx) ** 2 + (y - cy) ** 2 <= 4:
                    r, g, b = min(255, r + 70), min(255, g + 70), min(255, b + 80)
            px[y][x] = (max(0, min(255, r)), max(0, min(255, g)), max(0, min(255, b)), 255)
    return [v for row in px for c in row for v in c]


def height(x, y):
    """Height field for the normal map: raised iron frame, rivets, recessed plank seams."""
    edge = min(x, y, SIZE - 1 - x, SIZE - 1 - y)
    h = 0.0
    if edge < 7:
        h = 1.0 if edge < 6 else 0.4
    if edge >= 7 and (x % 16 == 0 or x % 16 == 15):
        h = -0.9
    for cx, cy in ((3, 3), (SIZE - 4, 3), (3, SIZE - 4), (SIZE - 4, SIZE - 4), (SIZE // 2, 3), (SIZE // 2, SIZE - 4), (3, SIZE // 2), (SIZE - 4, SIZE // 2)):
        d = (x - cx) ** 2 + (y - cy) ** 2
        if d <= 9:
            h = max(h, 1.8 - 0.25 * d)
    # subtle wood grain ripples
    h += 0.06 * math.sin(x * 0.8 + y * 0.13)
    return h


def crate_normal():
    px = []
    strength = 1.1
    for y in range(SIZE):
        for x in range(SIZE):
            hx = height((x + 1) % SIZE, y) - height((x - 1) % SIZE, y)
            hy = height(x, (y + 1) % SIZE) - height(x, (y - 1) % SIZE)
            nx, ny, nz = -hx * strength, hy * strength, 1.0
            inv = 1.0 / math.sqrt(nx * nx + ny * ny + nz * nz)
            nx, ny, nz = nx * inv, ny * inv, nz * inv
            px.append((int((nx * 0.5 + 0.5) * 255), int((ny * 0.5 + 0.5) * 255), int((nz * 0.5 + 0.5) * 255), 255))
    return [v for c in px for v in c]


def cube_mesh():
    faces = [
        # normal, tangent-ish u axis, v axis (v points down in image space; uv y=0 at top)
        ((0, 0, 1), (1, 0, 0), (0, -1, 0)),
        ((0, 0, -1), (-1, 0, 0), (0, -1, 0)),
        ((1, 0, 0), (0, 0, -1), (0, -1, 0)),
        ((-1, 0, 0), (0, 0, 1), (0, -1, 0)),
        ((0, 1, 0), (1, 0, 0), (0, 0, 1)),
        ((0, -1, 0), (1, 0, 0), (0, 0, -1)),
    ]
    positions, normals, uvs, indices = [], [], [], []
    for normal, u_axis, v_axis in faces:
        n = normal
        u = u_axis
        v = v_axis
        for du, dv in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            positions.append([
                0.5 * (n[0] + du * u[0] + dv * v[0]),
                0.5 * (n[1] + du * u[1] + dv * v[1]),
                0.5 * (n[2] + du * u[2] + dv * v[2]),
            ])
            normals.append(list(n))
            uvs.append([(du + 1) / 2, (dv + 1) / 2])
        base = len(positions) - 4
        indices += [base, base + 1, base + 2, base, base + 2, base + 3]
    return positions, normals, uvs, indices


def align4(b):
    return b + b"\x00" * ((4 - len(b) % 4) % 4)


def main():
    tmp = ROOT / "out"
    tmp.mkdir(exist_ok=True)
    base_png = write_png(tmp / "crate_base.png", SIZE, SIZE, crate_base())
    normal_png = write_png(tmp / "crate_normal.png", SIZE, SIZE, crate_normal())

    positions, normals, uvs, indices = cube_mesh()
    pos_bytes = b"".join(struct.pack("<fff", *p) for p in positions)
    nrm_bytes = b"".join(struct.pack("<fff", *n) for n in normals)
    uv_bytes = b"".join(struct.pack("<ff", *t) for t in uvs)
    idx_bytes = b"".join(struct.pack("<H", i) for i in indices)

    blobs = [pos_bytes, nrm_bytes, uv_bytes, idx_bytes, base_png, normal_png]
    views = []
    bin_data = b""
    for blob in blobs:
        views.append({"buffer": 0, "byteOffset": len(bin_data), "byteLength": len(blob)})
        bin_data = align4(bin_data + blob)

    gltf = {
        "asset": {"version": "2.0", "generator": "hemora gen_crate_glb.py"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": "Crate", "mesh": 0}],
        "meshes": [{
            "name": "Crate",
            "primitives": [{
                "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2},
                "indices": 3,
                "material": 0,
                "mode": 4,
            }],
        }],
        "materials": [{
            "name": "CrateWood",
            "pbrMetallicRoughness": {
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "baseColorTexture": {"index": 0},
                "metallicFactor": 0.0,
                "roughnessFactor": 0.85,
            },
            "normalTexture": {"index": 1, "scale": 1.0},
        }],
        "textures": [{"source": 0}, {"source": 1}],
        "images": [
            {"name": "crate_base", "bufferView": 4, "mimeType": "image/png"},
            {"name": "crate_normal", "bufferView": 5, "mimeType": "image/png"},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(positions), "type": "VEC3",
             "min": [-0.5, -0.5, -0.5], "max": [0.5, 0.5, 0.5]},
            {"bufferView": 1, "componentType": 5126, "count": len(normals), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": len(uvs), "type": "VEC2"},
            {"bufferView": 3, "componentType": 5123, "count": len(indices), "type": "SCALAR"},
        ],
        "bufferViews": views,
        "buffers": [{"byteLength": len(bin_data)}],
    }
    json_bytes = align4(json.dumps(gltf, separators=(",", ":")).encode("utf-8"))
    json_bytes = json_bytes[:-4] + b" " * 4 if len(json_bytes) % 4 else json_bytes
    total = 12 + 8 + len(json_bytes) + 8 + len(bin_data)
    glb = struct.pack("<III", 0x46546C67, 2, total)
    glb += struct.pack("<II", len(json_bytes), 0x4E4F534A) + json_bytes
    glb += struct.pack("<II", len(bin_data), 0x004E4942) + bin_data
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(glb)
    print(f"wrote {OUT} ({len(glb)} bytes): {len(positions)} verts, {len(indices) // 3} tris, base {len(base_png)}B, normal {len(normal_png)}B")


if __name__ == "__main__":
    main()

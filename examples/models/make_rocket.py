#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Makes rocket.glb, a small model for trying out the import. Needs only Python.

Usage: make_rocket.py rocket.glb
"""

import json
import math
import struct
import sys
import zlib

SEGMENTS = 48


def png(width, height, pixel):
    rows = b"".join(
        b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height)
    )

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def lathe(profile):
    """Turns a list of (radius, height) around the vertical axis."""
    positions, normals, uvs, indices = [], [], [], []
    for i, (radius, height) in enumerate(profile):
        before, after = profile[max(i - 1, 0)], profile[min(i + 1, len(profile) - 1)]
        dr, dh = after[0] - before[0], after[1] - before[1]
        size = math.hypot(dr, dh)
        for s in range(SEGMENTS + 1):
            angle = 2 * math.pi * s / SEGMENTS
            c, n = math.cos(angle), -math.sin(angle)
            positions.append((radius * c, height, radius * n))
            normals.append((dh / size * c, -dr / size, dh / size * n))
            uvs.append((s / SEGMENTS, 1 - i / (len(profile) - 1)))
    row = SEGMENTS + 1
    for i in range(len(profile) - 1):
        for s in range(SEGMENTS):
            a = i * row + s
            indices += [a, a + 1, a + row + 1, a, a + row + 1, a + row]
    return positions, normals, uvs, indices


def fin():
    """A flat triangle. Its material has two sides."""
    positions = [(0.26, 0.75, 0.0), (0.27, 0.25, 0.0), (0.62, 0.05, 0.0)]
    return positions, [(0.0, 0.0, 1.0)] * 3, [(0, 0), (0, 1), (1, 1)], [0, 1, 2]


def dome(radius, steps=10):
    return [(radius * math.cos(a), radius * 0.35 * math.sin(a))
            for a in (math.pi / 2 * i / steps for i in range(steps + 1))]


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)

    def stripes(x, y):
        band = 12 <= y < 18 or 22 <= y < 24
        return (225, 60, 40) if band else (238, 236, 228)

    materials = [
        {"name": "Paint", "pbrMetallicRoughness": {
            "baseColorTexture": {"index": 0}, "metallicFactor": 0, "roughnessFactor": 0.35}},
        {"name": "Red", "doubleSided": True, "pbrMetallicRoughness": {
            "baseColorFactor": [0.75, 0.05, 0.02, 1], "metallicFactor": 0, "roughnessFactor": 0.3}},
        {"name": "Steel", "doubleSided": True, "pbrMetallicRoughness": {
            "baseColorFactor": [0.6, 0.58, 0.55, 1], "metallicFactor": 1, "roughnessFactor": 0.3}},
        {"name": "Window", "emissiveFactor": [0.1, 0.5, 0.8], "pbrMetallicRoughness": {
            "baseColorFactor": [0.02, 0.08, 0.12, 1], "metallicFactor": 0, "roughnessFactor": 0.05}},
    ]
    body = [(0.22 + 0.08 * math.sin(math.pi * (0.15 + 0.6 * i / 16)), 0.2 + 1.1 * i / 16) for i in range(17)]
    top = body[-1]
    nose = [(top[0] * math.cos(a), top[1] + 0.55 * math.sin(a))
            for a in (math.pi / 2 * i / 16 for i in range(17))]
    nozzle = [(0.24, 0.0), (0.19, 0.08), (0.15, 0.14), (body[0][0], 0.2)]
    meshes = [(body, 0), (nose, 1), (nozzle, 2), (None, 1), (dome(0.11), 3)]

    binary, views, accessors, gltf_meshes = b"", [], [], []

    def add(data):
        nonlocal binary
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
        binary += data + b"\0" * (-len(data) % 4)
        return len(views) - 1

    def accessor(values, kind):
        flat = [n for v in values for n in (v if isinstance(v, tuple) else (v,))]
        is_index = kind == "SCALAR"
        entry = {"bufferView": add(struct.pack(f"<{len(flat)}{'I' if is_index else 'f'}", *flat)),
                 "componentType": 5125 if is_index else 5126, "count": len(values), "type": kind}
        if kind == "VEC3":
            entry["min"] = [min(v[i] for v in values) for i in range(3)]
            entry["max"] = [max(v[i] for v in values) for i in range(3)]
        accessors.append(entry)
        return len(accessors) - 1

    for profile, material in meshes:
        positions, normals, uvs, indices = lathe(profile) if profile else fin()
        gltf_meshes.append({"primitives": [{
            "attributes": {"POSITION": accessor(positions, "VEC3"), "NORMAL": accessor(normals, "VEC3"),
                           "TEXCOORD_0": accessor(uvs, "VEC2")},
            "indices": accessor(indices, "SCALAR"), "material": material}]})
    image = add(png(4, 64, stripes))

    nodes = [{"name": "Rocket", "children": list(range(1, 9))}]
    nodes += [{"mesh": 0}, {"mesh": 1}, {"mesh": 2}]
    for i in range(4):
        half = math.pi * (i / 4 + 1 / 8)
        nodes.append({"mesh": 3, "rotation": [0, math.sin(half), 0, math.cos(half)]})
    # The dome looks up; turn it to the front.
    nodes.append({"mesh": 4, "translation": [0, 0.98, 0.29],
                  "rotation": [math.sin(math.pi / 4), 0, 0, math.cos(math.pi / 4)]})

    gltf = {"asset": {"version": "2.0", "generator": "NEXFORGE make_rocket.py"},
            "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes, "meshes": gltf_meshes,
            "materials": materials, "textures": [{"source": 0, "sampler": 0}],
            "samplers": [{"magFilter": 9728}],
            "images": [{"bufferView": image, "mimeType": "image/png"}],
            "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(binary)}]}
    text = json.dumps(gltf, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    with open(sys.argv[1], "wb") as file:
        file.write(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(binary)))
        file.write(struct.pack("<I4s", len(text), b"JSON") + text)
        file.write(struct.pack("<I4s", len(binary), b"BIN\0") + binary)


if __name__ == "__main__":
    main()

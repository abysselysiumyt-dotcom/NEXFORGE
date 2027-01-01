#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fails when a module includes something its layer is not allowed to use.

This turns the rules in docs/architecture.md into a test:
  * modules depend on each other in one direction only,
  * public headers do not expose graphics or window libraries,
  * runtime code does not use editor code.

When you add a module, add it to MODULES.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# Module name -> (folder, NEXFORGE headers it may include besides its own).
MODULES = {
    "core": ("engine/core", []),
    "geometry": ("engine/geometry", ["nexforge/core/"]),
    "scene": ("engine/scene", ["nexforge/core/", "nexforge/geometry/"]),
    "scene_renderer": (
        "modules/scene_renderer",
        ["nexforge/core/", "nexforge/geometry/", "nexforge/material/", "nexforge/model/", "nexforge/ray/", "nexforge/scene/"],
    ),
    "material": ("engine/material", ["nexforge/core/"]),
    "model": ("engine/model", ["nexforge/core/", "nexforge/geometry/"]),
    "project": ("engine/project", ["nexforge/core/"]),
    "platform": ("engine/platform", ["nexforge/core/"]),
    "physics": ("modules/physics", ["nexforge/core/"]),
    "scene_physics": (
        "modules/scene_physics",
        ["nexforge/core/", "nexforge/geometry/", "nexforge/model/", "nexforge/physics/", "nexforge/scene/"],
    ),
    "ray": (
        "modules/ray",
        ["nexforge/core/", "nexforge/geometry/", "nexforge/platform/vulkan_surface.hpp"],
    ),
    # The editor may use everything, but the graphics and window libraries only
    # through Ray and the platform layer.
    "editor": ("editor", ["nexforge/"]),
}

BACKEND_LIBRARIES = re.compile(r"^(vulkan/|volk\.h|GLFW/|vk_|vma|d3d|dxgi|Metal/|Jolt/)", re.IGNORECASE)
DATA_LIBRARIES = re.compile(r"^(nlohmann/|cgltf|stb_)")
EDITOR_LIBRARIES = re.compile(r"^(imgui|nexforge/(editor|studio)/)", re.IGNORECASE)
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')


def check_file(path: Path, module: str, allowed: list[str]) -> list[str]:
    problems = []
    is_public = "include" in path.relative_to(ROOT / MODULES[module][0]).parts
    own_prefix = f"nexforge/{module}/"
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        match = INCLUDE.match(line)
        if not match:
            continue
        header = match.group(1)
        where = f"{path.relative_to(ROOT).as_posix()}:{number}"
        if module != "editor" and EDITOR_LIBRARIES.match(header):
            problems.append(f"{where}: runtime code must not include editor code ({header})")
        elif header.startswith("nexforge/"):
            if not header.startswith((own_prefix, *allowed)):
                problems.append(f"{where}: '{module}' must not depend on {header}")
        elif (is_public or module == "editor") and BACKEND_LIBRARIES.match(header):
            problems.append(f"{where}: must not use {header} here; go through Ray or the platform layer")
        elif is_public and DATA_LIBRARIES.match(header):
            problems.append(f"{where}: public headers must not expose {header}")
    return problems


def main() -> int:
    problems = []
    checked = 0
    for module, (folder, allowed) in MODULES.items():
        for path in sorted((ROOT / folder).rglob("*")):
            if path.suffix in {".hpp", ".cpp", ".h", ".c"}:
                problems += check_file(path, module, allowed)
                checked += 1

    known = {folder for folder, _ in MODULES.values()}
    for parent in ("engine", "modules"):
        for path in sorted((ROOT / parent).iterdir()):
            name = path.relative_to(ROOT).as_posix()
            if path.is_dir() and name not in known:
                problems.append(f"{name}: not listed in tools/check_architecture.py")

    if checked == 0:
        problems.append("no source files were found, so nothing was checked")
    for problem in problems:
        print(problem, file=sys.stderr)
    print(f"Checked {checked} files: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())

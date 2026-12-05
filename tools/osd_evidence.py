from __future__ import annotations

import argparse
import json
import math
import struct
from pathlib import Path
from typing import Any


MAGICS = (b"\x00DSO", b"OSD\x00")


def read_entries(path: Path) -> tuple[int, list[tuple[str, list[tuple[int, tuple[float, float, float]]]]]]:
    entries: list[tuple[str, list[tuple[int, tuple[float, float, float]]]]] = []
    with path.open("rb") as source:
        magic = source.read(4)
        if magic not in MAGICS:
            raise ValueError(f"unsupported OSD magic: {magic!r}")
        version = struct.unpack("<I", source.read(4))[0]
        count = struct.unpack("<I", source.read(4))[0]
        for _ in range(count):
            name_length = struct.unpack("<B", source.read(1))[0]
            compound_name = source.read(name_length).decode("utf-8", errors="replace")
            delta_count = struct.unpack("<H", source.read(2))[0]
            deltas = []
            for _ in range(delta_count):
                vertex_index, dx, dy, dz = struct.unpack("<H3f", source.read(14))
                if abs(dx) > 1e-7 or abs(dy) > 1e-7 or abs(dz) > 1e-7:
                    deltas.append((vertex_index, (dx, dy, dz)))
            entries.append((compound_name, deltas))
    return version, entries


def delta_stats(deltas: list[tuple[int, tuple[float, float, float]]]) -> dict[str, Any]:
    if not deltas:
        return {
            "deltaCount": 0,
            "vertexIndexMin": None,
            "vertexIndexMax": None,
            "axisMean": [0.0, 0.0, 0.0],
            "axisMin": [0.0, 0.0, 0.0],
            "axisMax": [0.0, 0.0, 0.0],
            "maxMagnitude": 0.0,
        }
    vectors = [delta for _, delta in deltas]
    axis_mean = [sum(vector[axis] for vector in vectors) / len(vectors) for axis in range(3)]
    axis_min = [min(vector[axis] for vector in vectors) for axis in range(3)]
    axis_max = [max(vector[axis] for vector in vectors) for axis in range(3)]
    max_magnitude = max(math.sqrt(sum(value * value for value in vector)) for vector in vectors)
    indices = [index for index, _ in deltas]
    return {
        "deltaCount": len(deltas),
        "vertexIndexMin": min(indices),
        "vertexIndexMax": max(indices),
        "axisMean": [round(value, 7) for value in axis_mean],
        "axisMin": [round(value, 7) for value in axis_min],
        "axisMax": [round(value, 7) for value in axis_max],
        "maxMagnitude": round(max_magnitude, 7),
    }


def split_entries(
    entries: list[tuple[str, list[tuple[int, tuple[float, float, float]]]]],
    shape_names: list[str],
) -> tuple[dict[str, dict[str, Any]], list[dict[str, Any]]]:
    shapes: dict[str, dict[str, Any]] = {name: {} for name in shape_names}
    unmatched: list[dict[str, Any]] = []
    sorted_shapes = sorted(shape_names, key=len, reverse=True)
    for compound_name, deltas in entries:
        matches = [shape for shape in sorted_shapes if compound_name.startswith(shape)]
        if not matches:
            unmatched.append({"compoundName": compound_name, **delta_stats(deltas)})
            continue
        longest = len(matches[0])
        longest_matches = [shape for shape in matches if len(shape) == longest]
        if len(longest_matches) != 1:
            unmatched.append(
                {
                    "compoundName": compound_name,
                    "reason": "ambiguous shape prefix",
                    "shapeCandidates": longest_matches,
                    **delta_stats(deltas),
                }
            )
            continue
        shape_name = longest_matches[0]
        slider_name = compound_name[len(shape_name) :]
        if not slider_name:
            unmatched.append(
                {
                    "compoundName": compound_name,
                    "reason": "empty slider name",
                    **delta_stats(deltas),
                }
            )
            continue
        shapes[shape_name][slider_name] = delta_stats(deltas)
    return shapes, unmatched


def command_inspect(args: argparse.Namespace) -> dict[str, Any]:
    path = Path(args.osd)
    version, entries = read_entries(path)
    shapes, unmatched = split_entries(entries, args.shape)
    return {
        "ok": True,
        "schemaVersion": 1,
        "kind": "osdMorphEvidence",
        "osd": str(path.resolve()),
        "version": version,
        "entryCount": len(entries),
        "shapeNames": args.shape,
        "shapes": shapes,
        "unmatchedEntries": unmatched,
        "boundary": (
            "This tool reports OSD delta statistics only. It does not prove flat/heel "
            "orientation, slider direction, shared actor-level impact, or runtime behavior."
        ),
    }


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="osd-evidence")
    commands = parser.add_subparsers(dest="command", required=True)
    inspect = commands.add_parser("inspect", help="read OSD slider names and delta statistics")
    inspect.add_argument("--osd", required=True)
    inspect.add_argument("--shape", action="append", required=True)
    inspect.add_argument("--output")
    inspect.set_defaults(func=command_inspect)
    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    result = args.func(args)
    rendered = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if getattr(args, "output", None):
        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(rendered, encoding="utf-8", newline="\n")
    print(rendered, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

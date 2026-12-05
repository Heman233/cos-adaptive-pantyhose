from __future__ import annotations

import argparse
import importlib
import json
import sys
from pathlib import Path
from typing import Any


def load_nif_file(pynifly_root: Path):
    sys.path.insert(0, str(pynifly_root))
    return importlib.import_module("pyn.pynifly").NifFile


def shape_summary(shape: Any) -> dict[str, Any]:
    morphs = getattr(shape, "morphs", None)
    if morphs is None:
        morph_names: list[str] = []
        morph_type = "unavailable"
    elif isinstance(morphs, dict):
        morph_names = sorted(str(name) for name in morphs)
        morph_type = "dict"
    else:
        try:
            morph_names = sorted(
                {
                    str(item[0] if isinstance(item, (list, tuple)) else item)
                    for item in morphs
                }
            )
        except TypeError:
            morph_names = []
        morph_type = type(morphs).__name__
    return {
        "name": str(shape.name),
        "vertexCount": len(shape.verts),
        "boneCount": len(getattr(shape, "bone_weights", {}) or {}),
        "morphType": morph_type,
        "morphNames": morph_names,
    }


def command_inspect(args: argparse.Namespace) -> dict[str, Any]:
    nif_root = Path(args.nif)
    nif_class = load_nif_file(Path(args.pynifly_root))
    nif = nif_class(str(nif_root))
    shapes = [shape_summary(shape) for shape in nif.shapes]
    return {
        "ok": True,
        "schemaVersion": 1,
        "kind": "nifMorphEvidence",
        "nif": str(nif_root.resolve()),
        "shapes": shapes,
        "boundary": (
            "This tool lists mesh shape and morph identifiers. It does not establish "
            "slider direction, flat/heel endpoints, or actor-level shared impact."
        ),
    }


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="nif-morph-evidence")
    commands = parser.add_subparsers(dest="command", required=True)
    inspect = commands.add_parser("inspect", help="list NIF shapes and morph identifiers")
    inspect.add_argument("--nif", required=True)
    inspect.add_argument("--pynifly-root", required=True)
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

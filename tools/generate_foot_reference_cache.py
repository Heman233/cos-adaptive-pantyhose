from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import sys

import numpy as np


WORKSPACE = Path(__file__).resolve().parents[1]
ADEPTIVE_TOOL = WORKSPACE.parents[1] / "tools" / "AdeptivePantyhose-OARFix"
if str(ADEPTIVE_TOOL) not in sys.path:
    sys.path.insert(0, str(ADEPTIVE_TOOL))

from footwear_fit.core import _load_nif  # noqa: E402
from footwear_fit.tripfile import TripFile  # noqa: E402


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest().upper()


def transform_is_identity(shape) -> bool:
    transform = shape.global_transform
    translation = np.asarray(list(transform.translation), dtype=float)
    rotation = np.asarray(
        [list(row) for row in transform.rotation],
        dtype=float,
    )
    return bool(
        np.allclose(translation, 0.0, atol=1.0e-6)
        and np.allclose(rotation, np.eye(3), atol=1.0e-6)
        and math.isclose(float(transform.scale), 1.0, abs_tol=1.0e-6)
    )


def classify_foot_bone(name: str) -> str:
    folded = name.casefold()
    if "toe" in folded:
        return "toe"
    if "footik" in folded or "ikfoot" in folded:
        return "none"
    if "foot" in folded:
        return "foot"
    return "none"


def capture_weights(shape, vertex_count: int) -> tuple[np.ndarray, np.ndarray]:
    foot = np.zeros(vertex_count, dtype=float)
    toe = np.zeros(vertex_count, dtype=float)
    for bone_name, entries in shape.bone_weights.items():
        destination = {
            "foot": foot,
            "toe": toe,
        }.get(classify_foot_bone(str(bone_name)))
        if destination is None:
            continue
        for vertex_index, weight in entries:
            index = int(vertex_index)
            value = float(weight)
            if index < 0 or index >= vertex_count:
                raise ValueError(
                    f"bone weight vertex {index} is outside {vertex_count} vertices"
                )
            if math.isfinite(value) and value > 0.0:
                destination[index] += value
    return foot, toe


def build_reference(
    nif_path: Path,
    tri_path: Path,
    shape_name: str,
    profile_ids: list[str],
    source_stocking_key: str,
) -> tuple[dict, dict]:
    nif = _load_nif(nif_path)
    shape = next((item for item in nif.shapes if item.name == shape_name), None)
    if shape is None:
        raise ValueError(f"{nif_path}: shape {shape_name!r} was not found")
    if not transform_is_identity(shape):
        raise ValueError(f"{nif_path}:{shape_name}: transform is not identity")

    vertices = np.asarray(shape.verts, dtype=float)
    triangles = np.asarray(shape.tris, dtype=int)
    if vertices.ndim != 2 or vertices.shape[1] != 3:
        raise ValueError("shape vertices must be an N x 3 array")
    if triangles.ndim != 2 or triangles.shape[1] != 3:
        raise ValueError("shape triangles must be an N x 3 array")
    if not np.isfinite(vertices).all():
        raise ValueError("shape contains a non-finite vertex")
    if triangles.size and (
        int(triangles.min()) < 0 or int(triangles.max()) >= len(vertices)
    ):
        raise ValueError("shape triangle index is outside the vertex array")

    trip_shape = TripFile.load(tri_path).shape(shape_name)
    if trip_shape is None:
        raise ValueError(f"{tri_path}: shape {shape_name!r} was not found")
    noheel = trip_shape.morph("NoHeel")
    if noheel is None:
        raise ValueError(f"{tri_path}:{shape_name}: NoHeel morph was not found")

    foot_weights, toe_weights = capture_weights(shape, len(vertices))
    foot_indices = [
        index
        for index in range(len(vertices))
        if math.isfinite(float(foot_weights[index]))
        and math.isfinite(float(toe_weights[index]))
        and float(foot_weights[index]) + float(toe_weights[index]) > 1.0e-4
    ]
    if not foot_indices:
        raise ValueError("shape has no Foot/Toe weighted foot vertices")

    local_index = np.full(len(vertices), -1, dtype=int)
    for local, global_index in enumerate(foot_indices):
        local_index[global_index] = local

    local_triangles: list[list[int]] = []
    for triangle in triangles:
        mapped = local_index[triangle]
        if np.any(mapped < 0):
            continue
        local_triangles.append([int(value) for value in mapped])
    if not local_triangles:
        raise ValueError("shape has no triangle fully inside the foot weights")

    flat_vertices = vertices + noheel.delta(len(vertices), value=1.0)
    foot = np.asarray(foot_indices, dtype=int)
    reference = {
        "profileIds": profile_ids,
        "sourceStockingKey": source_stocking_key,
        "sourceShapeName": shape_name,
        "triangles": [value for row in local_triangles for value in row],
        "flatVertices": flat_vertices[foot].reshape(-1).tolist(),
        "footWeights": foot_weights[foot].tolist(),
        "toeWeights": toe_weights[foot].tolist(),
    }
    summary = {
        "vertices": len(foot_indices),
        "triangles": len(local_triangles),
        "noHeelMultiplier": float(noheel.multiplier),
        "noHeelVertexCount": int(noheel.vertex_count),
    }
    return reference, summary


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--nif", required=True, type=Path)
    parser.add_argument("--tri", required=True, type=Path)
    parser.add_argument("--shape", required=True)
    parser.add_argument(
        "--profile-id",
        action="append",
        required=True,
        dest="profile_ids",
    )
    parser.add_argument("--source-stocking-key", required=True)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    nif_path = args.nif.resolve()
    tri_path = args.tri.resolve()
    reference, summary = build_reference(
        nif_path,
        tri_path,
        args.shape,
        args.profile_ids,
        args.source_stocking_key,
    )
    output = {
        "schemaVersion": 1,
        "kind": "footReferenceCache",
        "references": [reference],
        "source": {
            "nif": nif_path.name,
            "nifSha256": sha256(nif_path),
            "tri": tri_path.name,
            "triSha256": sha256(tri_path),
            "shape": args.shape,
            **summary,
        },
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(output, ensure_ascii=False, separators=(",", ":")) + "\n",
        encoding="utf-8",
    )
    print(json.dumps({"ok": True, "output": str(args.output), **summary}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

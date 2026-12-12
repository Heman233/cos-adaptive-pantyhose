from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import math
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any


WORKSPACE = Path(__file__).resolve().parents[1]
SKYRIM_ROOT = WORKSPACE.parents[2]
FIT_CLI = SKYRIM_ROOT / "_agent" / "scripts" / "adeptive-pantyhose-fit.cmd"
FOOTWEAR_TOOL_ROOT = SKYRIM_ROOT / "_agent" / "tools" / "AdeptivePantyhose-OARFix"
SLOT_NAMES = {
    "kHead",
    "kHair",
    "kBody",
    "kHands",
    "kForearms",
    "kAmulet",
    "kRing",
    "kFeet",
    "kCalves",
    "kShield",
    "kTail",
    "kLongHair",
    "kCirclet",
    "kEars",
    "kModMouth",
    "kModNeck",
    "kModChest",
    "kModChestPrimary",
    "kModChestSecondary",
    "kModBack",
    "kModMisc",
    "kModMisc1",
    "kModMisc2",
    "kModPelvis",
    "kModPelvisPrimary",
    "kModPelvisSecondary",
    "kModLegRight",
    "kModLegLeft",
    "kModShoulder",
    "kModArmLeft",
    "kModArmRight",
}
FORM_KEY = re.compile(r"^.+[|][0-9A-F]{6}$")
PROFILE_ID = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*$")


def read_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


def write_json(path: Path, payload: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )


def finite_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)


def validate_profile(profile: Any) -> list[str]:
    errors: list[str] = []
    if not isinstance(profile, dict):
        return ["root must be an object"]
    if profile.get("schemaVersion") != 2:
        errors.append("schemaVersion must be 2")
    if profile.get("kind") != "stockingProfile":
        errors.append("kind must be stockingProfile")

    profile_id = profile.get("id")
    if not isinstance(profile_id, str) or not PROFILE_ID.fullmatch(profile_id):
        errors.append("id must match [A-Za-z0-9][A-Za-z0-9._-]*")

    selector = profile.get("selector")
    if not isinstance(selector, dict):
        errors.append("selector must be an object")
        selector = {}
    for field in ("stockingKeys", "stockingEditorIds", "stockingAssetKeys", "slots"):
        value = selector.get(field, [])
        if not isinstance(value, list) or not all(isinstance(item, str) and item for item in value):
            errors.append(f"selector.{field} must be an array of non-empty strings")
    slots = selector.get("slots", ["kCalves"])
    for slot in slots if isinstance(slots, list) else []:
        if slot not in SLOT_NAMES:
            errors.append(f"unsupported selector slot: {slot}")
    if selector.get("matchAll") is True and any(
        selector.get(field) for field in ("stockingKeys", "stockingEditorIds", "stockingAssetKeys")
    ):
        errors.append("selector.matchAll cannot be combined with stocking match lists")

    channels = profile.get("channels")
    if not isinstance(channels, list) or not channels:
        errors.append("channels must be a non-empty array")
        channels = []
    seen_channels: set[str] = set()
    for index, channel in enumerate(channels):
        prefix = f"channels[{index}]"
        if not isinstance(channel, dict):
            errors.append(f"{prefix} must be an object")
            continue
        name = channel.get("name")
        if not isinstance(name, str) or not name:
            errors.append(f"{prefix}.name must be non-empty")
        elif name.casefold() in seen_channels:
            errors.append(f"duplicate channel name: {name}")
        else:
            seen_channels.add(name.casefold())
        minimum = channel.get("min")
        maximum = channel.get("max")
        if not finite_number(minimum) or not finite_number(maximum) or minimum >= maximum:
            errors.append(f"{prefix} requires finite min < max")
        points = channel.get("points", [])
        if not isinstance(points, list) or not points:
            errors.append(f"{prefix}.points must be a non-empty array")
            continue
        elevations: list[float] = []
        for point_index, point in enumerate(points):
            point_prefix = f"{prefix}.points[{point_index}]"
            if not isinstance(point, dict):
                errors.append(f"{point_prefix} must be an object")
                continue
            elevation = point.get("heelElevation")
            value = point.get("value")
            if not finite_number(elevation) or not finite_number(value):
                errors.append(f"{point_prefix} requires finite heelElevation and value")
                continue
            if finite_number(minimum) and finite_number(maximum) and not minimum <= value <= maximum:
                errors.append(f"{point_prefix}.value is outside channel range")
            elevations.append(float(elevation))
        if elevations != sorted(elevations):
            errors.append(f"{prefix}.points must be sorted by heelElevation")
        if len(elevations) != len(set(elevations)):
            errors.append(f"{prefix}.points contains duplicate heelElevation")

    shoe_rules = profile.get("shoeRules", [])
    if not isinstance(shoe_rules, list):
        errors.append("shoeRules must be an array")
        shoe_rules = []
    seen_rules: set[str] = set()
    for index, rule in enumerate(shoe_rules):
        prefix = f"shoeRules[{index}]"
        if not isinstance(rule, dict):
            errors.append(f"{prefix} must be an object")
            continue
        key = rule.get("key")
        if key:
            if not isinstance(key, str) or not FORM_KEY.fullmatch(key):
                errors.append(f"{prefix}.key must be Plugin.esp|XXXXXX")
            elif key.casefold() in seen_rules:
                errors.append(f"duplicate shoe rule key: {key}")
            else:
                seen_rules.add(key.casefold())
        assets = rule.get("assetModels", [])
        if not key and not assets:
            errors.append(f"{prefix} requires key or assetModels")
        if assets and (
            not isinstance(assets, list)
            or not all(isinstance(asset, str) and asset for asset in assets)
        ):
            errors.append(f"{prefix}.assetModels must be an array of non-empty strings")
        if not finite_number(rule.get("heelElevation")):
            errors.append(f"{prefix}.heelElevation must be finite")
        confidence = rule.get("confidence", 1.0)
        if not finite_number(confidence) or not 0.0 <= confidence <= 1.0:
            errors.append(f"{prefix}.confidence must be 0..1")

    keyword_rules = profile.get("keywordRules", [])
    if not isinstance(keyword_rules, list):
        errors.append("keywordRules must be an array")
    else:
        for index, rule in enumerate(keyword_rules):
            prefix = f"keywordRules[{index}]"
            if not isinstance(rule, dict) or not isinstance(rule.get("contains"), str):
                errors.append(f"{prefix}.contains must be a string")
            if not finite_number(rule.get("heelElevation")):
                errors.append(f"{prefix}.heelElevation must be finite")
            confidence = rule.get("confidence", 0.5)
            if not finite_number(confidence) or not 0.0 <= confidence <= 1.0:
                errors.append(f"{prefix}.confidence must be 0..1")
    return errors


def iter_profile_paths(path: Path) -> list[Path]:
    if path.is_file():
        return [path]
    if path.is_dir():
        return sorted(path.glob("*.json"))
    raise FileNotFoundError(path)


def command_check(args: argparse.Namespace) -> dict[str, Any]:
    rows: list[dict[str, Any]] = []
    ok = True
    for path in iter_profile_paths(Path(args.path)):
        try:
            errors = validate_profile(read_json(path))
        except Exception as exc:  # noqa: BLE001 - CLI must report parse failures
            errors = [f"{type(exc).__name__}: {exc}"]
        rows.append({"path": str(path), "ok": not errors, "errors": errors})
        ok = ok and not errors
    return {"ok": ok, "profiles": rows}


def build_cos_profile(baseline: dict[str, Any]) -> dict[str, Any]:
    active = [item for item in baseline["stockings"] if item.get("enabled")]
    active_asset_keys = {
        item["assetKey"].casefold()
        for item in baseline["stockingAssets"]
        if item.get("status") == "active"
    }
    shoe_assets = {item["assetKey"].casefold(): item for item in baseline["shoeAssets"]}
    shoe_rules: list[dict[str, Any]] = []
    for shoe in baseline["shoes"]:
        asset = shoe_assets.get(shoe["assetKey"].casefold(), {})
        shoe_rules.append(
            {
                "key": shoe["key"],
                "category": shoe["category"],
                "heelElevation": 1.0 if shoe["category"] == "high_heel" else 0.0,
                "confidence": 1.0,
                "source": "formkey",
                "assetModels": [asset.get("assetKey", shoe["assetKey"])],
            }
        )
    noheel_default = float(baseline["defaults"]["noheel"])
    noheel_high = float(baseline["defaults"]["highHeelNoheel"])
    return {
        "$schema": "../../schemas/profile.schema.json",
        "schemaVersion": 2,
        "kind": "stockingProfile",
        "id": "cos-caenarvon",
        "name": "Cos × Caenarvon 精确适配",
        "enabled": True,
        "builtIn": True,
        "priority": 100,
        "selector": {
            "matchAll": False,
            "stockingKeys": [item["key"] for item in active],
            "stockingEditorIds": [],
            "stockingAssetKeys": sorted(active_asset_keys),
            "slots": ["kCalves"],
        },
        "channels": [
            {
                "name": "NoHeel",
                "min": -3.0,
                "max": 2.0,
                "points": [
                    {"heelElevation": 0.0, "value": noheel_default},
                    {"heelElevation": 1.0, "value": noheel_high},
                ],
            }
        ],
        "shoeRules": shoe_rules,
        "keywordRules": [],
    }


def command_export_cos(args: argparse.Namespace) -> dict[str, Any]:
    baseline_path = Path(args.baseline)
    profile = build_cos_profile(read_json(baseline_path))
    errors = validate_profile(profile)
    if errors:
        return {"ok": False, "errors": errors}
    output = Path(args.output)
    write_json(output, profile)
    return {
        "ok": True,
        "output": str(output),
        "activeStockings": len(profile["selector"]["stockingKeys"]),
        "shoeRules": len(profile["shoeRules"]),
    }


def command_import(args: argparse.Namespace) -> dict[str, Any]:
    source = Path(args.source)
    destination_dir = Path(args.destination_dir)
    profile = read_json(source)
    errors = validate_profile(profile)
    if errors:
        return {"ok": False, "errors": errors}
    destination = destination_dir / source.name
    if destination.exists() and not args.force:
        return {
            "ok": False,
            "error": f"destination exists; use --force with a separate backup: {destination}",
        }
    destination_dir.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, destination)
    return {
        "ok": True,
        "source": str(source),
        "destination": str(destination),
        "profileId": profile["id"],
    }


def command_export(args: argparse.Namespace) -> dict[str, Any]:
    source = Path(args.profile)
    destination = Path(args.output)
    profile = read_json(source)
    errors = validate_profile(profile)
    if errors:
        return {"ok": False, "errors": errors}
    if destination.exists() and not args.force:
        return {"ok": False, "error": f"output exists; use --force: {destination}"}
    write_json(destination, profile)
    return {"ok": True, "source": str(source), "output": str(destination)}


def command_resolve(args: argparse.Namespace) -> dict[str, Any]:
    profile = read_json(Path(args.profile))
    errors = validate_profile(profile)
    if errors:
        return {"ok": False, "errors": errors}
    normalized_key = (args.key or "").casefold()
    asset_keys = {item.casefold() for item in args.asset_key}
    if normalized_key:
        for rule in profile.get("shoeRules", []):
            if (rule.get("key") or "").casefold() == normalized_key:
                return {
                    "ok": True,
                    "source": rule.get("source", "formkey"),
                    "confidence": rule.get("confidence", 1.0),
                    "heelElevation": rule["heelElevation"],
                    "rule": rule,
                }
    for rule in profile.get("shoeRules", []):
        matched_assets = asset_keys.intersection(
            item.casefold() for item in rule.get("assetModels", [])
        )
        if matched_assets:
            return {
                "ok": True,
                "source": rule.get("source", "asset"),
                "confidence": rule.get("confidence", 1.0),
                "heelElevation": rule["heelElevation"],
                "matchedAssets": sorted(matched_assets),
                "rule": rule,
            }
    search_text = f"{args.editor_id} {args.name}".casefold()
    for rule in profile.get("keywordRules", []):
        if rule["contains"].casefold() in search_text:
            return {
                "ok": True,
                "source": "keyword",
                "confidence": rule.get("confidence", 0.5),
                "heelElevation": rule["heelElevation"],
                "rule": rule,
            }
    return {
        "ok": True,
        "source": "unresolved",
        "confidence": 0.0,
        "heelElevation": None,
        "reason": "no explicit rule matched; runtime must not guess",
    }


def migrate_override_record(record: dict[str, Any]) -> dict[str, Any]:
    migrated = dict(record)
    channels = migrated.get("channels")
    if not isinstance(channels, dict):
        channels = {}
    if "noheel" in migrated and "NoHeel" not in channels:
        channels["NoHeel"] = migrated["noheel"]
    migrated["channels"] = channels
    migrated.setdefault("enabled", True)
    profile_id = migrated.get("profileId")
    explicitly_legacy = migrated.get("legacy") is True
    if not isinstance(profile_id, str) or not PROFILE_ID.fullmatch(profile_id):
        if isinstance(profile_id, str) and profile_id:
            migrated["legacyReason"] = f"invalid-profile-id:{profile_id}"
        else:
            migrated.setdefault("legacyReason", "missing-profile-id")
        migrated.pop("profileId", None)
        migrated["legacy"] = True
    elif explicitly_legacy:
        migrated.setdefault("legacyReason", "explicit-legacy-record")
    else:
        migrated.pop("legacy", None)
        migrated.pop("legacyReason", None)
    return migrated


def command_migrate_overrides(args: argparse.Namespace) -> dict[str, Any]:
    source = Path(args.input)
    output = Path(args.output)
    payload = read_json(source)
    version = payload.get("schemaVersion") if isinstance(payload, dict) else None
    if version not in (1, 2):
        return {"ok": False, "error": f"unsupported schemaVersion: {version}"}
    shoes = payload.get("shoes") if isinstance(payload, dict) else None
    if not isinstance(shoes, list):
        return {"ok": False, "error": "shoes must be an array"}
    if output.exists() and not args.force:
        return {"ok": False, "error": f"output exists; use --force: {output}"}
    if version == 1:
        backup = output.with_name(output.name + ".v1.json")
        if not backup.exists():
            backup.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, backup)

    migrated = {
        "schemaVersion": 2,
        "shoes": [migrate_override_record(record) for record in shoes if isinstance(record, dict)],
    }
    write_json(output, migrated)
    report = {
        "ok": True,
        "input": str(source),
        "output": str(output),
        "inputSchemaVersion": version,
        "outputSchemaVersion": 2,
        "records": len(migrated["shoes"]),
        "legacyRecords": sum(
            1 for record in migrated["shoes"] if record.get("legacy") is True
        ),
        "generatedAtUtc": dt.datetime.now(dt.timezone.utc).isoformat(),
    }
    report_path = output.with_name(output.name + ".migration.json")
    write_json(report_path, report)
    report["report"] = str(report_path)
    return report


def command_classify(args: argparse.Namespace) -> dict[str, Any]:
    nif = Path(args.nif)
    if not nif.is_file():
        return {"ok": False, "error": f"NIF not found: {nif}"}
    command = [
        str(FIT_CLI),
        "shoes",
        "inspect",
        "--nif",
        str(nif),
        "--feet-shape",
        args.feet_shape,
        "--json",
    ]
    result = subprocess.run(
        command,
        cwd=SKYRIM_ROOT,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    try:
        evidence = json.loads(result.stdout)
    except json.JSONDecodeError:
        return {
            "ok": False,
            "error": "geometry tool did not return JSON",
            "exitCode": result.returncode,
            "stderr": result.stderr[-2000:],
        }
    usable = bool(evidence.get("usable"))
    return {
        "ok": result.returncode == 0,
        "schemaVersion": 1,
        "kind": "shoeClassification",
        "nif": str(nif.resolve()),
        "source": "geometry",
        "status": "requires_height_calibration" if usable else "unsupported",
        "heelElevation": None,
        "confidence": 0.0,
        "reason": (
            "Feet/鞋壳结构可读取，但当前检查协议不能无猜测地证明脚跟高度；"
            "请结合校准鞋或人工脚部状态。"
            if usable
            else "缺少可用 Feet 或鞋壳几何；不猜测脚部状态。"
        ),
        "evidence": evidence,
    }


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest().upper()


def normalize_asset_path(value: str) -> str:
    return value.replace("\\", "/").strip("/").casefold()


def tri_candidate_paths(nif_relative: str) -> list[str]:
    path = Path(nif_relative.replace("\\", "/"))
    stem = path.stem
    candidates: list[str] = []
    for suffix in ("_0", "_1"):
        if stem.casefold().endswith(suffix):
            candidates.append((path.parent / f"{stem[:-2]}.tri").as_posix())
            break
    candidates.append((path.parent / f"{stem}.tri").as_posix())
    candidates.append((path.parent / f"{stem}_1.tri").as_posix())
    candidates.append((path.parent / f"{stem}_0.tri").as_posix())
    result: list[str] = []
    seen: set[str] = set()
    for candidate in candidates:
        normalized = normalize_asset_path(candidate)
        if normalized not in seen:
            seen.add(normalized)
            result.append(candidate)
    return result


def verified_winner(path_value: str, expected_sha256: str) -> dict[str, Any]:
    path = Path(path_value)
    if not path.is_file():
        return {"ok": False, "path": str(path), "error": "winner file not found"}
    actual_hash = sha256_file(path)
    expected = expected_sha256.upper()
    if expected and actual_hash != expected:
        return {
            "ok": True,
            "path": str(path),
            "bytes": path.stat().st_size,
            "sha256": actual_hash,
            "expectedSha256": expected,
            "sha256ChangedSinceEvidence": True,
        }
    return {
        "ok": True,
        "path": str(path),
        "bytes": path.stat().st_size,
        "sha256": actual_hash,
    }


def mesh_relative_path(path: Path) -> str:
    parts = list(path.parts)
    for index, part in enumerate(parts):
        if part.casefold() == "meshes":
            return "/".join(parts[index:])
    return path.as_posix()


def resolve_workbench_source(
    workbench: Path,
    relative_path: str,
    cache: dict[str, dict[str, Any]],
) -> dict[str, Any]:
    key = normalize_asset_path(relative_path)
    if key in cache:
        return cache[key]
    result = subprocess.run(
        [str(workbench), "source", relative_path, "--json"],
        cwd=SKYRIM_ROOT,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    try:
        payload = json.loads(result.stdout)
    except json.JSONDecodeError:
        payload = {
            "ok": False,
            "error": "Workbench source did not return JSON",
            "exitCode": result.returncode,
            "stderr": result.stderr[-2000:],
        }
    cache[key] = payload
    return payload


def load_trip_morphs(path: Path) -> list[dict[str, Any]]:
    tool_root = str(FOOTWEAR_TOOL_ROOT)
    if tool_root not in sys.path:
        sys.path.insert(0, tool_root)
    from footwear_fit.tripfile import TripFile

    trip = TripFile.load(path)
    shapes = []
    for shape in trip.shapes:
        shapes.append(
            {
                "name": shape.name,
                "morphs": [
                    {
                        "name": morph.name,
                        "vertexCount": morph.vertex_count,
                        "multiplier": morph.multiplier,
                    }
                    for morph in shape.morphs
                ],
            }
        )
    return shapes


def command_build_shoe_morph_index(args: argparse.Namespace) -> dict[str, Any]:
    baseline_path = Path(args.baseline)
    evidence_path = Path(args.evidence)
    output_path = Path(args.output)
    baseline = read_json(baseline_path)
    evidence = read_json(evidence_path)
    shoe_assets = baseline.get("shoeAssets", [])
    source_by_path = evidence.get("sourceByPath", {})
    source_index = {
        normalize_asset_path(path): value
        for path, value in source_by_path.items()
        if isinstance(path, str) and isinstance(value, dict)
    }
    workbench = Path(args.workbench)
    source_cache: dict[str, dict[str, Any]] = {}

    if not isinstance(shoe_assets, list) or not shoe_assets:
        return {"ok": False, "error": "baseline.shoeAssets must be a non-empty array"}
    if evidence.get("sourceProfile") != baseline.get("target", {}).get("profile"):
        return {
            "ok": False,
            "error": "Asset evidence sourceProfile does not match baseline target.profile",
        }

    assets: list[dict[str, Any]] = []
    errors: list[dict[str, Any]] = []
    seen_asset_keys: set[str] = set()
    for asset in shoe_assets:
        if not isinstance(asset, dict):
            errors.append({"assetKey": None, "error": "asset record is not an object"})
            continue
        asset_key = str(asset.get("assetKey", ""))
        normalized_asset_key = asset_key.casefold()
        if not asset_key or normalized_asset_key in seen_asset_keys:
            errors.append(
                {
                    "assetKey": asset_key,
                    "error": "empty or duplicate assetKey",
                }
            )
            continue
        seen_asset_keys.add(normalized_asset_key)

        nif_relative = str(asset.get("nif", ""))
        nif_evidence = asset.get("evidence", {})
        nif_verification = verified_winner(
            str(nif_evidence.get("winnerPath", "")),
            str(nif_evidence.get("sha256", "")),
        )
        if not nif_verification["ok"]:
            errors.append(
                {
                    "assetKey": asset_key,
                    "kind": "nif",
                    "error": nif_verification["error"],
                    "verification": nif_verification,
                }
            )

        nif_path = Path(str(nif_evidence.get("winnerPath", "")))
        nif_stem = Path(nif_relative.replace("\\", "/")).stem
        tri_stem = nif_stem[:-2] if nif_stem.casefold().endswith(("_0", "_1")) else nif_stem
        accepted_tri_stems = {
            tri_stem.casefold(),
            f"{tri_stem}_0".casefold(),
            f"{tri_stem}_1".casefold(),
        }
        tri_candidates: dict[str, Path] = {}
        match_paths = [
            Path(str(match.get("path", "")))
            for match in nif_evidence.get("matches", [])
            if isinstance(match, dict) and match.get("path")
        ]
        if nif_path.is_file():
            match_paths.append(nif_path)
        for match_path in match_paths:
            if not match_path.is_file():
                continue
            try:
                siblings = list(match_path.parent.glob("*.tri"))
            except OSError:
                continue
            for sibling in siblings:
                if sibling.stem.casefold() in accepted_tri_stems:
                    tri_candidates.setdefault(normalize_asset_path(str(sibling)), sibling)

        tri_relative = ""
        tri_evidence: dict[str, Any] = {}
        for candidate_path in sorted(tri_candidates.values(), key=lambda item: str(item).casefold()):
            relative = mesh_relative_path(candidate_path)
            source_result = resolve_workbench_source(workbench, relative, source_cache)
            winner = source_result.get("winner", {}) if source_result.get("ok") else {}
            winner_path = str(winner.get("path", ""))
            if not winner_path or not Path(winner_path).is_file():
                continue
            tri_relative = relative
            tri_evidence = {
                "winnerOwner": winner.get("owner", ""),
                "winnerSource": winner.get("source", ""),
                "winnerPriority": winner.get("priority_rank"),
                "winnerPath": winner_path,
                "matches": source_result.get("matches", []),
            }
            break

        if not tri_candidates:
            for candidate in tri_candidate_paths(nif_relative):
                evidence_match = source_index.get(normalize_asset_path(candidate))
                if evidence_match is not None:
                    tri_relative = candidate
                    tri_evidence = evidence_match
                    break

        tri_verification = verified_winner(
            str(tri_evidence.get("winnerPath", "")),
            str(tri_evidence.get("sha256", "")),
        )
        shapes: list[dict[str, Any]] = []
        if not tri_relative or not tri_verification["ok"]:
            errors.append(
                {
                    "assetKey": asset_key,
                    "kind": "tri",
                    "error": "TRI winner not found or could not be verified",
                    "nifRelative": nif_relative,
                    "candidates": tri_candidate_paths(nif_relative),
                    "verification": tri_verification,
                }
            )
        else:
            try:
                shapes = load_trip_morphs(Path(tri_verification["path"]))
            except Exception as exc:  # noqa: BLE001 - stable diagnostic contract
                errors.append(
                    {
                        "assetKey": asset_key,
                        "kind": "tri",
                        "error": f"{type(exc).__name__}: {exc}",
                    }
                )

        morph_names = sorted(
            {
                str(morph.get("name", ""))
                for shape in shapes
                for morph in shape.get("morphs", [])
                if morph.get("name")
            },
            key=str.casefold,
        )
        morph_folded = {name.casefold() for name in morph_names}
        assets.append(
            {
                "assetKey": asset_key,
                "plugin": asset.get("plugin", ""),
                "nifRelative": nif_relative,
                "triRelative": tri_relative,
                "nifWinner": {
                    "owner": nif_evidence.get("winnerOwner", ""),
                    "source": nif_evidence.get("winnerSource", ""),
                    "path": nif_evidence.get("winnerPath", ""),
                    "sha256": nif_evidence.get("sha256", ""),
                    "verification": nif_verification,
                },
                "triWinner": {
                    "owner": tri_evidence.get("winnerOwner", ""),
                    "source": tri_evidence.get("winnerSource", ""),
                    "path": tri_evidence.get("winnerPath", ""),
                    "sha256": tri_evidence.get("sha256", ""),
                    "verification": tri_verification,
                },
                "morphNames": morph_names,
                "hasNoHeel": "noheel" in morph_folded,
                "hasHeel": "heel" in morph_folded,
                "shapes": shapes,
            }
        )

    assets.sort(key=lambda item: str(item["assetKey"]).casefold())
    by_morph: dict[str, list[str]] = {}
    for asset in assets:
        for morph_name in asset["morphNames"]:
            by_morph.setdefault(morph_name, []).append(asset["assetKey"])
    for names in by_morph.values():
        names.sort(key=str.casefold)

    parsed_assets = sum(
        1
        for asset in assets
        if asset["triWinner"]["verification"].get("ok")
    )
    result = {
        "ok": not errors and parsed_assets == len(assets),
        "schemaVersion": 1,
        "kind": "shoeAssetMorphIndex",
        "generatedAtUtc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "sourceProfile": evidence.get("sourceProfile", ""),
        "sourceBaseline": str(baseline_path.resolve()),
        "sourceEvidence": str(evidence_path.resolve()),
        "counts": {
            "uniqueAssets": len(assets),
            "parsedAssets": parsed_assets,
            "failedAssets": len({error.get("assetKey") for error in errors}),
            "assetsWithNoHeel": sum(asset["hasNoHeel"] for asset in assets),
            "assetsWithHeel": sum(asset["hasHeel"] for asset in assets),
            "morphNames": len(by_morph),
        },
        "byMorph": by_morph,
        "assets": assets,
        "errors": errors,
    }
    write_json(output_path, result)
    result["output"] = str(output_path.resolve())
    return result


def evaluate_channel_value(
    channel: dict[str, Any],
    heel_elevation: float,
) -> float:
    points = sorted(
        (
            (float(point["heelElevation"]), float(point["value"]))
            for point in channel.get("points", [])
            if isinstance(point, dict)
            and finite_number(point.get("heelElevation"))
            and finite_number(point.get("value"))
        ),
        key=lambda item: item[0],
    )
    if not points:
        return 0.0
    minimum = float(channel.get("min", -3.0))
    maximum = float(channel.get("max", 2.0))
    if heel_elevation <= points[0][0]:
        return min(max(points[0][1], minimum), maximum)
    for (left_elevation, left_value), (right_elevation, right_value) in zip(
        points,
        points[1:],
    ):
        if heel_elevation <= right_elevation:
            span = right_elevation - left_elevation
            alpha = (
                (heel_elevation - left_elevation) / span
                if span > 0.00001
                else 0.0
            )
            return min(max(left_value + (right_value - left_value) * alpha, minimum), maximum)
    return min(max(points[-1][1], minimum), maximum)


def command_collision(args: argparse.Namespace) -> dict[str, Any]:
    index = read_json(Path(args.index))
    index_assets = {
        str(asset.get("assetKey", "")).casefold(): asset
        for asset in index.get("assets", [])
        if isinstance(asset, dict) and asset.get("assetKey")
    }
    if not index_assets:
        return {"ok": False, "error": "asset morph index has no assets"}

    baseline = read_json(Path(args.baseline)) if args.baseline else {}
    baseline_asset_by_key = {
        str(shoe.get("key", "")).casefold(): str(shoe.get("assetKey", "")).casefold()
        for shoe in baseline.get("shoes", [])
        if isinstance(shoe, dict) and shoe.get("key") and shoe.get("assetKey")
    }

    reports = []
    any_invalid = False
    for profile_path_value in args.profile:
        profile_path = Path(profile_path_value)
        profile = read_json(profile_path)
        validation_errors = validate_profile(profile)
        if validation_errors:
            any_invalid = True
            reports.append(
                {
                    "profile": str(profile_path.resolve()),
                    "id": profile.get("id", ""),
                    "ok": False,
                    "validationErrors": validation_errors,
                }
            )
            continue

        reachable: dict[str, dict[str, Any]] = {}
        for rule in profile.get("shoeRules", []):
            if not isinstance(rule, dict):
                continue
            rule_assets = {
                str(asset).casefold()
                for asset in rule.get("assetModels", [])
                if isinstance(asset, str) and asset
            }
            if rule.get("key"):
                mapped = baseline_asset_by_key.get(str(rule["key"]).casefold())
                if mapped:
                    rule_assets.add(mapped)
            elevation = rule.get("heelElevation", 0.0)
            if not finite_number(elevation):
                elevation = 0.0
            for asset_key in rule_assets:
                if asset_key in index_assets:
                    reachable[asset_key] = {
                        "heelElevation": float(elevation),
                        "rule": rule.get("key")
                        or ",".join(rule.get("assetModels", []))
                        or "<asset rule>",
                    }

        collision_channels = []
        for channel in profile.get("channels", []):
            if not isinstance(channel, dict):
                continue
            channel_name = str(channel.get("name", ""))
            target_assets = [
                asset_key
                for asset_key, asset in index_assets.items()
                if channel_name.casefold()
                in {
                    str(name).casefold()
                    for name in asset.get("morphNames", [])
                    if isinstance(name, str)
                }
            ]
            target_assets.sort(key=str.casefold)
            reachable_targets = [
                asset_key for asset_key in target_assets if asset_key in reachable
            ]
            nonzero_targets = []
            for asset_key in reachable_targets:
                value = evaluate_channel_value(
                    channel,
                    float(reachable[asset_key]["heelElevation"]),
                )
                if abs(value) > 0.00001:
                    nonzero_targets.append(
                        {
                            "assetKey": index_assets[asset_key]["assetKey"],
                            "value": round(value, 6),
                            "heelElevation": reachable[asset_key]["heelElevation"],
                            "rule": reachable[asset_key]["rule"],
                        }
                    )

            if nonzero_targets:
                risk = "high"
                suggestion = (
                    "该通道与可达鞋网格同名且当前 profile 会写入非零值；"
                    "请改用袜专属通道、逐鞋覆盖，或明确确认共享形变是设计意图。"
                )
            elif reachable_targets:
                risk = "medium"
                suggestion = (
                    "通道名与可达鞋网格相同，但当前规则端点写入 0；"
                    "保留碰撞警告，修改端点后必须重新检查。"
                )
            elif target_assets:
                risk = "medium"
                suggestion = "索引中存在同名鞋 morph，但当前 profile 的鞋规则未映射到这些资产。"
            else:
                risk = "low"
                suggestion = "当前 VFS 鞋资产索引中未发现同名 morph。"

            collision_channels.append(
                {
                    "channel": channel_name,
                    "risk": risk,
                    "targetAssetCount": len(target_assets),
                    "reachableAssetCount": len(reachable_targets),
                    "nonzeroAssetCount": len(nonzero_targets),
                    "targetAssets": [
                        index_assets[asset_key]["assetKey"]
                        for asset_key in target_assets
                    ],
                    "nonzeroAssets": nonzero_targets,
                    "intentional": None,
                    "suggestion": suggestion,
                }
            )

        reports.append(
            {
                "ok": True,
                "profile": str(profile_path.resolve()),
                "id": profile.get("id", ""),
                "name": profile.get("name", ""),
                "summary": {
                    "channels": len(collision_channels),
                    "high": sum(item["risk"] == "high" for item in collision_channels),
                    "medium": sum(item["risk"] == "medium" for item in collision_channels),
                    "low": sum(item["risk"] == "low" for item in collision_channels),
                },
                "channels": collision_channels,
            }
        )

    return {
        "ok": not any_invalid,
        "schemaVersion": 1,
        "kind": "profileMorphCollisionReport",
        "generatedAtUtc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "index": str(Path(args.index).resolve()),
        "profiles": reports,
    }


PROFILE_VERIFICATION_STATUSES = {
    "verified",
    "ambiguous",
    "unsupported",
    "high_risk",
}
CHANNEL_VERIFICATION_STATUSES = {
    "verified",
    "ambiguous",
    "unsupported",
    "shared",
}


def _verification_errors_for_channel(
    profile_channel: dict[str, Any],
    evidence_channel: dict[str, Any],
    profile_status: str,
) -> list[str]:
    name = str(profile_channel.get("name", ""))
    prefix = f"channel '{name}'"
    errors: list[str] = []
    status = evidence_channel.get("status")
    if status not in CHANNEL_VERIFICATION_STATUSES:
        errors.append(f"{prefix} has invalid status: {status!r}")
    direction = evidence_channel.get("direction")
    if direction not in {"ascending", "descending", "mixed", "unknown"}:
        errors.append(f"{prefix} has invalid direction: {direction!r}")
    collision = evidence_channel.get("collision")
    if collision not in {"none", "accepted", "unresolved"}:
        errors.append(f"{prefix} has invalid collision state: {collision!r}")
    target_assets = evidence_channel.get("targetAssets", [])
    if target_assets and not (
        isinstance(target_assets, list)
        and all(isinstance(item, str) and item for item in target_assets)
    ):
        errors.append(f"{prefix}.targetAssets must be an array of non-empty strings")
    target_count = evidence_channel.get("targetCount", len(target_assets))
    if not isinstance(target_count, int) or isinstance(target_count, bool) or target_count < 0:
        errors.append(f"{prefix}.targetCount must be a non-negative integer")
    for impact_name in ("shoeImpacts", "bodyImpacts"):
        impacts = evidence_channel.get(impact_name, [])
        if impacts and not isinstance(impacts, list):
            errors.append(f"{prefix}.{impact_name} must be an array")
    reasons = evidence_channel.get("reasons", [])
    if reasons and not (
        isinstance(reasons, list)
        and all(isinstance(item, str) and item for item in reasons)
    ):
        errors.append(f"{prefix}.reasons must be an array of non-empty strings")
    if profile_status == "verified" and status != "verified":
        errors.append(f"{prefix} prevents an overall verified profile")
    if profile_status == "verified" and collision == "unresolved":
        errors.append(f"{prefix} has unresolved collision and cannot be verified")
    if profile_status == "verified" and target_count <= 0:
        errors.append(f"{prefix} has no verified target asset")
    return errors


def build_profile_verification(
    evidence: Any,
    workspace: Path,
) -> tuple[dict[str, Any], list[dict[str, Any]]]:
    errors: list[dict[str, Any]] = []
    output_profiles: list[dict[str, Any]] = []
    if not isinstance(evidence, dict):
        return {"ok": False, "error": "verification evidence root must be an object"}, errors
    if evidence.get("schemaVersion") != 1 or evidence.get("kind") != "profileVerificationSource":
        return {
            "ok": False,
            "error": "unsupported verification evidence schema or kind",
        }, errors
    entries = evidence.get("profiles")
    if not isinstance(entries, list):
        return {"ok": False, "error": "verification evidence profiles must be an array"}, errors

    for index, entry in enumerate(entries):
        prefix = f"profiles[{index}]"
        if not isinstance(entry, dict):
            errors.append({"profile": prefix, "errors": ["entry must be an object"]})
            continue
        profile_id = entry.get("id")
        profile_path_value = entry.get("profilePath")
        profile_status = entry.get("status")
        entry_errors: list[str] = []
        if not isinstance(profile_id, str) or not PROFILE_ID.fullmatch(profile_id):
            entry_errors.append("id is invalid")
        if profile_status not in PROFILE_VERIFICATION_STATUSES:
            entry_errors.append(f"status is invalid: {profile_status!r}")
        if not isinstance(profile_path_value, str) or not profile_path_value:
            entry_errors.append("profilePath is required")
            profile_path = Path()
        else:
            profile_path = Path(profile_path_value)
            if not profile_path.is_absolute():
                profile_path = workspace / profile_path
        profile = {}
        if profile_path_value and profile_path.is_file():
            try:
                profile = read_json(profile_path)
            except Exception as exc:  # noqa: BLE001 - stable diagnostic contract
                entry_errors.append(f"profile JSON failed: {type(exc).__name__}: {exc}")
        elif profile_path_value:
            entry_errors.append(f"profile not found: {profile_path}")
        if profile:
            entry_errors.extend(validate_profile(profile))
            if profile.get("id") != profile_id:
                entry_errors.append("evidence id does not match profile id")

        reason_values = entry.get("reasons", [])
        if reason_values and not (
            isinstance(reason_values, list)
            and all(isinstance(item, str) and item for item in reason_values)
        ):
            entry_errors.append("reasons must be an array of non-empty strings")

        profile_channel_names = [
            str(channel.get("name", ""))
            for channel in profile.get("channels", [])
            if isinstance(channel, dict)
        ]
        evidence_channels = entry.get("channels", [])
        if not isinstance(evidence_channels, list):
            entry_errors.append("channels must be an array")
            evidence_channels = []
        evidence_by_name = {
            str(channel.get("name", "")).casefold(): channel
            for channel in evidence_channels
            if isinstance(channel, dict) and channel.get("name")
        }
        duplicate_names = {
            name
            for name in evidence_by_name
            if sum(
                str(channel.get("name", "")).casefold() == name
                for channel in evidence_channels
                if isinstance(channel, dict)
            )
            > 1
        }
        if duplicate_names:
            entry_errors.append(
                f"duplicate channel evidence: {', '.join(sorted(duplicate_names))}"
            )
        missing = [
            name
            for name in profile_channel_names
            if name.casefold() not in evidence_by_name
        ]
        extra = [
            str(channel.get("name"))
            for channel in evidence_channels
            if isinstance(channel, dict)
            and channel.get("name")
            and str(channel.get("name")).casefold() not in {
                name.casefold() for name in profile_channel_names
            }
        ]
        if missing:
            entry_errors.append(f"missing channel evidence: {', '.join(missing)}")
        if extra:
            entry_errors.append(f"unknown channel evidence: {', '.join(extra)}")
        for profile_channel in profile.get("channels", []):
            if not isinstance(profile_channel, dict):
                continue
            name = str(profile_channel.get("name", ""))
            evidence_channel = evidence_by_name.get(name.casefold())
            if evidence_channel is not None:
                entry_errors.extend(
                    _verification_errors_for_channel(
                        profile_channel,
                        evidence_channel,
                        str(profile_status),
                    )
                )

        if entry_errors:
            errors.append({"profile": prefix, "id": profile_id, "errors": entry_errors})
            continue
        resolved_profile_path = profile_path.resolve()
        try:
            portable_profile_path = resolved_profile_path.relative_to(workspace.resolve()).as_posix()
        except ValueError:
            portable_profile_path = str(resolved_profile_path)
        output_profiles.append(
            {
                "id": profile_id,
                "profilePath": portable_profile_path,
                "profileSha256": sha256_file(profile_path),
                "status": profile_status,
                "reasons": reason_values,
                "channels": evidence_channels,
            }
        )

    output = {
        "ok": not errors,
        "schemaVersion": 1,
        "kind": "profileVerificationIndex",
        "generatedAtUtc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "profiles": output_profiles,
        "errors": errors,
    }
    return output, errors


def command_build_profile_verification(args: argparse.Namespace) -> dict[str, Any]:
    evidence_path = Path(args.evidence)
    output_path = Path(args.output)
    workspace = Path(args.workspace).resolve() if args.workspace else Path.cwd().resolve()
    evidence = read_json(evidence_path)
    result, errors = build_profile_verification(evidence, workspace)
    if errors:
        result["evidence"] = str(evidence_path.resolve())
        return result
    if output_path.exists() and not args.force:
        return {
            "ok": False,
            "error": f"output exists; use --force: {output_path}",
            "errors": [],
        }
    write_json(output_path, result)
    result["output"] = str(output_path.resolve())
    result["evidence"] = str(evidence_path.resolve())
    return result


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="hfa-profile-tool")
    commands = parser.add_subparsers(dest="command", required=True)

    check = commands.add_parser("check", help="validate one profile or a profile directory")
    check.add_argument("--path", required=True)
    check.set_defaults(func=command_check)

    export_cos = commands.add_parser("export-cos", help="export the frozen v1 baseline as a v2 profile")
    export_cos.add_argument("--baseline", required=True)
    export_cos.add_argument("--output", required=True)
    export_cos.set_defaults(func=command_export_cos)

    import_profile = commands.add_parser("import", help="validate and copy a profile into a profile directory")
    import_profile.add_argument("--source", required=True)
    import_profile.add_argument("--destination-dir", required=True)
    import_profile.add_argument("--force", action="store_true")
    import_profile.set_defaults(func=command_import)

    export_profile = commands.add_parser("export", help="validate and export a profile")
    export_profile.add_argument("--profile", required=True)
    export_profile.add_argument("--output", required=True)
    export_profile.add_argument("--force", action="store_true")
    export_profile.set_defaults(func=command_export)

    resolve = commands.add_parser("resolve", help="dry-run a profile shoe rule lookup")
    resolve.add_argument("--profile", required=True)
    resolve.add_argument("--key")
    resolve.add_argument("--asset-key", action="append", default=[])
    resolve.add_argument("--editor-id", default="")
    resolve.add_argument("--name", default="")
    resolve.set_defaults(func=command_resolve)

    migrate = commands.add_parser("migrate-overrides", help="migrate overrides v1/v2 to schema v2")
    migrate.add_argument("--input", required=True)
    migrate.add_argument("--output", required=True)
    migrate.add_argument("--force", action="store_true")
    migrate.set_defaults(func=command_migrate_overrides)

    classify = commands.add_parser("classify", help="read-only shoe geometry classification evidence")
    classify.add_argument("--nif", required=True)
    classify.add_argument("--feet-shape", default="Feet")
    classify.set_defaults(func=command_classify)

    index = commands.add_parser(
        "build-shoe-morph-index",
        help="build a verified shoe asset morph-name index from VFS winner evidence",
    )
    index.add_argument("--baseline", required=True)
    index.add_argument("--evidence", required=True)
    index.add_argument("--output", required=True)
    index.add_argument(
        "--workbench",
        default=str(SKYRIM_ROOT / "_agent" / "scripts" / "skyrim-workbench.cmd"),
    )
    index.set_defaults(func=command_build_shoe_morph_index)

    collision = commands.add_parser(
        "collision",
        help="report profile morph channels shared with shoe assets",
    )
    collision.add_argument("--index", required=True)
    collision.add_argument("--profile", action="append", required=True)
    collision.add_argument("--baseline")
    collision.set_defaults(func=command_collision)

    verify = commands.add_parser(
        "build-profile-verification",
        help="build a runtime profile safety index from explicit evidence",
    )
    verify.add_argument("--evidence", required=True)
    verify.add_argument("--output", required=True)
    verify.add_argument("--workspace")
    verify.add_argument("--force", action="store_true")
    verify.set_defaults(func=command_build_profile_verification)
    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        result = args.func(args)
    except Exception as exc:  # noqa: BLE001 - stable JSON failure contract
        result = {"ok": False, "error": f"{type(exc).__name__}: {exc}"}
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if result.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())

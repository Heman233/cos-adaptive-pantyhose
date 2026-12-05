from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from typing import Any


WORKSPACE = Path(__file__).resolve().parents[1]
SKYRIM_ROOT = WORKSPACE.parents[2]
PYTHON = Path(r"D:\python\python.exe")
WORKBENCH = SKYRIM_ROOT / "_agent" / "tools" / "skyrim-workbench" / "skyrim_workbench.py"
FIT_ROOT = SKYRIM_ROOT / "_agent" / "tools" / "AdeptivePantyhose-OARFix"
CURATION = WORKSPACE / "curation" / "records.json"
DEFAULT_PLUGIN = "[Caenarvon] Cosplay Pack.esp"


def project_version() -> str:
    text = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(
        r"project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(\d+\.\d+\.\d+)",
        text,
    )
    if match is None:
        raise GenerationError("Could not read project version from CMakeLists.txt")
    return match.group(1)


class GenerationError(RuntimeError):
    pass


def run_json(command: list[str], env: dict[str, str] | None = None) -> dict[str, Any]:
    result = subprocess.run(
        command,
        cwd=SKYRIM_ROOT,
        env=env,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if result.returncode != 0:
        raise GenerationError(
            f"Command failed ({result.returncode}): {command!r}\nSTDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
        )
    try:
        return json.loads(result.stdout)
    except json.JSONDecodeError as exc:
        raise GenerationError(
            f"Command did not return valid JSON: {command!r}\nSTDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}"
        ) from exc


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest().upper()


def normalize_plugin(record: dict[str, Any]) -> str:
    return record.get("plugin", DEFAULT_PLUGIN)


def stable_key(record: dict[str, Any]) -> str:
    return f"{normalize_plugin(record)}|{record['formId'].upper()}"


def asset_key(record: dict[str, Any]) -> str:
    return f"{normalize_plugin(record)}|{Path(record['nif']).stem}"


def source_for(relative_path: str) -> dict[str, Any]:
    return run_json(
        [
            str(PYTHON),
            "-B",
            "-X",
            "utf8",
            str(WORKBENCH),
            "source",
            relative_path,
            "--json",
        ]
    )


def inspect_sock(nif: Path, tri: Path) -> dict[str, Any]:
    env = os.environ.copy()
    env["PYTHONPATH"] = str(FIT_ROOT) + os.pathsep + env.get("PYTHONPATH", "")
    env["PYTHONIOENCODING"] = "utf-8"
    return run_json(
        [
            str(PYTHON),
            "-B",
            "-X",
            "utf8",
            "-m",
            "footwear_fit.cli",
            "socks",
            "inspect",
            "--nif",
            str(nif),
            "--tri",
            str(tri),
            "--json",
        ],
        env=env,
    )


def provider_match(source: dict[str, Any], plugin: str, relative_path: str) -> Path:
    expected_name = Path(relative_path).name.casefold()
    for match in source.get("matches", []):
        path = Path(match["path"])
        if match.get("owner") == plugin and path.name.casefold() == expected_name:
            return path
    raise GenerationError(f"No provider match for {plugin}: {relative_path}")


def provider_path(record: dict[str, Any], relative_path: str, source: dict[str, Any]) -> Path:
    provider_mod = record.get("providerMod")
    if provider_mod:
        path = SKYRIM_ROOT / "Mod Organizer 2" / "mods" / provider_mod / Path(relative_path)
        if not path.exists():
            raise GenerationError(f"Provider mod file is missing: {path}")
        return path
    return provider_match(source, normalize_plugin(record), relative_path)


def source_summary(source: dict[str, Any]) -> dict[str, Any]:
    winner = source["winner"]
    return {
        "winnerOwner": winner["owner"],
        "winnerSource": winner["source"],
        "winnerPriority": winner.get("priority_rank"),
        "winnerPath": winner["path"],
        "matches": [
            {
                "owner": item["owner"],
                "source": item["source"],
                "priority": item.get("priority_rank"),
                "path": item["path"],
            }
            for item in source.get("matches", [])
        ],
    }


def file_evidence(source: dict[str, Any], path: Path) -> dict[str, Any]:
    return {
        **source_summary(source),
        "bytes": path.stat().st_size,
        "sha256": sha256(path),
    }


def build_baseline(curation: dict[str, Any]) -> tuple[dict[str, Any], dict[str, Any]]:
    stockings = curation["stockings"]
    shoes = curation["shoes"]

    if not stockings:
        raise GenerationError("Curation contains no stockings")
    if not shoes:
        raise GenerationError("Curation contains no shoes")
    invalid_stocking_status = {
        item.get("status") for item in stockings
    } - {"active", "pending"}
    if invalid_stocking_status:
        raise GenerationError(
            f"Invalid stocking status values: {sorted(invalid_stocking_status)}"
        )
    invalid_shoe_categories = {
        item.get("category") for item in shoes
    } - {"high_heel", "flat"}
    if invalid_shoe_categories:
        raise GenerationError(
            f"Invalid shoe categories: {sorted(invalid_shoe_categories)}"
        )

    source_cache: dict[str, dict[str, Any]] = {}

    def cached_source(relative_path: str) -> dict[str, Any]:
        key = relative_path.casefold()
        if key not in source_cache:
            source_cache[key] = source_for(relative_path)
        return source_cache[key]

    sock_assets: dict[str, dict[str, Any]] = {}
    active_asset_pairs: set[tuple[str, str]] = set()
    pending_asset_pairs: set[tuple[str, str]] = set()
    evidence_assets: dict[str, dict[str, Any]] = {}
    baseline_stockings: list[dict[str, Any]] = []
    inspection_cache: dict[tuple[str, str], dict[str, Any]] = {}

    for record in stockings:
        plugin = normalize_plugin(record)
        nif_source = cached_source(record["nif"])
        tri_source = cached_source(record["tri"])
        winning_nif = Path(nif_source["winner"]["path"])
        winning_tri = Path(tri_source["winner"]["path"])
        key = asset_key(record)

        if record["status"] == "active":
            active_asset_pairs.add((record["nif"].casefold(), record["tri"].casefold()))
            inspect_nif = winning_nif
            inspect_tri = winning_tri
        else:
            pending_asset_pairs.add((record["nif"].casefold(), record["tri"].casefold()))
            inspect_nif = provider_path(record, record["nif"], nif_source)
            inspect_tri = provider_path(record, record["tri"], tri_source)

        inspection_key = (
            str(inspect_nif).casefold(),
            str(inspect_tri).casefold(),
        )
        if inspection_key not in inspection_cache:
            inspection_cache[inspection_key] = inspect_sock(inspect_nif, inspect_tri)
        inspection = inspection_cache[inspection_key]
        eligible_shapes = inspection.get("eligible_shapes", [])
        if not eligible_shapes:
            raise GenerationError(f"No NoHeel morph detected for {key}")

        if key not in sock_assets:
            sock_assets[key] = {
                "assetKey": key,
                "plugin": plugin,
                "nif": record["nif"],
                "tri": record["tri"],
                "status": record["status"],
                "eligibleShapes": eligible_shapes,
                "nifEvidence": file_evidence(nif_source, winning_nif),
                "triEvidence": file_evidence(tri_source, winning_tri),
                "inspectionNif": inspect_nif.as_posix(),
                "inspectionTri": inspect_tri.as_posix(),
            }
            if record["status"] == "pending":
                sock_assets[key]["issue"] = record["issue"]
                sock_assets[key]["providerNif"] = inspect_nif.as_posix()
                sock_assets[key]["providerTri"] = inspect_tri.as_posix()
                evidence_assets[key + ":provider-nif"] = {
                    "path": inspect_nif.as_posix(),
                    "bytes": inspect_nif.stat().st_size,
                    "sha256": sha256(inspect_nif),
                }
                evidence_assets[key + ":provider-tri"] = {
                    "path": inspect_tri.as_posix(),
                    "bytes": inspect_tri.stat().st_size,
                    "sha256": sha256(inspect_tri),
                }

        baseline_stockings.append(
            {
                "key": stable_key(record),
                "plugin": plugin,
                "localFormId": record["formId"].upper(),
                "editorId": record["editorId"],
                "name": record["name"],
                "armaKey": f"{plugin}|{record['armaFormId'].upper()}",
                "assetKey": key,
                "enabled": record["status"] == "active",
                "status": record["status"],
                **({"issue": record["issue"]} if "issue" in record else {}),
            }
        )

    if not active_asset_pairs:
        raise GenerationError("No active NIF/TRI pairs were found")

    shoe_assets: dict[str, dict[str, Any]] = {}
    baseline_shoes: list[dict[str, Any]] = []
    for record in shoes:
        plugin = normalize_plugin(record)
        source = cached_source(record["nif"])
        winning_path = Path(source["winner"]["path"])
        key = asset_key(record)
        if key not in shoe_assets:
            shoe_assets[key] = {
                "assetKey": key,
                "plugin": plugin,
                "nif": record["nif"],
                "evidence": file_evidence(source, winning_path),
            }
        baseline_shoes.append(
            {
                "key": stable_key(record),
                "plugin": plugin,
                "localFormId": record["formId"].upper(),
                "editorId": record["editorId"],
                "name": record["name"],
                "armaKey": f"{plugin}|{record['armaFormId'].upper()}",
                "assetKey": key,
                "category": record["category"],
                "noheel": float(record["noheel"]),
                "source": "builtin_frozen",
            }
        )

    keys = [item["key"] for item in baseline_stockings]
    if len(keys) != len(set(keys)):
        raise GenerationError("Duplicate stocking stable keys")
    keys = [item["key"] for item in baseline_shoes]
    if len(keys) != len(set(keys)):
        raise GenerationError("Duplicate shoe stable keys")

    generated_at = dt.datetime.now(dt.timezone.utc).isoformat()
    active_asset_keys = {
        asset_key(item) for item in stockings if item["status"] == "active"
    }
    pending_asset_keys = {
        asset_key(item) for item in stockings if item["status"] == "pending"
    }
    baseline = {
        "$schema": "../schemas/baseline.schema.json",
        "schemaVersion": 1,
        "modName": "Cos 专属自适应丝袜",
        "modVersion": project_version(),
        "target": {
            "game": "Skyrim Special Edition",
            "runtime": "1.5.97",
            "profile": curation["sourceProfile"],
        },
        "generatedAtUtc": generated_at,
        "defaults": {
            "noheel": 1.0,
            "highHeelNoheel": 0.0,
            "unregisteredExternalShoe": "manual_registration_required",
        },
        "counts": {
            "stockingRecords": len(stockings),
            "activeStockingRecords": sum(
                item["status"] == "active" for item in stockings
            ),
            "pendingStockingRecords": sum(
                item["status"] == "pending" for item in stockings
            ),
            "activeStockingAssets": len(active_asset_keys),
            "pendingStockingAssets": len(pending_asset_keys),
            "shoeRecords": len(shoes),
            "highHeelRecords": sum(
                item["category"] == "high_heel" for item in shoes
            ),
            "flatRecords": sum(item["category"] == "flat" for item in shoes),
        },
        "stockings": baseline_stockings,
        "stockingAssets": sorted(sock_assets.values(), key=lambda item: item["assetKey"].casefold()),
        "shoes": baseline_shoes,
        "shoeAssets": sorted(shoe_assets.values(), key=lambda item: item["assetKey"].casefold()),
        "excludedStockings": curation["excludedStockings"],
    }

    evidence = {
        "schemaVersion": 1,
        "generatedAtUtc": generated_at,
        "sourceProfile": curation["sourceProfile"],
        "sourceTools": {
            "workbench": str(WORKBENCH),
            "fitCli": str(FIT_ROOT / "footwear_fit" / "cli.py"),
            "python": str(PYTHON),
        },
        "sourceByPath": {
            key: source_summary(value) for key, value in sorted(source_cache.items())
        },
        "pendingProviderAssets": evidence_assets,
    }
    return baseline, evidence


def validate_outputs(baseline: dict[str, Any], evidence: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    counts = baseline["counts"]
    active_stockings = sum(item["enabled"] for item in baseline["stockings"])
    pending_stockings = len(baseline["stockings"]) - active_stockings
    high_heels = sum(
        item["category"] == "high_heel" for item in baseline["shoes"]
    )
    flats = sum(item["category"] == "flat" for item in baseline["shoes"])
    expected_counts = {
        "stockingRecords": len(baseline["stockings"]),
        "activeStockingRecords": active_stockings,
        "pendingStockingRecords": pending_stockings,
        "activeStockingAssets": len(
            {item["assetKey"] for item in baseline["stockings"] if item["enabled"]}
        ),
        "pendingStockingAssets": len(
            {item["assetKey"] for item in baseline["stockings"] if not item["enabled"]}
        ),
        "shoeRecords": len(baseline["shoes"]),
        "highHeelRecords": high_heels,
        "flatRecords": flats,
    }
    for name, expected in expected_counts.items():
        if counts.get(name) != expected:
            errors.append(
                f"baseline count {name} is {counts.get(name)}, expected {expected}"
            )
    if not baseline["stockings"]:
        errors.append("baseline stockings are empty")
    if not baseline["shoes"]:
        errors.append("baseline shoes are empty")
    if not baseline["stockingAssets"]:
        errors.append("baseline stocking assets are empty")
    if len(evidence["sourceByPath"]) == 0:
        errors.append("source evidence is empty")
    if any(not item["key"].count("|") == 1 for item in baseline["stockings"] + baseline["shoes"]):
        errors.append("stable key is malformed")
    return errors


def write_json(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps(payload, ensure_ascii=False, indent=2) + "\n"
    path.write_text(text, encoding="utf-8", newline="\n")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check-only", action="store_true")
    args = parser.parse_args()

    curation = json.loads(CURATION.read_text(encoding="utf-8"))
    if args.check_only:
        baseline_path = WORKSPACE / "data" / "baseline.json"
        evidence_path = WORKSPACE / "evidence" / "asset-evidence.json"
        baseline = json.loads(baseline_path.read_text(encoding="utf-8"))
        evidence = json.loads(evidence_path.read_text(encoding="utf-8"))
    else:
        baseline, evidence = build_baseline(curation)

    errors = validate_outputs(baseline, evidence)
    if errors:
        for error in errors:
            print(f"ERROR: {error}", file=sys.stderr)
        return 1

    if not args.check_only:
        write_json(WORKSPACE / "data" / "baseline.json", baseline)
        write_json(WORKSPACE / "evidence" / "asset-evidence.json", evidence)

    baseline_path = WORKSPACE / "data" / "baseline.json"
    evidence_path = WORKSPACE / "evidence" / "asset-evidence.json"
    print(
        json.dumps(
            {
                "ok": True,
                "stockings": len(baseline["stockings"]),
                "activeStockings": sum(item["enabled"] for item in baseline["stockings"]),
                "stockingAssets": len(baseline["stockingAssets"]),
                "shoes": len(baseline["shoes"]),
                "baseline": str(baseline_path),
                "baselineSha256": sha256(baseline_path),
                "evidence": str(evidence_path),
                "evidenceSha256": sha256(evidence_path),
            },
            ensure_ascii=False,
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())


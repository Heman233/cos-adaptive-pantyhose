from __future__ import annotations

import argparse
import json
from pathlib import Path


WORKSPACE = Path(__file__).resolve().parents[1]
DEFAULT_CURATION = WORKSPACE / "curation" / "records.json"
DEFAULT_SCAN = WORKSPACE / "curation" / "scan-20261204" / "cosplay-joined-candidates.json"
DEFAULT_OUTPUT = WORKSPACE / "curation" / "records.cosplay-expanded.json"


def record_key(record: dict) -> str:
    plugin = record.get("plugin", "[Caenarvon] Cosplay Pack.esp")
    return f"{plugin}|{str(record['formId']).upper()}"


def split_formid(value: str) -> tuple[str, str]:
    local_form_id, plugin = value.split(":", 1)
    return local_form_id.upper(), plugin


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Merge the verified Cosplay Pack scan into the frozen curation."
    )
    parser.add_argument("--curation", type=Path, default=DEFAULT_CURATION)
    parser.add_argument("--scan", type=Path, default=DEFAULT_SCAN)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args()

    curation = json.loads(args.curation.read_text(encoding="utf-8"))
    scan = json.loads(args.scan.read_text(encoding="utf-8"))

    existing_stockings = {record_key(item): item for item in curation["stockings"]}
    existing_shoes = {record_key(item): item for item in curation["shoes"]}
    excluded_keys = {record_key(item) for item in curation["excludedStockings"]}

    added_stockings = []
    added_shoes = []
    for item in scan["records"]:
        local_form_id, plugin = split_formid(item["formid"])
        key = f"{plugin}|{local_form_id}"

        if item["kind"] == "stocking":
            if key in excluded_keys or key in existing_stockings:
                continue
            if not item.get("tri"):
                raise ValueError(f"Stocking candidate has no TRI: {key}")
            added_stockings.append(
                {
                    "formId": local_form_id,
                    "plugin": plugin,
                    "editorId": item["editorId"],
                    "name": item["name"],
                    "armaFormId": str(item["armaKey"]).split(":", 1)[0].upper(),
                    "nif": item["nif"],
                    "tri": item["tri"],
                    "status": "active",
                    "note": "Added by 2026-12-04 Cosplay Pack scan; NoHeel verified.",
                }
            )
        elif item["kind"] == "shoe":
            if key in existing_shoes:
                continue
            added_shoes.append(
                {
                    "formId": local_form_id,
                    "plugin": plugin,
                    "editorId": item["editorId"],
                    "name": item["name"],
                    "category": "high_heel",
                    "noheel": 0.0,
                    "armaFormId": str(item["armaKey"]).split(":", 1)[0].upper(),
                    "nif": item["nif"],
                    "note": (
                        "Added by 2026-12-04 Cosplay Pack scan; classified as high heel "
                        "from record/model naming and available shoe geometry."
                    ),
                }
            )

    merged = {
        **curation,
        "scanSummary": {
            "scanDate": "2026-12-04",
            "sourceProfile": "中配着色器 - SexLab P+ 测试",
            "armoRecordsScanned": 1471,
            "armaRecordsScanned": 1472,
            "candidateRecords": scan["count"],
            "shoeCandidates": scan["shoes"],
            "stockingCandidates": scan["stockings"],
            "uniqueShoeModels": scan["uniqueShoeNifs"],
            "uniqueStockingAssetPairs": scan["uniqueStockingPairs"],
        },
        "stockings": curation["stockings"] + added_stockings,
        "shoes": curation["shoes"] + added_shoes,
    }

    def sort_records(items: list[dict]) -> list[dict]:
        return sorted(
            items,
            key=lambda item: (
                item.get("plugin", "[Caenarvon] Cosplay Pack.esp").casefold(),
                item["formId"].upper(),
            ),
        )

    merged["stockings"] = sort_records(merged["stockings"])
    merged["shoes"] = sort_records(merged["shoes"])

    keys = [record_key(item) for item in merged["stockings"]]
    if len(keys) != len(set(keys)):
        raise ValueError("Duplicate stocking stable keys after expansion")
    keys = [record_key(item) for item in merged["shoes"]]
    if len(keys) != len(set(keys)):
        raise ValueError("Duplicate shoe stable keys after expansion")

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(merged, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(
        json.dumps(
            {
                "ok": True,
                "output": str(args.output),
                "stockings": len(merged["stockings"]),
                "activeStockings": sum(
                    item["status"] == "active" for item in merged["stockings"]
                ),
                "pendingStockings": sum(
                    item["status"] == "pending" for item in merged["stockings"]
                ),
                "shoes": len(merged["shoes"]),
                "highHeelShoes": sum(
                    item["category"] == "high_heel" for item in merged["shoes"]
                ),
                "flatShoes": sum(
                    item["category"] == "flat" for item in merged["shoes"]
                ),
                "addedStockings": len(added_stockings),
                "addedShoes": len(added_shoes),
            },
            ensure_ascii=False,
            indent=2,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

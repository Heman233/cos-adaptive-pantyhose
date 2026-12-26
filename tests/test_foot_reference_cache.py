from __future__ import annotations

import json
import math
from pathlib import Path
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class FootReferenceCacheTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.path = WORKSPACE / "data" / "foot-reference-cache.json"
        cls.text = cls.path.read_text(encoding="utf-8")
        cls.payload = json.loads(cls.text)

    def test_packaged_cache_is_self_consistent_and_path_free(self) -> None:
        payload = self.payload
        self.assertEqual(payload["schemaVersion"], 1)
        self.assertEqual(payload["kind"], "footReferenceCache")
        self.assertEqual(len(payload["references"]), 1)
        self.assertNotIn("D:\\", self.text)
        self.assertNotIn("D:/", self.text)

        reference = payload["references"][0]
        self.assertEqual(
            reference["profileIds"],
            ["cos-caenarvon-paired", "cos-caenarvon"],
        )
        self.assertEqual(
            reference["sourceStockingKey"],
            "[Caenarvon] Cosplay Basics.esp|CPB_SLong_1",
        )
        self.assertEqual(reference["sourceShapeName"], "S_stocking_long")

        vertex_count = len(reference["footWeights"])
        self.assertGreater(vertex_count, 0)
        self.assertEqual(len(reference["toeWeights"]), vertex_count)
        self.assertEqual(len(reference["flatVertices"]), vertex_count * 3)
        self.assertEqual(len(reference["triangles"]) % 3, 0)
        self.assertTrue(
            all(
                math.isfinite(float(value))
                for value in reference["flatVertices"]
            )
        )
        self.assertTrue(
            all(
                0 <= int(value) < vertex_count
                for value in reference["triangles"]
            )
        )
        self.assertEqual(payload["source"]["vertices"], vertex_count)
        self.assertEqual(
            payload["source"]["triangles"] * 3,
            len(reference["triangles"]),
        )


if __name__ == "__main__":
    unittest.main()

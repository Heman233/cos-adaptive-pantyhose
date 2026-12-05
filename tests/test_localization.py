from __future__ import annotations

import json
from pathlib import Path
import re
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


def localization(language: str) -> dict:
    return json.loads(
        (WORKSPACE / "data" / "localization" / f"{language}.json").read_text(
            encoding="utf-8"
        )
    )


class LocalizationTests(unittest.TestCase):
    def test_builtin_languages_have_identical_key_sets(self) -> None:
        chinese = localization("zh-CN")
        english = localization("en")
        self.assertEqual(chinese["languageCode"], "zh-CN")
        self.assertEqual(english["languageCode"], "en")
        self.assertEqual(set(chinese["strings"]), set(english["strings"]))

    def test_source_translation_keys_are_complete(self) -> None:
        chinese = set(localization("zh-CN")["strings"])
        source = "\n".join(
            (WORKSPACE / path).read_text(encoding="utf-8")
            for path in ("src/Menu.cpp", "src/CosAdaptive.cpp")
        )
        direct = set(
            re.findall(
                r'(?:Localization::)?(?:Tr|Format)\(\s*"([^"]+)"',
                source,
            )
        )
        menu = set(re.findall(r'\bL\(\s*"([^"]+)"', source))
        missing = sorted((direct | menu) - chinese)
        self.assertEqual(missing, [])

    def test_conditional_translation_keys_are_complete(self) -> None:
        chinese = set(localization("zh-CN")["strings"])
        source = "\n".join(
            (WORKSPACE / path).read_text(encoding="utf-8")
            for path in ("src/Menu.cpp", "src/CosAdaptive.cpp")
        )
        conditional = set(
            re.findall(
                r'\?\s*"([a-z][a-z0-9_-]*\.[a-z0-9_.-]+)"\s*:\s*"([a-z][a-z0-9_-]*\.[a-z0-9_.-]+)"',
                source,
            )
        )
        referenced = {item for group in conditional for item in group}
        self.assertEqual(sorted(referenced - chinese), [])

    def test_language_setting_and_external_interface_are_documented(self) -> None:
        settings = (WORKSPACE / "data" / "settings.ini").read_text(encoding="utf-8")
        self.assertIn("Language = en", settings)
        localizer = (WORKSPACE / "src" / "Localization.cpp").read_text(encoding="utf-8")
        self.assertIn('g_currentLanguage = "en"', localizer)
        self.assertIn('"zh-CN"', localizer)
        self.assertIn("localization", localizer)
        self.assertIn("LoadExternalDirectory", localizer)


if __name__ == "__main__":
    unittest.main()

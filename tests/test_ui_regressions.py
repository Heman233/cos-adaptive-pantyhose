from __future__ import annotations

from pathlib import Path
import re
import unittest


WORKSPACE = Path(__file__).resolve().parents[1]


class UiRegressionTests(unittest.TestCase):
    def test_release_version_is_consistent(self) -> None:
        cmake = (WORKSPACE / "CMakeLists.txt").read_text(encoding="utf-8")
        match = re.search(
            r"project\s*\(\s*CosAdaptivePantyhose\s+VERSION\s+(\d+\.\d+\.\d+)",
            cmake,
        )
        self.assertIsNotNone(match)
        version = match.group(1)
        header = (WORKSPACE / "src" / "CosAdaptive.h").read_text(encoding="utf-8")
        version_header = (WORKSPACE / "src" / "CosAdaptiveVersion.h.in").read_text(
            encoding="utf-8"
        )
        meta = (WORKSPACE / "packaging" / "meta.ini.in").read_text(encoding="utf-8")
        readme = (WORKSPACE / "README.md").read_text(encoding="utf-8")
        release_readme = (WORKSPACE / "packaging" / "README.md").read_text(
            encoding="utf-8"
        )
        package = (WORKSPACE / "tools" / "package_dist.ps1").read_text(
            encoding="utf-8"
        )
        self.assertEqual(version, "2.4.0")
        self.assertIn("CMAKE_CXX_SCAN_FOR_MODULES OFF", cmake)
        self.assertIn("configure_file(", cmake)
        self.assertIn("OBJECT_DEPENDS", cmake)
        self.assertIn('COS_ADAPTIVE_PANTYHOSE_VERSION "@PROJECT_VERSION@"', version_header)
        self.assertIn("kPluginVersion = COS_ADAPTIVE_PANTYHOSE_VERSION", header)
        self.assertIn("version=@PROJECT_VERSION@", meta)
        self.assertIn(f"候选版本为 `{version}`", readme)
        self.assertIn(f"版本：{version}", release_readme)
        self.assertIn("$projectVersion = $Matches.version", package)
        self.assertIn("Assert-DllVersion", package)
        self.assertIn("version marker", package)
        self.assertIn("GetVersionInfo", package)
        self.assertIn('Cos专属自适应丝袜-v$projectVersion.zip', package)

    def test_foot_state_is_read_only_and_morph_labels_stay_visible(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        self.assertIn('Text("脚部状态（自动识别）：%.3f（%s）"', menu)
        self.assertNotIn('SliderFloat("##heel-elevation"', menu)
        self.assertIn('std::format("##morph-{}", channel.name)', menu)
        self.assertNotIn('std::format("{}##morph-{}", displayName, channel.name)', menu)

    def test_profile_reload_button_is_not_squeezed_to_the_right_edge(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        start = menu.index("void DrawProfiles()")
        end = menu.index("void DrawSettings()", start)
        block = menu[start:end]
        row = block.index('TextUnformatted("首选适配档案（自动匹配方式）")')
        button = block.index('Button("重新载入档案##reload-profiles"')
        between = block[row:button]
        self.assertIn("GetContentRegionAvail().x - 8.0F", between)
        self.assertNotIn("SameLine", between)
        self.assertIn('Combo("##preferred-profile"', between)

    def test_safe_uninstall_clears_channels_and_pauses_auto_apply(self) -> None:
        source = (WORKSPACE / "src" / "CosAdaptive.cpp").read_text(encoding="utf-8")
        start = source.index("void Manager::SafeUninstall")
        end = source.index("void Manager::ResumeAutomaticAdaptation", start)
        block = source[start:end]
        self.assertIn("m_settings.safeUninstallMode = true", block)
        self.assertIn("SaveSettingsLocked()", block)
        self.assertIn("skee.SetAbsolute(*player, name, 0.0F)", block)
        self.assertIn("skee.QueueModelUpdate(*player)", block)
        self.assertIn("自动写入暂停", block)
        self.assertIn("ApplyChannels(a_player, safeCleanupChannels, false)", source)

    def test_settings_exposes_safe_uninstall_and_resume(self) -> None:
        menu = (WORKSPACE / "src" / "Menu.cpp").read_text(encoding="utf-8")
        settings = (WORKSPACE / "data" / "settings.ini").read_text(encoding="utf-8")
        self.assertIn("一键安全卸载（清理并暂停写入）", menu)
        self.assertIn("恢复自动适配", menu)
        self.assertIn("SafeUninstallPending = false", settings)

    def test_user_manual_covers_supported_workflows(self) -> None:
        manual = (WORKSPACE / "docs" / "USER-MANUAL.md").read_text(encoding="utf-8")
        for required in (
            "快速开始",
            "学习 / 校准当前鞋",
            "脚部状态和丝袜角度",
            "适配档案页",
            "未知鞋策略",
            "一键安全卸载",
            "更新与回滚",
            "常见问题",
        ):
            self.assertIn(required, manual)
        package_script = (WORKSPACE / "tools" / "package_dist.ps1").read_text(
            encoding="utf-8"
        )
        self.assertIn("USER-MANUAL.md", package_script)


if __name__ == "__main__":
    unittest.main()

# Adjustable Pantyhose

独立 SKSE 插件工程，当前发布版本为 `2.5.0`，使用单个 CommonLibSSE-NG
`flatrim` DLL 面向 Skyrim SE 1.5.97 和已知 Skyrim AE 1.6.x；发布只提供这一套
通用 DLL，不生成单独 SE-only 包。
用户可见名称改为 `Adjustable Pantyhose`；内部 DLL、数据目录和 morph namespace
继续使用 `CosAdaptivePantyhose`，确保现有安装和用户数据无需迁移。
AE 已完成源码、运行时门禁和发布构建适配，但本地没有 AE 可执行文件，
AE 实机加载仍待验证。

GitHub 源码、问题反馈与开发文档：

```text
https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose
```

评论区高频问题与版本答复资料：

- [`docs/README.md`](docs/README.md)（全部文档索引，区分当前与历史）
- [`docs/comment-support/FAQ.md`](docs/comment-support/FAQ.md)
- [`docs/comment-support/VERSION-AND-PREREQUISITES.md`](docs/comment-support/VERSION-AND-PREREQUISITES.md)
- [`docs/comment-support/COMMENT-REPLY-TEMPLATES.md`](docs/comment-support/COMMENT-REPLY-TEMPLATES.md)
- [`docs/comment-support/ISSUE-REPORT-TEMPLATE.md`](docs/comment-support/ISSUE-REPORT-TEMPLATE.md)
- [`docs/comment-support/ASSET-LOOKUP.md`](docs/comment-support/ASSET-LOOKUP.md)
- [`docs/comment-support/NEXT-AGENT-PROMPT.md`](docs/comment-support/NEXT-AGENT-PROMPT.md)
- [`docs/CHANGELOG.md`](docs/CHANGELOG.md)

## 许可证与对应源码

Copyright (C) 2026 Cos Adaptive Pantyhose contributors.

本项目使用 **GNU General Public License v3.0 or later**
(`GPL-3.0-or-later`) 发布。完整、未经修改的许可证文本见
[`LICENSE.txt`](LICENSE.txt)；第三方组件及 CommonLibSSE-NG 的附加例外见
[`packaging/THIRD-PARTY-NOTICES.md`](packaging/THIRD-PARTY-NOTICES.md) 和
[`licenses/`](licenses/) 目录。

本程序是自由软件：你可以依据自由软件基金会发布的 GNU 通用公共许可证条款，
重新分发和/或修改本程序，条款版本为第 3 版或你选择的任何更高版本。

本程序分发时希望它有用，但不提供任何担保；甚至不提供适销性或特定用途适用性的
默示担保。详情请阅读 GNU 通用公共许可证。

对应源码、构建文件和开发历史公开提供于：

```text
https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose
```

发布时应使用与 Nexus 文件对应的源码标签或固定提交记录。仓库不包含活动 MO2
配置、游戏存档或第三方服装资产；原服装、身体、鞋袜和其他第三方资源仍受各自
作者许可约束。

## 已实现

- 保留冻结 `baseline.json`，并在启动时转换为内置 `cos-caenarvon` profile。
- 从单一 `NoHeel` 扩展为任意多 morph 通道、范围、方向和分段映射。
- profile 支持袜子 FormKey、EditorID、资产键、任意槽位和优先级。
- 运行时只自动采用 `profile-verification.json` 中 `verified` 且 SHA256 匹配的
  profile；ambiguous/unsupported/high-risk 档案仅用于诊断，不自动写入。
- 鞋履解析顺序为玩家校准 > FormKey > 资产指纹 > 关键词 > 显式保底 > 未解析。
- 连续 `heelElevation`：光脚/平底 0.0、低跟 0.25、中跟 0.5、高跟 1.0。
- 未知鞋默认进入手动适配：保留当前总体 morph，并显示已验证 profile 的通道；
  不猜平底或高跟，用户调整后保存为逐鞋覆盖。
- `overrides.json` 兼容 v1/v2；v1 数值原样迁移为 `channels.NoHeel`。
- 注册 `TESEquipEvent`，只处理玩家，合并延迟模型刷新。
- `kPostLoadGame` 和 `kNewGame` 重新求值。
- 通过 SKEE `BodyMorph` 的独立 namespace 写入绝对值，不注册曾导致崩溃的
  `ActorUpdateManager/AddInterface`。
- SKSE Menu Framework：只读脚部状态、逐通道调整、学习当前鞋、首选 profile、
  鞋履诊断、保存并关闭、恢复/删除和未知鞋策略。
- 菜单默认 English，并可切换简体中文；支持在
  `SKSE/Plugins/CosAdaptivePantyhose/localization/` 增加或覆盖 JSON 翻译。
- 菜单长文本自动换行，表格使用可伸缩列，长下拉项提供完整悬停文本。
- `overrides.json` 临时文件原子替换，保存前保留 `.bak`，损坏时尝试从 `.bak` 恢复。
- 检测旧 `AdeptivePantyhose_SE.dll`，发现双提供者时暂停自动写入。
- 提供一键安全卸载：清理本插件全部已知 morph、持久化暂停自动写入，并可恢复。
- 使用原子 `state.json` 保存所有实际写入过的 morph 通道，删除 profile 或跨进程后
  仍可安全清理。
- 已为当前 VFS winner 的 34 个唯一鞋资产生成 morph 索引：
  `NoHeel` 2 个、`Heel` 26 个；profile 碰撞报告区分高风险非零写入与仅同名警告。
- 阶段 A 增加真实 OSD shape/slider 证据；Rayzar `ML_Stockings` 标记 unsupported，
  `ML_HeelStockings` 标记 high-risk 共享碰撞，不生成生产 profile、不修改原资产。
- 已知提供者统一检测 `_SE`、`_SE_Log`、`_AE`、`_AE_Log` 和
  `Automatic_Stocking_Adaptation_for_Heel.dll`。
- 装备生命周期关键路径已通过运行时或用户确认；无真实资产支撑的通用
  Heel/HighHeel/UBE 和 body-shared 项保留为扩展接口。
- `2.4.1` 修复 `Sailor_Garter_1` 两条被误排除记录，并重新启用五条实际
  NIF/TRI winner 已验证的 Bunny Stocking 记录。

## 数据

- 186 条 Cosplay `kCalves` 记录；186 条启用，无 pending/excluded 记录。
- 内置 profile 另补 10 个只占 `kModMisc1` 的 Cosplay Bodystocking FormKey。
- 43 个 active 袜子资产、43 个 profile AssetKey、196 个 profile FormKey。
- 109 双 Cosplay 鞋履：101 双高跟、8 双平底。
- 覆盖 Cosplay Pack 主包、Basics、Bunny、Casual、Gala 和 The Thief Master Cosplay。
- `baseline.json` 与 `evidence/asset-evidence.json` 由当前 profile 的 winner 生成。
- `data/profiles/cos-caenarvon.json` 由冻结 baseline 导出并与 v1 行为等价。

## 命令

```powershell
& 'D:\iniRePather-Skyrim\_agent\scripts\generate-cos-adaptive-baseline.cmd' --check-only
& 'D:\iniRePather-Skyrim\_agent\scripts\build-cos-adaptive-pantyhose.cmd'
& 'D:\iniRePather-Skyrim\_agent\scripts\hfa-profile-tool.cmd' check --path 'D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\data\profiles'
```

构建输出：

```text
dist\Adjustable Pantyhose\
dist\Adjustable Pantyhose-v2.5.0.zip
dist\Adjustable Pantyhose-v2.5.0.zip.sha256
```

隔离 Feet 资产补丁：

```text
patches\CBBEFeetNoHeel\dist\Cos专属自适应丝袜-CBBEFeetNoHeel-v0.1.0.zip
```

该补丁曾用于测试 `CBBE Feet for Cosplay Pack` 的 `Feet/NoHeel`，但实机光脚
出现脚部异常变形。补丁已停用并恢复原 `Overwrite` 脚模，不再作为可用版本。

## 验证状态

1.0.0 已完成源码构建、DLL 架构/导出/依赖、PDB、分发包、schema/数据测试、
CRLF 入口验证和一轮 Skyrim SE 1.5.97 实机读档验证：

- SKSE 正常加载 1.0.0 DLL。
- DataLoaded、SKEE BodyMorph v4、31 条袜子白名单、25 条鞋和菜单注册成功。
- 外部 Glass 高跟鞋正确显示“未注册”，没有猜测 `NoHeel`。
- 内置高跟 `aCPMaidHeels` 应用 `0.000`。
- 内置平底 `aCPSportShoes` 应用 `1.000`。
- 菜单、实时预览、保存文件、换鞋重新求值已运行。
- 本次运行未产生新 crash log。

2.1.0 的一键安全卸载已由用户实机确认正常。2.1.1 完成了适配档案页按钮重排、
脚部状态只读化和 morph 滑块布局修复。2.2.0 扩展 Cosplay 数据；2.3.0 完成版本、
通道账本、碰撞索引和生命周期诊断。阶段 A `2.4.0` 增加 SE+AE flatrim 单 DLL、
profile 安全索引、10 条 Bodystocking 槽位和 Rayzar 端点证据。`2.4.1`
修复 `Sailor_Garter_1` 和 Bunny Stocking 的 profile 缺口。用户已确认 SE
运行时可运行；AE 1.6.x 因本地没有 AE
可执行文件，不能标记 ready。
`2.5.0` 增加 `Adjustable Pantyhose` 产品名、中文/English 菜单本地化、长文本
防裁切布局和未知鞋手动适配。未知鞋不再形成“没有滑块、无法校准”的死路；
flatrim clean build 为 `520/520`，静态、数据、本地化、UI 和产物测试为
`68/68 PASS`。用户已在 SE 1.5.97 实机验收语言切换、未知鞋实时预览/保存校准、
换鞋恢复、菜单布局和实际字体下长文本显示；AE 实机仍未验证。

## 更新计划

通用袜履适配核心当前为 v2.5.0。后续执行顺序为：

```text
2.5.0 更名、本地化、长文本布局和 SE+AE 通用产物发布
→ AE 1.6.x 实机抽样验证
→ 后续功能另行确认
```

详见 [`docs/POST-STAGE-A-DELIVERY-PLAN.md`](docs/POST-STAGE-A-DELIVERY-PLAN.md)。
下一 Agent 指令见
[`docs/NEXT-AGENT-HANDOFF-PROMPT.md`](docs/NEXT-AGENT-HANDOFF-PROMPT.md)。
运行时边界见
[`docs/RUNTIME-COMPATIBILITY.md`](docs/RUNTIME-COMPATIBILITY.md)。

阶段报告：

- [`docs/STAGE-A-REPORT.md`](docs/STAGE-A-REPORT.md)
- [`docs/COMMENT-REVIEW-OPTIMIZATION-PLAN.md`](docs/COMMENT-REVIEW-OPTIMIZATION-PLAN.md)
- [`docs/FIRST-ROUND-REPORT.md`](docs/FIRST-ROUND-REPORT.md)
- [`docs/STAGE-B-REPORT.md`](docs/STAGE-B-REPORT.md)
- [`docs/V2-COMPATIBILITY-MATRIX.md`](docs/V2-COMPATIBILITY-MATRIX.md)
- [`docs/V2.4.1-RELEASE-REPORT.md`](docs/V2.4.1-RELEASE-REPORT.md)
- [`docs/V2.5.0-RELEASE-REPORT.md`](docs/V2.5.0-RELEASE-REPORT.md)
- [`docs/LOCALIZATION.md`](docs/LOCALIZATION.md)
- [`docs/V2-RELEASE-REPORT.md`](docs/V2-RELEASE-REPORT.md)
- [`docs/UNINSTALL-SAFETY.md`](docs/UNINSTALL-SAFETY.md)
- [`docs/USER-MANUAL.md`](docs/USER-MANUAL.md)


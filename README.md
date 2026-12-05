# Cos 专属自适应丝袜 / Hosiery Foot Adaptation

独立 SKSE 插件工程，当前阶段 A 候选版本为 `2.4.0`，首要目标 Skyrim SE 1.5.97。
`2.3.0` 已作为独立 MO2 模组部署；`2.2.0` 保留但停用。候选包尚未部署，
LIFE-01 和各阶段实机矩阵仍待用户执行。

本项目源码采用 MIT License；第三方头文件和构建依赖的许可见
`THIRD-PARTY-NOTICES.md` 与各自目录。仓库不包含活动 MO2 配置、游戏存档或第三方服装资产。

## 已实现

- 保留冻结 `baseline.json`，并在启动时转换为内置 `cos-caenarvon` profile。
- 从单一 `NoHeel` 扩展为任意多 morph 通道、范围、方向和分段映射。
- profile 支持袜子 FormKey、EditorID、资产键、任意槽位和优先级。
- 运行时只自动采用 `profile-verification.json` 中 `verified` 且 SHA256 匹配的
  profile；ambiguous/unsupported/high-risk 档案仅用于诊断，不自动写入。
- 鞋履解析顺序为玩家校准 > FormKey > 资产指纹 > 关键词 > 显式保底 > 未解析。
- 连续 `heelElevation`：光脚/平底 0.0、低跟 0.25、中跟 0.5、高跟 1.0。
- 未知鞋默认不猜值，并清除本插件之前拥有的 morph 通道。
- `overrides.json` 兼容 v1/v2；v1 数值原样迁移为 `channels.NoHeel`。
- 注册 `TESEquipEvent`，只处理玩家，合并延迟模型刷新。
- `kPostLoadGame` 和 `kNewGame` 重新求值。
- 通过 SKEE `BodyMorph` 的独立 namespace 写入绝对值，不注册曾导致崩溃的
  `ActorUpdateManager/AddInterface`。
- SKSE Menu Framework：只读脚部状态、逐通道调整、学习当前鞋、首选 profile、
  鞋履诊断、保存并关闭、恢复/删除和未知鞋策略。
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
- 增加装备生命周期事件日志和 12 场景实机矩阵；当前仍为待实机状态。

## 数据

- 184 条 Cosplay `kCalves` 记录；179 条启用，5 条 Bunny Stocking 因大小写路径冲突禁用。
- 内置 profile 另补 10 个只占 `kModMisc1` 的 Cosplay Bodystocking FormKey。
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
dist\Cos专属自适应丝袜\
dist\Cos专属自适应丝袜-v2.4.0.zip
dist\Cos专属自适应丝袜-v2.4.0.zip.sha256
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
通道账本、碰撞索引和生命周期诊断，但 12 场景实机矩阵仍未完成。阶段 A `2.4.0`
增加 profile 安全索引、外部选择器 fixture、10 条 Bodystocking 槽位和 Rayzar
端点证据。光脚外观、玩家覆盖跨进程恢复、换装生命周期、OAR-IED 和 HDT-SMP
仍需用户实机验收。

## 更新计划

通用袜履适配核心已进入 v2.4.0 阶段 A。后续执行顺序为：

```text
阶段 A 实机闭环
→ B-AE 精确版本支持
→ B-NPC Actor 隔离与性能
→ C-AUTO 离线几何发现
→ C-COMPAT 独立兼容数据库
→ C-UX 一键扫描
```

详见 [`docs/POST-STAGE-A-DELIVERY-PLAN.md`](docs/POST-STAGE-A-DELIVERY-PLAN.md)。
下一 Agent 指令见
[`docs/NEXT-AGENT-HANDOFF-PROMPT.md`](docs/NEXT-AGENT-HANDOFF-PROMPT.md)。

阶段报告：

- [`docs/STAGE-A-REPORT.md`](docs/STAGE-A-REPORT.md)
- [`docs/COMMENT-REVIEW-OPTIMIZATION-PLAN.md`](docs/COMMENT-REVIEW-OPTIMIZATION-PLAN.md)
- [`docs/FIRST-ROUND-REPORT.md`](docs/FIRST-ROUND-REPORT.md)
- [`docs/STAGE-B-REPORT.md`](docs/STAGE-B-REPORT.md)
- [`docs/V2-COMPATIBILITY-MATRIX.md`](docs/V2-COMPATIBILITY-MATRIX.md)
- [`docs/V2-RELEASE-REPORT.md`](docs/V2-RELEASE-REPORT.md)
- [`docs/UNINSTALL-SAFETY.md`](docs/UNINSTALL-SAFETY.md)
- [`docs/USER-MANUAL.md`](docs/USER-MANUAL.md)


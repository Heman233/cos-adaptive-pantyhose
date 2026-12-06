# Adjustable Pantyhose

版本：2.5.0
目标运行时：Skyrim SE 1.5.97；Skyrim AE 1.6.317～1.6.1179
构建形态：CommonLibSSE-NG `flatrim` 单 DLL

源码、问题反馈与开发文档：

```text
https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose
```

## 许可证与对应源码

Copyright (C) 2026 Cos Adaptive Pantyhose contributors.

本插件以 **GPL-3.0-or-later** 发布。完整许可证文本位于包内
`LICENSE.txt`。CommonLibSSE-NG 的 GPL 文本、附加例外、历史 MIT 部分和
SKSE Menu Framework 的 MIT 许可证位于 `LICENSES/` 目录。

本程序是自由软件：你可以依据 GNU 通用公共许可证重新分发和/或修改它，
条款版本为第 3 版或任何更高版本。本程序不提供任何担保；详见 `LICENSE.txt`。

对应源码、构建配置和开发历史：

```text
https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose
```

完整用户操作说明：

```text
Documentation/HFA/USER-MANUAL.md
```

## 功能

- 内置 `cos-caenarvon` 高精度 profile：186 条 active Cosplay 袜子记录、
  43 个 active 袜子资产、109 双鞋精确 FormKey。
- 光脚穿受支持袜子时使用 `heelElevation=0.0` 的光脚/平底端映射。
- 从单一 `NoHeel` 扩展为任意多 morph 通道；每个通道可声明范围、方向和分段映射。
- 新增 profile 验证索引：只有 `verified` 且 profile SHA256 匹配的档案会自动写入；
  ambiguous/unsupported/high-risk 档案仅用于诊断。
- 支持额外腿部/自定义槽位、用户 profile、首选 profile 和未知鞋显式保底策略。
- 鞋履解析顺序：玩家校准 > FormKey > 资产指纹 > 关键词 > 显式保底 > 未解析。
- 未知鞋默认进入手动适配：保留当前总体 morph，显示已验证 profile 的通道，
  不猜平底或高跟；用户调整并保存后形成逐鞋覆盖。
- 换鞋、换袜、卸装、读档、新游戏和菜单预览后重新求值。
- 所有实际写入过的 morph 通道记录在原子 `state.json` 账本中，跨进程和 profile
  删除后仍可供安全卸载使用。
- 当前 VFS winner 的 34 个唯一鞋资产具有可审计 morph 索引；内置 profile 的
  2 个 `NoHeel` 同名端点当前均为零，26 个 `Heel` 资产会在自定义高风险 profile 中警告。
- 内置 profile 补齐 10 个只占 `kModMisc1` 的 Cosplay Bodystocking FormKey。
- Rayzar `ML_Stockings` 为 unsupported，`ML_HeelStockings` 为 high-risk
  共享碰撞；两者不生成生产 profile，也不修改原资产。
- 已知提供者冲突名单覆盖旧 SE/AE/Log 构建和
  `Automatic_Stocking_Adaptation_for_Heel.dll`。
- 玩家覆盖写入 `SKSE/Plugins/CosAdaptivePantyhose/overrides.json`，不写存档。
- “设置 → 安全卸载”可清理本插件全部已知 morph 并暂停自动写入，同时保留恢复入口。
- 菜单默认 English 并可切换简体中文；可在
  `SKSE/Plugins/CosAdaptivePantyhose/localization/` 增加或覆盖 JSON 翻译。
- 长状态、警告和帮助文本自动换行；表格列可伸缩，长下拉项提供完整悬停文本。

## 必需依赖

- SKSE
- 与精确游戏版本匹配的 Address Library
- RaceMenu / SKEE BodyMorph
- SKSE Menu Framework（学习、预览、profile 切换需要）

## 安装前冲突处理

本插件不能与旧 `AdeptivePantyhose_SE.dll` 同时写入同一 Actor morph。安装后请停用
旧 AdeptivePantyhose DLL 和 OAR-IED 兼容补丁中的同名 DLL。

如果旧 DLL 仍加载，本插件会记录错误并暂停自动写入。

## 从 1.1.0 升级

只替换以下内容：

- `SKSE/Plugins/CosAdaptivePantyhose.dll`
- `SKSE/Plugins/CosAdaptivePantyhose.pdb`
- `SKSE/Plugins/CosAdaptivePantyhose/baseline.json`
- `SKSE/Plugins/CosAdaptivePantyhose/settings.ini`
- `SKSE/Plugins/CosAdaptivePantyhose/profiles/`

保留活动安装中的 `overrides.json`。v2 可读取 v1/v2；读取 v1 时会在同目录保留
`.v1.json`，下一次保存改为 schema v2。

## 使用

1. 穿受支持袜子并打开 `SKSE Menu Framework -> Adjustable Pantyhose`。
2. `鞋子管理` 显示 profile、解析来源、置信度、脚部状态和每个 morph 通道。
3. 脚部状态为只读自动识别值；手动微调使用下方的 morph 通道滑块。
4. 外部鞋可点“学习 / 校准”，调整 morph 后“保存并关闭”。
5. `适配档案` 页可固定首选 profile、查看匹配状态并重新载入 `profiles` 目录。
6. `设置` 页可选择未知鞋策略；默认“手动适配”。
7. `设置` 页可选择菜单语言；默认 English，切换后写入 `settings.ini`。

## 数据边界

- v2.0 只处理玩家；NPC/随从不支持。
- 不实时解析任意鞋 NIF。
- 离线几何工具只提供结构证据；缺少 Feet/鞋壳时报告 unsupported。
- 不修改原始 NIF、TRI、ESP/ESL 或存档。
- `Sailor_Garter_1` 和五条 Bunny Stocking 已按当前 VFS winner 重新启用；
  v2.4.1 不再保留 pending/excluded 袜子记录。

## 文件位置

```text
SKSE/Plugins/CosAdaptivePantyhose.dll
SKSE/Plugins/CosAdaptivePantyhose.pdb
SKSE/Plugins/CosAdaptivePantyhose/baseline.json
SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json
SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json
SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json
SKSE/Plugins/CosAdaptivePantyhose/localization/en.json
SKSE/Plugins/CosAdaptivePantyhose/overrides.json
SKSE/Plugins/CosAdaptivePantyhose/settings.ini
SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon.json
Tools/HFAProfileTool/hfa_profile_tool.py
Documentation/HFA/profile.schema.json
Documentation/HFA/overrides.schema.json
Documentation/HFA/profile-verification.schema.json
Documentation/HFA/profile-verification.json
Documentation/HFA/rayzar-endpoint-evaluation.json
Documentation/HFA/stage-a-static-gate.json
Documentation/HFA/RUNTIME-COMPATIBILITY.md
Documentation/HFA/LOCALIZATION.md
Documentation/HFA/examples/generic-profile.example.json
Documentation/HFA/UNINSTALL-SAFETY.md
Documentation/HFA/USER-MANUAL.md
```

MO2 的 VFS 可能把玩家写入的 `overrides.json` 重定向到 Overwrite。重装或更新前请保留
该文件或 Overwrite。

## 验证状态

v2.1.0 的安全卸载已由用户实机确认正常。v2.1.1 完成了菜单布局和脚部状态语义修复。
v2.4.1 修复 `Sailor_Garter_1` 和五条 Bunny Stocking 的 profile 缺口。
v2.5.0 将产品名更新为 `Adjustable Pantyhose`，增加简体中文/English 菜单本地化、
外置翻译 JSON、紧凑操作行、长文本防裁切布局和未知鞋手动适配。用户已在
Skyrim SE 1.5.97 实机验收菜单语言切换、未知鞋实时预览/保存校准、换鞋恢复和
实际排版。AE 1.6.x 已构建，但本地无 AE 可执行文件，不能标记 AE ready。

## 回滚

停用本模组，并重新启用原先的 AdeptivePantyhose DLL 和兼容补丁。玩家覆盖位于独立
JSON 文件，不写入游戏存档。

## 卸载

卸载不会修改基础人物骨骼或存档结构，但当前版本不保证 SKEE Actor morph 跨卸载
完全无残留。先在“设置 → 安全卸载”执行一键清理、暂停写入并另存新档，再退出游戏。
详细边界和回滚见 `Documentation/HFA/UNINSTALL-SAFETY.md`。

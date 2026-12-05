# Cos 专属自适应丝袜 / Hosiery Foot Adaptation

版本：2.4.0（阶段 A 候选，未部署；活动回滚点 2.3.0）  
目标运行时：Skyrim Special Edition 1.5.97

完整用户操作说明：

```text
Documentation/HFA/USER-MANUAL.md
```

## 功能

- 内置 `cos-caenarvon` 高精度 profile：179 条 active Cosplay 袜子记录、109 双鞋精确 FormKey。
- 光脚穿受支持袜子时使用 `heelElevation=0.0` 的光脚/平底端映射。
- 从单一 `NoHeel` 扩展为任意多 morph 通道；每个通道可声明范围、方向和分段映射。
- 新增 profile 验证索引：只有 `verified` 且 profile SHA256 匹配的档案会自动写入；
  ambiguous/unsupported/high-risk 档案仅用于诊断。
- 支持额外腿部/自定义槽位、用户 profile、首选 profile 和未知鞋显式保底策略。
- 鞋履解析顺序：玩家校准 > FormKey > 资产指纹 > 关键词 > 显式保底 > 未解析。
- 未知鞋默认不猜值，并清除本插件之前拥有的 morph 贡献。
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

## 必需依赖

- SKSE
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

1. 穿受支持袜子并打开 `SKSE Menu Framework -> Cos 专属自适应丝袜`。
2. `鞋子管理` 显示 profile、解析来源、置信度、脚部状态和每个 morph 通道。
3. 脚部状态为只读自动识别值；手动微调使用下方的 morph 通道滑块。
4. 外部鞋可点“学习 / 校准当前鞋”，调整 morph 后“保存并关闭”。
5. `适配档案` 页可固定首选 profile、查看匹配状态并重新载入 `profiles` 目录。
6. `设置` 页可选择未知鞋策略；默认“未知鞋不写入 morph”。

## 数据边界

- v2.0 只处理玩家；NPC/随从不支持。
- 不实时解析任意鞋 NIF。
- 离线几何工具只提供结构证据；缺少 Feet/鞋壳时报告 unsupported。
- 不修改原始 NIF、TRI、ESP/ESL 或存档。
- 5 条 Bunny Stocking 因大小写资产冲突保持禁用。

## 文件位置

```text
SKSE/Plugins/CosAdaptivePantyhose.dll
SKSE/Plugins/CosAdaptivePantyhose.pdb
SKSE/Plugins/CosAdaptivePantyhose/baseline.json
SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json
SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json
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
Documentation/HFA/STAGE-A-REPORT.md
Documentation/HFA/examples/generic-profile.example.json
Documentation/HFA/UNINSTALL-SAFETY.md
Documentation/HFA/USER-MANUAL.md
```

MO2 的 VFS 可能把玩家写入的 `overrides.json` 重定向到 Overwrite。重装或更新前请保留
该文件或 Overwrite。

## 验证状态

v2.1.0 的安全卸载已由用户实机确认正常。v2.1.1 完成了菜单布局和脚部状态语义修复。
v2.2.0 扩展 Cosplay 数据，v2.3.0 作为当前活动回滚点完成版本与通道账本静态验证。
v2.4.0 阶段 A 增加 profile 验证索引、外部 profile fixture、Bodystocking 槽位和
Rayzar 端点证据；光脚、外部鞋校准、玩家覆盖跨进程恢复、换装矩阵、HDT-SMP、
OAR-IED 与完整视觉表现仍需用户实机验收。

## 回滚

停用本模组，并重新启用原先的 AdeptivePantyhose DLL 和兼容补丁。玩家覆盖位于独立
JSON 文件，不写入游戏存档。

## 卸载

卸载不会修改基础人物骨骼或存档结构，但当前版本不保证 SKEE Actor morph 跨卸载
完全无残留。先在“设置 → 安全卸载”执行一键清理、暂停写入并另存新档，再退出游戏。
详细边界和回滚见 `Documentation/HFA/UNINSTALL-SAFETY.md`。

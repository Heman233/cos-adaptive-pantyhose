# Adjustable Pantyhose

版本：2.7.0 beta
目标运行时：Skyrim SE 1.5.97；显式白名单中的 Skyrim AE 1.6.x；AE 1.7.104
Beta 发布包流程
构建形态：CommonLibSSE-NG `flatrim` 单 DLL

源码、问题反馈与开发文档：

```text
https://github.com/Heman233/cos-adaptive-pantyhose
```

## 发布产物：用户纯净包与开发调试包

每次正式构建必须保留两个同版本产物。它们必须来自同一次
`msvc-flatrim-release` 构建，且包含字节完全一致的
`CosAdaptivePantyhose.dll`；这里的“开发调试包”是指带匹配符号和构建证据的
Release 产物，不是使用 Debug CRT、关闭优化或改变运行参数的 Debug 构建。

```text
Adjustable Pantyhose-v<version>.zip
Adjustable Pantyhose-v<version>-dev.zip
```

预发布通道通过 `package_dist.ps1 -ReleaseLabel beta` 写入 ZIP 名称和 `meta.ini`，
例如 `Adjustable Pantyhose-v2.7.0-beta.zip`；DLL 的数值版本与版本资源继续使用
`2.7.0`，避免把发布通道误当成 ABI 或配置格式变化。

- 用户纯净包用于 Nexus 发布，只包含运行文件、元数据、第三方声明和完整许可证。
- 开发调试包仅供内部排障和归档，至少包含与用户包相同的 DLL、同次构建的 PDB、
  源码提交、构建 preset、编译器/SDK 信息、DLL/PDB/ZIP SHA256、测试结果和构建日志。
- PDB 必须与 DLL 同次生成并通过哈希清单绑定，不得使用其他构建或其他版本的 PDB
  解析崩溃报告。
- 开发调试包默认不上传 Nexus，也不公开分发，因为 PDB 可能包含本机构建路径。
  如确需向外部测试者提供，必须同时满足许可证、对应源码和第三方声明要求。
- 如需公开符号，应另建经 `/pathmap` 清理源码路径的 optional symbols 包，不得直接
  公开未经处理的开发 PDB。
- 如果两个产物的 DLL 不能保持字节一致，说明它们不是同一发布构建，必须使用不同
  版本号或明确的 build metadata，禁止继续共用同一个版本标识。

## MO2 安装元数据

发布 ZIP 根目录的 `meta.ini` 必须使用 MO2 的游戏插件标识：

```ini
[General]
gameName=SkyrimSE
```

`Skyrim Special Edition` 是面向用户的游戏显示名称，不是 `meta.ini` 中的游戏 ID。
如果把显示名称写入 `gameName`，MO2 会将该归档标记为“此模组源于其他游戏”。该提示
只表示归档元数据与当前游戏不匹配，不代表 DLL、配置文件或许可证来自其他游戏。

`tools/package_dist.ps1` 要求 `meta.ini` 中恰好存在一行
`gameName=SkyrimSE`，缺失、重复或使用错误显示名称都会阻止生成发布 ZIP。用户遇到
该提示时应重新下载当前发布包，不应继续使用错误元数据生成的旧归档。

## 许可证与对应源码

Copyright (C) 2026 Cos Adaptive Pantyhose contributors.

本插件以 **GPL-3.0-or-later** 发布。完整许可证文本位于包内
`LICENSE.txt`。CommonLibSSE-NG 的 GPL 文本、附加例外、历史 MIT 部分和
SKSE Menu Framework 的 MIT 许可证位于 `LICENSES/` 目录。

CommonLibSSE-NG 许可必须完整保留，N 网包会逐文件验证：

```text
LICENSES/CommonLibSSE-NG/COPYING.txt
LICENSES/CommonLibSSE-NG/EXCEPTIONS.md
LICENSES/CommonLibSSE-NG/LICENSE-MIT.txt
LICENSES/CommonLibSSE-NG/README.md
```

这四个文件的 SHA256 已固定在打包脚本中；缺失、截断或被替换会阻止生成 ZIP。

本程序是自由软件：你可以依据 GNU 通用公共许可证重新分发和/或修改它，
条款版本为第 3 版或任何更高版本。本程序不提供任何担保；详见 `LICENSE.txt`。

对应源码、构建配置和开发历史：

```text
https://github.com/Heman233/cos-adaptive-pantyhose
```

完整用户操作说明、功能声明、开发工具和证据报告：

```text
https://github.com/Heman233/cos-adaptive-pantyhose
```

N 网 ZIP 是纯运行时包，不包含 README、用户手册、开发报告、profile 工具、测试、
证据副本或 PDB。包内只保留运行文件、`meta.ini`、第三方声明和完整许可证材料。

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
- 装备调整页常驻 3D 工作台；无可用鞋壳的鞋子显示丝袜画布，光脚时可编辑持久化
  的丝袜外观遮罩，并在穿鞋时与当前鞋遮罩分层合成。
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
SKSE/Plugins/CosAdaptivePantyhose/baseline.json
SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json
SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json
SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json
SKSE/Plugins/CosAdaptivePantyhose/localization/en.json
SKSE/Plugins/CosAdaptivePantyhose/overrides.json
SKSE/Plugins/CosAdaptivePantyhose/settings.ini
SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon.json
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

v2.5.1 增加 SKSE Menu Framework 能力探测、旧版核心菜单兼容、晚加载重试和可选
菜单能力降级。它不改变 profile、袜子、鞋履、overrides 或安全卸载数据格式。
v2.7.0 的自动 Feet 捕获、来源/目标绑定、局部 clearance 和运行时法线/切线更新通过
单 DLL 正式构建；常驻画布、光脚外观层、无鞋壳回退和 schemaVersion 4 分层遮罩继续
保留。正式晋升把脚模规划移到后台线程，统一 3D 主保存真实提交脚形强度，将逐鞋
记录与 Profile 摘要放入“日志 / 数据档案”页，并对翻转、拉伸和鞋壳 clearance 共用
最终局部约束门禁。
v39 已通过用户实机回归后标记为 v2.7.0 beta；未列资产与运行时组合仍按兼容矩阵
和后续实机反馈验证。

## 回滚

停用本模组，并重新启用原先的 AdeptivePantyhose DLL 和兼容补丁。玩家覆盖位于独立
JSON 文件，不写入游戏存档。

## 卸载

卸载不会修改基础人物骨骼或存档结构，但当前版本不保证 SKEE Actor morph 跨卸载
完全无残留。先在“设置 → 安全卸载”执行一键清理、暂停写入并另存新档，再退出游戏。
详细边界、回滚、用户手册和开发资料见 GitHub 仓库。

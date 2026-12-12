# Adjustable Pantyhose v2.5.2 用户操作手册

> 适用版本：`2.5.2`
> 目标运行时：Skyrim SE `1.5.97`；显式白名单中的 Skyrim AE 1.6.x；
> AE `1.7.104` 为已构建静态兼容版本（尚未实机验收）
> 适用范围：玩家角色；NPC、随从和生物支持尚未实现

## 目录

1. [这是做什么的](#1-这是做什么的)
2. [安装前准备](#2-安装前准备)
3. [快速开始](#3-快速开始)
4. [鞋子管理页](#4-鞋子管理页)
5. [脚部状态和丝袜角度](#5-脚部状态和丝袜角度)
6. [外部鞋校准](#6-外部鞋校准)
7. [适配档案页](#7-适配档案页)
8. [状态与日志页](#8-状态与日志页)
9. [设置页](#9-设置页)
10. [玩家覆盖和升级迁移](#10-玩家覆盖和升级迁移)
11. [安全卸载](#11-安全卸载)
12. [更新与回滚](#12-更新与回滚)
13. [常见问题](#13-常见问题)
14. [已知限制](#14-已知限制)
15. [文件与日志位置](#15-文件与日志位置)

## 1. 这是做什么的

本插件读取玩家当前穿着的袜子和鞋子，根据 profile 计算脚部状态和 BodyMorph，
通过 SKEE 调整袜子脚部形状。

当前内置的 Cos × Caenarvon profile 包含：

- 186 条已验证 active Cosplay 袜子记录。
- 43 个 active 袜子资产，对应 43 个 profile AssetKey。
- 10 条只占 `kModMisc1` 的 Cosplay Bodystocking FormKey。
- 109 双内置 Cosplay 鞋。
- 101 双高跟。
- 8 双平底、运动鞋或人字拖。
- 光脚和普通鞋的脚部适配。

袜子覆盖：

| 来源 | Active 记录 |
|---|---:|
| `[Caenarvon] Cosplay Pack.esp` | 31 |
| `[Caenarvon] Cosplay Basics.esp` | 142 |
| `[Caenarvon] Cosplay Pack Bunny.esp` | 4 |
| `[Caenarvon] Cosplay Pack Casual.esp` | 6 |
| `[Caenarvon] Sangria.esp` | 2 |
| `[Caenarvon] Phoenix Soul.esp` | 1 |

鞋履覆盖：Cosplay Pack 25 双、Gala 81 双、Bunny 1 双、Casual 1 双、
The Thief Master Cosplay 1 双。

插件只处理玩家，不改写 NIF、TRI、ESP/ESL 或存档文件。

## 2. 安装前准备

### 2.1 必需依赖

- SKSE
- RaceMenu / SKEE，且 `BodyMorph` 至少为 v4
- SKSE Menu Framework
- 与当前游戏版本匹配的 Address Library

本 DLL 同时包含 SE 1.5.97、显式白名单 AE 1.6.x 与 AE 1.7.104 静态兼容路径。
必须使用与精确游戏版本匹配的 SKSE 和 Address Library。白名单 AE 1.6.x 的完整
功能路径依据 2.5.1 用户实机兼容证明和 2.5.2 静态回归放行；Epic 1.6.678、
未知 1.6.x、未知 1.7.x 与缺少匹配 SKEE 证据的 1.7.99 会被拒绝。

AE 1.6.x 白名单可执行普通 Morph、实时 Preview 和 Override 路径。AE 1.7.104
同样允许完整路径，但 tier 显示为 `static-compatible`，表示构建和静态验证通过、
尚未完成该精确版本的实机验收。Safe Uninstall 使用独立清理路径，仍可用于清除
本插件已经记录的 Namespace Morph。

### 2.2 处理旧提供者

本插件不能与旧 `AdeptivePantyhose_SE.dll` 同时写同一 Actor morph。

安装后应在 MO2 中停用：

- `【兼容补丁】AdeptivePantyhose - OAR IED Fix`
- `【服装补丁】Cos 自适应丝袜 AdeptivePantyhose - SE - Release Version`

如果旧 DLL 仍加载，本插件会记录冲突并暂停自动写入。

### 2.3 用 MO2 安装

1. 关闭游戏和 MO2。
2. 在 MO2 中选择“从文件安装模组”。
3. 安装 `Adjustable Pantyhose-v2.5.2.zip`。
4. 启用 `Adjustable Pantyhose`。
5. 确保旧 AdeptivePantyhose 两个提供者保持停用。
6. 启动游戏并读取一个测试存档。

正常启用不需要重新运行 BodySlide；本插件不覆盖身体或袜子网格。

## 3. 快速开始

内置鞋的日常使用：

1. 穿受支持的 Cos 袜子。
2. 穿一双内置 Cosplay 鞋。
3. 打开 `SKSE Menu Framework → Adjustable Pantyhose → 鞋子管理 / Shoe Management`。
4. 检查“适配档案”是否为 `cos-caenarvon`。
5. 检查“匹配来源”是否为 `formkey`。
6. 换鞋、换袜或读档后，插件会自动重新求值。

一般不需要每次进菜单调整。只有外部鞋、特殊适配或需要玩家校准时，才需要手动保存。

## 4. 鞋子管理页

页面顶部显示：

- 当前袜子
- 当前鞋子
- 当前适配 profile
- profile 验证状态和未通过原因
- 匹配来源
- 脚部状态和置信度
- 当前托管的 morph 通道
- SKEE 是否可用
- 当前解析原因

### 4.1 脚部状态与 morph 调整

这一区域包含一个只读状态和一组可调控件：

1. **脚部状态**：由鞋履匹配或已保存的逐鞋校准得到的标准化输入，只读显示。
2. **morph 通道**：profile 计算后的最终滑块值，例如“丝袜角度（NoHeel）”。

脚部状态不是第二个独立滑块，也不会由玩家直接拖动。需要微调外观时使用 morph
通道滑块；拖动后会实时预览该通道的最终值。

### 4.2 学习 / 校准当前鞋

用于内置 profile 没有识别到的外部鞋，或需要玩家覆盖时：

1. 穿好需要校准的袜子和鞋。
2. 点击“学习 / 校准”。
3. 调整一个或多个 morph 通道，直到袜子脚背、脚趾和后跟贴合。
4. 点击“保存并关闭”。

插件会把当前鞋的 FormKey、EditorID、名称、ARMA 模型和校准值写入
`overrides.json`。

如果当前鞋是未知鞋，插件默认进入手动适配：从本插件 namespace
`CosAdaptivePantyhoseMorphKey` 精确读取通道当前值，直接显示已验证 profile 的
通道，不会自动猜成平底或高跟。其他提供者的同名 morph 聚合值不会作为本插件值。
如果 SKEE 不可用、读取异常或无法确认精确值，手动适配会安全阻断。调整滑块后会
建立预览，点击“保存并关闭”后形成当前袜子 profile 下该鞋的玩家覆盖。

候选运行时仅显示诊断状态，不会把预览写入 Actor，也不会保存新的 Override。
只有 `verified-morph` 版本允许完成“保存并关闭”的正常流程。

### 4.3 撤销与关闭

- “撤销”恢复保存前的值。
- “保存并关闭”持久化当前校准并关闭菜单。
- 直接关闭菜单会撤销尚未保存的预览。

### 4.4 当前鞋数据

这是危险操作区：

- 内置鞋：恢复默认值。若没有玩家覆盖，只继续使用内置值。
- 外部鞋：删除玩家注册。之后会重新进入“未注册/手动适配”状态。

该操作会立即删除当前鞋对应的玩家设置。

### 4.5 鞋子列表

支持：

- 按鞋名或 FormKey 搜索。
- 筛选“全部”“内置”“玩家覆盖”“外部注册”。
- 切换“当前鞋优先”或名称排序。
- 查看鞋名、FormKey、来源、`NoHeel`、脚部状态、置信度和资源状态。
- 对有玩家设置的每一行单独执行“恢复默认”或“删除注册”。

## 5. 脚部状态和丝袜角度

### 5.1 脚部状态

| 脚部状态 | 含义 |
|---:|---|
| `0.00` | 光脚或完全平脚 |
| `0.25` | 低跟 |
| `0.50` | 中跟 |
| `1.00` | 高跟 |

脚部状态本身不是 BodyMorph，它是鞋履解析或玩家校准产生的 profile 输入。菜单顶部
显示当前值和对应档位；它不是可交互滑块。

### 5.2 内置 Cos profile 的 NoHeel

内置 profile 使用线性映射：

```text
脚部状态 0.00 → NoHeel 1.000
脚部状态 0.50 → NoHeel 0.500
脚部状态 1.00 → NoHeel 0.000
```

因此：

- 高跟通常显示脚部状态 `1.000`、`NoHeel=0.000`。
- 平底或光脚通常显示脚部状态 `0.000`、`NoHeel=1.000`。

其他 profile 可以使用不同滑条名、反向方向或多个通道，因此不要把 `NoHeel`
的左右方向当成所有 profile 的固定规则。

### 5.3 数值变化但外观不明显

直接拖动“丝袜角度（NoHeel）”等 morph 通道滑块：

- 数值变化但外观变化很小：当前袜子、鞋子、视角或动画下该 morph 视觉差异较小。
- 数值完全不变：检查当前 profile、SKEE 日志、模型刷新和当前袜子是否具备对应 shape。
- 未知鞋进入手动适配但没有滑块：检查当前袜子是否匹配已验证 profile；正常情况下
  应直接显示该 profile 的全部通道。

## 6. 外部鞋校准

默认未知鞋策略是“手动适配”。插件保留当前总体 morph，并直接显示已验证 profile
的通道；它不会把未知鞋猜成平底或高跟。

推荐流程：

1. 穿好受支持袜子。
2. 穿外部鞋。
3. 确认菜单显示“未解析”或“未注册”。
4. 直接调整已经显示出的 profile 通道；如当前值尚未载入预览，可点击“学习 / 校准”。
5. 观察袜子脚背、脚趾、后跟和鞋底。
6. 直接微调“丝袜角度（NoHeel）”或其他 profile 通道，直到外观合适。
7. 点击“保存并关闭”。

插件会记录当前鞋的模型路径。如果之后鞋的 ARMA/NIF winner 改变，菜单会显示资源路径变化。

## 7. 适配档案页

“首选适配档案”有两种模式：

- **自动选择（推荐）**：按 profile 精确度、优先级和当前袜履匹配。
- **指定 profile**：优先使用用户选择的档案；不匹配时回退自动选择并记录原因。

“重新载入”用于扫描：

```text
SKSE/Plugins/CosAdaptivePantyhose/profiles/
```

下拉框显示当前自动匹配方式；“重新载入”按钮位于下拉框下一行，不会被菜单
右缘裁切。

档案表显示：

- ID、名称、优先级
- 是否启用
- 是否匹配当前袜履
- 通道数量

用户 profile 放入 `profiles` 目录后，点击“重新载入档案”。只有同时满足以下条件的
profile 才会自动写入：

1. profile JSON 通过 schema 校验。
2. `profile-verification.json` 中存在同 ID、`status=verified` 的条目。
3. 当前 profile 文件的 SHA256 与该条目一致。
4. profile 声明的每个必需通道都有真实目标资产和可验证端点。
5. 没有未解决的鞋、袜或身体共享碰撞。

`ambiguous`、`unsupported` 和 `high_risk` 档案会显示在诊断页，但不会自动应用。
`NoHeel` 只是旧数据和内置 Cos profile 的通道，不是所有 profile 的名称要求。

## 8. 状态与日志页

用于诊断：

- DLL 版本
- SKSE Menu Framework 和菜单 API 版本
- SKEE BodyMorph 是否可用
- baseline 是否有效
- 是否检测到旧 DLL 冲突
- 玩家覆盖和内置数据开关
- 安全卸载模式
- 当前 profile、脚部状态、置信度、解析来源
- 托管 morph 通道
- 最近 100 条操作记录

菜单无法操作或不自动适配时，先查看此页。

## 9. 设置页

### 9.1 菜单语言

菜单默认使用 English，并可切换简体中文。语言选择会写入 `settings.ini` 的
`Language` 字段。

语言文件位于：

```text
SKSE/Plugins/CosAdaptivePantyhose/localization/
```

可以增加 JSON 翻译文件或覆盖内置 `zh-CN.json`、`en.json`。损坏文件、未知语言
或缺少键时优先回退 English，再回退简体中文，不影响鞋袜适配。

菜单正文和活动记录会自动换行；长名称、FormKey 和警告可以通过可伸缩表格列或
悬停完整文本查看，不要求横向滚动。

### 9.2 菜单内实时预览

- 开启：拖动滑块后立即尝试刷新模型。
- 关闭：保留未保存值，但不在菜单内实时刷新。

无论开关状态，点击“保存并关闭”都会保存并应用。

上述行为仅适用于 `verified-morph` 运行时。候选运行时可以显示预览状态，但普通
Morph/Preview 写入和 Override 保存都会被门禁阻止，状态页会明确标注。

### 9.3 启用玩家覆盖

关闭后暂时不使用 `overrides.json` 中的逐鞋玩家设置。

文件不会被删除，重新开启后继续生效。

### 9.4 启用内置数据

关闭后暂停受 `builtIn=true` 标记的内置 profile，例如 `cos-caenarvon`。

用户自建 profile 还必须通过 `profile-verification.json` 中的 SHA256 绑定验证。

### 9.5 调试日志

开启后记录更详细的 profile、解析来源、置信度、脚部状态和通道信息。

### 9.6 未知鞋策略

| 策略 | 行为 | 建议 |
|---|---|---|
| 手动适配 | 保留当前 morph，显示 profile 通道；用户调整并保存 | 默认推荐 |
| 不自动适配 | 不自动写入，但仍保留手动校准入口 | 明确不需要自动处理时 |
| 显式按平底 | 所有未知鞋使用平底状态 | 只适用于确认鞋型 |
| 显式按高跟 | 所有未知鞋使用高跟状态 | 风险较高 |
| 保留上次状态 | 沿用上一次脚部状态 | 仅用于明确理解后果时 |

### 9.7 配置目录

点击“打开配置目录”可查看：

- `baseline.json`
- `asset-morph-index.json`
- `profile-verification.json`
- `state.json`
- `overrides.json`
- `settings.ini`
- `profiles/`
- `localization/`
- `.bak` 和迁移备份

## 10. 玩家覆盖和升级迁移

玩家逐鞋校准保存在：

```text
SKSE/Plugins/CosAdaptivePantyhose/overrides.json
```

更新模组时必须保留该文件。MO2 可能将它写入 Overwrite。

### 10.1 v1 → v2 与 Profile 作用域

v2 可以读取 v1：

- 首次读取时保留 `overrides.json.v1.json`。
- v1 的 `noheel` 原样迁移为 `channels.NoHeel`。
- 下一次保存时写为 schema v2。
- 写入前保留 `.bak`，使用临时文件原子替换。
- 逐鞋覆盖以 `profileId + 鞋 FormKey` 为作用域。同一双鞋搭配不同袜子时互不共享。
- 未保存 Preview 使用同一 `(profileId, 鞋 FormKey)` 身份。切换 profile、换鞋、
  读档或新游戏后，旧身份不匹配的 Preview 会清除；切换 profile 后即使鞋未变，
  也不能把旧 Preview 保存到新 profile。
- 保存前会重新从当前实际穿戴确认 Profile 与鞋履。若 Profile 尚不能确认，或
  Preview 正在等待当前状态刷新，菜单会暂时禁用预览操作并拒绝保存。
- 有有效 `profileId` 的记录保留原归属。
- 缺少或包含无效 `profileId` 的记录标记为 `legacy`，保留原始字段和迁移备份，
  但不会自动应用到任意 profile。需要重新在当前 profile 校准并保存后才会生成
  新的有效作用域记录。
- 结构不完整但能读取的旧条目会以 `legacy/quarantined` 保留，不得通过一次后续
  保存而被静默丢弃。

### 10.2 JSON 损坏

如果 `overrides.json` 无法解析：

1. 插件保留带时间戳的 `.corrupt-*` 副本。
2. 尝试从 `.bak` 恢复。
3. 恢复失败时保留原文件并记录日志。

不要用分发包内的空 `overrides.json` 覆盖活动用户数据。

## 11. 安全卸载

本插件会向玩家 Actor 写入 SKEE BodyMorph。卸载 DLL 不一定会自动清除最后一次
morph，因此推荐先在菜单中执行安全卸载。

### 11.1 一键安全卸载

入口：

```text
SKSE Menu Framework → Adjustable Pantyhose → 设置 → 安全卸载
```

点击“安全卸载”后会：

1. 收集本插件已知的全部 morph 通道。
2. 对当前玩家逐个执行绝对零值写入和 `ClearMorph`。
3. 延迟刷新模型。
4. 将 `SafeUninstallPending=true` 写入 `settings.ini`。
5. 暂停后续自动适配，防止换装事件再次写入。

如果当前运行时属于保留的 `candidate-init-only` 等级，普通 Morph/Preview 门禁
仍然生效，但本节的 Safe Uninstall 安全清理写入不受普通门禁影响。发布包中的
`1.7.104` 当前使用 `static-compatible`，允许普通写入。

该操作：

- 不删除 `overrides.json`。
- 不删除 profile。
- 不修改 NIF/TRI/ESP/ESL。
- 不自动保存游戏。

### 11.2 完成卸载

1. 确认脚部外观已恢复。
2. 另存为一个新的测试存档。
3. 退出游戏。
4. 关闭 MO2。
5. 在 MO2 禁用或删除本 Mod。
6. 如恢复旧方案，再启用原 AdeptivePantyhose 提供者。

不要在游戏运行中只切换 MO2 条目来卸载已加载的 DLL。

### 11.3 误操作恢复

在退出游戏前，设置页仍会显示“恢复自动适配”。点击后会：

- 清除安全卸载暂停标志。
- 重新按当前 profile 求值。
- 恢复自动写入。

完整风险、测试和回滚步骤见：

```text
https://github.com/Heman233/cos-adaptive-pantyhose/blob/main/docs/UNINSTALL-SAFETY.md
```

## 12. 更新与回滚

### 12.1 从 v1.1.0 或 v2.x 更新

1. 关闭游戏和 MO2。
2. 备份活动 `overrides.json`。
3. 替换 DLL、baseline、settings、profiles 和 localization。N 网包不包含 PDB
   或用户文档；开发资料见 GitHub。
4. 保留用户 `overrides.json`。
5. 启动游戏，检查插件日志。
6. 打开菜单确认 profile、baseline、SKEE 和通道状态。

### 12.2 回滚

回滚时使用已保留的发布 ZIP 和本地维护备份；公开源码仓库不包含内部交接记录。

回滚步骤：

1. 关闭游戏和 MO2。
2. 恢复旧版 mod 文件夹或 ZIP。
3. 恢复对应 `overrides.json`。
4. 运行 `selfcheck` 和 `audit`。
5. 确认 DLL/baseline/profile winner。

## 13. 常见问题

### 13.1 菜单中没有本插件

检查：

- 插件版本是否为 v2.5.2。
- `CosAdaptivePantyhose.log` 中 `PostLoad`、`DataLoaded`、`PostLoadGame` 和
  `SKSE Menu Framework` 行。
- SKSE Menu Framework 模块是否实际加载，而不只是 DLL 文件存在。
- 日志是否报告 `lacks required menu exports` 并列出缺少函数。
- `SKSE/Plugins/CosAdaptivePantyhose.dll` 是否是当前 profile winner。
- SKSE 日志是否显示插件加载成功。
- 游戏版本是否命中 `Runtime policy` 显式白名单：`1.5.97`、列出的 AE 1.6.x
  或静态兼容的 `1.7.104`。Epic `1.6.678`、`1.7.99` 和未知版本会被拒绝。
- 如果日志 tier 为 `static-compatible`，普通 Morph/Preview 路径可用，但该精确
  版本尚未完成实机验收。如果 tier 为 `candidate-init-only`，普通写入会被阻止。

### 13.2 显示“SKEE BodyMorph 不可用”

检查 RaceMenu/SKEE 是否为当前游戏版本安装，并确认 `BodyMorph` 版本至少为 v4。

### 13.3 显示旧 DLL 冲突

停用旧 `AdeptivePantyhose_SE.dll` 和 OAR-IED 兼容补丁中的同名 DLL，然后重启游戏。

### 13.4 当前袜子不匹配 profile

确认袜子属于当前 profile 的袜子白名单、EditorID 或资产键。可在“适配档案”页查看
profile 匹配状态。

### 13.5 当前鞋未注册

这是默认安全状态。使用“学习 / 校准”创建玩家设置。

### 13.6 模型路径已变化

当前鞋的 ARMA/NIF winner 与注册时不同。重新检查资源覆盖，必要时重新保存校准。

### 13.7 调整后直接关闭菜单，值又恢复

直接关闭会撤销未保存预览。需要持久化时点击“保存并关闭”。

### 13.8 换鞋后沿用上一双鞋的值

默认未知鞋策略会保留当前总体 morph，等待用户校准。检查：

- 当前策略是否为“保留上次状态”。
- 是否还未为当前未知鞋保存手动适配。
- 当前鞋是否意外匹配了 FormKey/资产/关键词规则。
- 调试日志中的解析来源。

### 13.9 启用了本插件但外观没有变化

检查：

- 当前袜子是否匹配 profile。
- 当前鞋是否被解析。
- morph 通道是否被托管。
- SKEE 是否可用。
- 当前袜子 TRI 是否包含对应 morph shape。
- 玩家覆盖或首选 profile 是否改变了预期映射。

## 14. 已知限制

- 只处理玩家；NPC、随从和生物尚未支持。
- 不实时解析任意鞋 NIF。
- 未知鞋默认进入手动适配，不猜平底或高跟；首次使用需要用户调整并保存。
- `Sailor_Garter_1` 与五条 Bunny Stocking 已在 v2.4.1 按当前 VFS winner
  重新启用；仍需用户对目标七条记录完成本轮光脚/穿鞋实机复验。
- 多个第三方插件同时写同一 morph 时只做有限冲突检测。
- AE/VR 没有作为本版实机验收目标。
- 静态构建和测试不能替代光脚、鞋型、HDT-SMP、动画和长时间性能验收。

## 15. 文件与日志位置

### 15.1 主要文件

```text
SKSE/Plugins/CosAdaptivePantyhose.dll
SKSE/Plugins/CosAdaptivePantyhose/baseline.json
SKSE/Plugins/CosAdaptivePantyhose/overrides.json
SKSE/Plugins/CosAdaptivePantyhose/settings.ini
SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon.json
SKSE/Plugins/CosAdaptivePantyhose/localization/en.json
SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json
```

完整安装、安全卸载、开发工具和兼容说明位于 GitHub 仓库；PDB 仅属于本地/开发
构建产物。

### 15.2 日志

```text
C:\Users\<用户名>\Documents\My Games\Skyrim Special Edition\SKSE\CosAdaptivePantyhose.log
C:\Users\<用户名>\Documents\My Games\Skyrim Special Edition\SKSE\skse64.log
```

日志中可搜索：

```text
Baseline ready
SKEE: BodyMorph
TESEquipEvent
PostLoad
DataLoaded
PostLoadGame
SKSE Menu Framework
legacy-compatible
newer-api-compatible
[Apply]
safe-uninstall
```

### 15.3 反馈问题时应提供

- 当前袜子名称和 FormKey
- 当前鞋名称和 FormKey
- 当前 profile ID
- 菜单“状态与日志”截图
- `CosAdaptivePantyhose.log` 相关片段
- 是否使用外部 `overrides.json`
- 是否同时启用了旧 AdeptivePantyhose DLL

请附上当前袜子和鞋的名称、FormKey、profile 状态、相关日志片段和外观截图/短视频。

## 验证边界

本手册描述 v2.5.2 当前功能。v2.1.0 的一键安全
卸载已由用户实机确认正常；v2.1.1 完成了菜单布局和脚部状态语义修复。v2.2.0
扩展 Cosplay 数据，v2.3.0 完成版本、通道账本、碰撞索引和生命周期诊断。v2.4.0
增加 SE+AE flatrim 构建、外部 profile 验证索引、Bodystocking 槽位和 Rayzar
诊断证据；v2.4.1 修复 `Sailor_Garter_1` 与五条 Bunny Stocking 的 profile
缺口。v2.5.0 增加产品更名、中文/English 菜单本地化和长文本防裁切布局。
v2.5.1 增加 SKSE Menu Framework 能力探测、旧版核心菜单兼容、晚加载重试和可选
菜单能力降级。v2.5.2 增加显式 RuntimePolicy、本插件 namespace 精确 morph 读取、
Profile 隔离 Override、Candidate Runtime 实际写入门禁、Preview 双字段隔离和
JSON 安全边界。SE 1.5.97 已验收 v2.5.0 核心流程；
v2.5.1 在现有框架 `3.14.0` 路径上的用户实机复测暂未发现问题。v2.5.2、
旧版/较新 API 降级、AE 实机、玩家覆盖跨进程
恢复、HDT-SMP、OAR-IED 和完整视觉矩阵仍需对应环境验证。

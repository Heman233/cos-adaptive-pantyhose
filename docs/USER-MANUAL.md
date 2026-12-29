# Adjustable Pantyhose v2.7.0 beta 用户操作手册

> 适用版本：`2.7.0 beta`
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
7. [设置内的适配档案](#7-设置内的适配档案)
8. [日志与数据页](#8-日志与数据页)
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
功能路径依据 2.5.1 用户实机兼容证明和 2.6.1 静态回归放行；Epic 1.6.678、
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
3. 安装 `Adjustable Pantyhose-v2.7.0-beta.zip`。
4. 启用 `Adjustable Pantyhose`。
5. 确保旧 AdeptivePantyhose 两个提供者保持停用。
6. 启动游戏并读取一个测试存档。

正常启用不需要重新运行 BodySlide；本插件不覆盖身体或袜子网格。

## 3. 快速开始

内置鞋的日常使用：

1. 穿受支持的 Cos 袜子。
2. 穿一双内置 Cosplay 鞋。
3. 打开 `SKSE Menu Framework → Adjustable Pantyhose → 鞋子管理 / Shoe Management`。
4. 在“设置 → 适配档案”中检查当前档案是否为 `cos-caenarvon`。
5. 检查“匹配来源”是否为 `formkey`。
6. 换鞋、换袜或读档后，插件会自动重新求值。

一般不需要每次进菜单调整。只有外部鞋、特殊适配或需要玩家校准时，才需要手动保存。

装备调整页只要当前 profile 有效且丝袜可捕获，就会显示常驻 3D 工作台：

- 穿鞋时显示可捕获的丝袜与鞋壳；当前鞋没有可用鞋壳时仍显示丝袜，穿模提示按钮
  会禁用并说明原因。
- 光脚时可直接用红色笔刷擦除一侧丝袜外观，制作单边袜效果。该修改属于丝袜
  外观层，保存后穿鞋仍然生效；要恢复须再次光脚编辑。
- 穿鞋时编辑当前鞋遮罩，只对该鞋生效。最终显示会合成“丝袜外观层 + 当前鞋层”，
  鞋层的绿色恢复不能解除丝袜外观层的永久隐藏。
- 对称同步默认开启。制作左右不同的单边袜时，请自行取消“对称同步修改”。
- 底部主保存按钮只负责保存与应用，成功后保留当前 3D 页面；“返回装备页”是独立
  按钮，不会自动保存。有未保存遮罩时，返回会先要求确认是否放弃内存草稿。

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

### 4.1 脚部状态与袜子手动角度调整

这一区域包含一个只读状态和一组可调控件：

1. **脚部状态**：由鞋履匹配或已保存的逐鞋校准得到的标准化输入，只读显示。
2. **morph 通道**：profile 计算后的最终滑块值，例如“丝袜角度（NoHeel）”。

脚部状态不是第二个独立滑块，也不会由玩家直接拖动。需要微调外观时使用 morph
通道滑块；拖动后会实时预览该通道的最终值。角度控件下方的“恢复默认值”只使用
当前已验证 Profile 曲线计算出的默认值；它不会把 Preview 前值或当前已应用值伪装成
Profile 默认值，也不会保存。没有可信 Profile 默认值时按钮禁用。“撤销 Morph
预览”仍只恢复本次拖动前的值。

### 4.2 当前实验构建的手动调整与自动校准

内置 profile 没有识别到的外部鞋，或需要玩家覆盖时：

1. 穿好需要校准的袜子和鞋。
2. 调整一个或多个 morph 通道，直到袜子脚背、脚趾和后跟贴合。
3. 点击工作台底部的统一保存按钮。
4. 需要脚型自动贴合时，在设置页打开实验功能并点击“自动学习／校准”。

实验构建不再显示旧版“学习 / 校准”按钮。它已由统一工作台中的角度调整、总保存，
以及设置页的“自动学习／校准”替代；旧的穿模强度、鞋尖强度、脚底残留清理、
“应用 / 恢复默认”和独立“打开手动擦除画布”控件也不进入当前菜单。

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

- “撤销 Morph 预览”只撤销尚未保存的 Morph 预览。
- “撤销当前 Shape 遮罩”只撤销当前 Shape 上一次完整遮罩笔刷拖动，两者不是全局
  撤销系统。
- “保存并关闭”持久化当前校准并关闭菜单。
- 直接关闭菜单仍会撤销未保存的 Morph 预览；已经存在的遮罩草稿不会因此静默删除，
  下次打开菜单仍保留其原始 Profile、鞋袜与 Shape 身份。

### 4.4 当前鞋数据与归档操作

当前鞋的高度覆盖可在装备页单独恢复；日志与数据页还会提供逐鞋归档：

- **恢复**：只移除当前 Profile 下该鞋的高度 Override，回到 Profile／内置值；不会
  混同于删除全部数据。
- **删除全部**：删除当前 Profile 下该鞋的高度、鞋层遮罩、Shape Fit 结果和与该鞋
  关联的调参。共享的光脚 `appearance` 遮罩会保留，因为它不属于某只鞋。

删除只有在该操作涉及的所有文件都成功写入后才报告成功；任一写入或回滚失败会报告
失败，不会把部分结果说成全部删除完成。

### 4.5 鞋子列表

支持：

- 按鞋名或 FormKey 搜索。
- 筛选“全部”“内置”“玩家覆盖”“外部注册”。

### 4.6 3D 工作台、光脚外观与无鞋壳鞋子

3D 工作台顶部会直接显示当前编辑作用层，不需要玩家再选择模式：

- **光脚：正在编辑丝袜外观遮罩**：保存后对当前 profile 与丝袜始终生效，重新
  穿鞋不会恢复已经擦除的网格。
- **已穿鞋：正在编辑当前鞋遮罩**：保存后只对当前鞋生效；绘制时会同时显示
  丝袜外观层的结果，外观层控制的区域不能被当前鞋层修改。

画布默认聚焦鞋壳或丝袜脚部到脚踝的近景正面。左键绘制，右键旋转，中键或
Shift+右键平移，滚轮缩放，“重置视角”恢复默认镜头。没有可用鞋壳时，鞋子显示
选项和“计算穿模提示”不可用；手动隐藏、恢复、撤销、高度预览和保存仍可使用。

工作台顶部同时显示“当前游戏装备”和“草稿所属原始会话”，并列出当前编辑的 Shape
与 topology。切换 Profile、袜子或鞋子不会把旧草稿改绑到新装备：

- 旧会话继续保留原 Profile、鞋 FormKey、Shape 和拓扑；当前装备控件被锁定。
- 保存遮罩只写回草稿所属的原始装备，不会应用到当前新装备。
- 原始几何无法安全确认、Shape 拓扑已变化时，编辑和保存会被锁定，但草稿不会删除。
- 没有未保存草稿时，拓扑或会话变化会自动重建当前工作台；用户也可以先返回并明确
  放弃旧草稿，再从装备页重新打开当前工作台。

外观层始终高于鞋层：外观层已隐藏或强制可见的三角形，鞋层不能解除。清除按钮只清空
**当前 Shape 在本次会话中的遮罩草稿**，不会删除其他 Shape、Profile、Scope 的已保存
数据，也不需要“全局清除”功能。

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
4. 直接调整已经显示出的 profile 通道；当前实验构建不再显示旧“学习 / 校准”按钮。
5. 观察袜子脚背、脚趾、后跟和鞋底。
6. 直接微调“丝袜角度（NoHeel）”或其他 profile 通道，直到外观合适。
7. 点击“保存并关闭”。

插件会记录当前鞋的模型路径。如果之后鞋的 ARMA/NIF winner 改变，菜单会显示资源路径变化。

## 7. 设置内的适配档案

适配档案已并入“设置”页，不再占用顶层侧边栏入口。“鞋子管理 / 日志与数据 / 设置”
是三个平级页面，标签文字使用完整本地化名称，不依赖路径分隔符。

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

## 8. 日志与数据页

用于诊断和数据管理：

- DLL 版本
- SKSE Menu Framework 和菜单 API 版本
- SKEE BodyMorph 是否可用
- baseline 是否有效
- 是否检测到旧 DLL 冲突
- 玩家覆盖和内置数据开关
- 安全卸载模式
- 当前 profile、脚部状态、置信度、解析来源
- 托管 morph 通道
- 鞋履记录：搜索、来源筛选、当前优先排序，以及逐鞋“恢复 / 删除”
- 丝袜 Profile：名称、来源、优先级、验证和当前匹配状态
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

关闭后只暂停受 `builtIn=true` 标记的内置 profile 与内置鞋基线，例如
`cos-caenarvon`。它不会关闭用户自建 Profile，也不会关闭手动遮罩或 Shape Fit。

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

### 9.7 袜子角度自动识别（实验，控件位于鞋子管理页）

“袜子角度自动识别（实验）”已并入袜子手动角度调整工作台，不再设置独立的
“运行时袜鞋适配”大标题。该功能默认关闭，需在设置页手动开启；开启后强度默认
100%，0% 等同于关闭。插件自动读取当前鞋的
`Feet`、玩家平脚参考和已在 `NoHeel=1` 时缓存的袜子平脚形态。该路径已经通过构建
与静态回归，但仍定位为实验性扩展；游戏内视觉和换鞋表现需要本轮构建复验，不表示
所有鞋袜、动画和 Profile 都已获得稳定版支持。

“袜子角度自动识别（实验）”与手动穿模清理是两个独立开关。关闭
`EnableUnknownShoeClipping` 只停用手动遮罩编辑和 Runtime 遮罩应用：保存文件不会
删除，数据归档仍可查看，旧工作台草稿不会被自动丢弃；功能关闭期间工作台保持只读，
重新开启后才能继续编辑和应用。

- 精确读取玩家平脚参考 C 和鞋内目标 Feet B，要求双方顶点/三角面索引对应；
- 袜子平脚形态只在 `NoHeel=1` 时捕获；没有 A_flat、C 或精确拓扑时直接跳过，
  不再回退到旧权重投影或最近面吸附；
- 直接传递 `B-C` 的完整三维位移，并对目标脚模执行逐轮有符号距离 clearance；
- 目标脚模只约束形状，不复制其拓扑、UV、权重或材质；
- 翻转/拉伸门禁仍只收缩对应局部；法线与切线只更新脚部受影响顶点和邻接环，
  避免整条袜子变色；
- 规划在后台线程执行；界面和角色动画可继续操作。装备、强度或拓扑变化后，旧结果
  会被丢弃，只有最新上下文可以应用。
- 高度拖动期间继续写入 SKEE Morph，但运行时求值会被推迟，不会为每个中间值启动
  worker；松开、保存、撤销或恢复默认后，统一从干净基础分区捕获当前 Morph 并
  重新应用一次脚型结果，随后刷新 3D 画布。
- 3D 画布在拖动期间由工作台直接发起最多每 50ms 一次的合并顶点刷新，松开后 80ms
  再执行一次最终刷新。每次 SKEE `ApplyBodyMorphs` 完成后，同一个游戏主线程任务会
  立即读取刚写入的最终顶点并替换画布会话，不再二次排队等待下一帧；这样不重算脚型
  worker，也不会让画布停在拖动开始前的形状。若运行时分区因手动遮罩发生局部细分，
  基础拓扑画布会从细分结果投影原始基础顶点，同时保留当前遮罩草稿的拓扑。只有
  会话身份、Shape 名称和拓扑仍可安全匹配时才原地更新顶点；拓扑变化时如果有草稿，
  草稿保留但编辑与保存锁定，没有草稿时才自动完整重建会话。
- 自动识别区的“恢复默认强度”已替换为“刷新丝袜网格”。该按钮使用打包的干净
  平脚参考重建当前袜子运行时网格，不删除已保存的高度、遮罩或自动识别数据；
  自动学习／校准失败后可先刷新，再重新校准。按钮只要求当前袜子通过 Profile
  验证，因此在光脚拆下鞋子后仍可使用。
- 强制刷新只重建袜子脚部顶点位置，不覆盖现有着色属性；原始法线、切线、副切线
  符号和未变化的袜筒材质输入保持不变，避免刷新后整只袜子变色。
- 如果自动学习／校准尚未结算，点击“刷新丝袜网格”会先撤销这次未保存的校准结果，
  恢复校准前的高度和旧覆盖，再重建干净袜子基础，避免后台事务悬挂或把临时高度
  残留在当前设备。
- 手动角度的“恢复默认值”始终按当前 Profile 与鞋履规则计算，不把玩家保存的手动
  高度当作默认值；保存高度后仍可恢复到 Profile 默认端点。默认值已经生效时，重复
  点击不会再次提交相同 Morph。若自动校准尚未结算，点击“恢复默认值”会先撤销该
  未保存校准并清零脚型会话，再进入纯角度预览，避免后台结果与默认值交错。
- 自动学习／校准和手动刷新会建立新的可逆袜子基础，同时单独保留插件首次接管时的
  原始分区。自动校准在清除 Morph 前先核对运行时策略、SKEE、Profile、鞋袜和安全
  状态；干净基础或临时 Morph 清理失败时会恢复原高度与旧 Override，并结算事务。
  “安全卸载”直接恢复这份原始分区后再清理插件状态，不依赖刷新缓存或当前遮罩拓扑，
  因此连续校准、刷新和细分后仍能恢复接管前状态。
- 同值为 0 的重复“自动学习 / 校准”不会再次执行 BodyMorph；只有高度确实从非零
  变为 0，或当前没有成功脚型结果时，才重新计算一次。
- 按 F1 打开鞋子和角度工作台不会撤销当前运行时贴合；只有真正换装、使用脚型自动
  学习或调整脚型层输入时才进入脚型重算路径。

进入游戏后若直接穿着高跟鞋且尚未缓存平脚形态，自动校准会检查当前 Profile 是否
提供受管理且可达到平脚端点的 `NoHeel` 通道。条件满足时，插件会临时切换该端点，
等待 SKEE 完成 `ApplyBodyMorphs` 后捕获当前袜子的 A_flat，再恢复校准前通道并继续
原有计算；Profile 范围外、输入几何不可信或参考捕获失败时仍会安全停止。同一
Profile 中脚部拓扑一致且 Foot/Toe 权重差不超过 `0.001` 的其他袜子会共享该脚部
缓存。

调整强度后点击 3D 页面唯一主保存按钮；按钮会先提交高度/脚形强度，再保存需要的
手动遮罩，成功后保持页面打开。0% 不会启动后台任务。页面会显示识别到的 `Feet`
分区与顶点数、来源类型、绑定数、局部约束修正和后台/完成状态。缺少鞋内脚模、
玩家参考 C、A_flat 或精确 B/C 拓扑对应时，只停用脚模适配并说明原因。

该扩展只修改插件持有的可逆运行时副本，不覆盖原 NIF/TRI、MO2 配置或存档。
不兼容时停止脚形贴合，高度、手动遮罩、光脚外观和网格清理继续独立工作。

### 9.8 配置目录

点击“打开配置目录”可查看：

在 MO2 虚拟文件系统中，菜单会先通过插件自身的目录句柄解析真实落盘路径，再交给
Windows 资源管理器。因此它打开的是实际模组目录或 `overwrite` 目录，不会把
`Stock Game\Data\...` 这种仅供 MO2 进程使用的虚拟路径直接交给资源管理器。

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

1. 检查工作台、Morph 与卡片草稿；存在未保存内容时要求先继续编辑并保存，或明确
   放弃后卸载。取消不会改变内存或磁盘数据。
2. 回滚未结算校准，并恢复插件首次接管前的原始网格分区。
3. 先将 `SafeUninstallPending=true` 写入 `settings.ini`，确认自动写入已暂停。
4. 清除 `clipping-masks.json` 中的外观层与鞋层遮罩，以及
   `shape-fit-results.json` 中的自动识别结果，并移除可能让旧数据复活的 `.bak`
   恢复副本；只有磁盘写入成功后内存状态才会清空。
5. 收集本插件已知的全部 morph 通道，对当前玩家逐个清零并延迟刷新模型。

任一步持久化失败都会报告“安全卸载未完成”，自动写入保持暂停，且不会继续执行后续
Morph 清理。旧遮罩或旧脚型结果不会只因为磁盘文件已被部分改写就被误报为卸载成功。

如果当前运行时属于保留的 `candidate-init-only` 等级，普通 Morph/Preview 门禁
仍然生效，但本节的 Safe Uninstall 安全清理写入不受普通门禁影响。发布包中的
`1.7.104` 当前使用 `static-compatible`，允许普通写入。

该操作：

- 删除插件生成的手动遮罩（包括共享外观层）和 Shape Fit 结果缓存。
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
2. 备份活动 `overrides.json` 与 `clipping-masks.json`（若存在）。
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
3. 恢复对应 `overrides.json`。若退回 v2.6.0，还需恢复
   `clipping-masks.json.bak`，或保留 v2.6.0 时代的遮罩副本；schemaVersion 4
   不会被 v2.6.0 读取，但不会修改 NIF、TRI、Profile 或存档。
4. 运行 `selfcheck` 和 `audit`。
5. 确认 DLL/baseline/profile winner。

## 13. 常见问题

### 13.1 菜单中没有本插件

检查：

- 插件版本是否为 v2.7.0。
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

这是默认安全状态。直接调整已验证 Profile 的通道并保存，或使用设置页的
“自动学习／校准”建立待保存的脚型结果。

### 13.6 模型路径已变化

当前鞋的 ARMA/NIF winner 与注册时不同。重新检查资源覆盖，必要时重新保存校准。

### 13.7 调整后直接关闭菜单，值又恢复

直接关闭会撤销未保存的 Morph 预览；需要持久化时点击对应保存按钮。未保存的手动遮罩
草稿不会因此被静默删除，重新打开后仍保留其原始装备身份。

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

本手册描述 v2.7.0 当前功能。v2.1.0 的一键安全
卸载已由用户实机确认正常；v2.1.1 完成了菜单布局和脚部状态语义修复。v2.2.0
扩展 Cosplay 数据，v2.3.0 完成版本、通道账本、碰撞索引和生命周期诊断。v2.4.0
增加 SE+AE flatrim 构建、外部 profile 验证索引、Bodystocking 槽位和 Rayzar
诊断证据；v2.4.1 修复 `Sailor_Garter_1` 与五条 Bunny Stocking 的 profile
缺口。v2.5.0 增加产品更名、中文/English 菜单本地化和长文本防裁切布局。
v2.5.1 增加 SKSE Menu Framework 能力探测、旧版核心菜单兼容、晚加载重试和可选
菜单能力降级。v2.5.2 增加显式 RuntimePolicy、本插件 namespace 精确 morph 读取、
Profile 隔离 Override、Candidate Runtime 实际写入门禁、Preview 双字段隔离和
JSON 安全边界。v2.6.0 加入统一 3D 袜鞋调整页、实时高度预览、手动遮罩笔刷、
局部四等分、默认对称修改和底部单按钮联合保存。v2.6.1 将画布改为常驻工作台，
支持无鞋壳鞋子、光脚丝袜外观层、单边袜编辑、脚部近景回退和 schemaVersion 4
分层遮罩迁移。SE 1.5.97 已验收 v2.5.0 核心流程；v2.5.1 在现有框架 `3.14.0`
路径上的用户实机复测暂未发现问题。v2.6.1 新增的常驻画布、光脚外观层与分层
遮罩、旧版/较新 API 降级、AE 实机、玩家覆盖跨进程
恢复、HDT-SMP、OAR-IED 和完整视觉矩阵仍需对应环境验证。v2.7.0 的自动 Feet
捕获、来源到目标绑定、局部鞋壳修正与统一保存也仍需游戏内换鞋、读档和动画回归。

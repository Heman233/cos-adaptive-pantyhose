# 通用袜履自适应适配 v2.0 更新计划

> 立项日期：2026-12-04  
> 状态：v2.2.0 将默认鞋袜支持扩展到当前全部活跃 Cosplay 系列；等待用户实机复测  
> 内部工程名：Hosiery Foot Adaptation（HFA）  
> 目标版本：`2.0.0`  
> 当前稳定基线：`1.1.0`  
> 首要运行目标：Skyrim SE `1.5.97`

## 0. 执行结果（2026-12-04）

M0-M4 与 M6 的静态交付已完成：

- v2 profile schema、领域模型和兼容矩阵已落盘。
- v1 baseline 已转换为内置 `cos-caenarvon` profile。
- v1 overrides 可无损读取，并迁移为多通道 schema v2。
- 通用多通道、任意滑条名/方向、附加槽位和 profile 优先级已接入。
- 玩家校准、FormKey、资产指纹、关键词、显式保底和未解析链路已实现。
- 菜单显示只读脚部状态、逐通道预览、profile 页和未知鞋策略。
- profile 校验、导入/导出、迁移、解析和只读几何检查 CLI 已实现。
- v2.2.0 扫描 1471 条 Cosplay ARMO，默认支持扩展为 184 条袜子记录和 109 双鞋；
  40 个 active 袜子资产对全部存在 NoHeel。

M5 的 SE 1.5.97 Release 构建已完成；实际游戏生命周期与视觉矩阵等待用户实机执行。
AE 仍为架构保留、未构建和未验收状态。

## 1. 立项结论

`1.x` 的核心价值是对 Cos 袜子与已知鞋履进行高置信度、可校准的精确适配；限制是能力
依赖手工白名单，不能自然覆盖其他袜包、其他鞋履和不同 BodySlide morph 命名。

`2.0` 不放弃 Cos 白名单，而是把它降级为一个“官方高精度 profile”。新的核心应当：

```text
装备快照
→ 袜子 profile 声明可用 morph 通道
→ 鞋履解析器给出脚部状态和置信度
→ 映射曲线计算各 morph 权重
→ 在游戏线程中合并并应用
```

本计划的重点不是复制 Nexus 166958 的“有鞋/无鞋二状态”，而是借鉴其通用配置思路，
再补上我们已有的精确匹配、校准、持久化、读档重算和诊断能力。

为避免 v2 同时承担产品改名和 MO2 安装迁移风险，内部使用 HFA 名称，公开 Mod
文件夹和 `CosAdaptivePantyhose.dll` 在 v2.0 保持不变；通用品牌化留给后续独立决策。

## 2. 产品目标

### 2.1 v2.0 必须完成

1. 将核心从单一 `NoHeel` 扩展为可配置的多 morph 通道。
2. 支持不同袜包使用不同滑条名、方向、阈值和范围。
3. 支持按袜子记录、ARMA 或资产模型选择 profile。
4. 支持 `kCalves` 和配置内的额外腿部/自定义槽位。
5. 保留精确 FormKey 匹配作为最高置信主路径。
6. 增加“资产指纹、几何推导、关键词/名称、用户校准”等多级鞋履解析。
7. 未知鞋默认不静默猜测；必须显示原因，并允许用户校准或选择显式保底策略。
8. 将现有 31 条袜子、25 双鞋、光脚 `defaults.noheel=1.0` 和全部玩家覆盖迁移到
   v2，不得回归。
9. 保留换鞋、换袜、脱鞋、脱袜、读档、新游戏和菜单预览后的可靠重新求值。
10. 提供 profile 检查、鞋履分类和映射预览工具。
11. 增加可诊断的置信度、来源和解析链路，避免“匹配上了但不知道为什么”。
12. 建立 v1→v2 数据迁移和回滚路径。

### 2.2 延后项

- NPC、随从和生物支持。
- 随从框架“全脱再全穿”后的可靠恢复。
- AE `1.7.x` 和 VR 运行时。
- 运行期逐帧扫描或任意 NIF 实时解析。
- 自动删除、覆盖或重写其他 UI/BodySlide 资产。
- 多款袜子提供者同时写同一 morph 时的自动仲裁。

### 2.3 多运行时策略

- v2.0 先稳定 Skyrim SE `1.5.97`。
- 架构必须避免写死 SE-only ABI，保留 SE+AE 双运行时路径。
- AE `1.6.x` 可在核心稳定后建立构建目标；没有 AE 实机环境时只能标记
  `build-only / runtime unverified`，不得宣称兼容。
- NPC 不作为 v2.0 发布门禁；进入 v2.1 候选。

## 3. 核心设计

### 3.1 领域对象

| 对象 | 职责 |
|---|---|
| `EquipmentSnapshot` | 当前鞋子、袜子、腿部槽位和已穿戴 ARMO/ARMA |
| `StockingProfile` | 声明适用袜子、槽位、morph 通道和状态映射 |
| `MorphChannel` | 单个 BodySlide 滑条名、范围、默认值、方向 |
| `ShoeResolver` | 返回鞋履类型、脚部状态、来源和置信度 |
| `FootState` | 标准化脚部状态，优先使用连续 `heelElevation` |
| `ResolvedAdaptation` | 最终各 morph 通道的绝对目标值 |
| `ActorState` | 上次装备快照、上次写入值和未解析原因 |
| `UserOverride` | 玩家校准的鞋履状态或通道值，独立持久化 |

### 3.2 鞋履解析顺序

```text
玩家校准
> 精确 FormKey/EditorID
> ARMA/NIF winner 指纹
> 鞋内 Feet/鞋壳几何推导
> 明确的关键词或步态配置
> profile 指定的显式保底策略
> 未解析：不猜值
```

每个结果至少包含：

- `source`：manual、formkey、asset、geometry、keyword、fallback、unresolved
- `confidence`：0.0–1.0
- `heelElevation`：标准化脚部状态
- `reason`：可读解析原因
- `warnings`

### 3.3 脚部状态

内部使用连续值，避免把鞋硬分成两类：

```text
0.0 = 光脚/完全平脚
0.25 = 低跟
0.5 = 中跟
1.0 = 高跟
```

袜子 profile 决定该状态映射到哪些 morph 和数值。自定义鞋允许超出该范围，但必须由
用户显式校准。

### 3.4 Profile 分层

```text
玩家游戏内校准
> 用户导入 profile
> 内置官方 profile
```

`profile` 是数据，不要求重编 DLL。建议布局：

```text
Data/SKSE/Plugins/CosAdaptivePantyhose/
├─ settings.ini
├─ overrides.json
└─ profiles/
   ├─ cos-caenarvon.json
   ├─ user-learned.json
   └─ custom-<name>.json
```

为兼容现有安装，v2.0 继续读取旧 `baseline.json`，并在内存中转换为
`cos-caenarvon` profile；迁移成功后再选择性输出 v2 profile。不得直接删除旧文件。

### 3.5 Morph 通道

单个通道建议包含：

```json
{
  "name": "NoHeel",
  "min": -3.0,
  "max": 2.0,
  "default": 1.0,
  "reverse": false,
  "states": {
    "barefoot": 1.0,
    "flat": 1.0,
    "mid": 0.5,
    "high": 0.0
  }
}
```

还需支持：

- 多个通道同时生效。
- 某个通道可禁用或使用 `null` 表示“不管理”。
- 线性或分段映射。
- 保留通道原始默认值，避免把“未管理”误当成零。
- 写入前记录自己拥有的 namespace/key。

### 3.6 未知鞋策略

当前实现默认策略：`manual_required`。

- 保留当前总体 morph，避免未知鞋导致外观突然跳变。
- 直接显示已验证 profile 的全部通道。
- 不自动猜高跟或平底值；未调整时不自动写入。
- 用户拖动后进入预览，保存后形成逐鞋覆盖。

可选策略：

- `unresolved_no_write`：不自动适配，但保留手动校准入口
- `treat_as_flat`
- `treat_as_high`
- `preserve_last`：仅用于用户明确选择，不作为默认。

## 4. 运行时设计

### 4.1 触发源

- `TESEquipEvent` 的鞋、袜和配置腿部槽位。
- `kPostLoadGame`。
- `kNewGame`。
- 菜单打开和保存后的重新求值。
- 一次短延迟复核，用于处理同一帧内的连续装备变化。

### 4.2 执行策略

- 事件先置脏，不在事件回调内直接修改游戏对象。
- 统一 marshal 到 SKSE Task。
- 同一 actor 的多次请求合并。
- 默认使用延迟 `UpdateModelWeight`。
- 菜单预览可提供即时刷新模式，但不能把即时刷新设为所有换装的默认策略。
- 禁止 task 自重排形成同帧密集循环。

### 4.3 Actor 范围

- v2.0 只处理玩家。
- 数据结构不得把 Actor 写死为单例，给 v2.1 NPC 留下扩展点。
- NPC 支持进入 backlog，不在本版本验收中。

## 5. 菜单与诊断

### 5.1 当前状态

- 当前袜子、鞋和 profile。
- 标准化脚部状态。
- 解析来源和置信度。
- 管理中的 morph 通道及当前值。
- 未解析原因和下一步操作。

### 5.2 用户操作

- 学习当前鞋。
- 选择平底、低跟、中跟、高跟或自定义高度。
- 调整单个 morph 通道。
- 预览、撤销、保存并关闭。
- 恢复内置值或删除玩家校准。
- 导入、检查和切换 profile。

### 5.3 诊断输出

每次求值记录：

```text
stocking profile
shoe resolution source + confidence
heelElevation
per-channel before / target / applied
unknown / warning reason
```

## 6. 工具链

### 6.1 Profile 扫描器

扩展现有生成器，扫描当前 profile winner 的袜子 NIF/TRI：

- 识别可用 morph 名称和形状。
- 生成候选 `StockingProfile`。
- 不自动猜测鞋履分类。
- 输出 validation warnings。

### 6.2 鞋履分类器

优先复用 `adeptive-pantyhose-fit` 的 NIF 几何能力：

- 读取鞋内 `Feet` 和鞋壳。
- 推导脚跟高度、鞋底参考平面和脚掌姿态。
- 输出 `heelElevation`、置信度和证据。
- 缺少 `Feet`、有效权重或可识别鞋壳时输出 `unsupported`。

所有分类结果必须带静态证据；静态结果不能替代实机外观验收。

### 6.3 验证入口

建议新增或封装：

```text
profile check
profile resolve <FormKey>
shoe classify <NIF>
profile export
profile import
```

保持现有 `generate-cos-adaptive-baseline.cmd` 和
`build-cos-adaptive-pantyhose.cmd` 可用，避免 v2 开发打断当前构建链。

## 7. 里程碑

### M0：立项与契约冻结

交付：

- 本更新计划。
- v2 profile schema 草案。
- v2 行为兼容矩阵。
- Nexus 166958 对照结论。

完成条件：

- 明确精确匹配、通用 profile、未知鞋策略和 NPC 边界。
- 评审并冻结 v2 必须保持的 v1 行为。

### M1：领域模型与 v1 迁移

交付：

- `EquipmentSnapshot`、`FootState`、`MorphChannel`、`StockingProfile`。
- 旧 baseline 内存转换器。
- 旧 overrides 加载与迁移测试。

完成条件：

- 不接新 UI 的情况下，Cos 包行为与 v1.1.0 完全等价。
- 31 条袜子、25 双鞋和光脚映射数据测试通过。

### M2：通用 profile 引擎

交付：

- 多 morph 通道。
- 任意滑条名、方向、阈值和槽位。
- profile 导入、校验和诊断。

完成条件：

- 至少两份使用不同滑条名/方向的测试 profile 同时可解析。
- 未管理通道和未知字段不会静默破坏数据。

### M3：鞋履解析器

交付：

- FormKey、资产指纹、校准和未解析链路。
- 几何分类器的只读输出协议。
- 置信度和来源报告。

完成条件：

- 平底、高跟、光脚、未知和外部鞋分别有独立测试。
- 未知鞋默认不写高跟值。
- 不发生同名/同 morph 多提供者静默覆盖。

### M4：菜单、迁移和工具闭环

交付：

- 新状态页与鞋履学习流程。
- 逐通道预览/保存。
- profile 扫描、检查、导入、导出。
- v1→v2 迁移报告。

完成条件：

- 现有 `overrides.json` 中的 `[COCO] Bride Shoes I` 等用户数据无损迁移。
- 失败迁移保留原文件、`.bak` 和可回滚报告。

### M5：运行时兼容与双运行时评估

交付：

- 完整装备顺序与读档矩阵。
- SE 1.5.97 Release 构建与实机回归。
- SE+AE 架构检查；若可用则生成 AE build-only 产物。

完成条件：

- 无新增 crash log。
- 不逐帧扫描，无同帧 task 循环。
- 内存/更新行为没有可复现的性能退化。
- 未经 AE 实机验证不得标记 AE ready。

### M6：v2.x 发布

交付：

- 稳定包、PDB、profile、迁移说明和回滚包。
- 更新 HANDOFF、README、fixlog 和验证矩阵。

发布门禁：

- 所有 P0/P1 测试通过。
- 当前 MO2 winner、冲突和维护文档一致。
- 用户明确授权后才覆盖活动安装。

## 8. 验收矩阵

### 8.1 Cos 回归

- 179 条 active Cosplay 袜子记录识别。
- 5 条 pending Bunny 不误命中。
- 101 条高跟映射为高跟状态。
- 8 条平底映射为平底状态。
- 光脚应用 profile 的光脚值。
- 外部未注册鞋不猜值。
- 已知外部鞋可由玩家学习并持久化。

### 8.2 通用能力

- `NoHeel` profile。
- 反向 `Heel` profile。
- 多通道 profile。
- 不同滑条范围。
- 额外腿部槽位。
- flat、high、unknown profile 分支。

### 8.3 生命周期

- 先穿鞋后穿袜。
- 先穿袜后穿鞋。
- 只脱鞋。
- 只脱袜。
- 换鞋。
- 换袜。
- 读档。
- 新游戏。
- 进程退出后重新启动并读档。
- 菜单预览、撤销、保存并关闭。

### 8.4 数据与兼容

- v1 baseline 转换。
- v1 overrides 无损失迁移。
- schema 版本不匹配时拒绝写入并保留原文件。
- 旧 AdeptivePantyhose DLL 冲突仍被检测。
- 不与其他 BodyMorph 提供者形成双重写入。

## 9. 风险与控制

| 风险 | 控制 |
|---|---|
| 不同 profile 的 morph 语义相反 | 每个通道显式声明方向和范围 |
| 多个插件写同一 morph | 冲突检测、命名空间、只管理自己的贡献 |
| 未知鞋被错误分类 | 默认不猜、置信度、游戏内学习 |
| NIF 几何误判 | 输出证据；低置信结果不自动采用 |
| profile 过度灵活导致坏数据 | schema、范围校验、导入 dry-run |
| 频繁换装造成高频模型更新 | 脏标记、任务合并、默认延迟刷新 |
| v1 overrides 丢失 | 迁移前备份、原子写入、可回滚 |
| AE/VR ABI 差异 | 分运行时构建与实机验证，不凭编译成功宣称支持 |

## 10. 变更与回滚

- 源码、schema 和发行包继续使用 `_agent\backups\` 精确备份。
- 采用新 schema 前保留旧 `baseline.json` 和 `overrides.json`。
- 迁移失败自动恢复旧文件并记录原因。
- v2 不使用不可逆的存档迁移。
- 当前活动 MO2 模组只在用户明确授权后替换。
- 回滚到 v1.1.0 时恢复 DLL、PDB、baseline 和原 overrides。

## 11. 首批实施顺序

1. 编写并评审 v2 schema 与领域模型。
2. 把 Cos baseline 转为内置 profile，同时保持 v1 行为。
3. 引入通用 `MorphChannel` 和 `FootState`。
4. 建立 FormKey/校准解析器。
5. 接入几何分类器和 profile 扫描器。
6. 更新菜单、迁移和诊断。
7. 执行 SE 生命周期矩阵。
8. 再决定 AE 与 NPC 版本。

## 12. 当前明确排除

- v2.0 不做 NPC 自动适配。
- v2.0 不解析任意鞋 NIF 的实时几何。
- 不使用“任意 kFeet 鞋等于高跟”的保底逻辑。
- 不通过 MO2 priority 解决大小写资产冲突。
- 不修改原始袜子 NIF/TRI、ESP/ESL 或存档。

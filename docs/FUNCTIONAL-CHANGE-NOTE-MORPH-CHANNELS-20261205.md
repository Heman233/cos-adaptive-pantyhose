# 功能变更说明：混合整合包袜履兼容、多通道 Morph 与自动发现

> 日期：2026-12-05  
> 目标项目：Cos 专属自适应丝袜；活动安装 `2.3.0`，阶段 A 工程候选 `2.4.0`  
> 文档状态：阶段 A 已实施，等待静态门禁汇总与候选部署授权  
> 证据边界：Nexus 评论、本地记录与当前 winner 资产静态检查；尚未新增实机验证

## 0. 给接手 Agent 的结论

本次变更的核心不是“支持更多高跟鞋”，而是把适配对象真正扩展到其他袜子包，并修正一个错误前提：

```text
脚部角度 morph 不一定叫 NoHeel。
兼容条件是袜子资产存在可验证的平脚/高跟端点，
而不是存在一个固定名称的滑块。
```

现有 v2 profile 已经允许任意 `channels[].name` 和多通道，因此核心运行时不需要重写成另一套框架。负责计划的 Agent 应重点完成：

1. 让所有检测、索引、诊断和测试按真实 morph 名工作。
2. 对非 `NoHeel` 资产和 UBE 多滑块资产建立可验证 profile。
3. 补齐当前 Cosplay 连体袜的槽位与 FormKey 缺口。
4. 对共享通道、缺失端点和第三方资产转换设置明确门禁。
5. 让兼容数据支持“绝大多数整合包”的长期目标，而不是只支持 Cos 包。

### 0.2 阶段 A 实施结果

- 删除菜单和临时校准中对 `NoHeel` 的隐式补通道；`NoHeel` 只保留在 v1 迁移、
  旧账本清理和内置 Cos profile。
- 多通道仍在一个求值任务中提交、撤销和清理。
- 内置 profile 增加 10 个 `kModMisc1` Bodystocking FormKey。
- 新增 profile SHA256 验证索引；运行时只自动采用 `verified` profile。
- Rayzar 普通款标记 unsupported，鞋袜一体款标记 high-risk 共享碰撞，不修改原资产。
- 阶段 C AutoProbe、AE、NPC 和全量 UBE 转化没有进入本阶段。

### 0.1 本次合并后的产品目标

产品定位应从“Cos 丝袜补丁”升级为：

> 面向混合服装整合包的自适应袜履兼容层：自动发现、多通道、可预览、冲突可诊断、卸载安全。

兼容性不能只靠继续硬编码 `NoHeel` 以外的滑块名。已知名称进入可更新目录，未知资产由离线
AutoProbe 根据实际几何生成候选 profile；运行时仍使用经过验证的确定性配置。

## 1. 评论与本地证据

### 1.1 Nexus 评论证据

Mod `166958` 评论区出现了以下可复用事实：

- BHUNP Cosplay Basics 转换使用 `HighHeel`，没有 `NoHeel`。
- Cosplay 资产可能使用 `Heel` 或 `NoHeel`，方向也可能相反。
- UBE 资产需要同时调整 `HiHeelz_CBBE` 和 `HiHeelz_CBBE_to_UBE`。
- 评论中还出现过 `HighHeelz_CBBE`、`MiscHeelsEins_CBBE` 等命名。
- 作者回复明确说明：不一定需要 `NoHeel`，关键是模型同时具有平脚和高跟状态。

评论去重数据：

```text
D:\iniRePather-Skyrim\output\playwright\nexus-comments\comments-consolidated.json
```

### 1.2 当前代码事实

- [profile schema](D:/iniRePather-Skyrim/_agent/workspaces/CosAdaptivePantyhose/schemas/profile.schema.json:58) 的通道名是任意非空字符串。
- [v2 契约测试](D:/iniRePather-Skyrim/_agent/workspaces/CosAdaptivePantyhose/tests/test_v2_contract.py:77) 已覆盖 `Heel` 反向通道和双通道 profile。
- [CosAdaptive.cpp](D:/iniRePather-Skyrim/_agent/workspaces/CosAdaptivePantyhose/src/CosAdaptive.cpp:1205) 会按 profile 声明的槽位处理装备变化。
- 内置 `cos-caenarvon` 使用 `NoHeel` 只是该数据集的当前选择，不是全局协议。

## 2. 必须实现的功能变更

| ID | 优先级 | 功能变更 | 验收结果 |
|---|---|---|---|
| CHANNEL-01 | P0 | 解除 `NoHeel` 名称绑定 | 只有 `Heel` / `HighHeel` 的有效袜子可建立 profile |
| CHANNEL-02 | P0 | 同 profile 支持多个必需通道 | UBE 双滑块可同步写入、撤销和清理 |
| SLOT-01 | P0 | 补齐连体袜的 `kModMisc1` 槽 | 10 个只占 `slot48` 的 Cosplay 连体袜可命中 |
| DISCOVERY-01 | P0 | 从 winner NIF/TRI/OSD 提取真实角度通道 | 输出名称、shape、端点、方向和影响网格 |
| PROFILE-01 | P1 | 外部袜子 profile 注册 | FormKey/EditorID/资产键 + 实际通道可注册 |
| COLLISION-01 | P1 | 共享 morph 碰撞诊断 | `Heel` 同时影响袜子和鞋时给出阻断或警告 |
| TEST-01 | P1 | 非 `NoHeel` 与多滑块 fixture | schema、profile 校验和应用计划全部通过 |
| AUTO-01 | P1 | 离线扫描 NIF/TRI/OSD 并生成候选 profile | 新袜子包无需手写 JSON 即可得到高置信候选 |
| COMPAT-01 | P1 | 可独立更新的兼容数据库 | CBBE 3BA、BHUNP、UBE 常见 profile 可增量发布 |
| UX-01 | P1 | 一键扫描与兼容性报告 | 顾客看到已验证/需确认/不支持及原因 |
| PLATFORM-01 | P0 | AE 1.6.x 同功能支持 | 不得仅依赖 SE 1.5.97 宣称覆盖多数整合包 |
| NPC-01 | P1 | NPC 同功能支持 | 至少达到两个竞品的公开能力基线 |

### 2.1 CHANNEL-01：不得硬编码 `NoHeel`

适用于运行时 profile、资产检查、菜单文字、日志和测试。

要求：

- `NoHeel` 可以作为旧数据兼容默认值，但不能作为所有袜子的兼容判据。
- 判断顺序应为：

```text
当前 profile 所需通道
→ 在 winner 资产的 shape morph 列表中存在
→ 平脚和高跟端点可区分
→ 映射方向可验证
→ 才判定 compatible
```

- `has_noheel=false` 只能说明缺少该特定 morph，不能单独说明资产不可适配。
- `adeptive-pantyhose-fit` 的 `has_noheel` 仍保留其原用途：只服务于原始 AdeptivePantyhose 资产构建，不能当作通用第三方袜子兼容扫描结果。

### 2.2 CHANNEL-02：多通道必须原子联动

一个 profile 可以声明多个通道。内部 `heelElevation` 仍使用统一语义：

```text
0.0 = 平脚/光脚端点
1.0 = 高跟端点
```

每个通道独立映射到实际 morph 值。示例：

```json
{
  "channels": [
    {
      "name": "HiHeelz_CBBE",
      "min": -1.0,
      "max": 1.0,
      "points": [
        { "heelElevation": 0.0, "value": 0.0 },
        { "heelElevation": 1.0, "value": 1.0 }
      ]
    },
    {
      "name": "HiHeelz_CBBE_to_UBE",
      "min": -1.0,
      "max": 1.0,
      "points": [
        { "heelElevation": 0.0, "value": 0.0 },
        { "heelElevation": 1.0, "value": 1.0 }
      ]
    }
  ]
}
```

上述数值是结构示例，不是已验证的 UBE 最终映射。执行 Agent 必须先测量实际端点，不得直接复制。

验收：

- 换鞋时所有通道在同一求值任务中更新。
- 换袜或脱袜时所有本插件拥有的通道一起撤销。
- 多通道中任一必要通道缺失时，不进入伪兼容状态。

### 2.3 SLOT-01：修正 Bodystocking 槽位覆盖

当前内置 profile 的 selector 只有 `kCalves`。Cosplay Basics 的 28 个 `aCPB_SB*` Armor 中，有 10 个只占 `slot48`，即 `kModMisc1`。

要求：

- 给对应 profile 增加 `kModMisc1`。
- 补齐以下 FormKey 或提供等价且经过测试的资产键匹配：

```text
[Caenarvon] Cosplay Basics.esp|000B96
[Caenarvon] Cosplay Basics.esp|000B98
[Caenarvon] Cosplay Basics.esp|000C4C
[Caenarvon] Cosplay Basics.esp|000C4E
[Caenarvon] Cosplay Basics.esp|000D1C
[Caenarvon] Cosplay Basics.esp|000D1E
[Caenarvon] Cosplay Basics.esp|000D7E
[Caenarvon] Cosplay Basics.esp|000D80
[Caenarvon] Cosplay Basics.esp|000F07
[Caenarvon] Cosplay Basics.esp|000F08
```

该修复属于 profile 数据问题，不需要重写 C++ 匹配器。

### 2.4 DISCOVERY-01：按实际角度端点发现通道

检查工具至少报告：

- 资产路径和 VFS winner。
- shape 名称。
- 脚部顶点数和 Foot/Toe 权重覆盖。
- 全部候选 morph 名，不只搜索 `NoHeel`。
- 每个候选通道在平脚/高跟端点的值。
- 滑块方向。
- 该通道是否同时作用于鞋、身体或其他服装 shape。
- 结论：`verified`、`ambiguous` 或 `unsupported`。

候选名称可以包含：

```text
NoHeel
Heel
Heels
HighHeel
HighHeelz_CBBE
MiscHeelsEins_CBBE
HiHeelz_CBBE
HiHeelz_CBBE_to_UBE
```

名称只能用于缩小搜索范围，不能单凭名称判定兼容。必须以 shape 顶点变化和端点方向确认。

### 2.5 PROFILE-01：外部袜子注册

配置文件注册是本次必须支持的路径：

```text
stockingKeys
stockingEditorIds
stockingAssetKeys
slots
channels
shoeRules
```

游戏内“一键学习当前袜子”不属于当前核心修复。若计划执行方希望加入，应作为独立 UI/持久化需求，不得和 profile schema 支持混在同一验收项中。

### 2.6 COLLISION-01：共享通道检查

BodyMorph 是 actor 级写入。若 `Heel`、`NoHeel` 或其他通道同时存在于袜子和鞋子多个 shape 上，写入该通道会同时改变这些网格。

要求：

- 资产索引记录通道影响的 shape。
- profile 校验发现“袜子必需通道同时驱动鞋子”时报告碰撞。
- 未明确选择替代通道或接受联合变形前，不自动启用该 profile。
- 同帧同时装备袜子和鞋时，碰撞判断必须在同一候选快照中完成。

### 2.7 AUTO-01：自动发现“兼容滑块”，但不盲猜

自动识别必须在离线或用户主动扫描阶段完成，不建议每次换装时实时解析 NIF。

扫描流程：

```text
读取 winner NIF/TRI/OSD
→ 找到带 Foot/Toe 权重的袜子 shape
→ 枚举全部 morph
→ 比较平脚/高跟端点的顶点位移
→ 判断脚踝、足弓、后跟、脚尖俯仰和方向
→ 检测需要联动的多个通道
→ 检查是否同时影响鞋子或身体
→ 输出 verified / ambiguous / unsupported 与置信度
```

顾客体验：

- `verified`：自动生成 profile，可直接启用。
- `ambiguous`：显示候选通道和预览，要求顾客确认。
- `unsupported`：不写入，并显示缺少角度端点、方向不明或碰撞原因。

资产索引应以模型路径、SHA、ARMA/ARMO、shape 签名和 morph 几何签名为键；FormKey
只能作为其中一层选择器。整合包装载顺序或轻量插件 FormID 变化时，不应要求重新人工配置。

### 2.8 COMPAT-01 / UX-01：兼容数据库与顾客便利

兼容数据库必须与 DLL 解耦：

- 每个服装包或身形族一个 profile。
- 常见命名作为发现提示，不作为最终判据。
- CBBE 3BA、BHUNP、UBE 分别维护端点依据。
- UBE 保留全部必需通道，不只取一个主滑块。
- profile 更新不要求重新编译 DLL。
- 菜单或独立工具提供“扫描当前 modlist”和兼容性报告。

### 2.9 同类模组比较

当前公开资料：

- [153619](https://www.nexusmods.com/skyrimspecialedition/mods/153619)：`3.0.6`；
  SE 1.5.97 冻结在 `3.0.2`，AE 持续更新；玩家和 NPC；数据驱动规则；
  明确说明鞋履没有自动检测，也没有 `NoHeel` 以外的逐袜 profile 框架宣传。
- [166958](https://www.nexusmods.com/skyrimspecialedition/mods/166958)：`1.2.0`；
  SE/AE 1.6.1170；玩家/NPC；配置高跟和平脚滑块名、方向、阈值和槽位；
  公开配置以两个滑块名为中心，不强调逐袜 profile、多通道碰撞或安全账本。

| 能力 | 153619 | 166958 | 本项目候选 |
|---|---|---|---|
| SE 1.5.97 | 支持 | 支持 | 支持 |
| AE 1.6.x | 支持 | 支持 | 待完成 |
| NPC | 支持 | 支持 | 待完成 |
| 任意通道名 | 数据驱动可配置 | 高跟/平脚名称可配置 | 原生任意名称 |
| 多通道联动 | 公开规则模型未强调逐袜方案 | 未作为核心能力 | 原生支持 |
| 逐袜子 profile | 未强调 | 否 | 是 |
| 资产键/模型指纹选择 | 计划加强 NIF 路径 | 主要按槽位 | 是 |
| 共享通道碰撞诊断 | 有同名冲突警告 | 未强调 | 是 |
| 安全卸载账本 | 有严格手动流程 | 可能残留滑块状态 | 是 |
| 游戏内菜单 | 未强调 | 未强调 | 是 |
| 自动发现兼容通道 | 否 | 否 | 目标能力 |
| 生态与实机覆盖 | 最成熟 | 较大 | 较弱 |

结论：

- 当前架构确有差异化优势，但不能据此宣称整体领先。
- 要覆盖多数整合包，AE 和 NPC 的平台能力、真实资产覆盖量比继续增加名称分支更重要。
- 自动发现若做成“高置信离线 profile + 运行时确定性应用”，会成为对两个竞品的明确优势。
- 153619 已计划 NIF 路径和 Walk-Mesh 同步，窗口不会永久存在。

## 3. 本地候选处理结论

| 候选 | 现状 | Agent 动作 |
|---|---|---|
| Phoenix Soul、Sangria | 已在内置 profile 中，含 `NoHeel` | 保留；补运行时回归 |
| Cosplay Basics Bodystocking | 三个实际 winner 均有 `NoHeel`；10 个变体槽位漏配 | 执行 SLOT-01 |
| Rayzar `ML_Stockings`、`ML_HeelStockings` | 有 `Heel` 和 `NoHeel`；占 `kFeet` | 建外部 profile；鞋袜一体款走 COLLISION-01 |
| H2135、BDOR Rosa、ELLE Mageali、Melodic Sweet Romance、Dark Elf Blader | 抽查未见高跟角度通道 | 不因缺少 `NoHeel` 自动拒绝，但当前仍需资产 morph 构建 |
| `【纹身包】纹身丝袜` | SlaveTats 覆盖，不是 ARMO | 排除 |
| NPC/随从专用袜子 | 当前插件只处理玩家 | 延后到 NPC 独立任务 |

## 4. 测试与验收门禁

### 4.1 静态验收

- `NoHeel`、`Heel`、`HighHeel` 三类单通道 profile 均可通过 schema 和资产索引验证。
- UBE 双通道 fixture 的所有通道均存在且方向一致。
- 只有 `NoHeel` 缺失、但 `Heel` 或 `HighHeel` 端点有效时，不报 unsupported。
- 所需通道缺失、方向不可判定或共享碰撞未解决时，必须报 `ambiguous/unsupported`。
- SLOT-01 的 10 个 FormKey 均可通过 `kModMisc1` 命中。
- `adeptive-pantyhose-fit` 仍只对原始目标资产派生 `NoHeel`，不得被改写为通用 morph 生成器。
- AutoProbe 对相同资产重复扫描得到稳定结果，并能区分单通道与 UBE 双通道。
- 兼容数据库可独立增加 profile，不要求重编译 DLL。
- 大量未知 morph 名称不会导致误写；名称、端点和碰撞任一不明确时均保守处理。

### 4.2 实机验收

- 光脚、平底、低跟、中跟、高跟端点。
- `Heel` 正向 profile 和 `NoHeel` 反向 profile。
- UBE 双通道同步变化。
- 袜→鞋、鞋→袜、同帧袜+鞋。
- 多通道撤销后不残留。
- 读档、换场景、重开进程。
- 若通道也影响鞋子，确认鞋子形变是否可接受；不可接受则阻断交付。
- AE 和 NPC 若纳入对应阶段，必须分别在目标运行时和实际 Actor 上验收，不能由 SE
  玩家测试外推。

静态通过不能写成实机通过。

## 5. 阶段边界与明确不做

- 不按 morph 名称自动猜测方向或数值。
- 不把任何名称中含 `Heel` 的 morph 自动视为有效通道。
- 不用 `adeptive-pantyhose-fit` 直接改写无关服装包资产。
- 不自动为 H2135、BDOR、ELLE 等缺少角度端点的资产伪造 morph。
- 不在单次提交中同时完成通道修复、AutoProbe、AE、NPC 和全量资产转化；必须分阶段。
- NPC、AE、UBE 全套转化和游戏内袜子学习 UI 属于产品路线，不得混入
  `CHANNEL-01`/`SLOT-01` 的最小修复提交。
- VR 仍不在当前阶段。
- 未获单独授权，不修改活动 MO2 profile、模组资产、DLL 部署或存档。

## 6. 关联文件

- 全局规则：[AGENTS.md](D:/iniRePather-Skyrim/AGENTS.md:123)
- 执行 Skill：[SKILL.md](D:/iniRePather-Skyrim/.agents/skills/adeptive-pantyhose-update/SKILL.md:60)
- 总计划：[COMMENT-REVIEW-OPTIMIZATION-PLAN.md](D:/iniRePather-Skyrim/_agent/workspaces/CosAdaptivePantyhose/docs/COMMENT-REVIEW-OPTIMIZATION-PLAN.md:185)
- 项目交接：[HANDOFF.md](D:/iniRePather-Skyrim/_agent/workspaces/CosAdaptivePantyhose/HANDOFF.md:615)
- 事故记录：[05-FIXLOG.md](D:/iniRePather-Skyrim/_agent/05-FIXLOG.md:3452)
- 评论证据：[comments-consolidated.json](D:/iniRePather-Skyrim/output/playwright/nexus-comments/comments-consolidated.json)

本轮规则修改备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-morph-name-rule-20261205
```

## 7. 建议执行顺序

```text
阶段 A：兼容核心正确性
CHANNEL-01 → SLOT-01 → DISCOVERY-01
→ CHANNEL-02 / TEST-01 → PROFILE-01 → COLLISION-01

阶段 B：平台基线
PLATFORM-01（AE）→ NPC-01

阶段 C：客户便利与规模兼容
AUTO-01 → COMPAT-01 → UX-01

每阶段：静态门禁 → 候选部署授权 → 实机矩阵 → 再进入下一阶段
```

## 8. 可直接转交的任务说明

请接手 CosAdaptivePantyhose 的合并变更：目标是“混合整合包自适应袜履兼容层”，不是继续堆叠固定滑块名。先读本文件和现有总计划，按阶段执行。

第一阶段完成兼容核心：不得把 NoHeel 当作唯一名称；从 winner NIF/TRI/OSD 读取实际 morph、shape、平脚/高跟端点和方向，所有必需通道写入同一 profile；补齐 Cosplay Bodystocking 只占 kModMisc1 的 10 个 FormKey/槽位；增加共享 morph 碰撞诊断、schema/profile fixture 和 Rayzar 注册评估。

第二阶段补齐竞品基线：推进 AE 1.6.x 和 NPC，避免仅凭 SE 玩家版宣称覆盖多数整合包。

第三阶段完成客户便利：实现离线 AutoProbe，以几何变化和端点验证生成 verified/ambiguous/unsupported 候选；建立可独立更新的 CBBE 3BA、BHUNP、UBE 兼容数据库；提供一键扫描当前 modlist 和清晰报告。禁止运行时按名称盲猜，禁止把 adepative-pantyhose-fit 当作通用 morph 生成器，禁止一次提交混合多个阶段。

每次修改前备份并记录回滚点；先静态验证，再申请候选部署授权；不要修改活动安装、MO2 排序或存档。每阶段完成后汇报改动文件、测试结果、未完成的实机项、碰撞风险、竞品差距和下一步。

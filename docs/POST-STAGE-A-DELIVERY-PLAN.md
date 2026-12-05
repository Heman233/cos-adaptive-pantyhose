# 阶段 A 后续交付计划：平台基线、规模兼容与客户便利

> 历史计划入口：AE 1.6.x 构建支持已在 `2.4.0` 实现；NPC、AutoProbe、
> 兼容数据库和 VR 日后再议。当前发布状态以 `V2.4.0-RELEASE-REPORT.md` 和
> `RUNTIME-COMPATIBILITY.md` 为准。

> 计划日期：2026-12-05  
> 当前活动安装：`Cos专属自适应丝袜-v2.3.0`  
> 阶段 A 候选：`2.4.0`，静态门禁通过，未部署  
> 源码仓库：`https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose`  
> 阶段 A 代码提交：`26093ccf1793aea73ebb4583fe12fb508909434b`  
> 产品目标：面向混合服装整合包的自适应袜履兼容层  

## 1. 计划结论

阶段 A 已完成真实多通道、外部 profile 验证、Bodystocking 槽位和共享碰撞门禁的
静态实现。后续不能立即增加更多固定滑块名，也不能一次完成 AE、NPC、AutoProbe 和
全量身形兼容。交付顺序固定为：

```text
阶段 A 实机闭环
→ 阶段 B-AE：精确 AE 版本支持
→ 阶段 B-NPC：Actor 隔离与批量性能
→ 阶段 C-AUTO：离线几何发现
→ 阶段 C-COMPAT：独立兼容数据库
→ 阶段 C-UX：一键扫描与客户报告
```

本计划与下一 Agent 指令作为其后的独立文档提交保存。每个箭头都是独立授权门；
前一阶段未获得用户实机确认时，不进入下一项。

## 2. 当前基线与冻结边界

### 2.1 当前事实

- 活动 MO2 模组仍为 v2.3.0，v2.2.0 保持停用。
- 阶段 A 候选 v2.4.0 已构建，`51/51` 静态与产物测试通过。
- LIFE-S01～S12 和阶段 A 追加的 8 个实机场景仍为 pending。
- 当前源码仓库 `main` 与 `origin/main` 一致，工作树干净。
- 未修改活动 DLL、MO2 排序、游戏文件或存档。
- 阶段 A 构建产物、哈希和静态证据以
  [STAGE-A-REPORT.md](STAGE-A-REPORT.md) 为准。

### 2.2 不可回退的产品原则

1. 运行时只自动采用 `verified` 且 SHA256 匹配的 profile。
2. `NoHeel` 只是旧数据和内置 Cos profile 的通道，不是通用名称。
3. 实际通道、端点、方向和共享影响必须来自当前 VFS winner 的 NIF/TRI/OSD 证据。
4. 缺任一必需通道、方向不明、端点不可区分或共享碰撞未解决时，不自动写入。
5. 多通道必须作为同一 profile 的一次原子求值提交、撤销和清理。
6. 运行时不实时解析任意 NIF；离线发现结果必须转化为确定性 profile/索引。
7. `adeptive-pantyhose-fit` 只派生原始 AdeptivePantyhose 的 `NoHeel`，不用于改写
   无关服装包。
8. 未获单独授权，不部署候选、不修改活动模组、MO2 排序、DLL、游戏文件或存档。

## 3. 明确不在本计划内

- VR 支持。
- 不在阶段 B/C 顺手实现全量 UBE/BHUNP 资产转化。
- 不修改原始 NIF/TRI/ESP/ESL 来伪造兼容。
- 不用任意 morph 名称自动猜方向或端点。
- 不把 AutoProbe 结果在换装时实时计算。
- 不以 SE 玩家测试外推 AE 或 NPC 结果。
- 不因静态测试通过而宣称任何实机矩阵通过。

## 4. 版本与发布节奏

以下版本号为规划占位，实施前需在对应阶段入口再次确认：

| 阶段 | 建议版本 | 发布内容 |
|---|---|---|
| A | `2.4.0` | 兼容核心、profile 验证、Rayzar 诊断证据 |
| B-AE | `2.5.0` | 精确 AE 1.6.x 目标构建与实机支持 |
| B-NPC | `2.6.0` | Actor 隔离、批量事件、跨读档清理和性能门禁 |
| C-AUTO | `3.0.0-alpha.1` | 离线 AutoProbe、verified/ambiguous/unsupported |
| C-COMPAT | `3.0.0-alpha.2` | 可独立更新的身形/资产兼容数据库 |
| C-UX | `3.0.0` | 一键扫描、客户报告和最终集成 |

版本号不能复用：已部署版本始终保留为独立回滚点。

## 5. 阶段 B0：阶段 A 实机闭环

### 5.1 入口条件

- 用户明确授权部署 v2.4.0 候选。
- 游戏和 MO2 关闭后完成活动模组、`overrides.json`、`settings.ini`、
  `state.json` 和 profile 备份。
- 新候选使用独立 MO2 模组目录，原 v2.3.0 停用保留。

### 5.2 门禁

1. 安装后运行 `selfcheck --json`、`audit --json` 和 `source`。
2. 确认 DLL、baseline、profile、verification index、settings 和 overrides winner。
3. 完成 LIFE-S01～S12。
4. 完成 STAGE-A-S01～S08。
5. 收集日志、最终 channel 集合、截图和 crash 状态。
6. 用户确认外观、跨读档、安全卸载和性能可接受。

### 5.3 交付

- `docs/STAGE-A-RUNTIME-REPORT.md`
- 实机证据目录：`evidence/runtime-stage-a/`
- 用户确认记录和回滚点

阶段 A 未通过时，不启动 AE 开发构建。

## 6. 阶段 B-AE：Skyrim AE 精确版本支持

### 6.1 目标

新增至少一个用户指定、可精确识别和可实机验证的 Skyrim AE 1.6.x 构建。不得用
“支持 1.6.x”概括未测试的多个 ABI。

### 6.2 B-AE.1 平台适配

工作项：

- 将当前硬编码 SE 1.5.97 检查拆成明确运行时代码路径。
- 建立 SE 与 AE 独立 CMake preset、构建目录和产物名称。
- 通过 CommonLibSSE-NG 与 Address Library 支持目标 AE ABI。
- 启动日志打印精确 runtime version、Address Library 和 SKSE 版本。
- 不允许一个二进制静默加载到不匹配运行时。
- SE 和 AE 分开发布 ZIP、PDB 和 SHA256。

主要文件预计：

- `CMakeLists.txt`
- `CMakePresets.json`
- `src/main.cpp`
- `src/pch.h`
- `src/CosAdaptiveVersion.h.in`
- `tools/package_dist.ps1`
- `tests/test_release_artifact.py`
- 新增 AE 构建/发布脚本及测试

静态门禁：

- SE 与 AE 干净构建分别成功。
- 每个产物只允许其目标 runtime。
- DLL/PDB/ZIP 文件版本、日志、包名一致。
- SE 原 51+ 测试不回归。
- AE 新增平台契约测试通过。

### 6.3 B-AE.2 实机验证

单独授权部署 AE 候选后验证：

- SKSE 加载、DataLoaded、SKEE BodyMorph、菜单注册。
- 内置 profile、barefoot、flat、high heel。
- 换袜、换鞋、同帧装备、读档、新游戏、跨进程。
- 安全卸载和已知提供者冲突暂停。
- 无新增 crash、卡死或持续任务。

### 6.4 B-AE 完成条件

- 用户明确确认目标 AE 版本通过。
- 报告中写明精确 exe 版本，不得写成泛化“AE ready”。
- 未完成 NPC 时不进入 NPC 实现。

## 7. 阶段 B-NPC：Actor 隔离、批量事件与性能

### 7.1 目标

在不污染玩家状态、不逐帧轮询、不进行全 Actor 扫描的前提下，为 NPC/随从提供与
玩家版同等的 profile 应用和清理能力。

### 7.2 状态模型

新增独立 `ActorMorphState`，至少包含：

```text
Actor identity
live reference / handle
selected profile id
last applied channels
generation
pending-event flag
last evaluation source
```

要求：

- 玩家状态保持现有单玩家路径，不被 NPC map 覆盖。
- NPC 状态按 Actor 隔离；同 FormID 的不同实例不得错误共享可变句柄。
- 每 Actor 同一批次只保留一次最终求值意图。
- 不保存裸长生命周期 Actor 指针。
- unload、disable、delete、cell change、load game、new game 都有状态清理路径。

### 7.3 跨读档证据门禁

先验证 SKEE NPC morph 是否持久化到存档。不得先假设“不写存档就一定无残留”。

- 如果不持久化：证明读档后 loaded NPC 重新求值且旧状态不可见。
- 如果持久化：增加版本化 SKSE co-save 账本，记录本插件拥有的 Actor/channel，
  并在读档、卸载和安全清理时撤销。
- co-save 账本必须版本化、原子读取、损坏时保守禁用 NPC 自动写入。

### 7.4 事件与刷新

- 扩展装备事件，只处理 profile 追踪槽位。
- 玩家与 NPC 共用解析核心，不共用可变 Actor 状态。
- 事件按 Actor 合并，再按有界批处理队列执行。
- 禁止固定 sleep、逐帧轮询和无限延迟任务。
- 模型更新请求每 Actor 每批次最多一次。

### 7.5 性能门禁

以下为暂定门槛，阶段入口先记录基线且门槛不得在结果出来后下调：

- 50 个装备事件的批处理 p95 不超过 1ms。
- 单批求值最大耗时不造成可感知卡顿。
- 10 分钟 100 NPC 换装/脱装 soak 中，状态和队列不持续增长。
- Actor unload 后对应状态归零；重复 cell 切换后内存不单调上升。
- 每 Actor 无持续逐帧任务。
- 无新增 crash、无限更新或明显帧时间恶化。
- 任何性能门槛失败都阻止 NPC 候选部署。

### 7.6 NPC 实机矩阵

- 单个 NPC、多个 NPC 同帧换装。
- 随从换鞋、换袜、脱装、跨 cell。
- NPC 与玩家同时穿不同 profile。
- 读档、新游戏、重启读档。
- 删除 profile 后安全卸载。
- NPC disable/delete/unload 后无残留。
- 战斗、移动和 HDT-SMP 场景。
- 至少 10 分钟压力测试。

AE 与 NPC 必须分开提交、候选包、部署授权和用户确认。

## 8. 阶段 C-AUTO：离线 AutoProbe

### 8.1 目标

从当前 VFS winner 的袜子资产离线发现真实脚部角度端点，生成可审计的 profile 候选，
不在换装时解析 NIF。

### 8.2 扫描流程

```text
读取 winner NIF/TRI/OSD
→ 识别带 Foot/Toe 权重的袜子 shape
→ 枚举全部 morph
→ 提取 0/max 位移和实际端点
→ 判断脚踝、足弓、后跟、脚尖俯仰和方向
→ 检查多通道联动
→ 检查鞋、身体、其他服装的共享影响
→ verified / ambiguous / unsupported + 置信度与原因
```

### 8.3 判定规则

- `verified`：全部必需通道存在，平脚/高跟端点可区分，方向一致，无未解决碰撞。
- `ambiguous`：存在候选通道，但端点、方向、共享影响或通道组合需要人工确认。
- `unsupported`：缺少目标 shape、有效 Foot/Toe 权重、端点数据或稳定几何依据。

输出：

- 候选 profile JSON，默认先保持 `enabled=false`
- profile SHA256 与 verification index
- 受影响袜子、鞋和身体 shape
- 置信度和可复现证据引用
- 同类资产稳定排序和哈希去重

`ambiguous` 只能预览，不能自动启用；`unsupported` 不生成运行 profile。

## 9. 阶段 C-COMPAT：可独立更新兼容数据库

### 9.1 数据包边界

兼容数据库与 DLL 解耦，单独版本化。建议结构：

```text
compat/
  schema/
  cbbe-3ba/
  bhunp/
  ube/
  packs/
  evidence/
```

每个 pack 至少包含：

- 数据 schema 和 pack 版本
- 目标身形/资产族
- VFS 资产键、模型路径、SHA256、ARMA/ARMO 选择器
- shape/morph 签名
- 全部必需 channel bundle
- 端点、方向、共享影响和碰撞处理
- profile SHA256 和 verification status
- 来源、生成工具版本和创建时间

### 9.2 更新与运行时

- 新兼容 pack 不要求重编译 DLL。
- 运行时加载 pack 后重新验证 schema、profile hash 和 verification index。
- pack 冲突、旧版本、hash 漂移或缺失依赖时保守禁用。
- 支持逐包启用、回滚和独立发布。

### 9.3 初始覆盖目标

首批只要求每类至少一个经过真实资产和实机验证的 pack：

- CBBE 3BA
- BHUNP
- UBE，含所有必需联动通道

不得把“目录中存在一个 profile”写成“全量支持”。

## 10. 阶段 C-UX：一键扫描与客户报告

### 10.1 CLI 入口

新增只读扫描入口，例如：

```text
hfa-profile-tool scan-modlist --profile "<MO2 profile>" --output "<report.json>"
```

行为：

- 只扫描袜履相关 ARMO/ARMA、模型 winner 和已配置资产根。
- 使用 winner 与 SHA 缓存，不扫描整个 `mods` 目录中的无关服装。
- 输出机器可读 JSON 和用户可读摘要。
- 支持中断恢复和确定性排序。
- 不修改活动模组、插件、网格或 MO2 配置。

### 10.2 报告

每个候选显示：

- 袜子名称、FormKey、资产键
- `verified` / `ambiguous` / `unsupported`
- 置信度
- 检测到的 channels 和方向
- 缺失项、共享碰撞和阻断原因
- 可执行建议

### 10.3 应用流程

```text
扫描
→ 报告
→ 用户选择候选
→ preview
→ 明确确认
→ 生成/导入 profile
→ 更新 verification index
→ 菜单重新载入
→ 实机验证
```

运行时不因“扫描成功”自动启用 profile。

## 11. 通用阶段交付物

每个阶段必须交付：

1. 精确修改文件清单。
2. 新增/修改 schema、fixture 和迁移说明。
3. 干净构建产物、PDB、ZIP、SHA256。
4. 实际静态测试分子/分母。
5. 静态门禁通过证据。
6. 未完成实机项。
7. 碰撞风险、受影响 shape 和阻断状态。
8. 与 153619、166958 的剩余差距。
9. 备份目录、manifest 和回滚点。
10. 是否满足进入下一阶段的判断。

## 12. 每阶段执行顺序

```text
读取交接文档
→ 只读取证
→ 精确备份
→ 最小实现
→ 静态测试
→ 干净构建
→ 修改/测试/产物汇报
→ 申请候选部署授权
→ 部署后 selfcheck/audit/source
→ 实机矩阵
→ 用户确认
→ 下一阶段
```

禁止在一个提交中混合：

- Stage A 补丁和 AE。
- AE 和 NPC。
- NPC 和 AutoProbe。
- AutoProbe 和原生资产改写。
- 兼容数据库和 DLL 强制重编译。

## 13. 部署与回滚协议

### 13.1 部署前

- 关闭游戏和 MO2。
- 备份当前活动模组目录、`overrides.json`、`settings.ini`、`state.json`、
  profiles、verification index 和 compat packs。
- 新建独立候选模组目录或使用经授权的原生 MO2 安装链。
- 记录 modlist、插件排序和目标 winner。

### 13.2 部署后

- `selfcheck --json`
- `audit --json`
- `source` 核对全部运行文件 winner
- 启动日志和 crash log 检查
- 实机矩阵

### 13.3 回滚

- 停用失败候选，重新启用上一已验证模组。
- 恢复 active overrides/settings/state 和 relevant profiles。
- NPC 阶段若已写入 Actor morph，先运行安全清理并确认日志，再切换版本。
- compat pack 可逐包回滚，不要求回滚 DLL。
- 记录回滚原因、winner 和用户可见结果。

## 14. 风险登记

| 风险 | 等级 | 控制 |
|---|---|---|
| AE 1.6.x ABI 碎片化 | 高 | 只支持精确测试版本，分开发布，不静态外推 |
| NPC Actor 状态串扰 | 高 | FormID + 实例身份、独立 state、generation |
| NPC morph 跨存档残留 | 高 | 先做持久化实验；必要时 co-save 账本并安全清理 |
| 批处理导致卡顿 | 高 | 每 Actor 合并、队列上限、p95 和 soak 门禁 |
| AutoProbe 名称误判 | 高 | 几何端点、方向和共享影响优先，名称仅作提示 |
| 共享鞋/身体变形 | 高 | high-risk/ambiguous 阻断自动写入 |
| 兼容数据库与当前 VFS 漂移 | 中 | winner + SHA + shape signature 重新验证 |
| 扫描全量 modlist 过慢 | 中 | 限定袜履资产、缓存、增量恢复 |
| 文档重写导致安全边界丢失 | 中 | 单一事实源和阶段报告链接 |
| 过度宣称竞品领先 | 高 | 只报告已验证能力和剩余差距 |

## 15. 竞品差距关闭标准

| 能力 | 153619 | 166958 | 本项目关闭阶段 |
|---|---|---|---|
| SE 1.5.97 | 成熟 | 支持 | A |
| AE 精确版本 | 已支持 | 已支持 | B-AE |
| NPC | 已支持 | 已支持 | B-NPC |
| 任意 channel 与多通道 | 部分 | 有限 | A |
| 逐袜 profile | 未强调 | 否 | A |
| 共享碰撞阻断 | 有警告 | 未强调 | A |
| 离线真实端点发现 | 未公开 | 未强调 | C-AUTO |
| 独立身形兼容数据库 | 未强调 | 未强调 | C-COMPAT |
| 一键 modlist 扫描报告 | 否 | 否 | C-UX |

只有对应阶段的实机证据和用户确认完成后，才可更新“已支持”。

## 16. 建议工作量

以下仅为实施估算，不含等待用户实机测试的时间：

| 阶段 | 开发与静态验证 |
|---|---:|
| B-AE | 3–5 人日 |
| B-NPC | 4–7 人日 |
| C-AUTO | 5–8 人日 |
| C-COMPAT | 3–5 人日 |
| C-UX | 2–4 人日 |

实际工期受 AE 版本、目标网格数量、NPC 持久化结论和用户测试反馈影响。

## 17. 下一阶段入口

下一步不是直接开发 AE，而是：

1. 用户授权阶段 A v2.4.0 候选部署。
2. 完成 LIFE-01 12 场景和阶段 A 8 场景。
3. 用户确认阶段 A。
4. 才进入 B-AE。

可直接交给下一个 Agent 的执行指令见
[NEXT-AGENT-HANDOFF-PROMPT.md](NEXT-AGENT-HANDOFF-PROMPT.md)。

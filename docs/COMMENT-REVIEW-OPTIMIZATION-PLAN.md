# Cos 专属自适应丝袜：评论区问题复盘与优化计划书

> 计划日期：2026-12-05  
> 状态：P0 已静态实现；阶段 A 兼容核心正在形成 `2.4.0` 候选；实机待授权  
> 当前活动版本：`2.3.0`（保留停用回滚点 `2.2.0`）  
> 阶段 A 候选：`2.4.0`  
> 首要运行目标：Skyrim SE `1.5.97`  
> 当前 profile：`中配着色器 - SexLab P+ 测试`

## 0. 执行摘要

本项目已经实现评论区中多数高价值能力：未知鞋不写入、平底鞋与光脚状态、换鞋/换袜
重新求值、多 morph 通道、逐鞋校准、资产指纹、JSON 容错、原子保存和一键安全卸载。
当前 MO2 环境中旧 AdeptivePantyhose 提供者已停用，VFS 中没有旧 DLL，Community
Shaders、OAR-IED、RaceMenu 与本地插件可同时加载。旧 22/22 计数只属于历史
v2.2.0 报告；当前测试数量与结果必须以阶段 A 报告为准。

本计划不建议重做这些已完成功能。下一阶段应集中处理以下五类问题：

1. 构建产物的版本字符串与包版本不一致，影响问题报告和回归判断。
2. 任意多通道 profile 的卸载安全尚未持久化“曾经写过的通道”。
3. 缺少鞋/袜 morph 名称碰撞检查；自定义 `Heel` profile 可能同时改变大量鞋网格。
4. 同帧装备和网格尚未 attach 就应用 morph 的时序风险尚未实机隔离。
5. 当前“关键词”规则只匹配 EditorID/名称，不支持 KID 分发的真实
   `BGSKeyword`。

首个门槛应先完成 P0 的版本可信度、卸载安全和 morph 冲突检查，再决定是否进入
attach-ready 调度重构、KID 关键词和 NPC 支持。

2026-12-05 实施进度：`REL-01`、`SAFE-01`、`MORPH-01/02`、`CONF-01` 已进入
活动 `2.3.0`；`LIFE-01` 已完成事件诊断和矩阵模板，但跨读档、同帧与视觉结果仍待
用户实机执行。阶段 A 进一步增加 profile 验证索引、CHANNEL/SLOT/Rayzar 证据与
TEST-A，不把静态通过写成实机通过。

## 1. 证据基础

### 1.1 Nexus 评论范围

| Mod | 分页 | 页面显示数 | DOM 去重数 | 主要问题 |
|---|---:|---:|---:|---|
| Adaptive Pantyhose 153619 | 8 页 | 272 | 273 | SE/AE ABI、多 DLL、CS/OAR-IED、OBody、平底鞋、穿脱顺序、网格 attach、卸载残留 |
| Automatic Stocking Adaptation 166958 | 4 页 | 92 | 95 | 平底鞋强制高跟、穿脱顺序、多滑条 UBE、BodySlide 预设、JSON 阈值、Debug DLL |

差异来自置顶或页面计数口径。两个评论区的全部分页均已遍历，原始正文、作者和时间
保存在：

```text
D:\iniRePather-Skyrim\output\playwright\nexus-comments\comments-consolidated.json
```

评论只作为症状和用户需求来源；具体兼容结论必须回到源码、当前 profile、winner、
日志和实机行为复核。

### 1.2 当前本地状态

| 项目 | 当前证据 |
|---|---|
| MO2 profile | `中配着色器 - SexLab P+ 测试` |
| 本地插件 | `Cos专属自适应丝袜-v2.3.0` 已启用；`v2.2.0` 停用 |
| DLL winner | `Cos专属自适应丝袜-v2.3.0\SKSE\Plugins\CosAdaptivePantyhose.dll` |
| 旧提供者 | 两个旧 Adeptive 模组均停用，VFS 中旧 DLL 为 `not-found` |
| Automatic 166958 | 未安装 |
| OBody / RaceMenu Portraits | 未安装 |
| Community Shaders | 已安装并启用，SKSE 日志为 `loaded correctly` |
| OAR-IED / RaceMenu | 已安装并启用，SKSE 日志为 `loaded correctly` |
| 最近运行 | 加载 179 条袜子、109 双鞋、2 条玩家覆盖 |
| 崩溃 | 最新 crash 早于本地插件本次运行，本次无新增 crash |
| 静态测试 | 阶段 A 候选 `2.4.0`：`51/51 PASS`；旧 22/22 仅为历史 |

### 1.3 已确认的本地缺陷

包文件与 SKSE 资源版本是 `2.2.0`，但当前 DLL 的 ASCII 版本字符串和运行日志仍显示：

```text
CosAdaptivePantyhose v2.0.0 loading
```

该缺陷已由 `REL-01` 修复；活动 `2.3.0` 的活动安装不再使用旧 `2.0.0` 字符串。
此处保留为历史问题记录，不能继续描述当前候选状态。

## 2. 目标、边界与成功标准

### 2.1 本计划必须完成

1. 构建产物、SKSE 资源、运行日志、菜单和文档显示同一版本。
2. 安全卸载能清除当前及历史使用过的全部本插件 morph 通道。
3. 根据当前 VFS winner 生成鞋/袜 morph 名称碰撞报告。
4. 对同帧装备、不同穿脱顺序和首次装备建立可重复运行时矩阵。
5. 防止已知 morph 提供者与本地插件同时自动写入。
6. 为真实 KID/BGSKeyword 支持建立 schema、解析和验证契约。
7. 将评论中的高频问题转为 FAQ、示例 profile 和可诊断错误。

### 2.2 本计划不直接包含

- NPC/随从支持。
- AE/VR 实机认证。
- UBE/BHUNP 默认数据打包。
- 运行期逐帧解析任意 NIF。
- 自动修改原始袜子 NIF/TRI、ESP/ESL 或存档。
- 多插件写同一 morph 时的自动数值仲裁。
- 重新设计品牌、安装结构或 UI 视觉体系。

NPC、UBE/BHUNP 和 AE/VR 如仍有需求，应分别立项，不能作为本次 P0 修复的顺带产物。

## 3. 工作主线

### 3.1 发布版本可信度

目标：任何用户只上传一份日志，就能确认实际加载的 DLL、数据、profile 和安装来源。

实施项：

- 清理并全量重建 Release，定位 DLL 内仍嵌入 `2.0.0` 的构建链原因。
- 保留单一版本来源；构建脚本生成版本资源、日志字符串和包名。
- 新增产物级测试：直接扫描 DLL，不接受仅检查源码字符串。
- 日志启动行增加：
  - 插件版本
  - 运行版本
  - baseline schema 与条目数
  - active profile 数量
  - 当前配置目录
- 菜单“状态与日志”显示相同版本信息。

验收：

- `CMakeLists.txt`、`meta.ini`、DLL 文件版本、DLL 内字符串、运行日志和菜单全部一致。
- 从干净构建目录重复构建两次，版本输出一致。

### 3.2 Morph 安全与卸载闭环

目标：多通道能力不降低卸载安全性，也不静默改变无关鞋袜网格。

实施项：

- 新增持久化 `AppliedChannelLedger`，建议写入独立 `state.json`，记录本插件曾管理的
  通道名和首次/最近使用时间。
- 安全卸载清理集合取以下并集：
  - 当前 profile 通道
  - 全部已加载 profile 与 overrides 通道
  - 当前快照通道
  - 内存中的 last-applied 通道
  - 持久化历史通道
- 生成 `asset-morph-index.json`，记录当前 VFS winner 中各鞋资产可响应的 morph 名称。
- `hfa-profile-tool` 增加通道碰撞检查，输出：
  - 通道名
  - 受影响鞋资产
  - 是否有意设计
  - 风险等级和建议
- 菜单对当前 profile 显示“可能与鞋共享的通道”。
- 扩展已知提供者检测到旧 `_SE`、`_SE_Log`、`_AE`、`_AE_Log` 和已确认的
  Automatic 166958 DLL 文件名；未知第三方仍明确标记“无法自动仲裁”。

当前静态检查结果：

- 34 个唯一内置鞋资产均可解析 NIF/TRI。
- 2 个鞋资产带 `NoHeel`：`Gala_TPBoots_1`、`bunny_boots_1`；二者均为高跟，
  当前高跟端点写入 `NoHeel=0.0`，未观察到主动形变。
- 26 个鞋资产带 `Heel`。若自定义 profile 写入 `Heel`，存在改变鞋壳的高风险。

验收：

- 删除一个曾使用的自定义多通道 profile、重启游戏并读档后，安全卸载仍能清除其通道。
- 检查工具能识别上述 2/34 与 26/34 案例。
- 内置 `cos-caenarvon` profile 不被误报为高风险。
- 已知提供者同时启用时，本地插件暂停自动写入并给出明确原因。

### 3.3 装备生命周期与同帧就绪

目标：不依赖固定穿脱顺序，不在网格尚未就绪时固化错误 morph 基准。

实施项：

- 建立最小实机矩阵：
  - 袜→鞋
  - 鞋→袜
  - 同帧袜+鞋
  - 同帧袜+鞋+脚趾甲/共享 morph 网格
  - 换鞋、换袜、只脱鞋、只脱袜
  - 读档、新游戏、重启后读档
- 在事件日志中增加装备前后快照和最终求值状态。
- 先通过测试确认是否存在错误基准快照，再决定是否引入 attach-ready/逐网格调度。
- 若必须重构，优先验证可用的网格 attach 事件或稳定的模型更新回调，不使用无限延迟、
  逐帧轮询或固定毫秒猜测。

验收：

- 所有顺序得到同一最终 morph 集合和数值。
- 首次装备、同帧装备和脚趾甲/共享通道无悬浮、闪退、初始不生效或永久错误基准。
- 无新增 crash log，无持续逐帧任务。

### 3.4 规则扩展与真实关键词

目标：解决不同鞋包、KID 分发的关键词和资产指纹之间的可解释优先级。

实施项：

- 新增 `equipmentKeywords`，读取鞋履实际 `BGSKeyword` 集合。
- 保留现有 `keywordRules` 作为兼容的名称/EditorID token 规则，但文档改名以避免歧义。
- 解析顺序明确为：

```text
玩家校准
> FormKey
> 资产指纹
> BGSKeyword / KID
> 名称 token
> 显式保底
> 未解析不写入
```

- 增加 KID 示例 INI 和单测样例，不要求用户通过 xEdit 手改插件。
- 不得把 `NoHeel` 当作唯一角度滑块名。必须从当前 NIF/TRI/OSD 读取实际
  shape/morph 名并验证平脚/高跟端点与方向；`Heel`、`HighHeel` 和
  `HiHeelz_CBBE`/`HiHeelz_CBBE_to_UBE` 等多滑块组合都可能是正确通道。
- 只有目标袜子确实拥有全部必需 morph target 时，才允许把新的身形/鞋包标记为
  兼容；单一同名滑块不存在不等于资产不可适配。

验收：

- 同一资产但不同 KID 标签的两双鞋可解析为不同状态。
- 未安装 KID 时不报错，FormKey/资产指纹路径继续工作。
- 名称 token 规则迁移无行为回归。
- fixture 至少覆盖 `NoHeel`、`Heel`、`HighHeel` 和 UBE 双通道；
  `NoHeel` 缺失但有效角度端点存在时不得误报 unsupported。

### 3.5 用户诊断与文档

目标：把评论中的“看不懂滑块名、不知道自己是否兼容、不知道版本”转化为自检步骤。

实施项：

- 增加“兼容性自检”章节：
  - BodySlide 滑条名
  - 袜子基础姿态
  - 鞋是否有同名 morph
  - 当前 profile 和匹配来源
  - 是否启用旧 DLL
- 提供单通道、多通道、反向 `Heel`、Zap/裁剪和逐鞋覆盖示例。
- 增加一页 FAQ，直接回答平底鞋、穿脱顺序、UBE/BHUNP、NPC、卸载残留和日志提交。
- 发布包加入简短 changelog；完整历史仍维护在项目 fixlog。
- 消除内置 profile 与包内 profile 同 ID 导致的启动 warning，或将 warning 明确标为
  “内置转换副本被包内文件替换”。

验收：

- 新用户无需阅读源码即可判断“袜子和鞋是否兼容”。
- 每个评论高频问题都能在 FAQ 中找到原因、检查和回滚步骤。
- 用户手册、README 和发行说明不复制冲突的完整规则。

## 4. 里程碑

| 里程碑 | 内容 | 预计工作量 | 完成条件 |
|---|---|---:|---|
| M0 证据冻结 | 评论分类、当前 profile、源码风险和验收矩阵 | 0.5 人日 | 本计划获批，P0/P1/P2 范围冻结 |
| M1 版本可信度 | 修复 DLL 版本字符串，产物级测试，日志增强 | 0.5–1 人日 | 所有版本来源一致 |
| M2 安全闭环 | 持久化通道账本、碰撞索引、已知提供者检测 | 2–3 人日 | 静态测试和故障注入通过 |
| M3 生命周期 | 穿脱顺序、同帧、读档矩阵；必要时 attach-ready | 1–2 人日开发 + 实机 | 所有顺序结果一致，无新 crash |
| M4 规则与文档 | BGSKeyword/KID、FAQ、多通道示例、changelog | 1–2 人日 | 规则测试和文档一致性通过 |
| M5 候选发布 | Release、PDB、ZIP、哈希、部署计划和回滚 | 0.5–1 人日 + 用户实机 | P0 全通过，活动安装切换获明确授权 |
| M6 条件立项 | NPC、UBE/BHUNP、AE/VR | 另立计划 | 不以“顺便实现”进入本次发布 |

总估算：约 6–10 人日，不含用户实机时长和条件性 NPC/身形开发。

## 5. 优先级任务清单

| ID | 优先级 | 任务 | 交付物 | 验收 |
|---|---|---|---|---|
| REL-01 | P0 | 修复 DLL 内 `2.0.0` 字符串 | 一致版本构建 | DLL 扫描、日志、菜单、包名一致 |
| SAFE-01 | P0 | 持久化 applied-channel ledger | `state.json` 与迁移测试 | 删除 profile/重启后仍可安全卸载 |
| MORPH-01 | P0 | 生成鞋资产 morph 索引 | `asset-morph-index.json` | 34/34 鞋可检查，0 静默失败 |
| MORPH-02 | P0 | profile 通道碰撞检查 | CLI 报告与菜单警告 | `NoHeel` 2/34、`Heel` 26/34 正确报告 |
| CONF-01 | P0 | 扩展已知 morph 提供者检测 | 统一 provider 名单 | 旧 SE/Log/AE/Automatic 名单可识别 |
| LIFE-01 | P0 | 穿脱与同帧实机矩阵 | 测试记录、日志模板 | 所有顺序最终状态一致 |
| DIAG-01 | P1 | 修正重复 profile warning | 明确日志/无重复告警 | 正常启动无误导 warning |
| RULE-01 | P1 | 真正 BGSKeyword/KID 支持 | schema、代码、示例 KID | 同资产不同关键词可区分 |
| DOC-01 | P1 | 兼容性自检和 FAQ | 用户手册更新 | 高频问题全覆盖 |
| MORPH-03 | P1 | 非 `NoHeel` 角度通道与多滑块 profile | profile fixtures、诊断说明 | `Heel`/`HighHeel`/UBE 双通道按端点方向通过 |
| TEST-01 | P1 | 多通道/Zap/逐鞋示例测试 | profile fixtures | schema、解析和应用计划通过 |
| NPC-01 | P2 | NPC 状态与批量事件 | 独立设计 | 不与玩家版共用未隔离状态 |
| BODY-01 | P2 | UBE/BHUNP 条件 profile | 目标网格证据 | 没有 morph target 时明确 unsupported |

## 6. 验收矩阵

### 6.1 静态门禁

- 干净 Release 构建成功。
- DLL 版本字符串、文件版本、日志常量和包名一致。
- 全部现有测试和新增阶段 A 测试通过，报告实际分子/分母。
- 34 个唯一内置鞋资产 NIF/TRI 可扫描。
- `NoHeel`/`Heel` 碰撞报告与期望结果一致。
- applied-channel ledger 原子写入、损坏恢复和 schema 校验通过。
- KID 未安装、安装、冲突和非法关键词四种分支均有测试。

### 6.2 实机门禁

1. 光脚、平底、低跟、中跟、高跟五档外观。
2. 袜→鞋、鞋→袜和同帧装备。
3. 同帧丝袜+鞋+脚趾甲/共享 morph 网格。
4. 换鞋、换袜、只脱鞋、只脱袜。
5. 已知内置鞋、外部校准鞋、未知鞋三类。
6. 自定义 `Heel` 多通道 profile 与鞋碰撞警告。
7. 删除自定义 profile、重启并读档后执行安全卸载。
8. 退出进程后玩家覆盖恢复。
9. OAR-IED、Community Shaders、HDT-SMP 场景。
10. 无新增 crash log，无卡死、无限更新或明显性能退化。

### 6.3 发布门禁

- 所有 P0 项关闭。
- P1 项若未完成，必须有明确已知限制且不影响安全。
- 当前 MO2 profile 的 DLL、baseline、profile 和 overrides winner 与发行包一致。
- `selfcheck --json`、`audit --json` 和 VFS winner 复核通过。
- 用户明确授权后才替换活动安装。

## 7. 风险与控制

| 风险 | 等级 | 控制 |
|---|---|---|
| 修复版本字符串后仍出现旧对象或缓存 | 中 | 干净构建、删除 build cache、扫描最终 DLL |
| 持久化通道账本越积越多 | 低 | 仅保存通道名和时间，不保存角色数据；提供账本检查 |
| 碰撞检查误报 | 中 | 输出证据和置信度，只警告不自动删除 |
| 扩展 provider 检测造成误判 | 中 | 只列已确认文件名；未知提供者显示 unsupported |
| attach-ready 重构引入新时序问题 | 高 | 先实机复现，再最小重构；保留 2.2.0 回滚 |
| KID 规则与资产规则冲突 | 中 | 固定优先级、显示来源、单测同资产不同关键词 |
| UBE/BHUNP 只有规则没有 morph target | 高 | 必须扫描目标 NIF/TRI，缺目标即 unsupported |
| NPC 支持污染玩家状态 | 高 | 独立 ActorState、独立立项，不复用单玩家缓存 |
| 文档和实现再次不一致 | 中 | 单一事实源、测试检查关键版本与命令 |

## 8. 变更、部署与回滚

### 8.1 开发阶段

- 源码、schema、数据、测试和 docs 修改前建立精确备份。
- 所有 mesh 计算仍通过 `adeptive-pantyhose-fit`，从 pristine winner NIF 和原始
  `NoHeel` TRI 开始。
- `fit build` 只写新 overlay；不直接修改活动 Mod。
- 不在 MO2/游戏运行时手改活动 profile、插件文件或存档。

### 8.2 候选部署

1. 关闭游戏和 MO2。
2. 备份活动 `overrides.json`、`settings.ini` 和现有 Mod 目录。
3. 保留用户 overrides，安装候选版本。
4. 启动 Bridge 或离线 Workbench 核对 winner。
5. 运行 `selfcheck --json`、`audit --json` 和插件日志检查。
6. 执行实机矩阵。

### 8.3 回滚

- 回滚目标为当前活动 `2.3.0` DLL、PDB、baseline、profile、settings 和 overrides；
  `2.2.0` 仅保留为更早停用备份。
- 新 `state.json` 或索引文件不覆盖旧版配置；旧版应忽略未知文件。
- 若安全卸载或 morph 清理失败，先恢复 morph/卸载，再切回 2.2.0。
- 活动安装回滚仍需用户明确授权和 winner 复核。

## 9. 依赖与资源

- VS2022 / MSVC、CMake、工作区 vcpkg、CommonLibSSE-NG。
- `adeptive-pantyhose-fit` CLI 与当前 VFS winner 证据。
- MO2 ApI Bridge 或关闭 MO2 后的 Workbench。
- 游戏内 DevBench 或用户实机测试。
- 至少一名能够执行换装、读档、重启和卸载流程的测试者。
- 每个修改轮次保留备份、证据文件和回滚点。

## 10. 推荐实施顺序

1. 先修复并验证 DLL 版本字符串。
2. 实现 applied-channel ledger 和安全卸载测试。
3. 生成鞋 morph 索引并接入 profile 碰撞检查。
4. 扩展已知提供者检测。
5. 执行穿脱顺序与同帧装备矩阵，根据结果决定 attach-ready。
6. 增加真实 BGSKeyword/KID。
7. 更新 FAQ、多通道示例和 changelog。
8. 完成 Release 候选与用户实机验收。
9. 单独评审 NPC、UBE/BHUNP、AE/VR。

## 11. 明确不采纳

- 同时启用多个 Adeptive/Automatic morph 提供者。
- 未知鞋默认按高跟或平底猜测。
- 把所有 `kCalves` 或 `kFeet` 自动视为同一种袜履。
- 只用 `NoHeel=0/1` 覆盖所有不同鞋跟高度。
- 为修复多通道而修改原始 NIF/TRI 顶点场。
- 把其他 Feet OSD 的位移整体复制到丝袜。
- 为追求兼容而在运行时逐帧解析所有 NIF。
- 在未实机验证时宣称 AE、VR、NPC 或 UBE/BHUNP ready。

## 12. 评审与批准清单

- [ ] 接受 `2.3.0` 作为计划占位版本，还是另定版本号。
- [ ] 确认 P0 范围只包含版本、卸载、碰撞、provider 和生命周期。
- [ ] 确认 KID/BGSKeyword 是否进入本次 P1。
- [ ] 确认是否当前就要求 NPC 支持；若要求，另立 M6 项目。
- [ ] 确认是否要求 UBE/BHUNP；若要求，先提供可验证的目标网格和 sliders。
- [ ] 确认实机测试负责人及可接受的最低覆盖场景。
- [ ] 确认候选安装和最终部署必须单独授权。

## 13. 证据索引

- Nexus 153619 评论：https://www.nexusmods.com/skyrimspecialedition/mods/153619?tab=posts
- Nexus 166958 评论：https://www.nexusmods.com/skyrimspecialedition/mods/166958?tab=posts
- 评论汇总：`D:\iniRePather-Skyrim\output\playwright\nexus-comments\comments-consolidated.json`
- 当前交接：`HANDOFF.md`
- 用户手册：`docs\USER-MANUAL.md`
- v2 计划：`docs\V2-UPDATE-PLAN.md`
- 兼容矩阵：`docs\V2-COMPATIBILITY-MATRIX.md`
- 当前 DLL：`SKSE\Plugins\CosAdaptivePantyhose.dll`
- 当前日志：`C:\Users\HEMAN\Documents\My Games\Skyrim Special Edition\SKSE\CosAdaptivePantyhose.log`

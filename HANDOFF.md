# Cos 专属自适应丝袜：项目交接

> 交接日期：2026-12-05  
> 活动项目版本：`2.3.0`（独立部署）  
> 保留回滚版本：`2.2.0`（停用，目录未修改）  
> 阶段 A 候选：`2.4.0`（已构建，静态门禁通过，未部署）  
> 源码仓库：`https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose`  
> 阶段 A 代码提交：`26093ccf1793aea73ebb4583fe12fb508909434b`；  
> 后续交付计划作为其上的独立文档提交保存。  
> 工程目录：`D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose`  
> 目标运行时：Skyrim Special Edition `1.5.97`  
> 当前状态：`2.3.0` 活动；阶段 A 静态门禁 `51/51 PASS`，
> LIFE-01 与阶段 A 实机矩阵仍 pending
> 附加状态：`CBBEFeetNoHeel v0.1.0` 实机光脚异常变形，已停用并回滚
> 下一阶段：申请阶段 A 候选部署授权，完成 12+8 实机矩阵后再进入 B-AE

## 0. 2026-12-05 评论复盘实施状态

- 部署状态：`Cos专属自适应丝袜-v2.3.0` 已作为独立模组启用；
  `Cos专属自适应丝袜-v2.2.0` 保持停用且目录未修改。DLL、baseline、内置 profile、
  overrides、settings 和 morph 索引 winner 均为 v2.3.0，`selfcheck=5/5`、
  `audit=ok`。部署备份：
  `_agent\backups\CosAdaptivePantyhose-v2.3.0-deploy-20261205`。
- `REL-01` 已完成：CMake 驱动 DLL 内嵌标记、PE 版本、日志、菜单和包名；
  最终 `2.3.0` DLL 不再包含旧 `2.0.0`。
- `SAFE-01` 已完成：新增原子 `state.json` 通道账本；跨进程清理场景仍待实机。
- `MORPH-01/02` 已完成静态生成与 CLI/菜单接入：34/34 鞋资产、`NoHeel` 2、
  `Heel` 26；内置 profile 非高风险，自定义非零 `Heel` profile 正确高风险。
- `CONF-01` 已完成：已知提供者名单覆盖旧 SE/AE/Log 与 Automatic 166958。
- `LIFE-01` 代码诊断与 12 场景矩阵已完成；实机结果仍为 pending。
- 阶段 A `2.4.0` 增加 profile SHA256 验证索引、Bodystocking `kModMisc1` 槽位、
  外部 profile fixture、Rayzar 端点/共享碰撞证据；完整静态测试 `51/51 PASS`，
  候选包尚未部署。
- 游戏加载、跨读档和视觉矩阵等待用户实机。

## 0.1 后续计划入口

- 阶段 B/C 交付计划：`docs\POST-STAGE-A-DELIVERY-PLAN.md`
- 下一 Agent 执行指令：`docs\NEXT-AGENT-HANDOFF-PROMPT.md`
- 阶段 A 最终静态证据：`docs\STAGE-A-REPORT.md`

## 1. 接手摘要

这是一个独立的 SKSE DLL，用于在玩家穿 profile 匹配的袜履时，根据鞋履解析结果
计算并写入一个或多个 BodyMorph 通道：

```text
装备快照
→ StockingProfile
→ 玩家校准 / FormKey / 资产指纹 / 关键词 / 显式保底
→ heelElevation
→ 多 MorphChannel
→ SKEE 绝对值写入与延迟模型刷新
```

当前版本只处理玩家。运行期不实时解析外部鞋 NIF；离线工具只给出结构证据，不能无猜测地
证明脚跟高度。它不修改原 Cosplay 包、NIF、TRI、ESP/ESL 或存档。

历史 `2.2.0` 保留 frozen baseline，并转换为内置 `cos-caenarvon` profile。v1 的
`NoHeel` 仍作为该 profile 的单一通道；通用 profile 可声明其他滑条名、反向/分段
映射和额外槽位。未知鞋默认不写入，避免沿用上一双鞋的 morph。

历史 `2.2.0` 将默认支持从主包 31/25 扩展到当前 active Cosplay 系列：
184 条袜子记录、109 双鞋，覆盖 Cosplay Pack、Basics、Bunny、Casual、Gala 和
The Thief Master Cosplay。

2.1.1 把脚部状态改为只读自动识别结果，删除重复滑块；手动校准统一使用最终 morph
通道。适配档案页的可见标题移到下拉框上方，重新载入按钮移到下一行，避免右缘裁切。

首次启用不需要重刷 BodySlide。只有修改袜子 TRI/NIF、重建身体/服装，或修复 Bunny
资产时，才需要重新构建相应网格。

## 2. 先读哪些文件

1. 本文件：当前状态、部署边界、验收证据和下一步。
2. `docs\STAGE-A-REPORT.md`：阶段 A 最新静态、构建、碰撞和回滚证据。
3. `docs\POST-STAGE-A-DELIVERY-PLAN.md`：阶段 B/C 的交付、性能、部署和竞品门禁。
4. `docs\NEXT-AGENT-HANDOFF-PROMPT.md`：下一 Agent 可直接执行的完整指令。
5. `docs\LIFECYCLE-TEST-MATRIX.md`：LIFE-01 与阶段 A 实机矩阵。
6. `docs\USER-MANUAL.md`：玩家安装、菜单、校准、profile、安全卸载和故障排查手册。
7. `_agent\deliverables\Cos专属自适应丝袜\第一版计划书.md`：产品范围。
8. `curation\records.json`：冻结的 FormKey、ARMA、模型和分类。
9. `data\baseline.json`：DLL 实际读取的只读基线。
10. `evidence\asset-evidence.json`：NIF/TRI winner、priority、SHA256 和 NoHeel 证据。
11. `_agent\15-ADEPTIVE-PANTYHOSE-COSPLAY-NOHEEL.md`：本包既有 NoHeel 兼容背景。
12. `docs\UNINSTALL-SAFETY.md`：卸载后 SKEE morph 残留、存档影响和安全测试步骤。

`docs\STAGE-B-REPORT.md` 是历史工程报告，不是本次阶段 B-AE/B-NPC 的交付计划。

早期过程：

- `docs\FIRST-ROUND-REPORT.md`
- `_agent\archive\CosAdaptivePantyhose-HANDOFF-20261204-pre-final.md`

## 3. 当前交付物

阶段 A 候选安装包：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\dist\Cos专属自适应丝袜-v2.4.0.zip
SHA256 44578BA69A0A1F94C97FFAA391DFC2225AD1C83A142E6AB1FD0B7569C47A84CF
```

Kernel/PDB：

```text
CosAdaptivePantyhose.dll SHA256 B39EC452D8ACEC506B9F0DE0C5B17938D670F97A6C81E458CB2E76D89B7B7B88
CosAdaptivePantyhose.pdb SHA256 84C0EF4EC82219BD740A865DFFB59D22148D9A47BAE6F297289064FE7B4EB7CD
```

当前活动回滚包：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\dist\Cos专属自适应丝袜-v2.3.0.zip
SHA256 677A1E83FF97DB23FF6BB6699AE69619CEE817BEBB7287E86C07FA7E9B569CE4
DLL SHA256 145773B620013CDE296F8231242D8F3E4982391E466ADFB156CC11302B9083F3
```

已安装 MO2 模组：

```text
D:\iniRePather-Skyrim\Mod Organizer 2\mods\Cos专属自适应丝袜-v2.3.0
```

分发包结构：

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
Tools/HFAProfileTool/README.md
Documentation/HFA/profile.schema.json
Documentation/HFA/overrides.schema.json
Documentation/HFA/profile-verification.schema.json
Documentation/HFA/profile-verification.json
Documentation/HFA/rayzar-endpoint-evaluation.json
Documentation/HFA/STAGE-A-REPORT.md
Documentation/HFA/V2-RELEASE-REPORT.md
Documentation/HFA/USER-MANUAL.md
README.md
THIRD-PARTY-NOTICES.md
LICENSE
meta.ini
```

哈希：

| 文件 | SHA256 |
|---|---|
| `2.4.0 CosAdaptivePantyhose.dll` | `B39EC452D8ACEC506B9F0DE0C5B17938D670F97A6C81E458CB2E76D89B7B7B88` |
| `2.4.0 CosAdaptivePantyhose.pdb` | `84C0EF4EC82219BD740A865DFFB59D22148D9A47BAE6F297289064FE7B4EB7CD` |
| `2.4.0 baseline.json` | `7A8181A999C1BB5CEDB26F447CE23E1CEDCC952EE6D2EA579BC6DFE46D816BF4` |
| `2.4.0 cos-caenarvon.json` | `72570F71C1B8F159AC102C4BEB294EB8E27A99F12598BEBF5B7933E3ECE489CC` |
| `2.4.0 profile-verification.json` | `115F300EF03B6B4BF7AE8B0AD0551032251CE00015E6FC65FA65961124306006` |
| `overrides.json` 初始版 | `86EEB22B26C8C76405D420A59C0A5306B10840409BD218C9C4599C16E4EF4AEE` |
| `asset-evidence.json` | `11DD0D8C9AF1AE853EBE603ED9C35117E999F9C6027DD5754F764ADC5DBE14B4` |
| `overrides.json` 当前活动数据（2026-12-05） | `0C4DEA6D991B179521EA990FB60C68761D893B6B4BDE774D0D8692541DFAD485` |
| `v1.1.0` 安装 ZIP | `23AFF255CCF5556DE60B05F10ED341B7A615A022BD94B4E1B72698E455C19B07` |
| `v2.1.0` 安装 ZIP | `1F2A15E45B6EC18E1EF9B2D7DD14F7ACABFFA1D26481E1ABFC6C50BC137F2FD0` |
| `v2.1.1` 安装 ZIP | `AA9B31C9FEEFCF299BB350AEFF169DDE68FC4C43A1797BFAC0E1EC71188D0073` |
| `v2.2.0` 安装 ZIP | `E950EADB16EAA6B0A495CD413BC51C9C10F745968675063527A4C58D74D83C9B` |
| `v2.3.0` 安装 ZIP | `677A1E83FF97DB23FF6BB6699AE69619CEE817BEBB7287E86C07FA7E9B569CE4` |
| `v2.4.0` 阶段 A 候选 ZIP | `44578BA69A0A1F94C97FFAA391DFC2225AD1C83A142E6AB1FD0B7569C47A84CF` |

## 4. 当前部署状态

活动 MO2 实例：

```text
Skyrim Special Edition (2)
```

活动 profile：

```text
中配着色器 - SexLab P+ 测试
```

当前 MO2 已安装并启用：

```text
Cos专属自适应丝袜-v2.3.0
```

`Cos专属自适应丝袜-v2.2.0` 保持停用。

保持停用：

```text
【兼容补丁】AdeptivePantyhose - OAR IED Fix
【服装补丁】Cos 自适应丝袜 AdeptivePantyhose - SE - Release Version
```

原因：新旧插件不能同时写同一个 `NoHeel`。新 DLL 检测到旧
`AdeptivePantyhose_SE.dll` 会记录错误并暂停自动写入，但正式环境应保持旧提供者停用。

当前排序与 winner 验证：

- `selfcheck --json`: `ok=true`
- `audit --json`: `ok=true`
- `SKSE/Plugins/CosAdaptivePantyhose.dll` winner：`Cos专属自适应丝袜-v2.3.0`
- `SKSE/Plugins/CosAdaptivePantyhose/baseline.json` winner：`Cos专属自适应丝袜-v2.3.0`
- `profiles/cos-caenarvon.json` winner：`Cos专属自适应丝袜-v2.3.0`
- `overrides.json` winner：`Cos专属自适应丝袜-v2.3.0`

当前活动 `overrides.json` 为 schema v2，含 3 条外部鞋校准：

| 插件 \| FormID | 鞋名 | NoHeel |
|---|---|---:|
| `cj-yaotaixue.esp\|000813` | 瑶台雪-鞋子-黑 | `0.991` |
| `DM BDOR Pack by Team TAL.esp\|0008A9` | [F] 帕比拉炼金服鞋子 | `-0.622` |
| `DM BDOR Pack by Team TAL.esp\|0008EE` | [F] 索里奥斯胫甲 | `-0.627` |

当前活动文件 SHA256 为
`0C4DEA6D991B179521EA990FB60C68761D893B6B4BDE774D0D8692541DFAD485`。
后续升级必须保留该文件。`[COCO] Bride Shoes I` 的 -0.585 校准仍不存在，如需要应重新校准。

## 5. 支持的袜子与鞋

袜子：

- 184 条 Cosplay `kCalves` 记录已冻结。
- 179 条当前启用，对应 42 个独立资产键；40 个 active 资产对全部通过 NoHeel 检查。
- 内置 profile 另补 10 个只占 `kModMisc1` 的 Bodystocking FormKey。
- 5 条 Bunny Stocking 因大小写路径冲突保持禁用。
- 排除 2 个 Sailor Garter 袜圈。

内置鞋：

- 109 条跨 Cosplay Pack/Basics/Bunny/Casual/Gala/Thief Master 的鞋履。
- 101 条高跟，`NoHeel=0.0`。
- 8 条平底/运动鞋/人字拖，`NoHeel=1.0`。

v2 标准化：

- 101 条高跟：`heelElevation=1.0`。
- 8 条平底：`heelElevation=0.0`。
- 光脚：`heelElevation=0.0`。
- `NoHeel` profile 在 0.0 处取 `1.0`，在 1.0 处取 `0.0`，中间线性插值。

通用 profile：

- 可声明任意通道名、范围和多点映射。
- 可按 FormKey、EditorID、资产键选择袜子。
- 可使用 kCalves、kBody 及带名称的 MOD 槽位。
- 优先级高者胜出；同精度同优先级时按 profile id 确定性排序并记录。
- 运行时只自动采用 `profile-verification.json` 中 `verified` 且 SHA256 匹配的 profile。
- ambiguous / unsupported / high-risk profile 只显示诊断，不自动写入。

非内置鞋：

- 不自动猜值。
- 菜单显示“未注册”。
- 玩家可手动注册、预览、保存。

未穿鞋但有有效袜子：

- 自动使用 `defaults.noheel=1.0`。
- 状态显示“光脚适配”。
- 内置数据停用时回到“无鞋”，不强行写值。

## 6. 实机验证状态

以下为 `1.0.0` 历史实机证据；`2.1.0` 的一键安全卸载已由用户实机确认正常。
`2.2.0` 没有新增 Cosplay 鞋袜的完整实机视觉证据；`2.3.0` 已部署，但其 LIFE-01
12 场景和阶段 A `2.4.0` 新增矩阵仍未完成。

2026-12-04 在 Skyrim SE `1-5-97-0` 验证：

- SKSE 成功加载 `CosAdaptivePantyhose 01000000`。
- `DataLoaded` 完成。
- SKEE `BodyMorph v4` 可用。
- baseline 加载为 31 条启用袜子、25 条内置鞋。
- SKSE Menu Framework API 注册成功，菜单页面可见。
- 读档后自动求值。
- 外部 `Glass high-heeled shoes.esp|000804` 显示“未注册”，没有猜值。
- 内置高跟 `[Caenarvon] Cosplay Pack.esp|000E54` 应用 `NoHeel=0.000`。
- 内置平底 `[Caenarvon] Cosplay Pack.esp|00096F` 应用 `NoHeel=1.000`。
- 换袜、脱袜、无鞋和不适用分支正确。
- 菜单临时注册、实时预览、撤销预览和保存均产生预期日志。
- 保存测试确认 `overrides.json` 可写入。
- 测试完成后玩家覆盖已恢复为空。
- `2.1.0` 一键安全卸载已由用户实机确认正常。
- 本次运行未生成新 crash log。

2026-12-05 静态部署证据：

- `Cos专属自适应丝袜-v2.3.0` 已启用，`v2.2.0` 与 `v2.1.1` 已停用。
- DLL、baseline、内置 profile、settings、`state.json`、morph 索引和
  `overrides.json` winner 均为 `v2.3.0`。
- `selfcheck=5/5`、`audit=ok`，无缺失 Mod/插件。
- 当前 3 条外部鞋覆盖已保留并另存备份。

运行日志：

```text
C:\Users\HEMAN\Documents\My Games\Skyrim Special Edition\SKSE\CosAdaptivePantyhose.log
C:\Users\HEMAN\Documents\My Games\Skyrim Special Edition\SKSE\skse64.log
```

## 7. 尚未完成

以下项目仍不能写成“已完整通过”：

- `2.2.0` DLL 和扩展 profile 的首次游戏加载/读档。
- Cosplay Basics、Bunny、Casual、Gala 和 The Thief Master 新鞋袜自动识别。
- 3 条当前外部鞋覆盖在换鞋、读档和重新启动后的效果。
- 40 个 active 袜子资产、179 条记录逐项实机矩阵。
- 光脚穿受支持袜子的脚形、脚背和后跟外观。
- 菜单调整、撤销、保存并关闭和逐行恢复/删除操作。
- 5 条 pending Bunny 的不误命中逐条回归。
- 101 条高跟和 8 条平底逐条实机回归。
- 玩家覆盖在退出进程后重新读档恢复。
- 正常关闭撤销预览与“保存并关闭”保存后退出流程的视觉复核。
- OAR-IED 条件动画。
- HDT-SMP、脚趾/后跟/鞋底穿模和动画外观。
- 长时间性能、换装压力和战斗场景回归。

基础加载、核心匹配、两组内置鞋、外部未注册、菜单和保存路径已通过。

## 8. 源码结构

```text
src/
├─ main.cpp
│  SKSE 生命周期、日志、TESEquipEvent
├─ CosAdaptive.cpp/.h
│  baseline/overrides、匹配、快照、任务合并、原子持久化
├─ Menu.cpp/.h
│  SKSE Menu Framework 页面和交互
├─ SKEEIntegration.cpp/.h
│  BodyMorph 接口、SetAbsolute、延迟 UpdateModelWeight
└─ pch.h

data/
├─ baseline.json
├─ overrides.json
├─ settings.ini
└─ profiles/cos-caenarvon.json

schemas/
├─ baseline.schema.json
├─ profile.schema.json
└─ overrides.schema.json

tools/
├─ generate_baseline.py
├─ hfa_profile_tool.py
└─ package_dist.ps1
```

关键实现点：

- `SKSE::Init(a_skse, false)`，自管日志。
- `kDataLoaded` 初始化 SKEE、加载数据、注册事件和菜单。
- `kPostLoadGame` 重新求值。
- `TESEquipEvent` 只处理玩家，只响应 `kFeet`/`kCalves`。
- SKEE namespace key：`CosAdaptivePantyhoseMorphKey`。
- 鞋履解析记录 `source/confidence/detail/reason`。
- 多通道写入会合并当前和上次拥有的通道，切走时把旧通道清回 0。
- 用 `ClearMorph + SetMorph` 实现绝对值。
- 不使用曾导致当前环境崩溃的 SKEE
  `ActorUpdateManager/AddInterface`。
- 模型更新通过 SKSE Task 延迟，并按 FormID 合并。
- 所有覆盖写入都在游戏线程任务中完成。

## 9. 数据与持久化

只读基线：

```text
Data/SKSE/Plugins/CosAdaptivePantyhose/baseline.json
```

玩家覆盖：

```text
Data/SKSE/Plugins/CosAdaptivePantyhose/overrides.json
```

保存规则：

- 临时文件写入后原子替换。
- 保存前生成 `.bak`。
- JSON 损坏时保留副本并尝试从 `.bak` 恢复。
- 不写 co-save，不依赖存档序列化。
- 键格式为 `Plugin.esp|LocalFormID`。
- `ARMAModels` 用于发现资源替换。

工程内的初始 `overrides.json` 为 schema v2 空集；当前活动安装已保存 3 条 schema v2
外部鞋校准。v2 读取 v1 时会把 `noheel` 原样转换为 `channels.NoHeel`，保留
`.v1.json`，下一次保存写为 schema v2。实际运行时写入会落在活动 Mod 目录或 MO2
重定向位置；更新/重装前必须保留该文件。

profile 目录：

```text
Data/SKSE/Plugins/CosAdaptivePantyhose/profiles/
```

- `cos-caenarvon.json`：随包内置，`builtIn=true`，受“内置数据”开关控制。
- 用户 profile：放入同目录，`builtIn` 缺省为 false。
- `hfa-profile-tool check/import/export/resolve` 用于校验和演练。

## 10. 菜单

入口：

```text
SKSE Menu Framework → Cos 专属自适应丝袜
```

页面：

- `鞋子管理`
- `适配档案`
- `状态与日志`
- `设置`

主要操作：

完整逐页操作、语义和故障排查见 `docs\USER-MANUAL.md`；本节只保留交接摘要。

- “学习 / 校准当前鞋”
- 只读脚部状态：显示数值和光脚/平底、低跟、中跟、高跟档位
- 每个 morph 通道独立滑块与实时预览
- “撤销未保存调整”
- “保存并关闭”；直接关闭则撤销未保存调整
- 独立“当前鞋数据”危险操作区，恢复内置值或删除外部注册
- 鞋子列表每行单独的“恢复默认”或“删除注册”
- 适配档案页显示自动匹配、首选 profile、启用/匹配状态和通道数
- 适配档案下拉框和“重新载入档案”分行显示，避免菜单右缘裁切

设置：

- 实时预览
- 玩家覆盖
- 内置数据
- 调试日志
- 未知鞋策略
- “一键安全卸载”：清理全部已知通道、持久化暂停自动写入，可恢复
- 打开配置目录

## 11. 构建与测试

基线检查：

```powershell
& 'D:\iniRePather-Skyrim\_agent\scripts\generate-cos-adaptive-baseline.cmd' --check-only
```

重新生成基线：

```powershell
& 'D:\iniRePather-Skyrim\_agent\scripts\generate-cos-adaptive-baseline.cmd'
```

构建、复制分发包、生成 ZIP 和 SHA256：

```powershell
& 'D:\iniRePather-Skyrim\_agent\scripts\build-cos-adaptive-pantyhose.cmd'
```

数据、v2 契约、UI、阶段 A 与用户手册回归测试（51 项）：

```powershell
$env:PYTHONPATH='D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose'
& 'D:\python\python.exe' -m unittest discover `
  -s 'D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\tests' -v
```

最终结果：`51/51 PASS`，包括最终 DLL/ZIP 产物断言。

profile 检查：

```powershell
& 'D:\iniRePather-Skyrim\_agent\scripts\hfa-profile-tool.cmd' check `
  --path 'D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\data\profiles'
```

构建约束：

- VS2022 Community / MSVC 19.37
- CMake 4.4.5
- 工作区 vcpkg，不能使用 VS 自带 vcpkg
- CommonLibVR `ng` 7.5.4，提交
  `c5424463bba9af0d75cde8640ba7ddd4cacb9e39`
- Windows SDK `10.0.26100.0`
- `.cmd` 文件必须保持 CRLF
- Release 使用 `/DEBUG:FULL`，PDB 随包分发

## 12. 已知资产冲突

Bunny Stocking 当前存在大小写路径冲突：

```text
bunny_stocking_1.nif
Bunny_Stocking_1.nif
bunny_stocking.tri
Bunny_Stocking.tri
```

当前 VFS 使用交叉组合：

```text
NIF: Overwrite\...\Bunny_Stocking_1.nif
TRI: 【服装】Cosplay Pack Bunny（兔女郎）\...\bunny_stocking.tri
```

因此以下 5 条记录在 baseline 中保持 `pending`、`enabled=false`：

- `[Caenarvon] Cosplay Pack.esp|00088F`
- `[Caenarvon] Cosplay Pack.esp|000890`
- `[Caenarvon] Cosplay Pack.esp|000DF1`
- `[Caenarvon] Cosplay Pack Bunny.esp|000DB0`
- `[Caenarvon] Cosplay Pack Bunny.esp|000DC2`

修复必须通过唯一资产名和 ARMA 路径同步完成，不能通过调整 MO2 priority 伪装修复。

## 13. 修改与升级规则

升级 DLL：

1. 关闭游戏和 MO2。
2. 重新构建。
3. 保留活动 Mod 中的 `overrides.json`，替换 DLL/PDB、settings、baseline 和
   内置 `profiles/cos-caenarvon.json`。
4. 运行 `selfcheck --json` 和 `audit --json`。
5. 用 `source` 核对 DLL、baseline winner。
6. 启动游戏，检查插件日志和 crash log。

v1 → v2 首次运行：

- 先备份活动 `overrides.json`。
- v2 读取 schema v1 时生成 `overrides.json.v1.json`。
- 第一次在菜单保存后，文件改为 schema v2，`noheel` 保留在 `channels.NoHeel`。
- 迁移失败时不得覆盖原文件；使用 `.bak` 和 `.v1.json` 回滚。

修改 TRI：

1. 使用 pristine winner NIF 和含原始 NoHeel 的 TRI。
2. 使用 `adeptive-pantyhose-fit` 的 `fit plan/build/verify`。
3. 输出必须进入新 overlay 目录。
4. 部署后重新核对 TRI winner，并做实机视觉回归。

不要：

- 同时启用旧 AdeptivePantyhose DLL。
- 手改活动 profile 或存档时游戏/MO2 正在运行。
- 把 `baseline.json` 当作玩家配置。
- 用 MO2 priority 修复大小写冲突。
- 让多个插件同时写 `NoHeel`。

## 14. 回滚

排序备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-20261204_102932
```

`v1.1.0` 修改前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v1.0.0-before-barefoot-menu-20261204_113837
```

`v2.0.0` 修改前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v1.1.0-before-v2-20261204
```

`v2.0.1` 菜单/脚部状态修复前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.0.0-before-menu-footstate-20261204
```

`v2.1.0` 一键安全卸载实现前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.0.1-before-safe-uninstall-20261204
```

`v2.2.0` Cosplay 扩展前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.1.1-before-cosplay-expansion-20261204
```

`v2.2.0` 安装前 profile/config 备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.2.0-install-20261204_144433
```

`v2.2.0` 当前活动玩家覆盖备份（2026-12-05）：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.2.0-active-overrides-20261205
```

`v2.1.1` 菜单与脚部状态语义修复前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.1.0-before-menu-profile-polish-20261204
```

测试覆盖备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-update-20261204_104631
```

回滚步骤：

1. 关闭 Skyrim 和 MO2。
2. 需要回滚时，停用候选 `v2.4.0`，重新启用当前活动
   `Cos专属自适应丝袜-v2.3.0`。`v2.2.0` 与 `v2.1.1` 是更早停用备份。
3. 需要保留当前玩家校准时，从
   `CosAdaptivePantyhose-v2.2.0-active-overrides-20261205` 恢复 `overrides.json` 和
   `settings.ini` 到实际使用的版本。
4. 运行 `selfcheck --json` 和 `audit --json`，核对 DLL、baseline、profile 和
   `overrides.json` winner。
5. 如要完全回退到旧 AdeptivePantyhose 方案，再停用当前 Cos DLL，并重新启用：
   - `【兼容补丁】AdeptivePantyhose - OAR IED Fix`
   - `【服装补丁】Cos 自适应丝袜 AdeptivePantyhose - SE - Release Version`
6. 重新启动并确认旧 DLL/规则 winner。

## 15. 快速诊断

优先检查：

```text
C:\Users\HEMAN\Documents\My Games\Skyrim Special Edition\SKSE\CosAdaptivePantyhose.log
C:\Users\HEMAN\Documents\My Games\Skyrim Special Edition\SKSE\skse64.log
```

关键日志：

```text
SKEE: BodyMorph v4 ready
Baseline ready: 179 active stockings, 109 shoes, barefoot NoHeel=1.000
TESEquipEvent sink registered
SKSE Menu Framework registered
PostLoadGame: success=true
[Apply] reason=...
```

常见判断：

- `SKEE BodyMorph 不可用`: 检查 RaceMenu/SKEE 与 BodyMorph 版本。
- `未注册`: 当前鞋不在 109 条内置规则中，使用菜单注册。
- `不适用`: 当前袜子不在当前 profile 的 179 条 active 记录中。
- `检测到旧 AdeptivePantyhose DLL`: 停用旧提供者后重启。
- `模型路径已变化`: 核对 ARMA/NIF winner；比较时已统一 `meshes\` 前缀差异。

静态工具：

```powershell
$W='D:\iniRePather-Skyrim\_agent\scripts\skyrim-workbench.cmd'
& $W selfcheck --json
& $W audit --json
& $W source 'SKSE/Plugins/CosAdaptivePantyhose.dll' --json
& $W source 'SKSE/Plugins/CosAdaptivePantyhose/baseline.json' --json
```

## 16. BodySlide 判断

不需要重刷 BodySlide：

- 首次启用本插件。
- 只切换已有可验证脚部角度 morph 的袜子或内置鞋；通道名不固定为 `NoHeel`，
  也可能是 `Heel`、`HighHeel` 或多个 `HiHeelz_*` 通道组合。
- 只调整 `overrides.json` 或菜单滑块。

需要重刷 BodySlide/相应网格：

- 替换或重新构建袜子 TRI。
- 重做身体或服装预设。
- 修改 ARMA/NIF 路径。
- 修复 Bunny Stocking 的大小写路径冲突。

## 17. 交接检查

- [x] `1.0.0` 源码、依赖和数据已冻结。
- [x] `1.1.0` Release DLL、PDB、ZIP、SHA256 已生成。
- [x] `2.1.0` Release DLL、PDB、profile、工具、schema、ZIP 和 SHA256 已生成。
- [x] `2.2.0` Release DLL、PDB、ZIP 和 SHA256 已生成。
- [x] `2.2.0` 历史 22/22 静态测试、baseline/profile 和 ZIP 内容校验通过。
- [x] 当时 22 项数据/v2 契约、UI 与用户手册回归测试通过（历史口径）。
- [x] `2.3.0` 独立部署并保持为当前活动回滚点。
- [x] `2.4.0` 阶段 A clean Release、PDB、ZIP、schema 和 SHA256 已生成。
- [x] `2.4.0` 完整静态/产物测试 `51/51 PASS`。
- [x] `profile-verification.json` 通过 schema 并绑定内置 profile SHA256。
- [x] Rayzar 普通款 unsupported、鞋袜一体款 high-risk；原资产未修改。
- [x] 184 条袜子记录、109 双鞋、光脚和 v1 override 迁移静态通过。
- [x] `1.0.0` 的 `selfcheck`、`audit` 已通过；`1.1.0` 8 项数据测试通过。
- [x] MO2 已安装并启用新 Mod。
- [x] 旧 AdeptivePantyhose 两个提供者已停用。
- [x] SE 1.5.97 实机加载、读档、SKEE 和菜单通过。
- [x] 内置高跟/平底、外部未注册、换袜/脱袜分支通过。
- [x] 菜单预览、撤销、保存文件路径通过。
- [x] `2.1.0` 一键安全卸载用户实机确认正常。
- [x] 无新增 crash log。
- [ ] 179 条 active 袜子记录 / 40 个资产对的逐项矩阵。
- [ ] `2.2.0` 部署、扩展鞋袜 FormKey、菜单和 winner 实机验证。
- [ ] v1→v2 玩家覆盖在活动 MO2 环境中迁移。
- [ ] `1.1.0` 光脚适配和菜单交互实机验证。
- [ ] `1.1.0` 部署、winner 与保存后退出验证。
- [ ] 玩家覆盖跨进程恢复。
- [ ] OAR-IED、HDT-SMP、完整视觉与性能回归。

## 18. 卸载安全索引

v2.2.0 在“设置”页提供“一键安全卸载（清理并暂停写入）”：一次性清除本插件所有
已知 channel、刷新模型并持久化暂停自动写入，同时保留“恢复自动适配”。该操作不删除
`overrides.json`，也不会自动保存游戏。完整清理、测试、结果判断和回滚步骤统一维护在
`docs\UNINSTALL-SAFETY.md`，不要在其他文档复制完整步骤。

## 19. CBBE Feet NoHeel 隔离资产补丁

工程：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\patches\CBBEFeetNoHeel
```

失败实验 ZIP（不要安装或分发）：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\patches\CBBEFeetNoHeel\dist\Cos专属自适应丝袜-CBBEFeetNoHeel-v0.1.0.zip
SHA256 64002580D60D702BF5351FCF557F2A9BEFC5C773C37EB6B9E4C1260AF8751AB6
```

补丁内容：

- 为 `CBBE Feet for Cosplay Pack` 增加 `Feet/NoHeel`。
- 将 `[Caenarvon] Cosplay Casual Virgin Destroyer (3BA)` 的 `FeetNoHeel`
  OSD 数据合并进当前 CBBE Feet OSD。
- 使用 `AnkleSize big=0/small=100`、`Heel=0`、`NoHeel=100` 构建平脚基线。
- 输出新的 `femalefeet_0.nif`、`femalefeet_1.nif` 和 `femalefeet.tri`。

静态验证：

- 两个 NIF 与共享 TRI 均为 `Feet 8876` 顶点、`16288` 三角形。
- NIF/TRI 均含 `NoHeel`，脚部权重顶点为 `8872`。
- OSD 保留 `AnkleSize/FeetFeminine/Heel`，并含 `8616` 条非零 `FeetNoHeel`
  delta；最大顶点索引 `8875`。
- 该 Feet 补丁开发时主项目为历史 22/22；当前阶段 A 使用阶段 A 报告的最新结果。

实机结果：

- 2026-12-04 用户实测光脚脚部模型异常变形。
- 新模组已在 `modlist.txt` 中改为停用。
- 原 `femalefeet_0.nif`、`femalefeet_1.nif`、`femalefeet.tri` 已从安装前备份恢复到
  `Overwrite`；winner 恢复为 `Overwrite`。
- 回滚后 `selfcheck=ok`、`audit=ok`。
- 根因候选：同拓扑只证明顶点索引兼容，不能证明另一套 OSD 的位移基线和端点姿态
  适用于当前 CBBE Feet；同时需复查 BodySlide 构建基线与运行时 morph 是否叠加。

边界：

- Cosplay 原始资产、主 DLL、profile 设置和玩家覆盖未修改。
- 此版本禁止继续安装；后续只能从当前 Feet 自身数据派生 NoHeel，或构建与运行时
  基线一致的新候选，并先做光脚实机验证。

构建、静态验证和复现步骤见：

```text
patches\CBBEFeetNoHeel\BUILD.md
patches\CBBEFeetNoHeel\evidence\verification.json
patches\CBBEFeetNoHeel\evidence\current-assets-preflight.json
```

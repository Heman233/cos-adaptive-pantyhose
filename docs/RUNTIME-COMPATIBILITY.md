# Adjustable Pantyhose v2.7.0 运行时兼容说明

> 发布版本：`2.7.0` beta（v39 实机验收构建）
> 构建类型：CommonLibSSE-NG `flatrim`，单个 DLL 同时面向 SE 与 AE  
> 明确不支持：Skyrim VR、NPC、AutoProbe 和兼容数据库

## 支持范围

| 运行时 | 版本 | 当前证据 |
|---|---|---|
| Skyrim SE | `1.5.97` | `verified-morph`；现有核心玩家流程和 v2.5.1 菜单框架路径已由用户实机复测 |
| Skyrim AE 1.6.x 白名单 | 见下表 | `verified-morph`；2.5.1 AE 用户实机兼容证明 + 2.6.1 静态回归 |
| Skyrim AE | `1.7.104` | `static-compatible`；已构建并静态验证，允许完整功能路径；尚未实机验证，不标为 fully supported |
| Skyrim AE | `1.7.99` | `blocked-missing-skee-evidence`；当前策略在初始化前拒绝 |
| Skyrim AE | `1.6.678`（Epic） | 明确拒绝；不因连续版本区间自动放行 |
| 其他 SE/AE | 未列版本 | 明确拒绝；未知 1.6.x 和未知 1.7.x 均不放行 |
| Skyrim VR | — | 不支持 |

## RuntimePolicy 完整门禁

| 版本 | 加载 | 等级 | 说明 |
|---|---:|---|---|
| `1.5.97` | 允许 | `verified-morph` | 现有 morph 功能基线 |
| `1.6.317` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.318` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.323` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.342` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.353` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.629` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.640` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.659` | 允许 | `verified-morph` | GOG 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.678` | 拒绝 | `rejected-epic` | Epic/Windows Store 不在支持策略内 |
| `1.6.1130` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.1170` | 允许 | `verified-morph` | 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.6.1179` | 允许 | `verified-morph` | GOG 完整 Morph/Preview 路径；2.5.1 AE 用户证明 + 2.6.1 静态回归 |
| `1.7.99` | 拒绝 | `blocked-missing-skee-evidence` | 缺匹配 RaceMenu/SKEE 公开证据 |
| `1.7.104` | 允许 | `static-compatible` | 构建与静态验证通过；允许完整 Morph/Preview 路径；尚未实机验证 |
| 其他版本 | 拒绝 | `rejected-unlisted` | 不在显式白名单 |

AE 1.6.x 的完整路径沿用 `2.5.1` 已获得的 AE 用户实机兼容证明；`2.6.1` 的
RuntimePolicy、Namespaced Morph 读取、Preview 与 Override 隔离增量通过静态和
原生行为测试后放行。该策略不把支持外推到未列出的 1.6.x、Epic 1.6.678 或 1.7.x。

## `candidate-init-only` 保留语义

当前 2.6.1 发布策略没有使用这个等级，但保留其已完成的行为门禁，供未来新增运行时
在尚未完成构建/静态放行时使用：

- 允许 DLL 加载、读取配置/profile、探测 SKEE 与菜单框架、打开诊断界面和写日志。
- 禁止自动 Morph、实时 Preview Morph、手动预览刷新以及其他普通 `SetAbsolute`
  路径。
- 禁止通过候选运行时的菜单保存或删除 `overrides.json`；避免生成从未实际写入引擎的
  伪校准。
- Safe Uninstall 使用独立的安全清理意图，仍可清除本插件 Namespace 中已经记录的
  Morph 通道并暂停后续自动写入。
- 候选运行时状态页会明确显示 Morph 写入已禁用；不得把“能打开菜单”解释为功能支持。

SE `1.5.97` 与明确列出的 AE 1.6.x 使用 `verified-morph`。`1.7.104` 仍保持
`static-compatible`：发布包允许其执行完整路径，但该等级不代表实机验收通过。

`static-compatible` 只描述发布证据：源码编译、产物门禁、Python 测试和原生行为
测试通过，因此允许进入普通运行路径。它不声称 SKEE 写入回读、换鞋、读档或视觉
表现已在 `1.7.104` 实机完成验证。

## 必需依赖

- 与精确游戏版本匹配的 SKSE。
- 与精确游戏版本匹配的 Address Library：
  - SE 使用 `version-1-5-97-0.bin`。
  - AE 使用对应版本的 `versionlib-1-6-xxx-0.bin`。
- RaceMenu / SKEE BodyMorph v4。
- 与目标运行时兼容的 SKSE Menu Framework。

### 1.7 候选依赖矩阵

| 项目 | `1.7.99` | `1.7.104` |
|---|---|---|
| SKSE | `2.3.0` | `2.3.1` |
| Address Library | v12 | v13 |
| RaceMenu | 无匹配版本的公开兼容声明 | `0.5.0 beta` |
| CommonLibSSE-NG 识别 | 固定版本 `7.5.4` 已定义 | 固定版本 `7.5.4` 已定义 |
| 本插件策略 | 拒绝加载 | `static-compatible`，允许完整路径 |
| RaceMenu/SKEE 本体 | 无匹配证据 | 公开 beta 候选 |
| Morph 写入回读 | 未验证 | 未验证 |
| 换鞋/读档/视觉 | 未验证 | 未验证 |
| 功能等级 | E：无证据 | S：已构建静态兼容，实机待验 |

CommonLibSSE-NG 能识别运行时只证明地址库/编译层候选存在，不能替代本插件对 SKEE
接口、写入回读和视觉行为的验证。

### SKSE Menu Framework 兼容策略

v2.5.2 保留 v2.5.1 的能力探测，不再把“`SKSEMenuFramework.dll` 文件存在”当成
“框架可用”，也不再仅凭
`GetMenuFrameworkAPIVersion()` 返回值决定是否永久禁用菜单。

- `API=1`：使用当前验证接口注册。
- 没有 API 版本导出，或 API 返回 0，但核心 `AddSectionItem` 和菜单所需 ImGui
  导出齐全：进入 `legacy-compatible` 兼容模式。
- API 返回更高版本，但核心导出齐全：通过 `newer-api-compatible` 能力面注册。
- 缺少任一必需菜单导出：跳过注册，日志列出前 8 个缺失导出，避免调用空函数地址。
- 缺少 `RenameSection`、`GetMainWindow` 或事件注册时，只降级动态改名、主窗口
  关闭或菜单开闭事件，不阻止核心菜单。

注册会在 `PostLoad` 探测、`DataLoaded` 注册，并在 `PostLoadGame` 和 `NewGame`
幂等重试。已知鞋自动适配不依赖菜单是否成功注册。`1.7.104` 使用
`static-compatible` 等级，普通 Morph/Preview/Override 路径允许运行，状态页会
明确提示该精确版本尚未完成实机验证。

缺少精确 Address Library 时，CommonLibSSE-NG 或 SKSE 加载器会在插件逻辑运行前
拒绝加载。这不是 profile 或鞋袜资产错误。

## 构建与导出

- `msvc-flatrim-release`：唯一发布的 SE+AE 通用构建。
- `msvc-se-release`：仅供开发者回归源码，不生成或发布单独 SE ZIP。
- 发布构建必须同时导出 `SKSEPlugin_Load`、`SKSEPlugin_Query` 和
  `SKSEPlugin_Version`。
- DLL 必须包含版本标记：
  `CosAdaptivePantyhose version marker: 2.7.0`。
- DLL 必须包含运行时标记：
  `CosAdaptivePantyhose runtime family: SE+AE`。

## AE 验证边界

1. 白名单 AE 1.6.x 已由 `2.5.1` 用户实机使用证明兼容；`2.6.1` 静态回归通过后
   允许完整 Morph/Preview 路径，不再要求每个小版本重新阻断功能。
2. `1.7.104` 不要求实机完成后再发布；发布门槛是构建、产物和静态行为测试通过。
3. 发布后实机验证应确认日志出现 `Runtime family: SE+AE`、`Runtime policy` 和实际
   `Game version`，并确认 `DataLoaded`、SKEE BodyMorph v4、TESEquipEvent 和菜单注册。
4. 后续按实际报告验证 `1.7.104` 的 SKEE 读写、换鞋、读档和视觉表现；通过后才可把
   该精确版本提升为实机验收等级。
5. `1.7.99` 只有出现匹配的 RaceMenu/SKEE 构建和复验证据后才重新评估门禁。

## 菜单语言边界

- 菜单内置 `zh-CN` 和 `en`，新安装默认 `en`（English）。
- 外置翻译只覆盖菜单文本，不改变 SE/AE 运行时门禁。
- 菜单文本换行和页签重命名属于 UI 行为；当前进度见下方验收范围，不能外推到
  未测试的字体、分辨率或其他语言。

## 当前验收范围

已通过用户实机验收：

- Skyrim SE `1.5.97` 玩家。
- v2.5.0 的 English 默认语言、中英文切换、未知鞋手动适配、保存/恢复和长文本布局。
- v2.5.1 在现有框架 `3.14.0` 和 `api-compatible` 路径上的实机复测。
- AE 1.6.x 白名单由 `2.5.1` 用户实机兼容证明覆盖，`2.6.1` 增量通过静态回归。
- AE `1.7.104` 已通过构建、产物和静态行为测试，允许列入发布包；实机表现待志愿者反馈。
- v2.7.0 beta v39 已由用户完成当前发布回归验收，确认脚形贴合保存、穿脱恢复、
  鞋袜切换和 COCO 高跟鞋缓存恢复路径正常；该结论只覆盖已验证资产与流程，不扩写为
  对所有未列资产的保证。

仍待验证：

- v2.6.1 的常驻画布、光脚外观遮罩、无鞋壳回退与分层合成在 SE `1.5.97`
  上的运行时回归。
- 未列资产的复杂动画、长时间运行和其他整合包组合仍需按实际反馈继续回归，不因
  v39 实机验收而推定全部兼容。
- v2.5.2 post-review 的 Candidate Runtime 写入门禁、Safe Uninstall 清理路径和
  `(profileId, shoe FormKey)` Preview 隔离原生行为测试已通过；仍需游戏实机回归。
- 旧版和较新 API 兼容模式下的实际菜单注册。
- v2.5.1 缺少可选菜单能力时的降级行为。
- AE `1.7.104` 的实机 SKEE 初始化、写入回读、换鞋、读档和视觉表现；这些不是
  静态兼容版本的发布前置条件。
- NPC/随从、AutoProbe、兼容数据库和 VR；这些不属于 v2.7.0 实验范围。

## 脚形贴合发布边界

- 脚形贴合作为正式版中的实验性功能提供，只修改插件持有的可逆网格副本；
- 该实验功能默认关闭，需在设置页手动开启；强度 `0%` 等同于关闭，不修改
  原 NIF/TRI、MO2 或存档；
- 不兼容输入只停止脚形贴合，高度、手动遮罩、光脚外观层和网格清理继续独立工作；
- 旧的权重/最近面投影路径已因变色与形状错误移出活动路径；当前实现为
  `exact_reference_shape_transfer_v2`，v39 已完成用户实机回归；未列资产仍需逐项验证；
- 不把实验效果外推为所有鞋、袜子、动画、NPC 或稳定版支持范围；
- 稳定版是否收录、是否默认开启，以及是否需要更大兼容矩阵，均在本实验之外决定。

## 数据兼容边界

当前 `baseline.json`、profile 和资产证据来自 SE 1.5.97 整合 profile。运行时 DLL
支持 SE+AE 不等于自动兼容其他 AE 整合包中的不同插件名、FormID、ARMA 路径或
袜子 morph。目标资产仍必须通过当前 VFS winner 和 profile 验证。

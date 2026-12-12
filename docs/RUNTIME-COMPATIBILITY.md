# Adjustable Pantyhose v2.5.2 运行时兼容说明

> 发布版本：`2.5.2`
> 构建类型：CommonLibSSE-NG `flatrim`，单个 DLL 同时面向 SE 与 AE  
> 明确不支持：Skyrim VR、NPC、AutoProbe 和兼容数据库

## 支持范围

| 运行时 | 版本 | 当前证据 |
|---|---|---|
| Skyrim SE | `1.5.97` | `verified-morph`；现有核心玩家流程和 v2.5.1 菜单框架路径已由用户实机复测 |
| Skyrim AE 1.6.x 白名单 | 见下表 | `candidate-init-only`；允许候选初始化，但 AE 实机、SKEE 和视觉尚未验收 |
| Skyrim AE | `1.7.104` | `candidate-init-only`；不得标记为功能支持或 fully supported |
| Skyrim AE | `1.7.99` | `blocked-missing-skee-evidence`；当前策略在初始化前拒绝 |
| Skyrim AE | `1.6.678`（Epic） | 明确拒绝；不因连续版本区间自动放行 |
| 其他 SE/AE | 未列版本 | 明确拒绝；未知 1.6.x 和未知 1.7.x 均不放行 |
| Skyrim VR | — | 不支持 |

## RuntimePolicy 完整门禁

| 版本 | 加载 | 等级 | 说明 |
|---|---:|---|---|
| `1.5.97` | 允许 | `verified-morph` | 现有 morph 功能基线 |
| `1.6.317` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.318` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.323` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.342` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.353` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.629` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.640` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.659` | 允许 | `candidate-init-only` | GOG 候选初始化；非完整功能支持 |
| `1.6.678` | 拒绝 | `rejected-epic` | Epic/Windows Store 不在支持策略内 |
| `1.6.1130` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.1170` | 允许 | `candidate-init-only` | 候选初始化；非完整功能支持 |
| `1.6.1179` | 允许 | `candidate-init-only` | GOG 候选初始化；非完整功能支持 |
| `1.7.99` | 拒绝 | `blocked-missing-skee-evidence` | 缺匹配 RaceMenu/SKEE 公开证据 |
| `1.7.104` | 允许 | `candidate-init-only` | 仅候选初始化；未实机验证 |
| 其他版本 | 拒绝 | `rejected-unlisted` | 不在显式白名单 |

“代码允许初始化”不等于功能支持；SKEE 能加载也不等于换鞋、写回、读档和视觉已经
通过。只有 `CosAdaptivePantyhose.log` 记录精确版本并完成对应实机回归后，才能把该
精确版本提升为功能支持，不能外推到相邻版本。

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
| 本插件策略 | 拒绝加载 | 允许候选初始化 |
| RaceMenu/SKEE 本体 | 无匹配证据 | 公开 beta 候选 |
| Morph 写入回读 | 未验证 | 未验证 |
| 换鞋/读档/视觉 | 未验证 | 未验证 |
| 功能等级 | E：无证据 | D：候选，必须实机 |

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
幂等重试。已知鞋自动适配不依赖菜单是否成功注册。

缺少精确 Address Library 时，CommonLibSSE-NG 或 SKSE 加载器会在插件逻辑运行前
拒绝加载。这不是 profile 或鞋袜资产错误。

## 构建与导出

- `msvc-flatrim-release`：唯一发布的 SE+AE 通用构建。
- `msvc-se-release`：仅供开发者回归源码，不生成或发布单独 SE ZIP。
- 发布构建必须同时导出 `SKSEPlugin_Load`、`SKSEPlugin_Query` 和
  `SKSEPlugin_Version`。
- DLL 必须包含版本标记：
  `CosAdaptivePantyhose version marker: 2.5.2`。
- DLL 必须包含运行时标记：
  `CosAdaptivePantyhose runtime family: SE+AE`。

## AE 实机验证待办

1. 在至少一个精确 AE 1.6.x 环境以及 `1.7.104` 候选环境加载 DLL，并确认日志出现：
   `Runtime family: SE+AE`、`Runtime policy` 和实际 `Game version`。
2. 确认 `DataLoaded`、SKEE BodyMorph v4、TESEquipEvent 和菜单注册成功。
3. 重复已测 Cos 高跟、平底、光脚、换鞋、换袜和读档场景。
4. 检查新 crash log、HDT-SMP 外观和菜单布局。
5. 通过后才可把该精确 AE 版本标记为实机通过；不能由构建成功外推。
6. `1.7.99` 只有出现匹配的 RaceMenu/SKEE 构建和复验证据后才重新评估门禁。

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

仍待验证：

- v2.5.2 在 SE `1.5.97` 上对 RuntimePolicy、Namespaced `GetMorph` 和 Profile
  Override 隔离的运行时回归。
- 旧版和较新 API 兼容模式下的实际菜单注册。
- v2.5.1 缺少可选菜单能力时的降级行为。
- Skyrim AE 任一 1.6.x 精确版本的加载与外观。
- AE `1.7.104` 的 SKEE 初始化、写入回读、换鞋、读档和视觉表现。
- NPC/随从、AutoProbe、兼容数据库和 VR；这些不属于 v2.5.2 发布范围。

## 数据兼容边界

当前 `baseline.json`、profile 和资产证据来自 SE 1.5.97 整合 profile。运行时 DLL
支持 SE+AE 不等于自动兼容其他 AE 整合包中的不同插件名、FormID、ARMA 路径或
袜子 morph。目标资产仍必须通过当前 VFS winner 和 profile 验证。

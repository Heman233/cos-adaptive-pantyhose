# Adjustable Pantyhose 变更摘要

> 本页面向用户和支持人员，只保留版本级摘要。完整构建证据见发布报告和历史台账。

## v2.5.2 — 当前版本

- 运行时门禁改为显式、可执行的 RuntimePolicy。SE `1.5.97` 与明确列出的
  AE 1.6.x 使用完整 Morph/Preview 路径；AE `1.7.104` 使用静态兼容等级并允许
  完整路径；
  Epic `1.6.678`、未知版本和缺少匹配 SKEE 证据的 `1.7.99` 默认拒绝。
- 明确区分 `verified-morph`、`static-compatible` 与 `candidate-init-only`。
  AE 1.6.x 的完整路径依据 `2.5.1` 用户实机兼容证明和 `2.5.2` 静态增量回归
  放行；`1.7.104` 仅要求构建和静态验证，通过后可进入发布包，但不能写成
  fully supported。支持范围不外推到未列版本。
- `candidate-init-only` 现在是实际执行门禁：候选版本保留初始化、SKEE/菜单诊断、
  状态展示和日志，但普通 Morph、实时 Preview 和 Override 保存/删除均被阻止；
  Safe Uninstall 的清理写入使用独立安全意图继续工作。
- 未知鞋手动校准改为通过 `GetMorph(..., "CosAdaptivePantyhoseMorphKey")`
  读取本插件 Namespace；删除以聚合 `GetBodyMorphs` 作为自身值的路径。
- 精确 Namespace 值无法确认、SKEE 不可用或读取异常时，手动校准安全阻断，
  不再用历史值或插值结果猜测后写入。
- 逐鞋 Override 的运行时索引改为 `profileId + shoe FormKey` 作用域。同一双鞋
  在不同袜子 profile 下不再共享手动值；保存、恢复、删除、路径变化判断和 UI
  展示统一使用当前 profile。
- 未保存 Preview 同样改为 `(profileId, shoe FormKey)` 身份。切换 profile、换鞋、
  读档、新游戏和安全卸载都会清除不匹配预览；保存前再次核对当前 Snapshot Profile
  与鞋 FormKey，避免旧预览写入新 profile。
- `SaveCurrent` 现在会从当前实际穿戴重新解析 Profile，不把旧 Snapshot 的
  `profileId` 当作当前身份。Profile 名称或鞋履无法可靠重算时拒绝保存；预览失效
  到下一次完整评估之间，Snapshot 会保持 stale 并阻止重新注册或保存旧通道值。
- 缺少或包含无效 `profileId` 的旧记录保留为显式 legacy 数据，不自动应用到
  任意 profile。v1/v2 迁移保留原有 value、channel、时间和可恢复备份。
- Profile、Override、State 与辅助索引的 JSON 读取改用类型守卫；合法 JSON 中
  的错误字段类型不再触发未捕获 `nlohmann::json::type_error`。State 主文件与
  `.bak` 都损坏时会明确记录失败，不伪装成正常空数据。
- 新增独立原生行为测试，直接验证 RuntimePolicy、Candidate 普通写入阻止与安全
  清理放行、Namespaced `GetMorph`、Override/Preview 的
  `(profileId, shoeKey)` 隔离和 JSON/`.bak` 恢复；不以源码字符串代替行为。
- 本地验证：Python `77/77 PASS`，原生安全契约 `1/1 PASS`，2.5.2
  `flatrim` Release 构建成功；`1.7.104` 标记为 `static-compatible`，实机表现
  仍待反馈。

## v2.5.1

- 新增 SKSE Menu Framework 运行时能力探测，不再把文件存在或单次 API 查询当作
  最终结论。
- 支持当前 API、无 API 版本导出的旧版核心菜单接口，以及核心导出保持兼容的较新
  API。
- 在 `PostLoad`、`DataLoaded`、`PostLoadGame` 和 `NewGame` 幂等重试菜单注册。
- 缺少动态改名、主窗口关闭或菜单事件能力时局部降级；缺少必需的菜单/ImGui 导出时
  安全跳过并记录具体缺失项。
- 菜单框架问题不再影响已知鞋的自动适配；未知鞋仍需可用菜单完成手动校准。
- 构建与产物门禁更新到 v2.5.1；其 SE+AE flatrim 路径已有 Skyrim AE 1.6
  用户实机使用证明。
- 修正发布包 `meta.ini` 的 MO2 游戏标识为 `gameName=SkyrimSE`，并增加打包与产物
  回归门禁，避免安装时误报“此模组源于其他游戏”。
- 完整 Python 回归：`73/73 PASS`。
- N 网包精简为运行文件、元数据、第三方声明和完整许可证；文档、工具、测试和
  证据保留在 GitHub，PDB 仅属于本地/开发构建产物。

## v2.5.0 — 上一版本

产品与界面：

- 用户可见名称改为 `Adjustable Pantyhose`。
- DLL、数据目录、morph namespace 和 profile ID 保持 `CosAdaptivePantyhose` /
  `cos-caenarvon`，避免迁移已有用户数据。
- 默认菜单语言为 English，内置 `en` 和 `zh-CN`，支持外部 UTF-8 JSON 翻译。
- 重做第 1、2、4 页布局，长文本换行，按钮和表格不再依赖夸张宽度或横向滚动。

未知鞋：

- 默认策略为 `manual_required`。
- 未知鞋与受支持丝袜同时装备时显示已验证 profile 的可编辑通道。
- 未调整和保存前不自动写入；不猜平底或高跟。
- 拖动滑块进入预览，`Save and close` 后生成逐鞋覆盖。

兼容与验证：

- 只发布一个 SE+AE flatrim DLL。
- Skyrim SE `1.5.97` 玩家流程已由用户实机验收。
- 已知 AE `1.6.317`～`1.6.1179` 已构建运行时门禁，但尚未实机验收。
- Python 静态、数据、本地化、UI 和产物测试：`68/68 PASS`。
- 发布许可切换为 `GPL-3.0-or-later`，包内提供完整 GPL 文本、第三方许可文本、
  源码链接和 CommonLibSSE-NG 精确版本/提交记录。
- 公开源码仓库仅保留源码、构建/发布核心文件、核心文档、更新日志和许可证；
  历史报告、交接、计划、评论支持和发布文案改为本地资料。

范围外：

- NPC/随从。
- AutoProbe 或自动兼容数据库。
- Skyrim VR。

## v2.4.1

- 恢复 `Sailor_Garter_1` 的 `0008CA`、`000E0C` profile 记录。
- 重新启用五条实际 NIF/TRI winner 已验证的 Bunny Stocking 记录。
- 当前数据达到 186 active 袜子、43 袜子资产、196 profile FormKey、
  109 双鞋、0 pending、0 excluded。

## v2.4.0

- 增加 SE+AE flatrim 单 DLL 构建。
- 增加 profile verification 索引、任意多 morph 通道和扩展槽位。
- 增加资产 morph 索引、共享碰撞检查和 Rayzar 高风险诊断。

## v2.3.0

- 增加持久化通道账本和安全卸载基础。
- 扩展 Cosplay 数据并加入生命周期事件诊断。

## 版本状态说明

- `SE 1.5.97 已验证` 仅指当前玩家工作流。
- `AE 构建支持` 不等于 `AE 实机已验证`。
- 不同整合包的插件名、FormID、ARMA、资产路径和 morph 名可能不同；必须按当前
  VFS winner 和 profile verification 判断。

## 相关文档

- [V2.5.1-RELEASE-REPORT.md](V2.5.1-RELEASE-REPORT.md)
- [V2.5.0-RELEASE-REPORT.md](V2.5.0-RELEASE-REPORT.md)
- [RUNTIME-COMPATIBILITY.md](RUNTIME-COMPATIBILITY.md)
- [README.md](README.md)

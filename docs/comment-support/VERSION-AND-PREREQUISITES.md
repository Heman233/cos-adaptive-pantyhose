# 版本与前置依赖矩阵

> 对应版本：`Adjustable Pantyhose 2.5.0`
> 更新日期：2026-12-06
> 本文是评论区版本答复的权威正文；FAQ 和回复模板只链接或摘要本文。

## 1. 先区分三个项目

| 名称 | 实际文件/身份 | 与当前项目的关系 |
|---|---|---|
| `Adjustable Pantyhose` | `CosAdaptivePantyhose.dll`，当前版本 `2.5.0` | 当前独立二创插件，只保留一个形态：SE+AE `flatrim` 通用 DLL |
| `AdeptivePantyhose` | 旧原作通常为 `AdeptivePantyhose_SE.dll` 等 | 不应和当前插件同时启用；只有用户明确回退旧方案时才使用其对应版本 |
| `Automatic Stocking Adaptation for Heel` | 独立第三方 DLL | 不是当前插件的前置；多个 morph 提供者不应同时写同一通道 |

`Adjustable Pantyhose` 是兼容与适配附加组件，不是服装包。原 Cos/Caenarvon
袜子、鞋和身体资产仍需由用户单独安装。

## 2. 当前 Adjustable Pantyhose 2.5.0 的必需条件

| 项目 | 要求 | 说明 |
|---|---|---|
| 游戏 | Skyrim SE `1.5.97`，或运行时门禁列出的 AE `1.6.x` | SE 已用户实机验收；AE 构建支持但未实机验收 |
| SKSE | 与精确游戏版本匹配的 SKSE 构建 | 不能用 SE 版 SKSE 启动 AE，反之亦然 |
| Address Library | 与精确游戏版本匹配 | SE 通常为 `version-1-5-97-0.bin`；AE 为对应的 `versionlib-1-6-xxx-0.bin` |
| RaceMenu / SKEE | RaceMenu 可用，且 SKEE `BodyMorph` 至少为 v4 | 没有 BodyMorph 时插件无法写入受管 morph |
| SKSE Menu Framework | 与目标运行时兼容的版本 | 菜单、手动校准、预览和 profile 操作需要它 |
| 原始服装资产 | 用户要穿的 Cos/Caenarvon 袜子、鞋及其身体/骨架条件 | 插件不包含任何第三方服装网格 |
| morph 目标 | 当前袜子资产实际包含 profile 所需的 shape/morph | 通道名不必固定为 `NoHeel` |
| 旧提供者 | 旧 `AdeptivePantyhose` DLL、旧 OAR-IED 同名 DLL 等保持禁用 | 当前插件检测到冲突会暂停自动写入 |

### 2.1 菜单框架与未知鞋

SKSE Menu Framework 对以下操作是必需的：

- 打开游戏内菜单。
- 编辑未知鞋通道。
- 实时预览。
- 保存或撤销逐鞋覆盖。
- 执行和恢复安全卸载。

日志有三种不同状态：

```text
SKSE Menu Framework registered (API 1)
```

菜单可用。

```text
SKSE Menu Framework is not installed; automatic matching remains available
```

没有找到框架 DLL。已知鞋自动匹配仍可能工作，但菜单和未知鞋校准不可用。

```text
SKSE Menu Framework API is unavailable; menu registration skipped
```

框架文件可能存在，但 API 没有加载。此时未知鞋可能已被识别为
`manual_required` 且 `channels>0`，但用户没有滑块入口完成校准。

### 2.2 当前插件不需要的东西

- 不需要安装旧原作 `AdeptivePantyhose` 插件来“解锁”当前插件。
- 不需要给当前插件单独选择 SE-only DLL；发布包只有一个通用 DLL。
- 不需要给当前插件 ESP/ESL 排序项；发布包没有对应 ESP/ESL。
- 不需要为普通安装重新运行 BodySlide；只有替换/重建袜子 TRI、NIF、
  身体/服装预设或修复资产路径时才涉及网格重建。
- 旧讨论中的 `SexLab Aroused` / `Killer Heels` 关键词流程不是当前
  `Adjustable Pantyhose 2.5.0` 文档列出的必需前置。第三方服装是否命中当前
  profile，仍要以其 FormKey、资产和 morph 证据为准。

## 3. 当前版本支持的运行时

| 运行时 | 版本 | 证据状态 |
|---|---|---|
| Skyrim SE | `1.5.97` | v2.5.0 用户实机验收通过：菜单、语言切换、未知鞋手动适配、保存/恢复和布局 |
| Skyrim AE | `1.6.317`、`1.6.318`、`1.6.323`、`1.6.342`、`1.6.353`、`1.6.629`、`1.6.640`、`1.6.659`、`1.6.678`、`1.6.1130`、`1.6.1170`、`1.6.1179` | 已构建运行时门禁；均未由本地 AE 实机验收 |
| 其他 AE 补丁或未来版本 | 不在当前门禁列表 | 插件会在 `SKSE::Init` 前拒绝；不要承诺兼容 |
| Skyrim SE `1.7.104` | 不是 SE `1.5.97` 运行时 | 当前版本不支持；评论区不可与 AE `1.6.x` 或 SE `1.5.97` 混答 |
| Skyrim VR | 不支持 | 不属于 v2.5.0 范围 |

“已构建支持”只表示 DLL 的运行时门禁和代码路径包含该版本，不表示该精确 AE
版本已经通过游戏内加载、SKEE、菜单、换装和视觉验收。

## 4. 旧原作 AdeptivePantyhose 的版本规则

只有用户明确选择 CharleneHoo 的原作、而不是当前 `Adjustable Pantyhose` 时，
才使用下表。不要把下表写进当前版本的安装说明。

| 原作运行时 | 原作版本 | 附加条件 |
|---|---|---|
| Skyrim SE `1.5.97` | `AdeptivePantyhose v3.0.2` | SE final/frozen build |
| Skyrim AE `1.6.1130+` | `AdeptivePantyhose v3.0.6+` | 原作评论要求 RaceMenu `0.4.19.13+`，以及带 `IActorUpdateManager v2` 的 SKEE |
| Skyrim SE `1.5.97` + 原作 `v3.0.3+` | 不兼容 | 原作 `v3.0.3+` 不支持 SE；可能出现崩溃或 no-op/degraded state |

原作也要求同一时间只保留一个提供者 DLL，例如 `_SE`、`_AE`、`_SE_Log`、
`_AE_Log` 不能同时启用。当前二创版同样不允许与这些旧 DLL 并存。

原作版本表来源：

- Nexus mod `153619` 置顶评论 `162168508`，CharleneHoo，2025-11-27：
  `Supported versions`、SE 使用 v3.0.2、AE 1.6.1130+ 使用 v3.0.6+。
- Nexus mod `153619` 评论 `179576667`，CharleneHoo，2026-11-11：
  再次明确 SE 1.5.97 的 v3.0.2 是正确且最终的构建。

## 5. 原服装资产是否要求固定版本

当前本地资料没有把 Cos/Caenarvon 原服装包锁定到一个统一的上游版本号。
内置 `cos-caenarvon` profile 是从当前已验证的 VFS winner 生成的，因此判断标准是
资产合同是否仍匹配，而不是只看服装包文件名或一个模糊的“最新版”：

- 插件名、FormKey 和本地记录仍能匹配。
- ARMA/NIF 路径和当前 VFS winner 一致或仍能被资产规则识别。
- 袜子实际拥有 profile 所需的 morph shape。
- 鞋履能被 FormKey、资产指纹、关键词或玩家校准解析。
- 菜单显示正确 profile，日志对当前袜子报告 `applicable=true` 且 `channels>0`。

如果用户替换了服装包、使用转换版、改了 ARMA 路径或使用同名但不同 FormID 的版本，
即使外观相似，也要按新资产重新验证。未知鞋可手动校准；缺少目标 morph 的袜子不能
只靠调整滑块“修出来”。

## 6. 常见前置错误对照

| 现象 | 首先检查 | 不要先做什么 |
|---|---|---|
| MO2/SKSE 报插件不兼容 | 游戏精确版本与 SKSE 是否匹配；版本是否在门禁列表 | 不要先重刷 BodySlide |
| 缺少 Address Library 或版本库 | `version-1-5-97-0.bin` 或对应 `versionlib-1-6-xxx-0.bin` | 不要继续强制启动 |
| `SKEE BodyMorph 不可用` | RaceMenu/SKEE 是否加载、BodyMorph 是否至少 v4 | 不要把它当成袜子 profile 错误 |
| 菜单里没有插件 | SKSE Menu Framework、DLL winner、`skse64.log` | 不要先删除 `overrides.json` |
| 显示旧 DLL 冲突 | 旧 `AdeptivePantyhose`、OAR-IED 或 Automatic DLL 是否仍启用 | 不要同时保留多个提供者 |
| 装了但外观不变 | 当前袜子/profile/morph/通道和冲突状态 | 不要先猜成“前置版本一定错了” |
| 未知鞋不自动适配 | 默认策略是手动适配，不猜平底或高跟 | 不要强行套普通高跟值 |
| MO2 报缺少 `MSVCP140D.dll` 等 | 是否误用了 Debug DLL | 不要安装调试运行库来绕过；重新下载正式 v2.5.0 Release 包 |

## 7. 禁止外推的兼容结论

- SE 验收通过不等于 AE 实机通过。
- 单个 AE 版本通过不等于所有 `1.6.x` 通过。
- 已知 FormKey 通过不等于其他 Cosplay 整合包、改名插件或转换版通过。
- CBBE/3BA 资产通过不等于 BHUNP、UBE 或其他身形自动兼容。
- 玩家支持不等于 NPC、随从或生物支持。
- 静态构建、单元测试和菜单加载通过不等于 HDT-SMP、动画、鞋袜穿模和长时间性能
  已经验收。

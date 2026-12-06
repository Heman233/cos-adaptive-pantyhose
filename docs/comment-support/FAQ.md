# Adjustable Pantyhose 评论常见问题

> 适用版本：`2.5.0`
> 前置和版本细节以
> [VERSION-AND-PREREQUISITES.md](VERSION-AND-PREREQUISITES.md) 为准。

## 1. 我应该下载哪个文件？

下载 `Adjustable Pantyhose-v2.5.0.zip`。包内只有一个 SE+AE `flatrim` DLL，
不再分别提供 SE-only 和 AE-only 包。

## 2. 我还需要安装原来的 AdeptivePantyhose 吗？

不需要。当前 `Adjustable Pantyhose` 是独立替代插件。旧
`AdeptivePantyhose_SE.dll` 和旧 OAR-IED 兼容 DLL 应保持禁用并二选一。

## 3. 评论里说 SE 用 3.0.2、AE 用 3.0.6+，这是真的吗？

这是 CharleneHoo 原作 `AdeptivePantyhose` 的版本规则，不是当前二创版
`Adjustable Pantyhose 2.5.0` 的规则。当前版两者使用同一个通用 DLL。

## 4. 原服装包和具体版本需要安装吗？

需要安装你要使用的 Cos/Caenarvon 袜子、鞋及其原资产。当前资料没有锁定一个统一
上游服装包版本号；关键是 FormKey、ARMA/NIF winner 和实际 morph 仍与 profile
匹配。转换版或改动较大的版本需要单独验证。

## 5. SE 1.5.97 能用吗？

能。v2.5.0 的玩家流程已在 Skyrim SE `1.5.97` 实机验收。

## 6. AE 能用吗？

代码和运行时门禁覆盖已知 AE `1.6.317`～`1.6.1179`，但本地没有 AE 可执行文件，
因此尚未完成 AE 实机验收。精确 AE 版本必须结合匹配的 SKSE 和 Address Library。

## 7. 1.7.104 能用吗？

当前 v2.5.0 不支持 Skyrim SE `1.7.104`。它不是受支持的 SE `1.5.97` 或
AE `1.6.x` 运行时，也不能从已经构建的 AE 路径外推兼容。

## 8. 为什么 SKSE 或 MO2 提示 DLL 不兼容？

先确认游戏精确版本、SKSE 和 Address Library 三者一致，并确认版本在门禁列表。
缺少匹配版本库时，加载器可能在插件业务逻辑运行前就拒绝加载。

## 9. 为什么菜单里没有 Adjustable Pantyhose？

依次检查：

1. `SKSE Menu Framework` 是否安装并加载。
2. `SKSE/Plugins/CosAdaptivePantyhose.dll` 是否是当前 profile 的 winner。
3. `skse64.log` 是否显示插件加载。
4. 游戏版本是否在支持门禁内。
5. 是否同时启用了旧 morph 提供者。

## 10. 为什么提示 “SKEE BodyMorph 不可用”？

检查 RaceMenu/SKEE 是否与当前游戏版本匹配，并确认 `BodyMorph` 至少为 v4。
该错误不是靠重刷 BodySlide 解决的依赖问题。

## 11. 为什么提示旧 DLL 冲突？

停用旧 `AdeptivePantyhose` DLL、OAR-IED 补丁中的同名旧 DLL，以及
`Automatic_Stocking_Adaptation_for_Heel.dll` 等会写同一 morph 的提供者，然后
完全重启游戏。不要依赖只切换一条 MO2 条目来卸载已加载 DLL。

## 12. 我可以和 Automatic Stocking Adaptation 一起用吗？

不建议同时自动写入相同 Actor morph。两者都是提供者，可能导致写入互相覆盖或结果
不稳定。需要比较时一次只启用一个，并重新启动游戏。

## 13. 装了插件但外观没有变化，先查什么？

先看菜单和日志，不要先重刷网格：

- 当前袜子是否被识别为 `applicable=true`。
- 是否显示有效 profile 和 `channels>0`。
- SKEE BodyMorph 是否可用。
- 安全卸载是否还处于暂停状态。
- 是否有旧 DLL 冲突。
- 当前袜子是否真的包含 profile 使用的 morph shape。

## 14. 平底鞋、运动鞋或光脚会自动处理吗？

受支持的已知平底鞋和光脚会使用 profile 的平脚端映射。未知鞋默认进入手动适配，
不会自动猜成平底或高跟。你可以在设置中选择明确的未知鞋策略。

## 15. 未知鞋为什么没有自动效果？

这是默认安全行为。未知鞋没有可靠的高度输入时，插件保留当前总体 morph 并显示可编辑
通道；调整后点“保存并关闭”才会建立逐鞋覆盖。

## 16. 调整后直接关闭菜单，为什么值又恢复了？

直接关闭会撤销未保存预览。需要持久化时点击“保存并关闭”；想放弃则使用
“撤销预览”。

## 17. BHUNP、UBE 或其他身形能直接用吗？

不能仅凭 CBBE/3BA 内置 profile 外推。必须确认目标袜子实际拥有所需 morph 端点，
且鞋履可被解析。UBE 可能有多个共享通道；BHUNP 转换可能缺少 `NoHeel` 或其他
角度 shape。缺少目标时应报告 unsupported，而不是猜值。

## 18. 支持 NPC、随从或 VR 吗？

不支持。v2.5.0 只处理玩家；NPC/随从、AutoProbe、自动兼容数据库和 Skyrim VR
都不在发布范围内。

## 19. 第一次安装需要重刷 BodySlide 吗？

普通启用不需要。只有替换或重建袜子 TRI/NIF、修改身体或服装预设、修改 ARMA/NIF
路径，或修复资产冲突时，才需要重建相应网格。

## 20. 更新时要保留哪些文件？

更新或重装前保留：

```text
SKSE/Plugins/CosAdaptivePantyhose/settings.ini
SKSE/Plugins/CosAdaptivePantyhose/overrides.json
SKSE/Plugins/CosAdaptivePantyhose/state.json
```

MO2 可能把这些运行时文件写入 `Overwrite`。不要用发布包中的默认文件覆盖现有玩家数据。

## 21. 卸载前要做什么？

先在菜单执行：

```text
SKSE Menu Framework -> Adjustable Pantyhose -> Settings -> Safe Uninstall
```

等待清理和暂停写入完成，再另存新档、退出游戏和 MO2，最后停用模组。详细边界见
[UNINSTALL-SAFETY.md](../UNINSTALL-SAFETY.md)。

## 22. MO2 提示缺少 `MSVCP140D.dll`、`VCRUNTIME140D.dll` 怎么办？

这些是 Debug CRT 名称，不应通过安装调试运行库绕过。确认下载的是正式
`Adjustable Pantyhose-v2.5.0.zip`，校验 SHA256，并删除误装的其他 Debug DLL。

## 23. 反馈问题时至少要给什么？

请提供精确游戏版本、插件版本、SKSE 版本、Address Library 文件名、
RaceMenu/SKEE 版本、SKSE Menu Framework 版本、当前袜子和鞋的 FormKey、
`CosAdaptivePantyhose.log` 和 `skse64.log` 的相关片段，以及外观问题截图。
可使用 [ISSUE-REPORT-TEMPLATE.md](ISSUE-REPORT-TEMPLATE.md)。

## 24. 日志显示 `SKSE Menu Framework API is unavailable` 怎么办？

这表示框架文件可能存在，但菜单 API 没有成功取得，所以菜单没有注册。检查
`skse64.log` 中 `SKSEMenuFramework.dll` 是否真正加载，并安装与游戏、SKSE
精确版本兼容的框架。修复后应看到：

```text
SKSE Menu Framework registered (API 1)
```

已知鞋的自动匹配仍可能工作，但没有菜单时无法完成未知鞋手动校准。

## 25. `overrides=0` 或同 ID profile 替换警告是不是坏了？

`overrides=0` 只表示还没有玩家逐鞋覆盖，不是错误。

正常的包内 `cos-caenarvon` 流程中，先加载的基线副本会被 `profiles` 目录中的
`cos-caenarvon.json` 替换。若后续显示 `1 loaded, 0 invalid`，并且装备日志能匹配
`profile='cos-caenarvon'`，通常不是故障。

## 26. 某个鞋属于哪个 Cos 包和哪个 BodySlide 文件？

需要同时回答服装包、`.osp` 文件、SliderSet 项目名和输出 NIF。查询步骤与已确认示例见
[ASSET-LOOKUP.md](ASSET-LOOKUP.md)。

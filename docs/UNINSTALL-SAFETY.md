# v2 卸载安全性与存档影响

> 适用范围：`Cos 专属自适应丝袜 / Hosiery Foot Adaptation` v2.x  
> 当前依据：v2.2.0 源码、SKEE BodyMorph 接口和现有实机证据  
> 状态：v2.1.0 一键安全卸载已由用户实机确认正常；跨卸载专项长期测试仍保留

## 1. 结论

卸载本插件不会永久破坏角色的骨骼、脚部骨骼姿态、基础体型、种族、装备或存档结构。
一般可以继续使用原存档。

需要保留的风险结论是：

```text
不建议把“卸载后一定完全无残留”写成保证。
```

本插件不直接修改存档/NIF/TRI/ESP，但会通过 SKEE BodyMorph 向玩家 Actor 写入
`NoHeel` 或其他 profile 通道。卸载后最可能出现的问题是 SKEE 保留最后一次 Actor
morph，导致袜子脚部仍保持卸载前的外观；这不是存档损坏，也不会改变角色裸脚骨骼。

## 2. 插件实际写入了什么

本插件使用独立 namespace：

```text
CosAdaptivePantyhoseMorphKey
```

运行期通过 SKEE：

```text
ClearMorph(actor, morphName, namespace)
SetMorph(actor, morphName, namespace, value)
UpdateModelWeight(actor)
```

写入的是 Actor 级 BodyMorph 值，不是：

- 脚部骨骼旋转、位置或缩放；
- 角色基础身体预设；
- NIF/TRI 顶点文件的永久修改；
- ESP/ESL 记录；
- Papyrus 任务、脚本或全局变量；
- 直接编辑 `.ess` / `.skse` 存档字节。

因此，即使某个 morph 值残留，也只影响包含对应 morph shape 的服装网格。

## 3. 关于 co-save 的准确表述

本项目文档此前的“不写 co-save”应理解为：

> 本插件不自行创建或直接写 SKSE co-save 格式。

不能进一步推导为：

> SKEE 一定不会把通过接口写入的 Actor morph 保存到自己的数据中。

当前本地 `IBodyMorphInterface` 包含明确的序列化版本常量：

```text
kSerializationVersion1
kSerializationVersion2
kSerializationVersion3
kSerializationVersion = kSerializationVersion3
```

这证明 SKEE BodyMorph 自身存在序列化契约，但仅凭头文件不能确定当前载入路径一定把
本次 namespace 的值跨存档保留。实际行为必须用专项卸载/读档测试确认。

## 4. 卸载后可能出现的三种结果

| 结果 | 判断 | 风险 |
|---|---|---|
| 袜子脚形恢复正常 | SKEE 未保留该值，或当前资产重新初始化后不再应用 | 无可见残留 |
| 袜子保持卸载前脚形，但骨骼和裸脚正常 | SKEE 保留了最后一次 Actor morph | 可见状态残留，不是存档损坏 |
| 重新启用旧 AdeptivePantyhose 后脚部形变叠加 | 本插件 namespace 的残留值与旧提供者共同贡献同一 morph | 需要先清除 v2 morph，再切换提供者 |

SKEE 的 morph 由 namespace key 分项管理，所以“卸载 DLL”不等于自动调用
`ClearMorph`。v2.2.0 已提供“一键安全卸载（清理并暂停写入）”和“恢复自动适配”入口。

候选 `2.3.0` 增加了 `state.json` 历史通道账本。每次实际写入前先原子持久化通道名及
首次/最近使用时间；安全卸载清理以下集合的并集：

```text
持久化历史通道 + 当前内存 last-applied + 当前快照中由本插件托管的通道 + 已知 NoHeel
```

仅在某 profile 或 override 中声明、但从未由本插件实际写入的通道不会进入清理集合，
避免误清其他提供者的同名 morph。账本损坏时尝试 `state.json.bak`；账本无法持久化时，
本次自动写入会中止。若 `settings.ini` 无法持久化“暂停自动写入”，安全卸载会在清理
任何通道前中止。

当前实验分支还会在暂停状态持久化后清除 `clipping-masks.json`（含共享
`appearance` 与逐鞋 `shoe` 两层）和 `shape-fit-results.json`，并删除可由加载器恢复
旧内容的 `.bak` 副本。任一文件清理或回滚失败时，安全卸载保持暂停状态、停止后续
Morph 清理并报告失败；`overrides.json`、Profile、打包的平脚参考与原始 NIF/TRI
不会因这一步被删除。

## 5. 推荐的安全卸载测试

不要直接删除 Mod 后覆盖原存档。建议使用独立测试存档：

1. 进入安全室内场景，创建一个新的基线存档。
2. 备份活动安装中的 `overrides.json`。
3. 保持 v2 启用并进入游戏。
4. 在菜单“设置 → 安全卸载”点击“一键安全卸载（清理并暂停写入）”。
5. 确认菜单显示自动 morph 写入已暂停，且托管通道为空。
6. 另存为新的测试存档，不覆盖原存档。
7. 退出游戏，再关闭 MO2。
8. 禁用或卸载“Cos 专属自适应丝袜”。
9. 如果准备恢复旧方案，再启用原 AdeptivePantyhose 与 OAR-IED 补丁。
10. 启动游戏并读取测试存档，检查袜子脚部和裸脚状态。

不要在游戏运行中仅切换 MO2 条目来“卸载”已经加载的 DLL。必须结束游戏进程后
再改变 Mod 状态。

## 6. 结果判定

- 脚部恢复正常：没有可见残留，可以继续使用该存档。
- morph 外观保留但骨骼正常：重新启用 v2，清除本地挂载通道后另存；不要直接把
  残留值解释为存档损坏。
- 旧提供者与新残留叠加：恢复卸载测试前的备份，先清理 v2 namespace，再切换提供者。
- 角色脚部骨骼、身体预设或装备本身异常：该症状超出本插件已写入数据的解释范围，
  应另做 SKEE、RaceMenu、骨架和当前资产 winner 诊断。

## 7. 当前可用的清理方式

v2.2.0 提供专用卸载清理按钮。一次触发会：

```text
收集本插件已知全部通道
→ 对当前玩家逐个 SetAbsolute(0)
→ 延迟 UpdateModelWeight
→ 持久化暂停自动写入
→ 显示安全卸载状态
```

通道集合来自已载入 profile、玩家 override、当前快照和上次实际应用记录。该操作
不会删除 `overrides.json`，也不会自动保存游戏。如果误操作，在退出游戏前点击
“恢复自动适配”即可重新启用。

## 8. 备份与回滚

文档更新前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.0.1-before-uninstall-doc-20261204
```

一键安全卸载实现前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.0.1-before-safe-uninstall-20261204
```

插件修复前备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.0.0-before-menu-footstate-20261204
```

当前活动 MO2 安装和用户 `overrides.json` 不得在未确认的情况下被本文档流程自动修改。

## 9. 一键安全卸载实现契约

v2.2.0 已实现“一键安全卸载”：

1. 对该 Actor 的每个已管理通道调用 `ClearMorph`；
2. 立即 `UpdateModelWeight`；
3. 持久化暂停自动写入，避免换装事件再次应用；
4. 显示清理结果并要求用户另存，再退出游戏卸载；
5. 保留“恢复自动适配”反向操作。

实验分支的当前顺序以插件遮罩、Shape Fit 结果和首次接管前原始分区为准：先确认或
放弃未保存草稿，回滚待保存校准并恢复原始分区，再持久化暂停状态、清理实验数据，
最后才清零 Morph。`state.json` 通道账本保留，供后续人工或脚本清理继续追溯。

实机卸载测试完成前，卸载安全结论保持为：

```text
不损坏基础人物和存档结构；
但不保证 SKEE Actor morph 跨卸载完全无残留。
```

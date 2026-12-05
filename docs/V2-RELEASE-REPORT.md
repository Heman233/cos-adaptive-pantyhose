# Hosiery Foot Adaptation v2.2.0 发布报告

> 构建日期：2026-12-04  
> 目标运行时：Skyrim Special Edition 1.5.97  
> 发布状态：静态构建与契约测试通过；实机效果待用户实测

## 结论

v2.2.0 将默认鞋袜数据扩展到当前 profile 中所有活跃 Cosplay 鞋袜来源：

- 扫描 `[Caenarvon] Cosplay Pack.esp`、Basics、Bunny、Casual、Gala、
  Heels Sound Patch、ENB patch 和 `The Thief Master Cosplay.ESP`。
- 共扫描 1471 条 ARMO、1472 条 ARMA。
- 默认支持扩展为 184 条袜子记录、109 双鞋。
- 179 条 active 袜子、5 条已知大小写冲突 pending、2 条非脚部吊带排除。
- 101 双高跟、8 双平底。
- 40 个 active 袜子资产对全部通过当前 VFS winner 的 `NoHeel` 检查。

v2.1.1 集中修复菜单可读性与交互语义：

- “适配档案”页将可见标题放到下拉框上方，并让下拉框使用可用宽度。
- “重新载入档案”移到下拉框下一行，不再被菜单右缘裁切。
- 脚部状态改为只读显示，同时显示数值和光脚/低跟/中跟/高跟档位。
- 删除重复且难以观察变化的脚部状态滑块。
- 手动校准统一使用 profile 的最终 morph 通道滑块。
- v2.1.0 的一键安全卸载实现保持不变，用户已实机确认正常。

v2.1.0 增加一键安全卸载：

- 清除本插件全部已知 morph 通道并刷新模型。
- 持久化暂停自动写入，防止换装后重新应用。
- 不删除 `overrides.json`，不自动保存游戏。
- 提供“恢复自动适配”反向操作。
- 卸载流程约束统一记录在 `UNINSTALL-SAFETY.md`。
- 新增面向玩家的 `USER-MANUAL.md`，覆盖安装、菜单、校准、profile、升级和安全卸载。

v2.0.0 已完成玩家核心重构：

- 保留 v1.1.0 的 31 条 Cos 袜子、25 双鞋和光脚映射。
- 从单一 `NoHeel` 扩展为任意多 morph 通道。
- 引入可导入、校验、诊断的 `StockingProfile`。
- `heelElevation` 使用连续脚部状态，内置高跟映射 1.0、平底/光脚映射 0.0。
- 鞋履解析顺序为玩家校准、FormKey、资产指纹、关键词、显式保底、未解析。
- 未知鞋默认不猜值，并清除本插件之前拥有的通道。
- `overrides.json` 可读取 v1/v2；首次读取 v1 时保留 `.v1.json`，后续保存为 v2。
- 菜单新增档案页、逐通道预览、首选 profile 和未知鞋策略。
- 新增只读 profile/鞋履诊断 CLI 与离线几何检查协议。

## 静态验证

| 项目 | 结果 |
|---|---|
| Python 数据、契约、UI、版本一致性与手册回归测试 | 22/22 |
| 内置 profile | 179 条 active 袜子、109 条鞋规则 |
| Release DLL | x64 Windows GUI，2,374,144 bytes |
| DLL 导出 | `SKSEPlugin_Load`、`SKSEPlugin_Query`、`SKSEPlugin_Version` |
| DLL SHA256 | `5BE7F28CA126D54DAC78A5EE1F5A05065E4BE9B5019BB6F1CBF22AACF3903ADD` |
| PDB SHA256 | `52187F299F9188387208ED757200DAFB068A1ECCBDA9EBA2552E471D20DBC8FF` |
| ZIP SHA256 | 以 `dist\Cos专属自适应丝袜-v2.2.0.zip.sha256` 和交接文档为准 |
| ZIP 必需文件 | DLL、PDB、用户手册、卸载说明和 `meta.ini` 均存在 |
| baseline/profile | `ok=true`；179 条 active 袜子、109 双鞋、1 个有效内置 profile |

## 实机门禁

用户已确认 v2.1.0 的一键安全卸载功能正常。以下项目仍需对 v2.2.0 做新一轮实机确认：

- 适配档案页的完整下拉框和“重新载入档案”按钮可见。
- 鞋子管理页只有 morph 通道滑块，脚部状态数值和档位清晰可见。
- Cosplay Basics、Bunny、Casual、Gala 和 The Thief Master 新鞋袜能被自动识别。
- 光脚、低跟、中跟和高跟外观。
- Cos 高跟/平底回归。
- 未知鞋不写入及“学习当前鞋”。
- 多通道预览、撤销、保存并关闭。
- 玩家覆盖跨进程恢复。
- 换鞋、换袜、读档、新游戏。
- HDT-SMP、OAR-IED、动画和长时间性能。

## 回滚

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.1.0-before-menu-profile-polish-20261204
```

活动 MO2 安装未在本轮修改。部署 v2.2.0 前必须另行确认，并保留活动
`overrides.json` 中的用户数据。

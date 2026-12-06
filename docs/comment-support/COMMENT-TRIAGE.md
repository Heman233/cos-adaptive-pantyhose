# 评论区问题分流表

> 内部使用。先判断问题属于哪一类，再选择最短回复；不要一开始就让用户重刷网格。

## 1. 身份和版本

| 评论内容 | 先问/先查 | 使用文档 |
|---|---|---|
| “SE/AE 下哪个版本？” | 用户说的是当前二创版还是原作 | [VERSION-AND-PREREQUISITES.md](VERSION-AND-PREREQUISITES.md) |
| “3.0.2/3.0.6 是前置吗？” | 是否混用了原作版本表 | 模板 2 |
| “1.7.104 支持吗？” | 当前门禁不包含该版本 | FAQ 7、模板 10 |
| “AE 能用吗？” | 要求精确版本和日志，不承诺 ready | FAQ 6、模板 3 |

## 2. 加载与依赖

| 症状 | 判断 | 回复 |
|---|---|---|
| MO2 报插件不兼容 | 游戏/SKSE/Address Library 不匹配 | FAQ 8 |
| 缺少 `versionlib-*.bin` | Address Library 缺失或版本不对 | FAQ 8 |
| 缺少 `MSVCP140D.dll` | Debug DLL/错误包 | FAQ 22、模板 8 |
| `BodyMorph 不可用` | RaceMenu/SKEE 未加载或低于 v4 | FAQ 10 |
| 菜单不存在 | Menu Framework、DLL winner、SKSE 日志 | FAQ 9、模板 4 |
| `SKSE Menu Framework API is unavailable` | 框架 DLL 未初始化、版本不符或被覆盖 | FAQ 24、模板 11 |
| `overrides=0` | 尚未保存逐鞋覆盖，不是错误 | FAQ 25 |
| 同 ID `cos-caenarvon` 被替换 | 正常基线副本被包内 profile 替换 | FAQ 25 |
| 旧 DLL 冲突 | 两个以上 morph 提供者 | FAQ 11、模板 4 |

## 3. 外观与资产

| 症状 | 判断 | 回复 |
|---|---|---|
| 穿了袜子但无变化 | 先看 profile、applicable、channels、morph | FAQ 13、模板 5 |
| 平底鞋仍像高跟 | 鞋被错误解析或未知策略不对 | FAQ 14 |
| 换鞋后沿用旧值 | 未知鞋手动适配或覆盖/策略问题 | FAQ 15 |
| 未知鞋没有效果 | 默认等待手动校准 | FAQ 15、模板 6 |
| BHUNP/UBE 不能用 | 缺少目标 morph 或共享碰撞 | FAQ 17、模板 7 |
| 需要重刷 BodySlide | 只有资产/路径/预设变更时 | FAQ 19 |
| 询问 Cos 包、OSP 或 SliderSet | 必须查 FormKey、ARMA、winner 和 OSP | ASSET-LOOKUP.md、模板 12 |

## 4. 功能边界

| 需求 | 回复边界 |
|---|---|
| NPC/随从 | v2.5.0 未实现 |
| VR | 不支持 |
| AutoProbe/自动数据库 | 不在发布范围 |
| 任意第三方鞋自动适配 | 不猜值；需 profile、校准和资产证据 |
| 所有 AE 1.6.x 已通过 | 只能在精确版本实机日志存在时这样说 |

## 5. 回复质量检查

发送前检查：

- 没有要求用户安装旧原作插件来使用当前二创版。
- 没有把原作 `v3.0.2/v3.0.6+` 当成当前插件的版本要求。
- 没有把 SE 验收外推到 AE、NPC 或 VR。
- 没有在缺少日志时猜测“一定是 BodySlide/前置版本”问题。
- 外观问题已经请求 FormKey、profile、日志和截图。
- 冲突建议是“只保留一个提供者并重启”，不是同时保留。

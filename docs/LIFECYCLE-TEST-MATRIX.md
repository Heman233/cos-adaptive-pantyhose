# LIFE-01 装备生命周期实机矩阵

> 状态：`2.5.0`；SE 1.5.97 已由用户实机验收，AE 实机待测
> 目标：Skyrim SE `1.5.97`；Skyrim AE `1.6.x` 实机待测
> Profile：`中配着色器 - SexLab P+ 测试`  
> 原则：只使用装备事件和最终快照；禁止固定 sleep、逐帧轮询或猜测式延迟。

当前发布口径：S09、S11、S12 由用户人工确认；S03、S10 按用户指定采用静态
通过；S04 保留为共享 morph 扩展接口，不作为当前发布阻塞项。

## v2.5.0 菜单本地化回归

| 检查 | 结果 | 预期 |
|---|---|---|
| 默认语言 | SE 实机通过 | 新安装默认 `en` |
| English 切换 | SE 实机通过 | 菜单、状态、帮助和错误文本为 English |
| 外部 JSON | 静态通过 | 可覆盖内置键并新增语言 |
| 长文本 | SE 实机通过 | 状态、警告和活动记录换行，不依赖横向滚动 |
| 长表格内容 | SE 实机通过 | 鞋名和 FormKey 自动换行，列宽可调整 |
| 页签重命名 | SE 实机通过 | 切换语言后重新打开菜单，页签完整可见 |
| 字体缺失 | 静态通过 | 不闪退；记录日志并保持可操作 |

## 证据要求

每次场景记录：

- 场景 ID、候选版本和 profile 名称。
- `CosAdaptivePantyhose.log` 中的 `[Lifecycle] EquipEvent`、`[Lifecycle] ChannelCommit`、
  `[Apply]` 和 `PostLoadGame` 行。
- 最终 channel 名称与数值。
- 外观结果：袜尖、后跟、脚背、鞋底和共享 morph 网格。
- 是否新增 crash、卡死、持续任务或性能异常。
- 截图或 DevBench capture 路径（可用时）。

## 必测场景

| ID | 操作 | 预期 |
|---|---|---|
| LIFE-S01 | 先穿袜，再穿鞋 | 最终 channel 集合与数值和参考基线一致 |
| LIFE-S02 | 先穿鞋，再穿袜 | 最终结果与 S01 一致 |
| LIFE-S03 | 同帧穿袜和鞋 | 最终结果与 S01/S02 一致，无错误基准残留 |
| LIFE-S04 | 同帧穿袜、鞋和脚趾甲/共享 morph 网格 | 共享网格不被意外清零，无悬浮和闪退 |
| LIFE-S05 | 换鞋 | 旧鞋通道清回 0，新鞋结果正确 |
| LIFE-S06 | 换袜 | 新 profile 生效，未被旧 profile 覆盖 |
| LIFE-S07 | 只脱鞋 | 回到光脚/平底状态，不沿用旧鞋值 |
| LIFE-S08 | 只脱袜 | 不再写袜相关通道，旧通道清回 0 |
| LIFE-S09 | 读档 | 读档后自动求值，结果与存档装备一致 |
| LIFE-S10 | 新游戏 | 新游戏后自动求值，无空玩家/空装备异常 |
| LIFE-S11 | 退出进程、重启并读档 | channel ledger 与最终状态跨进程一致 |
| LIFE-S12 | 删除已用自定义 profile、重启读档、安全卸载 | ledger 仍能清除历史通道 |

## 阶段 A 追加矩阵

| ID | 操作 | 预期 |
|---|---|---|
| STAGE-A-S01 | 只有 `Heel`、没有 `NoHeel` 的 fixture/profile | 不因缺少 NoHeel 被拒绝；只写 Heel |
| STAGE-A-S02 | `HighHeel` 正向 profile | 端点和平底/高跟方向正确 |
| STAGE-A-S03 | 反向 `Heel` profile | 平脚与高跟方向反转，无隐式取反 |
| STAGE-A-S04 | UBE 双通道 profile | 两个通道同帧更新、撤销和清理 |
| STAGE-A-S05 | 10 个 `kModMisc1` Bodystocking | 装备事件、profile 匹配和通道应用正常 |
| STAGE-A-S06 | 未验证或 hash 不匹配 profile | 只显示诊断，不写 morph |
| STAGE-A-S07 | 共享鞋/身体通道高风险 profile | 自动写入被阻止，菜单显示原因 |
| STAGE-A-S08 | Rayzar `ML_HeelStockings` fixture | 保持 high-risk，不自动启用；原资产未变 |

本表与 LIFE-S01～S12 一样属于实机门禁。仅 schema、源码和 fixture 通过不能勾选。

## v2.4.1 吊袜带/Bunny Stocking 补丁

| 检查 | 结果 | 证据 |
|---|---|---|
| `Sailor_Garter_1` 两条记录 profile 匹配 | 静态通过 | `acc_stocking`、2506 脚部顶点、`NoHeel` |
| 五条 Bunny Stocking profile 匹配 | 静态通过 | `3_stocking`、3210 脚部顶点、`NoHeel` |
| profile SHA256 verification | 静态通过 | `verified`，43 个 active 资产 |
| 共享 morph 碰撞 | 静态通过 | `high=0`；既有 medium 不影响新增目标 |
| 七条目标记录光脚/穿鞋外观 | 待实机 | 未启动游戏 |

## 通过条件

- S01、S02、S03 的最终 channel 集合和数值一致。
- S05–S08 不保留旧通道，不发生无关 morph 清零。
- S09–S12 跨读档、新游戏和进程重启稳定。
- 所有场景无新增 crash、无无限更新，日志中没有持续逐帧任务。
- 静态测试通过不能替代本表实机结果。

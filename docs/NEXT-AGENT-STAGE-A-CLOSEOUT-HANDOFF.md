# 阶段 A 收尾交接计划

> 2026-12-05 后续状态：本文件保留阶段 A 历史，不再代表当前活动版本。
> 当前补丁状态以 `V2.4.1-RELEASE-REPORT.md` 和根目录 `HANDOFF.md` 为准。

> 历史收尾计划：用户已人工确认 S09/S11/S12，指定 S03/S10 静态通过，并将
> 真实资产类项目设为扩展接口。当前发布状态见 `V2.4.0-RELEASE-REPORT.md`。

> 日期：2026-12-05  
> 当前活动版本：`Cos专属自适应丝袜-v2.4.0`  
> 保留回滚版本：`v2.3.0`、`v2.2.0`（均停用且目录保留）  
> 目标运行时：Skyrim SE `1.5.97` 玩家  
> 阶段状态：已部署；静态门禁通过；视觉由用户确认；功能矩阵部分通过

## 1. 接手结论

阶段 A 已完成部署和一轮实机验证，但还没有满足“阶段 A 完整通过”的条件。
接手 Agent 不应开始 AE、NPC、AutoProbe 或兼容数据库开发，应先关闭以下剩余门禁：

- LIFE-S03、S04、S09、S10、S11、S12。
- LIFE-S06 的外部 verified profile 子项。
- STAGE-A-S01～S04 的真实资产/真实 profile 测试。
- STAGE-A-S07 的 body-shared 子项。

用户已明确确认当前 SE 中 Cos 鞋袜“表现正常、视觉通过、均不穿模”。该结论只适用于
当前 SE `1.5.97` 玩家和已测 Cos 资产，不得外推 AE 或 NPC。

## 2. 当前实机与静态证据

- `selfcheck`：`5/5 ok=true`。
- `audit`：`ok=true`，无缺失模组或插件。
- 完整静态/产物测试本次实际重跑：`51/51 PASS`。
- 核心运行文件 winner 均为 v2.4.0；`state.json` winner 为 Overwrite。
- 部署 ZIP SHA256：
  `44578BA69A0A1F94C97FFAA391DFC2225AD1C83A142E6AB1FD0B7569C47A84CF`
- DLL SHA256：
  `B39EC452D8ACEC506B9F0DE0C5B17938D670F97A6C81E458CB2E76D89B7B7B88`
- 当前 `overrides.json` 保留 4 条玩家校准，SHA256：
  `502E00A78CDEA3EF3ECB75A618C95CA9409B465C5D91DE8209BEF1F53A036D22`
- 当前 `settings.ini` SHA256：
  `5C5C514E2EEBBD586EC9D623E0D5F66558B1A520F2C57589C0C165C282A404DF`
- 当前运行账本 `state.json` SHA256：
  `33C68FB1EE11B9243B801E161831A0BF374035788AE070B634374FA5C229EF83`
- 本轮无新增 crash log；最新 crash log 仍为 `2026-12-01`。
- 游戏与 MO2 当前均关闭。

详细报告与原始证据：

```text
docs\STAGE-A-RUNTIME-REPORT.md
evidence\runtime-stage-a\
```

## 3. 已完成与未完成矩阵

### LIFE

| 项目 | 状态 | 接手要求 |
|---|---|---|
| LIFE-S01 | PASS | 保留证据，不重做 |
| LIFE-S02 | PASS | 保留证据，不重做 |
| LIFE-S03 | PENDING | 使用真正同批次装备来源；不得用顺序控制台冒充同帧 |
| LIFE-S04 | PENDING | 需要真实共享 morph 网格及可查询的无关 morph 值 |
| LIFE-S05 | PASS | 保留证据 |
| LIFE-S06 | PARTIAL | 已验证单 profile 换袜；需补 verified 外部 profile 替换/清理 |
| LIFE-S07 | PASS | 保留证据 |
| LIFE-S08 | PASS | 保留证据 |
| LIFE-S09 | PARTIAL | 已有自动读档 `PostLoadGame=true`；需带鞋袜的新测试存档 |
| LIFE-S10 | PENDING | 新游戏后验证空玩家、空装备和自动求值 |
| LIFE-S11 | PENDING | 退出进程、重启、读取唯一测试存档并检查账本 |
| LIFE-S12 | PENDING | 自定义 profile 删除、重启读档、安全卸载及通道清理 |

### STAGE-A

| 项目 | 状态 | 接手要求 |
|---|---|---|
| S01 `Heel` | PENDING | 找真实 VFS winner；不得使用合成 `FixtureHosiery.esp` |
| S02 `HighHeel` | PENDING | 需要真实端点、方向和 profile；不得猜名称 |
| S03 反向 `Heel` | PENDING | 需要真实反向端点证据与实机 profile |
| S04 UBE 双通道 | PENDING | 必须使用真实 UBE 资产的全部必需通道 |
| S05 `kModMisc1` Bodystocking | PASS | 10/10 命中，保留证据 |
| S06 未验证 profile | PASS | 日志为 `profile-blocked/channels=0` |
| S07 共享碰撞阻断 | PARTIAL | Rayzar 共享鞋通道已阻断；body-shared 尚未找到真实场景 |
| S08 Rayzar high-risk | PASS | `ML_HeelStockings` 阻断，原资产未修改 |

## 4. 剩余测试的执行原则

1. 先读取并确认目标有效：先解析当前 VFS winner，再建立临时 profile。
2. 临时 profile 只能放在独立测试目录或 Overwrite，并在测试后删除。
3. 每次注入 profile/verification index 前备份活动账本、settings、overrides 和 profile。
4. 不得用静态 fixture 冒充实机资产。
5. 不得用顺序控制台命令冒充同帧装备事件。
6. 缺少真实通道、方向、端点或共享影响时，保持 `ambiguous`、`unsupported` 或
   `high_risk`，不得通过。
7. 每次临时测试后恢复生产状态，并重新确认：
   - `selfcheck --json`
   - `audit --json`
   - `source` winner
   - runtime 仅加载 `1` 个生产 profile 和 `1` 项 verification index

## 5. 存档测试说明

本次尝试创建 `CosAdaptive-StageA-v240-S09` 存档时，保存工具审批服务返回：

```text
402 Insufficient Balance
```

动作未执行，现有存档未被覆盖。接手 Agent：

- 不得绕过审批或强行覆盖现有存档。
- 审批服务恢复后，只创建唯一命名的新测试存档。
- 若仍不可用，请求用户手动创建测试存档，并明确记录鞋袜 FormID 与测试位置。
- S09/S11 完成后才能开始 S12。

## 6. 真实资产缺口

仓库中的 `heel-profile.json`、`highheel-profile.json`、`reverse-profile.json` 和
`ube-dual-profile.json` 使用合成 `FixtureHosiery.esp`，只能证明材料解析，不能证明
真实资产端点。接手 Agent 应先在只读阶段查找当前 profile 中实际的 NIF/TRI/OSD 与
morph 证据，再决定测试对象。找不到时报告 unsupported，不得造 fixture 或猜值。

## 7. 备份与回滚

主部署备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-product-change-note-20261205\stage-a-v2.4.0-deploy-20261205-124451
```

运行时临时测试备份：

```text
...\runtime-fixture-20261205-130550
...\runtime-high-risk-20261205-131758
```

v2.3.0 回滚点：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.3.0-deploy-20261205
```

回滚步骤：关闭游戏和 MO2；停用 v2.4.0，启用 v2.3.0；恢复活动账本、settings、
overrides 和 profile；运行 `selfcheck`、`audit`、`source`。

## 8. Git 与发布边界

- 本地 HEAD：`17dd6f3 docs: add post-stage-a delivery and handoff plan`
- 本轮未提交、未推送。
- 工作树包含 `HANDOFF.md` 修改、`docs\STAGE-A-RUNTIME-REPORT.md` 和
  `evidence\runtime-stage-a\`。
- 接手 Agent 不得丢弃这些未提交证据，也不得未经授权 commit/push。
- 本轮未重建产品 ZIP；部署产物仍为已发布候选。

## 9. 完成阶段 A 的退出条件

仅当以下条件全部满足，才可申请进入 B-AE：

1. LIFE 12 项全部由真实事件证据确认；视觉项由用户确认。
2. STAGE-A 8 项全部由真实资产/profile 证据确认，或有用户明确接受的 unsupported 边界。
3. 跨读档、新游戏、重启、自定义 profile 删除和安全卸载完成。
4. 无新增 crash、无限更新或旧通道残留。
5. 最终生产恢复后 winner、profile 数量、verification 数量和账本正确。
6. 用户明确确认阶段 A 完整通过。

在此之前不得开始 B-AE，更不得开始 B-NPC。

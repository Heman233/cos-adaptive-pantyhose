# 阶段 A 运行时报告

> 日期：2026-12-05  
> 运行时：Skyrim SE `1.5.97`  
> 插件：`CosAdaptivePantyhose v2.4.0`  
> MO2 Profile：`中配着色器 - SexLab P+ 测试`  
> 结论：部署和核心功能通过；阶段 A 仍有未验证功能项，不能进入 B-AE

## 1. 部署结果

- `Cos专属自适应丝袜-v2.4.0` 已作为独立 MO2 模组启用。
- `Cos专属自适应丝袜-v2.3.0` 已停用并保留，可立即回滚。
- `Cos专属自适应丝袜-v2.2.0` 保持停用并保留。
- DLL、PDB、baseline、内置 profile、verification index、overrides、settings 和
  asset morph index 的 winner 均为 v2.4.0；`state.json` winner 为 Overwrite。
- `selfcheck`：`5/5`，`ok=true`。
- `audit`：`ok=true`；无缺失模组或插件。
- 部署后完整静态/产物测试重跑：`51/51 PASS`。
- 本轮测试未生成新的 crash log；最新 crash log 仍为 `2026-12-01`。

## 2. 用户视觉确认

用户于运行时测试后明确确认：

> Cos 鞋袜均表现正常，判为视觉通过，验证均表现为不穿模。

该确认只覆盖当前 SE `1.5.97` 玩家与已测 Cos 鞋袜，不外推到 AE、NPC 或其他
未测资产。

## 3. LIFE 功能矩阵

| ID | 结果 | 证据摘要 |
|---|---|---|
| LIFE-S01 | PASS | `000E58` 单独装备为 `barefoot/NoHeel=1`；再穿 `000E54` 后为 `formkey/NoHeel=0` |
| LIFE-S02 | PASS | 先 `000E54` 后 `000E58`，最终与 S01 相同：`cos-caenarvon/NoHeel=0/channels=1` |
| LIFE-S03 | PENDING | DevBench 控制台分号批次只执行第一段，无法证明真正同帧；未伪造通过 |
| LIFE-S04 | PENDING | 当前无可部署的真实共享 morph 网格 fixture；静态 fixture 不能代替实机 |
| LIFE-S05 | PASS | 保持 `000E58` 换鞋 `000E54→00082D`，出现卸旧鞋/穿新鞋事件，`NoHeel 0→1` |
| LIFE-S06 | PARTIAL | `000E58→000EBC` 换袜正确；未部署第二个 verified 非 Cos profile，故“跨 profile 替换”未实机验证 |
| LIFE-S07 | PASS | 只脱平底鞋后 `shoe=''`、`source=barefoot`，未沿用旧鞋 key |
| LIFE-S08 | PASS | 只脱袜后 `applicable=false`、`NoHeel 1→0`、`channels=0` |
| LIFE-S09 | PARTIAL | 自动读档 `PostLoadGame: success=true`；读档验证使用了原来无鞋袜的存档。带鞋袜测试存档未创建成功 |
| LIFE-S10 | PENDING | 未执行新游戏流程 |
| LIFE-S11 | PENDING | 依赖 S09 测试存档；保存审批服务失败，未执行跨进程读档 |
| LIFE-S12 | PENDING | 依赖自定义 profile、重启和安全卸载，未执行 |

## 4. 阶段 A 追加矩阵

| ID | 结果 | 证据摘要 |
|---|---|---|
| STAGE-A-S01 | PENDING | 仓库中的 `Heel` fixture 指向不存在的合成插件 `FixtureHosiery.esp`，不能直接用于游戏 |
| STAGE-A-S02 | PENDING | 仓库中的 `HighHeel` fixture 是合成数据，当前没有可部署真实资产 |
| STAGE-A-S03 | PENDING | 反向端点 fixture 是合成数据，没有真实游戏资产 |
| STAGE-A-S04 | PENDING | UBE 双通道 fixture 是合成数据，当前没有可部署真实资产 |
| STAGE-A-S05 | PASS | 10 个 `kModMisc1` Bodystocking 全部产生装备事件并命中对应 profile key；最终均为 `NoHeel=1`，`10/10` |
| STAGE-A-S06 | PASS | 高优先级 `fixture-unverified-runtime` 被选中但未登记验证 hash，日志为 `source=profile-blocked`、`channels=0` |
| STAGE-A-S07 | PARTIAL | Rayzar 鞋袜一体共享通道被 `high_risk` 阻断；未找到真实 body-shared profile 做独立 body 碰撞场景 |
| STAGE-A-S08 | PASS | `ML_HeelStockings` (`FE372811`) 命中 high-risk profile，日志为 `source=profile-blocked`、`channels=0`；原始 Rayzar 资产未修改 |

## 5. 关键运行时日志

- `profile-blocked` 未验证测试：
  `profile='fixture-unverified-runtime' source='profile-blocked' channels=0`
- `profile-blocked` Rayzar 测试：
  `stocking='[Rayzar] Magnus' Lotus Armor.esp|000811'`
  `profile='rayzar-magnus-lotus-runtime' source='profile-blocked' channels=0`
- 清理后生产恢复：
  `Profile verification index ready: 1 profile(s)`
  `Profiles ready: 1 loaded, 0 invalid`
  `Baseline ready: activeStockings=179 shoes=109 barefootNoHeel=1.000`

原始日志副本：

- `evidence/runtime-stage-a/CosAdaptivePantyhose.run01.log`
- `evidence/runtime-stage-a/CosAdaptivePantyhose.high-risk-run.log`
- `evidence/runtime-stage-a/CosAdaptivePantyhose.production-recovery.log`
- `evidence/runtime-stage-a/skse64.high-risk-run.log`
- `evidence/runtime-stage-a/skse64.production-recovery.log`

## 6. 已知异常与边界

- 保存动作调用 `game.save` 时，自动审批服务返回
  `402 Insufficient Balance`；动作未执行，未创建测试存档。该问题阻断 S09/S11。
- 首次主菜单加载曾出现多个 `Serious error occurred` 弹窗；随后加载继续完成，
  未生成 crash log，根因未归因到本插件。后续用户确认 Cos 鞋袜视觉正常。
- houseCARL 将 `ksws03_quest.esp` 排除在自身记录读取之外，原因是
  `FootstepSet` 的 `DATA` 记录长度不兼容；这是静态读取器限制，游戏仍加载该插件，
  不属于 v2.4.0 变更。
- 静态 fixture 通过不能替代真实资产上的 Heel/HighHeel/反向/UBE 双通道实机验证。

## 7. 构建产物

本轮未修改产品源码，未重建 ZIP。部署使用的候选包不变：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\dist\Cos专属自适应丝袜-v2.4.0.zip
SHA256 44578BA69A0A1F94C97FFAA391DFC2225AD1C83A142E6AB1FD0B7569C47A84CF
```

```text
CosAdaptivePantyhose.dll SHA256
B39EC452D8ACEC506B9F0DE0C5B17938D670F97A6C81E458CB2E76D89B7B7B88
```

## 8. 备份与回滚

主部署备份：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-product-change-note-20261205\stage-a-v2.4.0-deploy-20261205-124451
```

额外运行时测试备份：

```text
...\runtime-fixture-20261205-130550
...\runtime-high-risk-20261205-131758
```

上一个活动版本回滚点：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.3.0-deploy-20261205
```

回滚方法：关闭游戏和 MO2，停用 v2.4.0，启用 v2.3.0；恢复 `overrides.json`、
`settings.ini`、`state.json` 和 profile；运行 `selfcheck`、`audit`、`source`。

## 9. 竞品差距

- 相对 `153619`：AE、NPC、生态覆盖和成熟实机反馈仍领先本项目。
- 相对 `166958`：AE、NPC、广泛整合包覆盖仍有优势。
- 本项目的逐袜 profile、任意通道、多通道原子提交、verification hash 门禁和
  high-risk 阻断已得到部分实机证据，但仍不能宣称整体领先。

## 10. 阶段门禁

阶段 A 视觉项已由用户确认；功能矩阵仍有 S03、S04、S09、S10、S11、S12 以及
STAGE-A-S01～S04 等未完成项，因此：

- 可继续保留 v2.4.0 作为当前活动候选。
- 不得进入 B-AE。
- 不得宣称阶段 A 完整通过。

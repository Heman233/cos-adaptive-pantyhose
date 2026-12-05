# 阶段 A 静态验收报告：兼容核心正确性

> 日期：2026-12-05  
> 活动安装：`Cos专属自适应丝袜-v2.3.0`（未修改）  
> 阶段 A 候选：`2.4.0`（已构建，未部署）  
> 目标运行时：Skyrim SE `1.5.97`  
> 结论：静态门禁通过；所有实机项仍为 pending

## 1. 完成范围

- `CHANNEL-01`：删除菜单和临时校准中的隐式 `NoHeel` 补通道。`NoHeel`
  继续用于 v1 迁移、旧账本清理和内置 `cos-caenarvon` profile。
- `CHANNEL-02`：多通道仍在同一求值任务中提交、撤销和清理；账本记录完整通道并集。
- `SLOT-01`：内置 profile 增加 10 个只占 `kModMisc1` 的 Bodystocking FormKey。
- `PROFILE-01`：验证外部 profile 的 FormKey、EditorID、资产键、slots、channels 和
  shoeRules；新增 SHA256 验证索引，只有 `verified` profile 会自动写入。
- `COLLISION-01`：加入鞋、袜、身体共享影响证据和运行时阻断口径。当前身体 winner
  未发现 `NoHeel`、`Heel` 或 `HighHeel` TRI 通道。
- `RAYZAR-01`：`ML_Stockings` 为 unsupported，`ML_HeelStockings` 为 high-risk；
  原 NIF/TRI/OSD 未修改，未发布生产 profile。
- `TEST-A`：新增 NoHeel、Heel、HighHeel、反向端点、UBE 双通道、碰撞、外部选择器、
  OSD 和 Rayzar fixture。

## 2. 修改文件

核心与数据：

- `src/CosAdaptive.cpp`
- `src/CosAdaptive.h`
- `src/Menu.cpp`
- `CMakeLists.txt`
- `data/baseline.json`
- `data/profiles/cos-caenarvon.json`
- `evidence/profile-verification.json`
- `evidence/profile-verification-source.json`
- `evidence/body-morph-impact.json`
- `evidence/rayzar-endpoint-evaluation.json`

工具与 schema：

- `tools/hfa_profile_tool.py`
- `tools/osd_evidence.py`
- `tools/nif_morph_evidence.py`
- `tools/package_dist.ps1`
- `schemas/profile-verification.schema.json`

测试：

- `tests/test_stage_a_contract.py`
- `tests/test_data.py`
- `tests/test_v2_contract.py`
- `tests/test_release_artifact.py`
- `tests/test_ui_regressions.py`
- `tests/fixtures/stage-a/`

文档与公开仓库准备：

- `README.md`
- `HANDOFF.md`
- `LICENSE`
- `.gitignore`
- `.gitattributes`
- `docs/USER-MANUAL.md`
- `docs/V2-COMPATIBILITY-MATRIX.md`
- `docs/LIFECYCLE-TEST-MATRIX.md`
- `docs/COMMENT-REVIEW-OPTIMIZATION-PLAN.md`
- `docs/FUNCTIONAL-CHANGE-NOTE-MORPH-CHANNELS-20261205.md`
- `packaging/README.md`
- `packaging/HFA-PROFILE-TOOL.md`
- `_agent/scripts/README.md`

## 3. 静态测试

```text
51/51 PASS
```

- 原 37 项回归：全部通过。
- 新增 14 项阶段 A 契约：全部通过。
- 内置 profile：schema 与 slot 检查通过。
- `generate-cos-adaptive-baseline --check-only`：通过。
- 内置 profile 碰撞：`high=0`、`medium=1`、`low=0`。
- DLL 与 ZIP 版本标记：`2.4.0`。
- ZIP 包含 profile 验证索引、schema、Rayzar 证据和 `LICENSE`。

重要边界：以上均为静态结果，不代表实机通过。

## 4. 构建产物

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\dist\Cos专属自适应丝袜-v2.4.0.zip
ZIP SHA256 以同目录 `.zip.sha256` 文件为准，避免报告嵌入自身哈希造成循环。

CosAdaptivePantyhose.dll
SHA256 B39EC452D8ACEC506B9F0DE0C5B17938D670F97A6C81E458CB2E76D89B7B7B88

CosAdaptivePantyhose.pdb
SHA256 84C0EF4EC82219BD740A865DFFB59D22148D9A47BAE6F297289064FE7B4EB7CD
```

活动 v2.3.0 的 DLL、baseline、profile、overrides winner 在构建期间保持
`Cos专属自适应丝袜-v2.3.0`，未部署候选。

## 5. 碰撞风险与受影响网格

内置 `cos-caenarvon`：

- 34 个唯一鞋资产。
- `NoHeel` 出现在 2 个鞋资产：`Gala_TPBoots_1`、`bunny_boots_1`。
- 上述两个鞋均为高跟，内置规则写 `NoHeel=0.0`，当前没有 high-risk 非零写入。
- 当前身体 winner `GT_Softbody_v3.37_CHS` 的 TRI 未发现同名角度通道。

Rayzar：

- `ML_Stockings`：`Thighs`、`Stockings`、`Feet`、`1_stocking`；
  有 `Heel` 和 `NoHeel`，但 ARMO 只占 `kFeet`，缺少独立鞋高度输入。
- `ML_HeelStockings`：`Heel` 同时影响 `1_stocking`、`Stockings`、`Feet`、
  `QueenMarika_Heels`；`Heels` 影响 `Feet`、`3_heel`、`3_heelGold`。
- 两款均使用 `kFeet`，鞋袜一体款存在 actor-level 共享变形，禁止自动启用。

## 6. 回滚

源码备份与清单：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-product-change-note-20261205\stage-a-20261205
```

- `BACKUP-MANIFEST.json`：52 个修改前文件与 SHA256。
- `NEW-FILES-MANIFEST.json`：27 个阶段 A 新增项目文件。
- `ACTIVE-BASELINE.json`：活动 v2.3.0 状态。
- `KEEP.txt`：备份保留标记。

活动安装回滚点：

```text
D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-v2.3.0-deploy-20261205
```

## 7. 尚未完成

- LIFE-S01～S12 的 12 场景实机矩阵。
- 阶段 A Heel、HighHeel、反向、UBE 双通道和碰撞阻断实机矩阵。
- 10 个 `kModMisc1` Bodystocking 的实际装备、换装和视觉验证。
- Rayzar 实机对照；当前只完成静态证据和阻断策略。
- 候选部署后的 `selfcheck/audit/source` 与 winner 复核。
- 光脚、HDT-SMP、OAR-IED、跨读档和性能回归。

## 8. 与 153619、166958 的剩余差距

- `153619`：AE、NPC、生态覆盖和已成熟的更多用户实机反馈仍领先；本阶段未关闭。
- `166958`：AE、NPC、广泛整合包覆盖和公开配置使用规模仍有优势；本阶段未关闭。
- 本项目阶段 A 的差异点是逐袜 profile、多通道、资产验证索引和共享碰撞自动阻断，
  但不能据此宣称整体领先。

## 9. 下一授权门

当前只完成“静态门禁 → 汇报修改和测试结果”。下一步必须由用户单独授权候选部署。
未授权前不得：

- 启用 `2.4.0` 或修改活动 MO2 排序。
- 替换活动 DLL、profile、overrides 或 settings。
- 修改游戏文件或存档。

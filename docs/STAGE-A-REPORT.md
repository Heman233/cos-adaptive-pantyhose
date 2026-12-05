# 阶段 A 静态验收报告：兼容核心正确性

> 日期：2026-12-05  
> 发布版本：`Cos专属自适应丝袜-v2.4.0`
> 目标运行时：Skyrim SE `1.5.97` + 已知 Skyrim AE `1.6.317`～`1.6.1179`
> 结论：SE+AE flatrim 构建和静态门禁通过；AE 实机仍为 pending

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
- `src/main.cpp`
- `src/CosAdaptiveVersion.h.in`
- `CMakeLists.txt`
- `CMakePresets.json`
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
- `tests/test_multi_runtime_contract.py`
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
55/55 PASS
```

- 原 51 项回归：全部通过。
- 新增 4 项 SE+AE flatrim 契约：全部通过。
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
SHA256 473F37198D3D20231E810D572CBA152D72D0D76185F4F79431B6F2F2307B910C

CosAdaptivePantyhose.pdb
SHA256 9CBF0C4AAAC691E52855F69A7C47ABEA29E01EE35E93BF05B9CD0F73F332F153
```

新的 SE+AE flatrim ZIP 已生成，但本地 MO2 仍在运行部署前的 SE-only v2.4.0。
新 DLL 部署需要单独授权。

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

## 7. 发布边界

- AE 1.6.x 已完成 flatrim 构建，但本地没有 AE 可执行文件，不能标记 AE ready。
- 真实 Heel、HighHeel、反向、UBE、body-shared 和第二个 verified 外部 profile
  保留为扩展接口，不作为 `2.4.0` 发布阻塞项。
- S09、S11、S12 使用用户人工确认；S03、S10 使用用户指定的静态通过口径。
- 新 flatrim DLL 尚未部署，因此部署后的 winner、selfcheck、audit 和实机回归仍待
  单独授权。

## 8. 与 153619、166958 的剩余差距

- `153619`：AE、NPC、生态覆盖和已成熟的更多用户实机反馈仍领先；本阶段未关闭。
- `166958`：AE、NPC、广泛整合包覆盖和公开配置使用规模仍有优势；本阶段未关闭。
- 本项目阶段 A 的差异点是逐袜 profile、多通道、资产验证索引和共享碰撞自动阻断，
  但不能据此宣称整体领先。

## 9. 下一授权门

`2.4.0` 发布包已生成。部署新的 flatrim DLL 必须由用户单独授权；部署后需重新运行
`selfcheck`、`audit`、`source` 并完成 SE 回归。AE 则必须在对应 1.6.x 环境、匹配的
SKSE 和 Address Library 下单独实机验证。

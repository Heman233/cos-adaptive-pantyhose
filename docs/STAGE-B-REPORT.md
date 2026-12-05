# Cos 专属自适应丝袜：阶段 B-D 实现报告

> 日期：2026-12-04  
> 版本：1.0.0  
> 状态：运行期、菜单、打包和部署已实现；基础实机验证通过，完整视觉矩阵待执行

## 1. 实现内容

- `baseline.json` 启动加载与结构校验。
- 精确 FormKey 匹配和 31 条 Cos 袜子白名单。
- 预览、玩家覆盖、内置数据的优先级。
- 玩家 `TESEquipEvent`、读档和新游戏重新求值。
- SKEE BodyMorph 独立 namespace 绝对值写入。
- 延迟并合并 `UpdateModelWeight`。
- SKSE Menu Framework 菜单。
- 玩家覆盖原子写入、`.bak` 和损坏恢复。
- 旧 AdeptivePantyhose DLL 冲突检测。

## 2. 构建验证

- CMake Release 构建成功。
- 产物为 x64 Windows GUI DLL。
- 导出：
  - `SKSEPlugin_Load`
  - `SKSEPlugin_Query`
  - `SKSEPlugin_Version`
- 已生成并打包 PDB。
- DLL 运行库依赖仅系统库与 Microsoft VC++ Runtime。

## 3. 数据验证

- 袜子记录：36。
- 启用袜子：31。
- 待修复袜子：5。
- 袜子资产：14。
- 鞋记录：25。
- 高跟：17。
- 平底：8。
- 7 项 Python 数据测试通过。

## 4. 分发包

```text
dist\Cos专属自适应丝袜-v1.0.0.zip
```

包含：

- `SKSE/Plugins/CosAdaptivePantyhose.dll`
- `SKSE/Plugins/CosAdaptivePantyhose.pdb`
- `baseline.json`
- `overrides.json`
- `settings.ini`
- `README.md`
- `meta.ini`
- `THIRD-PARTY-NOTICES.md`

## 5. 已实机验证

- Skyrim SE `1-5-97-0` 成功加载 `CosAdaptivePantyhose.dll` 1.0.0。
- `DataLoaded` 完成。
- SKEE `BodyMorph v4` 可用。
- baseline 加载为 31 条启用袜子、25 条内置鞋。
- SKSE Menu Framework API 注册成功，菜单页面可见。
- 读档后自动求值成功。
- 外部 `Glass high-heeled shoes.esp|000804` 显示“未注册”，未猜值。
- 内置高跟 `[Caenarvon] Cosplay Pack.esp|000E54` 应用 `NoHeel=0.000`。
- 内置平底 `[Caenarvon] Cosplay Pack.esp|00096F` 应用 `NoHeel=1.000`。
- 换袜、脱袜和无鞋状态正确进入“不适用/无鞋”分支。
- 菜单临时注册、实时预览、撤销预览和保存均产生预期日志。
- 保存测试后确认 `overrides.json` 写入模组目录；测试覆盖已备份并恢复为空。
- 本次运行前后未生成新 crash log。

## 6. 实机验收待办

- 31 条袜子逐条命中回归，5 条 pending 不误命中。
- 17 条内置高跟和 8 条内置平底逐条回归。
- 先鞋后袜、先袜后鞋和卸装的完整组合矩阵。
- 玩家覆盖退出进程后重新读档恢复。
- 正常关闭撤销预览，“应用并关闭”保留预览的视觉复核。
- OAR-IED 条件动画、HDT-SMP、脚部外观和性能回归。

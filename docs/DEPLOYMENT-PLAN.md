# Cos 专属自适应丝袜：部署与回滚计划

> 状态：已执行并完成基础实机验收  
> 当前 profile：`中配着色器 - SexLab P+ 测试`  
> MO2 与游戏当前均未运行

## 精确目标

1. 新建 MO2 模组目录：

```text
D:\iniRePather-Skyrim\Mod Organizer 2\mods\Cos 专属自适应丝袜
```

内容来自 Data-shaped ZIP：

```text
dist\Cos专属自适应丝袜-v1.0.0.zip
```

2. 备份当前 profile 的 `modlist.txt` 到：

```text
_agent\backups\CosAdaptivePantyhose-<timestamp>\
```

3. 在 profile 中停用两个旧 `AdeptivePantyhose_SE.dll` 提供者：

- `【兼容补丁】AdeptivePantyhose - OAR IED Fix`
- `【服装补丁】Cos 自适应丝袜 AdeptivePantyhose - SE - Release Version`

4. 启用：

- `Cos 专属自适应丝袜`

5. 不修改任何 ESP/ESL、NIF、TRI、存档或旧模组内部文件。

执行备份：

```text
_agent\backups\CosAdaptivePantyhose-20261204_102932
```

## 验证顺序

1. `selfcheck --json`
2. `audit --json`
3. `source SKSE/Plugins/CosAdaptivePantyhose.dll --json`
4. 启动游戏并读取存档。
5. 检查 `CosAdaptivePantyhose.log`：
   - DLL 正常加载。
   - baseline 为 31 条启用袜子、25 条鞋。
   - SKEE BodyMorph 可用。
   - 无旧 DLL 冲突。
   - 菜单注册成功。
6. 实机覆盖验收矩阵。

## 回滚

1. 关闭游戏和 MO2。
2. 恢复备份的 `modlist.txt`。
3. 删除或停用 `Cos 专属自适应丝袜`。
4. 重新启用原 AdeptivePantyhose 与 OAR-IED 兼容补丁。
5. 运行 `selfcheck --json`，确认旧 DLL/规则 winner 恢复。

玩家覆盖位于独立 `overrides.json`，不写入存档；回滚前可按需保留。

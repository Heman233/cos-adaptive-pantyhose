# Cos 专属自适应丝袜：第一轮执行报告

> 日期：2026-12-04  
> 范围：计划书阶段 A  
> 状态：工程、数据和构建完成；未部署 MO2，未进入游戏验证

## 1. 工具链

- VS2022 Community，MSVC 19.37
- CMake 4.4.5
- vcpkg `2026-09-26-51bf87ca6e9bf3e622d84ff323bd202ab1ca0c0b`
- vcpkg baseline `d186940b2f0c4e8e5b4ff804af57d2a26fbfa091`
- CommonLibVR `ng` 7.5.4
- CommonLib 提交 `c5424463bba9af0d75cde8640ba7ddd4cacb9e39`

## 2. 数据冻结

- 扫描并冻结 36 条 Cos `kCalves` 袜子记录。
- 31 条当前实际生效，对应 12 个独立 NIF/TRI 模型。
- 5 条 Bunny Stocking 因 NIF/TRI 大小写冲突暂不启用。
- 排除 2 条不参与脚部 `NoHeel` 的 Sailor Garter。
- 冻结 25 条主包 `kFeet` 鞋履记录：17 条高跟、8 条平底或普通鞋。
- 所有生效袜子均由 `adeptive-pantyhose-fit socks inspect` 检测到
  `eligible_shapes` 和 `NoHeel`。

关键问题：

```text
bunny_stocking_1.nif
Bunny_Stocking_1.nif
bunny_stocking.tri
Bunny_Stocking.tri
```

当前 Windows/MO2 VFS 把大小写不同的路径合并。实际 winner 是覆盖层 NIF 与主包
TRI 的交叉组合，不能提供匹配 morph。因此这 5 条记录必须等待路径重命名与 ARMA
引用修正后才能启用。

## 3. 数据产物

| 文件 | SHA256 |
|---|---|
| `data/baseline.json` | `6136B3E5DD412FFE4D34134CC8D61CBE5921FB0CB035F22189C27168DF4AB801` |
| `evidence/asset-evidence.json` | `EFF7E4C7BF4065CFB34977D959EE38679BF253BB7242BE648E3A0CC023755EB9` |

`baseline.json` 包含：

- 36 条袜子记录和启用状态。
- 14 个逻辑袜子资产条目，其中 12 个生效、2 个是同一大小写冲突路径的主包/Bunny
  两侧记录。
- 25 条主包鞋记录及其冻结 `NoHeel`。
- 10 个唯一鞋履模型资产。
- 每个资产的 winner、priority、NIF/TRI SHA256 和 NoHeel shape。

## 4. 构建产物

首轮 DLL：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\build\msvc-se-release\CosAdaptivePantyhose.dll
SHA256 0612BC829815B17C5926AA3C065FA39A6FAD5AB9E2A3930730FB185C2D011828
```

验证：

- PE 类型 DLL。
- `machine (x64)`。
- Windows GUI subsystem。
- 导出 `SKSEPlugin_Load`、`SKSEPlugin_Query`、`SKSEPlugin_Version`。
- 使用地址库兼容路径。

构建过程：

- vcpkg 依赖全部使用本地 checkout、缓存源码和二进制缓存。
- CommonLibSSE-NG 首次全量构建 1027 个步骤成功。
- 最终 DLL 链接成功。

分发包草稿：

```text
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\dist\Cos专属自适应丝袜
```

## 5. 验证结果

- Python 生成器语法检查通过。
- 6 项数据单元测试通过。
- baseline 与 overrides JSON Schema 验证通过。
- `--check-only` 生成器一致性检查通过。
- 分发包中的 DLL、baseline、overrides、settings 均存在。

## 6. 本轮未完成

- 未在游戏中加载插件。
- 未读取 baseline 的 C++ 代码。
- 未接入 SKEE。
- 未注册 SKSE Menu Framework 菜单。
- 未实现实时预览。
- 未修改 MO2 profile、原 Mod、NIF/TRI 或存档。

## 7. 回滚

本轮产物均为新目录，没有覆盖现有模组。回滚时可移除：

```text
_agent\workspaces\CosAdaptivePantyhose
_agent\scripts\generate-cos-adaptive-baseline.cmd
_agent\scripts\build-cos-adaptive-pantyhose.cmd
```


# Adjustable Pantyhose

一个面向 Skyrim SE/AE 的 SKSE 插件：根据玩家当前穿着的袜子与鞋子，通过
RaceMenu/SKEE BodyMorph 调整脚部角度和袜履贴合状态。

**Adjustable Pantyhose** 是 **AdeptivePantyhose** 思路的独立二创分支。它不修改源
NIF、TRI、ESP/ESL 或存档，也不包含袜子、鞋、身体或其他服装资产。

当前发布版本为 `2.5.1`
唯一发布形态：单个 CommonLibSSE-NG `flatrim` DLL，同时面向 SE 与 AE。
许可证：`GPL-3.0-or-later`。

## ✨ 特性

- **未知鞋不再无解**：未知鞋默认进入 `manual_required`，显示可用 morph 通道，
  由玩家校准后保存为逐鞋覆盖；不会把陌生鞋静默猜成平底或高跟。
- **单 DLL，双运行时**：同一份发布包包含 SE 1.5.97 与已知 AE 1.6.x 运行时路径，
  不再维护容易装错的 SE-only/AE-only 文件。
- **数据驱动 profile**：内置 `cos-caenarvon` profile 覆盖 186 条 active 袜子记录、
  43 个袜子资产、196 个 FormKey 和 109 双鞋。
- **多 morph 通道**：不假定所有资产都必须使用 `NoHeel`，支持任意通道名、范围、
  方向和分段映射。
- **安全求值**：换鞋、换袜、脱装、读档和新游戏后重新求值；未知鞋不自动写入。
- **可审计覆盖**：逐鞋校准保存在 `overrides.json`，实际写入过的通道记录在
  `state.json`，便于跨进程清理。
- **一键安全卸载**：先清理本插件记录的 morph，再暂停自动写入并保留恢复入口。
- **中英双语菜单**：默认 English，可切换简体中文，也支持外置 UTF-8 JSON 翻译。
- **可验证 profile**：只有通过 schema、SHA256 索引和碰撞检查的 profile 才会自动应用。
- **菜单框架兼容探测**：实际检查框架模块和导出，在多个 SKSE 消息节点幂等重试；
  支持旧版核心菜单接口，并在缺少改名、主窗口或事件能力时局部降级。

## 🎮 支持范围

| 运行时 | 版本 | 当前状态 |
|---|---|---|
| Skyrim SE | `1.5.97` | 玩家流程已由用户实机验收 |
| Skyrim AE | `1.6.317`～`1.6.1179` | 已构建运行时门禁，尚未实机验收 |
| Skyrim VR | — | 不支持 |

AE 门禁覆盖 `1.6.317`、`1.6.318`、`1.6.323`、`1.6.342`、`1.6.353`、
`1.6.629`、`1.6.640`、`1.6.659`、`1.6.678`、`1.6.1130`、`1.6.1170`
和 `1.6.1179`。不在列表中的补丁会在插件初始化前被拒绝。

“已构建支持”不等于“AE 已完整兼容”。SE `1.5.97` 的 v2.5.0 核心流程已有用户
实机验收结论；v2.5.1 在现有 SKSE Menu Framework `3.14.0` 上的用户实机复测暂未
发现问题。旧版/较新 API 兼容模式和 AE 仍待对应环境验证。

## 📦 环境要求

- 与精确游戏版本匹配的 SKSE。
- 与精确游戏版本匹配的 Address Library：
  - SE：`version-1-5-97-0.bin`
  - AE：对应的 `versionlib-1-6-xxx-0.bin`
- RaceMenu/SKEE，且 `BodyMorph` 至少为 v4。
- 与目标运行时兼容的 SKSE Menu Framework。
- 你准备使用的 Cos/Caenarvon 原始服装资产。
- Mod Organizer 2（推荐）。

本插件不包含 ESP/ESL 记录，不需要单独的插件排序项。

## 🚀 安装

1. 安装并启用上述运行依赖与原始服装资产。
2. 停用旧 `AdeptivePantyhose_SE.dll`、旧 OAR-IED 同名 DLL 及其他同时写同一
   Actor morph 的提供者。
3. 在 MO2 中安装 `Adjustable Pantyhose-v2.5.1.zip`。
4. 启用 `Adjustable Pantyhose` 并启动游戏。
5. 确认日志出现插件版本、`DataLoaded`、`SKEE: BodyMorph v4 ready` 和
   `SKSE Menu Framework registered (mode=api-compatible, API=1, menuEvent=true)`。

不要同时启用旧 AdeptivePantyhose 与当前插件，两者必须二选一。

## 🧦 使用

打开：

```text
SKSE Menu Framework -> Adjustable Pantyhose
```

内置鞋的日常流程：

1. 穿上受支持的 Cos/Caenarvon 袜子。
2. 穿上已知鞋或光脚。
3. 插件根据 `cos-caenarvon` profile 自动求值。
4. 换鞋、换袜或读档后等待事件处理，无需反复开关菜单。

**未知鞋校准**：

1. 同时穿上受支持袜子和未知鞋。
2. 打开“鞋子管理”。
3. 调整当前 profile 的 morph 通道。
4. 点击“保存并关闭”，生成逐鞋覆盖。

直接关闭菜单会撤销未保存预览。没有保存的 `overrides=0` 是正常状态，不是错误。

## 🛠 从源码构建

### 要求

- Windows 10/11 x64
- Visual Studio 2022，安装“使用 C++ 的桌面开发”
- CMake `3.31+`、Ninja、Git
- vcpkg
- CommonLibSSE-NG `7.5.4`，提交
  `c5424463bba9af0d75cde8640ba7ddd4cacb9e39`

推荐使用 **Developer PowerShell for VS 2022**。

### 准备依赖

```powershell
$env:VCPKG_ROOT = 'C:\dev\vcpkg'
$env:COMMONLIBSSE_NG_ROOT = 'C:\dev\CommonLibSSE-NG'
```

`vcpkg.json` 固定了依赖清单，首次配置时会自动安装缺失依赖。

### 配置与构建

```powershell
git clone https://github.com/Heman233/cos-adaptive-pantyhose.git
Set-Location cos-adaptive-pantyhose

cmake --preset msvc-flatrim-release
cmake --build --preset msvc-flatrim-release
```

产物：

```text
build/msvc-flatrim-release/CosAdaptivePantyhose.dll
build/msvc-flatrim-release/CosAdaptivePantyhose.pdb
```

`msvc-se-release` 仅用于 SE 源码回归，不作为单独发布包。

### 打包

已有构建目录时：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\package_dist.ps1 `
  -Source . `
  -BuildDir .\build\msvc-flatrim-release
```

输出：

```text
dist/Adjustable Pantyhose/
dist/Adjustable Pantyhose-v2.5.1.zip
dist/Adjustable Pantyhose-v2.5.1.zip.sha256
dist/Adjustable Pantyhose-v2.5.1.zip.manifest.sha256
```

N 网 ZIP 只包含运行文件、`meta.ini`、第三方声明和完整许可证材料。README、用户
手册、开发工具、测试和证据报告保留在 GitHub；PDB 仅属于本地/开发构建产物，不进入
N 网包。

## ⚙️ 运行时数据

```text
SKSE/Plugins/CosAdaptivePantyhose.dll
SKSE/Plugins/CosAdaptivePantyhose/baseline.json
SKSE/Plugins/CosAdaptivePantyhose/profile-verification.json
SKSE/Plugins/CosAdaptivePantyhose/asset-morph-index.json
SKSE/Plugins/CosAdaptivePantyhose/settings.ini
SKSE/Plugins/CosAdaptivePantyhose/overrides.json
SKSE/Plugins/CosAdaptivePantyhose/state.json
SKSE/Plugins/CosAdaptivePantyhose/profiles/cos-caenarvon.json
SKSE/Plugins/CosAdaptivePantyhose/localization/en.json
SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json
```

更新或重装前请保留 `settings.ini`、`overrides.json` 和 `state.json`。MO2 可能把这些
运行时写入重定向到 Overwrite。

## 📝 日志与排障

日志：

```text
Documents/My Games/Skyrim Special Edition/SKSE/CosAdaptivePantyhose.log
Documents/My Games/Skyrim Special Edition/SKSE/skse64.log
```

优先搜索：

```text
CosAdaptivePantyhose version marker
Runtime family
DataLoaded
SKEE: BodyMorph v4 ready
SKSE Menu Framework
[Apply]
manual_required
```

常见判断：

- **没有菜单**：先确认使用 v2.5.1，查看能力探测日志、DLL winner 和 `skse64.log`。
- **没有 `BodyMorph v4 ready`**：先修 RaceMenu/SKEE，不要先怪 profile。
- **`DLL is present but was not loaded`**：文件存在但 SKSE 没有加载模块，检查加载
  失败、依赖和游戏/SKSE 精确版本。
- **`lacks required menu exports`**：日志会列出缺少的函数；通常是旧版、翻译包
  混带 DLL、覆盖链选错或不完整安装。
- **`legacy compatibility mode enabled`**：旧核心接口已被接受，检查随后是否出现
  `registered` 以及游戏内菜单是否可见。
- **旧版 `API is unavailable`**：属于 v2.5.0 门禁；先升级 v2.5.1 再诊断。
- **未知鞋无自动形变**：默认安全策略就是等待手动校准。
- **没有效果**：检查袜子是否匹配 profile、`channels>0`、SKEE 和旧 DLL 冲突。

## 🧹 安全卸载

卸载前先执行：

```text
SKSE Menu Framework -> Adjustable Pantyhose -> Settings -> Safe Uninstall
```

确认 morph 已清理后另存新档，退出游戏和 MO2，再停用或删除模组。不要在游戏运行时
只切换 MO2 条目。

## 📚 核心文档

- [`docs/USER-MANUAL.md`](docs/USER-MANUAL.md)：安装、菜单、校准、升级和排障。
- [`docs/RUNTIME-COMPATIBILITY.md`](docs/RUNTIME-COMPATIBILITY.md)：运行时门禁与 AE 边界。
- [`docs/UNINSTALL-SAFETY.md`](docs/UNINSTALL-SAFETY.md)：morph 清理和存档安全。
- [`docs/LOCALIZATION.md`](docs/LOCALIZATION.md)：菜单翻译格式。
- [`packaging/HFA-PROFILE-TOOL.md`](packaging/HFA-PROFILE-TOOL.md)：profile 检查与导入导出。
- [`docs/CHANGELOG.md`](docs/CHANGELOG.md)：当前和近期版本变化。

## ❓ 常见问题

**需要安装旧 AdeptivePantyhose 吗？**

不需要。当前插件是独立替代方案，旧 DLL 必须停用。

**SE 1.5.97 能用吗？**

能。SE `1.5.97` 核心玩家流程已完成用户实机验收；v2.5.1 在当前框架路径上的用户
实机复测暂未发现问题。

**AE 能用吗？**

已构建并包含已知 AE 1.6.x 门禁，但尚未完成 AE 实机验收。请提供精确版本和日志，
不要把构建成功写成“所有 AE 已兼容”。

**1.7.104 支持吗？**

不在当前 v2.5.1 支持范围内。

**支持 NPC、随从或 VR 吗？**

不支持。v2.5.1 只处理玩家。

**第一次安装要重刷 BodySlide 吗？**

普通安装不需要。只有替换或重建袜子 NIF/TRI、修改身体/服装预设、改变 ARMA/NIF
路径或修复资产冲突时才需要重建网格。

## 📜 License

Copyright (C) 2026 Cos Adaptive Pantyhose contributors.

本项目以 **GNU GPL v3.0 or later**（`GPL-3.0-or-later`）发布。

- 完整、未修改的 GPL 文本：[`LICENSE.txt`](LICENSE.txt)
- 第三方组件与 GPL 例外：[`packaging/THIRD-PARTY-NOTICES.md`](packaging/THIRD-PARTY-NOTICES.md)
- 第三方许可证副本：[`licenses/`](licenses/)

本程序是自由软件：你可以依据 GNU 通用公共许可证重新分发和/或修改本程序，
条款版本为第 3 版或你选择的任何更高版本。本程序不提供任何担保；详情见
`LICENSE.txt`。

对应源码：

```text
https://github.com/Heman233/cos-adaptive-pantyhose
```

原服装、身体、鞋袜和其他第三方资源不包含在本项目中，也不因本项目换证而被重新许可。

## 👤 致谢

- **CharleneHoo**：原 **AdeptivePantyhose** 作者与项目来源。
  原仓库：`https://github.com/Charlenehoo/AdeptivePantyhose2`
- **alandtse / CommonLibSSE-NG contributors**：SE+AE 单 DLL 构建基础。
- **SKSE Menu Framework** 与 **RaceMenu/SKEE** 的作者和贡献者。
- **Caenarvon** 与 Cosplay 资产作者、转换作者和社区测试者。

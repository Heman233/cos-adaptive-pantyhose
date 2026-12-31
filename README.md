# Adjustable Pantyhose

一个面向 Skyrim SE/AE 的 SKSE 插件：根据玩家当前穿着的袜子与鞋子，通过
RaceMenu/SKEE BodyMorph 调整脚部角度和袜履贴合状态。

**Adjustable Pantyhose** 是 **AdeptivePantyhose** 思路的独立二创分支。它不修改源
NIF、TRI、ESP/ESL 或存档，也不包含袜子、鞋、身体或其他服装资产。

当前发布版本为 `2.7.0` beta（v39 实机验收构建）
唯一发布形态：单个 CommonLibSSE-NG `flatrim` DLL，同时面向 SE 与 AE。
许可证：`GPL-3.0-or-later`。

## ✨ 特性

- **未知鞋不再无解**：未知鞋默认进入 `manual_required`，显示可用 morph 通道，
  由玩家校准后保存为逐鞋覆盖；不会把陌生鞋静默猜成平底或高跟。
- **统一 3D 袜鞋调整页**：在同一个页面调整高度、查看鞋袜网格、使用红/绿笔刷
  精细清理，并通过底部单一主按钮提交高度、已计算的脚型结果和需要的手动遮罩；
  待保存状态直接显示在该按钮上，成功后自动清除；
  支持局部四等分、
  默认对称笔刷和可逆运行时应用。
- **精确参考脚形传递**：读取玩家平脚参考 C、鞋内 Feet B 和 `NoHeel=1` 时缓存的
  袜子平脚形态 A_flat；验证 B/C 索引拓扑后直接传递 `B-C`，并对目标脚模做逐轮
  有符号距离 clearance。旧权重/最近面投影已停用；法线和切线只更新脚部受影响
  顶点及邻接环，避免整条袜子变色。脚部拓扑与权重兼容的 Cos 袜子共享同一份
  脚部缓存。
- **常驻且不依赖鞋壳的画布**：只要当前 profile 有效且丝袜可捕获，3D 页面就保持
  可用；无可用鞋壳的鞋子会退化为丝袜画布，自动提示禁用，手动编辑继续工作。
- **光脚外观层与单边袜**：光脚笔刷保存为当前 profile/丝袜的外观遮罩，之后穿鞋
  仍然生效；鞋层与外观层独立保存、按固定优先级合成，鞋层不能解除外观层删除。
- **单 DLL，双运行时**：同一份发布包包含 SE 1.5.97、显式允许的 AE 1.6.x
  完整功能路径，以及 AE 1.7.104 已构建静态兼容路径，
  不再维护容易装错的 SE-only/AE-only 文件。
- **数据驱动 profile**：内置 `cos-caenarvon` profile 覆盖 186 条 active 袜子记录、
  43 个袜子资产、196 个 FormKey 和 109 双鞋。
- **多 morph 通道**：不假定所有资产都必须使用 `NoHeel`，支持任意通道名、范围、
  方向和分段映射。
- **安全求值**：换鞋、换袜、脱装、读档和新游戏后重新求值；未知鞋不自动写入。
- **可审计覆盖**：逐鞋校准保存在 `overrides.json`，实际写入过的通道记录在
  `state.json`，便于跨进程清理。
- **一键安全卸载**：清除插件生成的手动遮罩、Shape Fit 结果与本插件记录的 morph，
  暂停自动写入并保留恢复入口；`overrides.json`、Profile 和原始资产不删除。
- **中英双语菜单**：默认 English，可切换简体中文，也支持外置 UTF-8 JSON 翻译。
- **可验证 profile**：只有通过 schema、SHA256 索引和碰撞检查的 profile 才会自动应用。
- **菜单框架兼容探测**：实际检查框架模块和导出，在多个 SKSE 消息节点幂等重试；
  支持旧版核心菜单接口，并在缺少改名、主窗口或事件能力时局部降级。

## 🎮 支持范围

| 运行时 | 版本 | 当前状态 |
|---|---|---|
| Skyrim SE | `1.5.97` | 已验证 morph 基线；现有玩家流程已由用户实机验收 |
| Skyrim AE | 下列明确的 1.6.x 列表 | 完整 Morph/Preview 路径；依据 2.5.1 AE 用户实机兼容和 2.6.1 静态回归放行 |
| Skyrim AE | `1.7.104` | 已构建且静态验证通过，允许完整功能路径；尚未实机验证，因此不标为 fully supported |
| Skyrim AE | `1.7.99` | 拒绝加载：缺少匹配 RaceMenu/SKEE 公开证据 |
| Skyrim VR | — | 不支持 |

允许完整功能路径的 AE 1.6.x 为 `1.6.317`、`1.6.318`、`1.6.323`、
`1.6.342`、`1.6.353`、`1.6.629`、`1.6.640`、`1.6.659`、`1.6.1130`、
`1.6.1170` 和 `1.6.1179`。Epic `1.6.678`、未知 `1.6.x`、未知 `1.7.x`
和其他未列版本会在插件初始化前被明确拒绝。

AE 1.6.x 白名单与 SE 1.5.97 一样执行普通 Morph、实时 Preview 和 Override
路径。`1.7.104` 也已纳入发布包并允许完整功能路径，但运行时层级标记为
`static-compatible`；它已完成构建和静态验证，尚未完成本版本实机验收。
Safe Uninstall 的清理写入继续使用独立的安全清理通道。

“代码允许初始化”不等于“功能支持”，SKEE 可用也不等于视觉通过。SE `1.5.97`
的 v2.5.0 核心流程和 v2.5.1 当前菜单框架路径已有用户实机证据；AE 1.6.x 的
完整功能兼容来自 2.5.1 用户实机证明与 2.6.1 静态回归。AE `1.7.104` 已进入
发布支持表，但仅到静态兼容等级，不能写成 fully supported。

## 📦 环境要求

- 与精确游戏版本匹配的 SKSE。
- 与精确游戏版本匹配的 Address Library：
  - SE：`version-1-5-97-0.bin`
  - AE：对应的 `versionlib-1-6-xxx-0.bin`
  - AE `1.7.104`：Address Library v13，并需要 SKSE 2.3.1；RaceMenu 仅有
    `0.5.0 beta` 公开候选证据。
- RaceMenu/SKEE，且 `BodyMorph` 至少为 v4。
- 与目标运行时兼容的 SKSE Menu Framework。
- 你准备使用的 Cos/Caenarvon 原始服装资产。
- Mod Organizer 2（推荐）。

本插件不包含 ESP/ESL 记录，不需要单独的插件排序项。

## 🚀 安装

1. 安装并启用上述运行依赖与原始服装资产。
2. 停用旧 `AdeptivePantyhose_SE.dll`、旧 OAR-IED 同名 DLL 及其他同时写同一
   Actor morph 的提供者。
3. 在 MO2 中安装 `Adjustable Pantyhose-v2.7.0-beta.zip`。
4. 启用 `Adjustable Pantyhose` 并启动游戏。
5. 确认日志出现插件版本、`DataLoaded`、`SKEE: BodyMorph v4 ready` 和
   `SKSE Menu Framework registered (mode=api-compatible, API=1, menuEvent=true)`。

当前包的 `meta.ini` 使用 MO2 游戏插件标识 `gameName=SkyrimSE`，不是显示名称
`Skyrim Special Edition`。如果 MO2 显示“此模组源于其他游戏”，通常表示正在安装
旧版或错误重打包的 ZIP；请重新下载当前 `Adjustable Pantyhose-v2.7.0-beta.zip`。该提示
是归档元数据不匹配，不代表 DLL 内容来自其他游戏。打包规则见
[`packaging/README.md`](packaging/README.md)。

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

**鞋内脚模自动识别**默认关闭，可在设置页手动开启。开启后，穿着带 `Feet` 的鞋时，
插件自动尝试捕获；强度为
0% 等同于关闭。当前鞋没有可用脚模、玩家参考 C 不可用、当前袜子尚未缓存 A_flat，
或 B/C 拓扑不能精确对应时，只停止该模块并显示原因，不影响高度和手动遮罩。
脚模规划在后台计算，装备或强度变化后只应用最新上下文。逐鞋“恢复 / 删除”位于
“日志 / 数据档案”页，不再受 3D 工作台自动进入逻辑遮挡。

“自动学习／校准”会先把当前袜子高度保存为内存快照，再恢复干净基础分区并清零当前
高度后重新计算，防止重复校准叠加位移。点击 3D 工作台的总保存按钮提交脚型结果时，
会采用这次校准实际使用的受管理通道姿态及对应鞋高写入玩家鞋履数据，避免保存后
切回旧高度而使贴合失效；未保存就换鞋仍会恢复原高度覆盖。切换到光脚时鞋内脚型与
鞋范围遮罩立即退出，光脚外观遮罩不受影响。

旧权重/最近面投影路径会在实际使用中造成丝袜变色和形状错误，现已由精确参考
脚形传递替换。新路径只在取得玩家平脚 C、鞋内 Feet B 和 `NoHeel=1` 缓存的
A_flat 时运行；该实验功能默认关闭，开启后仍需玩家主动校准或保存，也不代表稳定版
跨鞋袜、动画或 Profile 支持承诺。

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
  -BuildDir .\build\msvc-flatrim-release `
  -ReleaseLabel beta
```

输出：

```text
dist/Adjustable Pantyhose/
dist/Adjustable Pantyhose-v2.7.0-beta.zip
dist/Adjustable Pantyhose-v2.7.0-beta.zip.sha256
dist/Adjustable Pantyhose-v2.7.0-beta.zip.manifest.sha256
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
Runtime policy
DataLoaded
SKEE: BodyMorph v4 ready
SKSE Menu Framework
[Apply]
manual_required
```

常见判断：

- **没有菜单**：先确认使用 v2.7.0 beta，查看能力探测日志、DLL winner 和 `skse64.log`。
- **没有 `BodyMorph v4 ready`**：先修 RaceMenu/SKEE，不要先怪 profile。
- **`DLL is present but was not loaded`**：文件存在但 SKSE 没有加载模块，检查加载
  失败、依赖和游戏/SKSE 精确版本。
- **`lacks required menu exports`**：日志会列出缺少的函数；通常是旧版、翻译包
  混带 DLL、覆盖链选错或不完整安装。
- **`legacy compatibility mode enabled`**：旧核心接口已被接受，检查随后是否出现
  `registered` 以及游戏内菜单是否可见。
- **旧版 `API is unavailable`**：属于 v2.5.0 门禁；先升级到当前版本再诊断。
- **未知鞋无自动形变**：默认安全策略就是等待手动校准。
- **没有效果**：检查袜子是否匹配 profile、`channels>0`、SKEE 和旧 DLL 冲突。

## 🧹 安全卸载

卸载前先执行：

```text
SKSE Menu Framework -> Adjustable Pantyhose -> Settings -> Safe Uninstall
```

确认手动遮罩、Shape Fit 结果与 morph 已清理后另存新档，退出游戏和 MO2，再停用或
删除模组。卸载前若工作台有未保存草稿，界面会先要求继续保存或明确放弃；清理或写入
失败时不会报告安全卸载成功。不要在游戏运行时只切换 MO2 条目。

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
实机复测暂未发现问题。v2.6.1 新增的常驻画布、光脚外观层、无鞋壳回退与分层遮罩
仍需独立完成实机回归。

**AE 能用吗？**

显式列出的 AE 1.6.x 允许完整 Morph/Preview 路径，依据是 2.5.1 版本的 AE
用户实机兼容证明和 2.6.1 静态回归。Epic `1.6.678`、未知 1.6.x 和未知 1.7.x
仍会拒绝加载，不能外推成“所有 AE 已兼容”。

**1.7.104 支持吗？**

已列入发布包。当前等级为 `static-compatible`：构建和静态验证通过，普通 Morph、
实时 Preview 与 Override 路径允许运行，但尚未完成 1.7.104 实机验收，因此不能
标为 fully supported。若实机出现问题，请提供准确版本、SKSE/Address Library、
RaceMenu 版本和相关日志。

**支持 NPC、随从或 VR 吗？**

不支持。v2.7.0 只处理玩家。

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

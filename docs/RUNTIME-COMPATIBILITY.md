# Adjustable Pantyhose v2.5.0 运行时兼容说明

> 发布版本：`2.5.0`  
> 构建类型：CommonLibSSE-NG `flatrim`，单个 DLL 同时面向 SE 与 AE  
> 明确不支持：Skyrim VR、NPC、AutoProbe 和兼容数据库

## 支持范围

| 运行时 | 版本 | 当前证据 |
|---|---|---|
| Skyrim SE | `1.5.97` | v2.5.0 用户实机验收：菜单、English/简体中文切换、未知鞋手动适配、换鞋恢复和长文本布局 |
| Skyrim AE | `1.6.317`～`1.6.1179` | 已实现运行时门禁和 SE+AE 单 DLL 构建；本地无 AE 可执行文件，尚未实机加载 |

AE 范围覆盖当前 CommonLibSSE-NG 已知并支持的 1.6.x 版本，包括
`1.6.317`、`1.6.318`、`1.6.323`、`1.6.342`、`1.6.353`、`1.6.629`、
`1.6.640`、`1.6.659`、`1.6.678`、`1.6.1130`、`1.6.1170` 和
`1.6.1179`。范围外或未来未知补丁会在进入 `SKSE::Init` 前被拒绝并写入日志。

这不是“所有 1.6.x 已在游戏内验证”的声明。精确 AE 版本必须在
`CosAdaptivePantyhose.log` 中记录后，才能把对应版本写入已实机验证列表。

## 必需依赖

- 与精确游戏版本匹配的 SKSE。
- 与精确游戏版本匹配的 Address Library：
  - SE 使用 `version-1-5-97-0.bin`。
  - AE 使用对应版本的 `versionlib-1-6-xxx-0.bin`。
- RaceMenu / SKEE BodyMorph v4。
- 与目标运行时兼容的 SKSE Menu Framework。

缺少精确 Address Library 时，CommonLibSSE-NG 或 SKSE 加载器会在插件逻辑运行前
拒绝加载。这不是 profile 或鞋袜资产错误。

## 构建与导出

- `msvc-flatrim-release`：唯一发布的 SE+AE 通用构建。
- `msvc-se-release`：仅供开发者回归源码，不生成或发布单独 SE ZIP。
- 发布构建必须同时导出 `SKSEPlugin_Load`、`SKSEPlugin_Query` 和
  `SKSEPlugin_Version`。
- DLL 必须包含版本标记：
  `CosAdaptivePantyhose version marker: 2.5.0`。
- DLL 必须包含运行时标记：
  `CosAdaptivePantyhose runtime family: SE+AE`。

## AE 实机验证待办

1. 在至少一个精确 AE 1.6.x 环境加载 DLL，并确认日志出现：
   `Runtime family: SE+AE` 和实际 `Game version`。
2. 确认 `DataLoaded`、SKEE BodyMorph v4、TESEquipEvent 和菜单注册成功。
3. 重复已测 Cos 高跟、平底、光脚、换鞋、换袜和读档场景。
4. 检查新 crash log、HDT-SMP 外观和菜单布局。
5. 通过后才可把该精确 AE 版本标记为实机通过；不能由构建成功外推。

## 菜单语言边界

- 菜单内置 `zh-CN` 和 `en`，新安装默认 `en`（English）。
- 外置翻译只覆盖菜单文本，不改变 SE/AE 运行时门禁。
- 菜单文本换行和页签重命名属于 UI 行为；当前进度见下方验收范围，不能外推到
  未测试的字体、分辨率或其他语言。

## 当前验收范围

已通过用户实机验收：

- Skyrim SE `1.5.97` 玩家。
- English 默认语言和 English/简体中文切换。
- 未知鞋显示可编辑通道、实时预览、保存逐鞋覆盖、撤销预览和切换已知鞋恢复。
- 第 1、2、4 页实际字体下的紧凑布局与长文本可见性。

仍待验证：

- Skyrim AE 任一 1.6.x 精确版本的加载与外观。
- NPC/随从、AutoProbe、兼容数据库和 VR；这些不属于 v2.5.0 发布范围。

## 数据兼容边界

当前 `baseline.json`、profile 和资产证据来自 SE 1.5.97 整合 profile。运行时 DLL
支持 SE+AE 不等于自动兼容其他 AE 整合包中的不同插件名、FormID、ARMA 路径或
袜子 morph。目标资产仍必须通过当前 VFS winner 和 profile 验证。

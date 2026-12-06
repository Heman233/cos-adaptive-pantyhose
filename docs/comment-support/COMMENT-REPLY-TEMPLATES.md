# 评论区中英文回复模板

> 使用前先确认项目身份和版本。将 `<...>` 替换为用户的实际信息。
> 权威事实见 [VERSION-AND-PREREQUISITES.md](VERSION-AND-PREREQUISITES.md)。

## 中文模板

### 1. 前置版本速答

```text
当前 Adjustable Pantyhose 2.5.0 不需要再安装 CharleneHoo 的旧
AdeptivePantyhose 插件，后者需要停用并二选一。请确认：
1. 游戏版本为 SE 1.5.97，或已知 AE 1.6.x 门禁版本；
2. SKSE 和 Address Library 与游戏精确版本匹配；
3. RaceMenu/SKEE BodyMorph v4 可用；
4. SKSE Menu Framework 与当前运行时兼容；
5. 对应的 Cos/Caenarvon 原服装资产已安装；
6. 旧 AdeptivePantyhose/OAR-IED DLL 和 Automatic Stocking Adaptation DLL 没有同时启用。
```

### 2. 用户引用“SE 3.0.2 / AE 3.0.6+”

```text
你看到的是 CharleneHoo 原作 AdeptivePantyhose 的版本规则：
SE 1.5.97 对应原作 v3.0.2，AE 1.6.1130+ 对应原作 v3.0.6+，
而且原作 v3.0.3+ 不支持 SE。

当前 Adjustable Pantyhose 2.5.0 是独立替代插件，使用一个 SE+AE 通用 DLL，
不需要另装原作 v3.0.2 或 v3.0.6。请不要同时启用两套提供者。
```

### 3. AE 兼容问题

```text
当前 DLL 已构建并包含已知 AE 1.6.317～1.6.1179 的运行时门禁，
但尚未完成 AE 实机验收，因此不能写成“所有 AE 已完全兼容”。

请提供精确 exe 版本、匹配的 SKSE 版本、Address Library 文件名，以及
CosAdaptivePantyhose.log 中的 Runtime family、Game version、DataLoaded、
SKEE BodyMorph 和 EquipEvent 行。若版本不在门禁列表，插件会在初始化前拒绝加载。
```

### 4. 菜单缺失

```text
请先确认 SKSE Menu Framework 已安装并加载，且当前 VFS winner 是
SKSE/Plugins/CosAdaptivePantyhose.dll。然后附上 skse64.log 中该 DLL 的加载结果。
如果同时启用了旧 AdeptivePantyhose 或 Automatic DLL，请先只保留一个并完全重启游戏。
```

### 5. 装了但没效果

```text
请先不要重刷 BodySlide，先发以下信息：
1. 当前袜子和鞋的名称及 FormKey；
2. 菜单显示的 profile、匹配来源和脚部状态；
3. 日志中的 [Apply]/EquipEvent 行；
4. 是否有 applicable=true、channels>0；
5. 是否启用安全卸载或旧 DLL 冲突。

如果日志没有匹配当前袜子，问题在 profile/资产合同；如果通道存在但外观不变，
再检查袜子是否实际包含对应 morph shape。
```

### 6. 未知鞋

```text
未知鞋默认是手动适配，不会自动猜成平底或高跟。穿上受支持袜子和未知鞋后，
打开菜单调整当前 profile 的 morph 通道，点“保存并关闭”生成逐鞋覆盖。
你可以随后在设置中选择未知鞋策略；选择“不自动适配”时仍可手动校准。
```

### 7. BHUNP/UBE/第三方服装

```text
当前内置 profile 只证明已验证的 CBBE/3BA Cos/Caenarvon 资产组合。
BHUNP、UBE、转换版或第三方鞋不能只凭“看起来同名”判定兼容。

请确认目标袜子实际拥有所需 morph 通道及平底/高跟端点；缺少目标时插件不会猜值。
如果提供当前袜子、鞋的 FormKey、ARMS/ARMA 路径、BodySlide 滑块截图和日志，
可以进一步判断是资产不支持还是 profile 未匹配。
```

### 8. Debug 运行库缺失

```text
MSVCP140D.dll、VCRUNTIME140D.dll 等是 Debug CRT 依赖，不应安装调试运行库来绕过。
请删除误装的 Debug DLL，重新下载正式 Adjustable Pantyhose-v2.5.0.zip，并核对
SHA256 5FBE2E7384E6030C707EF5E0839B6AB2E98053D0DAC0BB23EC8895A4C909B902。
```

### 9. 请求日志

```text
仅凭“不能用”无法定位。请按模板提供：精确游戏版本、插件版本、SKSE 与
Address Library 版本、RaceMenu/SKEE 和 SKSE Menu Framework 版本、当前袜/鞋
FormKey、完整 CosAdaptivePantyhose.log，以及 skse64.log 中相关加载行。
外观问题请附截图或短视频。
```

### 10. 当前版本暂不支持

```text
这个运行时目前不在 Adjustable Pantyhose 2.5.0 的已验证/门禁范围内，
我不能把 SE 1.5.97、AE 1.6.x 或其他社区补丁的结果外推给它。
请保留精确版本和日志；后续新增支持时需要对应运行时实际构建和实机验证。
```

### 11. 菜单框架 API 不可用

```text
日志中的 “SKSE Menu Framework API is unavailable; menu registration skipped”
表示菜单框架文件可能存在，但 API 没有成功加载。

请检查：
1. skse64.log 中 SKSEMenuFramework.dll 是否真正加载；
2. 框架版本是否与游戏和 SKSE 精确版本匹配；
3. 是否被其他模组覆盖。

修复后应出现 “SKSE Menu Framework registered (API 1)”。
已知鞋自动匹配仍可能工作，但没有菜单时无法完成未知鞋手动校准。
```

### 12. 查询 Cos 包、OSP 或 SliderSet

```text
请提供鞋袜的 FormKey 或游戏内完整名称。我才能核对当前 VFS winner，并分别回答：
所属 Cos 服装包、BodySlide .osp 文件、SliderSet 项目名和输出 NIF。

例如“角色扮演 高跟乐福鞋 - 亮面款”：
Cos 包：【服装】Cosplay Pack - hdt SMP (CBBE 3BA)
OSP：[Caenarvon] Cosplay Schooldays 3BA.osp
SliderSet：[Caenarvon] Cosplay Sailor Loafer Heel (3BA)
shape：2_loafersHeel
输出：Sailor_shoesHeel_1.nif
```

## English templates

### 1. Quick prerequisite answer

```text
Adjustable Pantyhose 2.5.0 does not require the old AdeptivePantyhose plugin.
Keep the old AdeptivePantyhose, OAR-IED and other morph-provider DLLs disabled.

Please verify:
1. Skyrim SE 1.5.97 or a listed AE 1.6.x runtime;
2. SKSE and Address Library matching the exact executable version;
3. RaceMenu/SKEE with BodyMorph v4 available;
4. a compatible SKSE Menu Framework build;
5. the original Cos/Caenarvon clothing assets you intend to use;
6. no other provider writing the same Actor morph channels.
```

### 2. User quotes “SE 3.0.2 / AE 3.0.6+”

```text
Those are version rules for CharleneHoo's original AdeptivePantyhose:
SE 1.5.97 uses original v3.0.2, AE 1.6.1130+ uses original v3.0.6+,
and original v3.0.3+ does not support SE.

Adjustable Pantyhose 2.5.0 is a separate alternative plugin with one universal
SE+AE flatrim DLL. It does not require original v3.0.2 or v3.0.6, and the two
providers must not be enabled at the same time.
```

### 3. AE support

```text
The DLL includes runtime gates for the known AE 1.6.317-1.6.1179 range,
but AE has not yet been verified in-game, so I cannot claim full AE support.

Please provide the exact executable version, matching SKSE version,
Address Library filename, and the Runtime family, Game version, DataLoaded,
SKEE BodyMorph and EquipEvent lines from CosAdaptivePantyhose.log.
```

### 4. Menu missing

```text
Please confirm that SKSE Menu Framework is installed and loaded, and that
SKSE/Plugins/CosAdaptivePantyhose.dll is the VFS winner for the current profile.
Attach the corresponding load lines from skse64.log. If a legacy AdeptivePantyhose
or Automatic DLL is also enabled, disable all but one provider and fully restart.
```

### 5. No visible effect

```text
Please check the menu and log before rebuilding BodySlide:
- the current stocking is reported as applicable=true;
- the correct profile is selected and channels>0;
- SKEE BodyMorph is available;
- Safe Uninstall is not still pausing writes;
- no legacy provider conflict remains;
- the stocking actually has the required morph shape.
```

### 6. Unknown shoe

```text
Unknown shoes intentionally use manual adaptation by default. They are not guessed
as flat or high-heeled. Equip a supported stocking and the shoe, adjust the active
profile's morph channels, then choose Save and Close to create a per-shoe override.
```

### 7. Conversion or third-party assets

```text
The built-in profile verifies specific Cos/Caenarvon CBBE/3BA asset combinations.
A similarly named BHUNP, UBE, converted or third-party asset is not automatically
compatible. The target stocking must contain the required morph channels and
verified endpoints; missing targets are reported as unsupported instead of guessed.
```

### 8. Debug runtime DLLs

```text
MSVCP140D.dll and VCRUNTIME140D.dll are Debug CRT dependencies and should not be
installed as a workaround. Remove any accidentally installed Debug DLL, download
the official Adjustable Pantyhose-v2.5.0.zip, and verify SHA256
5FBE2E7384E6030C707EF5E0839B6AB2E98053D0DAC0BB23EC8895A4C909B902.
```

### 9. Request logs

```text
I need the exact game version, plugin version, SKSE and Address Library versions,
RaceMenu/SKEE and SKSE Menu Framework versions, the current stocking/shoe FormKeys,
the complete CosAdaptivePantyhose.log, and the relevant skse64.log load lines.
Please attach a screenshot or short clip for visual issues.
```

### 10. Outside the supported range

```text
That runtime is outside the current supported and verified range for
Adjustable Pantyhose 2.5.0. Results from SE 1.5.97, AE 1.6.x builds or other
community patches cannot be extrapolated to it. A future version would require
an exact build and an in-game verification for that runtime.
```

### 11. Menu Framework API unavailable

```text
"SKSE Menu Framework API is unavailable; menu registration skipped" means the
framework may be present, but its menu API did not initialize.

Please check whether SKSEMenuFramework.dll is actually loaded in skse64.log,
matches your exact game/SKSE version, and is not overwritten by another mod.
After a successful load, the log should show:
"SKSE Menu Framework registered (API 1)".

Known shoes may still auto-apply, but unknown shoes cannot be calibrated without
the menu.
```

### 12. Cos package, OSP or SliderSet lookup

```text
Please provide the item's FormKey or full in-game name. A complete answer must
include the source Cos package, BodySlide .osp file, SliderSet project name and
output NIF after checking the current VFS winner.

Example for the glossy high-heeled loafers:
Cos package: 【服装】Cosplay Pack - hdt SMP (CBBE 3BA)
OSP: [Caenarvon] Cosplay Schooldays 3BA.osp
SliderSet: [Caenarvon] Cosplay Sailor Loafer Heel (3BA)
Shape: 2_loafersHeel
Output: Sailor_shoesHeel_1.nif
```

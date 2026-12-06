# Cos 鞋袜资产与 BodySlide 查询说明

> 用途：回答“这件衣服在哪个 Cos 包”“对应哪个 BodySlide 文件”一类问题。
> 原则：以 FormKey、ARMA、NIF winner 和 OSP 内容为准，不按文件夹名猜。

> 版本与前置边界见 [VERSION-AND-PREREQUISITES.md](VERSION-AND-PREREQUISITES.md)；
> 评论短答见 [FAQ.md](FAQ.md)。

## 查询顺序

1. 从日志或游戏记录取得 FormKey，例如：

```text
[Caenarvon] Cosplay Pack.esp|0008A2
```

2. 在 `data/baseline.json` 查找记录，读取 `editorId`、`armaKey`、`assetKey`、
   `nif` 和 `category`。
3. 用 `skyrim-workbench.cmd source` 查询 NIF 与 OSP 的实际 VFS winner。
4. 在候选 `.osp` 中搜索输出文件名或 shape 名，读取 `SliderSet` 项目名。
5. 只有完成以上步骤，才能回答“哪个包、哪个 BS 文件、哪个项目”。

```powershell
$W='D:\iniRePather-Skyrim\_agent\scripts\skyrim-workbench.cmd'
& $W source 'meshes/Caenarvon/Cosplay/<mesh>_1.nif' --json
& $W source 'CalienteTools/BodySlide/SliderSets/<file>.osp' --json
```

## 高跟乐福鞋

游戏内名称：

```text
角色扮演 高跟乐福鞋 - 亮面款
```

| 项目 | 值 |
|---|---|
| 插件 | `[Caenarvon] Cosplay Pack.esp` |
| FormKey | `0008A2` |
| EditorID | `aCPSailorShoesHeel` |
| ARMA | `[Caenarvon] Cosplay Pack.esp\|00089E` |
| asset key | `[Caenarvon] Cosplay Pack.esp\|Sailor_shoesHeel_1` |
| 服装包 | `【服装】Cosplay Pack - hdt SMP (CBBE 3BA)` |
| NIF | `meshes/Caenarvon/Cosplay/Sailor_shoesHeel_1.nif` |

BodySlide：

```text
CalienteTools/BodySlide/SliderSets/[Caenarvon] Cosplay Schooldays 3BA.osp
```

SliderSet/项目名：

```text
[Caenarvon] Cosplay Sailor Loafer Heel (3BA)
```

SourceFile：

```text
[Caenarvon] Cosplay Sailor Loafer Heel (3BA).nif
```

目标 shape：

```text
2_loafersHeel
```

输出：

```text
Meshes\Caenarvon\Cosplay\Sailor_shoesHeel_1.nif
```

三个高跟乐福鞋颜色变体共用该资产：

| FormKey | EditorID | 名称 |
|---|---|---|
| `0008A2` | `aCPSailorShoesHeel` | 角色扮演 高跟乐福鞋 - 亮面款 |
| `0008CE` | `aCPSailorShoesHeel2` | 角色扮演 高跟乐福鞋 - 皮质款 |
| `0008E1` | `aCPSailorShoesHeel3` | 角色扮演 高跟乐福鞋 - 白色款 |

当前 profile 中 OSP winner 为 `【服装】Cosplay Pack - hdt SMP (CBBE 3BA)`；
NIF winner 为 `Overwrite`，表示该 NIF 曾由 BodySlide 输出。

## Sailor Garter 吊袜带长筒袜

| 项目 | 值 |
|---|---|
| FormKey | `0008CA`、`000E0C` |
| asset key | `[Caenarvon] Cosplay Pack.esp\|Sailor_Garter_1` |
| OSP | `[Caenarvon] Cosplay Schooldays 3BA.osp` |
| SliderSet | `[Caenarvon] Cosplay Sailor Garter (3BA)` |
| shape | `acc_stocking` |

专项证据：

```text
evidence/cosplay-garter-bunny-support-20261205.json
```

## Bunny Stocking

| 项目 | 值 |
|---|---|
| 记录 | `000DB0`、`000DC2`、`00088F`、`000890`、`000DF1` |
| 资产 | `Bunny_Stocking_1` |
| OSP | `[Caenarvon] Cosplay Bunny 3BA.osp` |
| SliderSet | `[Caenarvon] Cosplay Bunny Stocking (3BA)` |
| shape | `3_stocking` |

## 任意 OSP 的定向查询

先限定到 Cosplay 包，不扫描整个 `mods`：

```powershell
rg -l -F '<OutputFile 或 shape 名>' `
  'D:\iniRePather-Skyrim\Mod Organizer 2\mods\【服装】Cosplay Pack - hdt SMP (CBBE 3BA)' `
  -g '*.osp'
```

在命中的 XML 中查找：

```xml
<SliderSet name="[项目名]">
  <SourceFile>[源 NIF]</SourceFile>
  <OutputPath>Meshes\...</OutputPath>
  <OutputFile>...</OutputFile>
  <Shape target="...">...</Shape>
</SliderSet>
```

## 安全边界

- 查询不授权修改 `.osp`、NIF、TRI、ESP/ESL 或 BodySlide 输出。
- 不同模组可能有同名 OSP；必须用 `source` 查询实际 winner。
- BodySlide 输出到 `Overwrite` 不等于原 Cos 包被修改。

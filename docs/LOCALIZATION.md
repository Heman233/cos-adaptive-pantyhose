# Adjustable Pantyhose 菜单本地化

## 默认语言

默认语言为 English：

```ini
[General]
Language = en
```

内置语言：

- `zh-CN`：简体中文
- `en`：English

旧版 `settings.ini` 没有 `Language` 字段时自动使用 `en`，不会因为缺少字段而
阻止加载。

## 翻译文件位置

发布包内置：

```text
SKSE/Plugins/CosAdaptivePantyhose/localization/zh-CN.json
SKSE/Plugins/CosAdaptivePantyhose/localization/en.json
```

同一目录可增加其他 JSON 文件，或放置同名文件覆盖内置文本。目录中所有 `.json`
文件会按文件名稳定排序加载；后加载的同键文本覆盖先加载值。

## 文件格式

```json
{
  "languageCode": "en",
  "displayName": "English",
  "strings": {
    "menu.tab.shoes": "Shoe Management",
    "shoes.learn": "Learn / calibrate\ncurrent shoes"
  }
}
```

字段要求：

- `languageCode`：非空语言代码，选择后写入 `settings.ini`。
- `displayName`：语言选择器显示名称。
- `strings`：字符串键与译文对象。
- 文件必须使用 UTF-8 JSON。
- 翻译 JSON 只提供文本，不参与鞋袜、profile、morph 或安全卸载判断。

## 占位符

必须原样保留对应文本中的占位符：

- 菜单固定标签和状态行使用 `%s`、`%u`、`%zu`、`%.3f` 等格式符。
- 运行时活动记录和本地化辅助文本使用 `{}`、`{:.3f}` 等 fmt 格式符。
- 不匹配的格式符会回退到原文，避免菜单崩溃；但译文会显示为不完整。

新增语言时应复制最新 `en.json` 的完整键集合，修改
`languageCode`、`displayName` 和 `strings` 值。缺失键优先回退 `en`，再回退
`zh-CN`。

## 长文本布局

菜单对长文本采用以下策略：

- 正文、帮助、错误和活动记录按当前窗口宽度自动换行。
- 操作按钮使用单行短标签和紧凑内边距，空间不足时整组按钮换行，不靠夸张宽度
  或按钮内多行文字防裁切。
- 按钮的完整说明通过自动换行工具提示显示；操作名称本身保持简短、可扫描。
- 鞋表合并重复信息并使用可伸缩列，名称、FormKey、来源和适配值可自动换行。
- 语言、profile 和未知鞋策略下拉框显示悬停完整文本。
- 不依赖横向滚动才能看到关键状态或警告。

正文翻译可以包含换行符，但按钮标签应优先保持单行；不要用空格或换行手工补齐
固定宽度，也不要把长句塞进按钮。不同字体、语言和分辨率下的自动布局结果会不同。

## 失败与回退

- 未知语言代码回退到 `en`，English 不可用时再回退 `zh-CN`。
- 外置 JSON 损坏或缺少必需字段时记录错误并继续使用内置语言。
- 当前语言缺少某个键时依次回退到内置 `en` 和 `zh-CN`。
- 翻译文件不会改变 DLL 加载名、数据目录、morph namespace 或 profile ID。

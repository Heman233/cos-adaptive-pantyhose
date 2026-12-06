# Adjustable Pantyhose 评论区答复资料

> 整理日期：2026-12-06
> 对应版本：`Adjustable Pantyhose 2.5.0`
> 用途：快速回答前置依赖、版本选择、冲突、无效果、未知鞋和问题反馈类评论。

## 先看结论

- 当前发布物是 `Adjustable Pantyhose-v2.5.0.zip`，包内只有一个
  SE+AE `flatrim` DLL。
- 不要在它之外再启用旧 `AdeptivePantyhose_SE.dll` 或 OAR-IED 补丁中的同名
  旧 DLL；两者是二选一关系。
- 旧原作评论中的“SE 用 3.0.2、AE 1.6.1130+ 用 3.0.6+”只适用于
  CharleneHoo 的原版 `AdeptivePantyhose`，不是当前二创版的安装要求。
- 当前插件仍需要对应的 Cos/Caenarvon 原始服装包。插件不包含袜子、鞋、身体或
  服装网格。
- SE `1.5.97` 已完成用户实机验收；已知 AE `1.6.317`～`1.6.1179`
  已构建支持，但没有 AE 实机验收结论。

## 文件分工

| 文件 | 用途 |
|---|---|
| [VERSION-AND-PREREQUISITES.md](VERSION-AND-PREREQUISITES.md) | 版本线、必需依赖、旧原作版本和证据边界的唯一权威正文 |
| [FAQ.md](FAQ.md) | 面向评论用户的短问答，覆盖高频问题和排查步骤 |
| [COMMENT-REPLY-TEMPLATES.md](COMMENT-REPLY-TEMPLATES.md) | 可直接改写粘贴的中英文评论回复模板 |
| [ISSUE-REPORT-TEMPLATE.md](ISSUE-REPORT-TEMPLATE.md) | 要求用户提交版本、日志和复现信息时使用的模板 |
| [COMMENT-TRIAGE.md](COMMENT-TRIAGE.md) | 内部分流表：症状对应哪份说明和哪条回复 |
| [ASSET-LOOKUP.md](ASSET-LOOKUP.md) | Cos 服装包、BodySlide `.osp`、SliderSet 项目和输出 NIF 查询 |
| [NEXT-AGENT-PROMPT.md](NEXT-AGENT-PROMPT.md) | 下一 Agent 处理评论和版本问题的完整指令 |

## 建议回复顺序

1. 先判断用户说的是当前二创版、旧原作，还是另一个
   `Automatic Stocking Adaptation` 插件。
2. 要求给出精确游戏版本、插件文件名/版本和日志中的版本行。
3. 版本不匹配时直接给依赖检查，不要先让用户重刷 BodySlide。
4. 只有一个或多个旧 DLL 同时存在时，先让用户保留一个提供者并重启。
5. 外观问题时再检查 profile、袜子资产、morph 通道和实机截图。

## 证据边界

- 当前版本和依赖结论以 [RUNTIME-COMPATIBILITY.md](../RUNTIME-COMPATIBILITY.md)、
  [V2.5.0-RELEASE-REPORT.md](../V2.5.0-RELEASE-REPORT.md) 和
  [USER-MANUAL.md](../USER-MANUAL.md) 为准。
- 评论区原始资料位于
  `D:\iniRePather-Skyrim\output\playwright\nexus-comments\comments-consolidated.json`，
  只作为问题来源；
  具体兼容结论必须回到发布文档、源码、当前 VFS winner 和运行日志。
- 旧原作版本规则引用 Nexus mod `153619` 的 CharleneHoo 置顶评论
  `162168508`（2025-11-27）和评论 `179576667`（2026-11-11）。
- 没有 AE 实机日志时，不得回复“AE 已完全兼容”或“所有 AE 1.6.x 已验证”。
- 没有对应原服装资产、目标 morph 和当前 VFS winner 证据时，不得承诺任意
  BHUNP、UBE、第三方鞋或整合包可直接兼容。
- 用户与版本摘要见 [CHANGELOG.md](../CHANGELOG.md)。

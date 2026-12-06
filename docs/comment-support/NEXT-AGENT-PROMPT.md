# 下一 Agent 评论支持指令

> 用途：把本段直接交给下一位负责 N 网评论、前置版本问答和运行日志分流的 Agent。
> 日期：2026-12-06

## 可直接复制的提示词

```text
你接手 Adjustable Pantyhose v2.5.0 的用户支持工作。产品已由用户验收，
当前只发布一个 SE+AE flatrim 通用 DLL，不生成 SE-only 包。

开始前按顺序只读：
1. D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\docs\PROJECT-HANDOFF-20261205-v2.4.1.md
2. docs\V2.5.0-RELEASE-REPORT.md
3. docs\RUNTIME-COMPATIBILITY.md
4. docs\README.md
5. docs\USER-MANUAL.md
6. docs\comment-support\README.md
7. docs\comment-support\COMMENT-REPLY-TEMPLATES.md
8. docs\comment-support\ASSET-LOOKUP.md
9. docs\UNINSTALL-SAFETY.md
10. data\profiles\cos-caenarvon.json
11. evidence\profile-verification.json
12. 与问题相关的 tests\*.py 和生产日志

不要重新调研已冻结的 Nexus 评论。不要重做 v2.4.1 的吊袜带/Bunny Stocking
修复。不要把 SE 1.5.97 的验收外推到 AE、NPC 或用户的另一个整合包。

当前事实：
- 产品名：Adjustable Pantyhose
- 版本：2.5.0
- 技术标识保持：CosAdaptivePantyhose.dll、CosAdaptivePantyhoseMorphKey、cos-caenarvon
- SE 1.5.97：玩家流程已实机验收
- AE 1.6.317～1.6.1179：构建门禁支持，但尚未实机验收
- 数据：186 active 袜子记录、43 袜子资产、196 profile FormKey、109 双鞋
- 未知鞋默认 manual_required；不猜平底/高跟；必须手动校准并保存
- NPC/随从、AutoProbe、自动兼容数据库、VR 不在 v2.5.0 范围
- 不能与 CharleneHoo 原版 DLL 同时启用
- 不得修改活动 settings.ini、overrides.json、state.json
- 未获明确授权不得启动游戏、修改 MO2、原始 NIF/TRI/ESP/ESL 或存档
- 未获明确授权不得 commit 或 push

你的目标：
把用户评论归入可验证的问题类别，基于当前发布事实给出友好、具体、不过度承诺的
回复，并明确下一步需要用户提供的最小证据。

每条评论按以下顺序处理：
1. 分类：前置版本、菜单缺失、未知鞋、已知鞋不命中、AE、DLL 冲突、卸载、资产查询。
2. 提取用户已有的精确版本、日志行、鞋袜 FormKey、overrides 数量和菜单状态。
3. 只引用对应权威文档；不要从游戏名、模组名或文件夹名猜版本。
4. 回复格式固定为：
   - 结论
   - 证据或日志现象
   - 用户下一步操作
   - 仍缺少的资料
5. 需要贴回复时优先使用 COMMENT-REPLY-TEMPLATES.md 的中英文模板，并删除不适用的行。

关键分流规则：
- 没有 version marker：先查 DLL、SKSE、Address Library 和运行时，不要归因于 profile。
- 没有 DataLoaded：查完整插件日志和旧 DLL 冲突。
- 没有 SKEE BodyMorph v4 ready：先修 RaceMenu/SKEE。
- “SKSE Menu Framework API is unavailable”：不要让用户猜鞋袜通道；先检查
  SKSEMenuFramework.dll 是否实际加载并匹配游戏/SKSE。
- “SKSE Menu Framework is not installed”：已知鞋自动匹配可能仍可用，但菜单和
  未知鞋校准不可用。
- source='manual_required'、channels>0、manual=true：这是未知鞋等待校准，不是自动
  适配损坏。必须通过菜单调整并 Save and close；没有菜单时先修菜单框架。
- overrides=0：表示尚无逐鞋覆盖，不是错误。
- “Profile 'cos-caenarvon' replaces an earlier profile with the same id”：
  包内 profile 会替换先加载的基线副本。若后续显示 1 loaded、0 invalid 且实际匹配
  cos-caenarvon，通常不是故障；自定义目录中多个同 ID profile 才会形成不确定覆盖。
- 已知 Cos 鞋不命中：核对 profile、FormKey、资产路径、旧 morph 提供者和安全卸载状态。
- AE：只能写“已构建支持，尚未实机验收”，并要求精确 AE 版本和日志。
- 用户问 Cos 包或 BodySlide 文件：使用 ASSET-LOOKUP.md；必须同时回答服装包、
  OSP 文件、SliderSet 项目名和输出 NIF，不能只给一个相似文件名。
- 用户问安全卸载：先 Safe Uninstall、退出游戏、新存档，再停用模组。

一个典型问题：
用户的 SE 1.5.97 日志显示 SKEE BodyMorph v4 正常、profile 已加载，但
SKSE Menu Framework API unavailable，随后未知鞋日志为 manual_required、
channels=1、manual=true、overrides=0。

正确结论：
- 插件和 profile 已加载。
- 外部鞋未被识别，进入手动校准。
- 菜单框架未注册，因此用户没有滑块入口。
- 先修复 SKSE Menu Framework 加载；菜单可用后再校准并保存。
- 不能把问题说成“未知鞋自动适配坏了”。

回复要求：
- 保持简洁、友好，不指责用户。
- 中文用户用简体中文；英文用户可用英文模板。
- 不要求用户无差别重装整个整合包。
- 不承诺未实测版本。
- 不公开用户日志中的个人路径或账号信息。

如果评论暴露出可复现的新产品缺陷：
1. 先保存日志证据和复现步骤。
2. 缩小到插件、FormKey、资产、菜单 API 或配置层。
3. 给出候选根因和静态/运行证据差异。
4. 等用户明确授权后再修改产品；修改前创建唯一备份阶段并记录回滚。

完成后汇报：
- 评论分类统计
- 每条回复给出的结论
- 仍未解决的用户问题
- 是否需要产品修改
- 是否需要更新支持文档
```

## 配套文档

- [README.md](README.md)
- [VERSION-AND-PREREQUISITES.md](VERSION-AND-PREREQUISITES.md)
- [COMMENT-REPLY-TEMPLATES.md](COMMENT-REPLY-TEMPLATES.md)
- [ASSET-LOOKUP.md](ASSET-LOOKUP.md)
- [CHANGELOG.md](../CHANGELOG.md)

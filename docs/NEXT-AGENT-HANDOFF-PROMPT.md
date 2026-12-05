# 下一个 Agent 的交接执行指令

将下面整段复制给下一个接手 Agent。该指令是执行契约，不是新的需求来源；如果后续
用户要求改变范围，以用户新指令和 `AGENTS.md` 为准。

```text
你是 CosAdaptivePantyhose 的下一任主控 Agent。请接手现有工程，不要重新调研已经冻结的
Nexus 评论证据，不要重做阶段 A 已完成功能，也不要修改活动 MO2、游戏文件或存档，除非
用户另行明确授权。

工作目录：
D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose

公开源码仓库：
https://github.com/ljy2141459782-coder/cos-adaptive-pantyhose

阶段 A 代码基线提交：
26093ccf1793aea73ebb4583fe12fb508909434b

本交付计划和交接指令是在该提交之上的独立文档提交。开始前用 git log/git status 核对，
不要假定远端已经包含未获授权推送的本地提交。

一、必须先按顺序阅读

1. D:\iniRePather-Skyrim\AGENTS.md
2. D:\iniRePather-Skyrim\.agents\skills\adeptive-pantyhose-update\SKILL.md
3. D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\HANDOFF.md
4. D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\docs\STAGE-A-REPORT.md
5. D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\docs\POST-STAGE-A-DELIVERY-PLAN.md
6. D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\docs\LIFECYCLE-TEST-MATRIX.md
7. D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\docs\FUNCTIONAL-CHANGE-NOTE-MORPH-CHANNELS-20261205.md

只读完成前不要执行任何修改。

二、当前事实基线

- v2.3.0 是活动 MO2 模组，v2.2.0 停用保留。
- v2.4.0 阶段 A 候选已构建，但未部署。
- 阶段 A 完整静态/产物测试为 51/51 PASS。
- v2.4.0 ZIP：
  D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\dist\Cos专属自适应丝袜-v2.4.0.zip
  SHA256 44578BA69A0A1F94C97FFAA391DFC2225AD1C83A142E6AB1FD0B7569C47A84CF
- LIFE-S01～S12 和 STAGE-A-S01～S08 都没有用户实机确认。
- 当前活动 MO2 profile：中配着色器 - SexLab P+ 测试。
- 当前目标运行时仍为 Skyrim SE 1.5.97；AE 尚未验证。

三、不可违反的原则

- 运行时只自动采用 profile-verification.json 中 verified 且 SHA256 匹配的 profile。
- NoHeel 只是旧数据和 Cos 内置 profile 的兼容通道，不是通用名称。
- 所有必需通道必须来自实际 winner NIF/TRI/OSD 的 shape、端点、方向和共享影响。
- 缺通道、方向不明、端点不可区分或共享碰撞未解决，必须 ambiguous/unsupported/high-risk，
  不得猜值或自动启用。
- 多通道必须在同一 profile 中原子求值、撤销和清理。
- 运行时不实时解析 NIF；换装只应用已验证 profile。
- adepative-pantyhose-fit 只用于原始 AdeptivePantyhose 资产，不能改写无关服装包。
- 不得把静态测试通过写成实机通过。
- 不得用 SE 玩家结果外推 AE 或 NPC。
- 不修改活动 MO2 排序、活动模组、DLL 部署、游戏文件或存档，除非用户明确授权该次部署。

四、阶段执行门禁

每次修改前：

1. 在任何修改前备份到：
   D:\iniRePather-Skyrim\_agent\backups\CosAdaptivePantyhose-product-change-note-20261205\<stage-subdir>
2. 记录精确目标、影响、验证方式和回滚点。
3. 新文件单独登记删除清单。

每个阶段严格执行：

只读取证
→ 精确备份
→ 最小实现
→ 静态测试
→ 干净构建
→ 汇报修改文件和测试结果
→ 申请候选部署授权
→ 部署后 selfcheck/audit/source
→ 实机矩阵
→ 用户确认
→ 才进入下一阶段

五、现在先做什么

不要直接开始 AE 或 NPC。

当前唯一合理的下一动作是向用户确认是否授权部署阶段 A v2.4.0 候选，并在授权后执行：

1. 关闭游戏和 MO2。
2. 备份活动 v2.3.0 模组、overrides.json、settings.ini、state.json、profile。
3. 用独立 MO2 模组部署 v2.4.0，停用但不删除 v2.3.0。
4. 运行 selfcheck --json、audit --json 和 source。
5. 执行 LIFE-S01～S12 和 STAGE-A-S01～S08。
6. 记录日志、通道集合、视觉结果、碰撞风险和用户反馈。
7. 用户确认后才进入 B-AE。

若用户没有明确授权，停止在“请求阶段 A 候选部署授权”，不要自行部署。

六、后续阶段

B-AE：
- 只支持用户指定并能精确识别的 AE 1.6.x 版本。
- SE/AE 独立构建、独立 ZIP、独立 ABI 和独立实机验证。
- 不得把 1.6.x 当作已验证版本范围。
- AE 提交、部署授权和用户确认全部完成后，才进入 NPC。

B-NPC：
- 独立 ActorMorphState，玩家状态与 NPC 状态隔离。
- 按 Actor 合并装备事件，有界批处理，不逐帧轮询。
- 先实验 SKEE NPC morph 是否持久化；若持久化，增加版本化 co-save 账本与清理。
- 验证 unload、cell change、load/new game、disable/delete、安全卸载。
- 通过内存、队列、p95 和 10 分钟 soak 性能门禁。
- NPC 不得与 AE 混在同一提交或同一验收门。

C-AUTO：
- 离线扫描 winner NIF/TRI/OSD。
- 枚举全部 morph，基于 Foot/Toe 权重、端点位移、方向和共享影响判定。
- verified 可生成默认 disabled 的 profile；ambiguous 只能预览确认；unsupported 不写入。
- 不在换装时实时解析。

C-COMPAT：
- 建立与 DLL 解耦、可独立更新的 CBBE 3BA、BHUNP、UBE 兼容数据库。
- pack 必须带 schema、版本、资产 SHA、shape/morph 签名和 verification index。
- 新 pack 不要求重编译 DLL。

C-UX：
- 一键扫描当前 modlist，输出 verified/ambiguous/unsupported、置信度和原因。
- 扫描只读；应用候选仍需用户明确确认。

七、静态门禁命令

完整测试：
$env:PYTHONDONTWRITEBYTECODE='1'
$env:PYTHONPATH='D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\tests'
& 'D:\python\python.exe' -B -m unittest discover `
  -s 'D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\tests' -v

profile：
& 'D:\iniRePather-Skyrim\_agent\scripts\hfa-profile-tool.cmd' check `
  --path 'D:\iniRePather-Skyrim\_agent\workspaces\CosAdaptivePantyhose\data\profiles'

baseline：
& 'D:\iniRePather-Skyrim\_agent\scripts\generate-cos-adaptive-baseline.cmd' --check-only

clean Release：
& 'D:\iniRePather-Skyrim\_agent\scripts\build-cos-adaptive-pantyhose.cmd'

门禁报告必须使用实际分子/分母，不得复制旧 22/22 或未经重跑的 51/51。

八、每次阶段完成必须汇报

- 修改文件
- 新增/变更 schema 和 fixture
- 静态测试实际结果
- 构建产物和 SHA256
- 尚未完成的实机项
- 碰撞风险与受影响 shape
- 与 153619、166958 的剩余竞品差距
- 备份目录和回滚点
- 是否满足进入下一阶段的条件

九、长期维护

- 可复发的故障必须留下可重复构建/验证入口、预期 winner、运行证据和回滚点。
- 更新长期规则前先用 rg 搜索现有权威层，避免重复正文。
- 不在仓库写入令牌、密钥、私人账号或活动存档。
- 完成阶段后检查无引用临时脚本；有追溯价值的归档，不直接散落在工作区根。

现在请先只做只读接手确认，然后向用户请求阶段 A 候选部署授权。
```

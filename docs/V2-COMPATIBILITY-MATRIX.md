# v2.x 行为兼容矩阵（阶段 A）

> 更新日期：2026-12-05  
> 当前基线：v2.4.1 补丁发布；v2.3.0、v2.2.0 停用保留
> 目标运行时：Skyrim SE 1.5.97；已知 Skyrim AE 1.6.317～1.6.1179
> 状态：SE 保留运行时证据；AE 单 DLL 已构建，AE 实机待验证

## 1. v1 行为必须保持

| 场景 | v1.1.0 | v2.0 契约 | 静态证据 |
|---|---|---|---|
| 186 条 active Cosplay 袜子记录 | `NoHeel` 适配 | 内置 `cos-caenarvon` profile 精确 FormKey 匹配 | 数据与资产检查 |
| 2 条 `Sailor_Garter` + 5 条 Bunny | v2.4.1 修复 | 当前 VFS winner 含脚部 `NoHeel`，进入 active profile | `test_cosplay_garter_bunny_support.py` |
| 101 条内置高跟 | `NoHeel=0.0` | `heelElevation=1.0` → `NoHeel=0.0` | 同上 |
| 8 条内置平底 | `NoHeel=1.0` | `heelElevation=0.0` → `NoHeel=1.0` | 同上 |
| 光脚穿受支持袜子 | `NoHeel=1.0` | 光脚使用 profile 的 `heelElevation=0.0` | `test_noheel_channel_preserves_barefoot_and_high_heel_endpoints` |
| 外部未注册鞋 | 不猜值 | 默认 `manual_required`：保留当前总体 morph，显示 profile 通道，用户调整后保存 | 代码契约与实机日志 |
| 玩家已注册外部鞋 | v1 `noheel` | 迁移为 `channels.NoHeel`，数值原样保留 | `test_v1_noheel_is_preserved_as_v2_channel` |
| 换鞋/换袜/读档 | 重新求值 | 保留事件、读档、新游戏和短任务合并 | 代码契约；运行时待验 |
| 10 条只占 `slot48` 的 Bodystocking | 旧选择器漏配 | `kCalves + kModMisc1` 双槽位匹配 | `test_bodystocking_slot_keys_and_slots_are_present` |

## 2. v2 新增能力

| 能力 | 契约 |
|---|---|
| 任意 morph 名 | profile `channels[].name`，不限定 `NoHeel` |
| 多通道 | 单 profile 可声明多个通道，并一次合并刷新模型 |
| profile 验证 | 只有 `verified` 且 SHA256 匹配的 profile 自动写入 |
| 外部选择器 | FormKey / EditorID / 资产键 / slots / channels / shoeRules |
| 共享碰撞门禁 | ambiguous / unsupported / high-risk 不进入自动写入 |
| 反向/分段映射 | `points[{heelElevation,value}]` 线性插值，范围内钳制 |
| 任意槽位 | selector `slots` 支持 kCalves、kBody 及命名 MOD 槽位 |
| 精确 profile 选择 | 精确 FormKey > EditorID > 资产键；同精度按优先级 |
| 首选 profile | 菜单可固定 profile；不匹配时自动回退并记录原因 |
| 鞋履解析 | 玩家校准 > FormKey > 资产指纹 > 关键词 > 显式保底 > 未解析 |
| 逐鞋多通道保存 | `overrides.json` schema v2 保存 `channels`、`heelElevation`、`profileId` |
| 迁移保护 | v1 读取时保留 `.v1.json`；写回改为 schema v2；`.bak` 原子保存 |
| 诊断 | 显示 profile、来源、置信度、脚部状态、通道前后值和未解析原因 |

## 3. 边界

| 项目 | v2.0 状态 |
|---|---|
| NPC/随从 | 阶段 B；未实现 |
| AE 1.6.x | 已构建 SE+AE 单 DLL；本地无 AE 可执行文件，不标记 AE ready |
| VR | 明确不支持 |
| 运行期实时解析任意 NIF | 不做 |
| 离线鞋履几何 | 只读结构检查；无 Feet/鞋壳时 unsupported，不猜高度 |
| 同 morph 多提供者 | 检测旧 AdeptivePantyhose DLL；不做任意第三方自动仲裁 |
| 存档写入 | 插件不自行创建/直接写 co-save，不改 ESP/ESL、NIF、TRI；SKEE Actor morph 的跨卸载残留需按 [卸载安全性](UNINSTALL-SAFETY.md) 实测 |
| Rayzar `ML_Stockings` | kFeet 一体式，缺少独立鞋高度输入，unsupported；不生产 profile |
| Rayzar `ML_HeelStockings` | Heel 同时影响袜形和鞋壳，high-risk 共享碰撞；不自动启用 |

## 4. 发布门禁

静态门禁：

- Release DLL x64 Windows GUI。
- PDB、版本资源、profile、schema、迁移工具和 SHA256 完整。
- 全部 Python 契约测试通过。
- `hfa-profile-tool check` 对内置 profile 通过。
- `build-profile-verification` 输出 schema 有效且内置 profile SHA256 匹配。
- TEST-A 覆盖 NoHeel、Heel、HighHeel、反向端点、UBE 双通道和 Rayzar fixture。

运行时门禁：

- 光脚、低跟、中跟、高跟四项视觉检查。
- 内置高跟/平底至少各一双。
- 外部未知鞋进入手动适配，显示 profile 通道且不猜平底/高跟；调整后保存覆盖。
- 学习当前鞋、逐通道预览、撤销、保存并关闭。
- 退出进程后读档恢复玩家覆盖。
- 换鞋、换袜、读档、新游戏。
- 无新增 crash log。

以上运行时项目在用户实机测试前保持未勾选。

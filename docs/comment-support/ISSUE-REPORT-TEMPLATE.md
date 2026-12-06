# Adjustable Pantyhose 问题报告模板

> 目标：让评论问题可以复现、定位和判断版本边界，避免反复问答。

## 中文模板

```text
### Adjustable Pantyhose 问题报告

- 插件版本：2.5.0 / 其他：
- 插件 DLL 路径：
- 游戏：Skyrim SE / AE
- 游戏精确版本：1.5.97 / 1.6.xxx / 其他：
- 使用的启动器：MO2 / Vortex / 其他：
- SKSE 版本：
- Address Library 文件名：
- RaceMenu / SKEE 版本：
- SKSE Menu Framework 版本：
- SKSE Menu Framework 日志状态：registered / not installed / API unavailable：
- 是否同时启用旧 AdeptivePantyhose：
- 是否同时启用 OAR-IED 补丁：
- 是否同时启用 Automatic Stocking Adaptation：
- 当前袜子名称和 FormKey：
- 当前鞋名称和 FormKey：
- 当前 profile / 匹配来源 / 脚部状态：
- 是否启用 Safe Uninstall：
- 是否启用用户 overrides.json：
- 启动日志中的 overrides 加载数量：

### 复现步骤

1.
2.
3.

### 期望结果


### 实际结果


### 日志

- CosAdaptivePantyhose.log：附件或完整内容
- skse64.log 中相关加载行：

### 截图或短视频


### 最近改动

- 更新了哪个模组：
- 是否重刷 BodySlide：
- 是否修改 ARMA/NIF/TRI：
```

## English template

```text
### Adjustable Pantyhose issue report

- Plugin version: 2.5.0 / other:
- Plugin DLL path:
- Game: Skyrim SE / AE
- Exact game version: 1.5.97 / 1.6.xxx / other:
- Launcher: MO2 / Vortex / other:
- SKSE version:
- Address Library filename:
- RaceMenu / SKEE version:
- SKSE Menu Framework version:
- SKSE Menu Framework log state: registered / not installed / API unavailable:
- Legacy AdeptivePantyhose enabled: yes / no
- OAR-IED compatibility patch enabled: yes / no
- Automatic Stocking Adaptation enabled: yes / no
- Current stocking name and FormKey:
- Current shoe name and FormKey:
- Current profile / match source / foot state:
- Safe Uninstall active: yes / no
- User overrides.json active: yes / no
- Overrides loaded count:

### Reproduction steps

1.
2.
3.

### Expected result


### Actual result


### Logs

- CosAdaptivePantyhose.log: attached or pasted in full
- Relevant skse64.log load lines:

### Screenshot or short video


### Recent changes

- Mod updated:
- BodySlide rebuilt:
- ARMA/NIF/TRI modified:
```

## 收集注意事项

- 不要只写“最新版游戏”或“最新版 SKSE”；必须写精确版本。
- 不要只发 `CosAdaptivePantyhose.log` 的单行；至少保留启动、DataLoaded、
  SKEE、EquipEvent、profile 和 `[Apply]` 上下文。
- `skse64.log` 很大时可作为文件上传，但不要把整份日志直接粘贴成评论正文。
- 外观问题需要截图或短视频；若可能，同时说明当前动画、鞋袜更换顺序和是否使用了
  其他 morph/身形提供者。
- 不要提交账号、Cookie、令牌、私密路径或无关个人文件。

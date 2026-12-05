#include "pch.h"

#include "Menu.h"

#include "CosAdaptive.h"

#include <SKSEMenuFramework.h>

namespace {

using CosAdaptive::Manager;
using CosAdaptive::SettingId;
using CosAdaptive::ShoeRow;
using CosAdaptive::Snapshot;
using CosAdaptive::UnknownShoeStrategy;

bool g_registered = false;
SKSEMenuFramework::Model::Event* g_menuEvent = nullptr;

auto LowerCopy(std::string_view a_value) -> std::string
{
    std::string result{a_value};
    std::ranges::transform(result, result.begin(), [](unsigned char a_char) {
        return static_cast<char>(std::tolower(a_char));
    });
    return result;
}

auto FormatFloat(float a_value) -> std::string
{
    return std::format("{:.3f}", a_value);
}

auto ChannelDisplayName(std::string_view a_name) -> std::string
{
    if (LowerCopy(a_name) == "noheel") {
        return "丝袜角度（NoHeel）";
    }
    return std::string{a_name};
}

auto FootStateDisplay(float a_value) -> const char*
{
    if (a_value <= 0.125F) {
        return "光脚/平底";
    }
    if (a_value <= 0.375F) {
        return "低跟";
    }
    if (a_value <= 0.750F) {
        return "中跟";
    }
    if (a_value <= 1.125F) {
        return "高跟";
    }
    return "自定义/保底状态";
}

auto StrategyDisplay(UnknownShoeStrategy a_strategy) -> const char*
{
    switch (a_strategy) {
        case UnknownShoeStrategy::kManualRequired:
            return "未知鞋仅允许手动校准";
        case UnknownShoeStrategy::kTreatAsFlat:
            return "显式保底：按平底";
        case UnknownShoeStrategy::kTreatAsHigh:
            return "显式保底：按高跟";
        case UnknownShoeStrategy::kPreserveLast:
            return "显式保底：保留上次状态";
        default:
            return "未知鞋不写入 morph";
    }
}

void CloseMainWindow()
{
    if (auto* window = SKSEMenuFramework::GetMainWindow(); window != nullptr) {
        window->IsOpen.store(false);
    }
}

auto SourceMatches(const ShoeRow& a_row, int a_sourceFilter) -> bool
{
    switch (a_sourceFilter) {
        case 1:
            return a_row.source.starts_with("内置");
        case 2:
            return a_row.source.starts_with("玩家");
        case 3:
            return a_row.source.starts_with("外部");
        default:
            return true;
    }
}

void DrawStatusHeader(const Snapshot& a_snapshot)
{
    ImGuiMCP::Text("当前袜子：%s", a_snapshot.stockingName.empty() ? "<无>" : a_snapshot.stockingName.c_str());
    ImGuiMCP::Text("当前鞋子：%s",
                   a_snapshot.shoeKey.empty()
                       ? "光脚（未穿鞋）"
                       : (a_snapshot.shoeName.empty() ? "<未命名鞋>" : a_snapshot.shoeName.c_str()));
    ImGuiMCP::Text("适配档案：%s",
                   a_snapshot.profileName.empty()
                       ? "<未匹配>"
                       : std::format("{} ({})", a_snapshot.profileName, a_snapshot.profileId).c_str());
    if (!a_snapshot.profileId.empty()) {
        const auto verified = a_snapshot.profileVerified;
        ImGuiMCP::TextColored(
            verified ? ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F)
                     : ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
            "档案验证：%s",
            a_snapshot.profileVerificationStatus.c_str());
        for (const auto& reason : a_snapshot.profileVerificationReasons) {
            ImGuiMCP::TextDisabled("验证原因：%s", reason.c_str());
        }
    }
    ImGuiMCP::Text("匹配来源：%s", a_snapshot.source.empty() ? "<无>" : a_snapshot.source.c_str());
    ImGuiMCP::Text("脚部状态：%.3f（%s） 置信度：%.2f",
                   a_snapshot.heelElevation,
                   FootStateDisplay(a_snapshot.heelElevation),
                   a_snapshot.confidence);
    if (!a_snapshot.channels.empty()) {
        for (const auto& channel : a_snapshot.channels) {
            ImGuiMCP::Text("%s = %.3f", ChannelDisplayName(channel.name).c_str(), channel.value);
        }
    } else {
        ImGuiMCP::TextDisabled("当前没有托管的 morph 通道");
    }

    if (a_snapshot.legacyConflict) {
        ImGuiMCP::PushStyleColor(
            ImGuiMCP::ImGuiCol_Text,
            ImGuiMCP::ImVec4(1.0F, 0.35F, 0.25F, 1.0F));
        ImGuiMCP::Text("检测到已知 morph 提供者 %s：自动匹配已暂停",
                       a_snapshot.conflictProvider.c_str());
        ImGuiMCP::PopStyleColor();
    } else if (!a_snapshot.skeeAvailable) {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F), "SKEE BodyMorph 不可用");
    } else {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F), "SKEE BodyMorph 就绪");
    }

    if (a_snapshot.previewActive) {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(0.35F, 0.80F, 1.0F, 1.0F), "当前值来自未保存预览");
    }
    if (a_snapshot.currentPathChanged) {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F), "鞋模型路径与登记时不同，请复核");
    }
    ImGuiMCP::TextUnformatted(a_snapshot.status.c_str());
    if (!a_snapshot.reason.empty()) {
        ImGuiMCP::TextDisabled("解析原因：%s", a_snapshot.reason.c_str());
    }
}

void DrawShoeManagement()
{
    auto& manager = Manager::GetSingleton();
    const auto snapshot = manager.GetSnapshot();
    if (!snapshot.dataLoaded) {
        ImGuiMCP::Text("插件尚未完成数据加载");
        return;
    }

    DrawStatusHeader(snapshot);
    ImGuiMCP::SeparatorText("morph 调整");
    ImGuiMCP::Text("脚部状态（自动识别）：%.3f（%s）",
                   snapshot.heelElevation,
                   FootStateDisplay(snapshot.heelElevation));
    ImGuiMCP::TextDisabled(
        "该值是鞋履匹配结果，不是独立滑块；手动微调请使用下方 morph 通道。");
    const bool canAdjust =
        snapshot.dataValid &&
        !snapshot.legacyConflict &&
        snapshot.stockingApplicable &&
        snapshot.profileVerified &&
        !snapshot.shoeKey.empty();
    ImGuiMCP::BeginDisabled(!canAdjust);

    std::vector<CosAdaptive::MorphValue> editChannels = snapshot.channels;
    if (editChannels.empty()) {
        ImGuiMCP::TextDisabled("当前 profile 没有已验证的 morph 通道");
    }
    for (const auto& channel : editChannels) {
        const auto displayName = ChannelDisplayName(channel.name);
        ImGuiMCP::Spacing();
        ImGuiMCP::TextUnformatted(displayName.c_str());
        const auto label = std::format("##morph-{}", channel.name);
        float value = channel.value;
        ImGuiMCP::SetNextItemWidth(std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
        if (ImGuiMCP::SliderFloat(label.c_str(), &value, channel.min, channel.max, "%.3f")) {
            manager.PreviewChannel(channel.name, value);
        }
        ImGuiMCP::TextDisabled("范围 %.3f → %.3f；当前 %.3f", channel.min, channel.max, value);
    }
    ImGuiMCP::Spacing();
    ImGuiMCP::BeginDisabled(!snapshot.previewActive);
    if (ImGuiMCP::SmallButton("撤销未保存调整##cancel-angle")) {
        manager.CancelPreview();
    }
    ImGuiMCP::EndDisabled();
    ImGuiMCP::EndDisabled();

    ImGuiMCP::Spacing();
    ImGuiMCP::BeginDisabled(snapshot.shoeKey.empty() || !snapshot.dataValid ||
                            snapshot.legacyConflict || !snapshot.profileVerified);
    if (ImGuiMCP::Button("学习 / 校准当前鞋")) {
        manager.RegisterCurrent();
    }
    ImGuiMCP::EndDisabled();
    ImGuiMCP::SameLine();
    ImGuiMCP::BeginDisabled(!snapshot.previewActive || snapshot.shoeKey.empty() ||
                            !snapshot.dataValid || snapshot.legacyConflict ||
                            !snapshot.profileVerified);
    if (ImGuiMCP::Button("保存并关闭")) {
        manager.SaveCurrent();
        CloseMainWindow();
    }
    ImGuiMCP::EndDisabled();

    ImGuiMCP::SeparatorText("当前鞋数据");
    const auto currentRow = std::ranges::find_if(snapshot.rows, [](const auto& a_row) {
        return a_row.current;
    });
    if (snapshot.shoeKey.empty()) {
        ImGuiMCP::TextDisabled("当前为光脚状态，已自动使用光脚丝袜角度。");
    } else if (currentRow == snapshot.rows.end()) {
        ImGuiMCP::TextDisabled("当前鞋尚未注册；先用上方按钮创建自定义适配。");
    } else if (!currentRow->hasOverride) {
        ImGuiMCP::TextDisabled("当前鞋正在使用内置数据，无需恢复。");
    } else {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
                              "这会立即删除当前鞋的玩家设置。");
        const auto action = currentRow->builtIn ? "恢复当前鞋内置值" : "删除当前鞋外部注册";
        ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button, ImGuiMCP::ImVec4(0.45F, 0.14F, 0.12F, 1.0F));
        if (ImGuiMCP::Button(action)) {
            manager.RestoreOverride(currentRow->key);
        }
        ImGuiMCP::PopStyleColor();
    }

    ImGuiMCP::TextDisabled("直接关闭菜单会撤销尚未保存的调整。");
    ImGuiMCP::Separator();

    static char search[128]{};
    static int sourceFilter = 0;
    static bool currentFirst = true;

    ImGuiMCP::InputText("搜索名称 / FormKey##shoe-search", search, sizeof(search));
    if (ImGuiMCP::Button("全部")) {
        sourceFilter = 0;
    }
    ImGuiMCP::SameLine();
    if (ImGuiMCP::Button("内置")) {
        sourceFilter = 1;
    }
    ImGuiMCP::SameLine();
    if (ImGuiMCP::Button("玩家覆盖")) {
        sourceFilter = 2;
    }
    ImGuiMCP::SameLine();
    if (ImGuiMCP::Button("外部注册")) {
        sourceFilter = 3;
    }
    ImGuiMCP::SameLine();
    if (ImGuiMCP::Button(currentFirst ? "排序：当前鞋优先" : "排序：名称")) {
        currentFirst = !currentFirst;
    }

    auto rows = snapshot.rows;
    const auto query = LowerCopy(search);
    if (!query.empty()) {
        std::erase_if(rows, [&](const auto& row) {
            return !LowerCopy(row.name).contains(query) && !LowerCopy(row.key).contains(query);
        });
    }
    std::erase_if(rows, [&](const auto& row) { return !SourceMatches(row, sourceFilter); });
    if (currentFirst) {
        std::ranges::stable_sort(rows, [](const auto& a_lhs, const auto& a_rhs) {
            return a_lhs.current > a_rhs.current;
        });
    }

    constexpr auto tableFlags =
        ImGuiMCP::ImGuiTableFlags_Resizable |
        ImGuiMCP::ImGuiTableFlags_Reorderable |
        ImGuiMCP::ImGuiTableFlags_Hideable |
        ImGuiMCP::ImGuiTableFlags_RowBg |
        ImGuiMCP::ImGuiTableFlags_BordersOuter |
        ImGuiMCP::ImGuiTableFlags_BordersV |
        ImGuiMCP::ImGuiTableFlags_ScrollX |
        ImGuiMCP::ImGuiTableFlags_ScrollY |
        ImGuiMCP::ImGuiTableFlags_SizingFixedFit;

    if (ImGuiMCP::BeginTable("cos-shoes", 10, tableFlags, ImGuiMCP::ImVec2(0.0F, 320.0F))) {
        ImGuiMCP::TableSetupColumn("当前");
        ImGuiMCP::TableSetupColumn("启用");
        ImGuiMCP::TableSetupColumn("鞋名");
        ImGuiMCP::TableSetupColumn("FormKey");
        ImGuiMCP::TableSetupColumn("来源");
        ImGuiMCP::TableSetupColumn("丝袜角度");
        ImGuiMCP::TableSetupColumn("脚部状态");
        ImGuiMCP::TableSetupColumn("置信度");
        ImGuiMCP::TableSetupColumn("资源");
        ImGuiMCP::TableSetupColumn("数据操作");
        ImGuiMCP::TableHeadersRow();

        for (const auto& row : rows) {
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableSetColumnIndex(0);
            if (row.current) {
                ImGuiMCP::TextColored(ImGuiMCP::ImVec4(0.35F, 0.90F, 0.45F, 1.0F), "当前");
            } else {
                ImGuiMCP::TextUnformatted("");
            }
            ImGuiMCP::TableSetColumnIndex(1);
            ImGuiMCP::TextUnformatted(row.enabled ? "是" : "否");
            ImGuiMCP::TableSetColumnIndex(2);
            ImGuiMCP::TextUnformatted(row.name.c_str());
            ImGuiMCP::TableSetColumnIndex(3);
            ImGuiMCP::TextUnformatted(row.key.c_str());
            ImGuiMCP::TableSetColumnIndex(4);
            ImGuiMCP::TextUnformatted(row.source.c_str());
            ImGuiMCP::TableSetColumnIndex(5);
            ImGuiMCP::TextUnformatted(row.hasNoheel ? FormatFloat(row.noheel).c_str() : "<未设置>");
            ImGuiMCP::TableSetColumnIndex(6);
            ImGuiMCP::TextUnformatted(FormatFloat(row.heelElevation).c_str());
            ImGuiMCP::TableSetColumnIndex(7);
            ImGuiMCP::TextUnformatted(FormatFloat(row.confidence).c_str());
            ImGuiMCP::TableSetColumnIndex(8);
            ImGuiMCP::TextUnformatted(row.pathChanged ? "路径已变化" : "正常");
            ImGuiMCP::TableSetColumnIndex(9);
            if (row.hasOverride) {
                const auto action = row.builtIn
                                        ? std::format("恢复默认##restore:{}", row.key)
                                        : std::format("删除注册##delete:{}", row.key);
                if (ImGuiMCP::SmallButton(action.c_str())) {
                    manager.RestoreOverride(row.key);
                }
            } else {
                ImGuiMCP::TextDisabled("—");
            }
        }
        ImGuiMCP::EndTable();
    }
}

void DrawStatusAndLog()
{
    auto& manager = Manager::GetSingleton();
    const auto snapshot = manager.GetSnapshot();
    const auto settings = manager.GetSettings();
    const auto configDirectory = manager.ConfigDirectory().string();

    ImGuiMCP::Text("DLL 版本：%s", CosAdaptive::kPluginVersion.data());
    ImGuiMCP::Text("配置目录：%s", configDirectory.c_str());
    ImGuiMCP::Text("持久化通道账本：%zu 个", snapshot.appliedChannelLedgerCount);
    if (!snapshot.sharedMorphWarnings.empty()) {
        ImGuiMCP::PushStyleColor(
            ImGuiMCP::ImGuiCol_Text,
            ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F));
        for (const auto& warning : snapshot.sharedMorphWarnings) {
            ImGuiMCP::Text("鞋袜共享 morph：%s", warning.c_str());
        }
        ImGuiMCP::PopStyleColor();
    }
    ImGuiMCP::Text("SKSE Menu Framework：%s", SKSEMenuFramework::IsInstalled() ? "已安装" : "未安装");
    ImGuiMCP::Text("菜单框架 API：%u", SKSEMenuFramework::GetMenuFrameworkAPIVersion());
    ImGuiMCP::Text("SKEE BodyMorph：%s", snapshot.skeeAvailable ? "可用" : "不可用");
    ImGuiMCP::Text("baseline：%s", snapshot.dataValid ? "有效" : "无效");
    ImGuiMCP::Text("已知 morph 提供者冲突：%s",
                   snapshot.legacyConflict
                       ? snapshot.conflictProvider.c_str()
                       : "否");
    ImGuiMCP::Text("玩家覆盖：%s", settings.userOverrides ? "启用" : "停用");
    ImGuiMCP::Text("内置数据：%s", settings.builtInData ? "启用" : "停用");
    ImGuiMCP::Text("安全卸载模式：%s", settings.safeUninstallMode ? "已暂停自动写入" : "未启用");
    ImGuiMCP::Text("当前 profile：%s",
                   snapshot.profileId.empty() ? "<未匹配>" : snapshot.profileId.c_str());
    ImGuiMCP::Text("profile 验证：%s",
                   snapshot.profileVerificationStatus.c_str());
    ImGuiMCP::Text("脚部状态 / 置信度：%.3f / %.2f",
                   snapshot.heelElevation,
                   snapshot.confidence);
    ImGuiMCP::Text("解析来源：%s（%s）",
                   snapshot.source.c_str(),
                   snapshot.sourceDetail.c_str());
    ImGuiMCP::Text("未知鞋策略：%s", StrategyDisplay(settings.unknownShoeStrategy));
    for (const auto& channel : snapshot.channels) {
        ImGuiMCP::Text("托管通道：%s = %.3f [%.3f, %.3f]",
                       ChannelDisplayName(channel.name).c_str(),
                       channel.value,
                       channel.min,
                       channel.max);
    }
    ImGuiMCP::Separator();
    ImGuiMCP::Text("最近操作");
    if (ImGuiMCP::BeginChild("cos-activity", ImGuiMCP::ImVec2(0.0F, 360.0F), 0, ImGuiMCP::ImGuiWindowFlags_HorizontalScrollbar)) {
        for (const auto& line : snapshot.activity) {
            ImGuiMCP::TextUnformatted(line.c_str());
        }
        ImGuiMCP::EndChild();
    }
}

void DrawProfiles()
{
    auto& manager = Manager::GetSingleton();
    const auto snapshot = manager.GetSnapshot();
    const auto settings = manager.GetSettings();

    ImGuiMCP::Text("当前自动匹配：%s",
                   snapshot.profileId.empty() ? "<未匹配>" : snapshot.profileId.c_str());
    ImGuiMCP::Text("首选档案：%s",
                   settings.preferredProfile.empty()
                       ? "自动（按精确度与优先级）"
                       : settings.preferredProfile.c_str());
    ImGuiMCP::TextDisabled(
        "优先级链：玩家校准 > FormKey > 资产指纹 > 关键词 > 显式保底 > 未解析不写入。");

    std::vector<std::string> profileIds{std::string{}};
    std::vector<std::string> profileLabels{"自动选择（推荐）"};
    for (const auto& profile : snapshot.profiles) {
        const auto label = std::format("{} [{}] p={} · {}",
                                       profile.name,
                                       profile.id,
                                       profile.priority,
                                       profile.verificationStatus);
        profileLabels.emplace_back(label);
        profileIds.emplace_back(profile.id);
    }

    auto selected = std::ranges::find(profileIds, settings.preferredProfile);
    int selectedIndex = selected == profileIds.end()
                            ? 0
                            : static_cast<int>(std::distance(profileIds.begin(), selected));
    std::vector<const char*> labels;
    labels.reserve(profileLabels.size());
    for (const auto& label : profileLabels) {
        labels.emplace_back(label.c_str());
    }
    ImGuiMCP::TextUnformatted("首选适配档案（自动匹配方式）");
    ImGuiMCP::SetNextItemWidth(std::max(180.0F, ImGuiMCP::GetContentRegionAvail().x - 8.0F));
    if (ImGuiMCP::Combo("##preferred-profile",
                        &selectedIndex,
                        labels.data(),
                        static_cast<int>(labels.size()))) {
        manager.SetPreferredProfile(profileIds[static_cast<std::size_t>(selectedIndex)]);
    }
    ImGuiMCP::Spacing();
    if (ImGuiMCP::Button("重新载入档案##reload-profiles")) {
        manager.ReloadProfiles();
    }

    ImGuiMCP::SeparatorText("已载入 profile");
    if (ImGuiMCP::BeginTable("hfa-profiles", 7,
                             ImGuiMCP::ImGuiTableFlags_Borders |
                                 ImGuiMCP::ImGuiTableFlags_RowBg |
                                 ImGuiMCP::ImGuiTableFlags_ScrollY,
                             ImGuiMCP::ImVec2(0.0F, 300.0F))) {
        ImGuiMCP::TableSetupColumn("档案 ID");
        ImGuiMCP::TableSetupColumn("名称");
        ImGuiMCP::TableSetupColumn("优先级");
        ImGuiMCP::TableSetupColumn("启用");
        ImGuiMCP::TableSetupColumn("匹配当前");
        ImGuiMCP::TableSetupColumn("验证");
        ImGuiMCP::TableSetupColumn("通道数");
        ImGuiMCP::TableHeadersRow();
        for (const auto& profile : snapshot.profiles) {
            ImGuiMCP::TableNextRow();
            ImGuiMCP::TableSetColumnIndex(0);
            ImGuiMCP::TextUnformatted(profile.id.c_str());
            ImGuiMCP::TableSetColumnIndex(1);
            ImGuiMCP::TextUnformatted(profile.name.c_str());
            ImGuiMCP::TableSetColumnIndex(2);
            ImGuiMCP::Text("%d", profile.priority);
            ImGuiMCP::TableSetColumnIndex(3);
            ImGuiMCP::TextUnformatted(profile.enabled ? "是" : "否");
            ImGuiMCP::TableSetColumnIndex(4);
            if (profile.matchesCurrent) {
                ImGuiMCP::TextColored(ImGuiMCP::ImVec4(0.35F, 0.90F, 0.45F, 1.0F), "是");
            } else {
                ImGuiMCP::TextDisabled("否");
            }
            ImGuiMCP::TableSetColumnIndex(5);
            if (profile.verified) {
                ImGuiMCP::TextColored(ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F),
                                     "verified");
            } else {
                ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.0F, 0.70F, 0.20F, 1.0F),
                                     "%s",
                                     profile.verificationStatus.c_str());
            }
            ImGuiMCP::TableSetColumnIndex(6);
            ImGuiMCP::Text("%zu", profile.channelCount);
        }
        ImGuiMCP::EndTable();
    }
    ImGuiMCP::TextDisabled(
        "只有经过 profile-verification.json 验证且 SHA256 匹配的档案会自动写入；"
        "其他档案仅用于诊断。");
}

void DrawSettings()
{
    auto& manager = Manager::GetSingleton();
    auto settings = manager.GetSettings();

    bool realtime = settings.realTimePreview;
    if (ImGuiMCP::Checkbox("菜单内实时预览", &realtime)) {
        manager.SetSetting(SettingId::kRealTimePreview, realtime);
    }
    bool overrides = settings.userOverrides;
    if (ImGuiMCP::Checkbox("启用玩家覆盖", &overrides)) {
        manager.SetSetting(SettingId::kUserOverrides, overrides);
    }
    bool builtin = settings.builtInData;
    if (ImGuiMCP::Checkbox("启用内置数据", &builtin)) {
        manager.SetSetting(SettingId::kBuiltInData, builtin);
    }
    bool debug = settings.debugLogging;
    if (ImGuiMCP::Checkbox("调试日志", &debug)) {
        manager.SetSetting(SettingId::kDebugLogging, debug);
    }

    static constexpr const char* kStrategies[]{
        "未知鞋不写入（推荐）",
        "未知鞋仅允许手动校准",
        "显式保底：按平底",
        "显式保底：按高跟",
        "显式保底：保留上次状态",
    };
    int strategy = static_cast<int>(settings.unknownShoeStrategy);
    ImGuiMCP::SetNextItemWidth(320.0F);
    if (ImGuiMCP::Combo("未知鞋策略##unknown-shoe-strategy",
                        &strategy,
                        kStrategies,
                        static_cast<int>(std::size(kStrategies)))) {
        manager.SetUnknownShoeStrategy(static_cast<UnknownShoeStrategy>(strategy));
    }

    ImGuiMCP::SeparatorText("安全卸载");
    if (settings.safeUninstallMode) {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(0.40F, 0.90F, 0.50F, 1.0F),
                              "自动 morph 写入已暂停。");
        ImGuiMCP::TextDisabled(
            "确认外观恢复后，请另存新档并退出游戏，再在 MO2 禁用或删除本 Mod。");
        if (ImGuiMCP::Button("恢复自动适配##resume-auto-adaptation")) {
            manager.ResumeAutomaticAdaptation();
        }
    } else {
        ImGuiMCP::TextColored(ImGuiMCP::ImVec4(1.0F, 0.72F, 0.30F, 1.0F),
                              "会清除本插件的全部已知 morph 通道并立即停止自动写入。");
        ImGuiMCP::TextDisabled(
            "不会删除 overrides.json，也不会自动保存游戏；执行后仍可点“恢复自动适配”。");
        ImGuiMCP::PushStyleColor(ImGuiMCP::ImGuiCol_Button,
                                 ImGuiMCP::ImVec4(0.48F, 0.15F, 0.12F, 1.0F));
        if (ImGuiMCP::Button("一键安全卸载（清理并暂停写入）##safe-uninstall")) {
            manager.SafeUninstall();
        }
        ImGuiMCP::PopStyleColor();
    }

    ImGuiMCP::Separator();
    ImGuiMCP::TextUnformatted("配置目录");
    ImGuiMCP::TextUnformatted(manager.ConfigDirectory().string().c_str());
    if (ImGuiMCP::Button("打开配置目录")) {
        manager.OpenConfigDirectory();
    }
    ImGuiMCP::TextUnformatted("overrides.json 保存在 MO2 Overwrite 时，重装模组前请保留该文件或 Overwrite。");
}

void __stdcall RenderShoeManagement()
{
    DrawShoeManagement();
}

void __stdcall RenderStatusAndLog()
{
    DrawStatusAndLog();
}

void __stdcall RenderProfiles()
{
    DrawProfiles();
}

void __stdcall RenderSettings()
{
    DrawSettings();
}

void __stdcall OnMenuEvent(SKSEMenuFramework::Model::EventType a_eventType)
{
    auto& manager = Manager::GetSingleton();
    if (a_eventType == SKSEMenuFramework::Model::EventType::kOpenMenu) {
        manager.RequestApply("菜单打开");
        return;
    }

    if (a_eventType == SKSEMenuFramework::Model::EventType::kCloseMenu) {
        manager.CancelPreview();
    }
}

}  // namespace

namespace CosAdaptive::Menu {

auto Register() -> bool
{
    if (g_registered) {
        return true;
    }
    if (!SKSEMenuFramework::IsInstalled()) {
        logger::warn("SKSE Menu Framework is not installed; automatic matching remains available");
        return false;
    }

    const auto apiVersion = SKSEMenuFramework::GetMenuFrameworkAPIVersion();
    if (apiVersion == 0) {
        logger::warn("SKSE Menu Framework API is unavailable; menu registration skipped");
        return false;
    }

    SKSEMenuFramework::SetSection("Cos 专属自适应丝袜");
    SKSEMenuFramework::AddSectionItem("鞋子管理", RenderShoeManagement);
    SKSEMenuFramework::AddSectionItem("适配档案", RenderProfiles);
    SKSEMenuFramework::AddSectionItem("状态与日志", RenderStatusAndLog);
    SKSEMenuFramework::AddSectionItem("设置", RenderSettings);
    g_menuEvent = SKSEMenuFramework::AddEvent(OnMenuEvent, 0.0F);
    g_registered = true;
    logger::info("SKSE Menu Framework registered (API {})", apiVersion);
    return true;
}

auto IsRegistered() -> bool
{
    return g_registered;
}

}  // namespace CosAdaptive::Menu

// ============================================================================
// 袜鞋整合调整页面：界面设计代码
//
// 说明：
// - 本文件只描述界面结构和交互顺序，不参与当前插件编译。
// - 代码复用 Menu.cpp 中现有的 ImGuiMCP、ActionFlow、DrawCompactButton、
//   DrawLabeledSlider 和本地化 L(...) 接口。
// - 运行时接入时，把 Actions 中的回调连接到 Manager 与 Clipping::Runtime。
// ============================================================================

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace CosAdaptive::UiDesign {

// 一个高度 Morph 滑块的数据。实际接入时直接由 Snapshot::channels 填充。
struct HeightChannel
{
    std::string name;
    std::string label;
    float value{};
    float minimum{ -10.0F };
    float maximum{ 10.0F };
};

// 页面只保存“草稿状态”，不保存游戏对象，也不直接写文件。
struct UnifiedAdjustmentState
{
    std::vector<HeightChannel> heights;
    bool heightDirty{};
    bool maskDirty{};
    bool saveBusy{};

    // 识别助手：橙色结果只用于显示，除非玩家点击“一键采用”。
    int hintState{};
    bool showHint{ true };

    // 手动笔刷：0 = 红色隐藏，1 = 绿色恢复。
    int brushMode{};
    float brushPixels{ 24.0F };

    // 显示选项默认折叠。
    bool showHidden{ true };
    bool showStockingOutline{ true };
    bool showShoeOutline{ true };
    bool showShoeSurface{ true };
    bool shoeWireframe{};
    float shoeAlpha{ 0.24F };
};

// 界面只调用这些动作；具体实现留在 Manager / Runtime，避免 UI 直接操作游戏对象。
struct UnifiedAdjustmentActions
{
    // 高度滑块每发生一次数值变化就调用，不等松开。
    std::function<void(std::size_t, float)> previewHeight;

    // 保存高度和手动遮罩；实现方成功后不得关闭当前页面。
    std::function<void()> saveAndStay;

    // 撤销最后一次手动操作，或最后一次高度拖动。
    std::function<void()> undo;

    // 放弃未保存草稿并恢复进入页面前的状态。
    std::function<void()> discardDraft;

    // 独立返回入口；不能与“保存并应用”绑定。
    std::function<void()> returnToEquipment;

    // 显式计算提示；结果只进入橙色建议层。
    std::function<void()> calculateHints;

    // 把当前 Shape 的橙色建议复制成红色手动草稿，不保存。
    std::function<void()> adoptHints;

    // 绘制当前 g_painter 会话中的实时 3D 网格。
    std::function<void()> drawCanvas;
};

// 带标签滑块：标签和值单独占一行，避免中文标签被满宽 SliderFloat 裁切。
inline bool DrawDesignLabeledSlider(
    const char* a_hiddenId,
    const std::string& a_label,
    float* a_value,
    const float a_minimum,
    const float a_maximum,
    const char* a_format)
{
    const auto tableId = std::string{ a_hiddenId } + "-label";
    const auto flags =
        ImGuiMCP::ImGuiTableFlags_SizingStretchProp |
        ImGuiMCP::ImGuiTableFlags_NoSavedSettings;
    if (ImGuiMCP::BeginTable(tableId.c_str(), 2, flags)) {
        ImGuiMCP::TableSetupColumn(
            "##label",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            1.0F);
        ImGuiMCP::TableSetupColumn(
            "##value",
            ImGuiMCP::ImGuiTableColumnFlags_WidthFixed,
            112.0F);
        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableSetColumnIndex(0);
        ImGuiMCP::TextWrapped("%s", a_label.c_str());
        ImGuiMCP::TableSetColumnIndex(1);
        ImGuiMCP::Text(a_format, static_cast<double>(*a_value));
        ImGuiMCP::EndTable();
    }

    ImGuiMCP::SetNextItemWidth(
        std::max(120.0F, ImGuiMCP::GetContentRegionAvail().x));
    return ImGuiMCP::SliderFloat(
        a_hiddenId,
        a_value,
        a_minimum,
        a_maximum,
        a_format);
}

// 顶部操作栏：保存是主操作，危险操作与返回保持独立。
inline void DrawTopActionBar(
    UnifiedAdjustmentState& a_state,
    UnifiedAdjustmentActions& a_actions)
{
    ActionFlow actions;

    // 保存：只提交并应用，不关闭页面，也不执行“返回装备页”。
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        ImGuiMCP::ImVec4(0.14F, 0.39F, 0.64F, 1.0F));
    if (DrawCompactButton(
            actions,
            L("保存并应用（不退出）"),
            L("同时保存高度和手动遮罩；成功后继续停留在此页面"),
            !a_state.saveBusy)) {
        a_actions.saveAndStay();
    }
    ImGuiMCP::PopStyleColor();

    // 撤销：高度拖动和笔刷绘制都进入同一个撤销历史。
    if (DrawCompactButton(
            actions,
            L("撤销"),
            L("撤销上一次高度调整或完整笔刷笔画"),
            !a_state.saveBusy)) {
        a_actions.undo();
    }

    // 放弃：只清空未保存草稿，不改变已保存配置。
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        ImGuiMCP::ImVec4(0.47F, 0.16F, 0.12F, 1.0F));
    if (DrawCompactButton(
            actions,
            L("放弃未保存修改"),
            L("恢复到进入本页面的已保存状态"),
            !a_state.saveBusy)) {
        a_actions.discardDraft();
    }
    ImGuiMCP::PopStyleColor();

    // 返回与保存分离，方便玩家根据需求单独决定是否退出。
    if (DrawCompactButton(
            actions,
            L("返回装备页"),
            L("返回装备页；如仍有草稿，应先保存或放弃"),
            !a_state.saveBusy)) {
        a_actions.returnToEquipment();
    }
}

// 高度滑块区：这里直接实现“拖动中就预览”，不再等待滑块松开。
inline void DrawLiveHeightSection(
    UnifiedAdjustmentState& a_state,
    UnifiedAdjustmentActions& a_actions)
{
    ImGuiMCP::SeparatorText(L("高度与脚型（实时）"));
    TextDisabledWrapped(
        "%s",
        L("拖动时立即更新角色；保存前不会写入配置"));

    for (std::size_t index = 0;
         index < a_state.heights.size();
         ++index) {
        auto& channel = a_state.heights[index];
        const auto sliderId =
            std::format("##unified-height-{}", channel.name);

        // 关键区别：只要本帧 changed 为 true，就立刻发送预览，
        // 不使用 IsItemDeactivatedAfterEdit() 才更新。
        if (DrawDesignLabeledSlider(
                sliderId.c_str(),
                channel.label,
                &channel.value,
                channel.minimum,
                channel.maximum,
                "%.3f")) {
            a_state.heightDirty = true;
            a_actions.previewHeight(index, channel.value);
        }

        // 范围文字放在滑块下方，避免占据标签右侧空间。
        TextDisabledWrapped(
            L("范围 %.3f – %.3f；当前 %.3f"),
            channel.minimum,
            channel.maximum,
            channel.value);
    }
}

// 识别助手：自动识别从“后台自动执行”降级为明确的第二步按钮。
inline void DrawHintAssistant(
    UnifiedAdjustmentState& a_state,
    UnifiedAdjustmentActions& a_actions)
{
    ImGuiMCP::SeparatorText(L("识别助手（可选）"));
    ActionFlow actions;

    // 第一步：只计算橙色建议，不隐藏三角形。
    if (DrawCompactButton(
            actions,
            L("计算穿模提示"),
            L("只读计算；结果仅显示为橙色，不会写盘"),
            !a_state.saveBusy)) {
        a_actions.calculateHints();
    }

    // 第二步：把建议转为红色手动草稿，仍然不会保存。
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        ImGuiMCP::ImVec4(0.52F, 0.31F, 0.08F, 1.0F));
    if (DrawCompactButton(
            actions,
            L("一键采用提示"),
            L("只复制当前 Shape 的橙色建议；不覆盖绿色恢复遮罩"),
            a_state.hintState == 2 && !a_state.saveBusy)) {
        a_state.maskDirty = true;
        a_actions.adoptHints();
    }
    ImGuiMCP::PopStyleColor();

    // 关闭显示不影响已经计算的结果，只切换橙色层的可见性。
    ImGuiMCP::Checkbox(
        L("显示自动提示##show-hints").c_str(),
        &a_state.showHint);
}

// 手动笔刷区：红色隐藏和绿色恢复必须一眼可分。
inline void DrawManualBrushSection(
    UnifiedAdjustmentState& a_state)
{
    ImGuiMCP::SeparatorText(L("手动笔刷"));
    ActionFlow actions;

    // 红色：隐藏笔刷；选中时使用高饱和度红色底。
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        a_state.brushMode == 0
            ? ImGuiMCP::ImVec4(0.59F, 0.15F, 0.12F, 1.0F)
            : ImGuiMCP::ImVec4(0.27F, 0.27F, 0.27F, 1.0F));
    if (DrawCompactButton(
            actions,
            L("红色：隐藏网格"),
            L("将笔刷经过的三角形加入手动隐藏草稿"),
            !a_state.saveBusy)) {
        a_state.brushMode = 0;
    }
    ImGuiMCP::PopStyleColor();

    // 绿色：恢复笔刷；优先于橙色建议和红色隐藏。
    ImGuiMCP::PushStyleColor(
        ImGuiMCP::ImGuiCol_Button,
        a_state.brushMode == 1
            ? ImGuiMCP::ImVec4(0.12F, 0.49F, 0.23F, 1.0F)
            : ImGuiMCP::ImVec4(0.27F, 0.27F, 0.27F, 1.0F));
    if (DrawCompactButton(
            actions,
            L("绿色：恢复网格"),
            L("将笔刷经过的三角形强制保留可见"),
            !a_state.saveBusy)) {
        a_state.brushMode = 1;
    }
    ImGuiMCP::PopStyleColor();

    // 笔刷大小沿用统一滑块：标签在上，滑块在下。
    DrawDesignLabeledSlider(
        "##unified-brush-size",
        L("笔刷大小"),
        &a_state.brushPixels,
        6.0F,
        80.0F,
        "%.0f px");
}

// 显示选项：默认折叠，避免设置项把画布挤到屏幕外。
inline void DrawCollapsedDisplayOptions(
    UnifiedAdjustmentState& a_state)
{
    if (!ImGuiMCP::CollapsingHeader(L("显示选项"))) {
        return;
    }

    ImGuiMCP::Checkbox(L("显示隐藏三角形##show-hidden").c_str(),
                       &a_state.showHidden);
    ImGuiMCP::Checkbox(L("显示丝袜轮廓##show-stocking-outline").c_str(),
                       &a_state.showStockingOutline);
    ImGuiMCP::Checkbox(L("显示鞋子轮廓##show-shoe-outline").c_str(),
                       &a_state.showShoeOutline);
    ImGuiMCP::Checkbox(L("显示鞋子表面##show-shoe").c_str(),
                       &a_state.showShoeSurface);
    ImGuiMCP::Checkbox(L("鞋子线框##shoe-wire").c_str(),
                       &a_state.shoeWireframe);

    DrawDesignLabeledSlider(
        "##unified-shoe-alpha",
        L("鞋子透明度"),
        &a_state.shoeAlpha,
        0.05F,
        0.75F,
        "%.2f");
}

// 3D 画布容器：实际绘制由 g_painter 的现有渲染函数填充。
inline void DrawCanvasPanel(
    const UnifiedAdjustmentState& a_state,
    UnifiedAdjustmentActions& a_actions)
{
    // 这里只放容器和图例；模型投影、旋转、笔刷拾取继续复用已有实现。
    a_actions.drawCanvas();

    // 橙色只代表建议，必须在图例中明确“不自动隐藏”。
    TextColoredWrapped(
        ImGuiMCP::ImVec4(1.0F, 0.69F, 0.22F, 1.0F),
        "%s",
        L("橙色 = 尚未采用的穿模建议，三角形仍然可见"));
    TextDisabledWrapped(
        "%s",
        L("红色 = 手动隐藏；绿色 = 手动恢复；青色 = 鞋子"));

    (void)a_state;
}

// 整合页面入口：宽窗口左右分栏，窄窗口自动改为“控制区 → 画布”。
inline void DrawUnifiedAdjustmentPage(
    UnifiedAdjustmentState& a_state,
    UnifiedAdjustmentActions& a_actions)
{
    // 上方操作栏固定为整行，保存和返回永远不会混成同一个按钮。
    DrawTopActionBar(a_state, a_actions);

    const bool twoColumn =
        ImGuiMCP::GetContentRegionAvail().x >= 820.0F;
    const bool tableActive =
        twoColumn &&
        ImGuiMCP::BeginTable(
            "##unified-adjustment-layout",
            2,
            ImGuiMCP::ImGuiTableFlags_SizingStretchProp |
                ImGuiMCP::ImGuiTableFlags_NoSavedSettings);

    if (tableActive) {
        // 左侧约 35% 放滑块和笔刷，右侧约 65% 留给 3D 画布。
        ImGuiMCP::TableSetupColumn(
            "##controls",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            0.35F);
        ImGuiMCP::TableSetupColumn(
            "##canvas",
            ImGuiMCP::ImGuiTableColumnFlags_WidthStretch,
            0.65F);
        ImGuiMCP::TableNextRow();
        ImGuiMCP::TableNextColumn();
    }

    // 控制区顺序符合操作流程：先调高度，再识别，最后手动修整。
    DrawLiveHeightSection(a_state, a_actions);
    DrawHintAssistant(a_state, a_actions);
    DrawManualBrushSection(a_state);
    DrawCollapsedDisplayOptions(a_state);

    if (tableActive) {
        ImGuiMCP::TableNextColumn();
    }

    // 无论是宽屏右栏还是窄屏下一行，画布都与控制区处于同一个页面。
    DrawCanvasPanel(a_state, a_actions);

    if (tableActive) {
        ImGuiMCP::EndTable();
    }

    // 页面内状态提示：已保存后仍停留在本页，提示玩家可以继续调整。
    if (a_state.saveBusy) {
        TextDisabledWrapped("%s", L("正在保存并应用……"));
    } else if (!a_state.heightDirty && !a_state.maskDirty) {
        TextColoredWrapped(
            ImGuiMCP::ImVec4(0.45F, 0.90F, 0.55F, 1.0F),
            "%s",
            L("当前草稿已保存；页面保持打开，可继续调整"));
    }
}

}  // namespace CosAdaptive::UiDesign

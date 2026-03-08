#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <string>
#include <vector>

#include "imgui/imgui.h"
#include "sunone_aimbot_2.h"
#include "overlay.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"

namespace
{
int findKeyIndexByName(const std::string& keyName)
{
    for (size_t k = 0; k < key_names.size(); ++k)
    {
        if (key_names[k] == keyName)
            return static_cast<int>(k);
    }
    return 0;
}

bool drawButtonBindingRows(const char* comboPrefix, std::vector<std::string>& bindings, bool keepAtLeastOne)
{
    if (key_names_cstrs.empty())
    {
        ImGui::TextDisabled("没有可用的按键列表。\n");
        return false;
    }

    bool changed = false;
    if (bindings.empty() && keepAtLeastOne)
    {
        bindings.push_back("None");
        changed = true;
    }

    for (size_t i = 0; i < bindings.size();)
    {
        std::string& currentKeyName = bindings[i];
        int currentIndex = findKeyIndexByName(currentKeyName);

        ImGui::PushID(static_cast<int>(i));

        const float rowAvail = ImGui::GetContentRegionAvail().x;
        const float actionBtnW = ImGui::GetFrameHeight();
        float comboWidth = rowAvail - (actionBtnW * 2.0f + ImGui::GetStyle().ItemSpacing.x * 2.0f);
        const float comboMin = rowAvail * 0.56f;
        if (comboWidth < comboMin)
            comboWidth = comboMin;
        if (comboWidth < 1.0f)
            comboWidth = 1.0f;
        ImGui::SetNextItemWidth(comboWidth);

        if (ImGui::Combo("##binding_combo", &currentIndex, key_names_cstrs.data(), static_cast<int>(key_names_cstrs.size())))
        {
            currentKeyName = key_names[currentIndex];
            changed = true;
        }

        ImGui::SameLine(0.0f, 4.0f);
        if (ImGui::Button("+", ImVec2(actionBtnW, 0.0f)))
        {
            bindings.insert(bindings.begin() + static_cast<std::vector<std::string>::difference_type>(i + 1), "None");
            changed = true;
        }

        ImGui::SameLine(0.0f, 3.0f);
        bool removedCurrent = false;
        if (ImGui::Button("-", ImVec2(actionBtnW, 0.0f)))
        {
            if (bindings.size() <= 1 && keepAtLeastOne)
            {
                bindings[0] = "None";
            }
            else
            {
                bindings.erase(bindings.begin() + static_cast<std::vector<std::string>::difference_type>(i));
                removedCurrent = true;
            }
            changed = true;
        }

        ImGui::PopID();

        if (removedCurrent)
            continue;

        ++i;
    }

    return changed;
}

void drawBindingSection(const char* title, const char* sectionId, const char* comboPrefix, std::vector<std::string>& bindings, bool keepAtLeastOne = true)
{
    if (!OverlayUI::BeginSection(title, sectionId))
        return;

    if (drawButtonBindingRows(comboPrefix, bindings, keepAtLeastOne))
        OverlayConfig_MarkDirty();

    OverlayUI::EndSection();
}
}

void draw_buttons()
{
    drawBindingSection("瞄准按键", "buttons_section_targeting", "Targeting Button", config.button_targeting);
    drawBindingSection("射击按键", "buttons_section_shoot", "Shoot Button", config.button_shoot);
    drawBindingSection("开镜按键", "buttons_section_zoom", "Zoom Button", config.button_zoom);
    drawBindingSection("退出按键", "buttons_section_exit", "Exit Button", config.button_exit);
    drawBindingSection("暂停按键", "buttons_section_pause", "Pause Button", config.button_pause);
    drawBindingSection("重载配置按键", "buttons_section_reload", "Reload config Button", config.button_reload_config);
    drawBindingSection("界面开关键", "buttons_section_overlay", "Overlay Button", config.button_open_overlay);

    if (OverlayUI::BeginSection("方向键选项", "buttons_section_arrows"))
    {
        if (ImGui::Checkbox("启用方向键快捷调整", &config.enable_arrows_settings))
        {
            OverlayConfig_MarkDirty();
        }
        OverlayUI::EndSection();
    }
}

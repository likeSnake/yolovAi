#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <commdlg.h>
#include <string>
#include <cstring>
#include <algorithm>

#include "imgui/imgui.h"
#include "config.h"
#include "sunone_aimbot_2.h"
#include "capture.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"

extern std::string g_iconLastError;

void draw_game_overlay_settings()
{
    if (OverlayUI::BeginSection("常规", "game_overlay_section_general"))
    {
        if (ImGui::Checkbox("启用", &config.game_overlay_enabled))
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("叠加层最大 FPS（0 = 不限）", &config.game_overlay_max_fps, 0, 256);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        if (ImGui::Checkbox("绘制检测框", &config.game_overlay_draw_boxes))
            OverlayConfig_MarkDirty();

        if (ImGui::Checkbox("绘制未来位置", &config.game_overlay_draw_future))
            OverlayConfig_MarkDirty();

        if (ImGui::Checkbox("绘制风力调试轨迹", &config.game_overlay_draw_wind_tail))
            OverlayConfig_MarkDirty();

        if (ImGui::Checkbox("显示目标修正", &config.game_overlay_show_target_correction))
            OverlayConfig_MarkDirty();

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("检测框颜色", "game_overlay_section_box_color"))
    {
        bool colorChanged = false;

        ImGui::SliderInt("透明度##go_box_a", &config.game_overlay_box_a, 0, 255);
        colorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("红色##go_box_r", &config.game_overlay_box_r, 0, 255);
        colorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("绿色##go_box_g", &config.game_overlay_box_g, 0, 255);
        colorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("蓝色##go_box_b", &config.game_overlay_box_b, 0, 255);
        colorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderFloat("框线粗细", &config.game_overlay_box_thickness, 0.5f, 10.0f, "%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        if (colorChanged)
            config.clampGameOverlayColor();

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("捕获边框", "game_overlay_section_capture_frame"))
    {
        if (ImGui::Checkbox("绘制捕获边框", &config.game_overlay_draw_frame))
            OverlayConfig_MarkDirty();

        bool frameColorChanged = false;

        ImGui::SliderInt("透明度##go_frame_a", &config.game_overlay_frame_a, 0, 255);
        frameColorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("红色##go_frame_r", &config.game_overlay_frame_r, 0, 255);
        frameColorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("绿色##go_frame_g", &config.game_overlay_frame_g, 0, 255);
        frameColorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("蓝色##go_frame_b", &config.game_overlay_frame_b, 0, 255);
        frameColorChanged |= ImGui::IsItemEdited();
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderFloat("边框粗细", &config.game_overlay_frame_thickness, 0.5f, 10.0f, "%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        if (frameColorChanged)
            config.clampGameOverlayColor();

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("未来点样式", "game_overlay_section_future_style"))
    {
        ImGui::SliderFloat("点半径", &config.game_overlay_future_point_radius, 1.0f, 20.0f, "%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderFloat("点透明度衰减", &config.game_overlay_future_alpha_falloff, 0.1f, 5.0f, "%.2f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("图标叠加", "game_overlay_section_icon"))
    {
        if (ImGui::Checkbox("启用图标叠加", &config.game_overlay_icon_enabled))
            OverlayConfig_MarkDirty();

        if (!config.game_overlay_icon_enabled)
        {
            ImGui::BeginDisabled();
        }

        static bool pathInit = false;
        static char iconPathBuf[512];

        if (!pathInit)
        {
            pathInit = true;
            memset(iconPathBuf, 0, sizeof(iconPathBuf));
            std::string p = config.game_overlay_icon_path;
            if (p.size() >= sizeof(iconPathBuf)) p = p.substr(0, sizeof(iconPathBuf) - 1);
            memcpy(iconPathBuf, p.c_str(), p.size());
        }

        if (ImGui::InputText("图标路径", iconPathBuf, IM_ARRAYSIZE(iconPathBuf)))
        {
            config.game_overlay_icon_path = iconPathBuf;
            OverlayConfig_MarkDirty();
        }

        ImGui::SameLine();
        if (ImGui::Button("浏览##icon_path"))
        {
            char filePath[MAX_PATH] = {};
            OPENFILENAMEA ofn = {};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = nullptr;
            ofn.lpstrFile = filePath;
            ofn.nMaxFile = sizeof(filePath);
            ofn.lpstrFilter = "图片文件\0*.png;*.jpg;*.jpeg;*.bmp;*.ico\0所有文件\0*.*\0";
            ofn.nFilterIndex = 1;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

            if (GetOpenFileNameA(&ofn))
            {
                strncpy_s(iconPathBuf, filePath, sizeof(iconPathBuf) - 1);
                config.game_overlay_icon_path = iconPathBuf;
                OverlayConfig_MarkDirty();
            }
        }

        ImGui::SliderInt("图标宽度", &config.game_overlay_icon_width, 4, 512);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("图标高度", &config.game_overlay_icon_height, 4, 512);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderFloat("图标 X 偏移", &config.game_overlay_icon_offset_x, -500.0f, 500.0f, "%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderFloat("图标 Y 偏移", &config.game_overlay_icon_offset_y, -500.0f, 500.0f, "%.1f");
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        if (ImGui::InputInt("图标类别（-1 = 全部）", &config.game_overlay_icon_class))
        {
            if (config.game_overlay_icon_class < -1) config.game_overlay_icon_class = -1;
            OverlayConfig_MarkDirty();
        }

        const char* anchors[] = { "center", "top", "bottom", "head" };
        const char* anchorLabels[] = { "中心", "顶部", "底部", "头部" };
        int currentAnchor = 0;
        for (int i = 0; i < (int)(sizeof(anchors) / sizeof(anchors[0])); ++i)
        {
            if (config.game_overlay_icon_anchor == anchors[i])
            {
                currentAnchor = i;
                break;
            }
        }

        if (ImGui::Combo("图标锚点", &currentAnchor, anchorLabels, IM_ARRAYSIZE(anchorLabels)))
        {
            config.game_overlay_icon_anchor = anchors[currentAnchor];
            OverlayConfig_MarkDirty();
        }

        if (!config.game_overlay_icon_enabled)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("启用图标叠加后才能编辑这些设置。\n");
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("瞄准模拟", "game_overlay_section_aim_sim"))
    {
        if (ImGui::Checkbox("启用瞄准模拟窗口", &config.aim_sim_enabled))
            OverlayConfig_MarkDirty();

        if (!config.aim_sim_enabled)
        {
            ImGui::BeginDisabled();
        }

        ImGui::SliderInt("模拟窗口 X", &config.aim_sim_x, -3000, 3000);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("模拟窗口 Y", &config.aim_sim_y, -3000, 3000);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("模拟窗口宽度", &config.aim_sim_width, 220, 1600);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        ImGui::SliderInt("模拟窗口高度", &config.aim_sim_height, 180, 1000);
        if (ImGui::IsItemDeactivatedAfterEdit())
            OverlayConfig_MarkDirty();

        if (ImGui::SliderInt("模拟 FPS 最小值", &config.aim_sim_fps_min, 15, 360))
        {
            if (config.aim_sim_fps_min > config.aim_sim_fps_max)
                config.aim_sim_fps_max = config.aim_sim_fps_min;
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderInt("模拟 FPS 最大值", &config.aim_sim_fps_max, 15, 360))
        {
            if (config.aim_sim_fps_max < config.aim_sim_fps_min)
                config.aim_sim_fps_min = config.aim_sim_fps_max;
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderFloat("FPS 抖动", &config.aim_sim_fps_jitter, 0.0f, 0.8f, "%.3f"))
            OverlayConfig_MarkDirty();

        if (ImGui::SliderFloat("捕获延迟（ms）", &config.aim_sim_capture_delay_ms, 0.0f, 80.0f, "%.1f"))
            OverlayConfig_MarkDirty();

        static bool delayedSnapshotPending = false;
        static double delayedSnapshotApplyAt = 0.0;
        const auto apply_snapshot_metrics = []()
        {
            float current_preprocess = 0.0f;
            float current_inference = 0.0f;
            float current_copy = 0.0f;
            float current_post = 0.0f;
            float current_nms = 0.0f;
            bool hasTimingMetrics = false;

            const bool hasLiveInferenceMetrics = inferenceEnabled.load() && inferenceReady.load();

            if (hasLiveInferenceMetrics && config.backend == "DML" && dml_detector)
            {
                current_preprocess = static_cast<float>(dml_detector->lastPreprocessTimeDML.count());
                current_inference = static_cast<float>(dml_detector->lastInferenceTimeDML.count());
                current_copy = static_cast<float>(dml_detector->lastCopyTimeDML.count());
                current_post = static_cast<float>(dml_detector->lastPostprocessTimeDML.count());
                current_nms = static_cast<float>(dml_detector->lastNmsTimeDML.count());
                hasTimingMetrics = true;
            }
#ifdef USE_CUDA
            else if (hasLiveInferenceMetrics)
            {
                current_preprocess = static_cast<float>(trt_detector.lastPreprocessTime.count());
                current_inference = static_cast<float>(trt_detector.lastInferenceTime.count());
                current_copy = static_cast<float>(trt_detector.lastCopyTime.count());
                current_post = static_cast<float>(trt_detector.lastPostprocessTime.count());
                current_nms = static_cast<float>(trt_detector.lastNmsTime.count());
                hasTimingMetrics = true;
            }
#endif

            const auto clampf = [](float v, float lo, float hi) -> float
            {
                if (v < lo) return lo;
                if (v > hi) return hi;
                return v;
            };

            const float fpsNow = static_cast<float>(captureFps.load());
            if (fpsNow > 1.0f)
            {
                const float captureDelayMs = 1000.0f / fpsNow;
                config.aim_sim_capture_delay_ms = clampf(captureDelayMs, 0.0f, 80.0f);
            }

            if (hasTimingMetrics && current_inference > 0.0f)
                config.aim_sim_inference_delay_ms = clampf(current_inference, 0.0f, 120.0f);

            if (hasTimingMetrics)
            {
                const float extraDelayMs = current_preprocess + current_copy + current_post + current_nms;
                config.aim_sim_extra_delay_ms = clampf(extraDelayMs, 0.0f, 60.0f);
            }

            OverlayConfig_MarkDirty();
        };

        if (delayedSnapshotPending && ImGui::GetTime() >= delayedSnapshotApplyAt)
        {
            apply_snapshot_metrics();
            delayedSnapshotPending = false;
        }

        if (ImGui::Checkbox("使用实时推理延迟", &config.aim_sim_use_live_inference))
            OverlayConfig_MarkDirty();
        ImGui::SameLine();
        if (ImGui::Button("抓取当前指标"))
            apply_snapshot_metrics();
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip(
                "捕获延迟 <- 1000/FPS\n"
                "推理延迟 <- 当前后端推理耗时\n"
                "额外延迟 <- 预处理 + 拷贝 + 后处理 + NMS"
            );
        }
        ImGui::SameLine();
        if (ImGui::Button("4 秒后抓取"))
        {
            delayedSnapshotPending = true;
            delayedSnapshotApplyAt = ImGui::GetTime() + 4.0;
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("开始 4 秒倒计时，随后自动抓取当前指标。\n");

        if (delayedSnapshotPending)
        {
            const double remaining = std::max(0.0, delayedSnapshotApplyAt - ImGui::GetTime());
            ImGui::SameLine();
            ImGui::TextDisabled("将在 %.1f 秒后自动抓取", static_cast<float>(remaining));
        }

        if (ImGui::SliderFloat("推理延迟（ms）", &config.aim_sim_inference_delay_ms, 0.0f, 120.0f, "%.1f"))
            OverlayConfig_MarkDirty();

        if (ImGui::SliderFloat("输入延迟（ms）", &config.aim_sim_input_delay_ms, 0.0f, 60.0f, "%.1f"))
            OverlayConfig_MarkDirty();

        if (ImGui::SliderFloat("额外延迟（ms）", &config.aim_sim_extra_delay_ms, 0.0f, 60.0f, "%.1f"))
            OverlayConfig_MarkDirty();

        if (ImGui::SliderFloat("目标最大速度", &config.aim_sim_target_max_speed, 20.0f, 2500.0f, "%.0f"))
            OverlayConfig_MarkDirty();

        if (ImGui::SliderFloat("目标加速度", &config.aim_sim_target_accel, 20.0f, 10000.0f, "%.0f"))
            OverlayConfig_MarkDirty();

        if (ImGui::SliderFloat("目标停止概率", &config.aim_sim_target_stop_chance, 0.0f, 0.95f, "%.2f"))
            OverlayConfig_MarkDirty();

        if (ImGui::Checkbox("显示延迟观测点", &config.aim_sim_show_observed))
            OverlayConfig_MarkDirty();

        if (ImGui::Checkbox("显示轨迹历史", &config.aim_sim_show_history))
            OverlayConfig_MarkDirty();

        if (!config.aim_sim_enabled)
        {
            ImGui::EndDisabled();
            ImGui::TextDisabled("启用瞄准模拟窗口后才能编辑这些设置。\n");
        }

        OverlayUI::EndSection();
    }

    if (!g_iconLastError.empty())
    {
        if (OverlayUI::BeginSection("错误信息", "game_overlay_section_errors"))
        {
            ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 100, 100, 255));
            ImGui::TextWrapped("%s", g_iconLastError.c_str());
            ImGui::PopStyleColor();
            OverlayUI::EndSection();
        }
    }

}

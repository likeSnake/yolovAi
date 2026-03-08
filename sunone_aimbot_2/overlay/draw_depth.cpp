#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <commdlg.h>
#include <chrono>
#include <filesystem>
#include <string>
#include <algorithm>
#include <cctype>
#include <thread>
#include <atomic>
#include <mutex>

#include "imgui/imgui.h"
#include "sunone_aimbot_2.h"
#include "overlay.h"
#include "overlay/config_dirty.h"
#include "capture.h"
#include "draw_settings.h"
#include "include/other_tools.h"
#include "overlay/ui_sections.h"

#ifdef USE_CUDA
#include "depth/depth_anything_trt.h"
#include "depth/depth_mask.h"
#include "tensorrt/nvinf.h"
#include "tensorrt/trt_monitor.h"
#endif

#ifdef USE_CUDA
static const char* kDepthColormapNames[] = {
    "秋色",
    "骨骼",
    "喷射",
    "冬季",
    "彩虹",
    "海洋",
    "夏季",
    "春季",
    "冷色",
    "HSV",
    "粉色",
    "热力",
    "Parula",
    "熔岩",
    "炼狱",
    "等离子",
    "Viridis",
    "Cividis",
    "暮光",
    "偏移暮光",
    "涡轮",
    "深绿"
};

namespace
{
    bool HasExtensionCaseInsensitive(const std::string& path, const char* ext)
    {
        if (!ext || !*ext)
        {
            return false;
        }

        std::filesystem::path p(path);
        std::string current = p.extension().string();
        std::string expected = ext;
        std::transform(current.begin(), current.end(), current.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::transform(expected.begin(), expected.end(), expected.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return current == expected;
    }
}
#endif

void draw_depth()
{
#ifndef USE_CUDA
    if (OverlayUI::BeginSection("深度", "depth_section_unavailable"))
    {
        ImGui::TextUnformatted("深度功能需要 CUDA 版本构建。\n");
        OverlayUI::EndSection();
    }
    return;
#else
    static std::string depthStatus = "深度运行时会自动管理。";
    static std::atomic<bool> depthExportRunning{ false };
    static std::thread depthExportThread;
    static std::mutex depthExportMutex;
    static std::string depthExportResult;

    if (depthExportThread.joinable() && !depthExportRunning.load())
    {
        depthExportThread.join();
    }
    {
        std::lock_guard<std::mutex> lock(depthExportMutex);
        if (!depthExportResult.empty())
        {
            depthStatus = depthExportResult;
            depthExportResult.clear();
        }
    }

    std::vector<std::string> availableDepthModels = getAvailableDepthModels();
    std::string selectedModel;
    bool hasModels = !availableDepthModels.empty();

    if (OverlayUI::BeginSection("深度推理", "depth_section_inference"))
    {
        if (ImGui::Checkbox("启用深度推理", &config.depth_inference_enabled))
        {
            OverlayConfig_MarkDirty();
            if (!config.depth_inference_enabled)
                depthStatus = "深度推理已禁用。";
        }

        if (!hasModels)
        {
            ImGui::Text("models/depth 中没有可用的深度模型。\n");
        }
        else
        {
            int currentModelIndex = 0;
            auto it = std::find(availableDepthModels.begin(), availableDepthModels.end(), config.depth_model_path);
            if (it == availableDepthModels.end())
            {
                std::string configFile = std::filesystem::path(config.depth_model_path).filename().string();
                it = std::find(availableDepthModels.begin(), availableDepthModels.end(), configFile);
            }
            if (it != availableDepthModels.end())
            {
                currentModelIndex = static_cast<int>(std::distance(availableDepthModels.begin(), it));
            }

            std::vector<const char*> modelItems;
            modelItems.reserve(availableDepthModels.size());
            for (const auto& modelName : availableDepthModels)
            {
                modelItems.push_back(modelName.c_str());
            }

            if (ImGui::Combo("深度模型", &currentModelIndex, modelItems.data(), static_cast<int>(modelItems.size())))
            {
                if (config.depth_model_path != availableDepthModels[currentModelIndex])
                {
                    config.depth_model_path = availableDepthModels[currentModelIndex];
                    OverlayConfig_MarkDirty();
                }
            }

            selectedModel = availableDepthModels[currentModelIndex];
        }

        const bool selectedIsOnnx = hasModels && HasExtensionCaseInsensitive(selectedModel, ".onnx");
        const bool exportBusy = depthExportRunning.load();
        if (!hasModels || selectedIsOnnx || exportBusy)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("加载深度模型"))
        {
            if (config.depth_model_path != selectedModel)
            {
                config.depth_model_path = selectedModel;
                OverlayConfig_MarkDirty();
                depthStatus = "已应用深度模型路径，运行时加载器会自动更新。";
            }
            else
            {
                depthStatus = "当前深度模型路径已是所选项。";
            }
        }
        if (!hasModels || selectedIsOnnx || exportBusy)
        {
            ImGui::EndDisabled();
        }

        ImGui::SameLine();

        if (!hasModels || !selectedIsOnnx || exportBusy)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("导出深度引擎"))
        {
            if (!depthExportRunning.load())
            {
                if (config.depth_model_path != selectedModel)
                {
                    config.depth_model_path = selectedModel;
                    OverlayConfig_MarkDirty();
                }

                std::string exportPath = selectedModel;
                if (exportPath.empty())
                {
                    depthStatus = "请先设置要导出的深度 ONNX 路径。";
                }
                else if (!HasExtensionCaseInsensitive(exportPath, ".onnx"))
                {
                    depthStatus = "导出功能需要 .onnx 深度模型路径。";
                }
                else
                {
                    depthExportRunning.store(true);
                    depthExportThread = std::thread([exportPath] {
                        depth_anything::DepthAnythingTrt exporter;
                        std::string result;
                        if (exporter.initialize(exportPath, gLogger))
                        {
                            result = "深度引擎已导出到 ONNX 文件旁边。";
                        }
                        else
                        {
                            if (gTrtExportCancelRequested.load())
                            {
                                result = "深度导出已取消。";
                            }
                            else
                            {
                                result = exporter.lastError();
                            }
                        }
                        {
                            std::lock_guard<std::mutex> lock(depthExportMutex);
                            depthExportResult = result;
                        }
                        depthExportRunning.store(false);
                    });
                }
            }
        }
        if (!hasModels || !selectedIsOnnx || exportBusy)
        {
            ImGui::EndDisabled();
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("深度运行时", "depth_section_runtime"))
    {
        if (ImGui::SliderInt("深度 FPS", &config.depth_fps, 0, 120))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderInt("深度遮罩 FPS", &config.depth_mask_fps, 1, 30))
        {
            OverlayConfig_MarkDirty();
        }
        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("深度遮罩", "depth_section_mask"))
    {
        if (ImGui::Checkbox("启用深度遮罩", &config.depth_mask_enabled))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderInt("深度遮罩近距百分比", &config.depth_mask_near_percent, 1, 100))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderInt("深度遮罩扩展（像素）", &config.depth_mask_expand, 0, 128))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderInt("深度遮罩保持帧数", &config.depth_mask_hold_frames, 0, 120))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::SliderInt("深度遮罩透明度", &config.depth_mask_alpha, 0, 255))
        {
            OverlayConfig_MarkDirty();
        }
        if (config.depth_mask_enabled && config.depth_mask_alpha == 0)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "深度遮罩当前不可见：透明度为 0。\n");
        }

        if (ImGui::Checkbox("反转深度遮罩", &config.depth_mask_invert))
        {
            OverlayConfig_MarkDirty();
        }

        if (ImGui::Checkbox("游戏中显示深度调试叠加", &config.depth_debug_overlay_enabled))
        {
            OverlayConfig_MarkDirty();
        }

        int colormapIndex = config.depth_colormap;
        if (ImGui::Combo("深度伪彩映射", &colormapIndex, kDepthColormapNames, IM_ARRAYSIZE(kDepthColormapNames)))
        {
            config.depth_colormap = colormapIndex;
            OverlayConfig_MarkDirty();
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("深度状态", "depth_section_status"))
    {
        ImGui::Text("状态：%s", depthStatus.c_str());

        if (config.depth_inference_enabled && config.depth_mask_enabled)
        {
            auto& depthMask = depth_anything::GetDepthMaskGenerator();
            const auto state = depthMask.debugState();
            const auto lastErr = depthMask.lastError();
            const auto frameSize = depthMask.lastFrameSize();

            ImGui::Separator();
            ImGui::Text("遮罩运行状态：%s", state.model_ready ? "已就绪" : "未就绪");
            ImGui::Text("遮罩模型路径：%s",
                state.last_model_path.empty() ? "（无）" : state.last_model_path.c_str());
            if (frameSize.first > 0 && frameSize.second > 0)
                ImGui::Text("最近遮罩帧：%dx%d", frameSize.first, frameSize.second);

            if (!lastErr.empty())
                ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "遮罩错误：%s", lastErr.c_str());
        }
        else if (config.depth_inference_enabled)
        {
            ImGui::Separator();
            ImGui::TextUnformatted("深度遮罩已禁用。\n");
        }
        else
        {
            ImGui::Separator();
            ImGui::TextUnformatted("深度推理已禁用。\n");
        }

        ImGui::TextUnformatted("开启调试叠加后，深度预览会显示在游戏叠加层中。\n");
        OverlayUI::EndSection();
    }
#endif
}

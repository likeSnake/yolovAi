#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <algorithm>
#include <string>
#include <vector>

#include "imgui/imgui.h"

#include "sunone_aimbot_2.h"
#include "include/other_tools.h"
#include "overlay.h"
#include "overlay/config_dirty.h"
#include "draw_settings.h"
#include "overlay/ui_sections.h"
#ifdef USE_CUDA
#include "trt_monitor.h"
#endif

std::string prev_backend = config.backend;
float prev_confidence_threshold = config.confidence_threshold;
float prev_nms_threshold = config.nms_threshold;
int prev_max_detections = config.max_detections;

static bool wasExporting = false;
static bool ai_state_initialized = false;
static int newTargetClassId = 0;

namespace
{
bool HasConfiguredModel(const std::vector<std::string>& availableModels)
{
    return !config.ai_model.empty()
        && std::find(availableModels.begin(), availableModels.end(), config.ai_model) != availableModels.end();
}

std::string GetModelPreviewLabel(const std::vector<std::string>& availableModels)
{
    if (config.ai_model.empty())
        return "<未选择模型>";
    if (HasConfiguredModel(availableModels))
        return config.ai_model;
    return config.ai_model + "（缺失）";
}

std::string BuildInferenceWarningMessage(const std::vector<std::string>& availableModels)
{
    if (availableModels.empty())
        return "未在 models 文件夹中找到模型，请先添加模型再启动推理。";
    if (config.ai_model.empty())
        return "尚未选择模型，请先在界面中选择模型再启动推理。";
    return "未找到已配置的模型“" + config.ai_model + "”，请先选择有效模型再启动推理。";
}

void StopInferenceFromUi(bool clearWarning)
{
    inferenceEnabled.store(false);
    inferenceReady.store(false);
    ClearDetectionBufferState();
    if (clearWarning)
        ClearInferenceWarningState();
    WakeDetectorThreads();
}

bool StartInferenceFromUi(const std::vector<std::string>& availableModels)
{
    if (!HasConfiguredModel(availableModels))
    {
        SetInferenceWarningState(BuildInferenceWarningMessage(availableModels));
        StopInferenceFromUi(false);
        return false;
    }

    ClearInferenceWarningState();
    ClearDetectionBufferState();
    inferenceReady.store(false);
    detector_model_changed.store(true);
    inferenceEnabled.store(true);
    WakeDetectorThreads();
    return true;
}
}

void draw_ai()
{
    if (!ai_state_initialized)
    {
        prev_backend = config.backend;
        prev_confidence_threshold = config.confidence_threshold;
        prev_nms_threshold = config.nms_threshold;
        prev_max_detections = config.max_detections;
        ai_state_initialized = true;
    }

#ifdef USE_CUDA
    if (gIsTrtExporting)
    {
        ImGui::OpenPopup("TensorRT 导出进度");
    }

    if (ImGui::BeginPopupModal("TensorRT 导出进度", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        bool hasPhases = false;
        {
            std::lock_guard<std::mutex> lock(gProgressMutex);
            hasPhases = !gProgressPhases.empty();
            if (hasPhases)
            {
                for (auto& [name, phase] : gProgressPhases)
                {
                    float percent = phase.max > 0 ? phase.current / float(phase.max) : 0.0f;
                    ImGui::Text("%s: %d/%d", name.c_str(), phase.current, phase.max);
                    ImGui::ProgressBar(percent, ImVec2(300, 0));
                }
            }
        }
        if (!hasPhases)
        {
            ImGui::CloseCurrentPopup();
        }

        ImGui::Text("引擎正在导出，请稍候...");
        long long lastUpdate = gTrtExportLastUpdateMs.load();
        if (lastUpdate > 0)
        {
            double secondsSince = (TrtNowMs() - lastUpdate) / 1000.0;
            ImGui::Text("上次进度更新：%.1f 秒前", secondsSince);
        }
        bool cancelRequested = gTrtExportCancelRequested.load();
        if (cancelRequested)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("取消导出"))
        {
            gTrtExportCancelRequested = true;
        }
        if (cancelRequested)
        {
            ImGui::EndDisabled();
            ImGui::Text("已请求取消...");
        }
        ImGui::EndPopup();
    }
#endif
    std::vector<std::string> availableModels = getAvailableModels();
    if (OverlayUI::BeginSection("运行状态", "ai_section_runtime"))
    {
        bool startInference = inferenceEnabled.load();
        if (ImGui::Checkbox("启动推理", &startInference))
        {
            if (startInference)
            {
                StartInferenceFromUi(availableModels);
            }
            else
            {
                StopInferenceFromUi(HasConfiguredModel(availableModels));
            }
        }

        const bool inferenceRunning = inferenceEnabled.load();
        const bool inferenceReadyNow = inferenceReady.load();
        const char* runtimeStatus = "已停止";
        ImVec4 runtimeColor = ImVec4(0.85f, 0.45f, 0.45f, 1.0f);
        if (inferenceRunning && inferenceReadyNow)
        {
            runtimeStatus = "运行中";
            runtimeColor = ImVec4(0.35f, 0.95f, 0.45f, 1.0f);
        }
        else if (inferenceRunning)
        {
            runtimeStatus = "启动中...";
            runtimeColor = ImVec4(1.0f, 0.82f, 0.27f, 1.0f);
        }

        ImGui::SameLine();
        ImGui::Text("状态：");
        ImGui::SameLine();
        ImGui::TextColored(runtimeColor, "%s", runtimeStatus);

        const std::string inferenceWarning = GetInferenceWarning();
        if (!inferenceWarning.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.27f, 1.0f), "警告");
            ImGui::TextWrapped("%s", inferenceWarning.c_str());
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("模型", "ai_section_model"))
    {
        if (availableModels.empty())
        {
            ImGui::Text("models 文件夹中没有可用模型。\n");
        }
        else
        {
            const std::string modelPreview = GetModelPreviewLabel(availableModels);
            if (ImGui::BeginCombo("模型", modelPreview.c_str()))
            {
                for (const auto& modelName : availableModels)
                {
                    const bool selected = (config.ai_model == modelName);
                    if (ImGui::Selectable(modelName.c_str(), selected))
                    {
                        if (!selected)
                        {
                            config.ai_model = modelName;
                            inferenceReady.store(false);
                            detector_model_changed.store(true);
                            ClearDetectionBufferState();
                            ClearInferenceWarningState();
                            OverlayConfig_MarkDirty();
                            WakeDetectorThreads();
                        }
                    }

                    if (selected)
                        ImGui::SetItemDefaultFocus();
                }

                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::Text("固定模型尺寸：%s", config.fixed_input_size ? "已启用" : "已禁用");

            if (!HasConfiguredModel(availableModels))
            {
                ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.27f, 1.0f), "所选模型不在 models 文件夹中。\n");
            }
        }
        OverlayUI::EndSection();
    }

#ifdef USE_CUDA
    if (OverlayUI::BeginSection("推理后端", "ai_section_backend"))
    {
        std::vector<std::string> backendOptions = { "TRT", "DML" };
        std::vector<const char*> backendItems = { "TensorRT（CUDA）", "DirectML（CPU/GPU）" };

        int currentBackendIndex = config.backend == "DML" ? 1 : 0;

        if (ImGui::Combo("后端", &currentBackendIndex, backendItems.data(), static_cast<int>(backendItems.size())))
        {
            std::string newBackend = backendOptions[currentBackendIndex];
            if (config.backend != newBackend)
            {
                config.backend = newBackend;
                inferenceReady.store(false);
                ClearDetectionBufferState();
                OverlayConfig_MarkDirty();
                detector_model_changed.store(true);
                if (HasConfiguredModel(availableModels))
                    ClearInferenceWarningState();
                WakeDetectorThreads();
            }
        }
        OverlayUI::EndSection();
    }
#endif

    if (OverlayUI::BeginSection("检测参数", "ai_section_detection"))
    {
        ImGui::SliderFloat("置信度阈值", &config.confidence_threshold, 0.01f, 1.00f, "%.2f");
        ImGui::SliderFloat("NMS 阈值", &config.nms_threshold, 0.00f, 1.00f, "%.2f");
        ImGui::SliderInt("最大检测数", &config.max_detections, 1, 100);
        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("模型类别", "ai_section_target_classes"))
    {
        config.normalizeTargetClassPriority();

        ImGui::TextDisabled("列表顺序即自瞄优先级，越靠前越优先。");
        ImGui::TextDisabled("默认类别为 0、1；你可以继续添加 4、6 等类别。");

        bool classListChanged = false;

        for (size_t i = 0; i < config.target_class_priority.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));

            int classId = config.target_class_priority[i];
            ImGui::AlignTextToFramePadding();
            ImGui::Text("优先级 %d", static_cast<int>(i + 1));
            ImGui::SameLine();

            ImGui::SetNextItemWidth(110.0f);
            if (ImGui::InputInt("##target_class_id", &classId, 0, 0))
            {
                if (classId < 0)
                    classId = 0;
                config.target_class_priority[i] = classId;
                classListChanged = true;
            }

            ImGui::SameLine();
            if (ImGui::ArrowButton("##move_up", ImGuiDir_Up) && i > 0)
            {
                std::swap(config.target_class_priority[i], config.target_class_priority[i - 1]);
                classListChanged = true;
            }

            ImGui::SameLine();
            if (ImGui::ArrowButton("##move_down", ImGuiDir_Down) && (i + 1) < config.target_class_priority.size())
            {
                std::swap(config.target_class_priority[i], config.target_class_priority[i + 1]);
                classListChanged = true;
            }

            ImGui::SameLine();
            if (ImGui::Button("删除"))
            {
                config.target_class_priority.erase(config.target_class_priority.begin() + i);
                classListChanged = true;
                ImGui::PopID();
                break;
            }

            ImGui::SameLine();
            if (classId == config.class_head)
                ImGui::TextDisabled("头部类");
            else if (classId == config.class_player)
                ImGui::TextDisabled("主体类");

            ImGui::PopID();
        }

        ImGui::Separator();
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::InputInt("新增类别", &newTargetClassId, 0, 0))
        {
            if (newTargetClassId < 0)
                newTargetClassId = 0;
        }

        ImGui::SameLine();
        if (ImGui::Button("添加类别"))
        {
            if (newTargetClassId < 0)
                newTargetClassId = 0;
            config.target_class_priority.push_back(newTargetClassId);
            classListChanged = true;
        }

        ImGui::SameLine();
        if (ImGui::Button("恢复默认类别"))
        {
            config.target_class_priority = { 0, 1 };
            classListChanged = true;
        }

        if (classListChanged)
        {
            config.normalizeTargetClassPriority();
            OverlayConfig_MarkDirty();
        }

        OverlayUI::EndSection();
    }

    draw_depth();
        
    if (prev_confidence_threshold != config.confidence_threshold ||
        prev_nms_threshold != config.nms_threshold ||
        prev_max_detections != config.max_detections)
    {
        prev_nms_threshold = config.nms_threshold;
        prev_confidence_threshold = config.confidence_threshold;
        prev_max_detections = config.max_detections;
        OverlayConfig_MarkDirty();
    }

    if (prev_backend != config.backend)
    {
        prev_backend = config.backend;
        inferenceReady.store(false);
        detector_model_changed.store(true);
        ClearDetectionBufferState();
        WakeDetectorThreads();
        OverlayConfig_MarkDirty();
    }
}

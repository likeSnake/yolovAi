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
        return "<no model selected>";
    if (HasConfiguredModel(availableModels))
        return config.ai_model;
    return config.ai_model + " (missing)";
}

std::string BuildInferenceWarningMessage(const std::vector<std::string>& availableModels)
{
    if (availableModels.empty())
        return "No models were found in the models folder. Add a model before starting inference.";
    if (config.ai_model.empty())
        return "No model selected. Pick a model in the UI before starting inference.";
    return "Configured model '" + config.ai_model + "' was not found. Pick a valid model before starting inference.";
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
        ImGui::OpenPopup("TensorRT Export Progress");
    }

    if (ImGui::BeginPopupModal("TensorRT Export Progress", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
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

        ImGui::Text("Engine export in progress, please wait...");
        long long lastUpdate = gTrtExportLastUpdateMs.load();
        if (lastUpdate > 0)
        {
            double secondsSince = (TrtNowMs() - lastUpdate) / 1000.0;
            ImGui::Text("Last progress update: %.1f s ago", secondsSince);
        }
        bool cancelRequested = gTrtExportCancelRequested.load();
        if (cancelRequested)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("Cancel export"))
        {
            gTrtExportCancelRequested = true;
        }
        if (cancelRequested)
        {
            ImGui::EndDisabled();
            ImGui::Text("Cancel requested...");
        }
        ImGui::EndPopup();
    }
#endif
    std::vector<std::string> availableModels = getAvailableModels();
    if (OverlayUI::BeginSection("Runtime", "ai_section_runtime"))
    {
        bool startInference = inferenceEnabled.load();
        if (ImGui::Checkbox("Start Inference", &startInference))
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
        const char* runtimeStatus = "Stopped";
        ImVec4 runtimeColor = ImVec4(0.85f, 0.45f, 0.45f, 1.0f);
        if (inferenceRunning && inferenceReadyNow)
        {
            runtimeStatus = "Running";
            runtimeColor = ImVec4(0.35f, 0.95f, 0.45f, 1.0f);
        }
        else if (inferenceRunning)
        {
            runtimeStatus = "Starting...";
            runtimeColor = ImVec4(1.0f, 0.82f, 0.27f, 1.0f);
        }

        ImGui::SameLine();
        ImGui::Text("Status:");
        ImGui::SameLine();
        ImGui::TextColored(runtimeColor, "%s", runtimeStatus);

        const std::string inferenceWarning = GetInferenceWarning();
        if (!inferenceWarning.empty())
        {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.27f, 1.0f), "Warning");
            ImGui::TextWrapped("%s", inferenceWarning.c_str());
        }

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("Model", "ai_section_model"))
    {
        if (availableModels.empty())
        {
            ImGui::Text("No models available in the 'models' folder.");
        }
        else
        {
            const std::string modelPreview = GetModelPreviewLabel(availableModels);
            if (ImGui::BeginCombo("Model", modelPreview.c_str()))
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
            ImGui::Text("Fixed model size: %s", config.fixed_input_size ? "Enabled" : "Disabled");

            if (!HasConfiguredModel(availableModels))
            {
                ImGui::TextColored(ImVec4(1.0f, 0.82f, 0.27f, 1.0f), "Selected model is missing from the models folder.");
            }
        }
        OverlayUI::EndSection();
    }

#ifdef USE_CUDA
    if (OverlayUI::BeginSection("Backend", "ai_section_backend"))
    {
        std::vector<std::string> backendOptions = { "TRT", "DML" };
        std::vector<const char*> backendItems = { "TensorRT (CUDA)", "DirectML (CPU/GPU)" };

        int currentBackendIndex = config.backend == "DML" ? 1 : 0;

        if (ImGui::Combo("Backend", &currentBackendIndex, backendItems.data(), static_cast<int>(backendItems.size())))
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

    if (OverlayUI::BeginSection("Detection", "ai_section_detection"))
    {
        ImGui::SliderFloat("Confidence Threshold", &config.confidence_threshold, 0.01f, 1.00f, "%.2f");
        ImGui::SliderFloat("NMS Threshold", &config.nms_threshold, 0.00f, 1.00f, "%.2f");
        ImGui::SliderInt("Max Detections", &config.max_detections, 1, 100);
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

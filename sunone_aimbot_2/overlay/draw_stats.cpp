#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <algorithm>
#include <array>
#include <string>

#include "imgui/imgui.h"
#include "sunone_aimbot_2.h"
#include "overlay.h"
#include "capture.h"
#include "overlay/ui_sections.h"

namespace
{
const char* GetCaptureMethodLabel(const std::string& method)
{
    if (method == "duplication_api") return "桌面复制";
    if (method == "winrt") return "WinRT";
    if (method == "virtual_camera") return "虚拟摄像头";
    if (method == "udp_capture") return "UDP 捕获";
    return method.c_str();
}

const char* GetBackendLabel(const std::string& backend)
{
    if (backend == "TRT") return "TensorRT";
    if (backend == "DML") return "DirectML";
    return backend.c_str();
}
}

void draw_stats()
{
    static float preprocess_times[120] = {};
    static float inference_times[120] = {};
    static float copy_times[120] = {};
    static float postprocess_times[120] = {};
    static float nms_times[120] = {};
    static int index_inf = 0;

    static float capture_fps_vals[120] = {};
    static int index_fps = 0;

    static float avg_preprocess_cached = 0.0f;
    static float avg_inference_cached = 0.0f;
    static float avg_copy_cached = 0.0f;
    static float avg_post_cached = 0.0f;
    static float avg_nms_cached = 0.0f;
    static float avg_fps_cached = 0.0f;
    static double last_avg_update_time = 0.0;
    static bool last_inference_metrics_active = false;

    const bool inferenceMetricsActive = inferenceEnabled.load() && inferenceReady.load();

    if (!inferenceMetricsActive && last_inference_metrics_active)
    {
        std::fill(std::begin(preprocess_times), std::end(preprocess_times), 0.0f);
        std::fill(std::begin(inference_times), std::end(inference_times), 0.0f);
        std::fill(std::begin(copy_times), std::end(copy_times), 0.0f);
        std::fill(std::begin(postprocess_times), std::end(postprocess_times), 0.0f);
        std::fill(std::begin(nms_times), std::end(nms_times), 0.0f);
        index_inf = 0;
        avg_preprocess_cached = 0.0f;
        avg_inference_cached = 0.0f;
        avg_copy_cached = 0.0f;
        avg_post_cached = 0.0f;
        avg_nms_cached = 0.0f;
    }
    last_inference_metrics_active = inferenceMetricsActive;

    float current_preprocess = 0.0f;
    float current_inference = 0.0f;
    float current_copy = 0.0f;
    float current_post = 0.0f;
    float current_nms = 0.0f;

    if (inferenceMetricsActive && config.backend == "DML" && dml_detector)
    {
        current_preprocess = static_cast<float>(dml_detector->lastPreprocessTimeDML.count());
        current_inference = static_cast<float>(dml_detector->lastInferenceTimeDML.count());
        current_copy = static_cast<float>(dml_detector->lastCopyTimeDML.count());
        current_post = static_cast<float>(dml_detector->lastPostprocessTimeDML.count());
        current_nms = static_cast<float>(dml_detector->lastNmsTimeDML.count());
    }
#ifdef USE_CUDA
    else if (inferenceMetricsActive)
    {
        current_preprocess = static_cast<float>(trt_detector.lastPreprocessTime.count());
        current_inference = static_cast<float>(trt_detector.lastInferenceTime.count());
        current_copy = static_cast<float>(trt_detector.lastCopyTime.count());
        current_post = static_cast<float>(trt_detector.lastPostprocessTime.count());
        current_nms = static_cast<float>(trt_detector.lastNmsTime.count());
    }
#endif

    preprocess_times[index_inf] = current_preprocess;
    inference_times[index_inf] = current_inference;
    copy_times[index_inf] = current_copy;
    postprocess_times[index_inf] = current_post;
    nms_times[index_inf] = current_nms;
    index_inf = (index_inf + 1) % IM_ARRAYSIZE(inference_times);

    float current_fps = static_cast<float>(captureFps.load());
    capture_fps_vals[index_fps] = current_fps;
    index_fps = (index_fps + 1) % IM_ARRAYSIZE(capture_fps_vals);

    auto avg = [](const float* arr, int n) -> float {
        float sum = 0.0f; int cnt = 0;
        for (int i = 0; i < n; ++i)
            if (arr[i] > 0.0f) { sum += arr[i]; ++cnt; }
        return cnt ? (sum / cnt) : 0.0f;
        };

    const double now = ImGui::GetTime();
    if (last_avg_update_time == 0.0 || (now - last_avg_update_time) >= 1.0)
    {
        avg_preprocess_cached = avg(preprocess_times, IM_ARRAYSIZE(preprocess_times));
        avg_inference_cached = avg(inference_times, IM_ARRAYSIZE(inference_times));
        avg_copy_cached = avg(copy_times, IM_ARRAYSIZE(copy_times));
        avg_post_cached = avg(postprocess_times, IM_ARRAYSIZE(postprocess_times));
        avg_nms_cached = avg(nms_times, IM_ARRAYSIZE(nms_times));
        avg_fps_cached = avg(capture_fps_vals, IM_ARRAYSIZE(capture_fps_vals));

        last_avg_update_time = now;
    }

    if (OverlayUI::BeginSection("耗时分解", "stats_section_time_breakdown"))
    {
        ImGui::PlotLines("预处理", preprocess_times, IM_ARRAYSIZE(preprocess_times), index_inf, nullptr, 0.0f, 20.0f, ImVec2(0, 40));
        ImGui::SameLine(); ImGui::Text("%.2f | 平均：%.2f", current_preprocess, avg_preprocess_cached);

        ImGui::PlotLines("推理", inference_times, IM_ARRAYSIZE(inference_times), index_inf, nullptr, 0.0f, 20.0f, ImVec2(0, 40));
        ImGui::SameLine();

        ImGui::Text("%.2f | 平均：", current_inference);
        ImGui::SameLine();

        const bool inf_slow = (avg_inference_cached > 20.0f);
        if (inf_slow)
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.2f, 0.2f, 1.0f));

        ImGui::Text("%.2f", avg_inference_cached);

        if (inf_slow)
            ImGui::PopStyleColor();

        ImGui::PlotLines("拷贝", copy_times, IM_ARRAYSIZE(copy_times), index_inf, nullptr, 0.0f, 10.0f, ImVec2(0, 40));
        ImGui::SameLine(); ImGui::Text("%.2f | 平均：%.2f", current_copy, avg_copy_cached);

        ImGui::PlotLines("后处理", postprocess_times, IM_ARRAYSIZE(postprocess_times), index_inf, nullptr, 0.0f, 10.0f, ImVec2(0, 40));
        ImGui::SameLine(); ImGui::Text("%.2f | 平均：%.2f", current_post, avg_post_cached);

        ImGui::PlotLines("NMS", nms_times, IM_ARRAYSIZE(nms_times), index_inf, nullptr, 0.0f, 5.0f, ImVec2(0, 40));
        ImGui::SameLine(); ImGui::Text("%.2f | 平均：%.2f", current_nms, avg_nms_cached);

        OverlayUI::EndSection();
    }

    if (OverlayUI::BeginSection("捕获 FPS", "stats_section_capture_fps"))
    {
        ImGui::PlotLines("##fps_plot", capture_fps_vals, IM_ARRAYSIZE(capture_fps_vals), index_fps, nullptr, 0.0f, 144.0f, ImVec2(0, 60));
        ImGui::SameLine();
        ImGui::Text("当前：%.1f | 平均：%.1f", current_fps, avg_fps_cached);
        OverlayUI::EndSection();
    }

    int latestWidth = 0;
    int latestHeight = 0;
    size_t queueDepth = 0;
    {
        std::lock_guard<std::mutex> lk(frameMutex);
        if (!latestFrame.empty())
        {
            latestWidth = latestFrame.cols;
            latestHeight = latestFrame.rows;
        }
        queueDepth = frameQueue.size();
    }

    const int captureFpsLimit = std::max(0, config.capture_fps);
    const float currentFrameTimeMs = (current_fps > 0.01f) ? (1000.0f / current_fps) : 0.0f;
    const float avgFrameTimeMs = (avg_fps_cached > 0.01f) ? (1000.0f / avg_fps_cached) : 0.0f;

    std::string captureSource = "未知";
    if (config.capture_method == "duplication_api")
    {
        captureSource = "显示器 " + std::to_string(std::max(0, config.monitor_idx) + 1);
    }
    else if (config.capture_method == "winrt")
    {
        if (config.capture_target == "window")
        {
            captureSource = config.capture_window_title.empty()
                ? "窗口目标为空"
                : "窗口：" + config.capture_window_title;
        }
        else
        {
            captureSource = "显示器 " + std::to_string(std::max(0, config.monitor_idx) + 1);
        }
    }
    else if (config.capture_method == "virtual_camera")
    {
        captureSource =
            "摄像头：" + config.virtual_camera_name + "（" +
            std::to_string(config.virtual_camera_width) + "x" +
            std::to_string(config.virtual_camera_heigth) + "）";
    }
    else if (config.capture_method == "udp_capture")
    {
        captureSource = "UDP " + config.udp_ip + ":" + std::to_string(config.udp_port);
    }

    if (OverlayUI::BeginSection("捕获详情", "stats_section_capture_details"))
    {
        ImGui::Text("捕获方式：%s", GetCaptureMethodLabel(config.capture_method));
        ImGui::Text("推理后端：%s", GetBackendLabel(config.backend));
        ImGui::TextWrapped("来源：%s", captureSource.c_str());

        if (screenWidth > 0 && screenHeight > 0)
            ImGui::Text("桌面分辨率：%dx%d", screenWidth, screenHeight);
        else
            ImGui::TextDisabled("桌面分辨率：无");

        if (latestWidth > 0 && latestHeight > 0)
            ImGui::Text("最近帧尺寸：%dx%d", latestWidth, latestHeight);
        else
            ImGui::TextDisabled("最近帧尺寸：无");

        ImGui::Text("检测分辨率：%d", config.detection_resolution);
        if (captureFpsLimit > 0)
            ImGui::Text("捕获 FPS 限制：%d", captureFpsLimit);
        else
            ImGui::Text("捕获 FPS 限制：不限");

        if (currentFrameTimeMs > 0.0f || avgFrameTimeMs > 0.0f)
            ImGui::Text("帧耗时：当前 %.2f ms | 平均 %.2f ms", currentFrameTimeMs, avgFrameTimeMs);
        else
            ImGui::TextDisabled("帧耗时：无");

        ImGui::Text("帧队列深度：%d", static_cast<int>(queueDepth));
        ImGui::Text("圆形遮罩：%s", config.circle_mask ? "开启" : "关闭");

#ifdef USE_CUDA
        if (config.backend == "TRT")
        {
            const bool depthMaskEnabled = config.depth_inference_enabled && config.depth_mask_enabled;
            const bool canUseCudaCapture = (config.capture_method == "duplication_api");
            const bool directCaptureActive =
                canUseCudaCapture &&
                config.capture_use_cuda &&
                !config.circle_mask &&
                !depthMaskEnabled;

            std::string directCaptureStatus;
            if (!canUseCudaCapture)
                directCaptureStatus = "不可用（需要 duplication_api）";
            else if (!config.capture_use_cuda)
                directCaptureStatus = "已被用户关闭";
            else if (config.circle_mask)
                directCaptureStatus = "CPU 回退（已开启圆形遮罩）";
            else if (depthMaskEnabled)
                directCaptureStatus = "CPU 回退（已开启深度遮罩）";
            else
                directCaptureStatus = "运行中";

            ImGui::Separator();
            ImGui::Text("CUDA 直连捕获：%s", config.capture_use_cuda ? "开启" : "关闭");
            ImGui::Text("深度遮罩：%s", depthMaskEnabled ? "开启" : "关闭");
            ImGui::Text("捕获管线：%s", directCaptureActive ? "GPU 直连路径" : "CPU 回读路径");

            if (directCaptureActive)
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.35f, 1.0f, 0.45f, 1.0f));
            else
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.78f, 0.28f, 1.0f));
            ImGui::TextWrapped("直连捕获状态：%s", directCaptureStatus.c_str());
            ImGui::PopStyleColor();
        }
#endif

        OverlayUI::EndSection();
    }
}

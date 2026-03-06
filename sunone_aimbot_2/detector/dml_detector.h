#ifndef DIRECTML_DETECTOR_H
#define DIRECTML_DETECTOR_H

#include <onnxruntime_cxx_api.h>
#include <opencv2/opencv.hpp>
#include <mutex>

#include "postProcess.h"

class DirectMLDetector
{
public:
    DirectMLDetector();
    DirectMLDetector(const std::string& model_path);
    ~DirectMLDetector();

    std::vector<Detection> detect(const cv::Mat& input_frame);
    std::vector<std::vector<Detection>> detectBatch(const std::vector<cv::Mat>& frames);

    void dmlInferenceThread();
    void processFrame(const cv::Mat& frame);
    bool loadModel(const std::string& model_path);
    bool hasLoadedModel() const noexcept { return model_loaded.load(); }

    int getNumberOfClasses();

    std::chrono::duration<double, std::milli> lastInferenceTimeDML;
    std::chrono::duration<double, std::milli> lastPreprocessTimeDML;
    std::chrono::duration<double, std::milli> lastCopyTimeDML;
    std::chrono::duration<double, std::milli> lastPostprocessTimeDML;
    std::chrono::duration<double, std::milli> lastNmsTimeDML;

    std::condition_variable inferenceCV;
    std::atomic<bool> shouldExit = false;

private:
    Ort::Env env;
    Ort::Session session{ nullptr };
    Ort::SessionOptions session_options;
    Ort::AllocatorWithDefaultOptions allocator;

    std::string input_name;
    std::string output_name;
    std::vector<int64_t> input_shape;

    std::mutex inferenceMutex;
    cv::Mat currentFrame;
    bool frameReady = false;
    std::atomic<bool> model_loaded = false;

    bool initializeModel(const std::string& model_path);
    void clearModelState();
    Ort::MemoryInfo memory_info;
};

#endif // DIRECTML_DETECTOR_H

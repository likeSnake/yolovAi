#ifndef SUNONE_AIMBOT_2_H
#define SUNONE_AIMBOT_2_H

#ifdef _MSC_VER
#pragma execution_character_set("utf-8")
#endif

#include "config.h"
#ifdef USE_CUDA
#include "trt_detector.h"
#endif
#include "dml_detector.h"
#include "mouse.h"
#include "Arduino.h"
#include "detection_buffer.h"
#include "KmboxNetConnection.h"
#include "KmboxAConnection.h"
#include "Makcu.h"
#include <mutex>

extern Config config;
#ifdef USE_CUDA
extern TrtDetector trt_detector;
#endif
extern DirectMLDetector* dml_detector;
extern DetectionBuffer detectionBuffer;
extern MouseThread* globalMouseThread;
extern Arduino* arduinoSerial;
extern KmboxNetConnection* kmboxNetSerial;
extern KmboxAConnection* kmboxASerial;
extern MakcuConnection* makcuSerial;
extern std::atomic<bool> input_method_changed;
extern std::atomic<bool> aiming;
extern std::atomic<bool> shooting;
extern std::atomic<bool> zooming;
extern std::atomic<bool> inferenceEnabled;
extern std::atomic<bool> inferenceReady;
extern std::mutex configMutex;

void ClearDetectionBufferState();
std::string GetInferenceWarning();
std::string GetInputWarning();
void SetInferenceWarningState(const std::string& message);
void ClearInferenceWarningState();
void WakeDetectorThreads();

#endif // SUNONE_AIMBOT_2_H

#ifndef MOUSE_H
#define MOUSE_H

#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <mutex>
#include <atomic>
#include <chrono>
#include <vector>
#include <utility>
#include <queue>
#include <thread>
#include <condition_variable>
#include <deque>
#include <random>
#include <array>

#include "AimbotTarget.h"
#include "Arduino.h"
#include "KmboxAConnection.h"
#include "KmboxNetConnection.h"
#include "Makcu.h"
#include "ghub.h"

class MouseThread
{
private:
    using Clock = std::chrono::steady_clock;

    double screen_width;
    double screen_height;
    double prediction_interval;
    double fov_x;
    double fov_y;
    double max_distance;
    double min_speed_multiplier;
    double max_speed_multiplier;
    double center_x;
    double center_y;
    bool   auto_shoot;
    float  bScope_multiplier;
    int    auto_shoot_delay_index;
    int    auto_shoot_lock_counter = 0;
    float  auto_shoot_first_delay_ms;
    float  auto_shoot_hold_ms;
    float  auto_shoot_interval_ms;
    bool   auto_quick_stop;
    Clock::time_point auto_shoot_first_ready_time{};
    Clock::time_point auto_shoot_release_time{};
    Clock::time_point auto_shoot_next_press_time{};
    bool   auto_shoot_sequence_armed = false;
    bool   auto_shoot_quick_stop_applied = false;
    std::array<bool, 4> auto_shoot_masked_movement_keys{};

    double prev_x, prev_y;
    double prev_velocity_x, prev_velocity_y;
    Clock::time_point prev_time;
    Clock::time_point last_target_time;
    std::atomic<bool> target_detected{ false };
    std::atomic<bool> mouse_pressed{ false };

    Arduino* arduino;
    KmboxAConnection* kmbox_a;
    KmboxNetConnection* kmbox_net;
    MakcuConnection* makcu;
    GhubMouse* gHub;

    void sendMovementToDriver(int dx, int dy);

    struct Move
    {
        int dx = 0;
        int dy = 0;
        Clock::time_point due{};
    };

    std::deque<Move>              moveQueue;
    std::mutex                    queueMtx;
    std::condition_variable       queueCv;
    const size_t                  queueLimit = 64;
    std::thread                   moveWorker;
    std::atomic<bool>             workerStop{ false };

    std::vector<std::pair<double, double>> futurePositions;
    std::mutex                    futurePositionsMutex;

    void moveWorkerLoop();
    void queueMove(int dx, int dy);
    void scheduleMoveLocked(int dx, int dy, const Clock::time_point& due);
    void clearQueuedMovesLocked(bool resetWindState, bool resetHumanState);

    bool   wind_mouse_enabled = true;
    double wind_G, wind_W, wind_M, wind_D;
    void   windMouseMoveRelative(int dx, int dy);
    void   resetWindState();
    void   appendWindDebugStep(int dx, int dy);
    void   pruneWindDebugTrailLocked(const std::chrono::steady_clock::time_point& now);

    struct WindDebugPoint
    {
        double x = 0.0;
        double y = 0.0;
        std::chrono::steady_clock::time_point t{};
    };

    // Persistent wind state to avoid per-frame "reset" feel.
    double windCarryX = 0.0;
    double windCarryY = 0.0;
    double windVelX = 0.0;
    double windVelY = 0.0;
    double windNoiseX = 0.0;
    double windNoiseY = 0.0;
    double windFracX = 0.0;
    double windFracY = 0.0;
    double windPatternX = 0.0;
    double windPatternY = 0.0;
    double windPatternPhaseA = 0.0;
    double windPatternPhaseB = 0.0;
    double windPatternRateA = 0.0;
    double windPatternRateB = 0.0;
    std::mt19937 windRng{ std::random_device{}() };

    std::deque<WindDebugPoint> windDebugTrail;
    std::mutex                             windDebugTrailMutex;
    double                                 windDebugCursorX = 0.0;
    double                                 windDebugCursorY = 0.0;

    bool   human_mouse_enabled = false;
    double human_reaction_base_ms = 0.0;
    double human_reaction_jitter_ms = 0.0;
    double human_step_interval_ms = 0.0;
    double human_step_jitter_ms = 0.0;
    double human_burst_min_ms = 0.0;
    double human_burst_max_ms = 0.0;
    double human_curve_strength = 0.0;
    double human_overshoot_probability = 0.0;
    double human_overshoot_ratio = 0.0;
    Clock::time_point humanReactionUntil{};
    std::mt19937 humanRng{ std::random_device{}() };

    void   resetHumanState();
    double sampleHumanStepDelayMs(double distanceNorm);
    void   queueHumanizedBurst(int dx, int dy, bool allowReactionDelay);
    double estimateCaptureDelaySeconds();
    double estimateInferenceDelaySeconds();
    double estimateDispatchDelaySeconds();
    double estimatePipelineLeadSeconds();
    std::pair<double, double> predict_position_from_velocity(
        double target_x,
        double target_y,
        double velocity_x,
        double velocity_y);

    std::pair<double, double> calc_movement(double target_x, double target_y, double targetSpeedPxPerSec = 0.0);
    double calculate_speed_multiplier(double distance);
    void pressMouseButtonLocked();
    void releaseMouseButtonLocked();
    void releaseKeyboardKeyLocked(int virtualKey, int hidKey);
    void applyQuickStopMaskLocked();
    void clearQuickStopMaskLocked();
    void resetAutoShootStateLocked(bool resetDelayCounter);
    void updateAutoShootCycleLocked();
    void releaseMovementKeysLocked();

public:
    std::mutex input_method_mutex;

    MouseThread(
        int  resolution,
        int  fovX,
        int  fovY,
        double minSpeedMultiplier,
        double maxSpeedMultiplier,
        double predictionInterval,
        bool auto_shoot,
        float bScope_multiplier,
        int auto_shoot_delay_index,
        float auto_shoot_first_delay_ms,
        float auto_shoot_hold_ms,
        float auto_shoot_interval_ms,
        bool auto_quick_stop,
        Arduino* arduinoConnection = nullptr,
        GhubMouse* gHubMouse = nullptr,
        KmboxAConnection* Kmbox_A_Connection = nullptr,
        KmboxNetConnection* Kmbox_Net_Connection = nullptr,
        MakcuConnection* makcuConnection = nullptr
    );
    ~MouseThread();

    void updateConfig(
        int resolution,
        int fovX,
        int fovY,
        double minSpeedMultiplier,
        double maxSpeedMultiplier,
        double predictionInterval,
        bool auto_shoot,
        float bScope_multiplier,
        int auto_shoot_delay_index,
        float auto_shoot_first_delay_ms,
        float auto_shoot_hold_ms,
        float auto_shoot_interval_ms,
        bool auto_quick_stop
    );

    void moveMousePivot(
        double pivotX,
        double pivotY,
        double trackedVelocityX,
        double trackedVelocityY,
        bool useTrackedVelocity,
        bool observedThisFrame);
    void clearQueuedMoves();
    std::pair<double, double> predict_target_position(double target_x, double target_y);
    void moveMouse(const AimbotTarget& target);
    void tickAutoShoot();
    void pressMouse(const AimbotTarget& target);
    void releaseMouse();
    void resetPrediction();
    void checkAndResetPredictions();
    bool check_target_in_scope(double target_x, double target_y,
        double target_w, double target_h, double reduction_factor);

    std::vector<std::pair<double, double>> predictFuturePositions(double pivotX, double pivotY, int frames);
    void storeFuturePositions(const std::vector<std::pair<double, double>>& positions);
    void clearFuturePositions();
    std::vector<std::pair<double, double>> getFuturePositions();
    void clearWindDebugTrail();
    std::vector<std::pair<double, double>> getWindDebugTrail();

    void setArduinoConnection(Arduino* newArduino);
    void setKmboxAConnection(KmboxAConnection* newKmbox_a);
    void setKmboxNetConnection(KmboxNetConnection* newKmbox_net);
    void setMakcuConnection(MakcuConnection* newMakcu);
    void setGHubMouse(GhubMouse* newGHub);

    void setTargetDetected(bool detected) { target_detected.store(detected); }
    void setLastTargetTime(const std::chrono::steady_clock::time_point& t) { last_target_time = t; }
};

#endif // MOUSE_H

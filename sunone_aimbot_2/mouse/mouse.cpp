#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <cmath>
#include <algorithm>
#include <chrono>
#include <mutex>
#include <atomic>
#include <vector>
#include <iostream>
#include <random>
#include <array>

#include "mouse.h"
#include "capture.h"
#include "Arduino.h"
#include "sunone_aimbot_2.h"
#include "ghub.h"
#include "kmbox_net/HidTable.h"

namespace
{
double clamp01(double value)
{
    return std::clamp(value, 0.0, 1.0);
}

double minJerkProgress(double t)
{
    t = clamp01(t);
    return t * t * t * (10.0 + t * (-15.0 + 6.0 * t));
}

double normalizedTrackingSpeed(double targetSpeedPxPerSec, double resolution)
{
    if (!std::isfinite(targetSpeedPxPerSec) || targetSpeedPxPerSec <= 0.0)
    {
        return 0.0;
    }

    const double engageSpeed = std::max(60.0, resolution * 0.35);
    const double fullSpeed = std::max(engageSpeed + 1.0, resolution * 2.50);
    return clamp01((targetSpeedPxPerSec - engageSpeed) / (fullSpeed - engageSpeed));
}

double movingTargetCorrectionFloor(double speedNorm)
{
    return 0.10 + 0.65 * clamp01(speedNorm);
}

double movingTargetGainBoost(double speedNorm)
{
    return 1.0 + 0.45 * clamp01(speedNorm);
}

double movingTargetFrameMoveBonus(double speedNorm, double baseMaxFrameMovePx)
{
    return std::max(12.0, baseMaxFrameMovePx * 0.80) * clamp01(speedNorm);
}

double trackedVelocityBlend(bool observedThisFrame)
{
    return observedThisFrame ? 0.72 : 0.92;
}

std::chrono::steady_clock::duration millisecondsToDuration(double ms)
{
    return std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double, std::milli>(std::max(0.0, ms)));
}
}

MouseThread::MouseThread(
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
    bool auto_quick_stop,
    Arduino* arduinoConnection,
    GhubMouse* gHubMouse,
    KmboxAConnection* Kmbox_A_Connection,
    KmboxNetConnection* Kmbox_Net_Connection,
    MakcuConnection* makcuConnection)
    : screen_width(resolution),
    screen_height(resolution),
    prediction_interval(predictionInterval),
    fov_x(fovX),
    fov_y(fovY),
    max_distance(std::hypot(resolution, resolution) / 2.0),
    min_speed_multiplier(minSpeedMultiplier),
    max_speed_multiplier(maxSpeedMultiplier),
    center_x(resolution / 2.0),
    center_y(resolution / 2.0),
    auto_shoot(auto_shoot),
    bScope_multiplier(bScope_multiplier),
    auto_shoot_delay_index(std::clamp(auto_shoot_delay_index, Config::kMinAutoShootDelayIndex, Config::kMaxAutoShootDelayIndex)),
    auto_shoot_first_delay_ms(std::clamp(auto_shoot_first_delay_ms, 0.0f, 1000.0f)),
    auto_shoot_hold_ms(std::clamp(auto_shoot_hold_ms, 0.0f, 1000.0f)),
    auto_shoot_interval_ms(std::clamp(auto_shoot_interval_ms, 0.0f, 1000.0f)),
    auto_quick_stop(auto_quick_stop),
    arduino(arduinoConnection),
    kmbox_a(Kmbox_A_Connection),
    kmbox_net(Kmbox_Net_Connection),
    makcu(makcuConnection),
    gHub(gHubMouse),

    prev_velocity_x(0.0),
    prev_velocity_y(0.0),
    prev_x(0.0),
    prev_y(0.0)
{
    prev_time = std::chrono::steady_clock::time_point();
    last_target_time = std::chrono::steady_clock::now();

    wind_mouse_enabled = config.wind_mouse_enabled;
    wind_G = config.wind_G;
    wind_W = config.wind_W;
    wind_M = config.wind_M;
    wind_D = config.wind_D;
    human_mouse_enabled = config.human_mouse_enabled;
    human_reaction_base_ms = config.human_reaction_base_ms;
    human_reaction_jitter_ms = config.human_reaction_jitter_ms;
    human_step_interval_ms = config.human_step_interval_ms;
    human_step_jitter_ms = config.human_step_jitter_ms;
    human_burst_min_ms = config.human_burst_min_ms;
    human_burst_max_ms = config.human_burst_max_ms;
    human_curve_strength = config.human_curve_strength;
    human_overshoot_probability = config.human_overshoot_probability;
    human_overshoot_ratio = config.human_overshoot_ratio;
    resetWindState();
    resetHumanState();
    clearWindDebugTrail();

    moveWorker = std::thread(&MouseThread::moveWorkerLoop, this);
}

void MouseThread::updateConfig(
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
)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);

    screen_width = screen_height = resolution;
    fov_x = fovX;  fov_y = fovY;
    min_speed_multiplier = minSpeedMultiplier;
    max_speed_multiplier = maxSpeedMultiplier;
    prediction_interval = predictionInterval;
    this->auto_shoot = auto_shoot;
    this->bScope_multiplier = bScope_multiplier;
    this->auto_shoot_delay_index = std::clamp(auto_shoot_delay_index, Config::kMinAutoShootDelayIndex, Config::kMaxAutoShootDelayIndex);
    this->auto_shoot_first_delay_ms = std::clamp(auto_shoot_first_delay_ms, 0.0f, 1000.0f);
    this->auto_shoot_hold_ms = std::clamp(auto_shoot_hold_ms, 0.0f, 1000.0f);
    this->auto_shoot_interval_ms = std::clamp(auto_shoot_interval_ms, 0.0f, 1000.0f);
    this->auto_quick_stop = auto_quick_stop;
    releaseMouseButtonLocked();
    resetAutoShootStateLocked(true);

    center_x = center_y = resolution / 2.0;
    max_distance = std::hypot(resolution, resolution) / 2.0;

    wind_mouse_enabled = config.wind_mouse_enabled;
    wind_G = config.wind_G; wind_W = config.wind_W;
    wind_M = config.wind_M; wind_D = config.wind_D;
    human_mouse_enabled = config.human_mouse_enabled;
    human_reaction_base_ms = config.human_reaction_base_ms;
    human_reaction_jitter_ms = config.human_reaction_jitter_ms;
    human_step_interval_ms = config.human_step_interval_ms;
    human_step_jitter_ms = config.human_step_jitter_ms;
    human_burst_min_ms = config.human_burst_min_ms;
    human_burst_max_ms = config.human_burst_max_ms;
    human_curve_strength = config.human_curve_strength;
    human_overshoot_probability = config.human_overshoot_probability;
    human_overshoot_ratio = config.human_overshoot_ratio;
    resetWindState();
    resetHumanState();
    clearWindDebugTrail();
}

MouseThread::~MouseThread()
{
    workerStop = true;
    queueCv.notify_all();
    if (moveWorker.joinable()) moveWorker.join();
}

void MouseThread::queueMove(int dx, int dy)
{
    if (dx == 0 && dy == 0)
    {
        return;
    }

    std::lock_guard lg(queueMtx);
    scheduleMoveLocked(dx, dy, Clock::now());
    queueCv.notify_one();
}

void MouseThread::moveWorkerLoop()
{
    try
    {
        while (!workerStop.load())
        {
            std::unique_lock ul(queueMtx);
            queueCv.wait(ul, [&] { return workerStop.load() || !moveQueue.empty(); });

            while (!workerStop.load() && !moveQueue.empty())
            {
                const auto due = moveQueue.front().due;
                if (Clock::now() < due)
                {
                    queueCv.wait_until(ul, due, [&] { return workerStop.load(); });
                    continue;
                }

                Move m = moveQueue.front();
                moveQueue.pop_front();
                ul.unlock();
                sendMovementToDriver(m.dx, m.dy);
                appendWindDebugStep(m.dx, m.dy);
                ul.lock();
            }
        }
    }
    catch (const std::exception& e)
    {
        std::cerr << "[Mouse] Move worker crashed: " << e.what() << std::endl;
    }
    catch (...)
    {
        std::cerr << "[Mouse] Move worker crashed: unknown exception." << std::endl;
    }
}

void MouseThread::scheduleMoveLocked(int dx, int dy, const Clock::time_point& due)
{
    if (dx == 0 && dy == 0)
    {
        return;
    }

    if (moveQueue.size() >= queueLimit)
    {
        moveQueue.pop_back();
    }

    auto scheduledDue = due;
    if (!moveQueue.empty() && scheduledDue < moveQueue.back().due)
    {
        scheduledDue = moveQueue.back().due;
    }

    moveQueue.push_back({ dx, dy, scheduledDue });
}

void MouseThread::clearQueuedMovesLocked(bool shouldResetWindState, bool shouldResetHumanState)
{
    moveQueue.clear();

    if (shouldResetWindState)
    {
        resetWindState();
    }

    if (shouldResetHumanState)
    {
        resetHumanState();
    }
}

void MouseThread::resetHumanState()
{
    humanReactionUntil = Clock::time_point{};
}

double MouseThread::sampleHumanStepDelayMs(double distanceNorm)
{
    const double norm = clamp01(distanceNorm);
    const double base = std::max(1.0, human_step_interval_ms) * (1.12 - 0.32 * norm);
    const double jitterSpan = std::max(0.0, human_step_jitter_ms);
    std::uniform_real_distribution<double> jitter(-jitterSpan, jitterSpan);
    return std::max(1.0, base + jitter(humanRng));
}

void MouseThread::queueHumanizedBurst(int dx, int dy, bool allowReactionDelay)
{
    if (dx == 0 && dy == 0)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(queueMtx);

    const auto now = Clock::now();
    if (humanReactionUntil.time_since_epoch().count() != 0 && now >= humanReactionUntil)
    {
        humanReactionUntil = Clock::time_point{};
    }

    if (allowReactionDelay && humanReactionUntil.time_since_epoch().count() == 0)
    {
        const double jitterSpan = std::max(0.0, human_reaction_jitter_ms);
        std::uniform_real_distribution<double> jitter(-jitterSpan, jitterSpan);
        const double reactionMs = std::max(0.0, human_reaction_base_ms + jitter(humanRng));
        humanReactionUntil = now + millisecondsToDuration(reactionMs);
    }

    auto cursor = moveQueue.empty() ? now : std::max(now, moveQueue.back().due);
    if (humanReactionUntil.time_since_epoch().count() != 0 && humanReactionUntil > cursor)
    {
        cursor = humanReactionUntil;
    }

    const double dist = std::hypot(static_cast<double>(dx), static_cast<double>(dy));
    const double distNorm = clamp01(dist / 30.0);
    const double minBurstMs = std::max(4.0, human_burst_min_ms);
    const double maxBurstMs = std::max(minBurstMs + 1.0, human_burst_max_ms);

    std::uniform_real_distribution<double> unit(0.0, 1.0);
    const double burstMs = std::clamp(
        (minBurstMs + (maxBurstMs - minBurstMs) * distNorm) * (0.85 + unit(humanRng) * 0.30),
        minBurstMs,
        maxBurstMs);

    int stepCount = std::clamp(
        static_cast<int>(std::round(burstMs / std::max(1.0, human_step_interval_ms))),
        2,
        8);
    if (dist < 2.0)
    {
        stepCount = 1;
    }

    const bool overshoot =
        dist > 6.0 &&
        unit(humanRng) < std::clamp(static_cast<double>(human_overshoot_probability), 0.0, 0.9);
    const double overshootRatio = overshoot
        ? std::clamp(static_cast<double>(human_overshoot_ratio) * (0.75 + unit(humanRng) * 0.75), 0.0, 0.35)
        : 0.0;

    const double targetDx = static_cast<double>(dx) * (1.0 + overshootRatio);
    const double targetDy = static_cast<double>(dy) * (1.0 + overshootRatio);

    double perpX = 0.0;
    double perpY = 0.0;
    if (dist > 1e-6)
    {
        perpX = -static_cast<double>(dy) / dist;
        perpY = static_cast<double>(dx) / dist;
    }

    const double lateralSign = (unit(humanRng) < 0.5) ? -1.0 : 1.0;
    double lateralAmp = human_curve_strength * dist * (0.35 + unit(humanRng) * 0.65) * lateralSign;
    if (dist < 2.0)
    {
        lateralAmp = 0.0;
    }

    int emittedX = 0;
    int emittedY = 0;
    for (int i = 1; i <= stepCount; ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(stepCount);
        const double progress = minJerkProgress(t);
        const double lateral = std::sin(t * 3.14159265358979323846) * lateralAmp;
        const double plannedX = targetDx * progress + perpX * lateral;
        const double plannedY = targetDy * progress + perpY * lateral;

        const int stepX = static_cast<int>(std::lround(plannedX)) - emittedX;
        const int stepY = static_cast<int>(std::lround(plannedY)) - emittedY;
        if (stepX == 0 && stepY == 0)
        {
            continue;
        }

        cursor += millisecondsToDuration(sampleHumanStepDelayMs(distNorm));
        scheduleMoveLocked(stepX, stepY, cursor);
        emittedX += stepX;
        emittedY += stepY;
    }

    const int correctionDx = dx - emittedX;
    const int correctionDy = dy - emittedY;
    if (correctionDx != 0 || correctionDy != 0)
    {
        const double correctionDist = std::hypot(static_cast<double>(correctionDx), static_cast<double>(correctionDy));
        const int correctionSteps = std::clamp(static_cast<int>(std::ceil(correctionDist / 2.0)), 1, 3);
        int correctionEmittedX = 0;
        int correctionEmittedY = 0;

        for (int i = 1; i <= correctionSteps; ++i)
        {
            const double t = static_cast<double>(i) / static_cast<double>(correctionSteps);
            const double progress = minJerkProgress(t);
            const int stepX = static_cast<int>(std::lround(correctionDx * progress)) - correctionEmittedX;
            const int stepY = static_cast<int>(std::lround(correctionDy * progress)) - correctionEmittedY;
            if (stepX == 0 && stepY == 0)
            {
                continue;
            }

            cursor += millisecondsToDuration(sampleHumanStepDelayMs(0.0));
            scheduleMoveLocked(stepX, stepY, cursor);
            correctionEmittedX += stepX;
            correctionEmittedY += stepY;
        }

        const int finalStepX = correctionDx - correctionEmittedX;
        const int finalStepY = correctionDy - correctionEmittedY;
        if (finalStepX != 0 || finalStepY != 0)
        {
            cursor += millisecondsToDuration(sampleHumanStepDelayMs(0.0));
            scheduleMoveLocked(finalStepX, finalStepY, cursor);
        }
    }

    queueCv.notify_one();
}

void MouseThread::windMouseMoveRelative(int dx, int dy)
{
    if (dx == 0 && dy == 0)
        return;

    windCarryX += static_cast<double>(dx);
    windCarryY += static_cast<double>(dy);

    const double baseG = std::clamp(wind_G, 0.05, 50.0);
    const double baseW = std::clamp(wind_W, 0.0, 80.0);
    const double baseM = std::max(1.0, wind_M);
    const double baseD = std::max(1.0, wind_D);

    std::uniform_real_distribution<double> noiseDist(-1.0, 1.0);
    std::uniform_real_distribution<double> clipDist(0.55, 1.0);
    constexpr double twoPi = 6.28318530717958647692;

    const double carryMag = std::hypot(windCarryX, windCarryY);
    const int maxSubsteps = std::clamp(static_cast<int>(carryMag * 0.24) + 1, 1, 5);
    auto cursor = Clock::now();
    if (human_mouse_enabled)
    {
        std::lock_guard<std::mutex> lock(queueMtx);
        if (!moveQueue.empty())
        {
            cursor = std::max(cursor, moveQueue.back().due);
        }
        if (humanReactionUntil.time_since_epoch().count() != 0 && humanReactionUntil > cursor)
        {
            cursor = humanReactionUntil;
        }
    }

    for (int i = 0; i < maxSubsteps; ++i)
    {
        const double dist = std::hypot(windCarryX, windCarryY);
        const double velMag = std::hypot(windVelX, windVelY);

        if (dist < 0.20 && velMag < 0.12)
            break;

        const double normDist = std::clamp(dist / baseD, 0.0, 1.0);
        const double pullGain = baseG * (0.25 + 0.75 * normDist);
        const double noiseAmp = baseW * (0.15 + 0.85 * normDist);

        double pullX = 0.0;
        double pullY = 0.0;
        if (dist > 1e-8)
        {
            pullX = windCarryX / dist * pullGain;
            pullY = windCarryY / dist * pullGain;
        }

        windPatternRateA = std::clamp(windPatternRateA + noiseDist(windRng) * 0.004, 0.025, 0.280);
        windPatternRateB = std::clamp(windPatternRateB + noiseDist(windRng) * 0.004, 0.025, 0.280);

        const double stepTempo = 0.20 + 0.95 * normDist;
        windPatternPhaseA += windPatternRateA * stepTempo;
        windPatternPhaseB += windPatternRateB * stepTempo;
        if (windPatternPhaseA > twoPi) windPatternPhaseA = std::fmod(windPatternPhaseA, twoPi);
        if (windPatternPhaseB > twoPi) windPatternPhaseB = std::fmod(windPatternPhaseB, twoPi);

        const double oscAX = std::sin(windPatternPhaseA);
        const double oscBX = std::sin(windPatternPhaseB + 1.61803398875);
        const double oscAY = std::cos(windPatternPhaseA * 0.79 + 0.35);
        const double oscBY = std::cos(windPatternPhaseB * 1.17 - 0.48);

        const double patternAmp = baseW * (0.05 + 0.55 * normDist);
        const double patternTargetX = (oscAX + 0.58 * oscBX) * patternAmp;
        const double patternTargetY = (oscAY + 0.58 * oscBY) * patternAmp;
        const double patternBlend = 0.12 + 0.20 * normDist;
        windPatternX = windPatternX * (1.0 - patternBlend) + patternTargetX * patternBlend;
        windPatternY = windPatternY * (1.0 - patternBlend) + patternTargetY * patternBlend;

        windNoiseX = windNoiseX * 0.72 + noiseDist(windRng) * noiseAmp * 0.28;
        windNoiseY = windNoiseY * 0.72 + noiseDist(windRng) * noiseAmp * 0.28;

        const double windForceX = windNoiseX + windPatternX * 0.42;
        const double windForceY = windNoiseY + windPatternY * 0.42;

        const double drag = 0.82 + (1.0 - normDist) * 0.10;
        windVelX = windVelX * drag + pullX + windForceX;
        windVelY = windVelY * drag + pullY + windForceY;

        const double vCap = std::max(0.65, baseM * (0.30 + 0.70 * normDist));
        const double newVelMag = std::hypot(windVelX, windVelY);
        if (newVelMag > vCap)
        {
            const double clip = vCap * clipDist(windRng);
            windVelX = (windVelX / newVelMag) * clip;
            windVelY = (windVelY / newVelMag) * clip;
        }

        windFracX += windVelX;
        windFracY += windVelY;

        int stepX = static_cast<int>(std::round(windFracX));
        int stepY = static_cast<int>(std::round(windFracY));
        if (stepX == 0 && stepY == 0)
            continue;

        windFracX -= static_cast<double>(stepX);
        windFracY -= static_cast<double>(stepY);
        windCarryX -= static_cast<double>(stepX);
        windCarryY -= static_cast<double>(stepY);

        if (human_mouse_enabled)
        {
            cursor += millisecondsToDuration(sampleHumanStepDelayMs(normDist));
            std::lock_guard<std::mutex> lock(queueMtx);
            scheduleMoveLocked(stepX, stepY, cursor);
            queueCv.notify_one();
        }
        else
        {
            queueMove(stepX, stepY);
        }
    }

    const double carryCap = 120.0;
    const double finalCarryMag = std::hypot(windCarryX, windCarryY);
    if (finalCarryMag > carryCap)
    {
        const double s = carryCap / finalCarryMag;
        windCarryX *= s;
        windCarryY *= s;
    }
}

void MouseThread::resetWindState()
{
    constexpr double twoPi = 6.28318530717958647692;
    std::uniform_real_distribution<double> phaseDist(0.0, twoPi);
    std::uniform_real_distribution<double> rateDist(0.04, 0.16);

    windCarryX = 0.0;
    windCarryY = 0.0;
    windVelX = 0.0;
    windVelY = 0.0;
    windNoiseX = 0.0;
    windNoiseY = 0.0;
    windFracX = 0.0;
    windFracY = 0.0;
    windPatternX = 0.0;
    windPatternY = 0.0;
    windPatternPhaseA = phaseDist(windRng);
    windPatternPhaseB = phaseDist(windRng);
    windPatternRateA = rateDist(windRng);
    windPatternRateB = rateDist(windRng);
}

void MouseThread::appendWindDebugStep(int dx, int dy)
{
    if (dx == 0 && dy == 0)
        return;

    double deltaPxX = static_cast<double>(dx);
    double deltaPxY = static_cast<double>(dy);

    {
        std::lock_guard<std::mutex> cfgLock(configMutex);
        const Config::GameProfile* gpPtr = nullptr;

        auto activeIt = config.game_profiles.find(config.active_game);
        if (activeIt != config.game_profiles.end())
            gpPtr = &activeIt->second;
        else
        {
            auto unifiedIt = config.game_profiles.find("UNIFIED");
            if (unifiedIt != config.game_profiles.end())
                gpPtr = &unifiedIt->second;
        }

        if (gpPtr && gpPtr->sens != 0.0 && gpPtr->yaw != 0.0 && gpPtr->pitch != 0.0)
        {
            const double fovNow = std::max(1.0, fov_x);
            const double fovScale = (gpPtr->fovScaled && gpPtr->baseFOV > 1.0) ? (fovNow / gpPtr->baseFOV) : 1.0;
            const double degX = static_cast<double>(dx) * gpPtr->sens * gpPtr->yaw * fovScale;
            const double degY = static_cast<double>(dy) * gpPtr->sens * gpPtr->pitch * fovScale;

            const double degPerPxX = fov_x / std::max(1.0, screen_width);
            const double degPerPxY = fov_y / std::max(1.0, screen_height);

            if (std::abs(degPerPxX) > 1e-8 && std::abs(degPerPxY) > 1e-8)
            {
                deltaPxX = degX / degPerPxX;
                deltaPxY = degY / degPerPxY;
            }
        }
    }

    std::lock_guard<std::mutex> lock(windDebugTrailMutex);
    const auto now = std::chrono::steady_clock::now();
    pruneWindDebugTrailLocked(now);

    if (windDebugTrail.empty())
    {
        windDebugCursorX = center_x;
        windDebugCursorY = center_y;
        windDebugTrail.push_back({ windDebugCursorX, windDebugCursorY, now });
    }

    windDebugCursorX += deltaPxX;
    windDebugCursorY += deltaPxY;
    windDebugTrail.push_back({ windDebugCursorX, windDebugCursorY, now });

    constexpr size_t maxTrailPoints = 220;
    while (windDebugTrail.size() > maxTrailPoints)
        windDebugTrail.pop_front();
}

void MouseThread::pruneWindDebugTrailLocked(const std::chrono::steady_clock::time_point& now)
{
    constexpr auto windTrailLifetime = std::chrono::milliseconds(900);
    while (!windDebugTrail.empty() && (now - windDebugTrail.front().t) > windTrailLifetime)
        windDebugTrail.pop_front();
}

std::pair<double, double> MouseThread::predict_target_position(double target_x, double target_y)
{
    auto current_time = std::chrono::steady_clock::now();

    if (prev_time.time_since_epoch().count() == 0 || !target_detected.load())
    {
        prev_time = current_time;
        prev_x = target_x;
        prev_y = target_y;
        prev_velocity_x = 0.0;
        prev_velocity_y = 0.0;
        return { target_x, target_y };
    }

    double dt = std::chrono::duration<double>(current_time - prev_time).count();
    if (dt < 1e-8) dt = 1e-8;

    double vx = (target_x - prev_x) / dt;
    double vy = (target_y - prev_y) / dt;

    vx = std::clamp(vx, -20000.0, 20000.0);
    vy = std::clamp(vy, -20000.0, 20000.0);

    prev_time = current_time;
    prev_x = target_x;
    prev_y = target_y;
    prev_velocity_x = vx;
    prev_velocity_y = vy;

    return predict_position_from_velocity(target_x, target_y, vx, vy);
}

double MouseThread::estimateCaptureDelaySeconds()
{
    const double fps = static_cast<double>(captureFps.load());
    if (!std::isfinite(fps) || fps <= 1e-6)
    {
        return 0.0;
    }

    const double frameSeconds = 1.0 / fps;
    return std::clamp(frameSeconds * 0.5, 0.0, 0.05);
}

double MouseThread::estimateInferenceDelaySeconds()
{
    double delayMs = 0.0;
    if (inferenceReady.load())
    {
        if (config.backend == "DML")
        {
            if (dml_detector)
            {
                delayMs = dml_detector->lastInferenceTimeDML.count();
            }
        }
#ifdef USE_CUDA
        else
        {
            delayMs = trt_detector.lastInferenceTime.count();
        }
#endif
    }

    if (!std::isfinite(delayMs))
    {
        delayMs = 0.0;
    }

    return std::clamp(delayMs * 0.001, 0.0, 0.12);
}

double MouseThread::estimateDispatchDelaySeconds()
{
    const auto now = Clock::now();
    double queueDelaySeconds = 0.0;

    {
        std::lock_guard<std::mutex> lock(queueMtx);
        if (!moveQueue.empty() && moveQueue.front().due > now)
        {
            queueDelaySeconds = std::chrono::duration<double>(moveQueue.front().due - now).count();
        }

        if (humanReactionUntil.time_since_epoch().count() != 0 && humanReactionUntil > now)
        {
            queueDelaySeconds = std::max(
                queueDelaySeconds,
                std::chrono::duration<double>(humanReactionUntil - now).count());
        }
    }

    double baseInputDelaySeconds = 0.002;
    if (human_mouse_enabled)
    {
        baseInputDelaySeconds = std::max(
            baseInputDelaySeconds,
            std::min(std::max(1.0, human_step_interval_ms) * 0.0005, 0.010));
    }

    return std::clamp(queueDelaySeconds + baseInputDelaySeconds, 0.0, 0.15);
}

double MouseThread::estimatePipelineLeadSeconds()
{
    const double totalLead = std::max(0.0, prediction_interval)
        + estimateCaptureDelaySeconds()
        + estimateInferenceDelaySeconds()
        + estimateDispatchDelaySeconds();
    return std::clamp(totalLead, 0.0, 0.25);
}

std::pair<double, double> MouseThread::predict_position_from_velocity(
    double target_x,
    double target_y,
    double velocity_x,
    double velocity_y)
{
    const double vx = std::clamp(velocity_x, -20000.0, 20000.0);
    const double vy = std::clamp(velocity_y, -20000.0, 20000.0);
    double leadSeconds = std::max(0.0, prediction_interval) + 0.002;
    if (config.moving_target_assist_enabled)
    {
        leadSeconds = estimatePipelineLeadSeconds();
    }
    return {
        target_x + vx * leadSeconds,
        target_y + vy * leadSeconds
    };
}

void MouseThread::sendMovementToDriver(int dx, int dy)
{
    if (dx == 0 && dy == 0)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(input_method_mutex);

    if (kmbox_net)
    {
        kmbox_net->move(dx, dy);
    }
    else if (kmbox_a)
    {
        kmbox_a->move(dx, dy);
    }
    else if (makcu)
    {
        makcu->move(dx, dy);
    }
    else if (arduino)
    {
        arduino->move(dx, dy);
    }
    else if (gHub)
    {
        gHub->mouse_xy(dx, dy);
    }
    else
    {
        INPUT in{ 0 };
        in.type = INPUT_MOUSE;
        in.mi.dx = dx;  in.mi.dy = dy;
        in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_VIRTUALDESK;
        SendInput(1, &in, sizeof(INPUT));
    }
}

std::pair<double, double> MouseThread::calc_movement(double tx, double ty, double targetSpeedPxPerSec)
{
    double offx = tx - center_x;
    double offy = ty - center_y;
    double dist = std::hypot(offx, offy);
    double speed = calculate_speed_multiplier(dist);

    double degPerPxX = fov_x / screen_width;
    double degPerPxY = fov_y / screen_height;

    double corr = 1.0;
    double fps = static_cast<double>(captureFps.load());
    if (fps > 30.0) corr = 30.0 / fps;

    double movePxScale = speed * corr;
    double extraFrameMovePx = 0.0;
    if (config.moving_target_assist_enabled)
    {
        const double speedNorm = normalizedTrackingSpeed(targetSpeedPxPerSec, screen_width);
        corr = std::max(corr, movingTargetCorrectionFloor(speedNorm));
        const double gainBoost = movingTargetGainBoost(speedNorm);
        movePxScale = speed * corr * gainBoost;
        extraFrameMovePx = movingTargetFrameMoveBonus(
            speedNorm,
            static_cast<double>(config.currentMaxFrameMovePx()));
    }

    double movePxX = offx * movePxScale;
    double movePxY = offy * movePxScale;
    config.clampControlFrameMove(movePxX, movePxY, extraFrameMovePx);

    const double mmx = movePxX * degPerPxX;
    const double mmy = movePxY * degPerPxY;
    return config.degToCounts(mmx, mmy, fov_x);
}

double MouseThread::calculate_speed_multiplier(double distance)
{
    if (distance < config.snapRadius)
        return min_speed_multiplier * config.snapBoostFactor;

    if (distance < config.nearRadius)
    {
        double t = distance / config.nearRadius;
        double curve = 1.0 - std::pow(1.0 - t, config.speedCurveExponent);
        return min_speed_multiplier +
            (max_speed_multiplier - min_speed_multiplier) * curve;
    }

    double norm = std::clamp(distance / max_distance, 0.0, 1.0);
    return min_speed_multiplier +
        (max_speed_multiplier - min_speed_multiplier) * norm;
}

bool MouseThread::check_target_in_scope(double target_x, double target_y, double target_w, double target_h, double reduction_factor)
{
    double center_target_x = target_x + target_w / 2.0;
    double center_target_y = target_y + target_h / 2.0;

    double reduced_w = target_w * (reduction_factor / 2.0);
    double reduced_h = target_h * (reduction_factor / 2.0);

    double x1 = center_target_x - reduced_w;
    double x2 = center_target_x + reduced_w;
    double y1 = center_target_y - reduced_h;
    double y2 = center_target_y + reduced_h;

    return (center_x > x1 && center_x < x2 && center_y > y1 && center_y < y2);
}

void MouseThread::moveMouse(const AimbotTarget& target)
{
    std::lock_guard lg(input_method_mutex);

    auto predicted = predict_target_position(
        target.x + target.w / 2.0,
        target.y + target.h / 2.0);

    auto mv = calc_movement(predicted.first, predicted.second);
    const int mx = static_cast<int>(mv.first);
    const int my = static_cast<int>(mv.second);

    if (human_mouse_enabled)
    {
        std::lock_guard<std::mutex> lock(queueMtx);
        clearQueuedMovesLocked(false, false);
    }

    if (wind_mouse_enabled)
    {
        windMouseMoveRelative(mx, my);
    }
    else if (human_mouse_enabled)
    {
        queueHumanizedBurst(mx, my, false);
    }
    else
    {
        queueMove(mx, my);
    }
}

void MouseThread::moveMousePivot(
    double pivotX,
    double pivotY,
    double trackedVelocityX,
    double trackedVelocityY,
    bool useTrackedVelocity,
    bool observedThisFrame)
{
    std::lock_guard lg(input_method_mutex);

    auto current_time = std::chrono::steady_clock::now();

    if (prev_time.time_since_epoch().count() == 0 || !target_detected.load())
    {
        prev_time = current_time;
        prev_x = pivotX; prev_y = pivotY;
        prev_velocity_x = prev_velocity_y = 0.0;

        auto m0 = calc_movement(pivotX, pivotY);
        const int mx0 = static_cast<int>(m0.first);
        const int my0 = static_cast<int>(m0.second);

        if (human_mouse_enabled)
        {
            std::lock_guard<std::mutex> lock(queueMtx);
            clearQueuedMovesLocked(false, false);
            if (wind_mouse_enabled)
            {
                const auto now = Clock::now();
                const double jitterSpan = std::max(0.0, human_reaction_jitter_ms);
                std::uniform_real_distribution<double> jitter(-jitterSpan, jitterSpan);
                humanReactionUntil = now + millisecondsToDuration(
                    std::max(0.0, human_reaction_base_ms + jitter(humanRng)));
            }
        }

        if (wind_mouse_enabled)
            windMouseMoveRelative(mx0, my0);
        else if (human_mouse_enabled)
            queueHumanizedBurst(mx0, my0, true);
        else
            queueMove(mx0, my0);
        return;
    }

    double dt = std::chrono::duration<double>(current_time - prev_time).count();
    prev_time = current_time;
    dt = std::max(dt, 1e-8);

    double vx = std::clamp((pivotX - prev_x) / dt, -20000.0, 20000.0);
    double vy = std::clamp((pivotY - prev_y) / dt, -20000.0, 20000.0);
    prev_x = pivotX; prev_y = pivotY;

    double fusedVx = vx;
    double fusedVy = vy;
    const bool useEnhancedTracking = config.moving_target_assist_enabled && useTrackedVelocity;
    const double trackedVelocitySpeed = std::hypot(trackedVelocityX, trackedVelocityY);
    if (useEnhancedTracking &&
        std::isfinite(trackedVelocityX) &&
        std::isfinite(trackedVelocityY) &&
        (trackedVelocitySpeed > 1.0 || !observedThisFrame))
    {
        const double clampedTrackedVx = std::clamp(trackedVelocityX, -20000.0, 20000.0);
        const double clampedTrackedVy = std::clamp(trackedVelocityY, -20000.0, 20000.0);
        const double blend = trackedVelocityBlend(observedThisFrame);
        fusedVx = vx * (1.0 - blend) + clampedTrackedVx * blend;
        fusedVy = vy * (1.0 - blend) + clampedTrackedVy * blend;
    }

    prev_velocity_x = fusedVx;
    prev_velocity_y = fusedVy;

    auto predicted = predict_position_from_velocity(pivotX, pivotY, fusedVx, fusedVy);
    const double trackedSpeedPxPerSec = useEnhancedTracking ? std::hypot(fusedVx, fusedVy) : 0.0;

    auto mv = calc_movement(predicted.first, predicted.second, trackedSpeedPxPerSec);
    int mx = static_cast<int>(mv.first);
    int my = static_cast<int>(mv.second);

    if (mx == 0 && my == 0)
    {
        if (human_mouse_enabled)
        {
            std::lock_guard<std::mutex> lock(queueMtx);
            clearQueuedMovesLocked(false, false);
        }
        return;
    }

    if (human_mouse_enabled)
    {
        std::lock_guard<std::mutex> lock(queueMtx);
        clearQueuedMovesLocked(false, false);
    }

    if (wind_mouse_enabled)
    {
        windMouseMoveRelative(mx, my);
    }
    else if (human_mouse_enabled)
    {
        queueHumanizedBurst(mx, my, false);
    }
    else
    {
        queueMove(mx, my);
    }
}

void MouseThread::clearQueuedMoves()
{
    std::lock_guard<std::mutex> lock(queueMtx);
    clearQueuedMovesLocked(true, true);
    queueCv.notify_all();
}

void MouseThread::pressMouseButtonLocked()
{
    if (mouse_pressed.load())
    {
        return;
    }

    if (kmbox_net)
    {
        kmbox_net->leftDown();
    }
    else if (kmbox_a)
    {
        kmbox_a->leftDown();
    }
    else if (makcu)
    {
        makcu->press(0);
    }
    else if (arduino)
    {
        arduino->press();
    }
    else if (gHub)
    {
        gHub->mouse_down();
    }
    else
    {
        INPUT input = { 0 };
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        SendInput(1, &input, sizeof(INPUT));
    }

    mouse_pressed = true;
}

void MouseThread::releaseMouseButtonLocked()
{
    if (!mouse_pressed.load())
    {
        return;
    }

    if (kmbox_net)
    {
        kmbox_net->leftUp();
    }
    else if (kmbox_a)
    {
        kmbox_a->leftUp();
    }
    else if (makcu)
    {
        makcu->release(0);
    }
    else if (arduino)
    {
        arduino->release();
    }
    else if (gHub)
    {
        gHub->mouse_up();
    }
    else
    {
        INPUT input = { 0 };
        input.type = INPUT_MOUSE;
        input.mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &input, sizeof(INPUT));
    }

    mouse_pressed = false;
}

void MouseThread::releaseKeyboardKeyLocked(int virtualKey, int hidKey)
{
    if (kmbox_net && kmbox_net->isOpen())
    {
        kmbox_net->keyUp(hidKey);
        return;
    }

    if (kmbox_a && kmbox_a->isOpen())
    {
        kmbox_a->keyUp(hidKey);
        return;
    }

    INPUT input{};
    input.type = INPUT_KEYBOARD;

    const UINT scanCode = MapVirtualKeyW(static_cast<UINT>(virtualKey), MAPVK_VK_TO_VSC);
    if (scanCode != 0)
    {
        input.ki.wScan = static_cast<WORD>(scanCode);
        input.ki.dwFlags = KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP;
    }
    else
    {
        input.ki.wVk = static_cast<WORD>(virtualKey);
        input.ki.dwFlags = KEYEVENTF_KEYUP;
    }

    SendInput(1, &input, sizeof(INPUT));
}

void MouseThread::applyQuickStopMaskLocked()
{
    if (!(kmbox_net && kmbox_net->isOpen()))
    {
        return;
    }

    constexpr std::array<int, 4> kHidKeys = { KEY_W, KEY_A, KEY_S, KEY_D };
    for (size_t i = 0; i < kHidKeys.size(); ++i)
    {
        if (auto_shoot_masked_movement_keys[i])
        {
            continue;
        }

        kmbox_net->maskKeyboard(static_cast<short>(kHidKeys[i]));
        auto_shoot_masked_movement_keys[i] = true;
    }
}

void MouseThread::clearQuickStopMaskLocked()
{
    if (!(kmbox_net && kmbox_net->isOpen()))
    {
        std::fill(auto_shoot_masked_movement_keys.begin(), auto_shoot_masked_movement_keys.end(), false);
        return;
    }

    constexpr std::array<int, 4> kHidKeys = { KEY_W, KEY_A, KEY_S, KEY_D };
    for (size_t i = 0; i < kHidKeys.size(); ++i)
    {
        if (!auto_shoot_masked_movement_keys[i])
        {
            continue;
        }

        kmbox_net->unmaskKeyboard(static_cast<short>(kHidKeys[i]));
        auto_shoot_masked_movement_keys[i] = false;
    }
}

void MouseThread::resetAutoShootStateLocked(bool resetDelayCounter)
{
    if (resetDelayCounter)
    {
        auto_shoot_lock_counter = 0;
    }

    clearQuickStopMaskLocked();
    auto_shoot_first_ready_time = Clock::time_point{};
    auto_shoot_release_time = Clock::time_point{};
    auto_shoot_next_press_time = Clock::time_point{};
    auto_shoot_sequence_armed = false;
    auto_shoot_quick_stop_applied = false;
}

void MouseThread::updateAutoShootCycleLocked()
{
    if (!mouse_pressed.load() || auto_shoot_hold_ms <= 0.0f)
    {
        return;
    }

    if (auto_shoot_release_time.time_since_epoch().count() == 0)
    {
        return;
    }

    const auto now = Clock::now();
    if (now < auto_shoot_release_time)
    {
        return;
    }

    releaseMouseButtonLocked();
    auto_shoot_release_time = Clock::time_point{};
    auto_shoot_next_press_time = now + millisecondsToDuration(auto_shoot_interval_ms);
}

void MouseThread::releaseMovementKeysLocked()
{
    constexpr std::array<int, 4> kVirtualKeys = { 'W', 'A', 'S', 'D' };
    constexpr std::array<int, 4> kHidKeys = { KEY_W, KEY_A, KEY_S, KEY_D };

    for (size_t i = 0; i < kVirtualKeys.size(); ++i)
    {
        releaseKeyboardKeyLocked(kVirtualKeys[i], kHidKeys[i]);
    }
}

void MouseThread::tickAutoShoot()
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    updateAutoShootCycleLocked();
}

void MouseThread::pressMouse(const AimbotTarget& target)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    const auto now = Clock::now();
    updateAutoShootCycleLocked();

    bool bScope = check_target_in_scope(target.x, target.y, target.w, target.h, bScope_multiplier);
    if (!bScope)
    {
        releaseMouseButtonLocked();
        resetAutoShootStateLocked(true);
        return;
    }

    if (mouse_pressed.load())
    {
        return;
    }

    auto_shoot_lock_counter = std::min(auto_shoot_lock_counter + 1, auto_shoot_delay_index);
    if (auto_shoot_lock_counter < auto_shoot_delay_index)
    {
        return;
    }

    if (!auto_shoot_sequence_armed)
    {
        auto_shoot_sequence_armed = true;
        auto_shoot_first_ready_time = now + millisecondsToDuration(auto_shoot_first_delay_ms);
    }

    if (auto_shoot_first_ready_time.time_since_epoch().count() != 0 &&
        now < auto_shoot_first_ready_time)
    {
        return;
    }

    if (auto_shoot_next_press_time.time_since_epoch().count() != 0 &&
        now < auto_shoot_next_press_time)
    {
        return;
    }

    if (auto_quick_stop && !auto_shoot_quick_stop_applied)
    {
        applyQuickStopMaskLocked();
        releaseMovementKeysLocked();
        auto_shoot_quick_stop_applied = true;
    }

    pressMouseButtonLocked();
    auto_shoot_next_press_time = Clock::time_point{};

    if (auto_shoot_hold_ms > 0.0f)
    {
        auto_shoot_release_time = now + millisecondsToDuration(auto_shoot_hold_ms);
    }
    else
    {
        auto_shoot_release_time = Clock::time_point{};
    }
}

void MouseThread::releaseMouse()
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    releaseMouseButtonLocked();
    resetAutoShootStateLocked(true);
}

void MouseThread::resetPrediction()
{
    clearQueuedMoves();
    {
        std::lock_guard<std::mutex> lock(input_method_mutex);
        releaseMouseButtonLocked();
        resetAutoShootStateLocked(true);
    }
    prev_time = std::chrono::steady_clock::time_point();
    prev_x = 0;
    prev_y = 0;
    prev_velocity_x = 0;
    prev_velocity_y = 0;
    target_detected.store(false);
}

void MouseThread::checkAndResetPredictions()
{
    auto current_time = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(current_time - last_target_time).count();

    if (elapsed > 0.5 && target_detected.load())
    {
        resetPrediction();
    }
}

std::vector<std::pair<double, double>> MouseThread::predictFuturePositions(double pivotX, double pivotY, int frames)
{
    std::vector<std::pair<double, double>> result;
    result.reserve(frames);

    const double fixedFps = 30.0;
    double frame_time = 1.0 / fixedFps;

    auto current_time = std::chrono::steady_clock::now();
    double dt = std::chrono::duration<double>(current_time - prev_time).count();

    if (prev_time.time_since_epoch().count() == 0 || dt > 0.5)
    {
        return result;
    }

    double vx = prev_velocity_x;
    double vy = prev_velocity_y;
    
    for (int i = 1; i <= frames; i++)
    {
        double t = frame_time * i;

        double px = pivotX + vx * t;
        double py = pivotY + vy * t;

        result.push_back({ px, py });
    }

    return result;
}

void MouseThread::storeFuturePositions(const std::vector<std::pair<double, double>>& positions)
{
    std::lock_guard<std::mutex> lock(futurePositionsMutex);
    futurePositions = positions;
}

void MouseThread::clearFuturePositions()
{
    std::lock_guard<std::mutex> lock(futurePositionsMutex);
    futurePositions.clear();
}

std::vector<std::pair<double, double>> MouseThread::getFuturePositions()
{
    std::lock_guard<std::mutex> lock(futurePositionsMutex);
    return futurePositions;
}

void MouseThread::clearWindDebugTrail()
{
    std::lock_guard<std::mutex> lock(windDebugTrailMutex);
    windDebugTrail.clear();
    windDebugCursorX = center_x;
    windDebugCursorY = center_y;
}

std::vector<std::pair<double, double>> MouseThread::getWindDebugTrail()
{
    std::lock_guard<std::mutex> lock(windDebugTrailMutex);
    const auto now = std::chrono::steady_clock::now();
    pruneWindDebugTrailLocked(now);

    std::vector<std::pair<double, double>> out;
    out.reserve(windDebugTrail.size());
    for (const auto& p : windDebugTrail)
        out.emplace_back(p.x, p.y);
    return out;
}

void MouseThread::setArduinoConnection(Arduino* newArduino)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    arduino = newArduino;
}

void MouseThread::setKmboxAConnection(KmboxAConnection* newKmbox_a)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    kmbox_a = newKmbox_a;
}

void MouseThread::setKmboxNetConnection(KmboxNetConnection* newKmbox_net)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    kmbox_net = newKmbox_net;
}

void MouseThread::setMakcuConnection(MakcuConnection* newMakcu)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    makcu = newMakcu;
}

void MouseThread::setGHubMouse(GhubMouse* newGHub)
{
    std::lock_guard<std::mutex> lock(input_method_mutex);
    gHub = newGHub;
}

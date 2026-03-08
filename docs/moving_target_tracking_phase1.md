# Moving Target Tracking Phase 1

Date: 2026-03-08

## Background

The current aim path performs well on stationary targets, but it lags behind moving targets.

The main causes found in the codebase were:

- the main loop dropped the active lock unless the target was observed in the current frame
- the live predictor only used a short linear lead and did not compensate the full live pipeline delay
- the predictor multiplied screen velocity by inference time stored in milliseconds, which created a unit mismatch
- stale lock timeout was tied too tightly to capture FPS instead of actual detector cadence

## Phase 1 Scope

Phase 1 focuses on two changes:

1. Keep tracking through short detector misses when the tracker still has a valid locked target.
2. Use a live total-delay lead model for mouse prediction instead of only `predictionInterval + 2ms`.

This phase does not yet change movement gain, per-frame clamp policy, or tracker velocity blending.

## Implementation Record

### 1. Do not drop the lock on short misses

File:

- `sunone_aimbot_2/sunone_aimbot_2.cpp`

Changes:

- accept `targetTracker.getLockedTarget(...)` even when `observedThisFrame == false`
- continue aim movement on tracker-predicted frames
- keep auto-shoot conservative by only pressing when the target is visually observed in the current frame
- widen stale lock timeout so it follows actual live cadence better

New stale timeout rule:

- `max(3 * capture frame time, 2.5 * inference time + 20ms)`
- clamped to `50ms .. 250ms`

### 2. Use total live delay for prediction

Files:

- `sunone_aimbot_2/mouse/mouse.h`
- `sunone_aimbot_2/mouse/mouse.cpp`

Changes:

- added helpers to estimate:
  - capture delay
  - inference delay
  - queued dispatch delay
  - total pipeline lead
- both `predict_target_position(...)` and `moveMousePivot(...)` now use the same total-delay prediction path

Lead model:

- `predictionInterval`
- `+ 0.5 * capture frame time`
- `+ live inference time`
- `+ queued dispatch delay`
- `+ small base input delay`

### 3. Fixed a prediction unit bug

The previous predictor used `lastInferenceTime*.count()` directly while target velocity was in pixels per second.

That inference duration is stored in milliseconds, so it must be converted to seconds before applying:

- old behavior: `velocity_px_per_sec * inference_ms`
- corrected behavior: `velocity_px_per_sec * (inference_ms * 0.001)`

## Expected Effect

This phase should improve moving-target behavior in three ways:

- fewer lock breaks on short missed detections
- better lead against detector and input latency
- less systematic "aim behind the target" behavior

## Next Phase Candidates

If moving targets still feel under-tracked after Phase 1, the next work should be:

- dynamic gain for high target speed instead of blanket `30 / fps`
- dynamic `maxFrameMovePx` for fast lateral targets
- exporting tracker velocity directly into the live aim path
- adaptive humanized tracking mode with shorter burst latency

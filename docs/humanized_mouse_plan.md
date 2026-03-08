# Humanized Mouse Movement Plan

## Goal

Make the current mouse movement look less robotic by adding:

- short-horizon movement planning
- per-step timing instead of instant queue draining
- curved primary motion with small corrective pulls
- optional reaction delay on target acquisition

The implementation should keep the existing target prediction, count conversion, and input backends intact.

## Current Project Baseline

- `sunone_aimbot_2/mouse/mouse.cpp`
  - `calc_movement(...)` already converts target offset into movement counts.
  - `windMouseMoveRelative(...)` already produces a curved, noisy spatial path.
  - `moveWorkerLoop()` currently drains the queue immediately, so timing is still machine-like.
- `sunone_aimbot_2/sunone_aimbot_2.cpp`
  - `moveMousePivot(...)` is called continuously during active tracking.
- `sunone_aimbot_2/overlay/draw_mouse.cpp`
  - the UI already exposes WindMouse tuning, but not reaction delay, burst timing, or corrective behavior.

## Recommended Architecture

Add a humanization layer between movement calculation and driver dispatch.

### 1. Scheduled move queue

Replace plain queued deltas with scheduled deltas:

```cpp
struct Move {
    int dx;
    int dy;
    std::chrono::steady_clock::time_point due;
};
```

The worker thread should wait until `due` before sending each step. This gives the movement a realistic cadence instead of dumping all substeps immediately.

### 2. Short-horizon burst planner

Because the target is updated every frame, do not generate one long trajectory. Instead, build a short burst, usually around `20ms` to `60ms`, then replan on the next observation.

Each burst should:

- start from the current frame's predicted movement delta
- split it into a handful of substeps
- apply a bell-shaped progress curve
- optionally add a small lateral arc
- end with a tiny correction if the rounded steps missed the intended delta

### 3. Reaction timing

On fresh target acquisition, insert a configurable reaction delay before the first burst. This should only happen when the lock is new or was lost long enough to reset.

### 4. Corrective behavior

For larger moves, add a small probability of overshooting slightly and then correcting back. This should stay subtle and bounded.

### 5. Preserve WindMouse

WindMouse remains useful as a spatial perturbation layer. The first implementation should support:

- humanized timing without WindMouse
- humanized timing with WindMouse enabled

That means the queue timing system must work for both direct planned bursts and wind-generated substeps.

## First-Phase Config Fields

Suggested runtime-configurable fields:

- `human_mouse_enabled`
- `human_reaction_base_ms`
- `human_reaction_jitter_ms`
- `human_step_interval_ms`
- `human_step_jitter_ms`
- `human_burst_min_ms`
- `human_burst_max_ms`
- `human_curve_strength`
- `human_overshoot_probability`
- `human_overshoot_ratio`

## First-Phase UI

Add a new "人手移动" section on the mouse page with:

- master enable
- reaction delay tuning
- step interval tuning
- burst duration tuning
- curve strength
- overshoot probability and overshoot ratio
- a reset-to-default button

## Chinese UI Fix

Some Chinese text issues are likely caused by missing glyph coverage rather than source encoding. The fix should include:

- using full Chinese glyph ranges for the ImGui font atlas
- preferring Chinese-capable Windows fonts before falling back
- using a Chinese-friendly default DirectWrite font for the game overlay text

## Phase 1 Scope

Phase 1 should deliver:

- scheduled movement dispatch
- short burst planning
- reaction delay
- mild curve and correction behavior
- UI knobs for the new settings
- Chinese font coverage improvements

## Later Improvements

Possible phase 2 or phase 3 work:

- Fitts-law-based duration scaling
- explicit ballistic and correction states
- lock-state-dependent micro jitter
- better residual correction logic near the target
- debug charts for step timing and path curvature

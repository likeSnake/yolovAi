# Moving Target Tracking Phase 2

Date: 2026-03-08

## Goal

Phase 2 focuses on improving chase authority against moving targets after Phase 1 fixed lock persistence and live latency lead.

This phase addresses three follow-up items:

1. feed tracker velocity directly into the live aim path
2. replace fixed high-FPS slowdown with target-speed-aware correction
3. relax single-frame move clamp dynamically for fast targets

## Problem Summary

After Phase 1, the code still had two main limitations on moving targets:

- movement strength was still heavily reduced by the blanket `30 / fps` correction
- the live aim path still derived velocity from local frame-to-frame pivot deltas, even though the tracker already had a smoother velocity estimate

That meant the aimbot could know where the target was going, but the final controller still did not always move strongly enough to catch up.

## Implementation Record

### 1. Export tracker velocity into locked target output

Files:

- `sunone_aimbot_2/mouse/AimbotTarget.h`
- `sunone_aimbot_2/mouse/AimbotTarget.cpp`

Changes:

- `LockedTargetInfo` now carries `velocityX` and `velocityY`
- `MultiTargetTracker::getLockedTarget(...)` exports the current smoothed track velocity

This avoids throwing away the tracker's best estimate right before the live aim controller runs.

### 2. Use tracker velocity in `moveMousePivot(...)`

Files:

- `sunone_aimbot_2/mouse/mouse.h`
- `sunone_aimbot_2/mouse/mouse.cpp`
- `sunone_aimbot_2/sunone_aimbot_2.cpp`

Changes:

- `mouseThreadFunction(...)` now stores the locked target velocity and whether the target was visually observed this frame
- `moveMousePivot(...)` now receives:
  - target pivot
  - tracker velocity
  - whether tracker velocity should be used
  - whether the target was visually observed this frame
- the live controller blends:
  - local raw velocity from successive pivots
  - tracker smoothed velocity

Blend policy:

- observed frame: moderate tracker blend
- predicted frame: heavy tracker blend
- near-zero tracker velocity on observed frames is ignored to avoid blunting fresh motion starts

### 3. Add moving-target-aware gain and frame clamp

Files:

- `sunone_aimbot_2/mouse/mouse.cpp`
- `sunone_aimbot_2/config/config.h`
- `sunone_aimbot_2/config/config.cpp`

Changes:

- `calc_movement(...)` now accepts target screen speed
- target speed is normalized against current control resolution
- the old `30 / fps` correction is still used as a base, but now a moving-target correction floor is applied
- fast targets also receive a bounded gain boost
- single-frame movement clamp now supports an extra dynamic allowance for fast targets

Controller shape:

- slow or stationary target:
  - behavior stays close to previous logic
- fast target:
  - high-FPS correction no longer suppresses movement too aggressively
  - extra frame-move budget is added on top of profile `maxFrameMovePx`

## Formula Notes

Phase 2 uses a speed-normalized chase model:

- engage speed starts around `0.35 * detection resolution`
- full boost reaches around `2.5 * detection resolution`
- correction floor rises with target speed
- gain boost rises with target speed
- extra frame-move budget rises with target speed

All extra chase authority remains bounded.

## Scope Decision

This phase intentionally does not yet add new UI or config knobs.

Reason:

- the most important part was correcting the live control behavior first
- we can expose tuning in UI after real-world validation if needed

## Master Switch

A later follow-up added a single config switch:

- `moving_target_assist_enabled`

When enabled, the project uses the full moving-target enhancement path from Phase 1 and Phase 2.

When disabled, the live aim path falls back to the older stationary-biased behavior:

- only current-frame visual observations are accepted for active lock
- stale timeout returns to the older simpler rule
- live prediction returns to short local lead
- tracker velocity blending is bypassed
- dynamic chase gain and dynamic frame-move allowance are disabled

## Expected Effect

Compared with Phase 1, this phase should improve:

- lateral target catch-up
- reduced "dragging behind target" feeling at high capture FPS
- fewer cases where the crosshair tracks correctly but never closes the final gap

## Next Candidates

If moving-target performance is still not enough after validation, the next likely work is:

- adaptive tracker velocity blend and decay for locked tracks
- optional moving-target tuning UI
- humanized-mouse tracking mode that shortens burst timing when target speed is high

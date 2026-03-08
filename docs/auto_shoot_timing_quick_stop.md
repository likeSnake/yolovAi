# Auto Shoot Timing And Quick Stop

Date: 2026-03-08

## Goal

Extend auto fire from the old binary behavior:

- lock in scope -> hold left mouse continuously

to a timed state machine that supports:

- first-shot delay
- shot hold duration
- shot interval
- optional automatic quick stop by releasing `W/A/S/D`

## Design

### 1. Keep the existing scope gate

The existing `bScope_multiplier` and `auto_shoot_delay_index` stay in place.

That means auto fire still requires:

- the crosshair to be inside the reduced target box
- the configured number of consecutive lock confirmations

### 2. Add a timed firing state machine

After the scope gate is satisfied, the new flow is:

1. Arm the sequence.
2. Wait `auto_shoot_first_delay_ms` before the first press.
3. Press left mouse.
4. If `auto_shoot_hold_ms > 0`, keep holding until the hold timer expires.
5. Release left mouse.
6. Wait `auto_shoot_interval_ms`.
7. If the target is still valid, start the next burst.

Compatibility rule:

- `auto_shoot_hold_ms = 0` keeps the old continuous-hold behavior after the first valid press.

### 3. Separate scheduled release from full reset

The old `releaseMouse()` path reset everything at once.

That broke any attempt at timed bursting because the same function was used for:

- losing target
- leaving scope
- planned end-of-burst release

The implementation now separates:

- physical mouse up/down helpers
- scheduled burst-cycle updates
- full auto-shoot state reset

## Quick Stop

When `auto_quick_stop = true`, the first auto-shot in a sequence will release movement keys before firing:

- `W`
- `A`
- `S`
- `D`

Backend support in this phase:

- `WIN32`
- `KMBOX_NET`
- `KMBOX_A`

Other mouse backends still fall back to normal auto fire without keyboard output.

## Runtime Notes

- Timed hold release continues to update even during moving-target prediction frames.
- New shots still require a real visual observation path; prediction-only frames do not start a new burst.
- Config reload and UI changes now push the new timing parameters into `MouseThread`.

## Files

- `sunone_aimbot_2/config/config.h`
- `sunone_aimbot_2/config/config.cpp`
- `sunone_aimbot_2/mouse/mouse.h`
- `sunone_aimbot_2/mouse/mouse.cpp`
- `sunone_aimbot_2/mouse/KmboxAConnection.h`
- `sunone_aimbot_2/mouse/KmboxAConnection.cpp`
- `sunone_aimbot_2/sunone_aimbot_2.cpp`
- `sunone_aimbot_2/overlay/draw_mouse.cpp`
- `sunone_aimbot_2/overlay/draw_capture.cpp`
- `sunone_aimbot_2/keyboard/keyboard_listener.cpp`

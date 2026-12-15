#pragma once
#include <cstdint>

// Synchronous hook called from scs_telemetry_init before DI8 device creation
void ffb_dinput_early_init();
void ffb_dinput_shutdown();

// Notify FFB engine when vehicle changes (car <-> truck) or config resets
void ffb_dinput_on_vehicle_change(bool isTruck);

struct FfbFrameState {
    float carTorque        = 0.0f; // SAT + Oversteer + Shoulder pull + Susp HP impact (+ = left turn -> center right)
    float satPart          = 0.0f;
    float bumpPart         = 0.0f;
    float gyroScale        = 0.0f; // Wheel roll momentum scalar for CSP decoupled precession gyro
    float centerDampScale  = 0.0f; // All-angle HF (>3 Hz) oscillation suppressor gain
    float rearSlideFrac    = 0.0f; // 0..1 genuine rear-axle slide fraction (lets drift countersteer whip fast)
    float steerVelFallback = 0.0f; // Fallback d(steerRaw)/dt when DI8 axis is read via RawInput
    float speedKmh         = 0.0f;
    float rpm              = 0.0f;
    float rpmLimit         = 7000.0f;
    float throttle         = 0.0f;
    int   gear             = 0;
    int   surfKind         = 0;    // SurfaceKind int (0=Asphalt, 1=Cobble, 2=Gravel, 3=Dirt, 4=Grass)
    float surfAsym         = 0.0f; // |surfGrip[0] - surfGrip[1]| for shoulder edge tactile chatter
    float understeerRatio  = 0.0f;
    float frontLockAmp     = 0.0f;
    bool  absActive        = false;
    float parkWeight       = 0.0f; // Low-speed scrub multiplier
    int   hwDamperCoeff    = 0;    // 0..10000 native GUID_Damper DICONDITION coeff
    int   hwFrictionCoeff  = 0;    // 0..10000 native GUID_Friction DICONDITION coeff
};

// Called from physics solver to submit full FFB state; synthesis + hardware DI8 effects run at poll rate
void ffb_dinput_submit_state(const FfbFrameState& st);

// Legacy/bypass helper (e.g. truck mode -> zero FFB)
void ffb_dinput_set_target_force(float normForce, float satPart, float bumpPart, bool clipping);

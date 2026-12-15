#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "telemetry.h"

#define PLUGIN_VERSION_STR "3.3.0"
#define PLUGIN_CONFIG_VERSION 3

struct PluginConfig {
    int   config_version = PLUGIN_CONFIG_VERSION;

    // [Modules] — Kill-switch flags for v3.0 isolation
    bool  mod_ffb_hook   = true;
    bool  mod_diff_hook  = true;
    bool  mod_gas_hook   = true;
    bool  mod_raycast    = true;
    bool  mod_surfaces   = true;
    bool  allow_net      = true;

    // [Blur]
    bool  blur_enabled  = true;
    float start_kmh     = 85.0f;
    float max_kmh       = 290.0f;
    float strength      = 0.032f;
    float clear_radius  = 0.34f;
    int   samples       = 10;
    float vignette      = 0.12f;

    // [Aero] — Strict body-driven aero & drag (no arcade 300km/h 2G slider)
    bool  downforce_enabled   = true;
    int   body_shape          = 0;     // BodyShape (0=Sedan, 1=HatchCoupe, 2=Supercar, 3=ClassicSUV)
    bool  aero_cd_auto        = true;
    float aero_cd             = 0.30f; // 0.22..0.55
    float aero_front_pct      = 42.0f; // 25..65 front/rear balance
    bool  slipstream_enabled  = true;
    bool  bump_stability      = true;
    // Internal derived aero curve (computed from body_shape, never arbitrary arcade)
    float downforce_start_kmh = 90.0f;
    float downforce_g_at_300  = 0.14f;
    float downforce_max_g     = 0.24f;

    // [Tire] — Always-on honest thermals & compounds
    bool  tire_enabled      = true;
    int   tire_type         = 1;     // 0=Slick, 1=SemiSlick, 2=Street, 3=NarrowStreet(Drift)
    bool  tire_width_auto   = true;
    float tire_width_mm     = 245.0f;// 195..325 mm
    float staggered_rear_mm = 0.0f;  // 0..80 mm extra rear width (e.g. 245F / 305R -> +60)
    bool  wheel_radius_auto = true;
    float wheel_radius_m    = 0.33f; // 0.26..0.46 m
    int   weather_mode      = 0;     // WeatherMode: 0=Auto, 1=Dry, 2=Rain, 3=Winter
    // Derived compound values (no cheat multiplier)
    float tire_grip         = 0.98f;
    float kamm_strength     = 0.80f;

    // [Brakes] — Honest dive & thermal fade always active
    int   brake_type        = 1;     // 0=CastIron, 1=Sport, 2=Ceramic, 3=CarbonCeramic
    float brake_bias_pct    = 62.0f; // 50..75 front
    float brake_force_pct   = 100.0f;// 60..130% pedal sensitivity
    float brake_dive        = 0.26f;

    // [Suspension]
    int   susp_preset       = 1;     // 0=Comfort, 1=Sport, 2=Track
    float anti_roll         = 0.60f; // 0..1.5
    float anti_pitch        = 0.50f; // 0..1.5
    float weight_transfer   = 0.80f; // 0..1.5
    bool  weight_front_auto = true;
    float weight_front_pct  = 52.0f; // 40..62% static F/R distribution
    float anti_bounce       = 0.22f; // 0..1.0
    float speed_rumble      = 0.24f; // 0..1.0

    // [System / Drivetrain / Assist]
    bool  assist_enabled    = true;
    int   abs_level         = 6;     // 0=OFF, 1..10
    int   esp_level         = 5;     // 0=OFF, 1..10
    float assist_start_kmh  = 45.0f;
    float esp_strength      = 0.68f;
    float slip_esp_strength = 0.65f;
    float esp_allow_slip_deg= 6.8f;
    float abs_brake_boost   = 1.45f;
    float tc_throttle_boost = 1.18f;
    float max_yaw_decel     = 2.1f;
    float speed_steer_damp  = 1.00f;
    float esp_brake_drag    = 0.32f;

    bool  axle_physics_enabled = true;
    int   drive_override       = 0;     // 0=Auto, 1=FWD, 2=RWD, 3=AWD
    int   diff_type            = 0;     // DiffType: 0=Open, 1=LSD, 2=Welded
    float lsd_lock_pct         = 45.0f; // 10..95%
    float steer_stabilizer     = 0.35f; // 0..1.0
    int   shifter_mode         = 0;     // ShifterMode: 0=Normal, 1=ShiftLock, 2=RevMatch
    bool  launch_control       = false;
    float launch_rpm           = 4000.0f;
    bool  drift_mode           = false;
    float handbrake_strength   = 0.85f; // 0.3..1.3
    float wheel_lock_ffb       = 0.45f;
    bool  downshift_protect    = true;  // sequential downshift over-rev protection
    int   seq_down_joy_btn     = 0;     // 0=auto-learn, 1..128 wheel button
    int   seq_down_dik         = 0;     // 0=auto-learn, 1..255 DIK scan code

    // [FFB] — Pure DirectInput8 FFB Mixer (stock preset enabled out of box)
    bool  ffb_enabled         = true;
    bool  ffb_invert          = false;
    float ffb_overall_gain    = 90.0f;  // 0..200%
    float ffb_sat_gain        = 100.0f; // 20..180%
    float ffb_understeer_drop = 50.0f;  // 0..80%
    float ffb_oversteer_sat   = 90.0f;  // 0..180%
    float ffb_bump_gain       = 70.0f;  // 0..150% Kerb & suspension bump impacts
    float ffb_road_gain       = 45.0f;  // 0..150% Road surface texture & shoulder pull
    float ffb_scrub_gain      = 0.0f;   // 0..150% (0% default: pure rack force without canned sine scrub)
    float ffb_min_force       = 0.0f;   // 0..25% (only for geared G29/Momo deadzone)
    float ffb_damper          = 10.0f;  // 0..60% (native hardware rack stabilization)
    float ffb_engine_res      = 0.0f;   // 0..100% (0% default: pure steering FFB without canned motor buzz)

    // [UI]
    int   ui_theme          = 0;    // UiTheme (HydrogenDark default, no neon)
    int   ui_lang           = 0;    // 0=EN, 1=RU
    int   menu_joy_btn      = 25;   // 0..128 (0 = keyboard Insert/F6 only)
    bool  auto_preset       = true;
    int   active_preset     = 0;    // CarClass int
    bool  ui_advanced       = false;
    bool  mini_hud_enabled  = true; // HUD 1: Cluster (ABS/TC + Tach/Gear + Speed + Pedals)
    int   mini_hud_mode     = 1;    // Legacy compat
    float mini_hud_x        = -1.0f;
    float mini_hud_y        = -1.0f;
    float mini_hud_scale    = 1.0f;
    bool  hud2_enabled      = true; // HUD 2: Chassis/Tires/Discs + Steering/Fuel/FFB/Status + Advisor
    float hud2_x            = -1.0f;
    float hud2_y            = -1.0f;
    bool  hud2_advisor      = true; // Show compact digital route advisor + G-meter on right of HUD 2
    int   hud_digit_style   = 0;    // 0=Modern, 1=7-Segment, 2=Bosch
    int   hud_tach_mode     = 2;    // 0=Analog, 1=Digital, 2=Bosch Exact RPM
    bool  check_updates     = true;
    bool  show_update_toast = true;
    bool  wiki_auto_search  = true;
};

inline PluginConfig     g_cfg;
inline CRITICAL_SECTION g_cfgCs{};
inline bool             g_cfgCsInit = false;
inline char             g_ini_path[MAX_PATH] = {0};
inline char             g_profiles_dir[MAX_PATH] = {0};

inline void init_config_sync() {
    if (!g_cfgCsInit) {
        InitializeCriticalSection(&g_cfgCs);
        g_cfgCsInit = true;
    }
}

inline PluginConfig get_cfg_snapshot() {
    if (!g_cfgCsInit) return g_cfg;
    EnterCriticalSection(&g_cfgCs);
    PluginConfig copy = g_cfg;
    LeaveCriticalSection(&g_cfgCs);
    return copy;
}

inline float clamp_cfg_f(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int clamp_cfg_i(int v, int lo, int hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float read_ini_float(const char* section, const char* key, float def_val, const char* path) {
    char buf[64] = {0};
    char def_str[64] = {0};
    std::snprintf(def_str, sizeof(def_str), "%.6f", def_val);
    GetPrivateProfileStringA(section, key, def_str, buf, sizeof(buf), path);
    return static_cast<float>(std::atof(buf));
}

inline int read_ini_int(const char* section, const char* key, int def_val, const char* path) {
    return static_cast<int>(GetPrivateProfileIntA(section, key, def_val, path));
}

inline void write_ini_int(const char* section, const char* key, int val, const char* path) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", val);
    WritePrivateProfileStringA(section, key, buf, path);
}

inline void write_ini_float(const char* section, const char* key, float val, const char* path) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", val);
    WritePrivateProfileStringA(section, key, buf, path);
}

inline void init_ini_path(HMODULE hMod) {
    init_config_sync();
    char mod_path[MAX_PATH] = {0};
    GetModuleFileNameA(hMod, mod_path, MAX_PATH);
    char* slash = std::strrchr(mod_path, '\\');
    char* fslash = std::strrchr(mod_path, '/');
    if (fslash && (!slash || fslash > slash)) slash = fslash;
    if (slash) {
        *(slash + 1) = '\0';
        std::snprintf(g_ini_path, sizeof(g_ini_path), "%sets2_car_enhance.ini", mod_path);
        std::snprintf(g_profiles_dir, sizeof(g_profiles_dir), "%sprofiles", mod_path);
    } else {
        std::snprintf(g_ini_path, sizeof(g_ini_path), "ets2_car_enhance.ini");
        std::snprintf(g_profiles_dir, sizeof(g_profiles_dir), "profiles");
    }
    CreateDirectoryA(g_profiles_dir, nullptr);
}

inline void apply_abs_level(int lvl) {
    lvl = clamp_cfg_i(lvl, 0, 10);
    g_cfg.abs_level = lvl;
    if (lvl == 0) {
        g_cfg.abs_brake_boost = 0.0f;
        g_cfg.brake_dive = 0.22f; // brake dive remains active even with ABS OFF
    } else {
        float t = static_cast<float>(lvl - 1) / 9.0f; // 0.0 .. 1.0 (1..10)
        g_cfg.abs_brake_boost = 1.08f + t * 0.92f;    // 1.08 .. 2.00
        g_cfg.brake_dive      = 0.22f + t * 0.14f;    // 0.22 .. 0.36
    }
    g_cfg.assist_enabled = (g_cfg.abs_level > 0 || g_cfg.esp_level > 0);
}

inline void apply_esp_level(int lvl) {
    lvl = clamp_cfg_i(lvl, 0, 10);
    g_cfg.esp_level = lvl;
    if (lvl == 0) {
        g_cfg.esp_strength       = 0.00f;
        g_cfg.slip_esp_strength  = 0.00f;
        g_cfg.esp_allow_slip_deg = 16.0f;
        g_cfg.tc_throttle_boost  = 1.00f;
        g_cfg.esp_brake_drag     = 0.00f;
        g_cfg.max_yaw_decel      = 1.00f;
    } else {
        float t = static_cast<float>(lvl - 1) / 9.0f; // 0.0 .. 1.0 (1..10)
        g_cfg.esp_strength       = 0.25f + t * 1.45f; // 0.25 .. 1.70
        g_cfg.slip_esp_strength  = 0.22f + t * 1.58f; // 0.22 .. 1.80
        g_cfg.esp_allow_slip_deg = 10.0f - t * 8.60f; // 10.0 deg (lvl 1) -> 5.2 deg (lvl 6) -> 1.4 deg (lvl 10)
        g_cfg.tc_throttle_boost  = 1.05f + t * 0.45f; // 1.05 .. 1.50
        g_cfg.esp_brake_drag     = 0.08f + t * 0.58f; // 0.08 .. 0.66
        g_cfg.max_yaw_decel      = 1.35f + t * 2.45f; // 1.35 .. 3.80
    }
    g_cfg.assist_enabled = (g_cfg.abs_level > 0 || g_cfg.esp_level > 0);
}

inline void apply_tire_type(int type) {
    type = clamp_cfg_i(type, 0, 3);
    g_cfg.tire_type    = type;
    g_cfg.tire_enabled = true; // always enabled in v3.0
    switch (type) {
        case 0: g_cfg.tire_grip = 1.24f; g_cfg.kamm_strength = 0.86f; break; // Slick
        case 1: g_cfg.tire_grip = 1.04f; g_cfg.kamm_strength = 0.80f; break; // Semi-Slick
        case 2: g_cfg.tire_grip = 0.84f; g_cfg.kamm_strength = 0.66f; break; // Street
        case 3: g_cfg.tire_grip = 0.66f; g_cfg.kamm_strength = 0.56f; break; // Drift Tire
    }
}

inline void apply_brake_type(int btype) {
    g_cfg.brake_type = clamp_cfg_i(btype, 0, 3);
}

inline void apply_body_shape(int shape, bool updateCd = true) {
    shape = clamp_cfg_i(shape, 0, 3);
    g_cfg.body_shape = shape;
    switch (static_cast<BodyShape>(shape)) {
        case BodyShape::Sedan:
            g_cfg.downforce_start_kmh = 100.0f;
            g_cfg.downforce_g_at_300  = 0.08f;
            g_cfg.downforce_max_g     = 0.14f;
            if (updateCd && g_cfg.aero_cd_auto) g_cfg.aero_cd = 0.27f;
            break;
        case BodyShape::HatchCoupe:
            g_cfg.downforce_start_kmh = 90.0f;
            g_cfg.downforce_g_at_300  = 0.14f;
            g_cfg.downforce_max_g     = 0.23f;
            if (updateCd && g_cfg.aero_cd_auto) g_cfg.aero_cd = 0.31f;
            break;
        case BodyShape::Supercar:
            g_cfg.downforce_start_kmh = 90.0f;
            g_cfg.downforce_g_at_300  = 0.16f;
            g_cfg.downforce_max_g     = 0.28f;
            if (updateCd && g_cfg.aero_cd_auto) g_cfg.aero_cd = 0.34f;
            break;
        case BodyShape::ClassicSUV:
            g_cfg.downforce_start_kmh = 110.0f;
            g_cfg.downforce_g_at_300  = 0.04f;
            g_cfg.downforce_max_g     = 0.08f;
            if (updateCd && g_cfg.aero_cd_auto) g_cfg.aero_cd = 0.40f;
            break;
    }
}

inline void apply_susp_preset(int preset) {
    preset = clamp_cfg_i(preset, 0, 2);
    g_cfg.susp_preset = preset;
    switch (preset) {
        case 0: // Comfort
            g_cfg.anti_roll = 0.30f; g_cfg.anti_pitch = 0.30f;
            g_cfg.weight_transfer = 0.72f; g_cfg.anti_bounce = 0.16f;
            g_cfg.speed_rumble = 0.20f;
            break;
        case 1: // Sport
            g_cfg.anti_roll = 0.65f; g_cfg.anti_pitch = 0.55f;
            g_cfg.weight_transfer = 0.80f; g_cfg.anti_bounce = 0.20f;
            g_cfg.speed_rumble = 0.24f;
            break;
        case 2: // Track
            g_cfg.anti_roll = 0.98f; g_cfg.anti_pitch = 0.85f;
            g_cfg.weight_transfer = 0.86f; g_cfg.anti_bounce = 0.24f;
            g_cfg.speed_rumble = 0.28f;
            break;
    }
}

inline void reset_ffb_stock_preset() {
    g_cfg.ffb_enabled         = true;
    g_cfg.ffb_invert          = false;
    g_cfg.ffb_overall_gain    = 90.0f;
    g_cfg.ffb_sat_gain        = 100.0f;
    g_cfg.ffb_understeer_drop = 50.0f;
    g_cfg.ffb_oversteer_sat   = 90.0f;
    g_cfg.ffb_bump_gain       = 70.0f;
    g_cfg.ffb_road_gain       = 45.0f;
    g_cfg.ffb_scrub_gain      = 0.0f;
    g_cfg.ffb_min_force       = 0.0f;
    g_cfg.ffb_damper          = 10.0f;
    g_cfg.ffb_engine_res      = 0.0f;
}

inline float auto_tire_width_for_class(CarClass cls) {
    switch (cls) {
        case CarClass::Civilian: return 205.0f;
        case CarClass::Sport:    return 235.0f;
        case CarClass::Supercar: return 255.0f;
        default:                 return 235.0f;
    }
}

inline float auto_front_weight_for_class(CarClass cls) {
    switch (cls) {
        case CarClass::Civilian: return 55.0f;
        case CarClass::Sport:    return 52.0f;
        case CarClass::Supercar: return 44.0f;
        default:                 return 52.0f;
    }
}

inline bool contains_ci(const char* hay, const char* needle) {
    return std::strstr(hay, needle) != nullptr;
}

inline void apply_car_preset(CarClass cls) {
    g_cfg.active_preset = static_cast<int>(cls);

    // Reset per-car overrides so settings never bleed from car A into car B or Truck
    g_cfg.drive_override     = 0;
    g_cfg.shifter_mode       = 0;
    g_cfg.launch_control     = false;
    g_cfg.drift_mode         = false;
    g_cfg.aero_cd_auto       = true;
    g_cfg.weight_front_auto  = true;
    g_cfg.tire_width_auto    = true;
    g_cfg.tire_width_mm      = auto_tire_width_for_class(cls);
    g_cfg.wheel_radius_auto  = true;
    g_cfg.brake_force_pct    = 100.0f;
    g_cfg.slipstream_enabled = true;

    switch (cls) {
        case CarClass::Civilian:
            g_cfg.downforce_enabled    = true;
            g_cfg.axle_physics_enabled = true;
            g_cfg.bump_stability       = true;
            g_cfg.aero_front_pct       = 50.0f;
            g_cfg.weight_front_pct     = 55.0f;
            g_cfg.brake_bias_pct       = 64.0f;
            g_cfg.staggered_rear_mm    = 0.0f;
            apply_body_shape(static_cast<int>(BodyShape::Sedan));
            apply_susp_preset(0);
            apply_abs_level(6);
            apply_esp_level(6);
            apply_tire_type(static_cast<int>(TireType::Street));
            apply_brake_type(static_cast<int>(BrakeType::CastIron));
            g_cfg.diff_type    = static_cast<int>(DiffType::Open);
            g_cfg.lsd_lock_pct = 25.0f;
            break;

        case CarClass::Sport:
            g_cfg.downforce_enabled    = true;
            g_cfg.axle_physics_enabled = true;
            g_cfg.bump_stability       = true;
            g_cfg.aero_front_pct       = 44.0f;
            g_cfg.weight_front_pct     = 52.0f;
            g_cfg.brake_bias_pct       = 61.0f;
            g_cfg.staggered_rear_mm    = 20.0f;
            apply_body_shape(static_cast<int>(BodyShape::HatchCoupe));
            apply_susp_preset(1);
            apply_abs_level(6);
            apply_esp_level(5);
            apply_tire_type(static_cast<int>(TireType::SemiSlick));
            apply_brake_type(static_cast<int>(BrakeType::Sport));
            g_cfg.diff_type    = static_cast<int>(DiffType::Open);
            g_cfg.lsd_lock_pct = 45.0f;
            break;

        case CarClass::Supercar: {
            char nmLow[128] = {};
            std::strncpy(nmLow, g_tel.car_name, sizeof(nmLow) - 1);
            for (size_t i = 0; nmLow[i]; ++i) nmLow[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(nmLow[i])));
            const char* classicKeys[] = { "countach", "diablo", "testarossa", "f40", "308", "miura", "eb110", "930", "964" };
            bool isClassicSuper = false;
            for (const char* k : classicKeys) {
                if (contains_ci(nmLow, k)) { isClassicSuper = true; break; }
            }
            g_cfg.downforce_enabled    = true;
            g_cfg.axle_physics_enabled = true;
            g_cfg.bump_stability       = true;
            g_cfg.aero_front_pct       = 38.0f;
            g_cfg.weight_front_pct     = 44.0f; // mid/rear biased weight
            g_cfg.brake_bias_pct       = 58.0f;
            g_cfg.staggered_rear_mm    = 50.0f; // e.g. 245F / 295R
            apply_body_shape(static_cast<int>(isClassicSuper ? BodyShape::HatchCoupe : BodyShape::Supercar));
            if (isClassicSuper) {
                g_cfg.downforce_start_kmh = 115.0f;
                g_cfg.downforce_g_at_300  = 0.06f;
                g_cfg.downforce_max_g     = 0.11f;
            }
            apply_susp_preset(isClassicSuper ? 1 : 2);
            apply_abs_level(isClassicSuper ? 0 : 7);
            apply_esp_level(isClassicSuper ? 0 : 5);
            apply_tire_type(static_cast<int>(isClassicSuper ? TireType::SemiSlick : TireType::Slick));
            apply_brake_type(static_cast<int>(isClassicSuper ? BrakeType::Sport : BrakeType::CarbonCeramic));
            g_cfg.diff_type    = static_cast<int>(DiffType::Open);
            g_cfg.lsd_lock_pct = isClassicSuper ? 45.0f : 60.0f;
            break;
        }

        case CarClass::Truck:
            g_cfg.downforce_enabled    = false;
            g_cfg.assist_enabled       = false;
            g_cfg.tire_enabled         = false;
            g_cfg.axle_physics_enabled = false;
            g_cfg.drive_override       = 0;
            g_cfg.bump_stability       = false;
            g_cfg.speed_rumble         = 0.0f;
            break;

        default:
            break;
    }
}

inline CarClass classify_vehicle(
    const char* brand_id, const char* brand, const char* id, const char* name,
    float rpm_limit, uint32_t wheel_count)
{
    char combined[512];
    std::snprintf(combined, sizeof(combined), " %s %s %s %s ",
                  brand_id ? brand_id : "",
                  brand ? brand : "",
                  id ? id : "",
                  name ? name : "");
    for (size_t i = 0; combined[i]; ++i) {
        combined[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(combined[i])));
    }

    // 1. Trucks (by >4 wheels, diesel low RPM limit, or truck brand/model)
    if (wheel_count > 4) return CarClass::Truck;
    if (rpm_limit > 100.0f && rpm_limit < 3600.0f) return CarClass::Truck;

    // Careful: use delimited MAZ keys (" maz ", "maz-", "maz_") so "mazda" never matches as a truck!
    const char* truckKeys[] = {
        "scania", "daf", "iveco", "freightliner", "kenworth",
        "peterbilt", "mack", "western", "international", "actros", "arocs", "antos",
        "axor", "tgx", "tgs", " man ", "stralis", "s-way", "s_way", "kamaz", " maz ", "maz-", "maz_", "ural",
        "fh16", "fh 16", "volvo fh", "volvo fm", "renault t", "renault magnum", "renault premium"
    };
    for (const char* k : truckKeys) {
        if (contains_ci(combined, k)) return CarClass::Truck;
    }

    // 2. Supercars / Hypercars
    const char* superKeys[] = {
        "lamborghini", "countach", "huracan", "aventador", "revuelto", "gallardo",
        "ferrari", "mclaren", "bugatti", "pagani", "koenigsegg", "porsche", "911",
        "992", "gt3", "gt2", "aston", "db11", "db12", "vantage", "corvette",
        "audi r8", "r8 ", "gtr", "gt-r", "viper", "amg gt", "ford gt", "nsx", "supercar"
    };
    for (const char* k : superKeys) {
        if (contains_ci(combined, k)) return CarClass::Supercar;
    }
    if (rpm_limit >= 7400.0f) return CarClass::Supercar;

    // 3. Sport sedans / Hot hatches / Tuned
    const char* sportKeys[] = {
        "gti", "golf r", "golf 7.5", "r8.5", "m3", "m4", "m5", "m8", "rs3", "rs4", "rs5", "rs6", "rs7",
        "mansory", "p780", "brabus", "amg", "f-sport", "fsport", "type r", "sti", "evo",
        "dodge", "challenger", "hellcat", "srt", "718", "cayman",
        "supra", "cayenne turbo", "panamera", "urus", "rx-7", "rx7", "mx-5", "mx5", "sport"
    };
    for (const char* k : sportKeys) {
        if (contains_ci(combined, k)) return CarClass::Sport;
    }
    if (rpm_limit >= 6400.0f) return CarClass::Sport;

    // 4. Default for 2..4 wheeled vehicles: Civilian car / sedan / classic
    return CarClass::Civilian;
}

inline void reset_defaults() {
    if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
    bool keepAuto   = g_cfg.auto_preset;
    int  keepBtn    = g_cfg.menu_joy_btn;
    int  keepLang   = g_cfg.ui_lang;
    int  keepTheme  = g_cfg.ui_theme;
    g_cfg = PluginConfig{};
    g_cfg.auto_preset  = keepAuto;
    g_cfg.menu_joy_btn = keepBtn;
    g_cfg.ui_lang      = keepLang;
    g_cfg.ui_theme     = keepTheme;
    int det = g_tel.detected_class.load();
    if (det != 0) apply_car_preset(static_cast<CarClass>(det));
    if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
}

inline void load_config() {
    if (g_ini_path[0] == '\0') return;
    if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);

    int fileVer = read_ini_int("Meta", "config_version", 2, g_ini_path);
    g_cfg.config_version = PLUGIN_CONFIG_VERSION;

    // Kill switches
    g_cfg.mod_ffb_hook   = read_ini_int("Modules", "ffb_hook", 1, g_ini_path) != 0;
    g_cfg.mod_diff_hook  = read_ini_int("Modules", "diff_hook", 1, g_ini_path) != 0;
    g_cfg.mod_gas_hook   = read_ini_int("Modules", "gas_hook", 1, g_ini_path) != 0;
    g_cfg.mod_raycast    = read_ini_int("Modules", "raycast", 1, g_ini_path) != 0;
    g_cfg.mod_surfaces   = read_ini_int("Modules", "surfaces", 1, g_ini_path) != 0;
    g_cfg.allow_net      = read_ini_int("Modules", "allow_net", 1, g_ini_path) != 0;

    // Blur
    g_cfg.blur_enabled   = read_ini_int("Blur", "enabled", 1, g_ini_path) != 0;
    g_cfg.start_kmh      = clamp_cfg_f(read_ini_float("Blur", "start_kmh", 85.0f, g_ini_path), 20.0f, 220.0f);
    g_cfg.max_kmh        = clamp_cfg_f(read_ini_float("Blur", "max_kmh", 290.0f, g_ini_path), 100.0f, 450.0f);
    g_cfg.strength       = clamp_cfg_f(read_ini_float("Blur", "strength", 0.032f, g_ini_path), 0.0f, 0.10f);
    g_cfg.clear_radius   = clamp_cfg_f(read_ini_float("Blur", "clear_radius", 0.34f, g_ini_path), 0.10f, 0.75f);
    g_cfg.samples        = clamp_cfg_i(read_ini_int("Blur", "samples", 10, g_ini_path), 4, 16);
    g_cfg.vignette       = clamp_cfg_f(read_ini_float("Blur", "vignette", 0.12f, g_ini_path), 0.0f, 0.60f);

    // Aero
    g_cfg.downforce_enabled  = true; // strict realism
    g_cfg.body_shape         = clamp_cfg_i(read_ini_int("Aero", "body_shape", 0, g_ini_path), 0, 3);
    g_cfg.aero_cd_auto       = read_ini_int("Aero", "aero_cd_auto", 1, g_ini_path) != 0;
    g_cfg.aero_cd            = clamp_cfg_f(read_ini_float("Aero", "aero_cd", 0.30f, g_ini_path), 0.22f, 0.55f);
    g_cfg.aero_front_pct     = clamp_cfg_f(read_ini_float("Aero", "aero_front_pct",
                                read_ini_float("Downforce", "aero_front_pct", 42.0f, g_ini_path), g_ini_path), 25.0f, 65.0f);
    g_cfg.slipstream_enabled = read_ini_int("Aero", "slipstream_enabled", 1, g_ini_path) != 0;
    g_cfg.bump_stability     = read_ini_int("Downforce", "bump_stability", 1, g_ini_path) != 0;
    apply_body_shape(g_cfg.body_shape, false);

    // Tire
    g_cfg.tire_enabled       = true;
    int defTire              = read_ini_int("Tire", "tire_type", 1, g_ini_path);
    apply_tire_type(defTire);
    g_cfg.tire_width_auto    = read_ini_int("Tire", "tire_width_auto", 1, g_ini_path) != 0;
    g_cfg.tire_width_mm      = clamp_cfg_f(read_ini_float("Tire", "tire_width_mm", 245.0f, g_ini_path), 195.0f, 325.0f);
    g_cfg.staggered_rear_mm  = clamp_cfg_f(read_ini_float("Tire", "staggered_rear_mm", 0.0f, g_ini_path), 0.0f, 80.0f);
    g_cfg.wheel_radius_auto  = read_ini_int("Tire", "wheel_radius_auto", 1, g_ini_path) != 0;
    g_cfg.wheel_radius_m     = clamp_cfg_f(read_ini_float("Tire", "wheel_radius_m", 0.33f, g_ini_path), 0.26f, 0.46f);
    g_cfg.weather_mode       = clamp_cfg_i(read_ini_int("Tire", "weather_mode", 0, g_ini_path), 0, 3);

    // Brakes
    int btype = read_ini_int("Brakes", "brake_type", read_ini_int("Tire", "brake_type", 1, g_ini_path), g_ini_path);
    apply_brake_type(btype);
    g_cfg.brake_bias_pct  = clamp_cfg_f(read_ini_float("Brakes", "brake_bias_pct", 62.0f, g_ini_path), 50.0f, 75.0f);
    g_cfg.brake_force_pct = clamp_cfg_f(read_ini_float("Brakes", "brake_force_pct", 100.0f, g_ini_path), 60.0f, 130.0f);

    // Suspension
    g_cfg.susp_preset      = clamp_cfg_i(read_ini_int("Suspension", "preset", 1, g_ini_path), 0, 2);
    g_cfg.anti_roll        = clamp_cfg_f(read_ini_float("Axle", "anti_roll", 0.60f, g_ini_path), 0.0f, 1.5f);
    g_cfg.anti_pitch       = clamp_cfg_f(read_ini_float("Axle", "anti_pitch", 0.50f, g_ini_path), 0.0f, 1.5f);
    g_cfg.weight_transfer  = clamp_cfg_f(read_ini_float("Axle", "weight_transfer", 0.80f, g_ini_path), 0.0f, 1.5f);
    g_cfg.weight_front_auto= read_ini_int("Suspension", "weight_front_auto", 1, g_ini_path) != 0;
    g_cfg.weight_front_pct = clamp_cfg_f(read_ini_float("Suspension", "weight_front_pct", 52.0f, g_ini_path), 40.0f, 62.0f);
    g_cfg.anti_bounce      = clamp_cfg_f(read_ini_float("Downforce", "anti_bounce", 0.22f, g_ini_path), 0.0f, 1.0f);
    g_cfg.speed_rumble     = clamp_cfg_f(read_ini_float("Assist", "speed_rumble", 0.24f, g_ini_path), 0.0f, 1.0f);

    // System / Drivetrain
    g_cfg.axle_physics_enabled = read_ini_int("Axle", "enabled", 1, g_ini_path) != 0;
    g_cfg.drive_override       = clamp_cfg_i(read_ini_int("Axle", "drive_override", 0, g_ini_path), 0, 3);
    g_cfg.diff_type            = clamp_cfg_i(read_ini_int("Axle", "diff_type", 0, g_ini_path), 0, 2);
    g_cfg.lsd_lock_pct         = clamp_cfg_f(read_ini_float("Axle", "lsd_lock_pct", 45.0f, g_ini_path), 10.0f, 95.0f);
    g_cfg.steer_stabilizer     = clamp_cfg_f(read_ini_float("Axle", "steer_stabilizer", 0.35f, g_ini_path), 0.0f, 1.0f);
    g_cfg.shifter_mode         = clamp_cfg_i(read_ini_int("Axle", "shifter_mode", 0, g_ini_path), 0, 2);
    g_cfg.launch_control       = read_ini_int("Axle", "launch_control", 0, g_ini_path) != 0;
    g_cfg.launch_rpm           = clamp_cfg_f(read_ini_float("Axle", "launch_rpm", 4000.0f, g_ini_path), 2800.0f, 6500.0f);
    g_cfg.drift_mode           = read_ini_int("Axle", "drift_mode", 0, g_ini_path) != 0;
    g_cfg.handbrake_strength   = clamp_cfg_f(read_ini_float("Axle", "handbrake_strength", 0.85f, g_ini_path), 0.30f, 1.30f);
    g_cfg.wheel_lock_ffb       = clamp_cfg_f(read_ini_float("Axle", "flat_spot", 0.45f, g_ini_path), 0.0f, 1.0f);
    g_cfg.downshift_protect    = read_ini_int("Axle", "downshift_protect", 1, g_ini_path) != 0;
    g_cfg.seq_down_joy_btn     = clamp_cfg_i(read_ini_int("Axle", "seq_down_joy_btn", 0, g_ini_path), 0, 128);
    g_cfg.seq_down_dik         = clamp_cfg_i(read_ini_int("Axle", "seq_down_dik", 0, g_ini_path), 0, 255);

    int absRead = read_ini_int("UI", "abs_level", 6, g_ini_path);
    int espRead = read_ini_int("UI", "esp_level", 5, g_ini_path);
    if (fileVer < 3) {
        if (absRead > 0 && absRead <= 5) absRead *= 2;
        if (espRead > 0 && espRead <= 5) espRead *= 2;
    }
    apply_abs_level(absRead);
    apply_esp_level(espRead);

    // Pure FFB
    g_cfg.ffb_enabled         = read_ini_int("FFB", "enabled", 1, g_ini_path) != 0;
    g_cfg.ffb_invert          = read_ini_int("FFB", "invert", 0, g_ini_path) != 0;
    g_cfg.ffb_overall_gain    = clamp_cfg_f(read_ini_float("FFB", "overall_gain", 90.0f, g_ini_path), 0.0f, 200.0f);
    g_cfg.ffb_sat_gain        = clamp_cfg_f(read_ini_float("FFB", "sat_gain", 100.0f, g_ini_path), 20.0f, 180.0f);
    g_cfg.ffb_understeer_drop = clamp_cfg_f(read_ini_float("FFB", "understeer_drop", 50.0f, g_ini_path), 0.0f, 80.0f);
    g_cfg.ffb_oversteer_sat   = clamp_cfg_f(read_ini_float("FFB", "oversteer_sat", 90.0f, g_ini_path), 0.0f, 180.0f);
    g_cfg.ffb_bump_gain       = clamp_cfg_f(read_ini_float("FFB", "bump_gain", 70.0f, g_ini_path), 0.0f, 150.0f);
    g_cfg.ffb_road_gain       = clamp_cfg_f(read_ini_float("FFB", "road_gain", 45.0f, g_ini_path), 0.0f, 150.0f);
    g_cfg.ffb_scrub_gain      = clamp_cfg_f(read_ini_float("FFB", "scrub_gain", 0.0f, g_ini_path), 0.0f, 150.0f);
    g_cfg.ffb_min_force       = clamp_cfg_f(read_ini_float("FFB", "min_force", 0.0f, g_ini_path), 0.0f, 25.0f);
    g_cfg.ffb_damper          = clamp_cfg_f(read_ini_float("FFB", "damper", 10.0f, g_ini_path), 0.0f, 60.0f);
    g_cfg.ffb_engine_res      = clamp_cfg_f(read_ini_float("FFB", "engine_res", 0.0f, g_ini_path), 0.0f, 100.0f);

    // UI
    g_cfg.ui_theme          = clamp_cfg_i(read_ini_int("UI", "ui_theme", 0, g_ini_path), 0, 3);
    g_cfg.ui_lang           = clamp_cfg_i(read_ini_int("UI", "ui_lang", 0, g_ini_path), 0, 1);
    g_cfg.menu_joy_btn      = clamp_cfg_i(read_ini_int("UI", "menu_joy_btn", 25, g_ini_path), 0, 128);
    g_cfg.auto_preset       = read_ini_int("UI", "auto_preset", 1, g_ini_path) != 0;
    g_cfg.ui_advanced       = read_ini_int("UI", "ui_advanced", 0, g_ini_path) != 0;
    g_cfg.mini_hud_enabled  = read_ini_int("UI", "mini_hud_enabled", 1, g_ini_path) != 0;
    g_cfg.mini_hud_mode     = clamp_cfg_i(read_ini_int("UI", "mini_hud_mode", 1, g_ini_path), 0, 1);
    g_cfg.mini_hud_x        = read_ini_float("UI", "mini_hud_x", -1.0f, g_ini_path);
    g_cfg.mini_hud_y        = read_ini_float("UI", "mini_hud_y", -1.0f, g_ini_path);
    g_cfg.mini_hud_scale    = clamp_cfg_f(read_ini_float("UI", "mini_hud_scale", 1.0f, g_ini_path), 0.70f, 1.80f);
    g_cfg.hud2_enabled      = read_ini_int("UI", "hud2_enabled", 1, g_ini_path) != 0;
    g_cfg.hud2_x            = read_ini_float("UI", "hud2_x", -1.0f, g_ini_path);
    g_cfg.hud2_y            = read_ini_float("UI", "hud2_y", -1.0f, g_ini_path);
    g_cfg.hud2_advisor      = read_ini_int("UI", "hud2_advisor", 1, g_ini_path) != 0;
    g_cfg.hud_digit_style   = clamp_cfg_i(read_ini_int("UI", "hud_digit_style", 0, g_ini_path), 0, 2);
    g_cfg.hud_tach_mode     = clamp_cfg_i(read_ini_int("UI", "hud_tach_mode", 2, g_ini_path), 0, 2);
    g_cfg.check_updates     = read_ini_int("UI", "check_updates", 1, g_ini_path) != 0;
    g_cfg.show_update_toast = read_ini_int("UI", "show_update_toast", 1, g_ini_path) != 0;
    g_cfg.wiki_auto_search  = read_ini_int("UI", "wiki_auto_search", 1, g_ini_path) != 0;

    if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
}

inline void save_config() {
    if (g_ini_path[0] == '\0') return;
    PluginConfig s = get_cfg_snapshot();

    write_ini_int("Meta", "config_version", PLUGIN_CONFIG_VERSION, g_ini_path);

    write_ini_int("Modules", "ffb_hook", s.mod_ffb_hook ? 1 : 0, g_ini_path);
    write_ini_int("Modules", "diff_hook", s.mod_diff_hook ? 1 : 0, g_ini_path);
    write_ini_int("Modules", "gas_hook", s.mod_gas_hook ? 1 : 0, g_ini_path);
    write_ini_int("Modules", "raycast", s.mod_raycast ? 1 : 0, g_ini_path);
    write_ini_int("Modules", "surfaces", s.mod_surfaces ? 1 : 0, g_ini_path);
    write_ini_int("Modules", "allow_net", s.allow_net ? 1 : 0, g_ini_path);

    write_ini_int("Blur", "enabled", s.blur_enabled ? 1 : 0, g_ini_path);
    write_ini_float("Blur", "start_kmh", s.start_kmh, g_ini_path);
    write_ini_float("Blur", "max_kmh", s.max_kmh, g_ini_path);
    write_ini_float("Blur", "strength", s.strength, g_ini_path);
    write_ini_float("Blur", "clear_radius", s.clear_radius, g_ini_path);
    write_ini_int("Blur", "samples", s.samples, g_ini_path);
    write_ini_float("Blur", "vignette", s.vignette, g_ini_path);

    write_ini_int("Aero", "body_shape", s.body_shape, g_ini_path);
    write_ini_int("Aero", "aero_cd_auto", s.aero_cd_auto ? 1 : 0, g_ini_path);
    write_ini_float("Aero", "aero_cd", s.aero_cd, g_ini_path);
    write_ini_float("Aero", "aero_front_pct", s.aero_front_pct, g_ini_path);
    write_ini_int("Aero", "slipstream_enabled", s.slipstream_enabled ? 1 : 0, g_ini_path);
    write_ini_int("Downforce", "bump_stability", s.bump_stability ? 1 : 0, g_ini_path);
    write_ini_float("Downforce", "anti_bounce", s.anti_bounce, g_ini_path);

    write_ini_int("Tire", "tire_type", s.tire_type, g_ini_path);
    write_ini_int("Tire", "tire_width_auto", s.tire_width_auto ? 1 : 0, g_ini_path);
    write_ini_float("Tire", "tire_width_mm", s.tire_width_mm, g_ini_path);
    write_ini_float("Tire", "staggered_rear_mm", s.staggered_rear_mm, g_ini_path);
    write_ini_int("Tire", "wheel_radius_auto", s.wheel_radius_auto ? 1 : 0, g_ini_path);
    write_ini_float("Tire", "wheel_radius_m", s.wheel_radius_m, g_ini_path);
    write_ini_int("Tire", "weather_mode", s.weather_mode, g_ini_path);

    write_ini_int("Brakes", "brake_type", s.brake_type, g_ini_path);
    write_ini_float("Brakes", "brake_bias_pct", s.brake_bias_pct, g_ini_path);
    write_ini_float("Brakes", "brake_force_pct", s.brake_force_pct, g_ini_path);

    write_ini_int("Suspension", "preset", s.susp_preset, g_ini_path);
    write_ini_int("Suspension", "weight_front_auto", s.weight_front_auto ? 1 : 0, g_ini_path);
    write_ini_float("Suspension", "weight_front_pct", s.weight_front_pct, g_ini_path);
    write_ini_float("Assist", "speed_rumble", s.speed_rumble, g_ini_path);

    write_ini_int("Axle", "enabled", s.axle_physics_enabled ? 1 : 0, g_ini_path);
    write_ini_int("Axle", "drive_override", s.drive_override, g_ini_path);
    write_ini_int("Axle", "diff_type", s.diff_type, g_ini_path);
    write_ini_float("Axle", "lsd_lock_pct", s.lsd_lock_pct, g_ini_path);
    write_ini_float("Axle", "steer_stabilizer", s.steer_stabilizer, g_ini_path);
    write_ini_int("Axle", "shifter_mode", s.shifter_mode, g_ini_path);
    write_ini_int("Axle", "launch_control", s.launch_control ? 1 : 0, g_ini_path);
    write_ini_float("Axle", "launch_rpm", s.launch_rpm, g_ini_path);
    write_ini_int("Axle", "drift_mode", s.drift_mode ? 1 : 0, g_ini_path);
    write_ini_float("Axle", "handbrake_strength", s.handbrake_strength, g_ini_path);
    write_ini_float("Axle", "anti_roll", s.anti_roll, g_ini_path);
    write_ini_float("Axle", "anti_pitch", s.anti_pitch, g_ini_path);
    write_ini_float("Axle", "weight_transfer", s.weight_transfer, g_ini_path);
    write_ini_float("Axle", "flat_spot", s.wheel_lock_ffb, g_ini_path);
    write_ini_int("Axle", "downshift_protect", s.downshift_protect ? 1 : 0, g_ini_path);
    write_ini_int("Axle", "seq_down_joy_btn", s.seq_down_joy_btn, g_ini_path);
    write_ini_int("Axle", "seq_down_dik", s.seq_down_dik, g_ini_path);

    write_ini_int("FFB", "enabled", s.ffb_enabled ? 1 : 0, g_ini_path);
    write_ini_int("FFB", "invert", s.ffb_invert ? 1 : 0, g_ini_path);
    write_ini_float("FFB", "overall_gain", s.ffb_overall_gain, g_ini_path);
    write_ini_float("FFB", "sat_gain", s.ffb_sat_gain, g_ini_path);
    write_ini_float("FFB", "understeer_drop", s.ffb_understeer_drop, g_ini_path);
    write_ini_float("FFB", "oversteer_sat", s.ffb_oversteer_sat, g_ini_path);
    write_ini_float("FFB", "bump_gain", s.ffb_bump_gain, g_ini_path);
    write_ini_float("FFB", "road_gain", s.ffb_road_gain, g_ini_path);
    write_ini_float("FFB", "scrub_gain", s.ffb_scrub_gain, g_ini_path);
    write_ini_float("FFB", "min_force", s.ffb_min_force, g_ini_path);
    write_ini_float("FFB", "damper", s.ffb_damper, g_ini_path);
    write_ini_float("FFB", "engine_res", s.ffb_engine_res, g_ini_path);

    write_ini_int("UI", "ui_theme", s.ui_theme, g_ini_path);
    write_ini_int("UI", "ui_lang", s.ui_lang, g_ini_path);
    write_ini_int("UI", "menu_joy_btn", s.menu_joy_btn, g_ini_path);
    write_ini_int("UI", "auto_preset", s.auto_preset ? 1 : 0, g_ini_path);
    write_ini_int("UI", "abs_level", s.abs_level, g_ini_path);
    write_ini_int("UI", "esp_level", s.esp_level, g_ini_path);
    write_ini_int("UI", "ui_advanced", s.ui_advanced ? 1 : 0, g_ini_path);
    write_ini_int("UI", "mini_hud_enabled", s.mini_hud_enabled ? 1 : 0, g_ini_path);
    write_ini_int("UI", "mini_hud_mode", s.mini_hud_mode, g_ini_path);
    write_ini_float("UI", "mini_hud_x", s.mini_hud_x, g_ini_path);
    write_ini_float("UI", "mini_hud_y", s.mini_hud_y, g_ini_path);
    write_ini_float("UI", "mini_hud_scale", s.mini_hud_scale, g_ini_path);
    write_ini_int("UI", "hud2_enabled", s.hud2_enabled ? 1 : 0, g_ini_path);
    write_ini_float("UI", "hud2_x", s.hud2_x, g_ini_path);
    write_ini_float("UI", "hud2_y", s.hud2_y, g_ini_path);
    write_ini_int("UI", "hud2_advisor", s.hud2_advisor ? 1 : 0, g_ini_path);
    write_ini_int("UI", "hud_digit_style", s.hud_digit_style, g_ini_path);
    write_ini_int("UI", "hud_tach_mode", s.hud_tach_mode, g_ini_path);
    write_ini_int("UI", "check_updates", s.check_updates ? 1 : 0, g_ini_path);
    write_ini_int("UI", "show_update_toast", s.show_update_toast ? 1 : 0, g_ini_path);
    write_ini_int("UI", "wiki_auto_search", s.wiki_auto_search ? 1 : 0, g_ini_path);
}

// =============================================================================
// Per-vehicle profile persistence: plugins/profiles/<car_slug>.ini
// =============================================================================
inline void build_profile_path(const char* slug, char* out, size_t outSz) {
    if (!out || outSz == 0) return;
    char safe[96];
    sanitize_profile_slug(slug, safe, sizeof(safe));
    std::snprintf(out, outSz, "%s\\%s.ini", g_profiles_dir[0] ? g_profiles_dir : "profiles", safe);
}

inline bool load_car_profile(const char* slug) {
    if (!slug || !slug[0] || g_profiles_dir[0] == '\0') return false;
    char pPath[MAX_PATH];
    build_profile_path(slug, pPath, sizeof(pPath));
    DWORD attr = GetFileAttributesA(pPath);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        g_tel.has_car_profile.store(false, std::memory_order_relaxed);
        if (g_tel.car_cs_init) {
            EnterCriticalSection(&g_tel.car_cs);
            std::strncpy(g_tel.active_profile_path, pPath, MAX_PATH - 1);
            g_tel.active_profile_path[MAX_PATH - 1] = '\0';
            LeaveCriticalSection(&g_tel.car_cs);
        }
        return false;
    }

    if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
    g_cfg.downforce_enabled    = true;
    g_cfg.tire_enabled         = true;
    g_cfg.axle_physics_enabled = true;
    g_cfg.bump_stability       = true;
    apply_body_shape(read_ini_int("Profile", "body_shape", g_cfg.body_shape, pPath), false);
    g_cfg.aero_cd_auto       = read_ini_int("Profile", "aero_cd_auto", g_cfg.aero_cd_auto ? 1 : 0, pPath) != 0;
    g_cfg.aero_cd            = clamp_cfg_f(read_ini_float("Profile", "aero_cd", g_cfg.aero_cd, pPath), 0.22f, 0.55f);
    g_cfg.aero_front_pct     = clamp_cfg_f(read_ini_float("Profile", "aero_front_pct", g_cfg.aero_front_pct, pPath), 25.0f, 65.0f);
    g_cfg.slipstream_enabled = read_ini_int("Profile", "slipstream_enabled", g_cfg.slipstream_enabled ? 1 : 0, pPath) != 0;

    apply_tire_type(read_ini_int("Profile", "tire_type", g_cfg.tire_type, pPath));
    g_cfg.tire_width_auto    = read_ini_int("Profile", "tire_width_auto", g_cfg.tire_width_auto ? 1 : 0, pPath) != 0;
    g_cfg.tire_width_mm      = clamp_cfg_f(read_ini_float("Profile", "tire_width_mm", g_cfg.tire_width_mm, pPath), 195.0f, 325.0f);
    g_cfg.staggered_rear_mm  = clamp_cfg_f(read_ini_float("Profile", "staggered_rear_mm", g_cfg.staggered_rear_mm, pPath), 0.0f, 80.0f);
    g_cfg.wheel_radius_auto  = read_ini_int("Profile", "wheel_radius_auto", g_cfg.wheel_radius_auto ? 1 : 0, pPath) != 0;
    g_cfg.wheel_radius_m     = clamp_cfg_f(read_ini_float("Profile", "wheel_radius_m", g_cfg.wheel_radius_m, pPath), 0.26f, 0.46f);

    apply_brake_type(read_ini_int("Profile", "brake_type", g_cfg.brake_type, pPath));
    g_cfg.brake_bias_pct     = clamp_cfg_f(read_ini_float("Profile", "brake_bias_pct", g_cfg.brake_bias_pct, pPath), 50.0f, 75.0f);
    g_cfg.brake_force_pct    = clamp_cfg_f(read_ini_float("Profile", "brake_force_pct", g_cfg.brake_force_pct, pPath), 60.0f, 130.0f);

    g_cfg.susp_preset        = clamp_cfg_i(read_ini_int("Profile", "susp_preset", g_cfg.susp_preset, pPath), 0, 2);
    g_cfg.anti_roll          = clamp_cfg_f(read_ini_float("Profile", "anti_roll", g_cfg.anti_roll, pPath), 0.0f, 1.5f);
    g_cfg.anti_pitch         = clamp_cfg_f(read_ini_float("Profile", "anti_pitch", g_cfg.anti_pitch, pPath), 0.0f, 1.5f);
    g_cfg.weight_transfer    = clamp_cfg_f(read_ini_float("Profile", "weight_transfer", g_cfg.weight_transfer, pPath), 0.0f, 1.5f);
    g_cfg.weight_front_auto  = read_ini_int("Profile", "weight_front_auto", g_cfg.weight_front_auto ? 1 : 0, pPath) != 0;
    g_cfg.weight_front_pct   = clamp_cfg_f(read_ini_float("Profile", "weight_front_pct", g_cfg.weight_front_pct, pPath), 40.0f, 62.0f);
    g_cfg.anti_bounce        = clamp_cfg_f(read_ini_float("Profile", "anti_bounce", g_cfg.anti_bounce, pPath), 0.0f, 1.0f);

    g_cfg.drive_override     = clamp_cfg_i(read_ini_int("Profile", "drive_override", g_cfg.drive_override, pPath), 0, 3);
    int wikiDrive            = read_ini_int("Profile", "wiki_drive", 0, pPath);
    if (g_cfg.drive_override == 0 && wikiDrive >= 1 && wikiDrive <= 3) {
        g_tel.detected_drive.store(wikiDrive, std::memory_order_relaxed);
    }
    g_cfg.diff_type          = clamp_cfg_i(read_ini_int("Profile", "diff_type", g_cfg.diff_type, pPath), 0, 2);
    g_cfg.lsd_lock_pct       = clamp_cfg_f(read_ini_float("Profile", "lsd_lock_pct", g_cfg.lsd_lock_pct, pPath), 10.0f, 95.0f);
    g_cfg.shifter_mode       = clamp_cfg_i(read_ini_int("Profile", "shifter_mode", g_cfg.shifter_mode, pPath), 0, 2);
    g_cfg.launch_control     = read_ini_int("Profile", "launch_control", g_cfg.launch_control ? 1 : 0, pPath) != 0;
    g_cfg.launch_rpm         = clamp_cfg_f(read_ini_float("Profile", "launch_rpm", g_cfg.launch_rpm, pPath), 2800.0f, 6200.0f);
    g_cfg.drift_mode         = read_ini_int("Profile", "drift_mode", g_cfg.drift_mode ? 1 : 0, pPath) != 0;
    g_cfg.handbrake_strength = clamp_cfg_f(read_ini_float("Profile", "handbrake_strength", g_cfg.handbrake_strength, pPath), 0.30f, 1.30f);
    apply_abs_level(read_ini_int("Profile", "abs_level", g_cfg.abs_level, pPath));
    apply_esp_level(read_ini_int("Profile", "esp_level", g_cfg.esp_level, pPath));
    g_cfg.ffb_overall_gain   = clamp_cfg_f(read_ini_float("Profile", "ffb_overall_gain", g_cfg.ffb_overall_gain, pPath), 0.0f, 200.0f);
    if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);

    g_tel.has_car_profile.store(true, std::memory_order_relaxed);
    if (g_tel.car_cs_init) {
        EnterCriticalSection(&g_tel.car_cs);
        std::strncpy(g_tel.active_profile_path, pPath, MAX_PATH - 1);
        g_tel.active_profile_path[MAX_PATH - 1] = '\0';
        LeaveCriticalSection(&g_tel.car_cs);
    }

    char logBuf[320];
    std::snprintf(logBuf, sizeof(logBuf), "[PROFILE] Loaded car profile: %s", pPath);
    log_file_line(logBuf, true);
    return true;
}

inline bool save_car_profile(const char* slug) {
    if (!slug || !slug[0] || g_profiles_dir[0] == '\0') return false;
    CreateDirectoryA(g_profiles_dir, nullptr);
    char pPath[MAX_PATH];
    build_profile_path(slug, pPath, sizeof(pPath));
    PluginConfig s = get_cfg_snapshot();

    char carNm[128] = {0};
    get_car_name(carNm, sizeof(carNm));
    WritePrivateProfileStringA("Profile", "car_name", carNm, pPath);
    write_ini_int("Profile", "body_shape", s.body_shape, pPath);
    write_ini_int("Profile", "aero_cd_auto", s.aero_cd_auto ? 1 : 0, pPath);
    write_ini_float("Profile", "aero_cd", s.aero_cd, pPath);
    write_ini_float("Profile", "aero_front_pct", s.aero_front_pct, pPath);
    write_ini_int("Profile", "slipstream_enabled", s.slipstream_enabled ? 1 : 0, pPath);

    write_ini_int("Profile", "tire_type", s.tire_type, pPath);
    write_ini_int("Profile", "tire_width_auto", s.tire_width_auto ? 1 : 0, pPath);
    write_ini_float("Profile", "tire_width_mm", s.tire_width_mm, pPath);
    write_ini_float("Profile", "staggered_rear_mm", s.staggered_rear_mm, pPath);
    write_ini_int("Profile", "wheel_radius_auto", s.wheel_radius_auto ? 1 : 0, pPath);
    write_ini_float("Profile", "wheel_radius_m", s.wheel_radius_m, pPath);

    write_ini_int("Profile", "brake_type", s.brake_type, pPath);
    write_ini_float("Profile", "brake_bias_pct", s.brake_bias_pct, pPath);
    write_ini_float("Profile", "brake_force_pct", s.brake_force_pct, pPath);

    write_ini_int("Profile", "susp_preset", s.susp_preset, pPath);
    write_ini_float("Profile", "anti_roll", s.anti_roll, pPath);
    write_ini_float("Profile", "anti_pitch", s.anti_pitch, pPath);
    write_ini_float("Profile", "weight_transfer", s.weight_transfer, pPath);
    write_ini_int("Profile", "weight_front_auto", s.weight_front_auto ? 1 : 0, pPath);
    write_ini_float("Profile", "weight_front_pct", s.weight_front_pct, pPath);
    write_ini_float("Profile", "anti_bounce", s.anti_bounce, pPath);

    write_ini_int("Profile", "drive_override", s.drive_override, pPath);
    write_ini_int("Profile", "wiki_drive", g_tel.detected_drive.load(std::memory_order_relaxed), pPath);
    write_ini_int("Profile", "diff_type", s.diff_type, pPath);
    write_ini_float("Profile", "lsd_lock_pct", s.lsd_lock_pct, pPath);
    write_ini_int("Profile", "shifter_mode", s.shifter_mode, pPath);
    write_ini_int("Profile", "launch_control", s.launch_control ? 1 : 0, pPath);
    write_ini_float("Profile", "launch_rpm", s.launch_rpm, pPath);
    write_ini_int("Profile", "drift_mode", s.drift_mode ? 1 : 0, pPath);
    write_ini_float("Profile", "handbrake_strength", s.handbrake_strength, pPath);
    write_ini_int("Profile", "abs_level", s.abs_level, pPath);
    write_ini_int("Profile", "esp_level", s.esp_level, pPath);
    write_ini_float("Profile", "ffb_overall_gain", s.ffb_overall_gain, pPath);

    g_tel.has_car_profile.store(true, std::memory_order_relaxed);
    if (g_tel.car_cs_init) {
        EnterCriticalSection(&g_tel.car_cs);
        std::strncpy(g_tel.active_profile_path, pPath, MAX_PATH - 1);
        g_tel.active_profile_path[MAX_PATH - 1] = '\0';
        LeaveCriticalSection(&g_tel.car_cs);
    }

    char logBuf[320];
    std::snprintf(logBuf, sizeof(logBuf), "[PROFILE] Saved car profile: %s", pPath);
    log_file_line(logBuf, true);
    return true;
}

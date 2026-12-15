#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "scssdk_telemetry.h"

enum class CarClass : int {
    Unknown  = 0,
    Civilian = 1,
    Sport    = 2,
    Supercar = 3,
    Truck    = 4
};

enum class TireType : int {
    Slick        = 0,
    SemiSlick    = 1,
    Street       = 2,
    NarrowStreet = 3 // Drift / soft tall sidewall street
};

enum class BrakeType : int {
    CastIron      = 0, // Civilian cast iron (~430C fade)
    Standard      = 0, // Alias
    Sport         = 1, // Slotted/drilled (~560C)
    Ceramic       = 2, // Ceramic composite (~700C)
    CarbonCeramic = 3  // Carbon-ceramic (~850C, cold bite <150C weaker)
};

enum class DriveType : int {
    Auto = 0,
    FWD  = 1,
    RWD  = 2,
    AWD  = 3
};

enum class DiffType : int {
    Open   = 0,
    LSD    = 1,
    Welded = 2
};

enum class ShifterMode : int {
    Normal    = 0,
    ShiftLock = 1,
    RevMatch  = 2
};

enum class BodyShape : int {
    Sedan      = 0, // Cd ~0.27, low-mid df
    HatchCoupe = 1, // Cd ~0.31, balanced df
    Supercar   = 2, // Cd ~0.34, high df + rear bias
    ClassicSUV = 3  // Cd ~0.40, minimal df
};

enum class ControlShifterType : int {
    Unknown   = 0,
    Arcade    = 1,
    Automatic = 2,
    Manual    = 3,
    HShifter  = 4
};

enum class SurfaceKind : uint8_t {
    Asphalt = 0,
    Cobble  = 1,
    Gravel  = 2,
    Dirt    = 3,
    Grass   = 4
};

enum class WeatherMode : int {
    Auto   = 0, // wipers + ambient hint
    Dry    = 1,
    Rain   = 2,
    Winter = 3
};

enum class UiTheme : int {
    HydrogenDark = 0,
    CarbonSlate  = 1,
    CobaltSteel  = 2,
    EmberDark    = 3
};

inline const char* drive_type_name(DriveType d) {
    switch (d) {
        case DriveType::FWD: return "FWD";
        case DriveType::RWD: return "RWD";
        case DriveType::AWD: return "AWD";
        default:             return "AUTO";
    }
}

inline const char* diff_type_name(DiffType d) {
    switch (d) {
        case DiffType::LSD:    return "LSD";
        case DiffType::Welded: return "WELD";
        default:               return "OPEN";
    }
}

inline const char* body_shape_name_en(BodyShape b) {
    switch (b) {
        case BodyShape::HatchCoupe: return "Hatch/Coupe";
        case BodyShape::Supercar:   return "Supercar";
        case BodyShape::ClassicSUV: return "Classic/SUV";
        default:                    return "Sedan";
    }
}

inline const char* body_shape_name_ru(BodyShape b) {
    switch (b) {
        case BodyShape::HatchCoupe: return "Хэтч/Купе";
        case BodyShape::Supercar:   return "Суперкар";
        case BodyShape::ClassicSUV: return "Классика/SUV";
        default:                    return "Седан";
    }
}

inline const char* tire_type_name_ru(TireType t) {
    switch (t) {
        case TireType::Slick:        return "Слик";
        case TireType::SemiSlick:    return "Полуслик";
        case TireType::Street:       return "Дорожная";
        case TireType::NarrowStreet: return "Дрифт шины";
        default:                     return "Полуслик";
    }
}

inline const char* tire_type_name_en(TireType t) {
    switch (t) {
        case TireType::Slick:        return "Slick";
        case TireType::SemiSlick:    return "Semi-Slick";
        case TireType::Street:       return "Street";
        case TireType::NarrowStreet: return "Drift Tire";
        default:                     return "Semi-Slick";
    }
}

inline const char* car_class_name_ru(CarClass c) {
    switch (c) {
        case CarClass::Civilian: return "Гражданский";
        case CarClass::Sport:    return "Спорт";
        case CarClass::Supercar: return "Суперкар";
        case CarClass::Truck:    return "Тягач (Выкл)";
        default:                 return "Не определён";
    }
}

inline const char* car_class_name_en(CarClass c) {
    switch (c) {
        case CarClass::Civilian: return "Civilian";
        case CarClass::Sport:    return "Sport";
        case CarClass::Supercar: return "Supercar";
        case CarClass::Truck:    return "Truck (Off)";
        default:                 return "Unknown";
    }
}

struct TelemetryState {
    std::atomic<float>   speed_mps{0.0f};
    std::atomic<float>   steer{0.0f};
    std::atomic<float>   throttle{0.0f};
    std::atomic<float>   brake{0.0f};
    std::atomic<float>   clutch{0.0f};
    std::atomic<float>   input_clutch{0.0f};
    std::atomic<float>   rpm{0.0f};
    std::atomic<int32_t> gear{0};
    std::atomic<bool>    paused{true};
    std::atomic<bool>    running{false};
    std::atomic<bool>    wipers{false};
    std::atomic<bool>    parking_brake{false};
    std::atomic<bool>    has_trailer{false};

    // World placement (from SCS truck.world.placement) for exact player-vs-AI vehicle matching
    std::atomic<double>  world_x{0.0};
    std::atomic<double>  world_y{0.0};
    std::atomic<double>  world_z{0.0};
    std::atomic<float>   world_heading{0.0f};
    std::atomic<bool>    has_world_pos{false};

    // Navigation & cluster channels
    std::atomic<float>   nav_speed_limit_mps{0.0f};
    std::atomic<float>   nav_dist_m{0.0f};
    std::atomic<float>   nav_eta_s{0.0f};
    std::atomic<float>   fuel_liters{0.0f};
    std::atomic<float>   fuel_capacity{70.0f};
    std::atomic<float>   fuel_range_km{0.0f};
    std::atomic<float>   wear_engine{0.0f};
    std::atomic<float>   wear_transmission{0.0f};
    std::atomic<float>   wear_chassis{0.0f};
    std::atomic<float>   wear_wheels{0.0f};
    std::atomic<float>   cruise_mps{0.0f};
    std::atomic<bool>    blinker_l{false};
    std::atomic<bool>    blinker_r{false};
    std::atomic<bool>    hazard{false};

    // Detected vehicle & control config from SCS_TELEMETRY_EVENT_configuration
    std::atomic<int>      detected_class{0};
    std::atomic<int>      detected_drive{0};   // Effective auto DriveType (SDK or Wiki/DB corrected)
    std::atomic<int>      mod_native_drive{0}; // Raw DriveType reported by SCS mod before Wiki/DB override
    std::atomic<int>      control_shifter{0}; // ControlShifterType
    std::atomic<float>    car_rpm_limit{0.0f};
    std::atomic<uint32_t> car_wheel_count{0};
    std::atomic<float>    car_wheelbase{2.70f};
    std::atomic<float>    car_track_width{1.60f};
    std::atomic<uint32_t> config_gen{0};
    CRITICAL_SECTION      car_cs{};
    bool                  car_cs_init{false};
    char                  car_name[128]{"Not loaded"};
    char                  car_slug[96]{"default"};
    char                  car_brand_id[48]{""};
    char                  car_veh_id[64]{""};
    char                  active_profile_path[MAX_PATH]{""};
    std::atomic<bool>     has_car_profile{false};

    // Per-wheel config (indexed by SDK wheel index 0..3) & live channels
    std::atomic<float>    wheel_radius[4]{{0.33f}, {0.33f}, {0.33f}, {0.33f}};
    std::atomic<bool>     wheel_powered[4]{{false}, {false}, {false}, {false}};
    std::atomic<bool>     wheel_steerable[4]{{true}, {true}, {false}, {false}};
    std::atomic<bool>     wheel_is_front[4]{{true}, {true}, {false}, {false}};
    std::atomic<bool>     wheel_is_left[4]{{true}, {false}, {true}, {false}};
    std::atomic<bool>     has_wheel_cfg{false};

    std::atomic<float>    wheel_susp_deflect[4]{{0.0f}, {0.0f}, {0.0f}, {0.0f}};
    std::atomic<bool>     wheel_on_ground[4]{{true}, {true}, {true}, {true}};
    std::atomic<float>    wheel_ang_vel[4]{{0.0f}, {0.0f}, {0.0f}, {0.0f}};     // rev/s
    std::atomic<float>    wheel_steer_rot[4]{{0.0f}, {0.0f}, {0.0f}, {0.0f}};   // rotations [-0.25..0.25]
    std::atomic<uint32_t> wheel_substance[4]{{0}, {0}, {0}, {0}};
    std::atomic<uint8_t>  substance_kind[128]{};

    // Live physics diagnostics (updated every physics tick, shown in ImGui overlay)
    std::atomic<uint32_t> dbg_ticks{0};
    std::atomic<float>    dbg_raw_mass{0.0f};
    std::atomic<float>    dbg_downforce_g{0.0f};
    std::atomic<float>    dbg_yaw_rate{0.0f};
    std::atomic<float>    dbg_slip_deg{0.0f};
    std::atomic<float>    dbg_front_slip_deg{0.0f};
    std::atomic<float>    dbg_rear_slip_deg{0.0f};
    std::atomic<float>    dbg_front_load_pct{50.0f};
    std::atomic<int>      dbg_active_drive{0};
    std::atomic<float>    dbg_esp_decel{0.0f};
    std::atomic<bool>     dbg_esp_active{false};
    std::atomic<bool>     dbg_abs_active{false};
    std::atomic<float>    dbg_tire_grip{1.0f};
    std::atomic<int>      dbg_kamm_state{0}; // 0=ok, 1=edge(6-11), 2=slide(12+), 3=trail, 4=understeer, 5=oversteer
    std::atomic<float>    ambient_temp{22.0f};
    std::atomic<uint32_t> game_time_mins{0};
    std::atomic<double>   pos_x{0.0};
    std::atomic<double>   pos_y{0.0};
    std::atomic<double>   pos_z{0.0};
    std::atomic<bool>     has_pos{false};
    std::atomic<bool>     reset_thermals{true};
    std::atomic<float>    dbg_g_lat{0.0f};  // + = right (inertia in left turn)
    std::atomic<float>    dbg_g_long{0.0f}; // + = forward (braking weight transfer)
    // 0=FL, 1=FR, 2=RL, 3=RR
    std::atomic<float>    dbg_tire_temp[4]{{22.0f}, {22.0f}, {22.0f}, {22.0f}};
    std::atomic<float>    dbg_brake_temp[4]{{22.0f}, {22.0f}, {22.0f}, {22.0f}};

    // v3.0 diagnostics
    std::atomic<float>    dbg_ffb_total{0.0f};      // -1..1
    std::atomic<float>    dbg_ffb_sat{0.0f};
    std::atomic<float>    dbg_ffb_bumps{0.0f};
    std::atomic<bool>     dbg_ffb_clip{false};
    std::atomic<bool>     dbg_ffb_ready{false};
    std::atomic<bool>     dbg_hw_damper_ok{false};
    std::atomic<bool>     dbg_hw_friction_ok{false};
    std::atomic<bool>     dbg_dinput_attached{false};
    std::atomic<float>    dbg_raw_steer_norm{0.0f}; // from DirectInput8 when available
    std::atomic<float>    dbg_raw_steer_vel{0.0f};  // norm/s from DirectInput8 (2nd-order alpha-beta observer)
    std::atomic<float>    dbg_raw_steer_vel_car{0.0f}; // car-frame steering velocity norm/s (+ = left turn)
    std::atomic<int>      dbg_di_axis_sign{+1};     // +1: CCW/+steer is +DI torque direction (Simagic/DD/PID std -> carToDi=-1); -1: inverted
    std::atomic<bool>     dbg_di_axis_verified{false};
    std::atomic<float>    dbg_slipstream_pct{0.0f};
    std::atomic<float>    dbg_slipstream_dist{0.0f};
    std::atomic<float>    dbg_drag_g{0.0f};
    std::atomic<float>    dbg_diff_bias{0.0f};
    std::atomic<float>    dbg_surface_grip[4]{{1.0f}, {1.0f}, {1.0f}, {1.0f}};
    std::atomic<bool>     dbg_handbrake_active{false};
    std::atomic<bool>     dbg_launch_active{false};
    std::atomic<bool>     dbg_revmatch_active{false};
    std::atomic<bool>     dbg_shiftlock_active{false};
    std::atomic<bool>     dbg_angvel_hook_ok{false};
    std::atomic<bool>     dbg_raycast_ready{false};
    std::atomic<bool>     dbg_weather_wet{false};
    std::atomic<int>      dbg_last_wheel_btn{0};    // 1..128 captured for binding
    std::atomic<uint32_t> wheel_btn_seq{0};         // incremented on every press edge (latched for UI)
    std::atomic<bool>     block_di_keyboard{false}; // blocks GUID_SysKeyboard while typing in UI
    std::atomic<bool>     mod_strict_fwd{false};    // true when mod chassis explicitly reports front-only powered wheels
    std::atomic<bool>     mod_strict_rwd{false};    // true when mod chassis explicitly reports rear-only powered wheels
    std::atomic<float>    sdk_avg_wheel_radius{0.33f};

    // v3.1 TC cut + Sequential Downshift Protection state
    std::atomic<bool>     dbg_tc_cut_active{false};
    std::atomic<bool>     block_shift_down{false};
    std::atomic<bool>     downshift_blocked_fx{false};
    std::atomic<uint64_t> overrev_protect_until_ms{0};
    std::atomic<int>      last_di_joy_btn{0};
    std::atomic<uint64_t> last_di_joy_btn_ms{0};
    std::atomic<void*>    last_di_joy_dev{nullptr};
    std::atomic<int>      last_di_kbd_ofs{0};
    std::atomic<uint64_t> last_di_kbd_ms{0};
    std::atomic<int>      active_seq_down_btn{0};
    std::atomic<void*>    active_seq_down_dev{nullptr};
    std::atomic<int>      active_seq_down_dik{0};
    std::atomic<bool>     config_dirty_async{false};
};

inline TelemetryState g_tel;
inline scs_log_t g_scs_log = nullptr;

// Returns effective native drivetrain override (0 = keep mod's native axles, 1=FWD, 2=RWD, 3=AWD).
// When Drive Override is Auto (0) and Wiki/DB corrected detected_drive != mod_native_drive, actively converts ETS2 axles.
inline int resolve_target_native_drive(int driveOverride, int carClass) {
    if (carClass == static_cast<int>(CarClass::Truck)) return 0;
    if (driveOverride >= 1 && driveOverride <= 3) return driveOverride;
    int det = g_tel.detected_drive.load(std::memory_order_relaxed);
    int modNat = g_tel.mod_native_drive.load(std::memory_order_relaxed);
    if (det >= 1 && det <= 3 && modNat >= 1 && modNat <= 3 && det != modNat) {
        return det;
    }
    return 0;
}

inline void init_telemetry_sync() {
    if (!g_tel.car_cs_init) {
        InitializeCriticalSection(&g_tel.car_cs);
        g_tel.car_cs_init = true;
    }
}

inline void destroy_telemetry_sync() {
    if (g_tel.car_cs_init) {
        DeleteCriticalSection(&g_tel.car_cs);
        g_tel.car_cs_init = false;
    }
}

inline void sanitize_profile_slug(const char* src, char* out, size_t outSz) {
    if (!out || outSz < 4) return;
    if (!src || !src[0]) {
        std::snprintf(out, outSz, "default_car");
        return;
    }
    // Strip [...] tags and convert invalid Win32/non-ASCII chars to '_'
    size_t j = 0;
    bool inBracket = false;
    bool prevUnderscore = true;
    for (size_t i = 0; src[i] && j + 1 < outSz; ++i) {
        unsigned char uc = static_cast<unsigned char>(src[i]);
        if (uc == '[' || uc == '(') { inBracket = true; continue; }
        if (uc == ']' || uc == ')') { inBracket = false; continue; }
        if (inBracket) continue;

        bool ok = (uc >= 'a' && uc <= 'z') ||
                  (uc >= 'A' && uc <= 'Z') ||
                  (uc >= '0' && uc <= '9');
        if (ok) {
            out[j++] = (uc >= 'A' && uc <= 'Z') ? static_cast<char>(uc + 32) : static_cast<char>(uc);
            prevUnderscore = false;
        } else if (!prevUnderscore && j > 0) {
            out[j++] = '_';
            prevUnderscore = true;
        }
    }
    while (j > 0 && out[j - 1] == '_') --j;
    out[j] = '\0';
    if (j == 0 ||
        _stricmp(out, "con") == 0 || _stricmp(out, "nul") == 0 ||
        _stricmp(out, "prn") == 0 || _stricmp(out, "aux") == 0) {
        std::snprintf(out, outSz, "car_%s", j ? out : "unknown");
    }
}

inline void set_car_info(const char* fullName, const char* brandId, const char* vehId) {
    if (!g_tel.car_cs_init) return;
    EnterCriticalSection(&g_tel.car_cs);
    std::strncpy(g_tel.car_name, fullName ? fullName : "Unknown", sizeof(g_tel.car_name) - 1);
    g_tel.car_name[sizeof(g_tel.car_name) - 1] = '\0';
    std::strncpy(g_tel.car_brand_id, brandId ? brandId : "", sizeof(g_tel.car_brand_id) - 1);
    g_tel.car_brand_id[sizeof(g_tel.car_brand_id) - 1] = '\0';
    std::strncpy(g_tel.car_veh_id, vehId ? vehId : "", sizeof(g_tel.car_veh_id) - 1);
    g_tel.car_veh_id[sizeof(g_tel.car_veh_id) - 1] = '\0';

    char rawSlug[192];
    if (brandId && brandId[0] && vehId && vehId[0]) {
        std::snprintf(rawSlug, sizeof(rawSlug), "%s_%s", brandId, vehId);
    } else {
        std::snprintf(rawSlug, sizeof(rawSlug), "%s", fullName ? fullName : "default");
    }
    sanitize_profile_slug(rawSlug, g_tel.car_slug, sizeof(g_tel.car_slug));
    LeaveCriticalSection(&g_tel.car_cs);
}

inline void set_car_name(const char* name) {
    set_car_info(name, "", "");
}

inline void get_car_name(char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    if (!g_tel.car_cs_init) {
        std::strncpy(out, g_tel.car_name, outSize - 1);
        out[outSize - 1] = '\0';
        return;
    }
    EnterCriticalSection(&g_tel.car_cs);
    std::strncpy(out, g_tel.car_name, outSize - 1);
    out[outSize - 1] = '\0';
    LeaveCriticalSection(&g_tel.car_cs);
}

inline void get_car_slug(char* out, size_t outSize) {
    if (!out || outSize == 0) return;
    out[0] = '\0';
    if (!g_tel.car_cs_init) {
        std::strncpy(out, g_tel.car_slug, outSize - 1);
        out[outSize - 1] = '\0';
        return;
    }
    EnterCriticalSection(&g_tel.car_cs);
    std::strncpy(out, g_tel.car_slug, outSize - 1);
    out[outSize - 1] = '\0';
    LeaveCriticalSection(&g_tel.car_cs);
}

inline FILE*             g_logFile         = nullptr;
inline CRITICAL_SECTION  g_logCs{};
inline std::atomic<bool> g_logCsReady{false};
inline std::atomic<bool> g_logShuttingDown{false};
inline LARGE_INTEGER     g_logFreq{};
inline LARGE_INTEGER     g_logStart{};
inline LARGE_INTEGER     g_logLastFlush{};
inline char              g_logPath[MAX_PATH] = {0};
inline size_t            g_logBytes = 0;
inline constexpr size_t  kMaxLogBytes = 256 * 1024;

inline double log_uptime_sec() {
    if (g_logFreq.QuadPart <= 0) return 0.0;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart - g_logStart.QuadPart) / static_cast<double>(g_logFreq.QuadPart);
}

inline void init_plugin_log(HMODULE hMod) {
    if (!g_logCsReady.load(std::memory_order_acquire)) {
        InitializeCriticalSection(&g_logCs);
        g_logCsReady.store(true, std::memory_order_release);
    }
    g_logShuttingDown.store(false, std::memory_order_release);
    QueryPerformanceFrequency(&g_logFreq);
    QueryPerformanceCounter(&g_logStart);
    g_logLastFlush = g_logStart;

    if (hMod && GetModuleFileNameA(hMod, g_logPath, MAX_PATH) > 0) {
        char* slash = std::strrchr(g_logPath, '\\');
        char* fslash = std::strrchr(g_logPath, '/');
        if (fslash && (!slash || fslash > slash)) slash = fslash;
        if (slash) *(slash + 1) = '\0';
        else g_logPath[0] = '\0';
        std::strncat(g_logPath, "ets2_car_enhance_debug.log", MAX_PATH - std::strlen(g_logPath) - 1);
    } else {
        std::strncpy(g_logPath, "ets2_car_enhance_debug.log", MAX_PATH - 1);
        g_logPath[MAX_PATH - 1] = '\0';
    }

    EnterCriticalSection(&g_logCs);
    if (g_logFile) {
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
    g_logFile = std::fopen(g_logPath, "w");
    g_logBytes = 0;
    if (g_logFile) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        int hdr = std::fprintf(g_logFile,
            "=== ets2_car_enhance v3.3.0 log | %04u-%02u-%02u %02u:%02u:%02u ===\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        if (hdr > 0) g_logBytes += static_cast<size_t>(hdr);
        std::fflush(g_logFile);
    }
    LeaveCriticalSection(&g_logCs);
}

inline void close_plugin_log() {
    g_logShuttingDown.store(true, std::memory_order_release);
    if (!g_logCsReady.load(std::memory_order_acquire)) return;
    EnterCriticalSection(&g_logCs);
    if (g_logFile) {
        std::fprintf(g_logFile, "[%8.3fs] === log closed ===\n", log_uptime_sec());
        std::fflush(g_logFile);
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
    LeaveCriticalSection(&g_logCs);
    // Intentionally keep g_logCs initialized until DLL unload to prevent UAF on late hook threads.
}

inline void log_file_line(const char* msg, bool forceFlush = false) {
    if (!msg || !g_logCsReady.load(std::memory_order_acquire) || g_logShuttingDown.load(std::memory_order_acquire)) return;
    if (!TryEnterCriticalSection(&g_logCs)) {
        // Never stall real-time physics ticks if another thread is flushing disk I/O unless forced
        if (!forceFlush) return;
        EnterCriticalSection(&g_logCs);
    }
    if (g_logFile && g_logBytes < kMaxLogBytes) {
        int written = std::fprintf(g_logFile, "[%8.3fs] %s\n", log_uptime_sec(), msg);
        if (written > 0) g_logBytes += static_cast<size_t>(written);
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        double sinceFlush = (g_logFreq.QuadPart > 0)
            ? static_cast<double>(now.QuadPart - g_logLastFlush.QuadPart) / static_cast<double>(g_logFreq.QuadPart)
            : 0.0;
        if (forceFlush || sinceFlush >= 2.0 || g_logBytes >= kMaxLogBytes) {
            std::fflush(g_logFile);
            g_logLastFlush = now;
        }
    }
    LeaveCriticalSection(&g_logCs);
}

inline void plugin_log(scs_log_type_t type, const char* msg) {
    if (g_scs_log) {
        g_scs_log(type, msg);
    }
    log_file_line(msg, true);
}

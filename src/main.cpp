#include <windows.h>
#include <cmath>
#include <cstring>
#include <cstdio>

#include "scssdk.h"
#include "scssdk_telemetry.h"
#include "eurotrucks2/scssdk_eut2.h"
#include "eurotrucks2/scssdk_telemetry_eut2.h"
#include "common/scssdk_telemetry_common_configs.h"
#include "common/scssdk_telemetry_common_channels.h"
#include "common/scssdk_telemetry_truck_common_channels.h"
#include "common/scssdk_telemetry_trailer_common_channels.h"

#include "config.h"
#include "telemetry.h"
#include "dx11_blur.h"
#include "physics_downforce.h"
#include "ffb_dinput.h"
#include "wiki_parser.h"
#include "MinHook.h"

static HMODULE g_hModule = nullptr;

static SCSAPI_VOID on_telemetry_paused(const scs_event_t, const void*, const scs_context_t) {
    bool was = g_tel.paused.exchange(true, std::memory_order_relaxed);
    if (!was) log_file_line("[GAME] paused", true);
}

static SCSAPI_VOID on_telemetry_started(const scs_event_t, const void*, const scs_context_t) {
    bool was = g_tel.paused.exchange(false, std::memory_order_relaxed);
    if (was) log_file_line("[GAME] resumed", true);
}

static SurfaceKind classify_substance_name(const char* rawName) {
    if (!rawName || !rawName[0]) return SurfaceKind::Asphalt;
    char low[64];
    size_t i = 0;
    for (; rawName[i] && i + 1 < sizeof(low); ++i) {
        low[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(rawName[i])));
    }
    low[i] = '\0';
    if (std::strstr(low, "grass") || std::strstr(low, "lawn") || std::strstr(low, "field")) return SurfaceKind::Grass;
    if (std::strstr(low, "gravel") || std::strstr(low, "pebble") || std::strstr(low, "stone")) return SurfaceKind::Gravel;
    if (std::strstr(low, "dirt") || std::strstr(low, "earth") || std::strstr(low, "mud") ||
        std::strstr(low, "sand") || std::strstr(low, "soil") || std::strstr(low, "offroad")) return SurfaceKind::Dirt;
    if (std::strstr(low, "cobble") || std::strstr(low, "brick") || std::strstr(low, "pave")) return SurfaceKind::Cobble;
    return SurfaceKind::Asphalt;
}

static SCSAPI_VOID on_configuration(const scs_event_t, const void* const event_info, const scs_context_t) {
    const auto* cfg = reinterpret_cast<const scs_telemetry_configuration_t*>(event_info);
    if (!cfg || !cfg->id || !cfg->attributes) return;

    // 1. Substance table ("substances"): dynamic index -> SurfaceKind mapping
    if (std::strcmp(cfg->id, SCS_TELEMETRY_CONFIG_substances) == 0) {
        int count = 0;
        for (const scs_named_value_t* attr = cfg->attributes; attr->name; ++attr) {
            if (attr->value.type == SCS_VALUE_TYPE_string && attr->index < 128) {
                SurfaceKind sk = classify_substance_name(attr->value.value_string.value);
                g_tel.substance_kind[attr->index].store(static_cast<uint8_t>(sk), std::memory_order_relaxed);
                ++count;
            }
        }
        char buf[128];
        std::snprintf(buf, sizeof(buf), "[SURFACE] Mapped %d road/offroad substance entries from SDK", count);
        log_file_line(buf, true);
        return;
    }

    // 2. Controls configuration ("controls"): shifter.type (arcade / automatic / manual / hshifter)
    if (std::strcmp(cfg->id, SCS_TELEMETRY_CONFIG_controls) == 0) {
        for (const scs_named_value_t* attr = cfg->attributes; attr->name; ++attr) {
            if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_shifter_type) == 0 &&
                attr->value.type == SCS_VALUE_TYPE_string)
            {
                const char* st = attr->value.value_string.value ? attr->value.value_string.value : "";
                ControlShifterType cst = ControlShifterType::Unknown;
                if (std::strcmp(st, SCS_SHIFTER_TYPE_arcade) == 0)         cst = ControlShifterType::Arcade;
                else if (std::strcmp(st, SCS_SHIFTER_TYPE_automatic) == 0) cst = ControlShifterType::Automatic;
                else if (std::strcmp(st, SCS_SHIFTER_TYPE_manual) == 0)    cst = ControlShifterType::Manual;
                else if (std::strcmp(st, SCS_SHIFTER_TYPE_hshifter) == 0)  cst = ControlShifterType::HShifter;
                g_tel.control_shifter.store(static_cast<int>(cst), std::memory_order_relaxed);

                char sbuf[128];
                std::snprintf(sbuf, sizeof(sbuf), "[CFG] Controls shifter.type='%s' (mapped=%d)", st, static_cast<int>(cst));
                log_file_line(sbuf, true);
            }
        }
        return;
    }

    if (std::strcmp(cfg->id, SCS_TELEMETRY_CONFIG_truck) != 0) return;

    const char* brand_id = "";
    const char* brand    = "";
    const char* veh_id   = "";
    const char* name     = "";
    float rpm_limit      = 0.0f;
    float fuel_cap       = 0.0f;
    uint32_t wheel_count = 0;

    float wheelPosX[4]   = { -0.80f, 0.80f, -0.80f, 0.80f };
    float wheelPosZ[4]   = { -1.35f,-1.35f,  1.35f,  1.35f };
    bool  hasWheelPos[4] = { false, false, false, false };
    float wheelRad[4]    = { 0.33f, 0.33f, 0.33f, 0.33f };
    bool  wheelPwr[4]    = { false, false, false, false };
    bool  wheelStr[4]    = { true,  true,  false, false };

    for (const scs_named_value_t* attr = cfg->attributes; attr->name; ++attr) {
        if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_brand_id) == 0 && attr->value.type == SCS_VALUE_TYPE_string) {
            brand_id = attr->value.value_string.value ? attr->value.value_string.value : "";
        } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_brand) == 0 && attr->value.type == SCS_VALUE_TYPE_string) {
            brand = attr->value.value_string.value ? attr->value.value_string.value : "";
        } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_id) == 0 && attr->value.type == SCS_VALUE_TYPE_string) {
            veh_id = attr->value.value_string.value ? attr->value.value_string.value : "";
        } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_name) == 0 && attr->value.type == SCS_VALUE_TYPE_string) {
            name = attr->value.value_string.value ? attr->value.value_string.value : "";
        } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_rpm_limit) == 0 && attr->value.type == SCS_VALUE_TYPE_float) {
            rpm_limit = attr->value.value_float.value;
        } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_fuel_capacity) == 0 && attr->value.type == SCS_VALUE_TYPE_float) {
            fuel_cap = attr->value.value_float.value;
        } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_wheel_count) == 0 && attr->value.type == SCS_VALUE_TYPE_u32) {
            wheel_count = attr->value.value_u32.value;
        } else if (attr->index < 4) {
            scs_u32_t wi = attr->index;
            if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_wheel_position) == 0 && attr->value.type == SCS_VALUE_TYPE_fvector) {
                wheelPosX[wi]   = attr->value.value_fvector.x;
                wheelPosZ[wi]   = attr->value.value_fvector.z;
                hasWheelPos[wi] = true;
            } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_wheel_radius) == 0 && attr->value.type == SCS_VALUE_TYPE_float) {
                if (attr->value.value_float.value > 0.05f && attr->value.value_float.value < 1.5f) {
                    wheelRad[wi] = attr->value.value_float.value;
                }
            } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_wheel_powered) == 0 && attr->value.type == SCS_VALUE_TYPE_bool) {
                wheelPwr[wi] = (attr->value.value_bool.value != 0);
            } else if (std::strcmp(attr->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_wheel_steerable) == 0 && attr->value.type == SCS_VALUE_TYPE_bool) {
                wheelStr[wi] = (attr->value.value_bool.value != 0);
            }
        }
    }

    if (brand[0] == '\0' && name[0] == '\0' && veh_id[0] == '\0') return;

    char fullName[128];
    if (brand[0] && name[0]) {
        std::snprintf(fullName, sizeof(fullName), "%s %s", brand, name);
    } else {
        std::snprintf(fullName, sizeof(fullName), "%s", name[0] ? name : (brand[0] ? brand : veh_id));
    }

    int posCnt = 0;
    float sumZ = 0.0f, minZ = 1e6f, maxZ = -1e6f, minX = 1e6f, maxX = -1e6f;
    float avgRad = 0.0f;
    for (int i = 0; i < 4; ++i) {
        avgRad += wheelRad[i];
        if (hasWheelPos[i]) {
            ++posCnt;
            sumZ += wheelPosZ[i];
            if (wheelPosZ[i] < minZ) minZ = wheelPosZ[i];
            if (wheelPosZ[i] > maxZ) maxZ = wheelPosZ[i];
            if (wheelPosX[i] < minX) minX = wheelPosX[i];
            if (wheelPosX[i] > maxX) maxX = wheelPosX[i];
        }
    }
    avgRad *= 0.25f;
    float avgZ = (posCnt > 0) ? (sumZ / static_cast<float>(posCnt)) : 0.0f;
    float wheelbase = (posCnt >= 2 && (maxZ - minZ) > 1.2f && (maxZ - minZ) < 6.5f) ? (maxZ - minZ) : 2.70f;
    float trackW    = (posCnt >= 2 && (maxX - minX) > 0.9f && (maxX - minX) < 3.0f) ? (maxX - minX) : 1.60f;

    bool frontPowered = false;
    bool rearPowered  = false;
    for (int i = 0; i < 4; ++i) {
        bool isFront = hasWheelPos[i] ? (wheelPosZ[i] < avgZ) : (i < 2);
        bool isLeft  = hasWheelPos[i] ? (wheelPosX[i] < 0.0f) : ((i % 2) == 0);
        g_tel.wheel_radius[i].store(wheelRad[i], std::memory_order_relaxed);
        g_tel.wheel_powered[i].store(wheelPwr[i], std::memory_order_relaxed);
        g_tel.wheel_steerable[i].store(wheelStr[i], std::memory_order_relaxed);
        g_tel.wheel_is_front[i].store(isFront, std::memory_order_relaxed);
        g_tel.wheel_is_left[i].store(isLeft, std::memory_order_relaxed);
        if (wheelPwr[i]) {
            if (isFront) frontPowered = true;
            else         rearPowered  = true;
        }
    }
    g_tel.car_wheelbase.store(wheelbase, std::memory_order_relaxed);
    g_tel.car_track_width.store(trackW, std::memory_order_relaxed);
    g_tel.has_wheel_cfg.store(posCnt >= 2, std::memory_order_relaxed);

    DriveType detDrive = DriveType::RWD;
    if (frontPowered && rearPowered) detDrive = DriveType::AWD;
    else if (frontPowered)           detDrive = DriveType::FWD;
    else if (rearPowered)            detDrive = DriveType::RWD;
    g_tel.mod_native_drive.store(static_cast<int>(detDrive), std::memory_order_relaxed);
    g_tel.detected_drive.store(static_cast<int>(detDrive), std::memory_order_relaxed);
    g_tel.mod_strict_fwd.store(frontPowered && !rearPowered, std::memory_order_relaxed);
    g_tel.mod_strict_rwd.store(!frontPowered && rearPowered, std::memory_order_relaxed);
    if (avgRad > 0.20f && avgRad < 0.55f) {
        g_tel.sdk_avg_wheel_radius.store(clamp_cfg_f(avgRad, 0.26f, 0.46f), std::memory_order_relaxed);
    }
    if (fuel_cap > 5.0f && fuel_cap < 3000.0f) {
        g_tel.fuel_capacity.store(fuel_cap, std::memory_order_relaxed);
    }

    CarClass cls = classify_vehicle(brand_id, brand, veh_id, name, rpm_limit, wheel_count);
    set_car_info(fullName, brand_id, veh_id);
    g_tel.car_rpm_limit.store(rpm_limit, std::memory_order_relaxed);
    g_tel.car_wheel_count.store(wheel_count, std::memory_order_relaxed);
    g_tel.detected_class.store(static_cast<int>(cls), std::memory_order_relaxed);
    g_tel.reset_thermals.store(true, std::memory_order_relaxed);

    // Immediately clear stale previous-vehicle HUD telemetry so Mini-HUD resets cleanly on vehicle swap
    float amb = g_tel.ambient_temp.load(std::memory_order_relaxed);
    for (int i = 0; i < 4; ++i) {
        g_tel.dbg_tire_temp[i].store(amb, std::memory_order_relaxed);
        g_tel.dbg_brake_temp[i].store(amb, std::memory_order_relaxed);
        g_tel.dbg_surface_grip[i].store(1.0f, std::memory_order_relaxed);
    }
    g_tel.dbg_g_long.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_g_lat.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_slip_deg.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_front_slip_deg.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_rear_slip_deg.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_front_load_pct.store(50.0f, std::memory_order_relaxed);
    g_tel.dbg_kamm_state.store(0, std::memory_order_relaxed);
    g_tel.dbg_abs_active.store(false, std::memory_order_relaxed);
    g_tel.dbg_esp_active.store(false, std::memory_order_relaxed);
    g_tel.dbg_handbrake_active.store(false, std::memory_order_relaxed);
    g_tel.dbg_shiftlock_active.store(false, std::memory_order_relaxed);
    g_tel.dbg_downforce_g.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_drag_g.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_slipstream_pct.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_slipstream_dist.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_ffb_total.store(0.0f, std::memory_order_relaxed);
    g_tel.dbg_ffb_clip.store(false, std::memory_order_relaxed);

    g_tel.config_gen.fetch_add(1, std::memory_order_release);

    if (cls == CarClass::Truck) {
        if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
        apply_car_preset(CarClass::Truck);
        if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
    } else {
        if (g_cfg.auto_preset) {
            if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
            apply_car_preset(cls);
            if (g_cfg.wheel_radius_auto && avgRad > 0.20f && avgRad < 0.55f) {
                g_cfg.wheel_radius_m = clamp_cfg_f(avgRad, 0.26f, 0.46f);
            }
            if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
        }
        char slug[96];
        get_car_slug(slug, sizeof(slug));
        bool loadedProf = load_car_profile(slug);
        if (!loadedProf && g_cfg.wiki_auto_search && g_cfg.allow_net) {
            wiki_parser::request_lookup(fullName, slug, true);
        }
    }

    ffb_dinput_on_vehicle_change(cls == CarClass::Truck);

    char slug[96];
    get_car_slug(slug, sizeof(slug));
    char logBuf[256];
    std::snprintf(logBuf, sizeof(logBuf),
        "[ets2_car_enhance] Vehicle: '%s' [slug=%s] (wheels=%u, rpm=%.0f, wb=%.2fm, %s) -> %s",
        fullName, slug, wheel_count, rpm_limit, wheelbase, drive_type_name(detDrive),
        car_class_name_en(cls));
    plugin_log(SCS_LOG_TYPE_message, logBuf);

    char cfgDetail[320];
    std::snprintf(cfgDetail, sizeof(cfgDetail),
        "[CFG] track=%.2fm profile=%d overrideDrv=%d diff=%d shifterMode=%d "
        "w0(F=%d,L=%d,R=%.3f,P=%d) w1(F=%d,L=%d,R=%.3f,P=%d) "
        "w2(F=%d,L=%d,R=%.3f,P=%d) w3(F=%d,L=%d,R=%.3f,P=%d)",
        trackW, g_tel.has_car_profile.load() ? 1 : 0, g_cfg.drive_override, g_cfg.diff_type, g_cfg.shifter_mode,
        g_tel.wheel_is_front[0].load() ? 1 : 0, g_tel.wheel_is_left[0].load() ? 1 : 0, g_tel.wheel_radius[0].load(), g_tel.wheel_powered[0].load() ? 1 : 0,
        g_tel.wheel_is_front[1].load() ? 1 : 0, g_tel.wheel_is_left[1].load() ? 1 : 0, g_tel.wheel_radius[1].load(), g_tel.wheel_powered[1].load() ? 1 : 0,
        g_tel.wheel_is_front[2].load() ? 1 : 0, g_tel.wheel_is_left[2].load() ? 1 : 0, g_tel.wheel_radius[2].load(), g_tel.wheel_powered[2].load() ? 1 : 0,
        g_tel.wheel_is_front[3].load() ? 1 : 0, g_tel.wheel_is_left[3].load() ? 1 : 0, g_tel.wheel_radius[3].load(), g_tel.wheel_powered[3].load() ? 1 : 0);
    log_file_line(cfgDetail, true);
}

static SCSAPI_VOID on_float_channel(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t ctx) {
    if (!value || value->type != SCS_VALUE_TYPE_float || !ctx) return;
    auto* target = reinterpret_cast<std::atomic<float>*>(ctx);
    target->store(value->value_float.value, std::memory_order_relaxed);
}

static SCSAPI_VOID on_bool_channel(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t ctx) {
    if (!value || value->type != SCS_VALUE_TYPE_bool || !ctx) return;
    auto* target = reinterpret_cast<std::atomic<bool>*>(ctx);
    target->store(value->value_bool.value != 0, std::memory_order_relaxed);
}

static SCSAPI_VOID on_gear_channel(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t) {
    if (value && value->type == SCS_VALUE_TYPE_s32) {
        g_tel.gear.store(value->value_s32.value, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_game_time_channel(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t) {
    if (value && value->type == SCS_VALUE_TYPE_u32) {
        g_tel.game_time_mins.store(value->value_u32.value, std::memory_order_relaxed);
        uint32_t mins = value->value_u32.value % 1440u;
        float hour = static_cast<float>(mins) / 60.0f;
        float amb = 21.5f + 5.5f * std::sin((hour - 9.0f) * 0.26179939f);
        g_tel.ambient_temp.store(amb, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_world_placement_channel(const scs_string_t, const scs_u32_t, const scs_value_t* const value, const scs_context_t) {
    if (value && value->type == SCS_VALUE_TYPE_dplacement) {
        g_tel.pos_x.store(value->value_dplacement.position.x, std::memory_order_relaxed);
        g_tel.pos_y.store(value->value_dplacement.position.y, std::memory_order_relaxed);
        g_tel.pos_z.store(value->value_dplacement.position.z, std::memory_order_relaxed);
        g_tel.world_x.store(value->value_dplacement.position.x, std::memory_order_relaxed);
        g_tel.world_y.store(value->value_dplacement.position.y, std::memory_order_relaxed);
        g_tel.world_z.store(value->value_dplacement.position.z, std::memory_order_relaxed);
        g_tel.world_heading.store(static_cast<float>(value->value_dplacement.orientation.heading), std::memory_order_relaxed);
        g_tel.has_pos.store(true, std::memory_order_relaxed);
        g_tel.has_world_pos.store(true, std::memory_order_relaxed);
    } else if (value && value->type == SCS_VALUE_TYPE_fplacement) {
        g_tel.pos_x.store(value->value_fplacement.position.x, std::memory_order_relaxed);
        g_tel.pos_y.store(value->value_fplacement.position.y, std::memory_order_relaxed);
        g_tel.pos_z.store(value->value_fplacement.position.z, std::memory_order_relaxed);
        g_tel.world_x.store(value->value_fplacement.position.x, std::memory_order_relaxed);
        g_tel.world_y.store(value->value_fplacement.position.y, std::memory_order_relaxed);
        g_tel.world_z.store(value->value_fplacement.position.z, std::memory_order_relaxed);
        g_tel.world_heading.store(value->value_fplacement.orientation.heading, std::memory_order_relaxed);
        g_tel.has_pos.store(true, std::memory_order_relaxed);
        g_tel.has_world_pos.store(true, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_wheel_susp_channel(const scs_string_t, const scs_u32_t index, const scs_value_t* const value, const scs_context_t) {
    if (index < 4 && value && value->type == SCS_VALUE_TYPE_float) {
        g_tel.wheel_susp_deflect[index].store(value->value_float.value, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_wheel_ground_channel(const scs_string_t, const scs_u32_t index, const scs_value_t* const value, const scs_context_t) {
    if (index < 4 && value && value->type == SCS_VALUE_TYPE_bool) {
        g_tel.wheel_on_ground[index].store(value->value_bool.value != 0, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_wheel_vel_channel(const scs_string_t, const scs_u32_t index, const scs_value_t* const value, const scs_context_t) {
    if (index < 4 && value && value->type == SCS_VALUE_TYPE_float) {
        g_tel.wheel_ang_vel[index].store(value->value_float.value, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_wheel_steer_channel(const scs_string_t, const scs_u32_t index, const scs_value_t* const value, const scs_context_t) {
    if (index < 4 && value && value->type == SCS_VALUE_TYPE_float) {
        g_tel.wheel_steer_rot[index].store(value->value_float.value, std::memory_order_relaxed);
    }
}

static SCSAPI_VOID on_wheel_substance_channel(const scs_string_t, const scs_u32_t index, const scs_value_t* const value, const scs_context_t) {
    if (index < 4 && value && value->type == SCS_VALUE_TYPE_u32) {
        g_tel.wheel_substance[index].store(value->value_u32.value, std::memory_order_relaxed);
    }
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

extern "C" {

SCSAPI_RESULT scs_telemetry_init(const scs_u32_t version, const scs_telemetry_init_params_t* const params) {
    if (version != SCS_TELEMETRY_VERSION_1_01) {
        return SCS_RESULT_unsupported;
    }

    const auto* vp = reinterpret_cast<const scs_telemetry_init_params_v101_t*>(params);
    if (!vp) return SCS_RESULT_generic_error;

    init_telemetry_sync();
    init_plugin_log(g_hModule);
    g_scs_log = vp->common.log;
    init_ini_path(g_hModule);
    load_config();

    vp->register_for_event(SCS_TELEMETRY_EVENT_paused,        on_telemetry_paused,  nullptr);
    vp->register_for_event(SCS_TELEMETRY_EVENT_started,       on_telemetry_started, nullptr);
    vp->register_for_event(SCS_TELEMETRY_EVENT_configuration, on_configuration,     nullptr);

    auto regF = [&](const char* name, std::atomic<float>* ptr) {
        vp->register_for_channel(name, SCS_U32_NIL, SCS_VALUE_TYPE_float, SCS_TELEMETRY_CHANNEL_FLAG_none, on_float_channel, ptr);
    };
    auto regB = [&](const char* name, std::atomic<bool>* ptr) {
        vp->register_for_channel(name, SCS_U32_NIL, SCS_VALUE_TYPE_bool, SCS_TELEMETRY_CHANNEL_FLAG_none, on_bool_channel, ptr);
    };

    regF(SCS_TELEMETRY_TRUCK_CHANNEL_speed,                  &g_tel.speed_mps);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_effective_steering,     &g_tel.steer);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_effective_throttle,     &g_tel.throttle);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_effective_brake,        &g_tel.brake);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_effective_clutch,       &g_tel.clutch);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_input_clutch,           &g_tel.input_clutch);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_engine_rpm,             &g_tel.rpm);
    regB(SCS_TELEMETRY_TRUCK_CHANNEL_wipers,                 &g_tel.wipers);
    regB(SCS_TELEMETRY_TRUCK_CHANNEL_parking_brake,          &g_tel.parking_brake);
    regB(SCS_TELEMETRY_TRAILER_CHANNEL_connected,            &g_tel.has_trailer);
    regB("trailer.0.connected",                              &g_tel.has_trailer);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_navigation_speed_limit, &g_tel.nav_speed_limit_mps);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_navigation_distance,    &g_tel.nav_dist_m);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_navigation_time,        &g_tel.nav_eta_s);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_fuel,                   &g_tel.fuel_liters);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_fuel_range,             &g_tel.fuel_range_km);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_wear_engine,            &g_tel.wear_engine);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_wear_transmission,      &g_tel.wear_transmission);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_wear_chassis,           &g_tel.wear_chassis);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_wear_wheels,            &g_tel.wear_wheels);
    regF(SCS_TELEMETRY_TRUCK_CHANNEL_cruise_control,         &g_tel.cruise_mps);
    regB(SCS_TELEMETRY_TRUCK_CHANNEL_light_lblinker,         &g_tel.blinker_l);
    regB(SCS_TELEMETRY_TRUCK_CHANNEL_light_rblinker,         &g_tel.blinker_r);
    regB(SCS_TELEMETRY_TRUCK_CHANNEL_hazard_warning,         &g_tel.hazard);

    vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_engine_gear, SCS_U32_NIL, SCS_VALUE_TYPE_s32,
                             SCS_TELEMETRY_CHANNEL_FLAG_none, on_gear_channel, nullptr);
    vp->register_for_channel(SCS_TELEMETRY_CHANNEL_game_time, SCS_U32_NIL, SCS_VALUE_TYPE_u32,
                             SCS_TELEMETRY_CHANNEL_FLAG_none, on_game_time_channel, nullptr);
    vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_world_placement, SCS_U32_NIL, SCS_VALUE_TYPE_dplacement,
                             SCS_TELEMETRY_CHANNEL_FLAG_none, on_world_placement_channel, nullptr);

    for (scs_u32_t wi = 0; wi < 4; ++wi) {
        vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_wheel_susp_deflection, wi, SCS_VALUE_TYPE_float,
                                 SCS_TELEMETRY_CHANNEL_FLAG_none, on_wheel_susp_channel, nullptr);
        vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_wheel_on_ground, wi, SCS_VALUE_TYPE_bool,
                                 SCS_TELEMETRY_CHANNEL_FLAG_none, on_wheel_ground_channel, nullptr);
        vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_wheel_velocity, wi, SCS_VALUE_TYPE_float,
                                 SCS_TELEMETRY_CHANNEL_FLAG_none, on_wheel_vel_channel, nullptr);
        vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_wheel_steering, wi, SCS_VALUE_TYPE_float,
                                 SCS_TELEMETRY_CHANNEL_FLAG_none, on_wheel_steer_channel, nullptr);
        vp->register_for_channel(SCS_TELEMETRY_TRUCK_CHANNEL_wheel_substance, wi, SCS_VALUE_TYPE_u32,
                                 SCS_TELEMETRY_CHANNEL_FLAG_none, on_wheel_substance_channel, nullptr);
    }

    g_tel.running.store(true);
    MH_Initialize();

    // Synchronous DirectInput8 early hook BEFORE background threads so DI8 device creation cannot be missed
    if (g_cfg.mod_ffb_hook) {
        ffb_dinput_early_init();
    }

    dx11_blur_start();
    physics_downforce_start();

    plugin_log(SCS_LOG_TYPE_message, "[ets2_car_enhance] v3.0.0 initialized (Pure FFB + Diff/Surfaces/Kamm + Hydrogen UI + Profiles)");
    return SCS_RESULT_ok;
}

SCSAPI_VOID scs_telemetry_shutdown(void) {
    g_tel.running.store(false);
    dx11_blur_stop();
    physics_downforce_stop();
    ffb_dinput_shutdown();
    bool wikiClean = wiki_parser::stop();
    Sleep(50); // Allow in-flight hook frames to clear before MinHook teardown
    MH_Uninitialize();
    plugin_log(SCS_LOG_TYPE_message, "[ets2_car_enhance] v3.0.0 shutdown complete");
    g_scs_log = nullptr;
    close_plugin_log();
    if (wikiClean) {
        destroy_telemetry_sync();
    }
}

} // extern "C"

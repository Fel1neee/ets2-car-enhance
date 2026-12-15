#include "physics_downforce.h"
#include "config.h"
#include "ffb_dinput.h"
#include "telemetry.h"
#include "ui_menu.h"
#include "MinHook.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

struct Vec3 { float x, y, z; };
struct Quat { float w, x, y, z; };
struct PrismSectorPos {
    float   x, y, z;
    int16_t secX, secZ;
};

typedef void  (__fastcall* VehicleStepFn)(void* vehicle, void* arg);
typedef void  (__fastcall* TruckStepFn)(void* vehicle);
typedef void  (__fastcall* DriveCtrlStepFn)(void* ctrl);
typedef void  (__fastcall* RebuildPoweredAxlesFn)(void* ctrl, void* liftedAxlesVec);
typedef int   (__fastcall* GetActStateFn)(void* actor);
typedef float (__fastcall* GetFloatFn)(void* actor);
typedef Quat* (__fastcall* GetQuatFn)(void* actor, Quat* out);
typedef void* (__fastcall* GetSectorPosFn)(void* actor, PrismSectorPos* out);
typedef Vec3* (__fastcall* GetVec3Fn)(void* actor, Vec3* out);
typedef void  (__fastcall* ActivateFn)(void* actor, int force);
typedef void  (__fastcall* ApplyVec3Fn)(void* actor, const Vec3* vec);

VehicleStepFn         oVehicleStep        = nullptr;
TruckStepFn           oTruckStep          = nullptr;
DriveCtrlStepFn       oDriveCtrlStep      = nullptr;
RebuildPoweredAxlesFn g_rebuildAxlesFn    = nullptr;
void*                 g_vstepAddr         = nullptr;
void*                 g_truckStepAddr     = nullptr;
void*                 g_driveCtrlStepAddr = nullptr;
size_t            g_wheelsOff     = 0;
size_t            g_suspOff       = 0;
size_t            g_poweredArrOff = 0x520;
size_t            g_angVelArrOff  = 0x5F0;
size_t            g_subObjOff     = 0x150; // *(vehicle + 0x150) internal chassis/wheel state object
size_t            g_angVelSubOff  = 0x168; // subObj + 0x168 TArray<float> angular velocity (rad/s)
bool              g_subAngFound   = false;
size_t            g_throttleOff   = 0; // dynamically verified against g_tel.throttle before writing!
bool              g_throttleVerified = false;
int               g_throttleHits     = 0;
size_t            g_throttleCandOff  = 0;
std::atomic<float> g_tcThrottleCap   {1.0f};

// Auto-discovered ETS2 internal brake pedal float (vehicle +0x730 effective_brake in BaseVehicle; RAII zeroed above 4.5 km/h)
size_t            g_brakeOff         = 0;
size_t            g_brakeHintOff     = 0;
size_t            g_wheelBrkMaxOff   = 0;
bool              g_brakeVerified    = false;
std::atomic<float> g_nativeBrakeFrac {1.0f};
std::atomic<bool>  g_brakeOverrideActive {false};

HANDLE            g_physThread    = nullptr;
std::atomic<bool> g_stopPhys{false};
std::atomic<bool> g_physHooked{false};
std::atomic<bool> g_truckHooked{false};
std::atomic<bool> g_driveHooked{false};
std::atomic<bool> g_loggedFirst{false};
std::atomic<bool> g_loggedAngVel{false};
std::atomic<void*> g_playerVehPtr{nullptr};

// Dynamic traffic cache for slipstream (populated from non-player dynamic vehicles passing through hkVehicleStep)
struct TrafficEntry {
    void*     veh;
    float     x, y, z;
    int16_t   sx, sz;
    float     vx, vz;
    ULONGLONG tsMs;
};
TrafficEntry g_traffic[32]{};
int          g_trafficSeenCount = 0;

// Bump tracking strictly for player vehicle
float        g_playerPrevSusp[16]{};
uint8_t      g_playerValidSusp[16]{};
void*        g_playerBumpVeh = nullptr;
float        g_playerStepBump = 0.0f;

// Runtime verification of *(vehicle + g_subObjOff) + g_angVelSubOff against g_tel.wheel_ang_vel[0] * 2pi
int          g_angVelMatchStreak = 0;
bool         g_angVelVerified    = false;
float        g_angVelSign        = 1.0f; // +1 if mem and SCS wheel_ang_vel share sign forward, -1 if inverted

inline float clamp_f(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float wrap_sector_diff(float d) {
    // ETS2 1.62 sector stride is exactly 512.0m (verified from 0x140133340 constants +-512 / 1/512)
    float r = std::fmod(d, 512.0f);
    if (r >  256.0f) r -= 512.0f;
    if (r < -256.0f) r += 512.0f;
    return r;
}

bool is_truckersmp_loaded() {
    return GetModuleHandleA("core_ets2mp.dll") != nullptr ||
           GetModuleHandleA("core_atsmp.dll") != nullptr;
}

bool get_text_section(HMODULE mod, uint8_t*& outBase, size_t& outSize) {
    if (!mod) return false;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(mod);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(reinterpret_cast<uint8_t*>(mod) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::memcmp(sec[i].Name, ".text", 5) == 0) {
            outBase = reinterpret_cast<uint8_t*>(mod) + sec[i].VirtualAddress;
            outSize = sec[i].Misc.VirtualSize;
            return true;
        }
    }
    return false;
}

void* find_unique_pattern(const uint8_t* pat, size_t len) {
    HMODULE exe = GetModuleHandleA(nullptr);
    uint8_t* text = nullptr;
    size_t textSize = 0;
    if (!get_text_section(exe, text, textSize) || textSize < len) return nullptr;

    void* found = nullptr;
    int hitCount = 0;
    for (size_t base = 0; base + len <= textSize; ++base) {
        if (text[base] == pat[0] && std::memcmp(text + base, pat, len) == 0) {
            found = text + base;
            if (++hitCount > 1) return nullptr;
        }
    }
    return (hitCount == 1) ? found : nullptr;
}

void* find_drive_ctrl_step() {
    static const uint8_t kPat[] = {
        0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x56, 0x57,
        0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24,
        0xA0, 0x48, 0x81, 0xEC, 0x60, 0x01, 0x00, 0x00,
        0x33, 0xFF, 0x0F, 0x29, 0xB4, 0x24, 0x50, 0x01,
        0x00, 0x00, 0x48, 0x8B, 0xF1, 0x44, 0x8B, 0xF7,
        0x48, 0x39, 0xB9, 0x50, 0x01, 0x00, 0x00, 0x0F
    };
    return find_unique_pattern(kPat, sizeof(kPat));
}

void* find_rebuild_powered_axles() {
    static const uint8_t kPat[] = {
        0x48, 0x89, 0x5C, 0x24, 0x18, 0x56, 0x41, 0x56,
        0x41, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x44, 0x8B,
        0xB9, 0xB8, 0x02, 0x00, 0x00, 0x33, 0xDB, 0x49,
        0xD1, 0xEF
    };
    return find_unique_pattern(kPat, sizeof(kPat));
}

void* find_vehicle_step() {
    HMODULE exe = GetModuleHandleA(nullptr);
    uint8_t* text = nullptr;
    size_t textSize = 0;
    if (!get_text_section(exe, text, textSize) || textSize < 0x1000) return nullptr;

    static const uint8_t kInnerPrologue[11] = {
        0x48, 0x8B, 0xC4, 0x48, 0x89, 0x50, 0x10, 0x55, 0x53, 0x56, 0x57
    };

    void*  found = nullptr;
    size_t bestWheels = 0, bestSusp = 0;
    int    hitCount = 0;

    for (size_t base = 0; base + 0x24 < textSize; ++base) {
        if (text[base + 0x12] != 0x48 || text[base + 0x13] != 0x8B ||
            text[base + 0x14] != 0xF9 || text[base + 0x15] != 0xE8) continue;
        if (text[base + 0x1A] != 0x48 || text[base + 0x1B] != 0x83 ||
            text[base + 0x1C] != 0xBF || text[base + 0x1F] != 0x00 ||
            text[base + 0x20] != 0x00 || text[base + 0x21] != 0x00) continue;

        int32_t rel = 0;
        std::memcpy(&rel, text + base + 0x16, sizeof(rel));
        int64_t targetOff = static_cast<int64_t>(base) + 0x1A + rel;
        if (targetOff < 0 || static_cast<size_t>(targetOff) + 0x108 >= textSize) continue;

        const uint8_t* inner = text + targetOff;
        if (std::memcmp(inner, kInnerPrologue, sizeof(kInnerPrologue)) == 0) {
            found = text + base;
            ++hitCount;
            size_t wOff = 0, sOff = 0;
            for (size_t k = 0; k < 0x100; ++k) {
                if (inner[k] == 0x4C && inner[k + 1] == 0x8D) {
                    int32_t imm = 0;
                    std::memcpy(&imm, inner + k + 3, sizeof(imm));
                    if (imm >= 0x101 && imm <= 0x2000) {
                        if (inner[k + 2] == 0xA9 && wOff == 0) wOff = static_cast<size_t>(imm);
                        if (inner[k + 2] == 0xB6 && sOff == 0) sOff = static_cast<size_t>(imm);
                    }
                }
            }
            bestWheels = wOff;
            bestSusp   = sOff;
        }
    }

    if (hitCount == 1) {
        g_wheelsOff = bestWheels;
        g_suspOff   = bestSusp;
        return found;
    }
    return nullptr;
}

void* find_truck_step() {
    HMODULE exe = GetModuleHandleA(nullptr);
    uint8_t* text = nullptr;
    size_t textSize = 0;
    if (!get_text_section(exe, text, textSize) || textSize < 0x1000) return nullptr;

    static const uint8_t kTruckPrologue[23] = {
        0x48, 0x89, 0x5C, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x50,
        0x0F, 0x29, 0x74, 0x24, 0x40, 0x48, 0x8B, 0xF9, 0x0F, 0x29, 0x7C, 0x24, 0x30
    };
    static const uint8_t kDrvPrologue[15] = {
        0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10,
        0x57, 0x48, 0x83, 0xEC, 0x40
    };

    void* found = nullptr;
    int   hits  = 0;
    for (size_t base = 0; base + 0x20 < textSize; ++base) {
        if (text[base + 23] != 0xE8) continue;
        if (std::memcmp(text + base, kTruckPrologue, sizeof(kTruckPrologue)) != 0) continue;

        int32_t rel = 0;
        std::memcpy(&rel, text + base + 24, sizeof(rel));
        int64_t targetOff = static_cast<int64_t>(base) + 28 + rel;
        if (targetOff < 0 || static_cast<size_t>(targetOff) + 0xE00 >= textSize) continue;
        const uint8_t* drvFn = text + targetOff;
        if (std::memcmp(drvFn, kDrvPrologue, sizeof(kDrvPrologue)) == 0) {
            found = text + base;
            ++hits;

            // Locate effective_brake offset (+0x730 in BaseVehicleDrivetrainStep):
            // f3 0f 10 87 <imm32>   movss xmm0, dword ptr [rdi + 0x730]
            // f3 42 0f 58 04 b0     addss xmm0, dword ptr [rax + 4*r14]
            for (size_t b = 0x800; b + 16 < 0xE00; ++b) {
                if (drvFn[b] == 0xF3 && drvFn[b + 1] == 0x0F && drvFn[b + 2] == 0x10 && drvFn[b + 3] == 0x87 &&
                    drvFn[b + 8] == 0xF3 && drvFn[b + 9] == 0x42 && drvFn[b + 10] == 0x0F &&
                    drvFn[b + 11] == 0x58 && drvFn[b + 12] == 0x04 && drvFn[b + 13] == 0xB0)
                {
                    int32_t brkImm = 0;
                    std::memcpy(&brkImm, drvFn + b + 4, sizeof(brkImm));
                    if (brkImm >= 0x400 && brkImm <= 0x1200) {
                        g_brakeHintOff = static_cast<size_t>(brkImm);
                        // Locate wheel_max_brake_torque TArray<float> (+0x5c8 in BaseVehicleDrivetrainStep):
                        // 48 8d 8f <imm32>   lea rcx, [rdi + 0x5c8]
                        // 4c 3b 71 10        cmp r14, qword ptr [rcx + 0x10]
                        for (size_t c = b + 14; c + 12 < 0xE00 && c < b + 0x80; ++c) {
                            if (drvFn[c] == 0x48 && drvFn[c + 1] == 0x8D && drvFn[c + 2] == 0x8F &&
                                drvFn[c + 7] == 0x4C && drvFn[c + 8] == 0x3B && drvFn[c + 9] == 0x71 && drvFn[c + 10] == 0x10)
                            {
                                int32_t wbmImm = 0;
                                std::memcpy(&wbmImm, drvFn + c + 3, sizeof(wbmImm));
                                if (wbmImm >= 0x400 && wbmImm <= 0xC00) {
                                    g_wheelBrkMaxOff = static_cast<size_t>(wbmImm);
                                    break;
                                }
                            }
                        }
                        break;
                    }
                }
            }

            // Locate call to wheel drivetrain inner helper (~+0x2A0 inside BaseVehicleDrivetrainStep: e8 xx xx xx xx)
            for (size_t k = 0x200; k < 0x320; ++k) {
                if (drvFn[k] == 0x48 && drvFn[k + 1] == 0x8B && drvFn[k + 2] == 0xCB && drvFn[k + 3] == 0xE8) {
                    int32_t rel2 = 0;
                    std::memcpy(&rel2, drvFn + k + 4, sizeof(rel2));
                    int64_t wOff = targetOff + k + 8 + rel2;
                    if (wOff >= 0 && static_cast<size_t>(wOff) + 0x700 < textSize) {
                        const uint8_t* wfn = text + wOff;
                        // Scan for 48 81 C1 <imm32> (vdata + 0x520 powered_axle)
                        size_t foundPwr = 0;
                        for (size_t j = 0x250; j < 0x6A0; ++j) {
                            if (!foundPwr && wfn[j] == 0x48 && wfn[j + 1] == 0x81 && wfn[j + 2] == 0xC1 &&
                                wfn[j + 7] == 0x4C && wfn[j + 8] == 0x3B) {
                                int32_t imm = 0;
                                std::memcpy(&imm, wfn + j + 3, sizeof(imm));
                                if (imm >= 0x300 && imm <= 0x1000) foundPwr = static_cast<size_t>(imm);
                            }
                        }
                        if (foundPwr) g_poweredArrOff = foundPwr;
                    }
                    break;
                }
            }

            // Locate sub-object (+0x150) & wheel_ang_vel TArray (+0x168 inside sub-object) in BaseVehicleDrivetrainStep:
            // 48 8b 8f <subImm> 48 8b d3 e8 <rel32> -> inside subfn: 48 8d 8f <avImm> 48 3b 71 10
            for (size_t m = 0x300; m + 16 < 0xB00; ++m) {
                if (drvFn[m] == 0x48 && drvFn[m + 1] == 0x8B && drvFn[m + 2] == 0x8F &&
                    drvFn[m + 7] == 0x48 && drvFn[m + 8] == 0x8B && drvFn[m + 9] == 0xD3 &&
                    drvFn[m + 10] == 0xE8)
                {
                    int32_t subImm = 0;
                    std::memcpy(&subImm, drvFn + m + 3, sizeof(subImm));
                    int32_t relSub = 0;
                    std::memcpy(&relSub, drvFn + m + 11, sizeof(relSub));
                    int64_t subFnOff = targetOff + static_cast<int64_t>(m) + 15 + relSub;
                    if (subImm >= 0x80 && subImm <= 0x400 && subFnOff >= 0 && static_cast<size_t>(subFnOff) + 0xC0 < textSize) {
                        const uint8_t* subfn = text + subFnOff;
                        for (size_t s = 0; s + 32 < 0xC0; ++s) {
                            if (subfn[s] == 0x48 && subfn[s + 1] == 0x8D && subfn[s + 2] == 0x8F) {
                                int32_t avImm = 0;
                                std::memcpy(&avImm, subfn + s + 3, sizeof(avImm));
                                if (avImm >= 0x80 && avImm <= 0x400) {
                                    bool hasCmp10 = false;
                                    for (size_t c = s + 7; c <= s + 28 && c + 3 < 0xC0; ++c) {
                                        if (subfn[c] == 0x48 && subfn[c + 1] == 0x3B && (subfn[c + 2] & 0xC7) == 0x41 && subfn[c + 3] == 0x10) {
                                            hasCmp10 = true;
                                            break;
                                        }
                                    }
                                    if (hasCmp10) {
                                        g_subObjOff    = static_cast<size_t>(subImm);
                                        g_angVelSubOff = static_cast<size_t>(avImm);
                                        g_subAngFound  = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if (g_subAngFound) break;
                    }
                }
            }
        }
    }
    return (hits == 1) ? found : nullptr;
}

// =============================================================================
// Vehicle identification: exact player match using sector placement + speed
// =============================================================================
bool is_player_actor(void* vehicle, void* actor, void** vtable, float actorHorizMps) {
    if (!vehicle || !actor || !vtable) return false;
    void* curKnown = g_playerVehPtr.load(std::memory_order_relaxed);
    if (curKnown == vehicle) return true;

    float playerSpeedMps = std::fabs(g_tel.speed_mps.load(std::memory_order_relaxed));
    if (std::fabs(actorHorizMps - playerSpeedMps) > 3.5f) return false;

    if (g_tel.has_world_pos.load(std::memory_order_relaxed)) {
        auto getSectorPos = reinterpret_cast<GetSectorPosFn>(vtable[0x130 / 8]);
        if (getSectorPos) {
            PrismSectorPos sp{};
            getSectorPos(actor, &sp);
            if (std::isfinite(sp.x) && std::isfinite(sp.y) && std::isfinite(sp.z)) {
                double wx = g_tel.world_x.load(std::memory_order_relaxed);
                double wy = g_tel.world_y.load(std::memory_order_relaxed);
                double wz = g_tel.world_z.load(std::memory_order_relaxed);
                double spWorldX = static_cast<double>(sp.secX) * 512.0 + static_cast<double>(sp.x);
                double spWorldZ = static_cast<double>(sp.secZ) * 512.0 + static_cast<double>(sp.z);
                float dx = static_cast<float>(std::fabs(spWorldX - wx));
                float dz = static_cast<float>(std::fabs(spWorldZ - wz));
                // Fallback 512m wrap if global world_placement has a constant origin offset on a modded map
                if (dx > 200.0f) dx = std::fabs(wrap_sector_diff(sp.x - static_cast<float>(wx)));
                if (dz > 200.0f) dz = std::fabs(wrap_sector_diff(sp.z - static_cast<float>(wz)));
                float dy = std::fabs(sp.y - static_cast<float>(wy));
                if (dx < 4.5f && dz < 4.5f && dy < 4.5f) {
                    char bbuf[192];
                    std::snprintf(bbuf, sizeof(bbuf),
                        "[PHYS_BIND] Player actor matched: veh=0x%p sec=(%d,%d) sp=(%.1f,%.1f) d=(%.2f,%.2f,%.2f)",
                        vehicle, static_cast<int>(sp.secX), static_cast<int>(sp.secZ), sp.x, sp.z, dx, dy, dz);
                    log_file_line(bbuf, true);
                    return true;
                }
                return false;
            }
        }
    }
    // Require verified SCS world_placement before bonding to a vehicle pointer
    return false;
}

void record_traffic_actor(void* vehicle, void* actor, void** vtable, const Vec3& linVel) {
    if (!vehicle || !actor || !vtable) return;
    auto getSectorPos = reinterpret_cast<GetSectorPosFn>(vtable[0x130 / 8]);
    if (!getSectorPos) return;
    PrismSectorPos sp{};
    getSectorPos(actor, &sp);
    if (!std::isfinite(sp.x) || !std::isfinite(sp.y) || !std::isfinite(sp.z)) return;

    ULONGLONG now = GetTickCount64();
    int freeIdx = -1;
    int oldIdx  = 0;
    ULONGLONG oldest = ~0ULL;

    for (int i = 0; i < 32; ++i) {
        if (g_traffic[i].veh == vehicle) { freeIdx = i; break; }
        if (g_traffic[i].veh == nullptr && freeIdx < 0) freeIdx = i;
        if (g_traffic[i].tsMs < oldest) { oldest = g_traffic[i].tsMs; oldIdx = i; }
    }
    if (freeIdx < 0) freeIdx = oldIdx;
    bool wasNew = (g_traffic[freeIdx].veh != vehicle);
    g_traffic[freeIdx] = { vehicle, sp.x, sp.y, sp.z, sp.secX, sp.secZ, linVel.x, linVel.z, now };
    if (wasNew) ++g_trafficSeenCount;
}

float compute_slipstream_factor(void* playerVeh, const PrismSectorPos& ownPos, float fwdX, float fwdZ, float rightX, float rightZ, float& outDist) {
    outDist = 0.0f;
    if (!g_cfg.mod_raycast || !g_cfg.slipstream_enabled) return 0.0f;

    ULONGLONG now = GetTickCount64();
    float bestDist = 999.0f;
    int validTargets = 0;

    for (int i = 0; i < 32; ++i) {
        const auto& te = g_traffic[i];
        if (!te.veh || te.veh == playerVeh) continue;
        if (now - te.tsMs > 250) continue;

        float tgtSpdSq = te.vx * te.vx + te.vz * te.vz;
        if (tgtSpdSq < 25.0f) continue; // Ignore parked/toll gates/static props (<5 m/s)
        // Must travel roughly same direction (ignore oncoming traffic!)
        float vFwd = te.vx * fwdX + te.vz * fwdZ;
        if (vFwd < 5.0f) continue;

        int dSecX = static_cast<int>(te.sx) - static_cast<int>(ownPos.secX);
        int dSecZ = static_cast<int>(te.sz) - static_cast<int>(ownPos.secZ);
        float dx = (dSecX >= -2 && dSecX <= 2)
                 ? (static_cast<float>(dSecX) * 512.0f + (te.x - ownPos.x))
                 : wrap_sector_diff(te.x - ownPos.x);
        float dz = (dSecZ >= -2 && dSecZ <= 2)
                 ? (static_cast<float>(dSecZ) * 512.0f + (te.z - ownPos.z))
                 : wrap_sector_diff(te.z - ownPos.z);
        float dy = std::fabs(te.y - ownPos.y);
        if (dy > 3.5f) continue;

        float ahead = dx * fwdX + dz * fwdZ;
        float side  = std::fabs(dx * rightX + dz * rightZ);
        ++validTargets;

        if (ahead >= 2.2f && ahead <= 40.0f && side <= 2.2f) {
            if (ahead < bestDist) bestDist = ahead;
        }
    }
    g_tel.dbg_raycast_ready.store(validTargets > 0 || g_trafficSeenCount > 0, std::memory_order_relaxed);

    if (bestDist <= 40.0f) {
        outDist = bestDist;
        float distStrength = clamp_f(1.0f - (bestDist - 3.0f) / 37.0f, 0.0f, 1.0f);
        return distStrength;
    }
    return 0.0f;
}

// Shared pointer guards before reading/mutating dynamically resolved structs and float[N] arrays inside BaseVehicle
static bool is_readable_ptr_range(uintptr_t ptrVal, size_t byteSize) {
    if (ptrVal < 0x10000ULL || (ptrVal & 7ULL) != 0ULL) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(ptrVal), &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kReadMask) == 0) return false;
    uintptr_t endAddr = ptrVal + static_cast<uintptr_t>(byteSize);
    uintptr_t regEnd  = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return endAddr > ptrVal && endAddr <= regEnd;
}

static bool is_writable_float_array(uintptr_t ptrVal, uint64_t count) {
    if (ptrVal < 0x10000ULL || (ptrVal & 3ULL) != 0ULL) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(ptrVal), &mbi, sizeof(mbi)) == 0) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    constexpr DWORD kWriteMask = PAGE_READWRITE | PAGE_WRITECOPY |
                                 PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kWriteMask) == 0) return false;
    uintptr_t endAddr = ptrVal + static_cast<uintptr_t>(count * sizeof(float));
    uintptr_t regEnd  = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return endAddr > ptrVal && endAddr <= regEnd;
}

// =============================================================================
// hkTruckStep: Drivetrain Override (0x520) + GasHook (Launch Control / Rev-Match)
// =============================================================================
void __fastcall hkTruckStep(void* vehicle) {
    if (!oTruckStep) return;

    int cls = g_tel.detected_class.load(std::memory_order_relaxed);
    if (cls == static_cast<int>(CarClass::Truck) || g_stopPhys.load(std::memory_order_relaxed) ||
        g_tel.paused.load(std::memory_order_relaxed) || !vehicle)
    {
        oTruckStep(vehicle);
        return;
    }

    void* knownPlayer = g_playerVehPtr.load(std::memory_order_relaxed);
    if (knownPlayer != nullptr && knownPlayer != vehicle) {
        oTruckStep(vehicle);
        return;
    }

    PluginConfig cfg = get_cfg_snapshot();
    auto* vbytes = static_cast<uint8_t*>(vehicle);

    // 1. Auto-discover & verify internal throttle field in vehicle +0x1400..+0x1500
    if (cfg.mod_gas_hook && knownPlayer == vehicle && !g_throttleVerified) {
        float scsThr = g_tel.throttle.load(std::memory_order_relaxed);
        if (scsThr > 0.25f && scsThr < 0.96f) {
            if (g_throttleCandOff != 0) {
                float v = *reinterpret_cast<float*>(vbytes + g_throttleCandOff);
                if (std::fabs(v - scsThr) < 0.03f) {
                    if (++g_throttleHits >= 6) {
                        g_throttleOff = g_throttleCandOff;
                        g_throttleVerified = true;
                        char tb[128];
                        std::snprintf(tb, sizeof(tb), "[GAS_HOOK] Verified internal throttle offset +0x%zX", g_throttleOff);
                        log_file_line(tb, true);
                    }
                } else {
                    g_throttleCandOff = 0;
                    g_throttleHits = 0;
                }
            } else {
                // Prefer known candidate +0x148C first, then scan +0x1400..+0x1520 step 4
                float v148c = *reinterpret_cast<float*>(vbytes + 0x148C);
                if (std::fabs(v148c - scsThr) < 0.03f) {
                    g_throttleCandOff = 0x148C;
                    g_throttleHits = 1;
                } else {
                    for (size_t off = 0x1400; off <= 0x1520; off += 4) {
                        float cand = *reinterpret_cast<float*>(vbytes + off);
                        if (std::isfinite(cand) && std::fabs(cand - scsThr) < 0.03f) {
                            g_throttleCandOff = off;
                            g_throttleHits = 1;
                            break;
                        }
                    }
                }
            }
        }
    }

    // 1b. Auto-discover & verify internal brake float (static hint from BaseVehicleDrivetrainStep +0x730, fallback scan +0x600..+0x1800)
    if (knownPlayer == vehicle && !g_brakeVerified) {
        struct BrkCand { size_t off; int hits; int miss; float minV; float maxV; bool sawZero; };
        static BrkCand s_brkCands[48]{};
        static int     s_brkCandCount = 0;
        static bool    s_brkSeeded    = false;
        static int     s_brkDbgTicks  = 0;
        static bool    s_brkDbgLogged = false;
        static bool    s_hintSawZero  = false;
        static int     s_hintHits     = 0;

        float scsBrk = g_tel.brake.load(std::memory_order_relaxed);
        float scsClt = g_tel.clutch.load(std::memory_order_relaxed);
        float scsStr = g_tel.steer.load(std::memory_order_relaxed);

        // Fast exact verification for static BaseVehicleDrivetrainStep hint (+0x730)
        if (g_brakeHintOff != 0) {
            float hv = *reinterpret_cast<float*>(vbytes + g_brakeHintOff);
            if (scsBrk < 0.02f && std::isfinite(hv) && hv >= -0.005f && hv < 0.03f) {
                s_hintSawZero = true;
            } else if (s_hintSawZero && scsBrk >= 0.08f && std::isfinite(hv) && std::fabs(hv - scsBrk) < 0.04f) {
                if (++s_hintHits >= 3) {
                    g_brakeOff = g_brakeHintOff;
                    g_brakeVerified = true;
                    char bb[128];
                    std::snprintf(bb, sizeof(bb), "[BRAKE_HOOK] Verified internal brake offset +0x%zX (hint, thr=+0x%zX)", g_brakeOff, g_throttleOff);
                    log_file_line(bb, true);
                }
            } else if (scsBrk >= 0.08f && (!std::isfinite(hv) || std::fabs(hv - scsBrk) > 0.12f)) {
                s_hintHits = 0;
            }
        }

        if (!g_brakeVerified && scsBrk < 0.02f && s_brkSeeded) {
            // Crucial check: true brake input float MUST drop near 0 when brake is released (rejects 0.999 air-pressure / inverted clutch!)
            int alive = 0;
            for (int i = 0; i < s_brkCandCount; ++i) {
                float v = *reinterpret_cast<float*>(vbytes + s_brkCands[i].off);
                if (std::isfinite(v) && v >= -0.005f && v < 0.03f) {
                    s_brkCands[i].sawZero = true;
                    s_brkCands[alive++] = s_brkCands[i];
                }
            }
            s_brkCandCount = alive;
            if (s_brkCandCount == 0) s_brkSeeded = false;
        } else if (!g_brakeVerified && scsBrk >= 0.08f && scsBrk <= 0.995f && std::fabs(scsBrk - scsClt) > 0.06f && std::fabs(scsBrk - scsStr) > 0.06f) {
            ++s_brkDbgTicks;
            if (!s_brkSeeded) {
                s_brkCandCount = 0;
                for (size_t off = 0x600; off <= 0x1800 && s_brkCandCount < 48; off += 4) {
                    if (g_throttleVerified && off == g_throttleOff) continue;
                    if (g_throttleCandOff != 0 && off == g_throttleCandOff) continue;
                    float cand = *reinterpret_cast<float*>(vbytes + off);
                    if (std::isfinite(cand) && cand >= 0.0f && cand <= 1.05f && std::fabs(cand - scsBrk) < 0.075f) {
                        s_brkCands[s_brkCandCount++] = { off, 1, 0, scsBrk, scsBrk, false };
                    }
                }
                if (s_brkCandCount > 0) s_brkSeeded = true;
            } else {
                int alive = 0;
                for (int i = 0; i < s_brkCandCount; ++i) {
                    size_t off = s_brkCands[i].off;
                    if (g_throttleVerified && off == g_throttleOff) continue;
                    float v = *reinterpret_cast<float*>(vbytes + off);
                    float err = std::isfinite(v) ? std::fabs(v - scsBrk) : 99.0f;
                    if (err < 0.075f) {
                        if (scsBrk < s_brkCands[i].minV) s_brkCands[i].minV = scsBrk;
                        if (scsBrk > s_brkCands[i].maxV) s_brkCands[i].maxV = scsBrk;
                        ++s_brkCands[i].hits;
                        s_brkCands[i].miss = 0;
                        s_brkCands[alive++] = s_brkCands[i];
                    } else if (err < 0.18f && s_brkCands[i].miss < 2) {
                        ++s_brkCands[i].miss;
                        s_brkCands[alive++] = s_brkCands[i];
                    }
                }
                s_brkCandCount = alive;
                if (s_brkCandCount == 0) {
                    s_brkSeeded = false;
                } else {
                    size_t bestOff  = 0;
                    size_t bestDist = 0x10000;
                    for (int i = 0; i < s_brkCandCount; ++i) {
                        if (s_brkCands[i].sawZero && s_brkCands[i].hits >= 6 && (s_brkCands[i].maxV - s_brkCands[i].minV) > 0.10f) {
                            size_t dist = g_throttleVerified
                                        ? ((s_brkCands[i].off > g_throttleOff) ? (s_brkCands[i].off - g_throttleOff) : (g_throttleOff - s_brkCands[i].off))
                                        : s_brkCands[i].off;
                            if (bestOff == 0 || dist < bestDist) {
                                bestOff  = s_brkCands[i].off;
                                bestDist = dist;
                            }
                        }
                    }
                    if (bestOff != 0) {
                        g_brakeOff = bestOff;
                        g_brakeVerified = true;
                        char bb[128];
                        std::snprintf(bb, sizeof(bb), "[BRAKE_HOOK] Verified internal brake offset +0x%zX (thr=+0x%zX)", g_brakeOff, g_throttleOff);
                        log_file_line(bb, true);
                    }
                }
            }
            if (!g_brakeVerified && !s_brkDbgLogged && s_brkDbgTicks >= 45 && g_throttleVerified) {
                s_brkDbgLogged = true;
                size_t base = (g_throttleOff >= 0x10) ? (g_throttleOff - 0x10) : 0;
                char dbuf[256];
                std::snprintf(dbuf, sizeof(dbuf),
                    "[BRAKE_SCAN_DBG] scsBrk=%.3f thrOff=+0x%zX cands=%d window[+0x%zX]: %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f",
                    scsBrk, g_throttleOff, s_brkCandCount, base,
                    *reinterpret_cast<float*>(vbytes + base + 0x00), *reinterpret_cast<float*>(vbytes + base + 0x04),
                    *reinterpret_cast<float*>(vbytes + base + 0x08), *reinterpret_cast<float*>(vbytes + base + 0x0C),
                    *reinterpret_cast<float*>(vbytes + base + 0x10), *reinterpret_cast<float*>(vbytes + base + 0x14),
                    *reinterpret_cast<float*>(vbytes + base + 0x18), *reinterpret_cast<float*>(vbytes + base + 0x1C),
                    *reinterpret_cast<float*>(vbytes + base + 0x20));
                log_file_line(dbuf, true);
            }
        }
    }

    // 2. RAII GasHook + BrakeHook (100% plugin brake solver above 4.5 km/h when solo without trailer)
    bool   swappedThr    = false;
    float  origThr       = 0.0f;
    bool   swappedBrk    = false;
    float  origBrk       = 0.0f;
    bool   swappedWbm    = false;
    float* pWbmArr       = nullptr;
    float  origWbm[4]    = {};
    static int32_t   s_prevGear        = 0;
    static int32_t   s_lastNonZeroGear = 0;
    static ULONGLONG s_lastNonZeroMs   = 0;
    static ULONGLONG s_blipUntilMs     = 0;
    bool launchAct = false, revAct = false;

    if (cfg.mod_gas_hook && g_throttleVerified && knownPlayer == vehicle && !ui_menu::g_ui.menu_open) {
        ControlShifterType cst = static_cast<ControlShifterType>(g_tel.control_shifter.load(std::memory_order_relaxed));
        bool isManual = (cst == ControlShifterType::Manual || cst == ControlShifterType::HShifter);
        int32_t gear = g_tel.gear.load(std::memory_order_relaxed);
        float   rpm  = g_tel.rpm.load(std::memory_order_relaxed);
        float   spdKmh = std::fabs(g_tel.speed_mps.load(std::memory_order_relaxed)) * 3.6f;
        float   clt    = g_tel.clutch.load(std::memory_order_relaxed);
        float*  pThr   = reinterpret_cast<float*>(vbytes + g_throttleOff);
        float   userThr = *pThr;

        ULONGLONG nowMs = GetTickCount64();
        if (gear > 0) {
            bool directDown  = (s_prevGear > gear);
            bool hShiftDown  = (s_prevGear == 0 && s_lastNonZeroGear > gear && (nowMs - s_lastNonZeroMs) < 900);
            if ((directDown || hShiftDown) && clt > 0.45f) {
                s_blipUntilMs = nowMs + 155; // single 155ms rev-match blip on downshift edge
            }
            s_lastNonZeroGear = gear;
            s_lastNonZeroMs   = nowMs;
        }
        s_prevGear = gear;
        if (cfg.shifter_mode == static_cast<int>(ShifterMode::RevMatch) &&
            nowMs < s_blipUntilMs && clt > 0.30f && userThr < 0.25f)
        {
            origThr = userThr;
            *pThr = 0.72f;
            swappedThr = true;
            revAct = true;
        } else if (cfg.launch_control && isManual && spdKmh < 3.5f &&
                   (clt > 0.85f || gear == 0) && userThr > 0.65f)
        {
            origThr = userThr;
            float err = (cfg.launch_rpm - rpm) / 420.0f;
            float targetT = clamp_f(0.35f + err * 0.65f, 0.02f, userThr);
            *pThr = targetT;
            swappedThr = true;
            launchAct = true;
        } else {
            float tcCap = g_tcThrottleCap.load(std::memory_order_relaxed);
            if (cfg.assist_enabled && cfg.esp_level > 0 && !cfg.drift_mode &&
                gear > 0 && tcCap < 0.99f && userThr > tcCap + 0.01f)
            {
                origThr = userThr;
                *pThr = tcCap;
                swappedThr = true;
            }
        }
    }
    g_tel.dbg_launch_active.store(launchAct, std::memory_order_relaxed);
    g_tel.dbg_revmatch_active.store(revAct, std::memory_order_relaxed);

    // 2b. RAII Native Brake Zeroing (smooth handoff 0.7..1.5 km/h for hill-hold; 100% plugin brake solver >=1.5 km/h!)
    // Zero wheel_max_brake_torque (+0x5c8) instead of effective_brake (+0x730) so DriveCtrl/Automatic keep knowing pedal state
    // and disengage idle anti-stall thrust instead of fighting 0.35G against braking in 1st/reverse gear.
    if (g_brakeVerified && knownPlayer == vehicle && !ui_menu::g_ui.menu_open &&
        !g_tel.has_trailer.load(std::memory_order_relaxed) && !g_tel.parking_brake.load(std::memory_order_relaxed))
    {
        float spdKmhNow = std::fabs(g_tel.speed_mps.load(std::memory_order_relaxed)) * 3.6f;
        float nativeBlend = clamp_f((1.5f - spdKmhNow) / 0.8f, 0.0f, 1.0f);
        if (nativeBlend < 0.999f) {
            if (g_wheelBrkMaxOff != 0) {
                uintptr_t wbmPtr = *reinterpret_cast<uintptr_t*>(vbytes + g_wheelBrkMaxOff + 0x08);
                uint64_t  wbmCnt = *reinterpret_cast<uint64_t*>(vbytes + g_wheelBrkMaxOff + 0x10);
                if (wbmCnt == 4 && is_writable_float_array(wbmPtr, 4)) {
                    float* wbm = reinterpret_cast<float*>(wbmPtr);
                    bool validWbm = true;
                    for (int i = 0; i < 4; ++i) {
                        if (!std::isfinite(wbm[i]) || wbm[i] < 0.0f || wbm[i] > 1e7f) { validWbm = false; break; }
                    }
                    if (validWbm) {
                        pWbmArr = wbm;
                        for (int i = 0; i < 4; ++i) {
                            origWbm[i] = wbm[i];
                            wbm[i]     = origWbm[i] * nativeBlend;
                        }
                        swappedWbm = true;
                    }
                }
            }
            if (!swappedWbm) {
                float* pBrk = reinterpret_cast<float*>(vbytes + g_brakeOff);
                origBrk = *pBrk;
                if (origBrk > 0.001f) {
                    *pBrk = origBrk * nativeBlend;
                    swappedBrk = true;
                }
            }
        }
        g_nativeBrakeFrac.store(nativeBlend, std::memory_order_relaxed);
        g_brakeOverrideActive.store(true, std::memory_order_relaxed);
    } else {
        g_nativeBrakeFrac.store(1.0f, std::memory_order_relaxed);
        g_brakeOverrideActive.store(false, std::memory_order_relaxed);
    }

    // 3. Drivetrain override in vdata + g_poweredArrOff (0x520)
    bool     swappedDrv = false;
    uint8_t* powered    = nullptr;
    uint8_t  orig0 = 0, orig1 = 0;

    int drvOverride = resolve_target_native_drive(cfg.drive_override, g_tel.detected_class.load(std::memory_order_relaxed));
    if (drvOverride >= 1 && drvOverride <= 3 && knownPlayer == vehicle) {
        void* vdata = *reinterpret_cast<void**>(vbytes + 0x200);
        if (vdata) {
            auto* vdbytes = static_cast<uint8_t*>(vdata);
            uint32_t wheelCount = *reinterpret_cast<uint32_t*>(vdbytes + 0x678);
            uint64_t axleCnt    = *reinterpret_cast<uint64_t*>(vdbytes + g_poweredArrOff + 0x10);
            uint8_t* pwrPtr     = *reinterpret_cast<uint8_t**>(vdbytes + g_poweredArrOff + 0x08);
            if (wheelCount == 4 && axleCnt == 2 && pwrPtr && pwrPtr[0] <= 1 && pwrPtr[1] <= 1) {
                orig0 = pwrPtr[0];
                orig1 = pwrPtr[1];
                bool axle0IsFront = g_tel.wheel_is_front[0].load(std::memory_order_relaxed);
                if (drvOverride == static_cast<int>(DriveType::FWD)) {
                    pwrPtr[0] = axle0IsFront ? 1 : 0;
                    pwrPtr[1] = axle0IsFront ? 0 : 1;
                } else if (drvOverride == static_cast<int>(DriveType::RWD)) {
                    pwrPtr[0] = axle0IsFront ? 0 : 1;
                    pwrPtr[1] = axle0IsFront ? 1 : 0;
                } else {
                    pwrPtr[0] = 1;
                    pwrPtr[1] = 1;
                }
                powered = pwrPtr;
                swappedDrv = true;
            }
        }
    }

    oTruckStep(vehicle);

    // RAII restore throttle & brake immediately after native step
    if (swappedThr) {
        *reinterpret_cast<float*>(vbytes + g_throttleOff) = origThr;
    }
    if (swappedWbm && pWbmArr) {
        for (int i = 0; i < 4; ++i) pWbmArr[i] = origWbm[i];
    }
    if (swappedBrk) {
        *reinterpret_cast<float*>(vbytes + g_brakeOff) = origBrk;
    }

    static int s_lastOv = 0;
    if (swappedDrv && powered) {
        uint8_t new0 = powered[0], new1 = powered[1];
        powered[0] = orig0;
        powered[1] = orig1;
        if (s_lastOv != drvOverride) {
            s_lastOv = drvOverride;
            char drvBuf[160];
            std::snprintf(drvBuf, sizeof(drvBuf),
                "[TRUCK_HOOK] drivetrain override active: %s orig=[%u,%u] -> new=[%u,%u]",
                drive_type_name(static_cast<DriveType>(drvOverride)),
                static_cast<unsigned>(orig0), static_cast<unsigned>(orig1),
                static_cast<unsigned>(new0), static_cast<unsigned>(new1));
            plugin_log(SCS_LOG_TYPE_message, drvBuf);
        }
    } else if (drvOverride == 0 && s_lastOv != 0) {
        s_lastOv = 0;
        plugin_log(SCS_LOG_TYPE_message, "[TRUCK_HOOK] drivetrain override cleared (Auto)");
    }
}

// =============================================================================
// hkDriveCtrlStep: Native Drivetrain Rebuild (ctrl+0xa0 / +0xc8 / +0x2bc)
// =============================================================================
void __fastcall hkDriveCtrlStep(void* ctrl) {
    if (!oDriveCtrlStep) return;
    if (!ctrl || g_stopPhys.load(std::memory_order_relaxed)) {
        oDriveCtrlStep(ctrl);
        return;
    }

    auto* cbytes = static_cast<uint8_t*>(ctrl);
    void* vehicle = *reinterpret_cast<void**>(cbytes + 0x10);
    void* knownPlayer = g_playerVehPtr.load(std::memory_order_relaxed);
    int cls = g_tel.detected_class.load(std::memory_order_relaxed);
    if (!vehicle || !knownPlayer || vehicle != knownPlayer ||
        cls == static_cast<int>(CarClass::Truck) ||
        g_tel.paused.load(std::memory_order_relaxed))
    {
        oDriveCtrlStep(ctrl);
        return;
    }

    auto* vbytes = static_cast<uint8_t*>(vehicle);
    if (*reinterpret_cast<void**>(vbytes + 0x150) != ctrl) {
        oDriveCtrlStep(ctrl);
        return;
    }

    void* vdata = *reinterpret_cast<void**>(vbytes + 0x200);
    if (!vdata) {
        oDriveCtrlStep(ctrl);
        return;
    }
    auto* vdbytes = static_cast<uint8_t*>(vdata);
    uint32_t wheelCount = *reinterpret_cast<uint32_t*>(vdbytes + 0x678);
    uint64_t axleCnt    = *reinterpret_cast<uint64_t*>(vdbytes + g_poweredArrOff + 0x10);
    uint8_t* pwrPtr     = *reinterpret_cast<uint8_t**>(vdbytes + g_poweredArrOff + 0x08);
    if (wheelCount != 4 || axleCnt != 2 || !pwrPtr || pwrPtr[0] > 1 || pwrPtr[1] > 1) {
        oDriveCtrlStep(ctrl);
        return;
    }

    static void*    s_savedCtrl   = nullptr;
    static void*    s_savedVdata  = nullptr;
    static bool     s_overridden  = false;
    static uint32_t s_orig2bc     = 0;
    static uint8_t  s_orig0       = 0;
    static uint8_t  s_orig1       = 0;
    static int      s_lastDrvMode = -1;

    if (s_savedCtrl != ctrl || s_savedVdata != vdata) {
        s_savedCtrl   = ctrl;
        s_savedVdata  = vdata;
        s_overridden  = false;
        s_orig2bc     = *reinterpret_cast<uint32_t*>(cbytes + 0x2bc);
        s_orig0       = pwrPtr[0];
        s_orig1       = pwrPtr[1];
        s_lastDrvMode = 0;
    }

    PluginConfig cfg = get_cfg_snapshot();
    int drvOverride = resolve_target_native_drive(cfg.drive_override, cls);

    if (drvOverride >= 1 && drvOverride <= 3 && g_rebuildAxlesFn) {
        bool axle0IsFront = g_tel.wheel_is_front[0].load(std::memory_order_relaxed);
        uint8_t want0 = 1, want1 = 1;
        if (drvOverride == static_cast<int>(DriveType::FWD)) {
            want0 = axle0IsFront ? 1 : 0;
            want1 = axle0IsFront ? 0 : 1;
        } else if (drvOverride == static_cast<int>(DriveType::RWD)) {
            want0 = axle0IsFront ? 0 : 1;
            want1 = axle0IsFront ? 1 : 0;
        }

        uint32_t wantMask      = (want0 ? 0x03u : 0u) | (want1 ? 0x0Cu : 0u);
        uint64_t wantA0Cnt     = (want0 && want1) ? 2ULL : 1ULL;
        uint64_t wantFirstAxle = want0 ? 0ULL : 1ULL;

        uint32_t  cur2bc = *reinterpret_cast<uint32_t*>(cbytes + 0x2bc);
        uint64_t* a0Ptr  = *reinterpret_cast<uint64_t**>(cbytes + 0xa0 + 0x08);
        uint64_t  a0Cnt  = *reinterpret_cast<uint64_t*>(cbytes + 0xa0 + 0x10);

        bool needMask  = (cur2bc != wantMask);
        bool needAxles = (a0Cnt != wantA0Cnt) ||
                         (wantA0Cnt == 1 && (!a0Ptr || a0Ptr[0] != wantFirstAxle));

        if (needAxles) {
            uint8_t saved0 = pwrPtr[0], saved1 = pwrPtr[1];
            pwrPtr[0] = want0;
            pwrPtr[1] = want1;
            g_rebuildAxlesFn(ctrl, nullptr);
            pwrPtr[0] = saved0;
            pwrPtr[1] = saved1;
        }
        if (needMask || needAxles) {
            *reinterpret_cast<uint32_t*>(cbytes + 0x2bc) = wantMask;
        }
        s_overridden = true;

        if (s_lastDrvMode != drvOverride) {
            s_lastDrvMode = drvOverride;
            uint32_t new2bc   = *reinterpret_cast<uint32_t*>(cbytes + 0x2bc);
            uint64_t newA0Cnt = *reinterpret_cast<uint64_t*>(cbytes + 0xa0 + 0x10);
            uint64_t newC8Cnt = *reinterpret_cast<uint64_t*>(cbytes + 0xc8 + 0x10);
            uint8_t  b370     = *(cbytes + 0x370);
            uint8_t  b371     = *(cbytes + 0x371);
            char msg[224];
            std::snprintf(msg, sizeof(msg),
                "[DRIVE_CTRL] mode=%s ctrl=0x%p 0x370=%u 0x371=%u 0x2bc=0x%X (orig=0x%X) a0_cnt=%llu c8_cnt=%llu",
                drive_type_name(static_cast<DriveType>(drvOverride)), ctrl,
                static_cast<unsigned>(b370), static_cast<unsigned>(b371),
                new2bc, s_orig2bc,
                static_cast<unsigned long long>(newA0Cnt),
                static_cast<unsigned long long>(newC8Cnt));
            plugin_log(SCS_LOG_TYPE_message, msg);
        }
    } else if (drvOverride == 0 && s_overridden && g_rebuildAxlesFn) {
        uint8_t saved0 = pwrPtr[0], saved1 = pwrPtr[1];
        pwrPtr[0] = s_orig0;
        pwrPtr[1] = s_orig1;
        // 4-wheel passenger cars have no liftable-axle vector; pass nullptr safely like the override branch above.
        g_rebuildAxlesFn(ctrl, nullptr);
        pwrPtr[0] = saved0;
        pwrPtr[1] = saved1;
        *reinterpret_cast<uint32_t*>(cbytes + 0x2bc) = s_orig2bc;
        s_overridden  = false;
        s_lastDrvMode = 0;

        uint64_t newA0Cnt = *reinterpret_cast<uint64_t*>(cbytes + 0xa0 + 0x10);
        uint64_t newC8Cnt = *reinterpret_cast<uint64_t*>(cbytes + 0xc8 + 0x10);
        char msg[192];
        std::snprintf(msg, sizeof(msg),
            "[DRIVE_CTRL] restored Auto ctrl=0x%p 0x2bc=0x%X a0_cnt=%llu c8_cnt=%llu",
            ctrl, *reinterpret_cast<uint32_t*>(cbytes + 0x2bc),
            static_cast<unsigned long long>(newA0Cnt),
            static_cast<unsigned long long>(newC8Cnt));
        plugin_log(SCS_LOG_TYPE_message, msg);
    }

    oDriveCtrlStep(ctrl);
}

// =============================================================================
// Bump Stability Pre-Step (Player vehicle ONLY, airborne recovery fixed!)
// =============================================================================
float apply_bump_stability_player(void* vehicle, void* arg, bool doReset) {
    if (!vehicle || !g_wheelsOff || !g_suspOff) return 0.0f;
    if (!g_cfg.bump_stability || g_tel.paused.load(std::memory_order_relaxed)) return 0.0f;

    if (doReset || g_playerBumpVeh != vehicle) {
        g_playerBumpVeh = vehicle;
        std::memset(g_playerValidSusp, 0, sizeof(g_playerValidSusp));
    }

    auto* vbytes = static_cast<uint8_t*>(vehicle);
    uint8_t* wheelsArr = *reinterpret_cast<uint8_t**>(vbytes + g_wheelsOff + 0x08);
    void**   wheelObjs = *reinterpret_cast<void***>(vbytes + g_suspOff + 0x08);
    uint64_t wheelCnt  = *reinterpret_cast<uint64_t*>(vbytes + g_wheelsOff + 0x10);
    uint64_t suspCnt   = *reinterpret_cast<uint64_t*>(vbytes + g_suspOff + 0x10);
    if (!wheelsArr || !wheelObjs || wheelCnt < 1 || wheelCnt > 16 || suspCnt < wheelCnt) {
        return 0.0f;
    }

    float stepPeakBump = 0.0f;
    for (uint64_t i = 0; i < wheelCnt; ++i) {
        uint8_t* wEntry   = wheelsArr + i * 0x28;
        uint8_t  onGround = wEntry[0x00];
        float*   suspPtr  = reinterpret_cast<float*>(wEntry + 0x04);
        float    cur      = *suspPtr;
        if (!std::isfinite(cur)) continue;

        if (onGround == 0) {
            g_playerValidSusp[i] = 0;
            continue;
        }
        // Fix v2.3.0 bug: re-anchor cleanly when landing or on arg==nullptr instead of banning forever!
        if (!arg || !g_playerValidSusp[i]) {
            g_playerPrevSusp[i]  = cur;
            g_playerValidSusp[i] = 1;
            continue;
        }

        float maxDelta = 0.075f;
        void* wObj = wheelObjs[i];
        if (wObj) {
            float wParam = *reinterpret_cast<const float*>(static_cast<const uint8_t*>(wObj) + 0x18);
            if (wParam > 0.020f && wParam < 1.500f) maxDelta = 0.012f / wParam;
        }

        float prev = g_playerPrevSusp[i];
        float diff = cur - prev;
        float absDiff = std::fabs(diff);
        if (absDiff > stepPeakBump) stepPeakBump = absDiff;

        if (diff > maxDelta) {
            cur = prev + maxDelta;
            *suspPtr = cur;
        } else if (diff < -maxDelta) {
            cur = prev - maxDelta;
            *suspPtr = cur;
        }
        g_playerPrevSusp[i]  = cur;
        g_playerValidSusp[i] = 1;
    }
    return arg ? stepPeakBump : 0.0f;
}

// =============================================================================
// Main Physics Hook: hkVehicleStep (v3.0 Solver + Diff + Surfaces + Slipstream + FFB)
// =============================================================================
void __fastcall hkVehicleStep(void* vehicle, void* arg) {
    if (!oVehicleStep) return;

    static bool     s_wasPaused = false;
    static uint32_t s_topCfgGen = 0;
    bool     nowPaused = g_tel.paused.load(std::memory_order_relaxed);
    uint32_t topGen    = g_tel.config_gen.load(std::memory_order_relaxed);
    bool     needClear = false;
    if (s_topCfgGen != topGen) {
        s_topCfgGen = topGen;
        needClear = true;
    }
    if (s_wasPaused && !nowPaused) {
        needClear = true;
    }
    s_wasPaused = nowPaused;

    void* knownPlayer = g_playerVehPtr.load(std::memory_order_relaxed);
    if (needClear) {
        g_playerVehPtr.store(nullptr, std::memory_order_relaxed);
        g_playerBumpVeh = nullptr;
        std::memset(g_playerValidSusp, 0, sizeof(g_playerValidSusp));
        knownPlayer = nullptr;
    }

    int   detCls      = g_tel.detected_class.load(std::memory_order_relaxed);
    bool  isTruck     = (detCls == static_cast<int>(CarClass::Truck));

    if (!isTruck && !nowPaused && !g_stopPhys.load(std::memory_order_relaxed) && knownPlayer == vehicle && knownPlayer != nullptr) {
        g_playerStepBump = apply_bump_stability_player(vehicle, arg, false);
    }

    oVehicleStep(vehicle, arg);

    if (g_stopPhys.load(std::memory_order_relaxed) || !vehicle) return;
    if (nowPaused) {
        g_tcThrottleCap.store(1.0f, std::memory_order_relaxed);
        g_tel.dbg_tc_cut_active.store(false, std::memory_order_relaxed);
        g_tel.block_shift_down.store(false, std::memory_order_relaxed);
        ffb_dinput_set_target_force(0.0f, 0.0f, 0.0f, false);
        return;
    }

    auto* vbytes = static_cast<uint8_t*>(vehicle);
    void* vdata  = *reinterpret_cast<void**>(vbytes + 0x200);
    if (!vdata) return;
    uint32_t wheelCount = *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(vdata) + 0x678);

    void* actor = *reinterpret_cast<void**>(vbytes + 0x30);
    if (!actor) return;
    void** vtable = *reinterpret_cast<void***>(actor);
    if (!vtable) return;

    auto getLinVel = reinterpret_cast<GetVec3Fn>(vtable[0x138 / 8]);
    if (!getLinVel) return;
    Vec3 linVel = {0.0f, 0.0f, 0.0f};
    getLinVel(actor, &linVel);
    if (!std::isfinite(linVel.x) || !std::isfinite(linVel.y) || !std::isfinite(linVel.z)) return;

    float actorHorizMps = std::sqrt(linVel.x * linVel.x + linVel.z * linVel.z);

    // Exact player-vs-AI match using sector world coordinates (+0x130)
    if (wheelCount < 2 || wheelCount > 4 || !is_player_actor(vehicle, actor, vtable, actorHorizMps)) {
        // Record other dynamic vehicles (cars, trucks, trailers) for PhysX-safe slipstream!
        record_traffic_actor(vehicle, actor, vtable, linVel);
        return;
    }

    g_playerVehPtr.store(vehicle, std::memory_order_relaxed);

    // Master Truck bypass (never touch trucks even in Advanced mode)
    if (isTruck) {
        g_tel.dbg_downforce_g.store(0.0f, std::memory_order_relaxed);
        g_tel.dbg_drag_g.store(0.0f, std::memory_order_relaxed);
        g_tel.dbg_esp_active.store(false, std::memory_order_relaxed);
        g_tel.dbg_abs_active.store(false, std::memory_order_relaxed);
        ffb_dinput_set_target_force(0.0f, 0.0f, 0.0f, false);
        return;
    }

    auto getMass           = reinterpret_cast<GetFloatFn>(vtable[0x088 / 8]);
    auto getInvMass        = reinterpret_cast<GetFloatFn>(vtable[0x090 / 8]);
    auto getRotation       = reinterpret_cast<GetQuatFn>(vtable[0x108 / 8]);
    auto getSectorPos      = reinterpret_cast<GetSectorPosFn>(vtable[0x130 / 8]);
    auto getAngVel         = reinterpret_cast<GetVec3Fn>(vtable[0x158 / 8]);
    auto applyCentralForce = reinterpret_cast<ApplyVec3Fn>(vtable[0x268 / 8]);
    auto applyTorque       = reinterpret_cast<ApplyVec3Fn>(vtable[0x2B0 / 8]);
    if (!getRotation || !getAngVel || !applyCentralForce || !applyTorque) return;

    float m088 = getMass ? getMass(actor) : 0.0f;
    float m090 = getInvMass ? getInvMass(actor) : 0.0f;
    float mass = m088;
    if (!std::isfinite(mass) || mass <= 1e-4f) {
        if (std::isfinite(m090) && m090 > 1e-6f) mass = 1.0f / m090;
    }
    if (!std::isfinite(mass) || mass <= 1e-4f || mass > 50000.0f) return;

    PluginConfig cfg = get_cfg_snapshot();

    // True substep dt directly from vehicle+0x238 (verified in BaseVehicleDrivetrainStep, kills QPC G-spikes!)
    float dt = *reinterpret_cast<float*>(vbytes + 0x238);
    if (!std::isfinite(dt) || dt < 0.002f || dt > 0.050f) {
        dt = 0.010f;
    }

    // Detect car change / config_gen / teleport > 35m
    static void*    s_lastPlayerVeh  = nullptr;
    static uint32_t s_lastCfgGen     = 0;
    static double   s_prevPosX = 0.0, s_prevPosY = 0.0, s_prevPosZ = 0.0;
    static bool     s_hasPrevPos     = false;
    static uint32_t s_prevGameTime   = 0;
    static bool     s_hasPrevGTime   = false;
    static float    s_tireTemp[4]    = { 22.0f, 22.0f, 22.0f, 22.0f };
    static float    s_brakeTemp[4]   = { 22.0f, 22.0f, 22.0f, 22.0f };

    bool doResetState = false;
    uint32_t curGen = g_tel.config_gen.load(std::memory_order_relaxed);
    if (s_lastPlayerVeh != vehicle) {
        s_lastPlayerVeh     = vehicle;
        g_angVelVerified    = false;
        g_angVelMatchStreak = 0;
        g_loggedAngVel.store(false, std::memory_order_relaxed);
        g_tel.dbg_angvel_hook_ok.store(false, std::memory_order_relaxed);
        doResetState        = true;
    }
    if (s_lastCfgGen != curGen) {
        s_lastCfgGen = curGen;
        doResetState = true;
    }
    if (g_tel.has_pos.load(std::memory_order_relaxed)) {
        double px = g_tel.pos_x.load(std::memory_order_relaxed);
        double py = g_tel.pos_y.load(std::memory_order_relaxed);
        double pz = g_tel.pos_z.load(std::memory_order_relaxed);
        if (s_hasPrevPos) {
            double dx = px - s_prevPosX, dy = py - s_prevPosY, dz = pz - s_prevPosZ;
            if (dx * dx + dy * dy + dz * dz > 1225.0) doResetState = true;
        }
        s_prevPosX = px; s_prevPosY = py; s_prevPosZ = pz;
        s_hasPrevPos = true;
    }
    uint32_t curGM = g_tel.game_time_mins.load(std::memory_order_relaxed);
    if (s_hasPrevGTime && (curGM > s_prevGameTime + 20 || curGM + 5 < s_prevGameTime)) {
        g_tel.reset_thermals.store(true, std::memory_order_relaxed);
    }
    s_prevGameTime = curGM;
    s_hasPrevGTime = true;

    float ambTemp = g_tel.ambient_temp.load(std::memory_order_relaxed);
    if (doResetState || g_tel.reset_thermals.exchange(false, std::memory_order_relaxed)) {
        for (int i = 0; i < 4; ++i) {
            s_tireTemp[i]  = ambTemp;
            s_brakeTemp[i] = ambTemp;
            g_tel.dbg_tire_temp[i].store(ambTemp, std::memory_order_relaxed);
            g_tel.dbg_brake_temp[i].store(ambTemp, std::memory_order_relaxed);
        }
        apply_bump_stability_player(vehicle, nullptr, true);
    }

    float speedMps = actorHorizMps;
    float speedKmh = speedMps * 3.6f;

    Quat q = {1.0f, 0.0f, 0.0f, 0.0f};
    getRotation(actor, &q);
    float fwdX = -2.0f * (q.x * q.z + q.w * q.y);
    float fwdZ = -(1.0f - 2.0f * (q.x * q.x + q.y * q.y));
    float fLen = std::sqrt(fwdX * fwdX + fwdZ * fwdZ);
    if (fLen > 1e-4f) { fwdX /= fLen; fwdZ /= fLen; }
    else { fwdX = 0.0f; fwdZ = -1.0f; }

    float rightX = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    float rightZ = 2.0f * (q.x * q.z - q.w * q.y);
    float rLen = std::sqrt(rightX * rightX + rightZ * rightZ);
    if (rLen > 1e-4f) { rightX /= rLen; rightZ /= rLen; }
    else { rightX = 1.0f; rightZ = 0.0f; }

    if (!g_loggedFirst.exchange(true, std::memory_order_relaxed)) {
        char buf[224];
        std::snprintf(buf, sizeof(buf),
            "[ets2_car_enhance] v3.2+ (4W+1kmh) first tick: veh=0x%p wheels=%u m088=%.4f m090=%.4f m*inv=%.4f dt=%.4f",
            vehicle, wheelCount, m088, m090, m088 * m090, dt);
        plugin_log(SCS_LOG_TYPE_message, buf);
    }
    g_tel.dbg_ticks.fetch_add(1, std::memory_order_relaxed);
    g_tel.dbg_raw_mass.store(mass, std::memory_order_relaxed);

    // Inertial G-force (3.8x scaled for HUD, divided by 3.80 for true physical G) + transient collision/curb impulse
    static Vec3  s_prevLinVel{0.0f, 0.0f, 0.0f};
    static bool  s_hasPrevVel  = false;
    static float s_gLatSmooth  = 0.0f;
    static float s_gLatFfb     = 0.0f;
    static float s_gLongSmooth = 0.0f;
    float        rawImpactLatMps2  = 0.0f;
    float        rawImpactLongMps2 = 0.0f;
    float        rawImpactVertMps2 = 0.0f;
    if (doResetState) { s_hasPrevVel = false; s_gLatSmooth = 0.0f; s_gLatFfb = 0.0f; s_gLongSmooth = 0.0f; }
    if (s_hasPrevVel && dt > 0.001f) {
        float ax = (linVel.x - s_prevLinVel.x) / dt;
        float ay = (linVel.y - s_prevLinVel.y) / dt;
        float az = (linVel.z - s_prevLinVel.z) / dt;
        float axFwd  = ax * fwdX + az * fwdZ;
        float axSide = ax * rightX + az * rightZ;
        rawImpactLongMps2 = axFwd;
        rawImpactLatMps2  = axSide;
        rawImpactVertMps2 = ay;
        float rawGLong = (-axFwd / 9.81f) * 3.80f;
        float rawGLat  = (-axSide / 9.81f) * 3.80f;
        rawGLong = clamp_f(rawGLong, -2.5f * 3.8f, 2.5f * 3.8f);
        rawGLat  = clamp_f(rawGLat,  -2.5f * 3.8f, 2.5f * 3.8f);
        float gAlpha = clamp_f(dt * 14.0f, 0.0f, 1.0f);
        float fAlpha = clamp_f(dt / (0.024f + dt), 0.0f, 1.0f); // 24ms smooth cornering G for FFB (kills substep jitter without mush)
        s_gLongSmooth += (rawGLong - s_gLongSmooth) * gAlpha;
        s_gLatSmooth  += (rawGLat  - s_gLatSmooth)  * gAlpha;
        s_gLatFfb     += (rawGLat  - s_gLatFfb)     * fAlpha;
    } else {
        s_hasPrevVel = true;
    }
    s_prevLinVel = linVel;
    g_tel.dbg_g_long.store(s_gLongSmooth, std::memory_order_relaxed);
    g_tel.dbg_g_lat.store(s_gLatSmooth, std::memory_order_relaxed);

    // Resolve corner indices [FL, FR, RL, RR]
    int cornerIdx[4] = { 0, 1, 2, 3 };
    if (g_tel.has_wheel_cfg.load(std::memory_order_relaxed)) {
        int fl = -1, fr = -1, rl = -1, rr = -1;
        for (int wi = 0; wi < 4; ++wi) {
            bool isF = g_tel.wheel_is_front[wi].load(std::memory_order_relaxed);
            bool isL = g_tel.wheel_is_left[wi].load(std::memory_order_relaxed);
            if (isF && isL && fl < 0)       fl = wi;
            else if (isF && !isL && fr < 0) fr = wi;
            else if (!isF && isL && rl < 0) rl = wi;
            else if (!isF && !isL && rr < 0) rr = wi;
        }
        if (fl >= 0 && fr >= 0 && rl >= 0 && rr >= 0) {
            cornerIdx[0] = fl; cornerIdx[1] = fr; cornerIdx[2] = rl; cornerIdx[3] = rr;
        }
    }

    int groundedWheels = 0;
    size_t wOff = g_wheelsOff ? g_wheelsOff : 0x4D8;
    uint8_t* wheelArr = *reinterpret_cast<uint8_t**>(vbytes + wOff + 0x08);
    uint64_t wheelArrCount = *reinterpret_cast<uint64_t*>(vbytes + wOff + 0x10);
    if (wheelArr && wheelArrCount >= wheelCount && wheelArrCount <= 16) {
        for (uint32_t w = 0; w < wheelCount; ++w) if (wheelArr[w * 0x28] != 0) ++groundedWheels;
    } else {
        groundedWheels = static_cast<int>(wheelCount);
    }

    float wheelGroundF[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    float wheelLinMps[4]  = { 0.0f, 0.0f, 0.0f, 0.0f };
    float wheelAngRadS[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float wheelSuspM[4]   = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (int c = 0; c < 4; ++c) {
        int wi = cornerIdx[c];
        wheelGroundF[c] = g_tel.wheel_on_ground[wi].load(std::memory_order_relaxed) ? 1.0f : 0.0f;
        float rad = g_tel.wheel_radius[wi].load(std::memory_order_relaxed);
        float wvel = g_tel.wheel_ang_vel[wi].load(std::memory_order_relaxed); // rev/s
        wheelAngRadS[c] = wvel * 6.2831853f;
        wheelLinMps[c]  = wheelAngRadS[c] * rad;
        wheelSuspM[c]   = g_tel.wheel_susp_deflect[wi].load(std::memory_order_relaxed);
    }

    // Resolve & verify internal wheel_ang_vel float[4] array (rad/s):
    // Real engine path: *(vehicle + g_subObjOff [0x150]) + g_angVelSubOff [0x168] (TArray<float> rad/s)
    auto read_angvel_tarray = [&](const uint8_t* objBase, size_t arrOff, float*& outArr) -> bool {
        uint64_t cnt = *reinterpret_cast<const uint64_t*>(objBase + arrOff + 0x10);
        if (cnt != wheelCount || wheelCount != 4) return false;
        uintptr_t ptrVal = *reinterpret_cast<const uintptr_t*>(objBase + arrOff + 0x08);
        if (!is_writable_float_array(ptrVal, cnt)) return false;
        outArr = reinterpret_cast<float*>(ptrVal);
        return true;
    };

    static void*     s_angScanVeh      = nullptr;
    static int       s_angScanAttempts = 0;
    static int       s_angHintMiss     = 0;
    static ULONGLONG s_lastAngScanMs   = 0;
    if (s_angScanVeh != vehicle) {
        s_angScanVeh      = vehicle;
        s_angScanAttempts = 0;
        s_angHintMiss     = 0;
        s_lastAngScanMs   = 0;
    }

    float* rawAngArr = nullptr;
    if (g_subObjOff != 0 && g_angVelSubOff != 0) {
        uintptr_t subPtr = *reinterpret_cast<const uintptr_t*>(vbytes + g_subObjOff);
        if (is_readable_ptr_range(subPtr, g_angVelSubOff + 0x20)) {
            read_angvel_tarray(reinterpret_cast<const uint8_t*>(subPtr), g_angVelSubOff, rawAngArr);
        }
    }

    if (rawAngArr && !g_angVelVerified && !g_subAngFound && speedKmh > 3.0f) {
        bool anyMismatch = false;
        for (int c = 0; c < 4; ++c) {
            float scsR = std::fabs(wheelAngRadS[c]);
            float memR = std::fabs(rawAngArr[cornerIdx[c]]);
            if (scsR > 1.5f && (!std::isfinite(memR) || std::fabs(memR - scsR) > scsR * 0.14f)) {
                anyMismatch = true;
                break;
            }
        }
        if (anyMismatch && ++s_angHintMiss >= 5) {
            // Default 0x150->0x168 matched an unrelated float[4]; clear hint so fallback scan runs
            g_subObjOff    = 0;
            g_angVelSubOff = 0;
            rawAngArr      = nullptr;
        }
    }

    // Fallback runtime scan across sub-objects (+0x100..0x280 -> +0x100..0x240) if static hints didn't hit
    if (!g_angVelVerified && !rawAngArr && s_angScanAttempts < 10 && wheelCount == 4 && speedKmh > 3.0f) {
        ULONGLONG nowScanMs = GetTickCount64();
        if (s_lastAngScanMs == 0 || (nowScanMs - s_lastAngScanMs) >= 1000ULL) {
            float minScsR = 9999.0f;
            for (int c = 0; c < 4; ++c) {
                float r = std::fabs(wheelAngRadS[c]);
                if (r < minScsR) minScsR = r;
            }
            if (minScsR > 1.5f) {
                ++s_angScanAttempts;
                s_lastAngScanMs = nowScanMs;
                float bestErr = 1e9f;
                size_t bestSub = 0, bestArr = 0;
                float matchedMem[4] = {};
                for (size_t sOff = 0x100; sOff <= 0x280; sOff += 0x08) {
                    uintptr_t subPtr = *reinterpret_cast<const uintptr_t*>(vbytes + sOff);
                    if (!is_readable_ptr_range(subPtr, 0x260)) continue;
                    const uint8_t* subBytes = reinterpret_cast<const uint8_t*>(subPtr);
                    for (size_t aOff = 0x100; aOff <= 0x240; aOff += 0x08) {
                        float* candArr = nullptr;
                        if (!read_angvel_tarray(subBytes, aOff, candArr)) continue;
                        bool allMatch = true;
                        float errSum = 0.0f;
                        for (int c = 0; c < 4; ++c) {
                            float scsR = std::fabs(wheelAngRadS[c]);
                            float memR = std::fabs(candArr[cornerIdx[c]]);
                            if (!std::isfinite(memR) || std::fabs(memR - scsR) > scsR * 0.14f) {
                                allMatch = false;
                                break;
                            }
                            errSum += std::fabs(memR - scsR);
                        }
                        if (allMatch && errSum < bestErr) {
                            bestErr = errSum;
                            bestSub = sOff;
                            bestArr = aOff;
                            rawAngArr = candArr;
                            for (int c = 0; c < 4; ++c) matchedMem[c] = candArr[cornerIdx[c]];
                        }
                    }
                }
                if (bestSub != 0) {
                    g_subObjOff    = bestSub;
                    g_angVelSubOff = bestArr;
                    char pb[224];
                    std::snprintf(pb, sizeof(pb),
                        "[DIFF_SCAN] Matched sub+0x%zX->+0x%zX mem=(%.2f,%.2f,%.2f,%.2f) scsRad=(%.2f,%.2f,%.2f,%.2f)",
                        g_subObjOff, g_angVelSubOff, matchedMem[0], matchedMem[1], matchedMem[2], matchedMem[3],
                        wheelAngRadS[0], wheelAngRadS[1], wheelAngRadS[2], wheelAngRadS[3]);
                    log_file_line(pb, true);
                } else if (s_angScanAttempts == 1 || s_angScanAttempts == 10) {
                    char pb[160];
                    std::snprintf(pb, sizeof(pb),
                        "[DIFF_SCAN] Attempt %d/10: no 4-wheel angVel in sub+0x100..0x280 (scsRad=%.2f,%.2f,%.2f,%.2f)",
                        s_angScanAttempts, wheelAngRadS[0], wheelAngRadS[1], wheelAngRadS[2], wheelAngRadS[3]);
                    log_file_line(pb, true);
                }
            }
        }
    }

    if (rawAngArr && !g_angVelVerified && speedKmh > 2.0f) {
        bool allOk = true;
        for (int c = 0; c < 4; ++c) {
            float scsR = std::fabs(wheelAngRadS[c]);
            float memR = std::fabs(rawAngArr[cornerIdx[c]]);
            if (scsR <= 1.2f || !std::isfinite(memR) || std::fabs(memR - scsR) > scsR * 0.14f) {
                allOk = false;
                break;
            }
        }
        if (allOk) {
            if (++g_angVelMatchStreak >= 3) {
                g_angVelVerified = true;
                g_angVelSign = (rawAngArr[cornerIdx[0]] * wheelAngRadS[0] < 0.0f) ? -1.0f : 1.0f;
                g_tel.dbg_angvel_hook_ok.store(true, std::memory_order_relaxed);
                if (!g_loggedAngVel.exchange(true, std::memory_order_relaxed)) {
                    char ab[144];
                    std::snprintf(ab, sizeof(ab),
                        "[DIFF] Verified internal wheel_ang_vel at sub+0x%zX->+0x%zX (rad/s, sign=%+.0f)",
                        g_subObjOff, g_angVelSubOff, g_angVelSign);
                    log_file_line(ab, true);
                }
            }
        } else {
            g_angVelMatchStreak = 0;
        }
    }

    bool woke = false;
    auto ensure_awake = [&]() {
        if (woke) return;
        auto getActState = reinterpret_cast<GetActStateFn>(vtable[0x070 / 8]);
        if (getActState && getActState(actor) == 2) {
            auto activate = reinterpret_cast<ActivateFn>(vtable[0x1B0 / 8]);
            if (activate) activate(actor, 0);
        }
        woke = true;
    };

    // -------------------------------------------------------------------------
    // 1. SLIPSTREAM, REAL AERO DRAG (Cd*v^2) & BODY-SILHOUETTE DOWNFORCE
    // -------------------------------------------------------------------------
    float targetSlip = 0.0f, slipDist = 0.0f;
    if (getSectorPos && speedKmh > 40.0f) {
        PrismSectorPos ownPos{};
        getSectorPos(actor, &ownPos);
        targetSlip = compute_slipstream_factor(vehicle, ownPos, fwdX, fwdZ, rightX, rightZ, slipDist);
    }
    static float s_slipSmooth = 0.0f;
    if (doResetState) s_slipSmooth = 0.0f;
    s_slipSmooth += (targetSlip - s_slipSmooth) * clamp_f(dt * 3.0f, 0.0f, 1.0f); // ~0.35s smooth entry/exit
    g_tel.dbg_slipstream_pct.store(s_slipSmooth, std::memory_order_relaxed);
    g_tel.dbg_slipstream_dist.store(slipDist, std::memory_order_relaxed);

    float appliedG = 0.0f;
    float dragG    = 0.0f;
    if (cfg.downforce_enabled && speedKmh >= 40.0f) {
        // Real aerodynamic drag above ~160-240+ km/h (0.5 * rho * Cd * A * v^2 / (m * g) scaled cleanly)
        // Mild baseline correction over ETS2 air_resistance; very noticeable at 220-340 km/h
        if (speedKmh > 135.0f) {
            float vOver = (speedMps - (135.0f / 3.6f));
            float dirtyAirCut = 1.0f - 0.28f * s_slipSmooth;
            dragG = clamp_f(cfg.aero_cd * 0.000185f * vOver * vOver * dirtyAirCut, 0.0f, 0.35f);
            if (dragG > 0.002f) {
                ensure_awake();
                float dN = mass * 9.81f * dragG;
                Vec3 df = { -fwdX * dN, 0.0f, -fwdZ * dN };
                applyCentralForce(actor, &df);
            }
        }

        // Body-driven realistic downforce (never arbitrary 2G arcade slider)
        if (speedKmh >= cfg.downforce_start_kmh) {
            float v0   = cfg.downforce_start_kmh / 3.6f;
            float vRef = (300.0f / 3.6f) - v0;
            float dv   = speedMps - v0;
            if (dv > 0.0f && vRef > 1.0f) {
                float ratio = dv / vRef;
                float bodyUpY = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
                float gFactor = clamp_f(cfg.downforce_g_at_300 * (ratio * ratio), 0.0f, cfg.downforce_max_g);
                if (bodyUpY < 0.35f) gFactor = 0.0f;
                else if (groundedWheels == 0) gFactor *= 0.18f;
                else if (groundedWheels < 4)  gFactor *= (0.72f + 0.28f * (static_cast<float>(groundedWheels) / 4.0f));

                // Dirty air in tight slipstream reduces front aero (-18..22%) -> slight push
                float effFrontPct = cfg.aero_front_pct * (1.0f - 0.20f * s_slipSmooth);
                gFactor *= (1.0f - 0.12f * s_slipSmooth);

                // Pure aerodynamic downforce strictly from speed & body silhouette (zero fake anti-bounce gravity)
                appliedG = gFactor;
                if (appliedG > 0.001f) {
                    ensure_awake();
                    float totalForce = mass * 9.81f * appliedG;
                    Vec3 force = { 0.0f, -totalForce, 0.0f };
                    applyCentralForce(actor, &force);

                    float rearBias = (50.0f - effFrontPct) / 50.0f;
                    if (std::fabs(rearBias) > 0.01f && groundedWheels >= 2) {
                        float pitchNm = (mass * 9.81f * gFactor) * rearBias * 1.15f;
                        Vec3 pitchT = { pitchNm * rightX, 0.0f, pitchNm * rightZ };
                        applyTorque(actor, &pitchT);
                    }
                    // Crest nose-lift control when launching off a hill crest at high speed
                    if (speedKmh > 95.0f && groundedWheels < 4 && linVel.y > 0.25f) {
                        Vec3 avTmp = {0.0f, 0.0f, 0.0f};
                        getAngVel(actor, &avTmp);
                        float pRate = avTmp.x * rightX + avTmp.z * rightZ;
                        if (pRate > 0.12f) {
                            float crestStabNm = -mass * 9.81f * clamp_f((pRate - 0.12f) * 1.4f, 0.0f, 0.65f);
                            Vec3 crestT = { crestStabNm * rightX, 0.0f, crestStabNm * rightZ };
                            applyTorque(actor, &crestT);
                        }
                    }
                }
            }
        }
    }
    g_tel.dbg_downforce_g.store(appliedG, std::memory_order_relaxed);
    g_tel.dbg_drag_g.store(dragG, std::memory_order_relaxed);

    // -------------------------------------------------------------------------
    // 2. KINEMATICS, SURFACES (SDK substances), WEATHER & ALWAYS-ON THERMALS
    // -------------------------------------------------------------------------
    Vec3 angVel = {0.0f, 0.0f, 0.0f};
    getAngVel(actor, &angVel);
    float wy = std::isfinite(angVel.y) ? angVel.y : 0.0f;
    g_tel.dbg_yaw_rate.store(wy, std::memory_order_relaxed);

    float vLong = linVel.x * fwdX + linVel.z * fwdZ;
    float vLat  = linVel.x * rightX + linVel.z * rightZ;
    float slipDeg = 0.0f;
    if (speedMps > 3.0f && vLong > -1.0f) {
        float denom = (vLong > 2.0f) ? vLong : 2.0f;
        slipDeg = std::atan2(vLat, denom) * 57.29578f;
    }
    g_tel.dbg_slip_deg.store(slipDeg, std::memory_order_relaxed);

    float steerRaw = g_tel.steer.load(std::memory_order_relaxed);
    float steerAbs = std::fabs(steerRaw);
    float brake    = g_tel.brake.load(std::memory_order_relaxed);
    float throttle = g_tel.throttle.load(std::memory_order_relaxed);
    float clutch   = g_tel.clutch.load(std::memory_order_relaxed);
    bool  pBrake   = g_tel.parking_brake.load(std::memory_order_relaxed);
    float absSlip  = std::fabs(slipDeg);
    int32_t curGear = g_tel.gear.load(std::memory_order_relaxed);
    float   curRpm  = g_tel.rpm.load(std::memory_order_relaxed);
    float   rpmLim  = g_tel.car_rpm_limit.load(std::memory_order_relaxed);

    // Surfaces under each wheel & weather grip
    bool isRain   = (cfg.weather_mode == static_cast<int>(WeatherMode::Rain)) ||
                    (cfg.weather_mode == static_cast<int>(WeatherMode::Auto) && g_tel.wipers.load(std::memory_order_relaxed));
    bool isWinter = (cfg.weather_mode == static_cast<int>(WeatherMode::Winter));
    g_tel.dbg_weather_wet.store(isRain || isWinter, std::memory_order_relaxed);

    float weatherGripMult = isWinter ? 0.58f : (isRain ? 0.84f : 1.0f);
    // Hydroplaning on wide tires in heavy rain above 95 km/h
    float hydroDrop = 0.0f;
    if (isRain && speedKmh > 95.0f) {
        float widthEx = clamp_f((cfg.tire_width_mm - 205.0f) / 120.0f, 0.0f, 1.0f);
        hydroDrop = clamp_f(((speedKmh - 95.0f) / 110.0f) * (0.08f + 0.16f * widthEx), 0.0f, 0.28f);
        weatherGripMult *= (1.0f - hydroDrop);
    }

    float surfGrip[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    SurfaceKind surfKindArr[4] = { SurfaceKind::Asphalt, SurfaceKind::Asphalt, SurfaceKind::Asphalt, SurfaceKind::Asphalt };
    if (cfg.mod_surfaces) {
        for (int c = 0; c < 4; ++c) {
            uint32_t subIdx = g_tel.wheel_substance[cornerIdx[c]].load(std::memory_order_relaxed);
            SurfaceKind sk = (subIdx < 128)
                ? static_cast<SurfaceKind>(g_tel.substance_kind[subIdx].load(std::memory_order_relaxed))
                : SurfaceKind::Asphalt;
            surfKindArr[c] = sk;
            float sg = 1.0f;
            switch (sk) {
                case SurfaceKind::Cobble: sg = 0.92f; break;
                case SurfaceKind::Gravel: sg = 0.72f; break;
                case SurfaceKind::Dirt:   sg = 0.64f; break;
                case SurfaceKind::Grass:  sg = 0.52f; break;
                default:                  sg = 1.00f; break;
            }
            surfGrip[c] = sg * weatherGripMult;
            g_tel.dbg_surface_grip[c].store(surfGrip[c], std::memory_order_relaxed);
        }
    }
    float ffb_fSurfAvg = 0.5f * (surfGrip[0] + surfGrip[1]);
    float ffb_surfAsym = surfGrip[0] - surfGrip[1]; // strictly front axle left-right grip asymmetry for tie-rod pull
    SurfaceKind ffb_frontSurfKind = (surfKindArr[0] != SurfaceKind::Asphalt) ? surfKindArr[0] : surfKindArr[1];

    // Tire & Brake thermals (ALWAYS ON in v3.0)
    static float s_prevBrkWorkG[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (doResetState) { for (int i = 0; i < 4; ++i) s_prevBrkWorkG[i] = 0.0f; }
    {
        float tireHeatMult = 1.0f, tireCoolMult = 1.0f;
        switch (cfg.tire_type) {
            case 0: tireHeatMult = 1.55f; tireCoolMult = 0.85f; break;
            case 1: tireHeatMult = 1.20f; tireCoolMult = 0.95f; break;
            case 2: tireHeatMult = 0.82f; tireCoolMult = 1.15f; break;
            case 3: tireHeatMult = 0.95f; tireCoolMult = 1.08f; break;
        }
        float speedRatio = clamp_f(speedKmh / 200.0f, 0.0f, 1.8f);
        float baseHeat   = (0.52f * speedRatio + 0.30f * absSlip * (0.4f + speedRatio) + 2.3f * steerAbs * speedRatio) * tireHeatMult;
        float frontLoad  = 1.0f + brake * 0.85f;
        float rearLoad   = 1.0f + throttle * 0.65f;
        float leftLoad   = (steerRaw < 0.0f) ? (1.0f + steerAbs * 0.95f) : (1.0f - steerAbs * 0.30f);
        float rightLoad  = (steerRaw > 0.0f) ? (1.0f + steerAbs * 0.95f) : (1.0f - steerAbs * 0.30f);
        float wheelLoads[4] = { frontLoad * leftLoad, frontLoad * rightLoad, rearLoad * leftLoad, rearLoad * rightLoad };
        float wetCool = isRain ? 1.45f : (isWinter ? 1.65f : 1.0f);

        for (int i = 0; i < 4; ++i) {
            float extraSpin = 0.0f;
            if (speedKmh > 1.0f && wheelGroundF[i] > 0.5f) {
                float dv = std::fabs(wheelLinMps[i] - vLong);
                if (dv > 2.0f) extraSpin = clamp_f(dv, 0.0f, 22.0f) * 0.24f * tireHeatMult;
            }
            float cool = (s_tireTemp[i] - ambTemp) * (0.014f + 0.012f * speedRatio) * tireCoolMult * wetCool;
            s_tireTemp[i] = clamp_f(s_tireTemp[i] + ((baseHeat * wheelLoads[i] + extraSpin) - cool) * dt, 10.0f, 140.0f);
            g_tel.dbg_tire_temp[i].store(s_tireTemp[i], std::memory_order_relaxed);
        }

        // Energy-driven rotor heating (P ~ F_brk * v ~ v^2 at high speed) using previous tick's realized per-wheel brake G
        float brakeCoolMult = (cfg.brake_type == 1) ? 1.18f : (cfg.brake_type == 2 ? 1.16f : (cfg.brake_type == 3 ? 1.24f : 1.0f));
        float fBias = cfg.brake_bias_pct / 50.0f;
        float rBias = (100.0f - cfg.brake_bias_pct) / 50.0f;
        float brakeBias[4] = { fBias, fBias, rBias, rBias };
        for (int i = 0; i < 4; ++i) {
            float heatIn = 0.0f;
            if (brake > 0.03f && speedKmh > 1.0f) {
                float realizedG = (s_prevBrkWorkG[i] > 0.001f)
                                ? s_prevBrkWorkG[i]
                                : (brake * (cfg.brake_force_pct * 0.01f) * 0.45f * brakeBias[i]);
                heatIn = realizedG * speedKmh * (0.85f + 0.65f * (speedKmh / 160.0f));
            }
            float radEx   = (s_brakeTemp[i] > 320.0f) ? ((s_brakeTemp[i] - 320.0f) / 380.0f) : 0.0f;
            float airCool = ((s_brakeTemp[i] - ambTemp) * (0.010f + 0.036f * speedRatio) + (radEx * radEx) * 14.0f) * brakeCoolMult;
            s_brakeTemp[i] = clamp_f(s_brakeTemp[i] + (heatIn - airCool) * dt, 10.0f, 950.0f);
            g_tel.dbg_brake_temp[i].store(s_brakeTemp[i], std::memory_order_relaxed);
        }
    }

    // -------------------------------------------------------------------------
    // 3. DUAL-LOOP ESP + HONEST BRAKES (Fade + ABS 1..10 + Always-On Brake Dive)
    // -------------------------------------------------------------------------
    bool espActive = false, absActive = false;
    float appliedDecel = 0.0f;
    bool overBrakingCorner = (speedKmh >= 20.0f && brake > 0.72f && steerAbs > 0.05f);

    if (cfg.assist_enabled && speedKmh >= cfg.assist_start_kmh && groundedWheels >= 2 && speedMps > 5.0f && vLong > -1.0f) {
        float lvlNorm   = (cfg.esp_level > 0) ? clamp_f(static_cast<float>(cfg.esp_level - 1) / 9.0f, 0.0f, 1.0f) : 0.0f;
        float gainMult  = (throttle > 0.35f && brake < 0.10f) ? cfg.tc_throttle_boost : 1.0f;
        float approxIyy = mass * 2.2f;
        float totalTorqueY = 0.0f;

        float csEspBlend = (cfg.esp_level <= 3 && throttle > 0.25f && (steerRaw * vLat) < -0.04f)
                         ? clamp_f((-(steerRaw * vLat) - 0.04f) / 0.25f, 0.0f, 1.0f) : 0.0f;

        if (cfg.esp_strength > 0.001f) {
            float absWy      = std::fabs(wy);
            float gLatSteady = std::fabs(s_gLatSmooth / 3.80f) * 9.81f;
            float wySteady   = (vLong > 5.0f) ? (gLatSteady / vLong) : 0.0f;
            float speedScale = (cfg.speed_steer_damp > 0.001f && speedKmh > 140.0f)
                             ? (1.0f / (1.0f + 0.35f * cfg.speed_steer_damp * ((speedKmh - 140.0f) / 140.0f))) : 1.0f;
            float wySlack    = 0.05f + (1.0f - lvlNorm) * 0.19f;
            float steerSlack = steerAbs * (0.42f + (1.0f - lvlNorm) * 0.38f);
            float allowWy    = (wySteady + wySlack + steerSlack + csEspBlend * 0.35f) * speedScale;
            if (absWy > allowWy) {
                float excessWy = absWy - allowWy;
                float softRamp = clamp_f(excessWy / 0.16f, 0.0f, 1.0f);
                float maxStop  = (absWy / dt) * 0.80f;
                float decel    = clamp_f(cfg.esp_strength * gainMult * excessWy * 2.10f * softRamp * (1.0f - 0.55f * csEspBlend),
                                         0.0f, std::fminf(cfg.max_yaw_decel, maxStop));
                totalTorqueY  += -(wy > 0.0f ? 1.0f : -1.0f) * (approxIyy * decel);
            }
        }
        if (cfg.slip_esp_strength > 0.001f && !cfg.drift_mode) {
            float allowSlip = cfg.esp_allow_slip_deg + steerAbs * 1.10f + csEspBlend * 7.5f;
            if (absSlip > allowSlip) {
                float excessDeg = absSlip - allowSlip;
                float softDeg   = clamp_f(excessDeg / 1.4f, 0.0f, 1.0f);
                float crossY    = fwdZ * linVel.x - fwdX * linVel.z;
                float slipDecel = cfg.slip_esp_strength * gainMult * (excessDeg * 0.19f) * softDeg;
                if (overBrakingCorner && cfg.esp_allow_slip_deg >= 6.0f) slipDecel *= 0.30f;
                slipDecel = clamp_f(slipDecel, 0.0f, cfg.max_yaw_decel);
                totalTorqueY += (crossY > 0.0f ? 1.0f : -1.0f) * (approxIyy * slipDecel);
            }
        }
        totalTorqueY = clamp_f(totalTorqueY, -approxIyy * cfg.max_yaw_decel, approxIyy * cfg.max_yaw_decel);

        static float s_espDragTimer = 0.0f, s_espDragPeak = 0.0f;
        if (doResetState) { s_espDragTimer = 0.0f; s_espDragPeak = 0.0f; }
        if (s_espDragTimer > 0.0f) s_espDragTimer -= dt;

        if (std::fabs(totalTorqueY) > 1e-4f) {
            Vec3 torque = { 0.0f, totalTorqueY, 0.0f };
            ensure_awake();
            applyTorque(actor, &torque);
            appliedDecel = std::fabs(totalTorqueY) / approxIyy;
            float espRatio = clamp_f(appliedDecel / (cfg.max_yaw_decel > 0.01f ? cfg.max_yaw_decel : 1.0f), 0.0f, 1.0f);
            espActive = (espRatio > 0.06f);
            if (espRatio > 0.14f && csEspBlend < 0.5f) {
                s_espDragTimer = 0.32f;
                if (espRatio > s_espDragPeak) s_espDragPeak = espRatio;
            }
        }
        if (s_espDragTimer > 0.0f && cfg.esp_brake_drag > 0.001f && !cfg.drift_mode) {
            float dragG_esp = cfg.esp_brake_drag * (0.45f + 0.55f * s_espDragPeak) * (1.0f - 0.75f * csEspBlend);
            if (cfg.esp_allow_slip_deg <= 4.5f && throttle > 0.35f) dragG_esp += 0.18f * throttle;
            float dragN = mass * 9.81f * dragG_esp;
            Vec3 dragF = { -fwdX * dragN, 0.0f, -fwdZ * dragN };
            ensure_awake();
            applyCentralForce(actor, &dragF);
        } else {
            s_espDragPeak = 0.0f;
        }
    }

    // -------------------------------------------------------------------------
    // 3b. PURE PER-WHEEL ROTATIONAL BRAKE + LONGITUDINAL SLIP + ABS/LOCKUP SOLVER
    // -------------------------------------------------------------------------
    float frontLockAmp   = 0.0f;
    float rearLockAmp    = 0.0f;
    float fBrkLongDemand = 0.0f;
    float rBrkLongDemand = 0.0f;
    float totalBrkG_out  = 0.0f;
    static float s_wheelLin[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (doResetState) {
        for (int c = 0; c < 4; ++c) s_wheelLin[c] = std::fabs(vLong);
    }

    bool  brakeOverrideNow = g_brakeOverrideActive.load(std::memory_order_relaxed);
    float nativeBrkFrac   = g_nativeBrakeFrac.load(std::memory_order_relaxed);
    float pluginBrkFrac   = brakeOverrideNow ? clamp_f(1.0f - nativeBrkFrac, 0.0f, 1.0f) : 0.0f;

    float dbgReqG = 0.0f, dbgMaxTG = 0.0f, dbgKappa0 = 0.0f;
    float vAbs = std::fabs(vLong);
    float realizedBrkCorner[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (groundedWheels >= 1 && speedKmh >= 0.7f && brake > 0.02f && pluginBrkFrac > 0.01f) {
        float gLatEst    = clamp_f(s_gLatSmooth / 3.80f, -1.5f, 1.5f);
        float gLongEst   = clamp_f(s_gLongSmooth / 3.80f, -1.2f, 1.5f);
        float staticF    = cfg.weight_front_pct * 0.01f;
        float aeroShiftB = ((cfg.aero_front_pct * 0.01f) - 0.50f) * clamp_f(appliedG * 0.45f, 0.0f, 0.12f);
        float dynShiftB  = cfg.weight_transfer * 0.18f * gLongEst;
        float fFracBrk   = clamp_f(staticF + aeroShiftB + dynShiftB, 0.24f, 0.78f);
        float rFracBrk   = 1.0f - fFracBrk;
        float latTransfer = 0.22f * clamp_f(gLatEst, -1.2f, 1.2f); // + = right corners? gLat > 0 (left turn) -> shifts weight right (+1 on R)

        float fOptLow = (cfg.tire_type == 0) ? 80.0f : (cfg.tire_type == 1 ? 70.0f : (cfg.tire_type == 2 ? 50.0f : 45.0f));
        float fOptHigh = (cfg.tire_type == 0) ? 105.0f : (cfg.tire_type == 1 ? 100.0f : (cfg.tire_type == 2 ? 95.0f : 90.0f));
        float fadeStart = (cfg.brake_type == 1) ? 560.0f : (cfg.brake_type == 2 ? 700.0f : (cfg.brake_type == 3 ? 850.0f : 430.0f));
        float fadeSpan  = (cfg.brake_type == 1) ? 190.0f : (cfg.brake_type == 2 ? 170.0f : (cfg.brake_type == 3 ? 150.0f : 180.0f));

        float absLvlNorm  = (cfg.abs_level > 0) ? clamp_f(static_cast<float>(cfg.abs_level - 1) / 9.0f, 0.0f, 1.0f) : 0.0f;
        float kappaTarget = 0.18f - 0.08f * absLvlNorm; // 0.18 loose (lvl 1) -> 0.10 crisp (lvl 10)
        float fxG[4]      = { 0.0f, 0.0f, 0.0f, 0.0f };
        float kappaArr[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        float brkForceMul = cfg.brake_force_pct * 0.01f;

        for (int c = 0; c < 4; ++c) {
            bool isFrontC = (c < 2);
            bool isRightC = (c == 1 || c == 3);
            float axleFrac = isFrontC ? fFracBrk : rFracBrk;
            float sideScale = clamp_f(1.0f + (isRightC ? latTransfer : -latTransfer), 0.55f, 1.45f);
            float cornerLoadNorm = 0.5f * axleFrac * sideScale; // sum across 4 wheels ~= 1.0

            float tC = s_tireTemp[c];
            float tMult = 1.0f;
            if (tC < fOptLow)       tMult = 1.0f - clamp_f((fOptLow - tC) / 35.0f, 0.0f, 1.0f) * (cfg.tire_type == 0 ? 0.18f : 0.10f);
            else if (tC > fOptHigh) tMult = 1.0f - clamp_f((tC - fOptHigh) / 25.0f, 0.0f, 1.0f) * (cfg.tire_type == 0 ? 0.22f : 0.12f);

            float fadeNorm  = (s_brakeTemp[c] > fadeStart) ? clamp_f((s_brakeTemp[c] - fadeStart) / fadeSpan, 0.0f, 1.0f) : 0.0f;
            float fadeScale = 1.0f - 0.70f * fadeNorm;
            float coldScale = 1.0f;
            if (cfg.brake_type == 3 && s_brakeTemp[c] < 130.0f) {
                coldScale = 1.0f - 0.25f * clamp_f((130.0f - s_brakeTemp[c]) / 90.0f, 0.0f, 1.0f);
            }

            float caliperMul = (cfg.brake_type == 0) ? 1.72f : ((cfg.brake_type == 1) ? 1.85f : ((cfg.brake_type == 2) ? 1.96f : 2.08f));
            float axleBias   = isFrontC ? (cfg.brake_bias_pct * 0.01f) : ((100.0f - cfg.brake_bias_pct) * 0.01f);
            float reqG_c     = brake * brkForceMul * caliperMul * (axleBias * 0.5f) * fadeScale * coldScale;
            float maxTireG_c = wheelGroundF[c] * cornerLoadNorm * (cfg.tire_grip * surfGrip[c] * tMult) * (1.0f + appliedG) * 1.04f;
            if (c == 0) { dbgReqG = reqG_c; dbgMaxTG = maxTireG_c; }

            if (s_wheelLin[c] > vAbs) s_wheelLin[c] = vAbs;
            if (cfg.abs_level > 0) {
                if (reqG_c > maxTireG_c * 0.96f && maxTireG_c > 0.02f && speedKmh > 1.0f) {
                    absActive = true;
                    float targetW = vAbs * (1.0f - kappaTarget);
                    s_wheelLin[c] += (targetW - s_wheelLin[c]) * clamp_f(dt * 32.0f, 0.0f, 1.0f);
                    reqG_c = maxTireG_c * (0.94f + 0.05f * absLvlNorm);
                } else {
                    float targetW = vAbs * (1.0f - 0.07f * (maxTireG_c > 0.02f ? clamp_f(reqG_c / maxTireG_c, 0.0f, 1.0f) : 0.0f));
                    s_wheelLin[c] += (targetW - s_wheelLin[c]) * clamp_f(dt * 28.0f, 0.0f, 1.0f);
                }
            } else {
                // ABS OFF: excess caliper torque locks the wheel physically toward 0!
                if (reqG_c > maxTireG_c && wheelGroundF[c] > 0.5f) {
                    s_wheelLin[c] -= (reqG_c - maxTireG_c) * 9.81f * 3.8f * dt;
                    if (s_wheelLin[c] < 0.0f) s_wheelLin[c] = 0.0f;
                } else {
                    float targetW = vAbs * (1.0f - 0.07f * (maxTireG_c > 0.02f ? clamp_f(reqG_c / maxTireG_c, 0.0f, 1.0f) : 0.0f));
                    s_wheelLin[c] += (targetW - s_wheelLin[c]) * clamp_f(dt * 28.0f, 0.0f, 1.0f);
                }
            }

            float kappa_c = (vAbs > 0.5f) ? clamp_f(1.0f - (s_wheelLin[c] / std::fmaxf(vAbs, 1.5f)), 0.0f, 1.0f) : 0.0f;
            kappaArr[c] = kappa_c;
            float slideDrop = (kappa_c > 0.22f) ? (1.0f - 0.28f * clamp_f((kappa_c - 0.22f) / 0.65f, 0.0f, 1.0f)) : 1.0f;
            if (c == 0) dbgKappa0 = kappa_c;
            fxG[c] = std::fminf(reqG_c, maxTireG_c * slideDrop);
            realizedBrkCorner[c] = fxG[c] * pluginBrkFrac;

            if (g_angVelVerified && rawAngArr && wheelGroundF[c] > 0.5f) {
                float radC = clamp_f(g_tel.wheel_radius[cornerIdx[c]].load(std::memory_order_relaxed), 0.24f, 0.50f);
                rawAngArr[cornerIdx[c]] = (vLong >= 0.0f ? 1.0f : -1.0f) * g_angVelSign * (s_wheelLin[c] / radC);
            }
        }

        totalBrkG_out = (fxG[0] + fxG[1] + fxG[2] + fxG[3]) * pluginBrkFrac;
        if (vAbs < 0.8f && dt > 0.001f) {
            float maxStopG = (vAbs / (9.81f * dt)) * 0.85f;
            if (totalBrkG_out > maxStopG) totalBrkG_out = maxStopG;
        }
        if (totalBrkG_out > 0.002f) {
            float brkDir = (vLong >= 0.0f) ? -1.0f : 1.0f;
            float brakeN = mass * 9.81f * totalBrkG_out;
            Vec3 brakeF = { fwdX * brakeN * brkDir, 0.0f, fwdZ * brakeN * brkDir };
            ensure_awake();
            applyCentralForce(actor, &brakeF);

            // Real physical split-mu yaw pull when left vs right braking traction differs (e.g. half car on gravel/ice!)
            float leftBrkG  = (fxG[0] + fxG[2]) * pluginBrkFrac;
            float rightBrkG = (fxG[1] + fxG[3]) * pluginBrkFrac;
            float splitDiff = leftBrkG - rightBrkG;
            if (std::fabs(splitDiff) > 0.015f) {
                float trackW = clamp_f(g_tel.car_track_width.load(std::memory_order_relaxed), 1.3f, 2.2f);
                float pullSign = (vLong >= 0.0f) ? 1.0f : -1.0f; // +leftBrkG pulls nose LEFT (+Y) forward
                Vec3 splitT = { 0.0f, mass * 2.2f * pullSign * splitDiff * trackW * 0.90f, 0.0f };
                applyTorque(actor, &splitT);
            }

            // Honest brake dive proportional strictly to REALIZED braking deceleration!
            float diveDir = (vLong >= 0.0f) ? -1.0f : 1.0f;
            float diveG   = clamp_f(totalBrkG_out * cfg.brake_dive * 0.95f, 0.0f, 0.45f);
            if (diveG > 0.005f) {
                float diveNm = (mass * 9.81f * diveG) * 1.25f;
                Vec3 diveT = { diveDir * diveNm * rightX, 0.0f, diveDir * diveNm * rightZ };
                applyTorque(actor, &diveT);
            }
        }

        frontLockAmp = clamp_f((0.5f * (kappaArr[0] + kappaArr[1]) - 0.24f) / 0.55f, 0.0f, 1.0f);
        rearLockAmp  = clamp_f((0.5f * (kappaArr[2] + kappaArr[3]) - 0.24f) / 0.55f, 0.0f, 1.0f);
        float avgMaxF = std::fmaxf(0.15f, 0.5f * (wheelGroundF[0] + wheelGroundF[1]) * fFracBrk * cfg.tire_grip);
        float avgMaxR = std::fmaxf(0.15f, 0.5f * (wheelGroundF[2] + wheelGroundF[3]) * rFracBrk * cfg.tire_grip);
        fBrkLongDemand = clamp_f((fxG[0] + fxG[1]) / avgMaxF, 0.0f, 1.0f) + frontLockAmp * 0.45f;
        rBrkLongDemand = clamp_f((fxG[2] + fxG[3]) / avgMaxR, 0.0f, 1.0f) + rearLockAmp * 0.45f;
    } else {
        for (int c = 0; c < 4; ++c) s_wheelLin[c] = vAbs;
        if (brake > 0.10f && groundedWheels >= 2) {
            float brkNorm = (brake - 0.10f) / 0.90f * (cfg.brake_force_pct * 0.01f);
            fBrkLongDemand = brkNorm * (cfg.brake_bias_pct * 0.01f);
            rBrkLongDemand = brkNorm * ((100.0f - cfg.brake_bias_pct) * 0.01f);
        }
    }
    for (int c = 0; c < 4; ++c) s_prevBrkWorkG[c] = realizedBrkCorner[c];

    g_tel.dbg_esp_active.store(espActive, std::memory_order_relaxed);
    g_tel.dbg_abs_active.store(absActive, std::memory_order_relaxed);
    g_tel.dbg_esp_decel.store(appliedDecel, std::memory_order_relaxed);

    // -------------------------------------------------------------------------
    // 4. SPLIT AXLES + DIFFERENTIAL (0x5F0) + SURFACES + SHIFT-LOCK + HANDBRAKE
    // -------------------------------------------------------------------------
    int detDrv = g_tel.detected_drive.load(std::memory_order_relaxed);
    DriveType activeDrive = (cfg.drive_override != 0)
        ? static_cast<DriveType>(cfg.drive_override)
        : (detDrv != 0 ? static_cast<DriveType>(detDrv) : DriveType::RWD);
    g_tel.dbg_active_drive.store(static_cast<int>(activeDrive), std::memory_order_relaxed);

    float reportGrip    = 1.0f;
    float repFrontSlip  = 0.0f, repRearSlip = 0.0f;
    float repFrontLoad  = cfg.weight_front_pct;
    float fFrontG_out   = 0.0f;
    float fLatAvail_out = 1.0f;
    float ffb_frontFrac = clamp_f(cfg.weight_front_pct * 0.01f, 0.30f, 0.70f);
    float ffb_fSpinBonus = 0.0f;
    float ffb_deltaRad   = 0.0f;
    int   kammState     = 0;

    static float s_steerSmooth = 0.0f;
    if (doResetState) s_steerSmooth = 0.0f;
    s_steerSmooth += (steerRaw - s_steerSmooth) * clamp_f(dt * 8.0f, 0.0f, 1.0f);

    // Compute front wheel steer angle UNCONDITIONALLY at ALL speeds (>= 0 km/h) so low-speed launch never sees deltaRad=0!
    {
        float flRotAll = g_tel.wheel_steer_rot[cornerIdx[0]].load(std::memory_order_relaxed);
        float frRotAll = g_tel.wheel_steer_rot[cornerIdx[1]].load(std::memory_order_relaxed);
        float wheelDeltaAll = 0.5f * (flRotAll + frRotAll) * 6.2831853f;
        ffb_deltaRad = (g_tel.has_wheel_cfg.load(std::memory_order_relaxed))
                     ? clamp_f(wheelDeltaAll, -0.65f, 0.65f)
                     : (s_steerSmooth * (0.38f / (1.0f + speedMps * 0.045f)));
    }

    // Shift-Lock state tracking (blocked on automatic/arcade; supports multi-tick H-gate shifts through Neutral)
    ControlShifterType cst = static_cast<ControlShifterType>(g_tel.control_shifter.load(std::memory_order_relaxed));
    bool isManualShifter = (cst == ControlShifterType::Manual || cst == ControlShifterType::HShifter);
    static int32_t s_slPrevNonZeroGear = 0;
    static float   s_slArmTimer = 0.0f;
    static float   s_slTimer    = 0.0f;
    static float   s_slPeakMult = 1.0f;
    if (doResetState) { s_slPrevNonZeroGear = (curGear > 0 ? curGear : 0); s_slArmTimer = 0.0f; s_slTimer = 0.0f; s_slPeakMult = 1.0f; }
    if (s_slArmTimer > 0.0f) s_slArmTimer -= dt;
    if (s_slTimer    > 0.0f) s_slTimer    -= dt;
    bool allowShiftLock = isManualShifter && (cfg.shifter_mode == static_cast<int>(ShifterMode::ShiftLock) ||
                                              cfg.shifter_mode == static_cast<int>(ShifterMode::Normal));
    if (allowShiftLock && curGear > 0 && s_slPrevNonZeroGear > 0 && curGear < s_slPrevNonZeroGear) {
        s_slArmTimer = 0.90f; // arm window while clutch engages
    }
    if (allowShiftLock && s_slArmTimer > 0.0f && curGear > 0 && clutch < 0.55f && throttle < 0.22f && speedKmh > 25.0f) {
        bool isStrictSL = (cfg.shifter_mode == static_cast<int>(ShifterMode::ShiftLock));
        float rpmThresh = (rpmLim > 2500.0f ? rpmLim : 6800.0f) * (isStrictSL ? 0.52f : 0.72f);
        if (curRpm > rpmThresh) {
            s_slTimer    = isStrictSL ? 0.54f : 0.36f;
            s_slPeakMult = isStrictSL ? 1.00f : 0.45f;
            s_slArmTimer = 0.0f;
        }
    }
    if (curGear != 0) s_slPrevNonZeroGear = (curGear > 0) ? curGear : 0;
    bool shiftLockAct = (s_slTimer > 0.02f);
    g_tel.dbg_shiftlock_active.store(shiftLockAct, std::memory_order_relaxed);

    // Track hydro-handbrake activation strictly when Drift Mode & Hydro Handbrake is enabled (active >= 1 km/h)
    bool hbActive = cfg.drift_mode && pBrake && speedKmh > 1.0f && groundedWheels >= 2;
    g_tel.dbg_handbrake_active.store(hbActive, std::memory_order_relaxed);

    g_tel.active_seq_down_btn.store(cfg.seq_down_joy_btn, std::memory_order_relaxed);
    g_tel.active_seq_down_dik.store(cfg.seq_down_dik, std::memory_order_relaxed);
    static float s_tcCapSmooth = 1.0f;
    if (doResetState) s_tcCapSmooth = 1.0f;

    float diffBiasNm = 0.0f;

    // Engage full 4-wheel tire, Kamm-circle & diff solver right from 1.0 km/h (with low-speed launch boost under throttle)
    if (groundedWheels >= 2 && speedKmh >= 1.0f && speedMps >= 0.27f && vLong >= 0.0f) {
        float lowSpdRamp = clamp_f((speedKmh - 1.0f) / 3.5f, 0.0f, 1.0f);
        float thrPre     = (throttle > 0.06f && brake < 0.15f && curGear > 0 && clutch < 0.55f) ? throttle : 0.0f;
        float driveSpdRamp = std::fmaxf(lowSpdRamp, clamp_f((speedKmh - 0.8f) / 1.5f, 0.0f, 1.0f) * clamp_f(thrPre * 1.6f, 0.0f, 1.0f));

        // Tire geometry & width grip modifiers (staggered rear support!)
        float wFrontMult = clamp_f(1.0f + (cfg.tire_width_mm - 245.0f) * 0.0009f, 0.90f, 1.12f);
        float rearWidthMm = cfg.tire_width_mm + cfg.staggered_rear_mm;
        float wRearMult  = clamp_f(1.0f + (rearWidthMm - 245.0f) * 0.0009f, 0.90f, 1.18f);
        float radiusGrip = clamp_f(1.0f + (0.33f - cfg.wheel_radius_m) * 0.40f, 0.93f, 1.07f);

        float gLongPhys = clamp_f(s_gLongSmooth / 3.80f, -1.2f, 1.5f);
        float staticF   = cfg.weight_front_pct * 0.01f;
        float aeroShift = ((cfg.aero_front_pct * 0.01f) - 0.50f) * clamp_f(appliedG * 0.45f, 0.0f, 0.12f);
        float dynShift  = cfg.weight_transfer * 0.18f * gLongPhys;
        float frontFrac = clamp_f(staticF + aeroShift + dynShift, 0.24f, 0.76f);
        float rearFrac  = 1.0f - frontFrac;
        repFrontLoad    = frontFrac * 100.0f;
        ffb_frontFrac   = frontFrac;

        float wb = clamp_f(g_tel.car_wheelbase.load(std::memory_order_relaxed), 2.0f, 4.2f);
        float a = 0.5f * wb, b = 0.5f * wb;

        float deltaRad   = ffb_deltaRad;

        float denom     = (vLong > 2.0f) ? vLong : 2.0f; // clamps tiny vLong so 1-4 km/h never diverges
        float vLatFront = vLat - wy * a;
        float vLatRear  = vLat + wy * b;
        repFrontSlip    = clamp_f(std::atan2(vLatFront, denom) + deltaRad, -0.78f, 0.78f) * 57.29578f;
        repRearSlip     = clamp_f(std::atan2(vLatRear,  denom),            -0.78f, 0.78f) * 57.29578f;

        auto compute_corner_grip = [&](float absAxleSlip, float cornerTempC) -> float {
            float optLow = 60.0f, optHigh = 95.0f;
            if (cfg.tire_type == 0)      { optLow = 80.0f; optHigh = 105.0f; }
            else if (cfg.tire_type == 1) { optLow = 70.0f; optHigh = 100.0f; }
            else if (cfg.tire_type == 2) { optLow = 50.0f; optHigh = 95.0f;  }
            else                         { optLow = 45.0f; optHigh = 90.0f;  }

            float tempMult = 1.0f;
            if (cornerTempC < optLow) {
                float cold = clamp_f((optLow - cornerTempC) / 35.0f, 0.0f, 1.0f);
                tempMult = 1.0f - cold * (cfg.tire_type == 0 ? 0.16f : 0.08f);
            } else if (cornerTempC > optHigh) {
                float hot = clamp_f((cornerTempC - optHigh) / 25.0f, 0.0f, 1.0f);
                tempMult = 1.0f - hot * (cfg.tire_type == 0 ? 0.22f : 0.12f);
            }
            // Drift tires (type 3) hold wider slip plateau cleanly
            float edgeStart = (cfg.tire_type == 3) ? 5.0f : 3.5f;
            float slopeDrop = (cfg.tire_type == 3) ? 0.22f : 0.32f;
            float slipScale = 1.0f;
            if (absAxleSlip > edgeStart && absAxleSlip <= 12.0f) {
                slipScale = 1.0f - ((absAxleSlip - edgeStart) / (12.0f - edgeStart)) * slopeDrop;
            } else if (absAxleSlip > 12.0f) {
                slipScale = (1.0f - slopeDrop) - clamp_f((absAxleSlip - 12.0f) / 10.0f, 0.0f, 1.0f) * 0.24f;
            }
            return slipScale * tempMult;
        };

        // Asymmetric surface drag when one side clips gravel/grass shoulder!
        float leftSurf  = 0.5f * (surfGrip[0] + surfGrip[2]);
        float rightSurf = 0.5f * (surfGrip[1] + surfGrip[3]);
        float surfAsym  = leftSurf - rightSurf; // + = left has MORE grip (right is in dirt -> pull nose right = -Y yaw)
        if (std::fabs(surfAsym) > 0.05f) {
            float pullY = -surfAsym * mass * 2.2f * 0.55f * lowSpdRamp;
            Vec3 pt = { 0.0f, pullY, 0.0f };
            ensure_awake();
            applyTorque(actor, &pt);
        }

        float frontWhlAvg = 0.5f * (wheelLinMps[0] + wheelLinMps[1]);
        float rearWhlAvg  = 0.5f * (wheelLinMps[2] + wheelLinMps[3]);

        float fLongDemand = fBrkLongDemand;
        float rLongDemand = rBrkLongDemand;

        float fSpinBonus = clamp_f((frontWhlAvg - vLong - 0.8f) / 6.5f, 0.0f, 0.80f);
        float rSpinBonus = clamp_f((rearWhlAvg  - vLong - 0.8f) / 6.5f, 0.0f, 0.80f);
        ffb_fSpinBonus   = fSpinBonus;

        // Sequential Downshift Protection + Gear-Ratio Learning (feeds both downshift guard & physical torque leverage)
        static float   s_gearRatio[13] = {};
        static int32_t s_dsPrevGear    = 0;
        if (doResetState) {
            std::memset(s_gearRatio, 0, sizeof(s_gearRatio));
            s_dsPrevGear = curGear;
        }
        float driveWhlAvg = (activeDrive == DriveType::FWD) ? frontWhlAvg : rearWhlAvg;
        if (curGear >= 1 && curGear <= 12 && clutch < 0.08f && vLong > 1.5f && curRpm > 800.0f &&
            std::fabs(driveWhlAvg - vLong) < 1.2f)
        {
            float instRatio = curRpm / vLong;
            if (instRatio > 15.0f && instRatio < 1200.0f) {
                if (s_gearRatio[curGear] < 1.0f) s_gearRatio[curGear] = instRatio;
                else s_gearRatio[curGear] += (instRatio - s_gearRatio[curGear]) * clamp_f(dt * 4.0f, 0.0f, 0.25f);
            }
        }

        // Physical Engine Torque Curve & Learned Gear Ratio Leverage (ONLY on forward gears gear > 0!)
        float gearTorqueMult = 0.0f;
        if (curGear >= 1) {
            float fallbackG = 1.40f / std::pow(static_cast<float>(curGear), 0.48f);
            float learnedG  = (curGear <= 12 && s_gearRatio[curGear] > 1.0f && s_gearRatio[1] > 1.0f)
                            ? clamp_f((s_gearRatio[curGear] / s_gearRatio[1]) * 1.38f, 0.42f, 1.55f)
                            : fallbackG;
            float rpmFrac   = (rpmLim > 1000.0f && curRpm > 400.0f) ? clamp_f(curRpm / rpmLim, 0.12f, 1.0f) : 0.55f;
            float torqueCurve = 0.68f + 0.42f * std::sin(clamp_f((rpmFrac - 0.10f) / 0.88f, 0.0f, 1.0f) * 2.65f);
            gearTorqueMult  = learnedG * torqueCurve;
        }
        int effDownBtn = cfg.seq_down_joy_btn;
        int effDownDik = cfg.seq_down_dik;
        if (cst == ControlShifterType::Manual && curGear >= 1 && s_dsPrevGear > curGear &&
            effDownBtn == 0 && effDownDik == 0)
        {
            ULONGLONG nowDsMs = GetTickCount64();
            ULONGLONG jbMs  = g_tel.last_di_joy_btn_ms.load(std::memory_order_acquire);
            int       jbId  = g_tel.last_di_joy_btn.load(std::memory_order_relaxed);
            void*     jbDev = g_tel.last_di_joy_dev.load(std::memory_order_relaxed);
            ULONGLONG kbMs  = g_tel.last_di_kbd_ms.load(std::memory_order_acquire);
            int       kbId  = g_tel.last_di_kbd_ofs.load(std::memory_order_relaxed);
            ULONGLONG jbAge = (nowDsMs >= jbMs) ? (nowDsMs - jbMs) : 0ULL;
            ULONGLONG kbAge = (nowDsMs >= kbMs) ? (nowDsMs - kbMs) : 0ULL;
            bool jbValid = (jbId > 0 && jbMs > 0 && jbAge <= 320ULL);
            // Ignore common WASD driving keys during passive keyboard auto-learn (explicit UI Bind still accepts any key)
            bool kbIsWasd = (kbId == 0x11 || kbId == 0x1E || kbId == 0x1F || kbId == 0x20);
            bool kbValid = (kbId > 0 && kbMs > 0 && kbAge <= 320ULL && !kbIsWasd);
            if (jbValid && (!kbValid || jbMs >= kbMs)) {
                if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
                g_cfg.seq_down_joy_btn = jbId;
                if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
                g_tel.active_seq_down_btn.store(jbId, std::memory_order_relaxed);
                g_tel.active_seq_down_dev.store(jbDev, std::memory_order_relaxed);
                g_tel.config_dirty_async.store(true, std::memory_order_release);
            } else if (kbValid) {
                if (g_cfgCsInit) EnterCriticalSection(&g_cfgCs);
                g_cfg.seq_down_dik = kbId;
                if (g_cfgCsInit) LeaveCriticalSection(&g_cfgCs);
                g_tel.active_seq_down_dik.store(kbId, std::memory_order_relaxed);
                g_tel.config_dirty_async.store(true, std::memory_order_release);
            }
        }
        s_dsPrevGear = curGear;
        bool blockDownNow = false;
        if (cfg.downshift_protect && cst == ControlShifterType::Manual && curGear > 1 && speedKmh > 12.0f) {
            int nextG = curGear - 1;
            float predRpm = (nextG <= 12 && s_gearRatio[nextG] > 1.0f)
                          ? (vLong * s_gearRatio[nextG])
                          : ((curGear <= 12 && s_gearRatio[curGear] > 1.0f) ? (curRpm * 1.38f) : 0.0f);
            float maxSafe = (rpmLim > 2500.0f ? rpmLim : 6800.0f) * 0.96f;
            if (predRpm > maxSafe) blockDownNow = true;
        }
        g_tel.block_shift_down.store(blockDownNow, std::memory_order_relaxed);

        // Strict Honest TC engine throttle cut (reacts promptly on wheelspin or slip excess, never brick-walled at 47%)
        float targetTcCap = 1.0f;
        if (cfg.assist_enabled && cfg.esp_level > 0 && !cfg.drift_mode && curGear > 0 &&
            clutch < 0.70f && throttle > 0.08f && speedKmh > 1.0f)
        {
            float lvlNorm = clamp_f(static_cast<float>(cfg.esp_level - 1) / 9.0f, 0.0f, 1.0f);
            float drvSlip = (activeDrive == DriveType::FWD)
                          ? (frontWhlAvg - vLong)
                          : ((activeDrive == DriveType::RWD) ? (rearWhlAvg - vLong)
                                                             : std::fmaxf(frontWhlAvg - vLong, rearWhlAvg - vLong));
            float slipThresh  = 1.60f - lvlNorm * 1.25f; // 1.60m/s (lvl1) -> 0.90m/s (lvl6) -> 0.35m/s (lvl10)
            float angleThresh = cfg.esp_allow_slip_deg;
            float spinEx  = (drvSlip > slipThresh) ? clamp_f((drvSlip - slipThresh) / (1.5f - 0.8f * lvlNorm), 0.0f, 1.0f) : 0.0f;
            float slideEx = (absSlip > angleThresh && speedKmh > 5.0f) ? clamp_f((absSlip - angleThresh) / (3.8f - 1.8f * lvlNorm), 0.0f, 1.0f) : 0.0f;
            float tcDemand = clamp_f(std::fmaxf(spinEx, slideEx * (0.55f + 0.45f * lvlNorm)), 0.0f, 1.0f);
            if (tcDemand > 0.02f) {
                float floorCap = clamp_f(0.45f - lvlNorm * 0.40f, 0.05f, 0.45f);
                targetTcCap = clamp_f(1.0f - tcDemand * (1.0f - floorCap), floorCap, 1.0f);
            }
        }
        float tcRate = (targetTcCap < s_tcCapSmooth) ? clamp_f(dt * 36.0f, 0.0f, 1.0f) : clamp_f(dt * 7.5f, 0.0f, 1.0f);
        s_tcCapSmooth += (targetTcCap - s_tcCapSmooth) * tcRate;
        g_tcThrottleCap.store(s_tcCapSmooth, std::memory_order_relaxed);
        bool tcCutNow = (s_tcCapSmooth < 0.92f);
        g_tel.dbg_tc_cut_active.store(tcCutNow, std::memory_order_relaxed);
        if (tcCutNow) g_tel.dbg_esp_active.store(true, std::memory_order_relaxed);

        // Couple effective TC-limited throttle directly into tire Kamm-circle longitudinal demand!
        float effThrottle = (cfg.assist_enabled && cfg.esp_level > 0 && !cfg.drift_mode)
                          ? std::fminf(throttle, s_tcCapSmooth)
                          : throttle;
        float thrDrive = (effThrottle > 0.12f && brake < 0.10f && curGear > 0 && clutch < 0.40f)
                       ? clamp_f((effThrottle - 0.12f) / 0.88f, 0.0f, 1.0f) : 0.0f;
        if (thrDrive > 0.01f) {
            float eff = thrDrive * gearTorqueMult;
            if (activeDrive == DriveType::FWD)      fLongDemand += eff * 0.95f + fSpinBonus;
            else if (activeDrive == DriveType::RWD) rLongDemand += eff * 0.95f + rSpinBonus;
            else { fLongDemand += eff * 0.36f + fSpinBonus * 0.40f; rLongDemand += eff * 0.56f + rSpinBonus * 0.55f; }
        }

        // Hydro-handbrake & Shift-Lock longitudinal lock demand on rear/driven axle
        if (hbActive) rLongDemand += 0.95f * cfg.handbrake_strength;
        if (shiftLockAct) {
            float decay = clamp_f(s_slTimer / 0.54f, 0.0f, 1.0f) * s_slPeakMult;
            if (activeDrive == DriveType::FWD) fLongDemand += 0.72f * decay;
            else                               rLongDemand += 0.88f * decay;
        }

        float kamm = cfg.kamm_strength;
        float kSq  = kamm * kamm * 0.80f;
        float fLatAvail = std::sqrt(clamp_f(1.0f - clamp_f(fLongDemand * fLongDemand * kSq, 0.0f, 0.90f), 0.10f, 1.0f));
        float rLatAvail = std::sqrt(clamp_f(1.0f - clamp_f(rLongDemand * rLongDemand * kSq, 0.0f, 0.86f), 0.14f, 1.0f));
        if (frontLockAmp > 0.04f) fLatAvail *= (1.0f - 0.72f * frontLockAmp);
        if (rearLockAmp  > 0.04f) rLatAvail *= (1.0f - 0.65f * rearLockAmp);
        fLatAvail_out = fLatAvail;

        auto slip_response = [](float deg) -> float {
            float x = deg / 7.8f;
            return x / (1.0f + 0.50f * std::fabs(x));
        };

        // True 4-Corner Lateral Solver with Non-Linear Load Sensitivity (FL/FR/RL/RR)
        float loadBonus  = 1.0f + clamp_f(appliedG * 0.8f, 0.0f, 0.38f);
        float baseForceG = cfg.tire_grip * loadBonus * lowSpdRamp * 0.30f;

        // Centripetal lateral G shifts weight toward outside tires (+wy left turn -> +FR/+RR load; anti_roll stiffens transfer)
        float latAcG     = clamp_f((vLong * wy) / 9.81f, -1.6f, 1.6f);
        float rollWeight = clamp_f(0.24f + 0.16f * cfg.anti_roll, 0.14f, 0.48f);
        float latXfer    = clamp_f(latAcG * rollWeight, -0.65f, 0.65f);
        float lsCoeff    = (cfg.tire_type <= 1) ? 0.16f : 0.12f;

        static float s_relFrontSlipDeg = 0.0f;
        static float s_relRearSlipDeg  = 0.0f;
        if (doResetState) {
            s_relFrontSlipDeg = repFrontSlip;
            s_relRearSlipDeg  = repRearSlip;
        } else {
            // Physical tire carcass relaxation length (~0.22 m) eliminates sub-frame lateral stiffness aliasing
            float tauRel   = 0.22f / std::fmaxf(speedMps, 4.0f);
            float relAlpha = clamp_f(dt / (tauRel + dt), 0.0f, 1.0f);
            s_relFrontSlipDeg += (repFrontSlip - s_relFrontSlipDeg) * relAlpha;
            s_relRearSlipDeg  += (repRearSlip  - s_relRearSlipDeg)  * relAlpha;
        }

        float fyCornerG[4] = {};
        float gripCorner[4] = {};
        for (int c = 0; c < 4; ++c) {
            bool  isF = (c < 2);
            bool  isR = (c == 1 || c == 3);
            float axleBase = isF ? frontFrac : rearFrac;
            float fzCorner = (0.5f * axleBase) * (1.0f + (isR ? latXfer : -latXfer)) * wheelGroundF[c];
            float fzNorm   = clamp_f(fzCorner / 0.25f, 0.0f, 2.2f);
            float loadEff  = (fzNorm > 0.001f)
                           ? clamp_f(fzNorm * (1.0f - lsCoeff * (fzNorm - 1.0f)), 0.05f, 1.85f)
                           : 0.0f;
            float slipDegC = isF ? s_relFrontSlipDeg : s_relRearSlipDeg;
            float gMatC    = compute_corner_grip(std::fabs(slipDegC), s_tireTemp[c])
                           * surfGrip[c] * (isF ? wFrontMult : wRearMult) * radiusGrip;
            gripCorner[c]  = gMatC * (isF ? fLatAvail : rLatAvail);
            fyCornerG[c]   = -slip_response(slipDegC) * baseForceG * gripCorner[c]
                           * (loadEff * 0.5f) * (isF ? 0.46f : 0.54f);
        }

        float fFrontG = fyCornerG[0] + fyCornerG[1];
        float fRearG  = fyCornerG[2] + fyCornerG[3];
        fFrontG_out   = fFrontG;

        float netLatG = fFrontG + fRearG;
        float approxIyy = mass * 2.2f;
        float netYawAccel = (b * fRearG - a * fFrontG) * 9.81f * 0.85f;

        // Kamm-Circle Rear/Front Lateral Traction Deficit under Throttle (active >= 1 km/h under throttle!)
        if (thrDrive > 0.10f && brake < 0.15f) {
            if (activeDrive == DriveType::RWD || activeDrive == DriveType::AWD) {
                float rKammLoss = (1.0f - rLatAvail) * (0.28f + 0.52f * thrDrive) * gearTorqueMult
                                * (activeDrive == DriveType::RWD ? 1.0f : 0.42f) / std::fmaxf(cfg.tire_grip, 0.50f);
                float slideDirR = std::tanh(vLatRear / 1.8f);
                float dFyRear   = slideDirR * clamp_f(rKammLoss, 0.0f, 0.58f) * driveSpdRamp;
                netLatG        += dFyRear;
                netYawAccel    += (b * dFyRear) * 9.81f * 0.85f;
                if (std::fabs(dFyRear) > 0.08f) kammState = 5;
            }
            if (activeDrive == DriveType::FWD) {
                float fKammLoss = (1.0f - fLatAvail) * (0.26f + 0.48f * thrDrive) * gearTorqueMult / std::fmaxf(cfg.tire_grip, 0.50f);
                float slideDirF = std::tanh(repFrontSlip / 6.0f);
                float dFyFront  = slideDirF * clamp_f(fKammLoss, 0.0f, 0.52f) * driveSpdRamp;
                netLatG        += dFyFront;
                netYawAccel    += (-a * dFyFront) * 9.81f * 0.85f;
                if (std::fabs(dFyFront) > 0.08f) kammState = 4;
            }
        }

        // ---------------------------------------------------------------------
        // DIFFERENTIAL MODEL (Open / 1.5-2way LSD / Welded) + Real sub+0x150->+0x168 Wheel Equalizer
        // Works down to 1 km/h under throttle so standing-start diff lock & wheelspin behave authentically!
        // ---------------------------------------------------------------------
        DiffType dType = static_cast<DiffType>(cfg.diff_type);
        if (curGear > 0 && vLong > 0.27f && brake < 0.25f) {
            float lockFactor = 0.0f;
            if (dType == DiffType::LSD) {
                lockFactor = (cfg.lsd_lock_pct * 0.01f) * clamp_f(thrDrive + 0.25f, 0.0f, 1.0f);
            } else if (dType == DiffType::Welded) {
                if (speedKmh < 15.0f) {
                    // Parking unlock when coasting <15 km/h; locks up immediately as soon as you step on throttle!
                    lockFactor = 0.22f + 0.72f * clamp_f((thrDrive - 0.10f) / 0.28f, 0.0f, 1.0f);
                } else {
                    lockFactor = 0.94f;
                }
            }

            if (activeDrive == DriveType::RWD || activeDrive == DriveType::AWD) {
                float awdRearScale = (activeDrive == DriveType::AWD) ? 0.55f : 1.0f;
                if (dType == DiffType::Open) {
                    float insideUnload = clamp_f((std::fabs(latAcG) - 0.22f) / 0.65f, 0.0f, 1.0f);
                    diffBiasNm = -wy * 0.16f * thrDrive * insideUnload * driveSpdRamp * awdRearScale;
                    netYawAccel += diffBiasNm;
                } else if (dType == DiffType::LSD && lockFactor > 0.10f) {
                    float coastDamp = -wy * lockFactor * 0.20f * lowSpdRamp * awdRearScale;
                    float slideDirR = std::tanh(vLatRear / 1.5f);
                    float powerRot  = slideDirR * lockFactor * thrDrive * 0.42f * driveSpdRamp * awdRearScale;
                    diffBiasNm = coastDamp + powerRot;
                    netYawAccel += diffBiasNm;
                } else if (dType == DiffType::Welded && (speedKmh >= 15.0f || thrDrive >= 0.12f)) {
                    float offThrottlePush = (speedKmh >= 15.0f)
                        ? ((1.0f - clamp_f(thrDrive / 0.22f, 0.0f, 1.0f)) * (-wy * 0.44f * lowSpdRamp * awdRearScale))
                        : 0.0f;
                    float slideDirR      = std::tanh(vLatRear / 1.4f);
                    float onThrottleLock = slideDirR * thrDrive * 0.58f * driveSpdRamp * awdRearScale;
                    diffBiasNm = offThrottlePush + onThrottleLock;
                    netYawAccel += diffBiasNm;
                }
            }

            // Momentum-conserving angular velocity equalization on verified 0x5F0 array (NEVER on AWD front!)
            if (cfg.mod_diff_hook && g_angVelVerified && rawAngArr && !absActive &&
                (dType == DiffType::LSD || dType == DiffType::Welded))
            {
                auto equalize_axle = [&](int idxL, int idxR, float kLock) {
                    if (wheelGroundF[idxL] < 0.5f || wheelGroundF[idxR] < 0.5f) return;
                    if (kLock < 0.05f) return;
                    float wL = rawAngArr[cornerIdx[idxL]];
                    float wR = rawAngArr[cornerIdx[idxR]];
                    if (!std::isfinite(wL) || !std::isfinite(wR)) return;
                    float avg = 0.5f * (wL + wR);
                    float diff = wL - wR;
                    // Strictly deltaW_L = -deltaW_R around average -> conserves total axle angular momentum!
                    float halfShift = 0.5f * diff * clamp_f(kLock * dt * 22.0f, 0.0f, 0.85f);
                    rawAngArr[cornerIdx[idxL]] = wL - halfShift;
                    rawAngArr[cornerIdx[idxR]] = wR + halfShift;
                    (void)avg;
                };

                if (activeDrive == DriveType::RWD) {
                    equalize_axle(2, 3, lockFactor);
                } else if (activeDrive == DriveType::FWD) {
                    equalize_axle(0, 1, dType == DiffType::Welded ? clamp_f(lockFactor, 0.0f, 0.72f) : lockFactor);
                } else { // AWD: on Welded only weld rear + soft LSD front (critic rule!)
                    equalize_axle(2, 3, lockFactor);
                    equalize_axle(0, 1, dType == DiffType::Welded ? clamp_f(lockFactor, 0.0f, 0.35f) : lockFactor * 0.5f);
                }
            }
        }
        g_tel.dbg_diff_bias.store(diffBiasNm, std::memory_order_relaxed);

        // Shift-Lock: pure longitudinal engine braking + driven-wheel speed drop (NO artificial steer-sign yaw kick!)
        if (shiftLockAct) {
            float decay = clamp_f(s_slTimer / 0.54f, 0.0f, 1.0f) * s_slPeakMult;
            float slDragN = mass * 9.81f * 0.22f * decay;
            Vec3 slF = { -fwdX * slDragN, 0.0f, -fwdZ * slDragN };
            ensure_awake();
            applyCentralForce(actor, &slF);
            if (g_angVelVerified && rawAngArr && vLong > 5.0f) {
                float slowMul = 1.0f - clamp_f(decay * dt * 10.0f, 0.0f, 0.24f);
                if (activeDrive == DriveType::FWD) {
                    if (wheelGroundF[0] > 0.5f) rawAngArr[cornerIdx[0]] *= slowMul;
                    if (wheelGroundF[1] > 0.5f) rawAngArr[cornerIdx[1]] *= slowMul;
                } else {
                    if (wheelGroundF[2] > 0.5f) rawAngArr[cornerIdx[2]] *= slowMul;
                    if (wheelGroundF[3] > 0.5f) rawAngArr[cornerIdx[3]] *= slowMul;
                }
            }
            kammState = 5;
        }

        if (std::fabs(netLatG) > 0.002f) {
            float latN = mass * 9.81f * netLatG;
            Vec3 latF = { rightX * latN, 0.0f, rightZ * latN };
            ensure_awake();
            applyCentralForce(actor, &latF);
        }
        netYawAccel = clamp_f(netYawAccel, -2.9f, 2.9f);
        if (std::fabs(netYawAccel) > 0.005f) {
            Vec3 yawT = { 0.0f, approxIyy * netYawAccel, 0.0f };
            ensure_awake();
            applyTorque(actor, &yawT);
        }

        reportGrip = 0.25f * (gripCorner[0] + gripCorner[1] + gripCorner[2] + gripCorner[3]);
        if (kammState == 0) {
            float absF = std::fabs(repFrontSlip), absR = std::fabs(repRearSlip);
            if (absF > 11.5f || absR > 11.5f)                kammState = (absR > absF + 2.0f) ? 5 : (absF > absR + 2.5f ? 4 : 2);
            else if (overBrakingCorner && fLatAvail < 0.75f) kammState = 4;
            else if (brake >= 0.10f && brake <= 0.68f && steerAbs > 0.05f && frontFrac > 0.53f) kammState = 3;
            else if (absF > 4.0f || absR > 4.0f)             kammState = 1;
        }
    } else {
        s_tcCapSmooth = 1.0f;
        g_tcThrottleCap.store(1.0f, std::memory_order_relaxed);
        g_tel.dbg_tc_cut_active.store(false, std::memory_order_relaxed);
        g_tel.block_shift_down.store(false, std::memory_order_relaxed);
    }

    g_tel.dbg_tire_grip.store(reportGrip, std::memory_order_relaxed);
    g_tel.dbg_kamm_state.store(kammState, std::memory_order_relaxed);
    g_tel.dbg_front_slip_deg.store(repFrontSlip, std::memory_order_relaxed);
    g_tel.dbg_rear_slip_deg.store(repRearSlip, std::memory_order_relaxed);
    g_tel.dbg_front_load_pct.store(repFrontLoad, std::memory_order_relaxed);

    // -------------------------------------------------------------------------
    // 5. ANTI-ROLL + ANTI-PITCH (Asymmetric Bump/Rebound Damping + Bump Stops, >= 1 km/h)
    // -------------------------------------------------------------------------
    static float s_prevSuspM[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (doResetState) {
        for (int c = 0; c < 4; ++c) s_prevSuspM[c] = wheelSuspM[c];
    }
    if (groundedWheels >= 2 && speedKmh >= 1.0f) {
        float suspLowRamp = clamp_f((speedKmh - 1.0f) / 4.0f, 0.0f, 1.0f);
        float suspVel[4]  = {};
        float maxComp     = 0.0f;
        for (int c = 0; c < 4; ++c) {
            suspVel[c] = clamp_f((wheelSuspM[c] - s_prevSuspM[c]) / dt, -2.5f, 2.5f);
            if (wheelSuspM[c] > maxComp) maxComp = wheelSuspM[c];
        }
        if (cfg.anti_roll > 0.001f) {
            float rollRate   = angVel.x * fwdX + angVel.z * fwdZ;
            float suspLR     = ((wheelSuspM[1] + wheelSuspM[3]) - (wheelSuspM[0] + wheelSuspM[2])) * 0.5f;
            float gLatPhys   = clamp_f((vLong * wy) / 9.81f, -1.5f, 1.5f); // instantaneous centripetal G (no 71ms EMA roll lag!)
            float avgBumpR   = (suspVel[1] + suspVel[3] - suspVel[0] - suspVel[2]) * 0.5f;
            // Rebound-heavy damping when body unloads vs compliant bump compression
            float asymRoll   = (rollRate * suspLR < 0.0f) ? 1.25f : 0.78f;
            float rollDamp   = 0.72f * asymRoll;
            float rollNm     = clamp_f(mass * 9.81f * cfg.anti_roll * (-rollDamp * rollRate - 0.16f * avgBumpR - 1.95f * suspLR - 0.14f * gLatPhys) * suspLowRamp,
                                       -mass * 14.0f, mass * 14.0f);
            if (std::fabs(rollNm) > mass * 0.005f) {
                Vec3 rt = { fwdX * rollNm, 0.0f, fwdZ * rollNm };
                ensure_awake();
                applyTorque(actor, &rt);
            }
        }
        if (cfg.anti_pitch > 0.001f) {
            float pitchRate  = angVel.x * rightX + angVel.z * rightZ;
            float suspFR     = ((wheelSuspM[0] + wheelSuspM[1]) - (wheelSuspM[2] + wheelSuspM[3])) * 0.5f;
            float dPitchSusp = ((suspVel[0] + suspVel[1]) - (suspVel[2] + suspVel[3])) * 0.5f;
            // Diving nose-down gives pitchRate < 0 & suspFR > 0 (opposite signs); rebound gives same signs (> 0)!
            float asymPitch  = (pitchRate * suspFR > 0.0f) ? 1.35f : 0.72f;
            float bumpStop   = (maxComp > 0.14f) ? clamp_f((maxComp - 0.14f) / 0.08f, 0.0f, 1.0f) * 0.55f : 0.0f;
            float pitchDamp  = 0.80f * asymPitch;
            float pitchNm    = clamp_f(mass * 9.81f * cfg.anti_pitch * (-pitchDamp * pitchRate + 0.14f * dPitchSusp + (1.55f + bumpStop) * suspFR) * suspLowRamp,
                                       -mass * 15.0f, mass * 15.0f);
            if (std::fabs(pitchNm) > mass * 0.005f) {
                Vec3 pt = { rightX * pitchNm, 0.0f, rightZ * pitchNm };
                ensure_awake();
                applyTorque(actor, &pt);
            }
        }
    }
    for (int c = 0; c < 4; ++c) s_prevSuspM[c] = wheelSuspM[c];

    // -------------------------------------------------------------------------
    // 6. PURE ASSETTO CORSA / iRACING PNEUMATIC + MECHANICAL TRAIL FFB SOLVER
    // Zero dead-center holes, zero artificial center damping, zero body-roll buzz!
    // -------------------------------------------------------------------------
    {
        static float s_suspDiffLP1      = 0.0f;
        static float s_suspDiffLP2      = 0.0f;
        static float s_prevDiffHP2      = 0.0f;
        static float s_suspSumLP1       = 0.0f;
        static float s_suspSumLP2       = 0.0f;
        static float s_prevSumHP2       = 0.0f;
        static float s_prevRawSusp0     = 0.0f;
        static float s_prevRawSusp1     = 0.0f;
        static float s_suspDtAcc        = 0.0f;
        static float s_asymBumpHeld     = 0.0f;
        static float s_symSeamHeld      = 0.0f;
        static float s_bumpFast         = 0.0f;
        static float s_impactShock      = 0.0f;
        static float s_impactPhase      = 0.0f;
        static float s_prevGroundF[2]   = { 1.0f, 1.0f };
        static float s_whlAsymLP        = 0.0f;
        static float s_prevSteerForVel  = 0.0f;
        static float s_steerVelSmooth   = 0.0f;
        static float s_wyClean          = 0.0f;
        float curSuspDiff = wheelSuspM[0] - wheelSuspM[1];
        float curSuspSum  = 0.5f * (wheelSuspM[0] + wheelSuspM[1]);
        if (doResetState) {
            s_suspDiffLP1      = curSuspDiff;
            s_suspDiffLP2      = curSuspDiff;
            s_prevDiffHP2      = 0.0f;
            s_suspSumLP1       = curSuspSum;
            s_suspSumLP2       = curSuspSum;
            s_prevSumHP2       = 0.0f;
            s_prevRawSusp0     = wheelSuspM[0];
            s_prevRawSusp1     = wheelSuspM[1];
            s_suspDtAcc        = 0.0f;
            s_asymBumpHeld     = 0.0f;
            s_symSeamHeld      = 0.0f;
            s_bumpFast         = 0.0f;
            s_impactShock      = 0.0f;
            s_impactPhase      = 0.0f;
            s_prevGroundF[0]   = wheelGroundF[0];
            s_prevGroundF[1]   = wheelGroundF[1];
            s_whlAsymLP        = 0.0f;
            s_prevSteerForVel  = steerRaw;
            s_steerVelSmooth   = 0.0f;
            s_wyClean          = 0.0f;
        }

        float instSteerVel = clamp_f((steerRaw - s_prevSteerForVel) / dt, -25.0f, 25.0f);
        s_prevSteerForVel  = steerRaw;
        s_steerVelSmooth  += (instSteerVel - s_steerVelSmooth) * clamp_f(dt / (0.014f + dt), 0.0f, 1.0f);
        s_wyClean         += (wy - s_wyClean) * clamp_f(dt / (0.004f + dt), 0.0f, 1.0f);

        // Telemetry-synchronized 2nd-order 15.9 Hz HPF (eliminates 5.6ms vs 130Hz substep aliasing AND 6-12Hz chassis roll weave!)
        s_suspDtAcc += dt;
        bool suspTelChanged = (std::fabs(wheelSuspM[0] - s_prevRawSusp0) > 1e-6f) ||
                              (std::fabs(wheelSuspM[1] - s_prevRawSusp1) > 1e-6f);
        float rawDiffTel = 0.0f;
        float rawSumTel  = 0.0f;
        if (suspTelChanged || s_suspDtAcc >= 0.020f) {
            float dtTel = clamp_f(s_suspDtAcc, 0.004f, 0.040f);
            s_suspDtAcc = 0.0f;
            s_prevRawSusp0 = wheelSuspM[0];
            s_prevRawSusp1 = wheelSuspM[1];

            float hpAlpha = clamp_f(dtTel / (0.010f + dtTel), 0.0f, 1.0f);
            s_suspDiffLP1 += (curSuspDiff - s_suspDiffLP1) * hpAlpha;
            s_suspDiffLP2 += (s_suspDiffLP1 - s_suspDiffLP2) * hpAlpha;
            float suspDiffHP2 = curSuspDiff - s_suspDiffLP2;
            float dSuspDiff   = clamp_f((suspDiffHP2 - s_prevDiffHP2) / dtTel, -6.0f, 6.0f);
            s_prevDiffHP2     = suspDiffHP2;
            rawDiffTel        = dSuspDiff * 0.06f + suspDiffHP2 * 1.5f;

            s_suspSumLP1  += (curSuspSum - s_suspSumLP1) * hpAlpha;
            s_suspSumLP2  += (s_suspSumLP1 - s_suspSumLP2) * hpAlpha;
            float suspSumHP2 = curSuspSum - s_suspSumLP2;
            float dSuspSum   = clamp_f((suspSumHP2 - s_prevSumHP2) / dtTel, -6.0f, 6.0f);
            s_prevSumHP2     = suspSumHP2;
            rawSumTel        = dSuspSum * 0.065f + suspSumHP2 * 1.35f;

            s_asymBumpHeld = rawDiffTel;
            s_symSeamHeld  = rawSumTel;
        } else {
            // Smooth exponential decay between telemetry updates so un-updated substeps never repeat stale impulses
            float dec = std::exp(-dt * 90.0f);
            s_asymBumpHeld *= dec;
            s_symSeamHeld  *= dec;
        }

        if (cfg.mod_ffb_hook && cfg.ffb_enabled && groundedWheels >= 1) {
            // Smooth speed build-up: soft at 1..15 km/h launch (no stone-hard snap at walking speed!),
            // then progressive rack tension up to 220+ km/h without destabilizing 23 Nm DD loops.
            float spdRampLow   = clamp_f((speedKmh - 1.0f) / 14.0f, 0.0f, 1.0f);
            float latSpeedRamp = clamp_f((speedKmh - 2.0f) / 22.0f, 0.0f, 1.0f);
            latSpeedRamp       = latSpeedRamp * (0.40f + 0.60f * latSpeedRamp);

            float spdNormHigh  = clamp_f((speedKmh - 18.0f) / 185.0f, 0.0f, 1.0f);
            float spdSqStiff   = spdNormHigh * (0.50f + 0.50f * spdNormHigh);
            float speedTension = 0.68f + 0.45f * spdNormHigh;

            // Compensate ETS2's 1-frame telemetry steer lag using zero-latency DirectInput wheel velocity
            float ffbDeltaTrack = ffb_deltaRad;
            if (vLong >= 0.0f && g_tel.dbg_di_axis_verified.load(std::memory_order_relaxed)) {
                float velCar = g_tel.dbg_raw_steer_vel_car.load(std::memory_order_relaxed);
                float ratio  = (steerAbs > 0.03f && std::fabs(ffb_deltaRad) > 0.005f)
                             ? clamp_f(std::fabs(ffb_deltaRad) / steerAbs, 0.25f, 0.65f)
                             : 0.45f;
                ffbDeltaTrack = clamp_f(ffb_deltaRad + velCar * ratio * 0.009f, -0.65f, 0.65f);
            }

            // Front-axle slip angle + tire-load SAT + speed-progressive mechanical caster centering
            float wbF   = clamp_f(g_tel.car_wheelbase.load(std::memory_order_relaxed), 2.0f, 4.2f);
            float aF    = 0.5f * wbF;
            float vLatF = vLat - s_wyClean * aF;
            float alphaSlip = std::atan2(vLatF, std::fmaxf(std::fabs(vLong), 2.5f))
                            + ffbDeltaTrack * (vLong >= 0.0f ? 1.0f : -1.0f);
            // Smooth transition 4..20 km/h from gentle caster angle to dynamic slip angle
            float slipBlend = clamp_f((speedKmh - 4.0f) / 16.0f, 0.0f, 1.0f);
            float alphaCast = ffbDeltaTrack * (vLong >= 0.0f ? 1.0f : -1.0f);
            float alphaF    = alphaCast + (alphaSlip - alphaCast) * slipBlend;

            float alphaPeak = (cfg.tire_type == 0) ? 0.078f : (cfg.tire_type == 3 ? 0.130f : 0.095f);
            float u = alphaF / alphaPeak;

            float surfF     = clamp_f(ffb_fSurfAvg, 0.45f, 1.0f);
            float fyNorm    = std::tanh(u) * fLatAvail_out * surfF;
            // Steep physical pneumatic trail collapse at/past peak grip so wheel goes LIGHTER on understeer instead of hardening!
            float pneuTrail = clamp_f(1.0f - (std::fabs(u) / 1.15f), 0.0f, 1.0f);
            if (frontLockAmp > 0.04f) pneuTrail *= (1.0f - 0.90f * frontLockAmp);
            // Instantaneous centripetal corner load (vLong * wy / g: 0ms filter lag, keeps strong fast cornering weight!)
            float latGInst  = clamp_f((vLong * wy) / 9.81f, -1.6f, 1.6f);
            float fyCent    = clamp_f(latGInst / 1.40f, -1.0f, 1.0f) * pneuTrail * fLatAvail_out * surfF;
            constexpr float kMechTrail = 0.18f;
            float underDrop = clamp_f(cfg.ffb_understeer_drop * 0.01f, 0.0f, 1.0f);
            float effTrail  = kMechTrail + (1.0f - kMechTrail) * (1.0f - underDrop * (1.0f - pneuTrail));

            float aeroLoad  = 1.0f + clamp_f(appliedG * (cfg.aero_front_pct * 0.0045f), 0.0f, 0.18f);
            float loadScale = clamp_f(0.84f + 0.24f * (ffb_frontFrac / 0.56f), 0.72f, 1.18f)
                            * aeroLoad * clamp_f(ffb_fSurfAvg, 0.50f, 1.0f);

            float ovMult = clamp_f(0.45f + 0.55f * (cfg.ffb_oversteer_sat * 0.01f), 0.20f, 1.35f);
            float rearSlideFrac = clamp_f((std::fabs(repRearSlip) - 4.5f) / 9.0f, 0.0f, 1.0f);
            float alignScale = (1.0f + (ovMult - 1.0f) * rearSlideFrac);

            // Gentle low-speed caster roll return (1..20 km/h): subtle and progressive, NEVER yanks or feels rock-hard at 5 km/h
            float creepWeight = spdRampLow * (1.0f - clamp_f((speedKmh - 14.0f) / 14.0f, 0.0f, 1.0f));
            float casterCreep = std::tanh(ffbDeltaTrack * 2.1f) * 0.14f * creepWeight * (vLong >= 0.0f ? 1.0f : -0.65f) * surfF;

            // Crisp fast-responding mechanical caster + pneumatic slip + instantaneous centripetal rack SAT
            float dirF = (vLong >= 0.0f ? 1.0f : -1.0f);
            float wheelDeflect = ffbDeltaTrack * dirF;
            float gripCaster   = 0.075f * std::tanh(wheelDeflect * 2.4f) * (1.0f - rearSlideFrac);
            float hiSpdCaster  = (gripCaster + 0.16f * std::tanh(alphaF * 4.4f))
                               * spdSqStiff * effTrail * fLatAvail_out * surfF;
            float slipTorqueSAT = (0.42f * fyNorm + 0.14f * fyCent) * effTrail * speedTension * latSpeedRamp * alignScale;

            float alignBase = (vLong >= -0.5f)
                            ? (slipTorqueSAT + hiSpdCaster + casterCreep)
                            : (-0.12f * std::tanh(ffb_deltaRad * 2.2f) * clamp_f((speedKmh - 1.0f) / 10.0f, 0.0f, 1.0f));
            float satPart = alignBase * loadScale * (cfg.ffb_sat_gain * 0.01f);
            float understeerRatio = clamp_f((1.0f - pneuTrail) * 0.85f + frontLockAmp * 0.85f, 0.0f, 1.0f);

            // B) Curb / Pothole Suspension Impacts + Front Wheel Drop/Landing + Chassis Collision Jolt!
            float bumpGain     = clamp_f(cfg.ffb_bump_gain * 0.01f, 0.0f, 1.5f);
            float roadGainPhys = clamp_f(cfg.ffb_road_gain * 0.01f, 0.0f, 1.5f);
            float bumpSpd      = clamp_f(speedKmh / 4.0f, 0.0f, 1.0f);
            auto micro_impact  = [](float v) {
                float av = std::fabs(v);
                if (av < 0.008f) return 0.0f;
                return (v >= 0.0f ? 1.0f : -1.0f) * (av - 0.008f);
            };
            float asymBump = clamp_f(micro_impact(s_asymBumpHeld) * bumpGain, -0.20f, 0.20f);
            float symSeam  = clamp_f(micro_impact(s_symSeamHeld) * std::fmaxf(bumpGain * 0.55f, roadGainPhys * 0.45f), -0.18f, 0.18f);

            // Front wheel landing / curb drop transient
            float landKick = ((wheelGroundF[0] - s_prevGroundF[0]) - (wheelGroundF[1] - s_prevGroundF[1])) * 0.14f * bumpGain * bumpSpd;
            if (wheelGroundF[0] < s_prevGroundF[0] || wheelGroundF[1] < s_prevGroundF[1]) landKick *= 0.5f;
            s_prevGroundF[0] = wheelGroundF[0];
            s_prevGroundF[1] = wheelGroundF[1];

            // Chassis impact / collision / hard curb step shock (high-passed delta-v spike ABOVE steady cornering lateral G!)
            float steadyLatMps2 = -(s_gLatSmooth / 3.80f) * 9.81f;
            float latSpikeMps2  = rawImpactLatMps2 - steadyLatMps2;
            float impLatEx  = (std::fabs(latSpikeMps2)      > 18.0f) ? (std::fabs(latSpikeMps2)      - 18.0f) : 0.0f;
            float impLongEx = (std::fabs(rawImpactLongMps2) > 22.0f) ? (std::fabs(rawImpactLongMps2) - 22.0f) : 0.0f;
            float impVertEx = (std::fabs(rawImpactVertMps2) > 14.0f) ? (std::fabs(rawImpactVertMps2) - 14.0f) : 0.0f;
            float rawImpMag = clamp_f((impLatEx * 0.018f + impLongEx * 0.014f + impVertEx * 0.016f) * std::fmaxf(bumpGain, 0.35f), 0.0f, 0.52f);
            if (rawImpMag > 0.02f) {
                float impDir = (std::fabs(latSpikeMps2) > 8.0f) ? (latSpikeMps2 > 0.0f ? 1.0f : -1.0f) : (curSuspDiff >= 0.0f ? 1.0f : -1.0f);
                float signedImp = impDir * rawImpMag;
                if (std::fabs(signedImp) > std::fabs(s_impactShock)) {
                    s_impactShock = signedImp;
                    s_impactPhase = 0.0f;
                }
            }
            s_impactPhase += dt * 6.2831853f * 26.0f;
            float shockOut = s_impactShock * std::cos(s_impactPhase);
            s_impactShock *= std::exp(-dt * 24.0f);
            if (std::fabs(s_impactShock) < 0.002f) s_impactShock = 0.0f;

            float rawBump  = clamp_f(asymBump + symSeam + landKick, -0.42f, 0.42f) * bumpSpd + shockOut;
            s_bumpFast    += (rawBump - s_bumpFast) * clamp_f(dt / (0.005f + dt), 0.0f, 1.0f);
            float bumpPart = clamp_f(s_bumpFast, -0.52f, 0.52f);

            // C) Front shoulder grip pull + smoothed/spike-guarded front wheel slip asymmetry
            float shoulderPull = ffb_surfAsym * 0.14f * clamp_f(cfg.ffb_road_gain * 0.01f, 0.0f, 1.5f)
                               * clamp_f(speedKmh / 16.0f, 0.0f, 1.0f);
            float trackW       = clamp_f(g_tel.car_track_width.load(std::memory_order_relaxed), 1.3f, 2.2f);
            float rawWhlDiff   = clamp_f(wheelLinMps[0] - wheelLinMps[1], -2.2f, 2.2f);
            float dvSlip       = rawWhlDiff + wy * trackW;
            float targetWhlAsym = (speedKmh > 25.0f && (brake > 0.25f || (throttle > 0.30f && activeDrive == DriveType::FWD)))
                                ? clamp_f(dvSlip * 0.018f, -0.07f, 0.07f)
                                : 0.0f;
            s_whlAsymLP += (targetWhlAsym - s_whlAsymLP) * clamp_f(dt / (0.045f + dt), 0.0f, 1.0f);
            float whlAsym = s_whlAsymLP;

            // D) Light crisp AC/iRacing-style CSP Gyro (fast snappy wheel, never heavy/sluggish!) + HW Damper
            float wheelSpinRad = speedMps / clamp_f(cfg.wheel_radius_m, 0.26f, 0.46f);
            float satGainNorm  = clamp_f(cfg.ffb_sat_gain * 0.01f, 0.50f, 1.5f);
            float gyroScale    = clamp_f(wheelSpinRad * 0.00095f * satGainNorm, 0.0f, 0.13f);
            float oscDampScale = 0.0f;
            float cleanSteerVel = s_steerVelSmooth;

            float dampNorm   = clamp_f(cfg.ffb_damper / 60.0f, 0.0f, 1.0f);
            float parkWeight = (1.0f - clamp_f(speedKmh / 12.0f, 0.0f, 1.0f)) *
                               clamp_f(cfg.tire_width_mm / 235.0f, 0.80f, 1.25f) * (0.55f + 0.45f * ffb_fSurfAvg);
            float ogDampScale   = (cfg.ffb_overall_gain > 1.0f) ? clamp_f(cfg.ffb_overall_gain * 0.01f, 0.40f, 1.15f) : 0.0f;
            float spdDampGain   = 0.55f + 0.85f * clamp_f(speedKmh / 200.0f, 0.0f, 1.15f);
            int hwDamperCoeff   = (cfg.ffb_damper > 0.2f && cfg.ffb_overall_gain > 1.0f)
                                ? static_cast<int>(clamp_f(cfg.ffb_damper * 165.0f * spdDampGain * ogDampScale, 0.0f, 5500.0f))
                                : 0;
            int hwFrictionCoeff = (cfg.ffb_damper > 0.2f && cfg.ffb_overall_gain > 1.0f && speedKmh < 12.0f)
                                ? static_cast<int>(clamp_f(950.0f * parkWeight * (0.35f + 0.65f * dampNorm), 0.0f, 1100.0f))
                                : 0;

            FfbFrameState st{};
            st.carTorque        = satPart + shoulderPull + whlAsym;
            st.satPart          = satPart;
            st.bumpPart         = bumpPart;
            st.gyroScale        = gyroScale;
            st.centerDampScale  = oscDampScale;
            st.rearSlideFrac    = rearSlideFrac;
            st.steerVelFallback = cleanSteerVel;
            st.speedKmh         = speedKmh;
            st.rpm              = curRpm;
            st.rpmLimit         = rpmLim;
            st.throttle         = throttle;
            st.gear             = curGear;
            st.surfKind         = static_cast<int>(ffb_frontSurfKind);
            st.surfAsym         = std::fabs(ffb_surfAsym);
            st.understeerRatio  = understeerRatio;
            st.frontLockAmp     = frontLockAmp;
            st.absActive        = absActive;
            st.parkWeight       = (cfg.ffb_damper > 0.2f && speedKmh < 18.0f) ? (parkWeight * (0.40f + 0.60f * dampNorm)) : 0.0f;
            st.hwDamperCoeff    = hwDamperCoeff;
            st.hwFrictionCoeff  = hwFrictionCoeff;
            ffb_dinput_submit_state(st);
        } else {
            ffb_dinput_set_target_force(0.0f, 0.0f, 0.0f, false);
        }
    }
}

DWORD WINAPI phys_init_thread(LPVOID) {
    for (int i = 0; i < 25 && !g_stopPhys.load(); ++i) Sleep(100);
    if (g_stopPhys.load()) return 0;

    if (is_truckersmp_loaded()) {
        plugin_log(SCS_LOG_TYPE_warning, "[ets2_car_enhance] TruckersMP detected, physics hooks skipped");
        return 0;
    }

    g_vstepAddr = find_vehicle_step();
    if (!g_vstepAddr) {
        plugin_log(SCS_LOG_TYPE_warning, "[ets2_car_enhance] vehicle_step signature not found, physics disabled");
        return 0;
    }

    if (MH_CreateHook(g_vstepAddr, reinterpret_cast<void*>(&hkVehicleStep), reinterpret_cast<void**>(&oVehicleStep)) == MH_OK &&
        MH_EnableHook(g_vstepAddr) == MH_OK)
    {
        g_physHooked.store(true);
        char buf[192];
        std::snprintf(buf, sizeof(buf),
            "[ets2_car_enhance] v3.2 physics active @ 0x%p (wheels=0x%zX susp=0x%zX pwr=0x%zX angVel=0x%zX)",
            g_vstepAddr, g_wheelsOff, g_suspOff, g_poweredArrOff, g_angVelArrOff);
        plugin_log(SCS_LOG_TYPE_message, buf);
    } else {
        plugin_log(SCS_LOG_TYPE_warning, "[ets2_car_enhance] Failed to enable vehicle_step hook");
    }

    g_truckStepAddr = find_truck_step();
    if (g_truckStepAddr &&
        MH_CreateHook(g_truckStepAddr, reinterpret_cast<void*>(&hkTruckStep), reinterpret_cast<void**>(&oTruckStep)) == MH_OK &&
        MH_EnableHook(g_truckStepAddr) == MH_OK)
    {
        g_truckHooked.store(true);
        char tbuf[192];
        std::snprintf(tbuf, sizeof(tbuf),
            "[ets2_car_enhance] Drivetrain+Gas hook active @ 0x%p (vdata+0x%zX brkHint=0x%zX wbm=0x%zX sub=0x%zX av=0x%zX)",
            g_truckStepAddr, g_poweredArrOff, g_brakeHintOff, g_wheelBrkMaxOff, g_subObjOff, g_angVelSubOff);
        plugin_log(SCS_LOG_TYPE_message, tbuf);
    } else {
        plugin_log(SCS_LOG_TYPE_warning, "[ets2_car_enhance] truck_step signature not found (physics-only mode)");
    }

    g_driveCtrlStepAddr = find_drive_ctrl_step();
    g_rebuildAxlesFn = reinterpret_cast<RebuildPoweredAxlesFn>(find_rebuild_powered_axles());
    if (g_driveCtrlStepAddr && g_rebuildAxlesFn &&
        MH_CreateHook(g_driveCtrlStepAddr, reinterpret_cast<void*>(&hkDriveCtrlStep), reinterpret_cast<void**>(&oDriveCtrlStep)) == MH_OK &&
        MH_EnableHook(g_driveCtrlStepAddr) == MH_OK)
    {
        g_driveHooked.store(true);
        char dbuf[192];
        std::snprintf(dbuf, sizeof(dbuf),
            "[ets2_car_enhance] DriveCtrl hook active @ 0x%p (rebuild=0x%p)",
            g_driveCtrlStepAddr, reinterpret_cast<void*>(g_rebuildAxlesFn));
        plugin_log(SCS_LOG_TYPE_message, dbuf);
    } else {
        plugin_log(SCS_LOG_TYPE_warning, "[ets2_car_enhance] DriveCtrl/Rebuild signature not found");
    }

    return 0;
}

} // namespace

void physics_downforce_start() {
    g_stopPhys.store(false);
    g_physThread = CreateThread(nullptr, 0, phys_init_thread, nullptr, 0, nullptr);
}

void physics_downforce_stop() {
    g_stopPhys.store(true);
    if (g_physThread) {
        WaitForSingleObject(g_physThread, 3000);
        CloseHandle(g_physThread);
        g_physThread = nullptr;
    }
    if (g_driveHooked.load() && g_driveCtrlStepAddr) {
        MH_DisableHook(g_driveCtrlStepAddr);
        MH_RemoveHook(g_driveCtrlStepAddr);
        g_driveHooked.store(false);
    }
    if (g_truckHooked.load() && g_truckStepAddr) {
        MH_DisableHook(g_truckStepAddr);
        MH_RemoveHook(g_truckStepAddr);
        g_truckHooked.store(false);
    }
    if (g_physHooked.load() && g_vstepAddr) {
        MH_DisableHook(g_vstepAddr);
        MH_RemoveHook(g_vstepAddr);
        g_physHooked.store(false);
    }
}

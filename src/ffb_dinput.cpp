#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <mmsystem.h>
#include <dinput.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "ffb_dinput.h"
#include "config.h"
#include "telemetry.h"
#include "MinHook.h"

namespace {

// Local GUID constants (avoids needing -ldxguid linkage in MinGW)
const GUID kGUID_SysMouse     = { 0x6F1D2B60, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
const GUID kGUID_SysKeyboard  = { 0x6F1D2B61, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
const GUID kGUID_ConstForce   = { 0x13541C20, 0x8E33, 0x11D0, { 0x9A, 0xD0, 0x00, 0xA0, 0xC9, 0xA0, 0x6E, 0x35 } };
const GUID kGUID_Damper       = { 0x13541C28, 0x8E33, 0x11D0, { 0x9A, 0xD0, 0x00, 0xA0, 0xC9, 0xA0, 0x6E, 0x35 } };
const GUID kGUID_Friction     = { 0x13541C2A, 0x8E33, 0x11D0, { 0x9A, 0xD0, 0x00, 0xA0, 0xC9, 0xA0, 0x6E, 0x35 } };
const GUID kGUID_XAxis        = { 0xA36D02E0, 0xC9F3, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };

typedef HRESULT (WINAPI* DirectInput8CreateFn)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
typedef HRESULT (STDMETHODCALLTYPE* DICreateDeviceFn)(IDirectInput8W*, REFGUID, LPDIRECTINPUTDEVICE8W*, LPUNKNOWN);
typedef ULONG   (STDMETHODCALLTYPE* DevReleaseFn)(IDirectInputDevice8W*);
typedef HRESULT (STDMETHODCALLTYPE* DevAcquireFn)(IDirectInputDevice8W*);
typedef HRESULT (STDMETHODCALLTYPE* DevUnacquireFn)(IDirectInputDevice8W*);
typedef HRESULT (STDMETHODCALLTYPE* DevGetDeviceStateFn)(IDirectInputDevice8W*, DWORD, LPVOID);
typedef HRESULT (STDMETHODCALLTYPE* DevGetDeviceDataFn)(IDirectInputDevice8W*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE* DevSetDataFormatFn)(IDirectInputDevice8W*, LPCDIDATAFORMAT);
typedef HRESULT (STDMETHODCALLTYPE* DevSetCoopLevelFn)(IDirectInputDevice8W*, HWND, DWORD);
typedef HRESULT (STDMETHODCALLTYPE* DevCreateEffectFn)(IDirectInputDevice8W*, REFGUID, LPCDIEFFECT, LPDIRECTINPUTEFFECT*, LPUNKNOWN);
typedef HRESULT (STDMETHODCALLTYPE* DevPollFn)(IDirectInputDevice8W*);

typedef ULONG   (STDMETHODCALLTYPE* EffReleaseFn)(IDirectInputEffect*);
typedef HRESULT (STDMETHODCALLTYPE* EffSetParamsFn)(IDirectInputEffect*, LPCDIEFFECT, DWORD);
typedef HRESULT (STDMETHODCALLTYPE* EffStartFn)(IDirectInputEffect*, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE* EffStopFn)(IDirectInputEffect*);
typedef HRESULT (STDMETHODCALLTYPE* EffUnloadFn)(IDirectInputEffect*);

DirectInput8CreateFn oDirectInput8Create = nullptr;
DICreateDeviceFn     oDICreateDevice     = nullptr;
DevReleaseFn         oDevRelease         = nullptr;
DevAcquireFn         oDevAcquire         = nullptr;
DevUnacquireFn       oDevUnacquire       = nullptr;
DevGetDeviceStateFn  oDevGetDeviceState  = nullptr;
DevGetDeviceDataFn   oDevGetDeviceData   = nullptr;
DevSetDataFormatFn   oDevSetDataFormat   = nullptr;
DevSetCoopLevelFn    oDevSetCoopLevel    = nullptr;
DevCreateEffectFn    oDevCreateEffect    = nullptr;
DevPollFn            oDevPoll            = nullptr;

EffReleaseFn         oEffRelease         = nullptr;
EffSetParamsFn       oEffSetParams       = nullptr;
EffStartFn           oEffStart           = nullptr;
EffStopFn            oEffStop            = nullptr;
EffUnloadFn          oEffUnload          = nullptr;

void* g_diCreateAddr   = nullptr;
void* g_vCreateDev     = nullptr;
void* g_vDevRel        = nullptr;
void* g_vDevAcq        = nullptr;
void* g_vDevUnacq      = nullptr;
void* g_vDevState      = nullptr;
void* g_vDevData       = nullptr;
void* g_vDevSetFmt     = nullptr;
void* g_vDevCoop       = nullptr;
void* g_vDevCrEff      = nullptr;
void* g_vDevPoll       = nullptr;
void* g_vEffRel        = nullptr;
void* g_vEffSetP       = nullptr;
void* g_vEffStart      = nullptr;
void* g_vEffStop       = nullptr;
void* g_vEffUnload     = nullptr;

enum class EffRole { Game = 0, OwnCF = 1, OwnDamper = 2, OwnFriction = 3 };

struct CachedEffect {
    IDirectInputEffect*    eff = nullptr;
    IDirectInputDevice8W*  dev = nullptr;
    GUID                   guid{};
    EffRole                effRole      = EffRole::Game;
    bool                   isConstForce = false;
    bool                   isOwnCreated = false;
    bool                   started      = false;
    bool                   suppressed   = false;
    bool                   dead         = false;
    DIEFFECT               orig{};
    std::vector<DWORD>     axes;
    std::vector<LONG>      dir;
    std::vector<uint8_t>   typeParams;
    bool                   hasEnvelope = false;
    DIENVELOPE             env{};
};

struct TrackedDevice {
    IDirectInputDevice8W*  dev = nullptr;
    DWORD                  devType           = 0;
    bool                   hasFfbCaps        = false;
    bool                   isDrivingDev      = false;
    bool                   isWheel           = false;
    bool                   isKeyboard        = false;
    bool                   createdAfterHook  = false;
    bool                   everAcquiredByGame = false;
    bool                   isAcquired        = false;
    bool                   ownCfAttempted    = false;
    bool                   hwDamperAttempted = false;
    bool                   hwFricAttempted   = false;
    int                    lastDamperCoeff   = -1;
    int                    lastFricCoeff     = -1;
    double                 lastCondSendMs    = 0.0;
    double                 lastStatusCheckMs = 0.0;
    DWORD                  xAxisOfs          = DIJOFS_X;
    bool                   hasCustomFormat   = false;
    DWORD                  dataFmtSize       = sizeof(DIJOYSTATE);
    LONG                   rangeMin          = -32768;
    LONG                   rangeMax          = 32767;
    bool                   hasRange          = false;
    int                    lastLX            = 0;
    bool                   hasLastLX         = false;
    float                  lastNorm          = 0.0f;
    float                  estPos            = 0.0f;
    float                  velSmooth         = 0.0f;
    int                    axisSignVotes     = 0;
    int                    steerMatchStreak  = 0;
    int                    inputAxisSign     = -1;   // -1: DIJOFS_X negative on left turn (standard HID wheel); +1: same sign as scsStr
    bool                   loggedAxisSign    = false;
    bool                   loggedDataInspect = false;
    DWORD                  lastDiSeq         = 0;
    bool                   hasLastDiSeq      = false;
    DWORD                  probeSize         = sizeof(DIJOYSTATE2);
    bool                   probeDead         = false;
    bool                   loggedProbeActive = false;
    int                    lastBtn           = 0;
    uint8_t                prevBtnMask[16]   = {};
    bool                   hasBtnState       = false;
    LARGE_INTEGER          lastVelQpc{};
    LARGE_INTEGER          lastEffSendQpc{};
};

CRITICAL_SECTION          g_diCs{};
std::atomic<bool>         g_diCsReady{false};
CRITICAL_SECTION          g_stateCs{};
std::atomic<bool>         g_stateCsReady{false};
std::atomic<bool>         g_diHookInstalled{false};
std::atomic<bool>         g_diDevVtableHooked{false};
std::atomic<bool>         g_diEffVtableHooked{false};
std::atomic<bool>         g_stopDi{false};
thread_local int          t_diCallDepth = 0;

inline bool in_our_di_call() { return t_diCallDepth > 0; }
struct ScopedDiCall {
    ScopedDiCall()  { ++t_diCallDepth; }
    ~ScopedDiCall() { if (t_diCallDepth > 0) --t_diCallDepth; }
};

std::vector<TrackedDevice> g_devices;
std::vector<CachedEffect>  g_effects;

FfbFrameState             g_ffbState{};
std::atomic<bool>         g_useSynthState{false};
std::atomic<float>        g_targetForce{0.0f};
std::atomic<bool>         g_isTruckMode{false};
std::atomic<bool>         g_prevOverrideActive{false};
std::atomic<bool>         g_needSyncAllEffects{false};
std::atomic<IDirectInputDevice8W*> g_activeWheelDev{nullptr};
HANDLE                    g_ffbThread = nullptr;
LARGE_INTEGER             g_fadeStartQpc{};
LARGE_INTEGER             g_qpcFreq{};
float                     g_lastSentForce = 0.0f;
LARGE_INTEGER             g_lastSendQpc{};
float                     g_synthEngPhase   = 0.0f;
float                     g_synthRoadPhase  = 0.0f;
float                     g_synthScrubPhase = 0.0f;

void reset_fade_in() {
    QueryPerformanceCounter(&g_fadeStartQpc);
}

float current_fade_mul() {
    if (g_qpcFreq.QuadPart <= 0 || g_fadeStartQpc.QuadPart <= 0) return 1.0f;
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    double sec = static_cast<double>(now.QuadPart - g_fadeStartQpc.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
    if (sec <= 0.0) return 0.0f;
    if (sec >= 0.5) return 1.0f;
    return static_cast<float>(sec / 0.5);
}

bool should_override_ffb() {
    if (!g_cfg.mod_ffb_hook || !g_cfg.ffb_enabled) return false;
    if (g_isTruckMode.load(std::memory_order_relaxed)) return false;
    int cls = g_tel.detected_class.load(std::memory_order_relaxed);
    if (cls == static_cast<int>(CarClass::Truck)) return false;
    if (!g_tel.running.load(std::memory_order_relaxed)) return false;
    return true;
}

void deep_copy_dieffect(CachedEffect& dst, LPCDIEFFECT src, DWORD flags) {
    if (!src) return;
    if (dst.orig.dwSize != sizeof(DIEFFECT)) {
        std::memset(&dst.orig, 0, sizeof(DIEFFECT));
        dst.orig.dwSize = sizeof(DIEFFECT);
        dst.orig.dwGain = DI_FFNOMINALMAX;
        dst.orig.dwDuration = INFINITE;
    }
    if (flags == 0) flags = DIEP_ALLPARAMS;

    if (flags & DIEP_DURATION)        dst.orig.dwDuration = src->dwDuration;
    if (flags & DIEP_SAMPLEPERIOD)    dst.orig.dwSamplePeriod = src->dwSamplePeriod;
    if (flags & DIEP_GAIN)            dst.orig.dwGain = src->dwGain;
    if (flags & DIEP_TRIGGERBUTTON)   dst.orig.dwTriggerButton = src->dwTriggerButton;
    if (flags & DIEP_TRIGGERREPEATINTERVAL) dst.orig.dwTriggerRepeatInterval = src->dwTriggerRepeatInterval;
    if (flags & (DIEP_AXES | DIEP_DIRECTION)) {
        dst.orig.dwFlags = src->dwFlags;
    } else if (dst.orig.dwFlags == 0) {
        dst.orig.dwFlags = src->dwFlags;
    }

    if ((flags & DIEP_AXES) && src->cAxes > 0 && src->cAxes <= 8 && src->rgdwAxes) {
        dst.orig.cAxes = src->cAxes;
        dst.axes.assign(src->rgdwAxes, src->rgdwAxes + src->cAxes);
        dst.orig.rgdwAxes = dst.axes.data();
    }
    if ((flags & DIEP_DIRECTION) && src->cAxes > 0 && src->cAxes <= 8 && src->rglDirection) {
        dst.orig.cAxes = src->cAxes;
        dst.dir.assign(src->rglDirection, src->rglDirection + src->cAxes);
        dst.orig.rglDirection = dst.dir.data();
    }
    if ((flags & DIEP_ENVELOPE)) {
        if (src->lpEnvelope) {
            dst.env = *src->lpEnvelope;
            dst.hasEnvelope = true;
            dst.orig.lpEnvelope = &dst.env;
        } else {
            dst.hasEnvelope = false;
            dst.orig.lpEnvelope = nullptr;
        }
    }
    if ((flags & DIEP_TYPESPECIFICPARAMS) && src->cbTypeSpecificParams > 0 && src->cbTypeSpecificParams <= 1024 && src->lpvTypeSpecificParams) {
        dst.orig.cbTypeSpecificParams = src->cbTypeSpecificParams;
        const uint8_t* bytes = reinterpret_cast<const uint8_t*>(src->lpvTypeSpecificParams);
        dst.typeParams.assign(bytes, bytes + src->cbTypeSpecificParams);
        dst.orig.lpvTypeSpecificParams = dst.typeParams.data();
    }
}

void rebind_orig_pointers(CachedEffect& ce) {
    ce.orig.dwSize = sizeof(DIEFFECT);
    ce.orig.rgdwAxes = ce.axes.empty() ? nullptr : ce.axes.data();
    ce.orig.rglDirection = ce.dir.empty() ? nullptr : ce.dir.data();
    ce.orig.lpEnvelope = ce.hasEnvelope ? &ce.env : nullptr;
    ce.orig.lpvTypeSpecificParams = ce.typeParams.empty() ? nullptr : ce.typeParams.data();
}

CachedEffect* find_effect(IDirectInputEffect* eff) {
    for (auto& ce : g_effects) {
        if (ce.eff == eff) return &ce;
    }
    return nullptr;
}

CachedEffect* select_target_cf_locked(IDirectInputDevice8W* curDev) {
    // 1. Prefer our own lazy-created ConstantForce on curDev
    for (auto it = g_effects.rbegin(); it != g_effects.rend(); ++it) {
        if (it->isConstForce && !it->dead && it->isOwnCreated && (!curDev || it->dev == curDev)) {
            return &(*it);
        }
    }
    // 2. Prefer newest started game ConstantForce on curDev
    for (auto it = g_effects.rbegin(); it != g_effects.rend(); ++it) {
        if (it->isConstForce && !it->dead && it->started && (!curDev || it->dev == curDev)) {
            return &(*it);
        }
    }
    // 3. Any newest non-dead ConstantForce on curDev, then any device
    for (auto it = g_effects.rbegin(); it != g_effects.rend(); ++it) {
        if (it->isConstForce && !it->dead && (!curDev || it->dev == curDev)) {
            return &(*it);
        }
    }
    for (auto it = g_effects.rbegin(); it != g_effects.rend(); ++it) {
        if (it->isConstForce && !it->dead) {
            return &(*it);
        }
    }
    return nullptr;
}

void hook_effect_vtable(IDirectInputEffect* eff);
void update_steer_sample_locked(TrackedDevice& td, IDirectInputDevice8W* dev, int rawX);

TrackedDevice* find_device_locked(IDirectInputDevice8W* dev) {
    if (!dev) return nullptr;
    for (auto& d : g_devices) {
        if (d.dev == dev) return &d;
    }
    return nullptr;
}

void mark_dev_own_effects_stopped_locked(IDirectInputDevice8W* dev) {
    if (!dev) return;
    for (auto& ce : g_effects) {
        if (ce.dev == dev && ce.isOwnCreated) {
            ce.started = false;
        }
    }
    if (TrackedDevice* td = find_device_locked(dev)) {
        td->lastDamperCoeff = -1;
        td->lastFricCoeff   = -1;
    }
}

void remove_released_object(void* obj) {
    if (!obj || !g_diCsReady.load(std::memory_order_acquire)) return;
    IDirectInputDevice8W* curAct = g_activeWheelDev.load(std::memory_order_acquire);
    if (curAct == obj) {
        g_activeWheelDev.compare_exchange_strong(curAct, nullptr, std::memory_order_release);
    }
    EnterCriticalSection(&g_diCs);
    for (size_t i = g_effects.size(); i > 0; --i) {
        if (g_effects[i - 1].eff == obj || g_effects[i - 1].dev == obj) {
            g_effects.erase(g_effects.begin() + (i - 1));
        }
    }
    for (size_t i = g_devices.size(); i > 0; --i) {
        if (g_devices[i - 1].dev == obj) {
            g_devices.erase(g_devices.begin() + (i - 1));
        }
    }
    LeaveCriticalSection(&g_diCs);
}

TrackedDevice* ensure_device_tracked_locked(IDirectInputDevice8W* dev) {
    if (!dev) return nullptr;
    for (auto& d : g_devices) {
        if (d.dev == dev) return &d;
    }
    DIDEVCAPS caps{};
    caps.dwSize = sizeof(DIDEVCAPS);
    HRESULT hrCaps = E_FAIL;
    {
        ScopedDiCall diGuard;
        hrCaps = dev->GetCapabilities(&caps);
    }
    if (FAILED(hrCaps)) return nullptr;

    DWORD devType = GET_DIDEVICE_TYPE(caps.dwDevType);
    if (devType == DI8DEVTYPE_MOUSE) return nullptr;

    TrackedDevice td{};
    td.dev = dev;
    td.devType = devType;
    td.isKeyboard = (devType == DI8DEVTYPE_KEYBOARD);
    td.isDrivingDev = (devType == DI8DEVTYPE_DRIVING);
    if (!td.isKeyboard) {
        td.hasFfbCaps = (caps.dwFlags & DIDC_FORCEFEEDBACK) != 0;
        td.isWheel = td.hasFfbCaps;
        g_tel.dbg_dinput_attached.store(true, std::memory_order_relaxed);
    }
    g_devices.push_back(td);

    char buf[128];
    std::snprintf(buf, sizeof(buf), "[DINPUT_HOOK] Lazy-tracked device dev=0x%p ffb=%d type=0x%lX",
                  reinterpret_cast<void*>(dev), td.hasFfbCaps ? 1 : 0, static_cast<unsigned long>(devType));
    log_file_line(buf, true);
    return &g_devices.back();
}

CachedEffect* create_own_cf_locked(IDirectInputDevice8W* curDev) {
    if (!curDev || !oDevCreateEffect) return nullptr;

    // Guarantee hardware/driver built-in DirectInput AUTOCENTER spring is strictly OFF
    {
        DIPROPDWORD dpAuto{};
        dpAuto.diph.dwSize       = sizeof(DIPROPDWORD);
        dpAuto.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        dpAuto.diph.dwObj        = 0;
        dpAuto.diph.dwHow        = DIPH_DEVICE;
        dpAuto.dwData            = DIPROPAUTOCENTER_OFF;
        HRESULT hrAuto = E_FAIL;
        {
            ScopedDiCall diGuard;
            hrAuto = curDev->SetProperty(DIPROP_AUTOCENTER, &dpAuto.diph);
            if (hrAuto == DIERR_ACQUIRED && oDevUnacquire) {
                oDevUnacquire(curDev);
                mark_dev_own_effects_stopped_locked(curDev);
                hrAuto = curDev->SetProperty(DIPROP_AUTOCENTER, &dpAuto.diph);
                bool acqOk = false;
                if (oDevAcquire) {
                    HRESULT hrRe = oDevAcquire(curDev);
                    acqOk = (hrRe == DI_OK || hrRe == S_FALSE);
                }
                if (TrackedDevice* td = find_device_locked(curDev)) {
                    td->isAcquired = acqOk;
                }
            }
        }
        char ab[128];
        std::snprintf(ab, sizeof(ab), "[DINPUT_HOOK] DIPROP_AUTOCENTER_OFF hr=0x%08X", static_cast<unsigned int>(hrAuto));
        log_file_line(ab, true);
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        DWORD axes[1] = { DIJOFS_X };
        LONG  dir[1]  = { (attempt == 0) ? 10000L : 9000L };
        DICONSTANTFORCE cf{};
        cf.lMagnitude = 0;

        DIEFFECT effDesc{};
        effDesc.dwSize = sizeof(DIEFFECT);
        effDesc.dwFlags = ((attempt == 0) ? DIEFF_CARTESIAN : DIEFF_POLAR) | DIEFF_OBJECTOFFSETS;
        effDesc.dwDuration = INFINITE;
        effDesc.dwGain = DI_FFNOMINALMAX;
        effDesc.dwTriggerButton = DIEB_NOTRIGGER;
        effDesc.cAxes = 1;
        effDesc.rgdwAxes = axes;
        effDesc.rglDirection = dir;
        effDesc.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
        effDesc.lpvTypeSpecificParams = &cf;

        IDirectInputEffect* created = nullptr;
        HRESULT chr = E_FAIL;
        {
            ScopedDiCall diGuard;
            chr = oDevCreateEffect(curDev, kGUID_ConstForce, &effDesc, &created, nullptr);
        }
        if (SUCCEEDED(chr) && created) {
            hook_effect_vtable(created);
            CachedEffect ce{};
            ce.eff = created;
            ce.dev = curDev;
            ce.guid = kGUID_ConstForce;
            ce.effRole = EffRole::OwnCF;
            ce.isConstForce = true;
            ce.isOwnCreated = true;
            ce.started = false;
            deep_copy_dieffect(ce, &effDesc, DIEP_ALLPARAMS);
            g_effects.push_back(ce);
            HRESULT hrStart = E_FAIL;
            {
                ScopedDiCall diGuard;
                hrStart = oEffStart ? oEffStart(created, 1, 0) : E_FAIL;
            }
            g_effects.back().started = SUCCEEDED(hrStart);
            char buf[192];
            std::snprintf(buf, sizeof(buf), "[DINPUT_HOOK] Created own ConstantForce (mode=%s dev=0x%p startHr=0x%08X)",
                          (attempt == 0) ? "CARTESIAN" : "POLAR", reinterpret_cast<void*>(curDev),
                          static_cast<unsigned int>(hrStart));
            log_file_line(buf, true);
            return &g_effects.back();
        }
    }
    return nullptr;
}

CachedEffect* find_own_role_locked(IDirectInputDevice8W* curDev, EffRole role) {
    for (auto it = g_effects.rbegin(); it != g_effects.rend(); ++it) {
        if (it->isOwnCreated && !it->dead && it->effRole == role && (!curDev || it->dev == curDev)) {
            return &(*it);
        }
    }
    return nullptr;
}

CachedEffect* create_own_condition_locked(IDirectInputDevice8W* curDev, REFGUID guid, EffRole role, const char* label) {
    if (!curDev || !oDevCreateEffect) return nullptr;
    for (int attempt = 0; attempt < 2; ++attempt) {
        DWORD axes[1] = { DIJOFS_X };
        LONG  dir[1]  = { (attempt == 0) ? 10000L : 9000L };
        DICONDITION cond{};
        cond.lOffset              = 0;
        cond.lPositiveCoefficient = 0;
        cond.lNegativeCoefficient = 0;
        cond.dwPositiveSaturation = DI_FFNOMINALMAX;
        cond.dwNegativeSaturation = DI_FFNOMINALMAX;
        cond.lDeadBand            = 0;

        DIEFFECT effDesc{};
        effDesc.dwSize               = sizeof(DIEFFECT);
        effDesc.dwFlags              = ((attempt == 0) ? DIEFF_CARTESIAN : DIEFF_POLAR) | DIEFF_OBJECTOFFSETS;
        effDesc.dwDuration           = INFINITE;
        effDesc.dwGain               = DI_FFNOMINALMAX;
        effDesc.dwTriggerButton      = DIEB_NOTRIGGER;
        effDesc.cAxes                = 1;
        effDesc.rgdwAxes             = axes;
        effDesc.rglDirection         = dir;
        effDesc.cbTypeSpecificParams = sizeof(DICONDITION);
        effDesc.lpvTypeSpecificParams = &cond;

        IDirectInputEffect* created = nullptr;
        HRESULT chr = E_FAIL;
        {
            ScopedDiCall diGuard;
            chr = oDevCreateEffect(curDev, guid, &effDesc, &created, nullptr);
        }
        if (SUCCEEDED(chr) && created) {
            hook_effect_vtable(created);
            CachedEffect ce{};
            ce.eff          = created;
            ce.dev          = curDev;
            ce.guid         = guid;
            ce.effRole      = role;
            ce.isConstForce = false;
            ce.isOwnCreated = true;
            ce.started      = false;
            deep_copy_dieffect(ce, &effDesc, DIEP_ALLPARAMS);
            g_effects.push_back(ce);
            HRESULT hrStart = E_FAIL;
            {
                ScopedDiCall diGuard;
                hrStart = oEffStart ? oEffStart(created, 1, 0) : E_FAIL;
            }
            g_effects.back().started = SUCCEEDED(hrStart);
            char buf[192];
            std::snprintf(buf, sizeof(buf), "[DINPUT_HOOK] Created native HW %s (mode=%s dev=0x%p startHr=0x%08X)",
                          label, (attempt == 0) ? "CARTESIAN" : "POLAR", reinterpret_cast<void*>(curDev),
                          static_cast<unsigned int>(hrStart));
            log_file_line(buf, true);
            return &g_effects.back();
        }
    }
    char fbuf[144];
    std::snprintf(fbuf, sizeof(fbuf), "[DINPUT_HOOK] HW %s unsupported on wheel, using smooth SW fallback", label);
    log_file_line(fbuf, true);
    return nullptr;
}

bool update_condition_coeff_locked(CachedEffect* ce, int& lastCoeff, int targetCoeff, double nowMs, double lastSendMs, bool& didSend) {
    if (!ce || !ce->eff || !oEffSetParams) return false;
    if (targetCoeff < 0) targetCoeff = 0;
    if (targetCoeff > 10000) targetCoeff = 10000;
    bool zeroEdge = (targetCoeff == 0 && lastCoeff != 0) || (targetCoeff > 0 && lastCoeff == 0);
    int diff = (targetCoeff > lastCoeff) ? (targetCoeff - lastCoeff) : (lastCoeff - targetCoeff);
    if (ce->started && lastCoeff >= 0 && !zeroEdge && (diff < 120 || (nowMs - lastSendMs) < 40.0)) {
        return true;
    }
    DICONDITION cond{};
    cond.lOffset              = 0;
    cond.lPositiveCoefficient = targetCoeff;
    cond.lNegativeCoefficient = targetCoeff;
    cond.dwPositiveSaturation = DI_FFNOMINALMAX;
    cond.dwNegativeSaturation = DI_FFNOMINALMAX;
    cond.lDeadBand            = 0;

    rebind_orig_pointers(*ce);
    DIEFFECT upd = ce->orig;
    upd.dwSize = sizeof(DIEFFECT);
    upd.dwGain = DI_FFNOMINALMAX;
    upd.cbTypeSpecificParams = sizeof(DICONDITION);
    upd.lpvTypeSpecificParams = &cond;

    HRESULT hr = E_FAIL;
    {
        ScopedDiCall diGuard;
        hr = oEffSetParams(ce->eff, &upd, DIEP_GAIN | DIEP_TYPESPECIFICPARAMS | DIEP_NORESTART);
        if (SUCCEEDED(hr) && !ce->started && oEffStart) {
            HRESULT hrSt = oEffStart(ce->eff, 1, 0);
            ce->started = SUCCEEDED(hrSt);
        }
    }
    if (FAILED(hr)) {
        if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED || hr == DIERR_NOTEXCLUSIVEACQUIRED) {
            ce->started = false;
            lastCoeff   = -1;
        } else {
            ce->dead = true;
        }
        return false;
    }
    lastCoeff = targetCoeff;
    didSend = true;
    return true;
}

void mute_game_effect_locked(CachedEffect& ce) {
    if (!ce.eff || ce.isOwnCreated) return;
    if (oEffStop) {
        HRESULT hrStop = oEffStop(ce.eff);
        if (FAILED(hrStop) && hrStop != DIERR_NOTACQUIRED && hrStop != DIERR_INPUTLOST) {
            ce.dead = true;
            return;
        }
    }
    if (oEffUnload) {
        oEffUnload(ce.eff);
    }
    ce.suppressed = true;
}

void sync_all_effects_locked(bool overrideActive, IDirectInputEffect* keepCF = nullptr) {
    if (!oEffSetParams || !oEffStart || !oEffStop) return;
    for (size_t i = g_effects.size(); i > 0; --i) {
        if (!g_effects[i - 1].eff || (!g_effects[i - 1].isOwnCreated && g_effects[i - 1].dead)) {
            g_effects.erase(g_effects.begin() + (i - 1));
        }
    }
    size_t newlyMuted = 0;
    {
        ScopedDiCall diGuard;
        for (auto& ce : g_effects) {
            if (!ce.eff || ce.dead) continue;
            if (overrideActive) {
                if (!ce.isOwnCreated && ce.eff != keepCF && !ce.suppressed) {
                    mute_game_effect_locked(ce);
                    if (ce.suppressed) ++newlyMuted;
                }
            } else {
                if (ce.isOwnCreated) {
                    oEffStop(ce.eff);
                    ce.started = false;
                } else if (ce.suppressed) {
                    rebind_orig_pointers(ce);
                    DWORD fl = DIEP_GAIN | DIEP_DURATION | DIEP_SAMPLEPERIOD;
                    if (!ce.axes.empty()) fl |= DIEP_AXES;
                    if (!ce.dir.empty())  fl |= DIEP_DIRECTION;
                    if (!ce.typeParams.empty()) fl |= DIEP_TYPESPECIFICPARAMS;
                    if (ce.hasEnvelope) fl |= DIEP_ENVELOPE;
                    oEffSetParams(ce.eff, &ce.orig, fl | DIEP_NORESTART);
                    if (ce.started) {
                        oEffStart(ce.eff, 1, 0);
                    }
                    ce.suppressed = false;
                }
            }
        }
    }
    if (newlyMuted > 0) {
        char mbuf[128];
        std::snprintf(mbuf, sizeof(mbuf), "[DINPUT_HOOK] Game FFB effects stopped & unloaded (%zu)", newlyMuted);
        log_file_line(mbuf, true);
    }
}

void send_pure_ffb_on_input_thread(IDirectInputDevice8W* curDev, bool fromWorker = false) {
    if (!curDev || g_stopDi.load(std::memory_order_acquire) || !g_diCsReady.load(std::memory_order_acquire) || !oEffSetParams) return;

    if (fromWorker) {
        if (!TryEnterCriticalSection(&g_diCs)) return;
    } else {
        EnterCriticalSection(&g_diCs);
    }
    if (g_stopDi.load(std::memory_order_acquire)) {
        LeaveCriticalSection(&g_diCs);
        return;
    }

    TrackedDevice* curTd = fromWorker ? find_device_locked(curDev) : ensure_device_tracked_locked(curDev);
    bool curIsFfb = (curTd && (curTd->hasFfbCaps || curTd->isWheel));
    bool hasGameEff = false;
    if (curIsFfb) {
        for (const auto& ce : g_effects) {
            if (!ce.dead && !ce.isOwnCreated && ce.dev == curDev) {
                hasGameEff = true;
                break;
            }
        }
    }
    // Prevent hijacking active pedals (Simucube ActivePedal / Moza mBooster) or FFB flight sticks:
    // auto-creating own steering effects requires DI8DEVTYPE_DRIVING, an existing game FFB effect, or verified steering axis correlation.
    if (!curIsFfb || (!curTd->isDrivingDev && !hasGameEff && curTd->steerMatchStreak < 6)) {
        LeaveCriticalSection(&g_diCs);
        return;
    }
    if (!fromWorker) {
        g_activeWheelDev.store(curDev, std::memory_order_release);
    }

    LARGE_INTEGER nowQpc{};
    QueryPerformanceCounter(&nowQpc);
    double nowMs = (g_qpcFreq.QuadPart > 0)
                 ? (static_cast<double>(nowQpc.QuadPart) * 1000.0 / static_cast<double>(g_qpcFreq.QuadPart))
                 : static_cast<double>(GetTickCount64());
    if (curTd->lastEffSendQpc.QuadPart > 0 && g_qpcFreq.QuadPart > 0) {
        double dtMs = static_cast<double>(nowQpc.QuadPart - curTd->lastEffSendQpc.QuadPart) * 1000.0 / static_cast<double>(g_qpcFreq.QuadPart);
        if (dtMs < 1.65) { // Per-device ~500 Hz QPC gate (pairs with 2ms high-res worker timer)
            LeaveCriticalSection(&g_diCs);
            return;
        }
    }
    curTd->lastEffSendQpc = nowQpc;

    // Decay stale steering velocity when HID wheel stops emitting axis movement events
    if (curTd->hasLastLX && g_qpcFreq.QuadPart > 0) {
        double age = static_cast<double>(nowQpc.QuadPart - curTd->lastVelQpc.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
        if (age > 0.045) {
            curTd->velSmooth *= 0.55f;
            if (std::fabs(curTd->velSmooth) < 0.005f) curTd->velSmooth = 0.0f;
            g_tel.dbg_raw_steer_vel.store(curTd->velSmooth, std::memory_order_relaxed);
            g_tel.dbg_raw_steer_vel_car.store(static_cast<float>(curTd->inputAxisSign) * curTd->velSmooth, std::memory_order_relaxed);
        }
    }

    bool wantOverride = should_override_ffb();
    if (fromWorker) {
        if (!wantOverride || !g_prevOverrideActive.load(std::memory_order_relaxed) ||
            g_needSyncAllEffects.load(std::memory_order_relaxed))
        {
            LeaveCriticalSection(&g_diCs);
            return;
        }
    }
    bool wasOverride = fromWorker ? true : g_prevOverrideActive.exchange(wantOverride, std::memory_order_relaxed);
    if (!fromWorker && wantOverride && !wasOverride) {
        reset_fade_in();
    }
    bool needSync = fromWorker ? false : (g_needSyncAllEffects.exchange(false, std::memory_order_relaxed) || (wantOverride != wasOverride));

    if (!wantOverride) {
        if (needSync) sync_all_effects_locked(false, nullptr);
        curTd->lastDamperCoeff = -1;
        curTd->lastFricCoeff   = -1;
        g_lastSentForce = 0.0f;
        g_tel.dbg_ffb_ready.store(false, std::memory_order_relaxed);
        g_tel.dbg_hw_damper_ok.store(false, std::memory_order_relaxed);
        g_tel.dbg_hw_friction_ok.store(false, std::memory_order_relaxed);
        LeaveCriticalSection(&g_diCs);
        return;
    }

    if (curTd->createdAfterHook && !curTd->everAcquiredByGame && !curTd->isAcquired) {
        LeaveCriticalSection(&g_diCs);
        return;
    }
    if (fromWorker && !curTd->isAcquired) {
        LeaveCriticalSection(&g_diCs);
        return;
    }

    // Ensure own native DirectInput8 ConstantForce + HW Damper + HW Friction exist on this FFB device (on game thread only!).
    // Always re-lookup pointers AFTER any push_back into g_effects so vector reallocation never dangles them!
    CachedEffect* targetCF = select_target_cf_locked(curDev);
    if (!fromWorker) {
        if ((!targetCF || !targetCF->isOwnCreated) && !curTd->ownCfAttempted) {
            curTd->ownCfAttempted = true;
            if (create_own_cf_locked(curDev)) {
                needSync = true;
            }
        }
        if (!find_own_role_locked(curDev, EffRole::OwnDamper) && !curTd->hwDamperAttempted) {
            curTd->hwDamperAttempted = true;
            create_own_condition_locked(curDev, kGUID_Damper, EffRole::OwnDamper, "Damper");
        }
        if (!find_own_role_locked(curDev, EffRole::OwnFriction) && !curTd->hwFricAttempted) {
            curTd->hwFricAttempted = true;
            create_own_condition_locked(curDev, kGUID_Friction, EffRole::OwnFriction, "Friction");
        }
        targetCF = select_target_cf_locked(curDev);
    } else if (!targetCF || !targetCF->eff || !targetCF->isOwnCreated || !targetCF->started || needSync) {
        LeaveCriticalSection(&g_diCs);
        return;
    }
    CachedEffect* hwDamper   = find_own_role_locked(curDev, EffRole::OwnDamper);
    CachedEffect* hwFriction = find_own_role_locked(curDev, EffRole::OwnFriction);

    if (!fromWorker && needSync) {
        sync_all_effects_locked(true, targetCF ? targetCF->eff : nullptr);
    }

    // Measure exact step dtSend for phase-continuous resonance synthesis + slew guard
    LARGE_INTEGER nowSlew{};
    QueryPerformanceCounter(&nowSlew);
    float dtSend = 0.008f;
    if (g_qpcFreq.QuadPart > 0 && g_lastSendQpc.QuadPart > 0) {
        dtSend = static_cast<float>(nowSlew.QuadPart - g_lastSendQpc.QuadPart) / static_cast<float>(g_qpcFreq.QuadPart);
        if (dtSend < 0.001f) dtSend = 0.001f;
        if (dtSend > 0.050f) dtSend = 0.050f;
    }
    g_lastSendQpc = nowSlew;

    bool pausedNow = g_tel.paused.load(std::memory_order_relaxed);
    FfbFrameState st{};
    bool useSynth = !pausedNow && g_useSynthState.load(std::memory_order_acquire);
    if (useSynth && g_stateCsReady.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_stateCs);
        st = g_ffbState;
        LeaveCriticalSection(&g_stateCs);
    }

    // Update native hardware Damper & Friction on game thread (40ms cadence; zero-latency inside wheel firmware!)
    bool hwDamperActive = (hwDamper && !hwDamper->dead && hwDamper->started);
    bool hwFricActive   = (hwFriction && !hwFriction->dead && hwFriction->started);
    if (!fromWorker) {
        hwDamperActive = false;
        hwFricActive   = false;
        if (!pausedNow && useSynth) {
            bool sentCond = false;
            if (hwDamper && !hwDamper->dead) {
                hwDamperActive = update_condition_coeff_locked(hwDamper, curTd->lastDamperCoeff, st.hwDamperCoeff, nowMs, curTd->lastCondSendMs, sentCond);
            }
            if (hwFriction && !hwFriction->dead) {
                hwFricActive = update_condition_coeff_locked(hwFriction, curTd->lastFricCoeff, st.hwFrictionCoeff, nowMs, curTd->lastCondSendMs, sentCond);
            }
            if (sentCond) curTd->lastCondSendMs = nowMs;
        } else if (pausedNow) {
            bool sentCond = false;
            if (hwDamper && !hwDamper->dead && curTd->lastDamperCoeff > 0) {
                update_condition_coeff_locked(hwDamper, curTd->lastDamperCoeff, 0, nowMs, curTd->lastCondSendMs, sentCond);
            }
            if (hwFriction && !hwFriction->dead && curTd->lastFricCoeff > 0) {
                update_condition_coeff_locked(hwFriction, curTd->lastFricCoeff, 0, nowMs, curTd->lastCondSendMs, sentCond);
            }
            if (sentCond) curTd->lastCondSendMs = nowMs;
        }
        g_tel.dbg_hw_damper_ok.store(hwDamperActive, std::memory_order_relaxed);
        g_tel.dbg_hw_friction_ok.store(hwFricActive, std::memory_order_relaxed);
    }

    if (targetCF && targetCF->eff) {
        float fade = current_fade_mul();
        float desiredNorm = 0.0f;
        float dbgGyro = 0.0f;
        float dbgRaw  = 0.0f;
        static float s_dsBlockFxTimer = 0.0f;

        if (pausedNow) {
            desiredNorm      = 0.0f;
            s_dsBlockFxTimer = 0.0f;
        } else if (useSynth) {
            PluginConfig cfgSnap = get_cfg_snapshot();
            bool  diAxisOk = false;
            bool  axisSignVerified = false;
            float rawVelCar = st.steerVelFallback;
            double maxAxisAge = fromWorker ? 0.0028 : 0.060;
            if (curTd->hasLastLX && g_qpcFreq.QuadPart > 0) {
                double age = static_cast<double>(nowQpc.QuadPart - curTd->lastVelQpc.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
                if (age >= 0.0 && age < maxAxisAge) {
                    diAxisOk = true;
                    axisSignVerified = curTd->loggedAxisSign || g_tel.dbg_di_axis_verified.load(std::memory_order_relaxed);
                    rawVelCar = static_cast<float>(curTd->inputAxisSign) * curTd->velSmooth;
                }
            }
            if (!diAxisOk) {
                for (const auto& d : g_devices) {
                    if (!d.isKeyboard && (d.isWheel || d.hasFfbCaps || d.isDrivingDev) && d.hasLastLX && g_qpcFreq.QuadPart > 0) {
                        double age = static_cast<double>(nowQpc.QuadPart - d.lastVelQpc.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
                        if (age >= 0.0 && age < maxAxisAge) {
                            diAxisOk  = true;
                            axisSignVerified = d.loggedAxisSign || g_tel.dbg_di_axis_verified.load(std::memory_order_relaxed);
                            rawVelCar = static_cast<float>(d.inputAxisSign) * d.velSmooth;
                            break;
                        }
                    }
                }
            }
            // Direct 500 Hz GetDeviceState axis snapshot (does not flush buffered GetDeviceData!)
            if (!diAxisOk && curTd->isAcquired && !curTd->probeDead && oDevGetDeviceState) {
                alignas(16) uint8_t stateBuf[sizeof(DIJOYSTATE2)] = {};
                HRESULT hrSt = E_FAIL;
                {
                    ScopedDiCall diGuard;
                    hrSt = oDevGetDeviceState(curDev, curTd->probeSize, stateBuf);
                    if (hrSt == DIERR_INVALIDPARAM && curTd->probeSize == sizeof(DIJOYSTATE2)) {
                        curTd->probeSize = sizeof(DIJOYSTATE);
                        hrSt = oDevGetDeviceState(curDev, curTd->probeSize, stateBuf);
                    }
                }
                if (SUCCEEDED(hrSt) && curTd->probeSize >= curTd->xAxisOfs + sizeof(LONG)) {
                    LONG rawX = *reinterpret_cast<const LONG*>(stateBuf + curTd->xAxisOfs);
                    update_steer_sample_locked(*curTd, curDev, static_cast<int>(rawX));
                    diAxisOk = curTd->hasLastLX;
                    axisSignVerified = curTd->loggedAxisSign || g_tel.dbg_di_axis_verified.load(std::memory_order_relaxed);
                    rawVelCar = static_cast<float>(curTd->inputAxisSign) * curTd->velSmooth;
                    if (!curTd->loggedProbeActive) {
                        curTd->loggedProbeActive = true;
                        char pbuf[160];
                        std::snprintf(pbuf, sizeof(pbuf),
                                      "[DINPUT_HOOK] Direct 500Hz GetDeviceState axis fallback active (dev=0x%p cb=%lu)",
                                      reinterpret_cast<void*>(curDev), static_cast<unsigned long>(curTd->probeSize));
                        log_file_line(pbuf, true);
                    }
                } else if (hrSt == DIERR_INPUTLOST || hrSt == DIERR_NOTACQUIRED) {
                    if (fromWorker) curTd->isAcquired = false;
                } else if (hrSt == DIERR_INVALIDPARAM || hrSt == DIERR_UNSUPPORTED) {
                    curTd->probeDead = true;
                }
            }
            // Verified live on wheel: with dir0=+10000 motor polarity mapping is -1.0f;
            // decouple FFB sign from inputAxisSign and expose explicit reversal only via cfgSnap.ffb_invert.
            constexpr float carToDi = -1.0f;
            g_tel.dbg_di_axis_sign.store(cfgSnap.ffb_invert ? 1 : -1, std::memory_order_relaxed);
            auto  clampL    = [](float v, float lo, float hi) { return (v < lo) ? lo : ((v > hi) ? hi : v); };

            // 1. Light crisp AC/iRacing-style CSP Gyro Precession (fast wheel, zero sluggish syrup)
            float gyroDI = (diAxisOk && axisSignVerified)
                         ? clampL(rawVelCar * st.gyroScale * carToDi, -0.18f, 0.18f)
                         : 0.0f;
            dbgGyro = gyroDI;

            // 2. Software Damper ONLY when HW condition effect isn't active (let Simagic HW Damper do its job cleanly without mud!)
            float swDamperDI = hwDamperActive
                             ? 0.0f
                             : ((diAxisOk && axisSignVerified) ? clampL(rawVelCar * 0.22f * (cfgSnap.ffb_damper * 0.01f) * carToDi, -0.28f, 0.28f) : 0.0f);
            float swFricDI   = hwFricActive   ? 0.0f : ((std::tanh(rawVelCar * 4.0f) * 0.16f + clampL(rawVelCar * 0.14f, -0.22f, 0.22f)) * st.parkWeight * carToDi);

            // 3. Engine Firing Harmonic & Steering Column Resonance (present across ENTIRE RPM band; clear at 15-40%!)
            float engineResPart = 0.0f;
            float engGain = clampL(cfgSnap.ffb_engine_res * 0.01f, 0.0f, 1.0f);
            if (engGain > 0.005f && st.rpm > 350.0f) {
                float rpmSpan  = (st.rpmLimit > 2600.0f) ? (st.rpmLimit - 600.0f) : 6000.0f;
                float rpmFrac  = clampL((st.rpm - 600.0f) / rpmSpan, 0.0f, 1.0f);
                float fCol     = 14.5f + 22.0f * rpmFrac;
                float dRes     = (fCol - 22.0f) / 10.0f;
                float colCurve = 0.50f + 0.50f * std::exp(-dRes * dRes);
                float idleEnv  = (st.speedKmh < 22.0f) ? (1.0f - clampL(st.speedKmh / 22.0f, 0.0f, 1.0f)) * 0.68f : 0.0f;
                float loadEnv  = (0.26f + 0.52f * clampL(st.throttle, 0.0f, 1.0f) + 0.34f * clampL((rpmFrac - 0.72f) / 0.28f, 0.0f, 1.0f))
                               * (0.55f + 0.45f * (1.0f - clampL(rpmFrac * 0.4f, 0.0f, 0.4f)));
                float amp = (idleEnv + loadEnv * clampL(st.speedKmh / 12.0f, 0.25f, 1.0f)) * colCurve * 0.105f * engGain;
                g_synthEngPhase += dtSend * 6.2831853f * fCol;
                if (g_synthEngPhase > 628.3185f) g_synthEngPhase -= 628.3185f;
                engineResPart = (0.74f * std::sin(g_synthEngPhase) + 0.26f * std::sin(2.0f * g_synthEngPhase)) * amp;
            }

            // 4. Real Road Surface Feedback ONLY from actual SCS wheel_substance (Cobble/Gravel/Dirt/Grass/Shoulder; smooth asphalt = 0 fake buzz!)
            float texPart  = 0.0f;
            float roadGain = clampL(cfgSnap.ffb_road_gain * 0.01f, 0.0f, 1.5f);
            if (roadGain > 0.005f && st.speedKmh > 1.5f && (st.surfKind != 0 || st.surfAsym > 0.04f)) {
                float roadHz = 12.0f + clampL(st.speedKmh * 0.15f, 0.0f, 20.0f);
                g_synthRoadPhase += dtSend * 6.2831853f * roadHz;
                if (g_synthRoadPhase > 628.3185f) g_synthRoadPhase -= 628.3185f;
                float texSpd  = clampL((st.speedKmh - 1.5f) / 14.0f, 0.0f, 1.0f);
                float texWave = 0.0f;
                if (st.surfKind == 1) { // Cobble
                    texWave = 0.075f * (0.72f * std::sin(g_synthRoadPhase * 1.35f) + 0.28f * std::cos(g_synthRoadPhase * 2.70f)) * texSpd;
                } else if (st.surfKind == 2) { // Gravel
                    texWave = 0.090f * (0.62f * std::sin(g_synthRoadPhase * 0.85f) + 0.38f * std::cos(g_synthRoadPhase * 2.27f)) * texSpd;
                } else if (st.surfKind == 3 || st.surfKind == 4) { // Dirt / Grass
                    texWave = 0.082f * (0.72f * std::sin(g_synthRoadPhase * 0.65f) + 0.28f * std::cos(g_synthRoadPhase * 1.65f)) * texSpd;
                }
                if (st.surfAsym > 0.04f) {
                    texWave += 0.065f * clampL(st.surfAsym / 0.35f, 0.0f, 1.0f) * texSpd * std::sin(g_synthRoadPhase * 0.90f);
                }
                texPart = texWave * roadGain;
            }

            // 5. Tire lockup / ABS / understeer breakaway scrub
            float scrubPart = 0.0f;
            float scrubAmp  = (st.understeerRatio > 0.25f)
                            ? ((st.understeerRatio - 0.25f) / 0.75f) * 0.055f * clampL((st.speedKmh - 1.5f) / 15.0f, 0.0f, 1.0f)
                            : 0.0f;
            if (st.frontLockAmp > 0.08f && st.frontLockAmp * 0.085f > scrubAmp) scrubAmp = st.frontLockAmp * 0.085f;
            if (st.absActive && 0.052f > scrubAmp) scrubAmp = 0.052f;
            if (scrubAmp > 0.002f) {
                float scrubHz = (st.frontLockAmp > 0.08f) ? 16.0f : (st.absActive ? 13.0f : 20.0f);
                g_synthScrubPhase += dtSend * 6.2831853f * scrubHz;
                if (g_synthScrubPhase > 628.3185f) g_synthScrubPhase -= 628.3185f;
                scrubPart = std::sin(g_synthScrubPhase) * scrubAmp * clampL(cfgSnap.ffb_scrub_gain * 0.01f, 0.0f, 1.5f);
            }

            // Separate rack torque scaling (Overall Gain) from tactile effects scaling so DD users at 35-50% Overall feel effects,
            // while keeping effects <= ogNorm at high DD gains (85%+) so bumps never amplify past rack torque!
            float ogNorm  = clampL(cfgSnap.ffb_overall_gain * 0.01f, 0.0f, 2.0f);
            float fxScale = (ogNorm > 0.01f) ? clampL(0.40f + 0.45f * ogNorm, 0.40f, 1.35f) : 0.0f;

            if (g_tel.downshift_blocked_fx.exchange(false, std::memory_order_relaxed)) {
                s_dsBlockFxTimer = 0.075f;
            }
            float dsPulse = 0.0f;
            if (s_dsBlockFxTimer > 0.0f) {
                s_dsBlockFxTimer = (s_dsBlockFxTimer > dtSend) ? (s_dsBlockFxTimer - dtSend) : 0.0f;
                dsPulse = std::sin((0.075f - s_dsBlockFxTimer) * 6.2831853f * 42.0f) * 0.14f;
            }

            // Direct physical tire/rack torque without artificial LPF phase lag
            float rackTorque = (st.carTorque * carToDi + gyroDI + swDamperDI + swFricDI) * ogNorm;
            float effectsSum = clampL((st.bumpPart * carToDi + engineResPart + texPart + scrubPart + dsPulse) * fxScale, -0.58f, 0.58f);
            float rawSum     = rackTorque + effectsSum;

            // Gear-wheel deadzone boost strictly when min_force > 0 (smooth ramp from 0.6%)
            float minF   = cfgSnap.ffb_min_force * 0.01f;
            float absRaw = std::fabs(rawSum);
            if (minF > 0.002f && absRaw > 0.006f) {
                float rampM = clampL((absRaw - 0.006f) / 0.06f, 0.0f, 1.0f);
                rawSum += ((rawSum >= 0.0f) ? 1.0f : -1.0f) * minF * rampM;
            }

            // Soft-knee headroom limiter ABOVE 0.86 AFTER overall_gain (keeps normal cornering 100% linear with generous bump headroom!)
            float absPost = std::fabs(rawSum);
            if (absPost > 0.86f) {
                float knee = 0.86f + 0.14f * std::tanh((absPost - 0.86f) / 0.38f);
                rawSum = ((rawSum >= 0.0f) ? 1.0f : -1.0f) * knee;
            }
            if (cfgSnap.ffb_invert) rawSum = -rawSum;
            bool clipNow = (absPost > 1.08f);
            dbgRaw       = rawSum;
            desiredNorm  = clampL(rawSum, -1.0f, 1.0f) * fade;

            g_tel.dbg_ffb_total.store(desiredNorm, std::memory_order_relaxed);
            g_tel.dbg_ffb_sat.store(st.satPart, std::memory_order_relaxed);
            g_tel.dbg_ffb_bumps.store(st.bumpPart + texPart, std::memory_order_relaxed);
            g_tel.dbg_ffb_clip.store(clipNow, std::memory_order_relaxed);

            // Real closed-loop telemetry diagnostics (logged every 2.5s while driving >25 km/h to verify actual Hz & damping)
            {
                static double s_diagWinStartMs = 0.0;
                static int    s_diagCount = 0;
                static float  s_diagDtMin = 999.0f, s_diagDtMax = 0.0f;
                static float  s_diagPeakVel = 0.0f, s_diagPeakSat = 0.0f, s_diagPeakGyro = 0.0f, s_diagPeakBump = 0.0f;
                static float  s_diagGlatMin = 99.0f, s_diagGlatMax = -99.0f;
                if (s_diagWinStartMs <= 0.0) s_diagWinStartMs = nowMs;
                ++s_diagCount;
                float dtMsCur = dtSend * 1000.0f;
                if (dtMsCur < s_diagDtMin) s_diagDtMin = dtMsCur;
                if (dtMsCur > s_diagDtMax) s_diagDtMax = dtMsCur;
                if (std::fabs(rawVelCar) > std::fabs(s_diagPeakVel)) s_diagPeakVel = rawVelCar;
                if (std::fabs(st.carTorque) > std::fabs(s_diagPeakSat)) s_diagPeakSat = st.carTorque;
                if (std::fabs(gyroDI) > std::fabs(s_diagPeakGyro)) s_diagPeakGyro = gyroDI;
                if (std::fabs(st.bumpPart) > std::fabs(s_diagPeakBump)) s_diagPeakBump = st.bumpPart;
                float gLatCur = g_tel.dbg_g_lat.load(std::memory_order_relaxed) / 3.80f;
                if (gLatCur < s_diagGlatMin) s_diagGlatMin = gLatCur;
                if (gLatCur > s_diagGlatMax) s_diagGlatMax = gLatCur;
                double winMs = nowMs - s_diagWinStartMs;
                if (winMs >= 2500.0) {
                    if (st.speedKmh > 25.0f) {
                        double hz = static_cast<double>(s_diagCount) * 1000.0 / winMs;
                        char dbuf[256];
                        std::snprintf(dbuf, sizeof(dbuf),
                            "[FFB_DIAG] hz=%.1f dt=[%.2f..%.2f]ms spd=%.0f str=%.3f pkVel=%.2f pkCarTq=%.3f pkGyro=%.3f pkBmp=%.3f gLat=[%.2f..%.2f] out=%.3f og=%.0f%% dmp=%d",
                            hz, s_diagDtMin, s_diagDtMax, st.speedKmh, g_tel.steer.load(std::memory_order_relaxed),
                            s_diagPeakVel, s_diagPeakSat, s_diagPeakGyro, s_diagPeakBump,
                            s_diagGlatMin, s_diagGlatMax, desiredNorm, cfgSnap.ffb_overall_gain, st.hwDamperCoeff);
                        log_file_line(dbuf, true);
                    }
                    s_diagWinStartMs = nowMs;
                    s_diagCount = 0;
                    s_diagDtMin = 999.0f;
                    s_diagDtMax = 0.0f;
                    s_diagPeakVel = 0.0f;
                    s_diagPeakSat = 0.0f;
                    s_diagPeakGyro = 0.0f;
                    s_diagPeakBump = 0.0f;
                    s_diagGlatMin = 99.0f;
                    s_diagGlatMax = -99.0f;
                }
            }
        } else {
            desiredNorm = g_targetForce.load(std::memory_order_relaxed) * fade;
            if (desiredNorm >  1.0f) desiredNorm =  1.0f;
            if (desiredNorm < -1.0f) desiredNorm = -1.0f;
        }

        // Direct instantaneous AC/iRacing output (only fade-in smooths pause->resume recovery, zero artificial slew lag)
        g_lastSentForce = desiredNorm;
        float forceNorm = desiredNorm;
        LONG mag = static_cast<LONG>(forceNorm * 10000.0f);

        DICONSTANTFORCE cf{};
        cf.lMagnitude = mag;
        DWORD updFlags = DIEP_GAIN | DIEP_TYPESPECIFICPARAMS | DIEP_NORESTART;
        DIEFFECT upd{};
        DWORD axes[1] = { DIJOFS_X };
        LONG  dir[1]  = { 10000L };

        if (targetCF->isOwnCreated) {
            rebind_orig_pointers(*targetCF);
            upd = targetCF->orig;
            upd.dwSize = sizeof(DIEFFECT);
            upd.dwGain = DI_FFNOMINALMAX;
            upd.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
            upd.lpvTypeSpecificParams = &cf;
            updFlags |= DIEP_DIRECTION;
        } else {
            rebind_orig_pointers(*targetCF);
            upd = targetCF->orig;
            upd.dwSize = sizeof(DIEFFECT);
            upd.dwGain = DI_FFNOMINALMAX;
            upd.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
            upd.lpvTypeSpecificParams = &cf;
            if ((upd.dwFlags & DIEFF_CARTESIAN) && upd.cAxes == 1 && !targetCF->axes.empty() && targetCF->axes[0] == DIJOFS_X) {
                upd.rgdwAxes = axes;
                upd.rglDirection = dir;
                updFlags |= DIEP_DIRECTION;
            }
        }

        HRESULT hr = E_FAIL;
        {
            ScopedDiCall diGuard;
            IDirectInputEffect* cfEff = targetCF->eff;
            hr = oEffSetParams(cfEff, &upd, updFlags);
            if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
                curTd->isAcquired = false;
                bool reacquired = false;
                if (!fromWorker && targetCF->dev && oDevAcquire) {
                    HRESULT hrAcq = oDevAcquire(targetCF->dev);
                    reacquired = (hrAcq == DI_OK || hrAcq == S_FALSE);
                    curTd->isAcquired = reacquired;
                }
                if (reacquired) {
                    reset_fade_in();
                    curTd->lastDamperCoeff = -1;
                    curTd->lastFricCoeff   = -1;
                    if (hwDamper)   hwDamper->started   = false;
                    if (hwFriction) hwFriction->started = false;
                    sync_all_effects_locked(true, cfEff);
                    targetCF = select_target_cf_locked(curDev);
                    if (targetCF && targetCF->eff) {
                        cf.lMagnitude = 0;
                        if (!targetCF->isOwnCreated) rebind_orig_pointers(*targetCF);
                        hr = oEffSetParams(targetCF->eff, &upd, updFlags);
                        if (SUCCEEDED(hr) && oEffStart) {
                            HRESULT hrSt = oEffStart(targetCF->eff, 1, 0);
                            targetCF->started = SUCCEEDED(hrSt);
                        }
                    }
                    static double s_lastRecLogMs = 0.0;
                    if (nowMs - s_lastRecLogMs >= 3000.0) {
                        s_lastRecLogMs = nowMs;
                        log_file_line("[DINPUT_HOOK] DIERR_INPUTLOST recovered via Acquire() + 0.5s fade-in", false);
                    }
                }
            } else if (hr == DIERR_NOTEXCLUSIVEACQUIRED) {
                targetCF->started = false;
                if (hwDamper)   hwDamper->started   = false;
                if (hwFriction) hwFriction->started = false;
                static bool s_loggedNonExcl = false;
                if (!s_loggedNonExcl) {
                    s_loggedNonExcl = true;
                    log_file_line("[DINPUT_HOOK] SetParameters waiting for exclusive Acquire (DIERR_NOTEXCLUSIVEACQUIRED)", true);
                }
            } else if (FAILED(hr)) {
                static bool s_loggedErr = false;
                if (!s_loggedErr) {
                    s_loggedErr = true;
                    char ebuf[192];
                    std::snprintf(ebuf, sizeof(ebuf),
                        "[DINPUT_HOOK] SetParameters failed hr=0x%08X isOwn=%d flags=0x%lX cAxes=%lu (falling back to own CF)",
                        static_cast<unsigned int>(hr), targetCF->isOwnCreated ? 1 : 0,
                        static_cast<unsigned long>(upd.dwFlags), static_cast<unsigned long>(upd.cAxes));
                    log_file_line(ebuf, true);
                }
                targetCF->dead = true;
                if (oEffStop) oEffStop(cfEff);
                bool wasOwn = targetCF->isOwnCreated;
                if (!wasOwn) {
                    if (CachedEffect* ownCF = create_own_cf_locked(curDev)) {
                        IDirectInputEffect* ownEff = ownCF->eff;
                        sync_all_effects_locked(true, ownEff);
                        targetCF = select_target_cf_locked(curDev);
                        if (targetCF && targetCF->eff) {
                            rebind_orig_pointers(*targetCF);
                            DIEFFECT ownUpd = targetCF->orig;
                            ownUpd.dwSize = sizeof(DIEFFECT);
                            ownUpd.dwGain = DI_FFNOMINALMAX;
                            ownUpd.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
                            ownUpd.lpvTypeSpecificParams = &cf;
                            hr = oEffSetParams(targetCF->eff, &ownUpd, DIEP_DIRECTION | DIEP_GAIN | DIEP_TYPESPECIFICPARAMS | DIEP_NORESTART);
                        }
                    } else {
                        targetCF = nullptr;
                    }
                }
            } else if (!targetCF->started && oEffStart) {
                HRESULT hrSt = oEffStart(cfEff, 1, 0);
                targetCF->started = SUCCEEDED(hrSt);
            } else if (!pausedNow && targetCF->isOwnCreated && (nowMs - curTd->lastStatusCheckMs >= 250.0)) {
                curTd->lastStatusCheckMs = nowMs;
                DWORD effStatus = 0;
                if (SUCCEEDED(cfEff->GetEffectStatus(&effStatus)) && (effStatus & DIEGES_PLAYING) == 0 && oEffStart) {
                    HRESULT hrSt = oEffStart(cfEff, 1, 0);
                    targetCF->started = SUCCEEDED(hrSt);
                    static double s_lastRestartLogMs = 0.0;
                    if (nowMs - s_lastRestartLogMs >= 2000.0) {
                        s_lastRestartLogMs = nowMs;
                        char rbuf[128];
                        std::snprintf(rbuf, sizeof(rbuf), "[DINPUT_HOOK] Restarted stopped CF effect (status=0x%lX startHr=0x%08X)",
                                      static_cast<unsigned long>(effStatus), static_cast<unsigned int>(hrSt));
                        log_file_line(rbuf, true);
                    }
                }
            }
        }

        bool ffbReadyNow = SUCCEEDED(hr) && targetCF && targetCF->started;
        if (ffbReadyNow) {
            static bool s_loggedActive = false;
            if (!s_loggedActive) {
                s_loggedActive = true;
                char abuf[160];
                std::snprintf(abuf, sizeof(abuf), "[DINPUT_HOOK] Pure FFB active (dev=0x%p isOwn=%d effects=%zu)",
                              reinterpret_cast<void*>(curDev), targetCF->isOwnCreated ? 1 : 0, g_effects.size());
                log_file_line(abuf, true);
            }
        }
        g_tel.dbg_ffb_ready.store(ffbReadyNow, std::memory_order_relaxed);
    } else {
        g_tel.dbg_ffb_ready.store(false, std::memory_order_relaxed);
    }

    LeaveCriticalSection(&g_diCs);
}

void update_steer_sample_locked(TrackedDevice& td, IDirectInputDevice8W* dev, int rawX) {
    if (!td.hasRange) {
        DIPROPRANGE dpr{};
        dpr.diph.dwSize       = sizeof(DIPROPRANGE);
        dpr.diph.dwHeaderSize = sizeof(DIPROPHEADER);
        dpr.diph.dwObj        = td.xAxisOfs;
        dpr.diph.dwHow        = DIPH_BYOFFSET;
        HRESULT hrProp = E_FAIL;
        {
            ScopedDiCall diGuard;
            hrProp = dev->GetProperty(DIPROP_RANGE, &dpr.diph);
        }
        if (SUCCEEDED(hrProp) && dpr.lMax > dpr.lMin) {
            td.rangeMin = dpr.lMin;
            td.rangeMax = dpr.lMax;
        }
        td.hasRange = true;
    }

    double mid  = 0.5 * (static_cast<double>(td.rangeMin) + static_cast<double>(td.rangeMax));
    double half = 0.5 * (static_cast<double>(td.rangeMax) - static_cast<double>(td.rangeMin));
    float norm  = (half > 1.0) ? static_cast<float>((static_cast<double>(rawX) - mid) / half) : 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    if (norm < -1.0f) norm = -1.0f;
    g_tel.dbg_raw_steer_norm.store(norm, std::memory_order_relaxed);

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (!td.hasLastLX) {
        td.estPos    = norm;
        td.velSmooth = 0.0f;
    } else if (g_qpcFreq.QuadPart > 0) {
        double dt = static_cast<double>(now.QuadPart - td.lastVelQpc.QuadPart) / static_cast<double>(g_qpcFreq.QuadPart);
        if (dt >= 0.15) {
            td.estPos    = norm;
            td.velSmooth = 0.0f;
        } else if (dt > 0.0004) {
            // Critically damped 2nd-order alpha-beta tracking observer (f_n = 28 Hz -> omega = 175.9 rad/s):
            // ~3 ms tracking lag vs 12 ms EMA, with -40 dB/dec quantization grit rejection at 500 Hz!
            float dtF   = static_cast<float>(dt);
            float xPred = td.estPos + td.velSmooth * dtF;
            float err   = norm - xPred;
            float lam   = static_cast<float>(std::exp(-175.9 * dt));
            float alpha = 1.0f - lam * lam;
            float beta  = (1.0f - lam) * (1.0f - lam);
            td.estPos    = xPred + alpha * err;
            td.velSmooth += (beta / dtF) * err;
            if (td.velSmooth >  25.0f) td.velSmooth =  25.0f;
            if (td.velSmooth < -25.0f) td.velSmooth = -25.0f;
            g_tel.dbg_raw_steer_vel.store(td.velSmooth, std::memory_order_relaxed);
            g_tel.dbg_raw_steer_vel_car.store(static_cast<float>(td.inputAxisSign) * td.velSmooth, std::memory_order_relaxed);
        }
    }
    td.lastLX     = rawX;
    td.lastNorm   = norm;
    td.hasLastLX  = true;
    td.lastVelQpc = now;

    // Log first live DI axis reading so we always know DIJOFS_X is flowing cleanly
    static bool s_loggedFirstSample = false;
    if (!s_loggedFirstSample) {
        s_loggedFirstSample = true;
        char sbuf[144];
        std::snprintf(sbuf, sizeof(sbuf), "[DINPUT_HOOK] First DI axis sample: rawX=%d range=[%ld..%ld] norm=%.3f",
                      rawX, static_cast<long>(td.rangeMin), static_cast<long>(td.rangeMax), norm);
        log_file_line(sbuf, true);
    }

    // Calibrate raw DI input axis sign vs SCS steering (+ = left) ONLY for velocity orientation; NEVER invert FFB motor polarity!
    float scsStr = g_tel.steer.load(std::memory_order_relaxed);
    if (std::fabs(norm) > 0.015f && std::fabs(scsStr) > 0.012f) {
        int observedInputSign = ((norm * scsStr) >= 0.0f) ? 1 : -1;
        if (observedInputSign != td.inputAxisSign) {
            if (++td.axisSignVotes >= 3) {
                td.inputAxisSign    = observedInputSign;
                td.axisSignVotes    = 0;
                td.steerMatchStreak = 0;
            }
        } else {
            td.axisSignVotes = 0;
            if (td.steerMatchStreak < 100) ++td.steerMatchStreak;
        }
        if (td.steerMatchStreak >= 2) {
            g_tel.dbg_di_axis_verified.store(true, std::memory_order_relaxed);
        }
        if (!td.loggedAxisSign) {
            td.loggedAxisSign = true;
            char ab[128];
            std::snprintf(ab, sizeof(ab), "[DINPUT_HOOK] Input axis sign calibrated: inputSign=%d ffbSign=%d (diNorm=%.2f scsStr=%.2f)",
                          td.inputAxisSign, g_tel.dbg_di_axis_sign.load(std::memory_order_relaxed), norm, scsStr);
            log_file_line(ab, true);
        }
    }
}

// Track raw steering velocity & 128 wheel buttons from buffered GetDeviceData (handles both drain & DIGDD_PEEK via dwSequence dedup)
void inspect_device_data(IDirectInputDevice8W* dev, DWORD cbObj, LPDIDEVICEOBJECTDATA rgdod, DWORD count, DWORD flags) {
    if (!rgdod || count == 0 || cbObj < sizeof(DIDEVICEOBJECTDATA)) return;
    if (g_stopDi.load(std::memory_order_acquire) || !g_diCsReady.load(std::memory_order_acquire)) return;

    EnterCriticalSection(&g_diCs);
    if (g_stopDi.load(std::memory_order_acquire)) {
        LeaveCriticalSection(&g_diCs);
        return;
    }
    TrackedDevice* td = ensure_device_tracked_locked(dev);
    if (td && !td->isKeyboard) {
        td->isAcquired = true;
        td->everAcquiredByGame = true;
        if ((td->isWheel || td->hasFfbCaps || td->isDrivingDev) && !td->loggedDataInspect) {
            td->loggedDataInspect = true;
            const auto* firstObj = reinterpret_cast<const DIDEVICEOBJECTDATA*>(rgdod);
            char dbuf[160];
            std::snprintf(dbuf, sizeof(dbuf),
                          "[DINPUT_HOOK] Wheel GetDeviceData dev=0x%p flags=0x%lX cbObj=%lu cnt=%lu ofs0=0x%lX xOfs=0x%lX",
                          reinterpret_cast<void*>(dev), static_cast<unsigned long>(flags),
                          static_cast<unsigned long>(cbObj), static_cast<unsigned long>(count),
                          static_cast<unsigned long>(firstObj->dwOfs), static_cast<unsigned long>(td->xAxisOfs));
            log_file_line(dbuf, true);
        }
        bool  hasAxisSample = false;
        int   lastAxisSample = 0;
        bool  hadPrevSeq = td->hasLastDiSeq;
        DWORD prevSeq    = td->lastDiSeq;
        DWORD maxSeq     = prevSeq;
        bool  sawNewSeq  = false;
        constexpr DWORD kBtnBase = sizeof(LONG) * 8 + sizeof(DWORD) * 4; // 48 == offsetof(DIJOYSTATE/2, rgbButtons)
        for (DWORD i = 0; i < count; ++i) {
            const auto* obj = reinterpret_cast<const DIDEVICEOBJECTDATA*>(
                reinterpret_cast<const uint8_t*>(rgdod) + static_cast<size_t>(i) * cbObj);
            if (hadPrevSeq && static_cast<LONG>(obj->dwSequence - prevSeq) <= 0) {
                continue;
            }
            if (!sawNewSeq || static_cast<LONG>(obj->dwSequence - maxSeq) > 0) {
                maxSeq    = obj->dwSequence;
                sawNewSeq = true;
            }
            if ((td->isWheel || td->hasFfbCaps || td->isDrivingDev) && obj->dwOfs == td->xAxisOfs) {
                lastAxisSample = static_cast<int>(static_cast<LONG>(obj->dwData));
                hasAxisSample  = true;
            } else if (!td->hasCustomFormat && obj->dwOfs >= kBtnBase && obj->dwOfs < kBtnBase + 128) {
                int btnIdx = static_cast<int>(obj->dwOfs - kBtnBase);
                int btnNum = btnIdx + 1;
                uint8_t bit = static_cast<uint8_t>(1u << (btnIdx & 7));
                if (obj->dwData & 0x80) {
                    bool wasDown = (td->prevBtnMask[btnIdx >> 3] & bit) != 0;
                    td->prevBtnMask[btnIdx >> 3] |= bit;
                    if (!wasDown) {
                        td->lastBtn = btnNum;
                        g_tel.dbg_last_wheel_btn.store(btnNum, std::memory_order_relaxed);
                        g_tel.last_di_joy_btn.store(btnNum, std::memory_order_relaxed);
                        g_tel.last_di_joy_dev.store(dev, std::memory_order_relaxed);
                        g_tel.last_di_joy_btn_ms.store(GetTickCount64(), std::memory_order_release);
                        g_tel.wheel_btn_seq.fetch_add(1, std::memory_order_release);
                    }
                } else {
                    td->prevBtnMask[btnIdx >> 3] &= static_cast<uint8_t>(~bit);
                    if (td->lastBtn == btnNum) {
                        td->lastBtn = 0;
                        g_tel.dbg_last_wheel_btn.store(0, std::memory_order_relaxed);
                    }
                }
            }
        }
        if (sawNewSeq) {
            td->lastDiSeq    = maxSeq;
            td->hasLastDiSeq = true;
        }
        // Sample steering velocity ONCE per batch using final axis position so multi-packet bursts don't create sub-ms dt spikes
        if (hasAxisSample) {
            update_steer_sample_locked(*td, dev, lastAxisSample);
        }
    }
    LeaveCriticalSection(&g_diCs);
}

// Track raw steering velocity & 128 wheel buttons from DIJOYSTATE / DIJOYSTATE2 / custom DataFormat
void inspect_device_state(IDirectInputDevice8W* dev, DWORD cbData, LPVOID lpvData) {
    if (!lpvData || cbData < sizeof(LONG)) return;
    if (g_stopDi.load(std::memory_order_acquire) || !g_diCsReady.load(std::memory_order_acquire)) return;

    EnterCriticalSection(&g_diCs);
    if (g_stopDi.load(std::memory_order_acquire)) {
        LeaveCriticalSection(&g_diCs);
        return;
    }
    if (TrackedDevice* td = ensure_device_tracked_locked(dev)) {
        if (!td->isKeyboard) {
            td->isAcquired = true;
            td->everAcquiredByGame = true;
            const uint8_t* bytes = reinterpret_cast<const uint8_t*>(lpvData);
            if (!td->hasCustomFormat && cbData >= sizeof(DIJOYSTATE)) {
                auto* js = reinterpret_cast<const DIJOYSTATE*>(lpvData);
                int maxBtns = (cbData >= sizeof(DIJOYSTATE2)) ? 128 : 32;
                const BYTE* btns = (cbData >= sizeof(DIJOYSTATE2))
                                 ? reinterpret_cast<const DIJOYSTATE2*>(lpvData)->rgbButtons
                                 : js->rgbButtons;
                int risingBtn = 0;
                int anyDown   = 0;
                for (int i = 0; i < maxBtns; ++i) {
                    bool nowDown = (btns[i] & 0x80) != 0;
                    uint8_t bit  = static_cast<uint8_t>(1u << (i & 7));
                    bool wasDown = (td->prevBtnMask[i >> 3] & bit) != 0;
                    if (nowDown) {
                        td->prevBtnMask[i >> 3] |= bit;
                        if (anyDown == 0) anyDown = i + 1;
                        if (td->hasBtnState && !wasDown && risingBtn == 0) {
                            risingBtn = i + 1;
                        }
                    } else {
                        td->prevBtnMask[i >> 3] &= static_cast<uint8_t>(~bit);
                    }
                }
                td->hasBtnState = true;
                if (risingBtn > 0) {
                    td->lastBtn = risingBtn;
                    g_tel.dbg_last_wheel_btn.store(risingBtn, std::memory_order_relaxed);
                    g_tel.last_di_joy_btn.store(risingBtn, std::memory_order_relaxed);
                    g_tel.last_di_joy_dev.store(dev, std::memory_order_relaxed);
                    g_tel.last_di_joy_btn_ms.store(GetTickCount64(), std::memory_order_release);
                    g_tel.wheel_btn_seq.fetch_add(1, std::memory_order_release);
                } else if (anyDown == 0 && td->lastBtn != 0) {
                    td->lastBtn = 0;
                    g_tel.dbg_last_wheel_btn.store(0, std::memory_order_relaxed);
                }
            }
            if ((td->isWheel || td->hasFfbCaps || td->isDrivingDev) && cbData >= td->xAxisOfs + sizeof(LONG)) {
                LONG rawX = *reinterpret_cast<const LONG*>(bytes + td->xAxisOfs);
                update_steer_sample_locked(*td, dev, static_cast<int>(rawX));
            }
        }
    }
    LeaveCriticalSection(&g_diCs);
}

// =============================================================================
// Hooked IDirectInputEffect vtable methods
// =============================================================================
ULONG STDMETHODCALLTYPE hkEffRelease(IDirectInputEffect* eff) {
    ULONG ref = oEffRelease ? oEffRelease(eff) : 0;
    if (ref == 0) {
        remove_released_object(eff);
    }
    return ref;
}

HRESULT STDMETHODCALLTYPE hkEffSetParams(IDirectInputEffect* eff, LPCDIEFFECT peff, DWORD flags) {
    if (in_our_di_call() || !oEffSetParams) {
        return oEffSetParams ? oEffSetParams(eff, peff, flags) : DI_OK;
    }

    bool overrideOn    = should_override_ffb();
    bool blockGameCall = false;
    if (g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_diCs);
        if (!g_stopDi.load(std::memory_order_acquire)) {
            if (CachedEffect* ce = find_effect(eff)) {
                deep_copy_dieffect(*ce, peff, flags);
                if (overrideOn && !ce->isOwnCreated) {
                    // Keep ETS2 baseline params cached in memory, NEVER forward updates/restarts to driver
                    ce->suppressed = true;
                    blockGameCall  = true;
                } else if (ce->isOwnCreated) {
                    blockGameCall = true;
                }
            }
        }
        LeaveCriticalSection(&g_diCs);
    }

    if (blockGameCall) {
        return DI_OK;
    }
    return oEffSetParams(eff, peff, flags);
}

HRESULT STDMETHODCALLTYPE hkEffStart(IDirectInputEffect* eff, DWORD iterations, DWORD flags) {
    if (in_our_di_call() || !oEffStart) return oEffStart ? oEffStart(eff, iterations, flags) : DI_OK;
    bool block = false;
    bool overrideOn = should_override_ffb();
    if (g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_diCs);
        if (!g_stopDi.load(std::memory_order_acquire)) {
            if (CachedEffect* ce = find_effect(eff)) {
                ce->started = true;
                if (overrideOn && !ce->isOwnCreated) {
                    ce->suppressed = true;
                    block = true;
                }
            }
        }
        LeaveCriticalSection(&g_diCs);
    }
    if (block) return DI_OK;
    return oEffStart(eff, iterations, flags);
}

HRESULT STDMETHODCALLTYPE hkEffStop(IDirectInputEffect* eff) {
    if (!in_our_di_call() && g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_diCs);
        if (!g_stopDi.load(std::memory_order_acquire)) {
            if (CachedEffect* ce = find_effect(eff)) ce->started = false;
        }
        LeaveCriticalSection(&g_diCs);
    }
    return oEffStop ? oEffStop(eff) : DI_OK;
}

HRESULT STDMETHODCALLTYPE hkEffUnload(IDirectInputEffect* eff) {
    if (!in_our_di_call() && g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_diCs);
        if (!g_stopDi.load(std::memory_order_acquire)) {
            if (CachedEffect* ce = find_effect(eff)) ce->started = false;
        }
        LeaveCriticalSection(&g_diCs);
    }
    return oEffUnload ? oEffUnload(eff) : DI_OK;
}

void hook_effect_vtable(IDirectInputEffect* eff) {
    if (!eff || g_diEffVtableHooked.load(std::memory_order_acquire)) return;
    void** vt = *reinterpret_cast<void***>(eff);
    if (!vt) return;

    g_vEffRel    = vt[2];
    g_vEffSetP   = vt[6];
    g_vEffStart  = vt[7];
    g_vEffStop   = vt[8];
    g_vEffUnload = vt[11];

    // dinput8.dll shares CCommon::Release across IDirectInputDevice8::Release & IDirectInputEffect::Release!
    if (g_vEffRel == g_vDevRel && oDevRelease) {
        oEffRelease = reinterpret_cast<EffReleaseFn>(oDevRelease);
    } else {
        MH_STATUS stRel = MH_CreateHook(g_vEffRel, reinterpret_cast<void*>(&hkEffRelease), reinterpret_cast<void**>(&oEffRelease));
        if (stRel == MH_OK || stRel == MH_ERROR_ALREADY_CREATED) {
            MH_EnableHook(g_vEffRel);
        } else {
            log_file_line("[DINPUT_HOOK] WARN: EffRelease hook failed", true);
        }
    }

    auto hook_method = [](void* target, void* detour, void** orig, const char* name) {
        MH_STATUS st = MH_CreateHook(target, detour, orig);
        if (st == MH_OK || st == MH_ERROR_ALREADY_CREATED) {
            MH_EnableHook(target);
        } else {
            char eb[96];
            std::snprintf(eb, sizeof(eb), "[DINPUT_HOOK] WARN: %s hook failed (%d)", name, static_cast<int>(st));
            log_file_line(eb, true);
        }
    };

    hook_method(g_vEffSetP,   reinterpret_cast<void*>(&hkEffSetParams), reinterpret_cast<void**>(&oEffSetParams), "EffSetParams");
    hook_method(g_vEffStart,  reinterpret_cast<void*>(&hkEffStart),     reinterpret_cast<void**>(&oEffStart),     "EffStart");
    hook_method(g_vEffStop,   reinterpret_cast<void*>(&hkEffStop),      reinterpret_cast<void**>(&oEffStop),      "EffStop");
    hook_method(g_vEffUnload, reinterpret_cast<void*>(&hkEffUnload),    reinterpret_cast<void**>(&oEffUnload),    "EffUnload");

    g_diEffVtableHooked.store(true, std::memory_order_release);
    log_file_line("[DINPUT_HOOK] IDirectInputEffect vtable hooks active", true);
}

// =============================================================================
// Hooked IDirectInputDevice8 vtable methods
// =============================================================================
ULONG STDMETHODCALLTYPE hkDevRelease(IDirectInputDevice8W* dev) {
    ULONG ref = oDevRelease ? oDevRelease(dev) : 0;
    if (ref == 0) {
        remove_released_object(dev);
    }
    return ref;
}

HRESULT STDMETHODCALLTYPE hkDevAcquire(IDirectInputDevice8W* dev) {
    HRESULT hr = oDevAcquire ? oDevAcquire(dev) : DI_OK;
    if (!in_our_di_call() && !g_stopDi.load(std::memory_order_acquire) && g_diCsReady.load(std::memory_order_acquire)) {
        bool doReset = false;
        EnterCriticalSection(&g_diCs);
        if (!g_stopDi.load(std::memory_order_acquire)) {
            if (TrackedDevice* td = find_device_locked(dev)) {
                bool isWheel = td->hasFfbCaps || td->isWheel;
                if (hr == DI_OK || hr == S_FALSE) {
                    bool wasAcq = td->isAcquired;
                    td->isAcquired = true;
                    td->everAcquiredByGame = true;
                    if (hr == DI_OK && isWheel) {
                        // DirectInput unloads/stops FFB effects across Unacquire/Acquire transitions
                        mark_dev_own_effects_stopped_locked(dev);
                        if (!wasAcq) doReset = true;
                    }
                } else if (isWheel) {
                    td->isAcquired = false;
                    static DWORD s_lastFailTick = 0;
                    DWORD nowTick = GetTickCount();
                    if (nowTick - s_lastFailTick >= 2000) {
                        s_lastFailTick = nowTick;
                        char abuf[128];
                        std::snprintf(abuf, sizeof(abuf), "[DINPUT_HOOK] Acquire failed dev=0x%p hr=0x%08X",
                                      reinterpret_cast<void*>(dev), static_cast<unsigned int>(hr));
                        log_file_line(abuf, true);
                    }
                }
            }
        }
        LeaveCriticalSection(&g_diCs);
        if (doReset) {
            reset_fade_in();
            g_needSyncAllEffects.store(true, std::memory_order_relaxed);
        }
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkDevUnacquire(IDirectInputDevice8W* dev) {
    if (!in_our_di_call() && g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_diCs);
        if (TrackedDevice* td = find_device_locked(dev)) {
            td->isAcquired = false;
            mark_dev_own_effects_stopped_locked(dev);
        }
        LeaveCriticalSection(&g_diCs);
    }
    return oDevUnacquire ? oDevUnacquire(dev) : DI_OK;
}

HRESULT STDMETHODCALLTYPE hkDevSetCoopLevel(IDirectInputDevice8W* dev, HWND hwnd, DWORD flags) {
    HRESULT hr = oDevSetCoopLevel ? oDevSetCoopLevel(dev, hwnd, flags) : DI_OK;
    if (!in_our_di_call() && g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_diCs);
        if (TrackedDevice* td = find_device_locked(dev)) {
            if (td->hasFfbCaps || td->isWheel || td->isDrivingDev) {
                mark_dev_own_effects_stopped_locked(dev);
                char cbuf[160];
                std::snprintf(cbuf, sizeof(cbuf), "[DINPUT_HOOK] SetCooperativeLevel dev=0x%p flags=0x%lX hr=0x%08X",
                              reinterpret_cast<void*>(dev), static_cast<unsigned long>(flags), static_cast<unsigned int>(hr));
                log_file_line(cbuf, true);
            }
        }
        LeaveCriticalSection(&g_diCs);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkDevPoll(IDirectInputDevice8W* dev) {
    HRESULT hr = oDevPoll ? oDevPoll(dev) : DI_OK;
    if (!in_our_di_call() && !g_stopDi.load(std::memory_order_acquire)) {
        bool acquiredOk = SUCCEEDED(hr);
        if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
            bool canAutoAcquire = false;
            if (g_diCsReady.load(std::memory_order_acquire)) {
                EnterCriticalSection(&g_diCs);
                if (TrackedDevice* td = find_device_locked(dev)) {
                    td->isAcquired = false;
                    bool isWheel = td->hasFfbCaps || td->isWheel;
                    canAutoAcquire = isWheel && (!td->createdAfterHook || td->everAcquiredByGame);
                }
                LeaveCriticalSection(&g_diCs);
            }
            if (canAutoAcquire && oDevAcquire) {
                HRESULT hrAcq = E_FAIL;
                {
                    ScopedDiCall diGuard;
                    hrAcq = oDevAcquire(dev);
                }
                if (hrAcq == DI_OK || hrAcq == S_FALSE) {
                    acquiredOk = true;
                    if (g_diCsReady.load(std::memory_order_acquire)) {
                        EnterCriticalSection(&g_diCs);
                        if (TrackedDevice* td = find_device_locked(dev)) td->isAcquired = true;
                        if (hrAcq == DI_OK) mark_dev_own_effects_stopped_locked(dev);
                        LeaveCriticalSection(&g_diCs);
                    }
                    if (hrAcq == DI_OK) {
                        reset_fade_in();
                        g_needSyncAllEffects.store(true, std::memory_order_relaxed);
                    }
                }
            }
        }
        if (acquiredOk) {
            send_pure_ffb_on_input_thread(dev);
        }
    }
    return hr;
}

void query_di_dev_flags(IDirectInputDevice8W* dev, bool& outIsKbd, bool& outCustomFmt) {
    outIsKbd = false;
    outCustomFmt = false;
    if (!g_diCsReady.load(std::memory_order_acquire)) return;
    EnterCriticalSection(&g_diCs);
    for (const auto& d : g_devices) {
        if (d.dev == dev) {
            outIsKbd = d.isKeyboard;
            outCustomFmt = d.hasCustomFormat;
            break;
        }
    }
    LeaveCriticalSection(&g_diCs);
}

inline void trigger_downshift_block_fx() {
    g_tel.downshift_blocked_fx.store(true, std::memory_order_relaxed);
    g_tel.overrev_protect_until_ms.store(GetTickCount64() + 950ULL, std::memory_order_relaxed);
}

// Filters DI buffered events while passing key/button releases (0x00) through so inputs never stick.
void filter_di_keydown_events(DWORD cbObj, LPDIDEVICEOBJECTDATA rgdod, LPDWORD pdwInOut, DWORD flags,
                              DWORD targetOfs, bool dropAllKeyDown)
{
    if (!rgdod || cbObj < sizeof(DIDEVICEOBJECTDATA) || !pdwInOut || *pdwInOut == 0) return;
    DWORD keep = 0;
    uint8_t* base = reinterpret_cast<uint8_t*>(rgdod);
    for (DWORD i = 0; i < *pdwInOut; ++i) {
        const auto* src = reinterpret_cast<const DIDEVICEOBJECTDATA*>(base + static_cast<size_t>(i) * cbObj);
        bool isDown = (src->dwData & 0x80) != 0;
        if (isDown && (dropAllKeyDown || src->dwOfs == targetOfs)) {
            if (!dropAllKeyDown && (flags & DIGDD_PEEK) == 0) trigger_downshift_block_fx();
            continue;
        }
        if (keep != i) std::memmove(base + static_cast<size_t>(keep) * cbObj, src, cbObj);
        ++keep;
    }
    *pdwInOut = keep;
}

HRESULT STDMETHODCALLTYPE hkDevGetDeviceState(IDirectInputDevice8W* dev, DWORD cbData, LPVOID lpvData) {
    HRESULT hr = oDevGetDeviceState ? oDevGetDeviceState(dev, cbData, lpvData) : DI_OK;
    if (SUCCEEDED(hr) && !in_our_di_call() && !g_stopDi.load(std::memory_order_acquire)) {
        bool isKbd = false, hasCustomFmt = false;
        query_di_dev_flags(dev, isKbd, hasCustomFmt);
        if (isKbd) {
            if (g_tel.block_di_keyboard.load(std::memory_order_relaxed) && lpvData && cbData > 0) {
                std::memset(lpvData, 0, cbData);
            } else if (lpvData && cbData >= 256) {
                auto* keys = reinterpret_cast<BYTE*>(lpvData);
                static uint8_t s_prevKbdKeys[256] = {};
                static std::atomic<bool> s_prevBlockedDik{false};
                for (int k = 1; k < 256; ++k) {
                    bool isDown  = (keys[k] & 0x80) != 0;
                    bool wasDown = (s_prevKbdKeys[k] != 0);
                    s_prevKbdKeys[k] = isDown ? 1 : 0;
                    if (isDown && !wasDown && k != 0x01) { // ignore DIK_ESCAPE
                        g_tel.last_di_kbd_ofs.store(k, std::memory_order_relaxed);
                        g_tel.last_di_kbd_ms.store(GetTickCount64(), std::memory_order_release);
                    }
                }
                if (g_tel.block_shift_down.load(std::memory_order_relaxed) && !g_tel.paused.load(std::memory_order_relaxed)) {
                    int targetDik = g_tel.active_seq_down_dik.load(std::memory_order_relaxed);
                    bool downNow = (targetDik >= 1 && targetDik < static_cast<int>(cbData) && (keys[targetDik] & 0x80) != 0);
                    if (downNow) {
                        if (!s_prevBlockedDik.exchange(true, std::memory_order_relaxed)) trigger_downshift_block_fx();
                        keys[targetDik] &= static_cast<BYTE>(~0x80);
                    } else {
                        s_prevBlockedDik.store(false, std::memory_order_relaxed);
                    }
                } else {
                    s_prevBlockedDik.store(false, std::memory_order_relaxed);
                }
            }
            return hr;
        }
        inspect_device_state(dev, cbData, lpvData);
        static std::atomic<bool>  s_prevJoyBlockedBtn{false};
        static std::atomic<void*> s_blockedJoyDev{nullptr};
        void* targetDev = g_tel.active_seq_down_dev.load(std::memory_order_relaxed);
        bool devMatches = (targetDev == nullptr || targetDev == dev);
        if (!hasCustomFmt && devMatches && lpvData &&
            g_tel.block_shift_down.load(std::memory_order_relaxed) && !g_tel.paused.load(std::memory_order_relaxed))
        {
            int targetBtn = g_tel.active_seq_down_btn.load(std::memory_order_relaxed);
            int maxBtns = (cbData >= sizeof(DIJOYSTATE2)) ? 128 : ((cbData >= sizeof(DIJOYSTATE)) ? 32 : 0);
            if (targetBtn >= 1 && targetBtn <= maxBtns) {
                BYTE* btns = (cbData >= sizeof(DIJOYSTATE2))
                           ? reinterpret_cast<DIJOYSTATE2*>(lpvData)->rgbButtons
                           : reinterpret_cast<DIJOYSTATE*>(lpvData)->rgbButtons;
                if ((btns[targetBtn - 1] & 0x80) != 0) {
                    s_blockedJoyDev.store(dev, std::memory_order_relaxed);
                    if (!s_prevJoyBlockedBtn.exchange(true, std::memory_order_relaxed)) {
                        trigger_downshift_block_fx();
                    }
                    btns[targetBtn - 1] &= static_cast<BYTE>(~0x80);
                } else if (dev == s_blockedJoyDev.load(std::memory_order_relaxed)) {
                    s_prevJoyBlockedBtn.store(false, std::memory_order_relaxed);
                }
            }
        } else if (!g_tel.block_shift_down.load(std::memory_order_relaxed) || dev == s_blockedJoyDev.load(std::memory_order_relaxed)) {
            s_prevJoyBlockedBtn.store(false, std::memory_order_relaxed);
        }
        send_pure_ffb_on_input_thread(dev);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkDevGetDeviceData(IDirectInputDevice8W* dev, DWORD cbObj, LPDIDEVICEOBJECTDATA rgdod, LPDWORD pdwInOut, DWORD flags) {
    HRESULT hr = oDevGetDeviceData ? oDevGetDeviceData(dev, cbObj, rgdod, pdwInOut, flags) : DI_OK;
    if (SUCCEEDED(hr) && !in_our_di_call() && !g_stopDi.load(std::memory_order_acquire)) {
        bool isKbd = false, hasCustomFmt = false;
        query_di_dev_flags(dev, isKbd, hasCustomFmt);
        if (isKbd) {
            if (!g_tel.block_di_keyboard.load(std::memory_order_relaxed) && (flags & DIGDD_PEEK) == 0 &&
                rgdod && cbObj >= sizeof(DIDEVICEOBJECTDATA) && pdwInOut && *pdwInOut > 0)
            {
                const uint8_t* base = reinterpret_cast<const uint8_t*>(rgdod);
                for (DWORD i = 0; i < *pdwInOut; ++i) {
                    const auto* src = reinterpret_cast<const DIDEVICEOBJECTDATA*>(base + static_cast<size_t>(i) * cbObj);
                    if ((src->dwData & 0x80) != 0 && src->dwOfs >= 1 && src->dwOfs < 256 && src->dwOfs != 0x01) {
                        g_tel.last_di_kbd_ofs.store(static_cast<int>(src->dwOfs), std::memory_order_relaxed);
                        g_tel.last_di_kbd_ms.store(GetTickCount64(), std::memory_order_release);
                    }
                }
            }
            if (g_tel.block_di_keyboard.load(std::memory_order_relaxed)) {
                filter_di_keydown_events(cbObj, rgdod, pdwInOut, flags, 0, true);
            } else if (g_tel.block_shift_down.load(std::memory_order_relaxed) && !g_tel.paused.load(std::memory_order_relaxed)) {
                int targetDik = g_tel.active_seq_down_dik.load(std::memory_order_relaxed);
                if (targetDik > 0) {
                    filter_di_keydown_events(cbObj, rgdod, pdwInOut, flags, static_cast<DWORD>(targetDik), false);
                }
            }
            return hr;
        }
        if (pdwInOut && *pdwInOut > 0 && rgdod) {
            inspect_device_data(dev, cbObj, rgdod, *pdwInOut, flags);
        }
        void* targetDev = g_tel.active_seq_down_dev.load(std::memory_order_relaxed);
        bool devMatches = (targetDev == nullptr || targetDev == dev);
        if (!hasCustomFmt && devMatches &&
            g_tel.block_shift_down.load(std::memory_order_relaxed) && !g_tel.paused.load(std::memory_order_relaxed))
        {
            int targetBtn = g_tel.active_seq_down_btn.load(std::memory_order_relaxed);
            if (targetBtn >= 1 && targetBtn <= 128) {
                constexpr DWORD kBtnBase = sizeof(LONG) * 8 + sizeof(DWORD) * 4;
                filter_di_keydown_events(cbObj, rgdod, pdwInOut, flags, kBtnBase + static_cast<DWORD>(targetBtn - 1), false);
            }
        }
        send_pure_ffb_on_input_thread(dev);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkDevCreateEffect(IDirectInputDevice8W* dev, REFGUID rguid, LPCDIEFFECT lpeff, LPDIRECTINPUTEFFECT* ppdeff, LPUNKNOWN pUnk) {
    if (in_our_di_call() || !oDevCreateEffect) {
        return oDevCreateEffect ? oDevCreateEffect(dev, rguid, lpeff, ppdeff, pUnk) : E_FAIL;
    }

    HRESULT hr = oDevCreateEffect(dev, rguid, lpeff, ppdeff, pUnk);
    if (SUCCEEDED(hr) && ppdeff && *ppdeff) {
        hook_effect_vtable(*ppdeff);

        CachedEffect ce{};
        ce.eff = *ppdeff;
        ce.dev = dev;
        ce.guid = rguid;
        ce.isConstForce = (std::memcmp(&rguid, &kGUID_ConstForce, sizeof(GUID)) == 0);
        ce.started = false;
        if (lpeff) deep_copy_dieffect(ce, lpeff, DIEP_ALLPARAMS);

        size_t totalEff = 0;
        if (g_diCsReady.load(std::memory_order_acquire) && !g_stopDi.load(std::memory_order_acquire)) {
            EnterCriticalSection(&g_diCs);
            for (auto& d : g_devices) {
                if (d.dev == dev) { d.hasFfbCaps = true; d.isWheel = true; }
            }
            for (size_t i = g_effects.size(); i > 0; --i) {
                if (g_effects[i - 1].eff == *ppdeff) {
                    g_effects.erase(g_effects.begin() + (i - 1));
                }
            }
            g_effects.push_back(ce);
            totalEff = g_effects.size();
            if (should_override_ffb()) {
                ScopedDiCall diGuard;
                mute_game_effect_locked(g_effects.back());
            }
            LeaveCriticalSection(&g_diCs);
        }

        DWORD fl   = lpeff ? lpeff->dwFlags : 0;
        DWORD cAx  = lpeff ? lpeff->cAxes : 0;
        DWORD ax0  = (lpeff && lpeff->rgdwAxes && cAx > 0) ? lpeff->rgdwAxes[0] : 0;
        LONG  dir0 = (lpeff && lpeff->rglDirection && cAx > 0) ? lpeff->rglDirection[0] : 0;
        char buf[208];
        std::snprintf(buf, sizeof(buf),
                      "[DINPUT_HOOK] CreateEffect captured (dev=0x%p isCF=%d flags=0x%lX cAxes=%lu ax0=0x%lX dir0=%ld totalEffects=%zu)",
                      reinterpret_cast<void*>(dev), ce.isConstForce ? 1 : 0, static_cast<unsigned long>(fl),
                      static_cast<unsigned long>(cAx), static_cast<unsigned long>(ax0),
                      static_cast<long>(dir0), totalEff);
        log_file_line(buf, true);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkDevSetDataFormat(IDirectInputDevice8W* dev, LPCDIDATAFORMAT lpdf) {
    HRESULT hr = oDevSetDataFormat ? oDevSetDataFormat(dev, lpdf) : DI_OK;
    if (SUCCEEDED(hr) && lpdf && !in_our_di_call() && !g_stopDi.load(std::memory_order_acquire) && g_diCsReady.load(std::memory_order_acquire)) {
        DWORD foundXOfs = DIJOFS_X;
        bool  hasX      = false;
        if (lpdf->rgodf && lpdf->dwNumObjs > 0 && lpdf->dwNumObjs < 512) {
            for (DWORD i = 0; i < lpdf->dwNumObjs; ++i) {
                const DIOBJECTDATAFORMAT& obj = lpdf->rgodf[i];
                if (obj.pguid && std::memcmp(obj.pguid, &kGUID_XAxis, sizeof(GUID)) == 0) {
                    foundXOfs = obj.dwOfs;
                    hasX = true;
                    break;
                }
            }
        }
        EnterCriticalSection(&g_diCs);
        if (TrackedDevice* td = ensure_device_tracked_locked(dev)) {
            if (!td->isKeyboard) {
                td->dataFmtSize     = lpdf->dwDataSize;
                td->hasCustomFormat = (lpdf->dwDataSize != sizeof(DIJOYSTATE) && lpdf->dwDataSize != sizeof(DIJOYSTATE2));
                if (hasX) {
                    td->xAxisOfs = foundXOfs;
                    td->hasRange = false;
                }
                char fbuf[160];
                std::snprintf(fbuf, sizeof(fbuf),
                              "[DINPUT_HOOK] SetDataFormat dev=0x%p objs=%lu dataSize=%lu hasX=%d xOfs=0x%lX",
                              reinterpret_cast<void*>(dev), static_cast<unsigned long>(lpdf->dwNumObjs),
                              static_cast<unsigned long>(lpdf->dwDataSize), hasX ? 1 : 0, static_cast<unsigned long>(td->xAxisOfs));
                log_file_line(fbuf, true);
            }
        }
        LeaveCriticalSection(&g_diCs);
    }
    return hr;
}

void hook_device_vtable(IDirectInputDevice8W* dev) {
    if (!dev || g_diDevVtableHooked.load(std::memory_order_acquire)) return;
    void** vt = *reinterpret_cast<void***>(dev);
    if (!vt) return;

    g_vDevRel    = vt[2];
    g_vDevAcq    = vt[7];
    g_vDevUnacq  = vt[8];
    g_vDevState  = vt[9];
    g_vDevData   = vt[10];
    g_vDevSetFmt = vt[11];
    g_vDevCoop   = vt[13];
    g_vDevCrEff  = vt[18];
    g_vDevPoll   = vt[25];

    auto hook_dev = [](void* target, void* detour, void** orig, const char* name) {
        MH_STATUS st = MH_CreateHook(target, detour, orig);
        if (st == MH_OK || st == MH_ERROR_ALREADY_CREATED) {
            MH_STATUS en = MH_EnableHook(target);
            if (en != MH_OK && en != MH_ERROR_ENABLED) {
                char eb[112];
                std::snprintf(eb, sizeof(eb), "[DINPUT_HOOK] WARN: %s enable failed (%d)", name, static_cast<int>(en));
                log_file_line(eb, true);
            }
        } else {
            char eb[112];
            std::snprintf(eb, sizeof(eb), "[DINPUT_HOOK] WARN: %s create failed (%d)", name, static_cast<int>(st));
            log_file_line(eb, true);
        }
    };

    hook_dev(g_vDevRel,    reinterpret_cast<void*>(&hkDevRelease),        reinterpret_cast<void**>(&oDevRelease),        "DevRelease");
    hook_dev(g_vDevAcq,    reinterpret_cast<void*>(&hkDevAcquire),        reinterpret_cast<void**>(&oDevAcquire),        "DevAcquire");
    hook_dev(g_vDevUnacq,  reinterpret_cast<void*>(&hkDevUnacquire),      reinterpret_cast<void**>(&oDevUnacquire),      "DevUnacquire");
    hook_dev(g_vDevState,  reinterpret_cast<void*>(&hkDevGetDeviceState), reinterpret_cast<void**>(&oDevGetDeviceState), "DevGetDeviceState");
    hook_dev(g_vDevData,   reinterpret_cast<void*>(&hkDevGetDeviceData),  reinterpret_cast<void**>(&oDevGetDeviceData),  "DevGetDeviceData");
    hook_dev(g_vDevSetFmt, reinterpret_cast<void*>(&hkDevSetDataFormat),  reinterpret_cast<void**>(&oDevSetDataFormat),  "DevSetDataFormat");
    hook_dev(g_vDevCoop,   reinterpret_cast<void*>(&hkDevSetCoopLevel),   reinterpret_cast<void**>(&oDevSetCoopLevel),   "DevSetCoopLevel");
    hook_dev(g_vDevCrEff,  reinterpret_cast<void*>(&hkDevCreateEffect),   reinterpret_cast<void**>(&oDevCreateEffect),   "DevCreateEffect");
    hook_dev(g_vDevPoll,   reinterpret_cast<void*>(&hkDevPoll),           reinterpret_cast<void**>(&oDevPoll),           "DevPoll");

    g_diDevVtableHooked.store(true, std::memory_order_release);
    log_file_line("[DINPUT_HOOK] IDirectInputDevice8 vtable hooks active", true);
}

// =============================================================================
// IDirectInput8::CreateDevice & DirectInput8Create
// =============================================================================
HRESULT STDMETHODCALLTYPE hkDICreateDevice(IDirectInput8W* di, REFGUID rguid, LPDIRECTINPUTDEVICE8W* lplpDev, LPUNKNOWN pUnk) {
    HRESULT hr = oDICreateDevice ? oDICreateDevice(di, rguid, lplpDev, pUnk) : E_FAIL;
    if (SUCCEEDED(hr) && lplpDev && *lplpDev) {
        bool isMouse = (std::memcmp(&rguid, &kGUID_SysMouse, sizeof(GUID)) == 0);
        bool isKbd   = (std::memcmp(&rguid, &kGUID_SysKeyboard, sizeof(GUID)) == 0);
        if (!isMouse) {
            hook_device_vtable(*lplpDev);

            if (isKbd) {
                if (g_diCsReady.load(std::memory_order_acquire)) {
                    EnterCriticalSection(&g_diCs);
                    bool exists = false;
                    for (const auto& d : g_devices) if (d.dev == *lplpDev) exists = true;
                    if (!exists) {
                        TrackedDevice td{};
                        td.dev = *lplpDev;
                        td.isKeyboard = true;
                        g_devices.push_back(td);
                    }
                    LeaveCriticalSection(&g_diCs);
                }
            } else {
                DIDEVCAPS caps{};
                caps.dwSize = sizeof(DIDEVCAPS);
                bool  hasFfb  = false;
                DWORD devType = 0;
                if (SUCCEEDED((*lplpDev)->GetCapabilities(&caps))) {
                    hasFfb  = (caps.dwFlags & DIDC_FORCEFEEDBACK) != 0;
                    devType = GET_DIDEVICE_TYPE(caps.dwDevType);
                }
                bool addedNew = false;
                if (g_diCsReady.load(std::memory_order_acquire)) {
                    EnterCriticalSection(&g_diCs);
                    bool exists = false;
                    for (const auto& d : g_devices) if (d.dev == *lplpDev) exists = true;
                    if (!exists) {
                        TrackedDevice td{};
                        td.dev              = *lplpDev;
                        td.devType          = devType;
                        td.isDrivingDev     = (devType == DI8DEVTYPE_DRIVING);
                        td.hasFfbCaps       = hasFfb;
                        td.isWheel          = hasFfb;
                        td.createdAfterHook = true;
                        g_devices.push_back(td);
                        addedNew = true;
                    }
                    LeaveCriticalSection(&g_diCs);
                }
                g_tel.dbg_dinput_attached.store(true, std::memory_order_relaxed);

                if (addedNew && hasFfb) {
                    char buf[160];
                    std::snprintf(buf, sizeof(buf), "[DINPUT_HOOK] FFB device attached (type=0x%lX driving=%d devices=%zu)",
                                  static_cast<unsigned long>(devType), (devType == DI8DEVTYPE_DRIVING) ? 1 : 0, g_devices.size());
                    log_file_line(buf, true);
                }
            }
        }
    }
    return hr;
}

HRESULT WINAPI hkDirectInput8Create(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf, LPVOID* ppvOut, LPUNKNOWN punkOuter) {
    HRESULT hr = oDirectInput8Create ? oDirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter) : E_FAIL;
    if (SUCCEEDED(hr) && ppvOut && *ppvOut && !g_vCreateDev) {
        void** vt = *reinterpret_cast<void***>(*ppvOut);
        if (vt && vt[3]) {
            g_vCreateDev = vt[3];
            if (MH_CreateHook(g_vCreateDev, reinterpret_cast<void*>(&hkDICreateDevice), reinterpret_cast<void**>(&oDICreateDevice)) == MH_OK) {
                MH_EnableHook(g_vCreateDev);
                log_file_line("[DINPUT_HOOK] IDirectInput8::CreateDevice hook installed", true);
            }
        }
    }
    return hr;
}

DWORD WINAPI ffb_worker_thread(LPVOID) {
    timeBeginPeriod(1);
    typedef HANDLE (WINAPI* CreateWaitableTimerExWFn)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
    auto pCreateTimerEx = reinterpret_cast<CreateWaitableTimerExWFn>(
        GetProcAddress(GetModuleHandleA("kernel32.dll"), "CreateWaitableTimerExW"));
    HANDLE hTimer = nullptr;
    if (pCreateTimerEx) {
        hTimer = pCreateTimerEx(nullptr, nullptr, 0x00000002u, TIMER_ALL_ACCESS); // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
    }
    if (!hTimer) {
        hTimer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
    }

    while (!g_stopDi.load(std::memory_order_acquire)) {
        IDirectInputDevice8W* dev = g_activeWheelDev.load(std::memory_order_acquire);
        bool active = dev && should_override_ffb() && !g_tel.paused.load(std::memory_order_relaxed);
        if (active) {
            send_pure_ffb_on_input_thread(dev, true);
        }
        if (hTimer) {
            LARGE_INTEGER due{};
            due.QuadPart = active ? -15000LL : -80000LL; // 1.5 ms target sleep (~450-500 Hz with 1.65ms QPC gate), 8.0 ms idle
            if (SetWaitableTimer(hTimer, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(hTimer, 15);
            } else {
                Sleep(active ? 1 : 8);
            }
        } else {
            Sleep(active ? 1 : 8);
        }
    }
    if (hTimer) CloseHandle(hTimer);
    timeEndPeriod(1);
    return 0;
}

} // namespace

void ffb_dinput_early_init() {
    if (!g_diCsReady.load(std::memory_order_acquire)) {
        InitializeCriticalSection(&g_diCs);
        g_diCsReady.store(true, std::memory_order_release);
    }
    if (!g_stateCsReady.load(std::memory_order_acquire)) {
        InitializeCriticalSection(&g_stateCs);
        g_stateCsReady.store(true, std::memory_order_release);
    }
    QueryPerformanceFrequency(&g_qpcFreq);
    reset_fade_in();
    g_stopDi.store(false, std::memory_order_release);

    HMODULE hDi8 = LoadLibraryA("dinput8.dll");
    if (!hDi8) {
        plugin_log(SCS_LOG_TYPE_warning, "[DINPUT_HOOK] dinput8.dll not available, Pure FFB disabled");
        return;
    }

    if (MH_CreateHookApiEx(L"dinput8", "DirectInput8Create",
                           reinterpret_cast<void*>(&hkDirectInput8Create),
                           reinterpret_cast<void**>(&oDirectInput8Create),
                           &g_diCreateAddr) == MH_OK && g_diCreateAddr)
    {
        if (MH_EnableHook(g_diCreateAddr) == MH_OK) {
            g_diHookInstalled.store(true, std::memory_order_release);
            plugin_log(SCS_LOG_TYPE_message, "[DINPUT_HOOK] DirectInput8Create hook ready (synchronous init)");
        }
    } else {
        plugin_log(SCS_LOG_TYPE_warning, "[DINPUT_HOOK] Failed to hook DirectInput8Create");
    }

    if (!g_ffbThread) {
        g_ffbThread = CreateThread(nullptr, 0, ffb_worker_thread, nullptr, 0, nullptr);
        if (g_ffbThread) {
            SetThreadPriority(g_ffbThread, THREAD_PRIORITY_TIME_CRITICAL);
        }
    }
}

void ffb_dinput_on_vehicle_change(bool isTruck) {
    g_isTruckMode.store(isTruck, std::memory_order_relaxed);
    reset_fade_in();
    g_needSyncAllEffects.store(true, std::memory_order_relaxed);
}

void ffb_dinput_submit_state(const FfbFrameState& st) {
    if (g_stateCsReady.load(std::memory_order_acquire)) {
        EnterCriticalSection(&g_stateCs);
        g_ffbState = st;
        LeaveCriticalSection(&g_stateCs);
    }
    g_useSynthState.store(true, std::memory_order_release);
}

void ffb_dinput_set_target_force(float normForce, float satPart, float bumpPart, bool clipping) {
    g_useSynthState.store(false, std::memory_order_release);
    g_targetForce.store(normForce, std::memory_order_relaxed);
    g_tel.dbg_ffb_total.store(normForce, std::memory_order_relaxed);
    g_tel.dbg_ffb_sat.store(satPart, std::memory_order_relaxed);
    g_tel.dbg_ffb_bumps.store(bumpPart, std::memory_order_relaxed);
    g_tel.dbg_ffb_clip.store(clipping, std::memory_order_relaxed);
}

void ffb_dinput_shutdown() {
    g_stopDi.store(true, std::memory_order_release);
    g_activeWheelDev.store(nullptr, std::memory_order_release);
    if (g_ffbThread) {
        WaitForSingleObject(g_ffbThread, 1500);
        CloseHandle(g_ffbThread);
        g_ffbThread = nullptr;
    }

    // Pause detours first (keeping trampolines valid for oEff* restoration), then drain in-flight DI calls
    void* hooks[] = {
        g_vEffUnload, g_vEffStop, g_vEffStart, g_vEffSetP, g_vEffRel,
        g_vDevPoll, g_vDevCrEff, g_vDevCoop, g_vDevSetFmt, g_vDevData,
        g_vDevState, g_vDevUnacq, g_vDevAcq, g_vDevRel, g_vCreateDev, g_diCreateAddr
    };
    for (void* addr : hooks) {
        if (addr) MH_DisableHook(addr);
    }
    Sleep(20);

    if (g_diCsReady.load(std::memory_order_acquire)) {
        std::vector<IDirectInputEffect*> ownEffs;
        EnterCriticalSection(&g_diCs);
        sync_all_effects_locked(false);
        for (const auto& ce : g_effects) {
            if (ce.isOwnCreated && ce.eff) ownEffs.push_back(ce.eff);
        }
        g_effects.clear();
        g_devices.clear();
        LeaveCriticalSection(&g_diCs);

        ScopedDiCall diGuard;
        for (IDirectInputEffect* eff : ownEffs) {
            if (oEffStop) oEffStop(eff);
            if (oEffRelease) oEffRelease(eff);
            else eff->Release();
        }
    }

    auto remove_hook = [](void*& addr) {
        if (addr) {
            MH_RemoveHook(addr);
            addr = nullptr;
        }
    };
    remove_hook(g_vEffUnload);
    remove_hook(g_vEffStop);
    remove_hook(g_vEffStart);
    remove_hook(g_vEffSetP);
    remove_hook(g_vEffRel);
    remove_hook(g_vDevPoll);
    remove_hook(g_vDevCrEff);
    remove_hook(g_vDevCoop);
    remove_hook(g_vDevSetFmt);
    remove_hook(g_vDevData);
    remove_hook(g_vDevState);
    remove_hook(g_vDevUnacq);
    remove_hook(g_vDevAcq);
    remove_hook(g_vDevRel);
    remove_hook(g_vCreateDev);
    remove_hook(g_diCreateAddr);
    g_diHookInstalled.store(false, std::memory_order_relaxed);
    g_diDevVtableHooked.store(false, std::memory_order_relaxed);
    g_diEffVtableHooked.store(false, std::memory_order_relaxed);
}

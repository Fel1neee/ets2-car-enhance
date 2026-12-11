#include "ui_menu.h"
#include "assets_loader.h"
#include "config.h"
#include "github_updater.h"
#include "telemetry.h"
#include "wiki_parser.h"
#include "imgui.h"
#include <windows.h>
#include <shellapi.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui_menu {

namespace {

inline const char* L(const char* en, const char* ru) {
    return (g_cfg.ui_lang == 1) ? ru : en;
}

enum class Page : int {
    Hub        = -1,
    Tires      = 0,
    Aero       = 1,
    Brakes     = 2,
    FFB        = 3,
    Suspension = 4,
    System     = 5,
    Settings   = 6,
    Updater    = 7
};

Page g_page = Page::Hub;
char g_wikiBrand[48] = {0};
char g_wikiModel[48] = {0};
char g_wikiGen[64]   = {0};
bool g_wikiInitFromCar = false;
double g_saveBannerUntil = -10.0;
char g_lastSlugBanner[96] = {0};

struct ThemePalette {
    ImVec4 bg;
    ImVec4 card;
    ImVec4 cardHover;
    ImVec4 border;
    ImVec4 accent;
    ImVec4 accentSoft;
    ImVec4 text;
    ImVec4 textDim;
};

ThemePalette get_palette(int idx) {
    switch (idx) {
        case 1: // Carbon Slate
            return {
                ImVec4(0.08f, 0.09f, 0.10f, 0.94f),
                ImVec4(0.12f, 0.13f, 0.15f, 0.95f),
                ImVec4(0.16f, 0.18f, 0.21f, 0.98f),
                ImVec4(0.24f, 0.27f, 0.31f, 0.85f),
                ImVec4(0.76f, 0.81f, 0.87f, 1.00f),
                ImVec4(0.26f, 0.29f, 0.34f, 0.70f),
                ImVec4(0.94f, 0.95f, 0.97f, 1.00f),
                ImVec4(0.58f, 0.62f, 0.68f, 1.00f)
            };
        case 2: // Cobalt Steel
            return {
                ImVec4(0.06f, 0.08f, 0.11f, 0.94f),
                ImVec4(0.10f, 0.12f, 0.17f, 0.95f),
                ImVec4(0.14f, 0.17f, 0.24f, 0.98f),
                ImVec4(0.20f, 0.27f, 0.38f, 0.85f),
                ImVec4(0.36f, 0.64f, 0.94f, 1.00f),
                ImVec4(0.18f, 0.34f, 0.54f, 0.72f),
                ImVec4(0.93f, 0.96f, 1.00f, 1.00f),
                ImVec4(0.56f, 0.64f, 0.74f, 1.00f)
            };
        case 3: // Ember Dark
            return {
                ImVec4(0.08f, 0.08f, 0.09f, 0.94f),
                ImVec4(0.12f, 0.12f, 0.14f, 0.95f),
                ImVec4(0.17f, 0.16f, 0.18f, 0.98f),
                ImVec4(0.28f, 0.24f, 0.23f, 0.85f),
                ImVec4(0.88f, 0.56f, 0.30f, 1.00f),
                ImVec4(0.45f, 0.26f, 0.14f, 0.72f),
                ImVec4(0.95f, 0.94f, 0.92f, 1.00f),
                ImVec4(0.64f, 0.60f, 0.57f, 1.00f)
            };
        default: // 0: Hydrogen Dark (matte graphite + ice steel accent, zero neon)
            return {
                ImVec4(0.068f, 0.074f, 0.090f, 0.94f),
                ImVec4(0.102f, 0.112f, 0.136f, 0.96f),
                ImVec4(0.142f, 0.156f, 0.192f, 0.98f),
                ImVec4(0.215f, 0.238f, 0.288f, 0.85f),
                ImVec4(0.540f, 0.760f, 0.940f, 1.00f),
                ImVec4(0.200f, 0.320f, 0.440f, 0.70f),
                ImVec4(0.935f, 0.948f, 0.970f, 1.00f),
                ImVec4(0.560f, 0.600f, 0.665f, 1.00f)
            };
    }
}

ImU32 col_u32(const ImVec4& v, float alphaMul = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(v.x, v.y, v.z, v.w * alphaMul));
}

ImU32 tire_temp_color(float t, int tireType) {
    float coldT = 40.0f, optLow = 52.0f, optHigh = 95.0f, hotT = 110.0f;
    if (tireType == 0)      { coldT = 60.0f; optLow = 78.0f; optHigh = 105.0f; hotT = 118.0f; }
    else if (tireType == 1) { coldT = 50.0f; optLow = 68.0f; optHigh = 100.0f; hotT = 114.0f; }
    else if (tireType == 3) { coldT = 32.0f; optLow = 45.0f; optHigh = 90.0f;  hotT = 105.0f; }
    if (t < coldT)    return IM_COL32(85, 165, 240, 255);
    if (t < optLow)   return IM_COL32(95, 210, 195, 255);
    if (t <= optHigh) return IM_COL32(85, 220, 115, 255);
    if (t <= hotT)    return IM_COL32(240, 170, 55, 255);
    return IM_COL32(235, 75, 70, 255);
}

ImU32 brake_temp_color(float t, int brakeType) {
    float fadeT = (brakeType == 0) ? 430.0f : (brakeType == 1 ? 560.0f : (brakeType == 2 ? 700.0f : 850.0f));
    float hotT  = fadeT * 0.72f;
    if (brakeType == 3 && t < 130.0f) return IM_COL32(105, 145, 200, 255); // cold ceramic notice
    if (t < 150.0f) return IM_COL32(145, 158, 175, 255);
    if (t < hotT)   return IM_COL32(105, 210, 130, 255);
    if (t < fadeT)  return IM_COL32(240, 160, 50, 255);
    return IM_COL32(235, 65, 60, 255);
}

bool select_card(const char* id, const char* title, const char* subtitle, bool active, const ImVec2& sz, const ThemePalette& pal) {
    ImGui::PushID(id);
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##card", sz);
    bool hovered = ImGui::IsItemHovered();
    ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ImU32 bg = active ? col_u32(pal.accentSoft, 0.75f)
                      : (hovered ? col_u32(pal.cardHover) : col_u32(pal.card));
    ImU32 bd = active ? col_u32(pal.accent, 0.95f)
                      : (hovered ? col_u32(pal.accent, 0.45f) : col_u32(pal.border));
    dl->AddRectFilled(p0, p1, bg, 8.0f);
    dl->AddRect(p0, p1, bd, 8.0f, 0, active ? 1.6f : 1.0f);

    if (active) {
        dl->AddCircleFilled(ImVec2(p1.x - 11.0f, p0.y + 11.0f), 3.5f, col_u32(pal.accent));
    }
    dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 8.0f), col_u32(pal.text), title);
    if (subtitle && subtitle[0]) {
        dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 27.0f), col_u32(pal.textDim), subtitle);
    }
    ImGui::PopID();
    return clicked;
}

bool pill_button(const char* label, bool active, const ImVec2& sz, const ThemePalette& pal) {
    ImGui::PushStyleColor(ImGuiCol_Button, active ? pal.accentSoft : pal.card);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? pal.accentSoft : pal.cardHover);
    ImGui::PushStyleColor(ImGuiCol_Border, active ? pal.accent : pal.border);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 1.4f : 1.0f);
    bool pressed = ImGui::Button(label, sz);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    return pressed;
}

bool icon_nav_button(const char* id, bool isBack, const ImVec2& sz, const ThemePalette& pal) {
    ImGui::PushID(id);
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton("##navbtn", sz);
    bool hovered = ImGui::IsItemHovered();
    ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, hovered ? col_u32(pal.cardHover) : col_u32(pal.card), 6.0f);
    dl->AddRect(p0, p1, hovered ? col_u32(pal.accent, 0.7f) : col_u32(pal.border), 6.0f, 0, 1.0f);

    float cx = 0.5f * (p0.x + p1.x);
    float cy = 0.5f * (p0.y + p1.y);
    ImU32 ic = col_u32(pal.text);
    if (isBack) {
        dl->AddTriangleFilled(
            ImVec2(cx - 5.0f, cy),
            ImVec2(cx + 3.5f, cy - 5.5f),
            ImVec2(cx + 3.5f, cy + 5.5f), ic);
    } else {
        float r = 4.8f;
        dl->AddLine(ImVec2(cx - r, cy - r), ImVec2(cx + r, cy + r), ic, 1.7f);
        dl->AddLine(ImVec2(cx + r, cy - r), ImVec2(cx - r, cy + r), ic, 1.7f);
    }
    ImGui::PopID();
    return clicked;
}

void draw_section_label(const char* txt, const ThemePalette& pal) {
    ImGui::PushStyleColor(ImGuiCol_Text, pal.accent);
    ImGui::TextUnformatted(txt);
    ImGui::PopStyleColor();
}

// =============================================================================
// Redesigned Hydrogen Dark Mini-HUD (Compact + Full CarHUD mode)
// =============================================================================
void draw_mini_hud(const ThemePalette& pal) {
    if (!g_cfg.mini_hud_enabled) return;
    PluginConfig cfg = get_cfg_snapshot();
    float s = clamp_cfg_f(cfg.mini_hud_scale, 0.70f, 1.80f);
    bool fullMode = (cfg.mini_hud_mode == 1);

    float hudW = 356.0f * s;
    float hudH = (fullMode ? 156.0f : 132.0f) * s;

    ImGuiIO& io = ImGui::GetIO();
    ImGuiCond posCond = g_ui.reset_hud_pos ? ImGuiCond_Always : ImGuiCond_FirstUseEver;
    g_ui.reset_hud_pos = false;
    if (g_cfg.mini_hud_x < 0.0f || g_cfg.mini_hud_y < 0.0f) {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f - hudW * 0.5f, io.DisplaySize.y - hudH - 14.0f), posCond);
    } else {
        ImGui::SetNextWindowPos(ImVec2(g_cfg.mini_hud_x, g_cfg.mini_hud_y), posCond);
    }
    ImGui::SetNextWindowSize(ImVec2(hudW, hudH), ImGuiCond_Always);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse;
    if (!g_ui.menu_open) flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove;

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(pal.bg.x, pal.bg.y, pal.bg.z, 0.84f));
    ImGui::PushStyleColor(ImGuiCol_Border, pal.border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    if (ImGui::Begin("##HydrogenMiniHUD", nullptr, flags)) {
        ImGui::SetWindowFontScale(s);
        if (g_ui.menu_open) {
            ImVec2 wp = ImGui::GetWindowPos();
            g_cfg.mini_hud_x = wp.x;
            g_cfg.mini_hud_y = wp.y;
        }

        ImVec2 wp = ImGui::GetWindowPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImU32 lineCol = col_u32(pal.border, 0.65f);

        float tt[4], bt[4];
        float avgTire = 0.0f, maxBrake = 0.0f;
        for (int i = 0; i < 4; ++i) {
            tt[i] = g_tel.dbg_tire_temp[i].load(std::memory_order_relaxed);
            bt[i] = g_tel.dbg_brake_temp[i].load(std::memory_order_relaxed);
            avgTire += tt[i];
            if (bt[i] > maxBrake) maxBrake = bt[i];
        }
        avgTire *= 0.25f;

        bool absAct   = g_tel.dbg_abs_active.load(std::memory_order_relaxed);
        bool espAct   = g_tel.dbg_esp_active.load(std::memory_order_relaxed);
        bool ffbClip  = g_tel.dbg_ffb_clip.load(std::memory_order_relaxed);
        float steerV  = clamp_cfg_f(g_tel.steer.load(std::memory_order_relaxed), -1.0f, 1.0f);

        // 1. Top steering strip + FFB clipping edge glow
        float topH   = 18.0f * s;
        float barX0  = wp.x + 12.0f * s;
        float barX1  = wp.x + hudW - 12.0f * s;
        float barMid = 0.5f * (barX0 + barX1);
        float barY   = wp.y + 9.0f * s;
        float barH   = 3.6f * s;
        dl->AddRectFilled(ImVec2(barX0, barY - barH * 0.5f), ImVec2(barX1, barY + barH * 0.5f), IM_COL32(28, 32, 42, 230), 2.0f * s);
        dl->AddLine(ImVec2(barMid, barY - 4.0f * s), ImVec2(barMid, barY + 4.0f * s), col_u32(pal.textDim, 0.75f), 1.0f * s);
        float dotX = barMid - steerV * ((barX1 - barX0) * 0.5f - 5.0f * s);
        if (std::fabs(dotX - barMid) > 1.0f) {
            dl->AddRectFilled(
                ImVec2(dotX < barMid ? dotX : barMid, barY - barH * 0.5f),
                ImVec2(dotX < barMid ? barMid : dotX, barY + barH * 0.5f),
                ffbClip ? IM_COL32(235, 75, 75, 220) : col_u32(pal.accent, 0.85f), 2.0f * s);
        }
        dl->AddCircleFilled(ImVec2(dotX, barY), 3.6f * s, ffbClip ? IM_COL32(255, 110, 100, 255) : col_u32(pal.text));
        if (ffbClip) {
            dl->AddRectFilled(ImVec2(wp.x + 2.0f * s, wp.y + 4.0f * s), ImVec2(wp.x + 6.0f * s, wp.y + 14.0f * s), IM_COL32(235, 65, 65, 240), 2.0f * s);
            dl->AddRectFilled(ImVec2(wp.x + hudW - 6.0f * s, wp.y + 4.0f * s), ImVec2(wp.x + hudW - 2.0f * s, wp.y + 14.0f * s), IM_COL32(235, 65, 65, 240), 2.0f * s);
        }

        dl->AddLine(ImVec2(wp.x + 6.0f * s, wp.y + topH), ImVec2(wp.x + hudW - 6.0f * s, wp.y + topH), lineCol, 1.0f);
        float bodyH = (fullMode ? 108.0f : 114.0f) * s;
        float col1X = wp.x + 104.0f * s;
        float col2X = wp.x + 228.0f * s;
        dl->AddLine(ImVec2(col1X, wp.y + topH + 4.0f * s), ImVec2(col1X, wp.y + topH + bodyH - 4.0f * s), lineCol, 1.0f);
        dl->AddLine(ImVec2(col2X, wp.y + topH + 4.0f * s), ImVec2(col2X, wp.y + topH + bodyH - 4.0f * s), lineCol, 1.0f);

        // Column 1: ABS / TC pills + Clutch / Brake / Throttle / Handbrake bars
        bool tcCut = g_tel.dbg_tc_cut_active.load(std::memory_order_relaxed);
        bool dsBlk = (GetTickCount64() < g_tel.overrev_protect_until_ms.load(std::memory_order_relaxed));
        ImVec4 absC = (cfg.abs_level == 0) ? pal.textDim : (absAct ? ImVec4(0.96f, 0.78f, 0.25f, 1.0f) : ImVec4(0.42f, 0.85f, 0.50f, 1.0f));
        ImVec4 tcC  = (cfg.esp_level == 0) ? pal.textDim
                    : (tcCut ? ImVec4(0.98f, 0.32f, 0.22f, 1.0f)
                             : (espAct ? ImVec4(0.96f, 0.58f, 0.24f, 1.0f) : ImVec4(0.42f, 0.85f, 0.50f, 1.0f)));
        ImGui::SetCursorPos(ImVec2(10.0f * s, 28.0f * s));
        ImGui::TextColored(absC, cfg.abs_level == 0 ? "ABS OFF" : "ABS %d", cfg.abs_level);
        ImGui::SetCursorPos(ImVec2(10.0f * s, 50.0f * s));
        if (cfg.esp_level == 0) ImGui::TextColored(tcC, "TC OFF");
        else if (tcCut)         ImGui::TextColored(tcC, "TC%d!", cfg.esp_level);
        else                    ImGui::TextColored(tcC, "TC %d", cfg.esp_level);

        bool hb = g_tel.dbg_handbrake_active.load(std::memory_order_relaxed) || g_tel.parking_brake.load(std::memory_order_relaxed);
        ImGui::SetCursorPos(ImVec2(10.0f * s, 74.0f * s));
        ImGui::TextColored(hb ? ImVec4(0.95f, 0.35f, 0.35f, 1.0f) : pal.textDim, "%s", diff_type_name(static_cast<DiffType>(cfg.diff_type)));
        if (dsBlk) {
            ImGui::SetCursorPos(ImVec2(10.0f * s, 94.0f * s));
            ImGui::TextColored(ImVec4(1.0f, 0.28f, 0.25f, 1.0f), "OVR-RV");
        } else if (g_tel.dbg_slipstream_pct.load(std::memory_order_relaxed) > 0.08f) {
            ImGui::SetCursorPos(ImVec2(10.0f * s, 94.0f * s));
            ImGui::TextColored(pal.accent, "DRAFT");
        }

        float pVals[4] = {
            g_tel.clutch.load(std::memory_order_relaxed),
            g_tel.brake.load(std::memory_order_relaxed),
            g_tel.throttle.load(std::memory_order_relaxed),
            hb ? 1.0f : 0.0f
        };
        ImU32 pCols[4] = {
            IM_COL32(90, 175, 240, 240),
            IM_COL32(235, 70, 70, 240),
            IM_COL32(80, 215, 110, 240),
            IM_COL32(235, 175, 55, 240)
        };
        const char* pLbls[4] = { "C", "B", "T", "H" };
        float pY0 = wp.y + 26.0f * s;
        float pY1 = wp.y + 104.0f * s;
        float pW  = 6.5f * s;
        for (int p = 0; p < 4; ++p) {
            float px = wp.x + (60.0f + p * 10.0f) * s;
            float v  = clamp_cfg_f(pVals[p], 0.0f, 1.0f);
            dl->AddRectFilled(ImVec2(px, pY0), ImVec2(px + pW, pY1), IM_COL32(24, 27, 36, 220), 2.0f * s);
            if (v > 0.01f) {
                dl->AddRectFilled(ImVec2(px, pY1 - (pY1 - pY0) * v), ImVec2(px + pW, pY1), pCols[p], 2.0f * s);
            }
            ImGui::SetCursorPos(ImVec2((59.5f + p * 10.0f) * s, 106.0f * s));
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pCols[p]), "%s", pLbls[p]);
        }

        // Column 2: Tire & Brake temps with thermal progress bars + ambient/wet status
        ImGui::SetCursorPos(ImVec2(114.0f * s, 26.0f * s));
        ImGui::TextColored(pal.textDim, "TIRES");
        ImGui::SetCursorPos(ImVec2(114.0f * s, 42.0f * s));
        ImU32 ttCol = tire_temp_color(avgTire, cfg.tire_type);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(ttCol), "%.0f C", avgTire);
        float ttPct = clamp_cfg_f((avgTire - 20.0f) / 100.0f, 0.0f, 1.0f);
        dl->AddRectFilled(ImVec2(wp.x + 114.0f * s, wp.y + 62.0f * s), ImVec2(wp.x + 216.0f * s, wp.y + 66.0f * s), IM_COL32(28, 32, 42, 220), 2.0f * s);
        dl->AddRectFilled(ImVec2(wp.x + 114.0f * s, wp.y + 62.0f * s), ImVec2(wp.x + (114.0f + 102.0f * ttPct) * s, wp.y + 66.0f * s), ttCol, 2.0f * s);

        ImGui::SetCursorPos(ImVec2(114.0f * s, 74.0f * s));
        ImGui::TextColored(pal.textDim, "BRAKES");
        ImGui::SetCursorPos(ImVec2(114.0f * s, 90.0f * s));
        ImU32 btCol = brake_temp_color(maxBrake, cfg.brake_type);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(btCol), "%.0f C", maxBrake);
        float maxFade = (cfg.brake_type == 0) ? 430.0f : (cfg.brake_type == 1 ? 560.0f : (cfg.brake_type == 2 ? 700.0f : 850.0f));
        float btPct = clamp_cfg_f(maxBrake / maxFade, 0.0f, 1.0f);
        dl->AddRectFilled(ImVec2(wp.x + 114.0f * s, wp.y + 110.0f * s), ImVec2(wp.x + 216.0f * s, wp.y + 114.0f * s), IM_COL32(28, 32, 42, 220), 2.0f * s);
        dl->AddRectFilled(ImVec2(wp.x + 114.0f * s, wp.y + 110.0f * s), ImVec2(wp.x + (114.0f + 102.0f * btPct) * s, wp.y + 114.0f * s), btCol, 2.0f * s);

        if (g_tel.dbg_weather_wet.load(std::memory_order_relaxed)) {
            ImGui::SetCursorPos(ImVec2(174.0f * s, 26.0f * s));
            ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), cfg.weather_mode == 3 ? "ICE" : "WET");
        }

        // Column 3: Top-down chassis with PNG silhouette, thermal tires, brake rings, drive arrows & G-meter
        int detDrv = g_tel.detected_drive.load(std::memory_order_relaxed);
        DriveType actDrv = (cfg.drive_override != 0) ? static_cast<DriveType>(cfg.drive_override)
                                                     : (detDrv != 0 ? static_cast<DriveType>(detDrv) : DriveType::RWD);
        const char* drvTxt = drive_type_name(actDrv);
        ImU32 drvCol = (actDrv == DriveType::FWD) ? IM_COL32(105, 200, 250, 240)
                     : (actDrv == DriveType::RWD) ? IM_COL32(240, 170, 75, 240)
                                                  : IM_COL32(105, 225, 135, 240);

        float cx = wp.x + 292.0f * s;
        float fy = wp.y + 46.0f * s;
        float ry = wp.y + 102.0f * s;
        float cy = 0.5f * (fy + ry);
        float axW = 26.0f * s;

        if (plugin_assets::g_tex.chassis_top) {
            ImVec2 c0(cx - 28.0f * s, cy - 45.0f * s);
            ImVec2 c1(cx + 28.0f * s, cy + 45.0f * s);
            dl->AddImage((ImTextureID)(intptr_t)plugin_assets::g_tex.chassis_top, c0, c1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(235, 240, 250, 165));
        }

        ImVec2 drvSz = ImGui::CalcTextSize(drvTxt);
        dl->AddText(ImVec2(cx - drvSz.x * 0.5f, wp.y + 21.0f * s), drvCol, drvTxt);
        dl->AddLine(ImVec2(cx - axW, fy), ImVec2(cx + axW, fy), IM_COL32(145, 155, 175, 180), 1.8f * s);
        dl->AddLine(ImVec2(cx - axW, ry), ImVec2(cx + axW, ry), IM_COL32(145, 155, 175, 180), 1.8f * s);

        struct WPos { float wx; float wy; };
        WPos wpos[4] = {
            { cx - axW - 9.0f * s, fy },
            { cx + axW + 9.0f * s, fy },
            { cx - axW - 9.0f * s, ry },
            { cx + axW + 9.0f * s, ry }
        };

        auto draw_tire = [&](int idx, float ang) {
            float hw = 5.4f * s, hh = 10.0f * s;
            float bx = wpos[idx].wx, by = wpos[idx].wy;
            float c = std::cos(ang), sn = std::sin(ang);
            auto rot = [&](float lx, float ly) { return ImVec2(bx + lx * c - ly * sn, by + lx * sn + ly * c); };
            ImVec2 p[4] = { rot(-hw, -hh), rot(hw, -hh), rot(hw, hh), rot(-hw, hh) };
            dl->AddQuadFilled(p[0], p[1], p[2], p[3], tire_temp_color(tt[idx], cfg.tire_type));
            dl->AddQuad(p[0], p[1], p[2], p[3], IM_COL32(12, 14, 18, 240), 1.2f * s);
            // Brake disc hot indicator on inner edge (rotates with steered wheel!)
            float innerLX = (idx % 2 == 0) ? 7.2f * s : -7.2f * s;
            dl->AddLine(rot(innerLX, -5.5f * s), rot(innerLX, 5.5f * s),
                        brake_temp_color(bt[idx], cfg.brake_type), 2.4f * s);
            // Drive arrow
            bool pwr = (actDrv == DriveType::AWD) ||
                       (actDrv == DriveType::FWD && idx < 2) ||
                       (actDrv == DriveType::RWD && idx >= 2);
            if (pwr) {
                float dir = (idx % 2 == 0) ? 1.0f : -1.0f;
                dl->AddTriangleFilled(
                    ImVec2(bx - dir * 9.0f * s, by),
                    ImVec2(bx - dir * 14.0f * s, by - 3.6f * s),
                    ImVec2(bx - dir * 14.0f * s, by + 3.6f * s),
                    (g_tel.throttle.load(std::memory_order_relaxed) > 0.15f) ? IM_COL32(250, 215, 95, 240) : drvCol);
            }
        };

        float frontAng = -steerV * 0.42f;
        draw_tire(0, frontAng);
        draw_tire(1, frontAng);
        draw_tire(2, 0.0f);
        draw_tire(3, 0.0f);

        // Center G-meter
        float gmR = 13.0f * s;
        float gLat  = clamp_cfg_f(g_tel.dbg_g_lat.load(std::memory_order_relaxed) / 3.80f, -1.2f, 1.2f);
        float gLong = clamp_cfg_f(g_tel.dbg_g_long.load(std::memory_order_relaxed) / 3.80f, -1.2f, 1.2f);
        dl->AddCircleFilled(ImVec2(cx, cy), gmR, IM_COL32(15, 18, 24, 215), 20);
        dl->AddCircle(ImVec2(cx, cy), gmR, col_u32(pal.border), 20, 1.0f * s);
        dl->AddCircleFilled(ImVec2(cx + gLat * (gmR - 3.0f * s), cy + gLong * (gmR - 3.0f * s)), 3.2f * s, col_u32(pal.accent));

        // Optional Full CarHUD bottom strip (Gear + Speed + Nav Speed Limit + Shift Light)
        if (fullMode) {
            float footY = wp.y + topH + bodyH;
            dl->AddLine(ImVec2(wp.x + 6.0f * s, footY), ImVec2(wp.x + hudW - 6.0f * s, footY), lineCol, 1.0f);

            int32_t gear = g_tel.gear.load(std::memory_order_relaxed);
            float rpm    = g_tel.rpm.load(std::memory_order_relaxed);
            float rpmLim = g_tel.car_rpm_limit.load(std::memory_order_relaxed);
            if (rpmLim < 2000.0f) rpmLim = 7000.0f;
            float spdKmh = std::fabs(g_tel.speed_mps.load(std::memory_order_relaxed)) * 3.6f;
            float limKmh = g_tel.nav_speed_limit_mps.load(std::memory_order_relaxed) * 3.6f;

            char gStr[8];
            if (gear == 0) std::snprintf(gStr, sizeof(gStr), "N");
            else if (gear < 0) std::snprintf(gStr, sizeof(gStr), "R%d", -gear);
            else std::snprintf(gStr, sizeof(gStr), "G%d", gear);

            ImGui::SetCursorPos(ImVec2(12.0f * s, (topH + bodyH + 5.0f * s)));
            ImGui::TextColored(pal.accent, "%s", gStr);
            ImGui::SameLine(52.0f * s);
            ImGui::TextColored(pal.text, "%.0f km/h", spdKmh);

            if (limKmh > 5.0f) {
                ImGui::SameLine(146.0f * s);
                bool overLim = (spdKmh > limKmh + 5.0f);
                ImGui::TextColored(overLim ? ImVec4(0.95f, 0.35f, 0.35f, 1.0f) : pal.textDim, "LIM %.0f", limKmh);
            }

            // RPM Shift-light bar on bottom right
            float rpmFrac = clamp_cfg_f(rpm / rpmLim, 0.0f, 1.0f);
            float rX0 = wp.x + 228.0f * s;
            float rX1 = wp.x + hudW - 12.0f * s;
            float rY0 = footY + 9.0f * s;
            float rY1 = footY + 17.0f * s;
            dl->AddRectFilled(ImVec2(rX0, rY0), ImVec2(rX1, rY1), IM_COL32(24, 28, 36, 230), 3.0f * s);
            ImU32 rpmCol = (rpmFrac > 0.90f) ? IM_COL32(240, 65, 65, 255)
                         : (rpmFrac > 0.78f) ? IM_COL32(240, 175, 55, 255)
                                             : col_u32(pal.accent);
            dl->AddRectFilled(ImVec2(rX0, rY0), ImVec2(rX0 + (rX1 - rX0) * rpmFrac, rY1), rpmCol, 3.0f * s);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// =============================================================================
// Sub-pages of the 3x3 Hydrogen Hub
// =============================================================================
void draw_page_tires(const ThemePalette& pal) {
    draw_section_label(L("TIRES & ROAD CONDITIONS", "ШИНЫ И ПОКРЫТИЕ ДОРОГИ"), pal);
    ImGui::Spacing();

    const char* tNames[4] = {
        L("Slick", "Слик"),
        L("Semi-Slick", "Полуслик"),
        L("Street", "Дорожная"),
        L("Drift Tire", "Дрифт шины")
    };
    const char* tSub[4] = {
        L("Max dry peak | Narrow edge", "Макс. держак | Острый срыв"),
        L("Fast warm-up | Track day", "Быстрый прогрев | Трек-день"),
        L("All-weather | Wide slip", "Город/дождь | Мягкий срыв"),
        L("Tall sidewall | Smooth slide", "Плавный угол | Под занос")
    };

    float cardW = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
    for (int i = 0; i < 4; ++i) {
        if (i % 2 == 1) ImGui::SameLine(0.0f, 10.0f);
        char id[16]; std::snprintf(id, sizeof(id), "tire_%d", i);
        if (select_card(id, tNames[i], tSub[i], g_cfg.tire_type == i, ImVec2(cardW, 50.0f), pal)) {
            apply_tire_type(i);
        }
    }

    ImGui::Spacing();
    // Tire tread & thermal preview (distinct visual per tire compound!) + live 4-wheel temps
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float rw = ImGui::GetContentRegionAvail().x;
    float rh = 92.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + rw, p0.y + rh), col_u32(pal.card), 8.0f);
    dl->AddRect(p0, ImVec2(p0.x + rw, p0.y + rh), col_u32(pal.border), 8.0f, 0, 1.0f);

    int ttIdx = clamp_cfg_i(g_cfg.tire_type, 0, 3);
    float avgTT = 0.0f;
    for (int i = 0; i < 4; ++i) {
        avgTT += g_tel.dbg_tire_temp[i].load(std::memory_order_relaxed);
    }
    avgTT *= 0.25f;

    float wNorm = clamp_cfg_f((g_cfg.tire_width_mm - 195.0f) / 130.0f, 0.0f, 1.0f);
    float tw = 40.0f + wNorm * 14.0f;
    float th = 68.0f;
    ImVec2 tc(p0.x + 56.0f, p0.y + rh * 0.5f);
    ImVec2 tMin(tc.x - tw * 0.5f, tc.y - th * 0.5f);
    ImVec2 tMax(tc.x + tw * 0.5f, tc.y + th * 0.5f);
    float cornerR = (ttIdx == 0) ? 5.0f : (ttIdx == 1 ? 7.0f : 9.0f);

    // Sidewall casing + inner contact patch rubber shade
    ImU32 rubberFill = (ttIdx == 0) ? IM_COL32(34, 36, 44, 245)
                     : (ttIdx == 1) ? IM_COL32(39, 43, 52, 245)
                     : (ttIdx == 2) ? IM_COL32(43, 48, 58, 245)
                                    : IM_COL32(46, 41, 56, 245);
    ImU32 tCol = tire_temp_color(avgTT, ttIdx);
    dl->AddRectFilled(tMin, tMax, rubberFill, cornerR);

    // Top/bottom cylindrical shading so the tire looks volumetric
    dl->AddRectFilled(ImVec2(tMin.x + 3.0f, tMin.y + 3.0f), ImVec2(tMax.x - 3.0f, tMin.y + 13.0f),
                      IM_COL32(12, 14, 18, 95), cornerR * 0.5f);
    dl->AddRectFilled(ImVec2(tMin.x + 3.0f, tMax.y - 13.0f), ImVec2(tMax.x - 3.0f, tMax.y - 3.0f),
                      IM_COL32(12, 14, 18, 110), cornerR * 0.5f);

    // Shoulder compound stripes (Soft red / Semi-slick gold / Street blue / Drift violet)
    ImU32 stripeCol = (ttIdx == 0) ? IM_COL32(225, 68, 68, 235)
                    : (ttIdx == 1) ? IM_COL32(240, 175, 55, 235)
                    : (ttIdx == 2) ? IM_COL32(80, 170, 240, 235)
                                   : IM_COL32(195, 95, 235, 235);
    dl->AddLine(ImVec2(tMin.x + 4.5f, tMin.y + 8.0f), ImVec2(tMin.x + 4.5f, tMax.y - 8.0f), stripeCol, 2.0f);
    dl->AddLine(ImVec2(tMax.x - 4.5f, tMin.y + 8.0f), ImVec2(tMax.x - 4.5f, tMax.y - 8.0f), stripeCol, 2.0f);

    ImU32 grooveCol = IM_COL32(14, 16, 22, 235);
    float innerL = tMin.x + 8.0f;
    float innerR = tMax.x - 8.0f;
    float innerW = innerR - innerL;

    if (ttIdx == 0) {
        // Racing Slick: smooth contact patch with subtle diagonal heat sheen + faint center mold line
        dl->AddLine(ImVec2(tc.x, tMin.y + 6.0f), ImVec2(tc.x, tMax.y - 6.0f), IM_COL32(65, 70, 82, 95), 1.0f);
        dl->AddLine(ImVec2(innerL + 3.0f, tc.y - 12.0f), ImVec2(innerR - 3.0f, tc.y - 20.0f), IM_COL32(255, 255, 255, 26), 4.0f);
    } else if (ttIdx == 1) {
        // Semi-Slick: 2 wide longitudinal rib channels + aggressive diagonal R888R track sipes
        float g1 = innerL + innerW * 0.34f;
        float g2 = innerL + innerW * 0.66f;
        dl->AddLine(ImVec2(g1, tMin.y + 5.0f), ImVec2(g1, tMax.y - 5.0f), grooveCol, 2.0f);
        dl->AddLine(ImVec2(g2, tMin.y + 5.0f), ImVec2(g2, tMax.y - 5.0f), grooveCol, 2.0f);
        for (int row = 0; row < 5; ++row) {
            float y = tMin.y + 10.0f + row * 11.5f;
            dl->AddLine(ImVec2(innerL + 0.5f, y + 4.5f), ImVec2(g1 - 2.0f, y), grooveCol, 1.8f);
            dl->AddLine(ImVec2(innerR - 0.5f, y), ImVec2(g2 + 2.0f, y + 4.5f), grooveCol, 1.8f);
        }
    } else if (ttIdx == 2) {
        // Street: 4 circumferential wet channels + symmetric lateral water evacuation grooves
        for (int c = 1; c <= 3; ++c) {
            float gx = innerL + innerW * (c * 0.25f);
            dl->AddLine(ImVec2(gx, tMin.y + 5.0f), ImVec2(gx, tMax.y - 5.0f), grooveCol, 1.8f);
        }
        for (int row = 0; row < 6; ++row) {
            float y = tMin.y + 8.0f + row * 9.5f;
            dl->AddLine(ImVec2(innerL, y + 3.5f), ImVec2(tc.x - 2.0f, y), grooveCol, 1.5f);
            dl->AddLine(ImVec2(tc.x + 2.0f, y), ImVec2(innerR, y + 3.5f), grooveCol, 1.5f);
        }
    } else {
        // Drift Tire: bold directional V-chevron smoke-shredder tread blocks
        dl->AddLine(ImVec2(tc.x, tMin.y + 5.0f), ImVec2(tc.x, tMax.y - 5.0f), grooveCol, 1.6f);
        for (int row = 0; row < 5; ++row) {
            float y = tMin.y + 9.0f + row * 11.5f;
            dl->AddLine(ImVec2(innerL, y + 6.0f), ImVec2(tc.x - 1.5f, y), grooveCol, 2.3f);
            dl->AddLine(ImVec2(tc.x + 1.5f, y), ImVec2(innerR, y + 6.0f), grooveCol, 2.3f);
        }
    }

    // Live thermal outer rim glow matching brake rotor preview
    dl->AddRect(tMin, tMax, tCol, cornerR, 0, 2.2f);

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 108.0f, p0.y + 16.0f));
    ImGui::BeginGroup();
    const char* wLabels[4] = { "FL", "FR", "RL", "RR" };
    for (int i = 0; i < 4; ++i) {
        float t = g_tel.dbg_tire_temp[i].load(std::memory_order_relaxed);
        if (i % 2 == 1) ImGui::SameLine(0.0f, 24.0f);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(tire_temp_color(t, ttIdx)), "%s: %.0f C", wLabels[i], t);
    }
    const char* optRange = (ttIdx == 0) ? "78-105 C" : (ttIdx == 1 ? "68-100 C" : (ttIdx == 3 ? "45-90 C" : "52-95 C"));
    ImGui::TextDisabled(L("Avg: %.0f C | Opt: %s | %s", "Средн.: %.0f C | Опт.: %s | %s"), avgTT, optRange, tNames[ttIdx]);
    ImGui::EndGroup();

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + rh + 8.0f));
    if (ImGui::Checkbox(L("Auto Tire Width", "Авто-ширина шин"), &g_cfg.tire_width_auto) && g_cfg.tire_width_auto) {
        g_cfg.tire_width_mm = auto_tire_width_for_class(static_cast<CarClass>(g_tel.detected_class.load(std::memory_order_relaxed)));
    }
    ImGui::BeginDisabled(g_cfg.tire_width_auto);
    ImGui::SliderFloat(L("Front Width (mm)", "Ширина переда (мм)"), &g_cfg.tire_width_mm, 195.0f, 325.0f, "%.0f mm");
    ImGui::EndDisabled();

    ImGui::SliderFloat(L("Staggered Rear (+mm)", "Зад шире переда (+мм)"), &g_cfg.staggered_rear_mm, 0.0f, 80.0f, "+%.0f mm (R)");
    ImGui::SameLine();
    ImGui::TextDisabled(L("(Rear: %.0f mm)", "(Зад: %.0f мм)"), clamp_cfg_f(g_cfg.tire_width_mm + g_cfg.staggered_rear_mm, 195.0f, 385.0f));

    if (ImGui::Checkbox(L("Auto Wheel Radius", "Авто-радиус колеса"), &g_cfg.wheel_radius_auto) && g_cfg.wheel_radius_auto) {
        g_cfg.wheel_radius_m = g_tel.sdk_avg_wheel_radius.load(std::memory_order_relaxed);
    }
    ImGui::BeginDisabled(g_cfg.wheel_radius_auto);
    ImGui::SliderFloat(L("Wheel Radius (m)", "Радиус колеса (м)"), &g_cfg.wheel_radius_m, 0.26f, 0.46f, "%.3f m");
    ImGui::EndDisabled();

    ImGui::Spacing();
    const char* wModes[4] = { L("Auto (Wipers)", "Авто (Дворники)"), L("Dry", "Сухо"), L("Rain", "Дождь"), L("Winter", "Зима") };
    ImGui::TextUnformatted(L("Road Condition:", "Погода / Покрытие:"));
    for (int i = 0; i < 4; ++i) {
        ImGui::SameLine();
        char wb[32]; std::snprintf(wb, sizeof(wb), "%s##wm%d", wModes[i], i);
        if (pill_button(wb, g_cfg.weather_mode == i, ImVec2(96, 26), pal)) g_cfg.weather_mode = i;
    }
}

void draw_page_aero(const ThemePalette& pal) {
    draw_section_label(L("BODY AERODYNAMICS & SLIPSTREAM", "АЭРОДИНАМИКА КУЗОВА И СЛИПСТРИМ"), pal);
    ImGui::Spacing();

    // Engineering Wind-Tunnel Viewport (unique profile, airflow streamlines, F/R downforce vectors, wake & pros/cons)
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    float h = 156.0f;
    ImVec2 p1(p0.x + w, p0.y + h);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, col_u32(pal.card), 8.0f);
    dl->AddRect(p0, p1, col_u32(pal.border), 8.0f, 0, 1.0f);

    float viewW = w * 0.62f;
    float splitX = p0.x + viewW;
    dl->AddLine(ImVec2(splitX, p0.y + 8.0f), ImVec2(splitX, p1.y - 8.0f), col_u32(pal.border, 0.7f), 1.0f);

    // Subtle tunnel reference grid
    float groundY = p1.y - 22.0f;
    dl->AddLine(ImVec2(p0.x + 12.0f, groundY), ImVec2(splitX - 12.0f, groundY), col_u32(pal.border, 0.9f), 1.2f);
    for (int g = 1; g <= 3; ++g) {
        float gy = groundY - g * 30.0f;
        dl->AddLine(ImVec2(p0.x + 14.0f, gy), ImVec2(splitX - 14.0f, gy), col_u32(pal.border, 0.25f), 1.0f);
    }

    int shape = clamp_cfg_i(g_cfg.body_shape, 0, 3);
    float cx = p0.x + viewW * 0.48f;
    float phase = static_cast<float>(ImGui::GetTime());

    // Car faces LEFT (wind blows LEFT -> RIGHT)
    float carLen = 190.0f;
    float noseX = cx - carLen * 0.5f;
    float tailX = cx + carLen * 0.5f;
    float wRad  = (shape == 3) ? 16.0f : 15.0f;
    float flX   = noseX + 36.0f;
    float rlX   = tailX - 38.0f;
    float rideY = (shape == 3) ? (groundY - 14.0f) : ((shape == 2) ? (groundY - 6.0f) : (groundY - 9.0f));

    // Define silhouette perimeter + two convex sub-hulls per BodyShape (left-facing)
    ImVec2 bodyPts[12]{};
    int    nBodyPts = 0;
    ImVec2 cabPts[4]{};
    int    nCabPts  = 0;
    ImVec2 hullPts[6]{};
    int    nHullPts = 0;
    float frontVecX = flX + 4.0f, rearVecX = rlX - 4.0f;
    float frontTopY = rideY - 22.0f, rearTopY = rideY - 26.0f;

    auto set_pt = [](ImVec2* arr, int& n, float x, float y) { arr[n++] = ImVec2(x, y); };

    if (shape == 0) {
        // Sedan: balanced 3-box low-drag profile
        set_pt(bodyPts, nBodyPts, noseX + 4.0f,  rideY);
        set_pt(bodyPts, nBodyPts, noseX,         rideY - 14.0f);
        set_pt(bodyPts, nBodyPts, noseX + 6.0f,  rideY - 22.0f);
        set_pt(bodyPts, nBodyPts, noseX + 52.0f, rideY - 26.0f);
        set_pt(bodyPts, nBodyPts, noseX + 78.0f, rideY - 48.0f);
        set_pt(bodyPts, nBodyPts, tailX - 54.0f, rideY - 48.0f);
        set_pt(bodyPts, nBodyPts, tailX - 28.0f, rideY - 28.0f);
        set_pt(bodyPts, nBodyPts, tailX - 2.0f,  rideY - 26.0f);
        set_pt(bodyPts, nBodyPts, tailX,         rideY - 6.0f);
        set_pt(bodyPts, nBodyPts, tailX - 6.0f,  rideY);

        set_pt(hullPts, nHullPts, noseX + 4.0f,  rideY);
        set_pt(hullPts, nHullPts, noseX,         rideY - 14.0f);
        set_pt(hullPts, nHullPts, noseX + 6.0f,  rideY - 22.0f);
        set_pt(hullPts, nHullPts, tailX - 2.0f,  rideY - 26.0f);
        set_pt(hullPts, nHullPts, tailX,         rideY - 6.0f);
        set_pt(hullPts, nHullPts, tailX - 6.0f,  rideY);

        set_pt(cabPts, nCabPts, noseX + 52.0f, rideY - 26.0f);
        set_pt(cabPts, nCabPts, noseX + 78.0f, rideY - 48.0f);
        set_pt(cabPts, nCabPts, tailX - 54.0f, rideY - 48.0f);
        set_pt(cabPts, nCabPts, tailX - 28.0f, rideY - 27.0f);

        frontTopY = rideY - 25.0f;
        rearTopY  = rideY - 27.0f;
    } else if (shape == 1) {
        // Hatch / Coupe: fastback roofline + ducktail spoiler
        set_pt(bodyPts, nBodyPts, noseX + 4.0f,  rideY);
        set_pt(bodyPts, nBodyPts, noseX,         rideY - 13.0f);
        set_pt(bodyPts, nBodyPts, noseX + 6.0f,  rideY - 21.0f);
        set_pt(bodyPts, nBodyPts, noseX + 54.0f, rideY - 25.0f);
        set_pt(bodyPts, nBodyPts, noseX + 82.0f, rideY - 47.0f);
        set_pt(bodyPts, nBodyPts, tailX - 40.0f, rideY - 47.0f);
        set_pt(bodyPts, nBodyPts, tailX - 10.0f, rideY - 31.0f);
        set_pt(bodyPts, nBodyPts, tailX,         rideY - 34.0f);
        set_pt(bodyPts, nBodyPts, tailX - 2.0f,  rideY - 8.0f);
        set_pt(bodyPts, nBodyPts, tailX - 8.0f,  rideY);

        set_pt(hullPts, nHullPts, noseX + 4.0f,  rideY);
        set_pt(hullPts, nHullPts, noseX,         rideY - 13.0f);
        set_pt(hullPts, nHullPts, noseX + 6.0f,  rideY - 21.0f);
        set_pt(hullPts, nHullPts, tailX,         rideY - 34.0f);
        set_pt(hullPts, nHullPts, tailX - 2.0f,  rideY - 8.0f);
        set_pt(hullPts, nHullPts, tailX - 8.0f,  rideY);

        set_pt(cabPts, nCabPts, noseX + 54.0f, rideY - 25.0f);
        set_pt(cabPts, nCabPts, noseX + 82.0f, rideY - 47.0f);
        set_pt(cabPts, nCabPts, tailX - 40.0f, rideY - 47.0f);
        set_pt(cabPts, nCabPts, tailX - 10.0f, rideY - 31.0f);

        frontTopY = rideY - 24.0f;
        rearTopY  = rideY - 34.0f;
    } else if (shape == 2) {
        // Supercar: wedge nose, splitter, low canopy, diffuser
        set_pt(bodyPts, nBodyPts, noseX - 6.0f,  rideY);
        set_pt(bodyPts, nBodyPts, noseX + 2.0f,  rideY - 12.0f);
        set_pt(bodyPts, nBodyPts, noseX + 50.0f, rideY - 20.0f);
        set_pt(bodyPts, nBodyPts, noseX + 80.0f, rideY - 39.0f);
        set_pt(bodyPts, nBodyPts, tailX - 52.0f, rideY - 39.0f);
        set_pt(bodyPts, nBodyPts, tailX - 14.0f, rideY - 24.0f);
        set_pt(bodyPts, nBodyPts, tailX,         rideY - 22.0f);
        set_pt(bodyPts, nBodyPts, tailX - 3.0f,  rideY - 4.0f);
        set_pt(bodyPts, nBodyPts, tailX - 16.0f, rideY);

        set_pt(hullPts, nHullPts, noseX - 6.0f,  rideY);
        set_pt(hullPts, nHullPts, noseX + 2.0f,  rideY - 12.0f);
        set_pt(hullPts, nHullPts, noseX + 50.0f, rideY - 20.0f);
        set_pt(hullPts, nHullPts, tailX,         rideY - 22.0f);
        set_pt(hullPts, nHullPts, tailX - 3.0f,  rideY - 4.0f);
        set_pt(hullPts, nHullPts, tailX - 16.0f, rideY);

        set_pt(cabPts, nCabPts, noseX + 50.0f, rideY - 20.0f);
        set_pt(cabPts, nCabPts, noseX + 80.0f, rideY - 39.0f);
        set_pt(cabPts, nCabPts, tailX - 52.0f, rideY - 39.0f);
        set_pt(cabPts, nCabPts, tailX - 14.0f, rideY - 23.0f);

        frontTopY = rideY - 16.0f;
        rearTopY  = rideY - 44.0f;
    } else {
        // Classic / SUV: tall flat nose, upright windshield, boxy rear tailgate
        set_pt(bodyPts, nBodyPts, noseX + 4.0f,  rideY);
        set_pt(bodyPts, nBodyPts, noseX,         rideY - 24.0f);
        set_pt(bodyPts, nBodyPts, noseX + 8.0f,  rideY - 34.0f);
        set_pt(bodyPts, nBodyPts, noseX + 50.0f, rideY - 36.0f);
        set_pt(bodyPts, nBodyPts, noseX + 70.0f, rideY - 62.0f);
        set_pt(bodyPts, nBodyPts, tailX - 12.0f, rideY - 62.0f);
        set_pt(bodyPts, nBodyPts, tailX - 2.0f,  rideY - 32.0f);
        set_pt(bodyPts, nBodyPts, tailX - 4.0f,  rideY - 4.0f);
        set_pt(bodyPts, nBodyPts, tailX - 10.0f, rideY);

        set_pt(hullPts, nHullPts, noseX + 4.0f,  rideY);
        set_pt(hullPts, nHullPts, noseX,         rideY - 24.0f);
        set_pt(hullPts, nHullPts, noseX + 8.0f,  rideY - 34.0f);
        set_pt(hullPts, nHullPts, tailX - 2.0f,  rideY - 32.0f);
        set_pt(hullPts, nHullPts, tailX - 4.0f,  rideY - 4.0f);
        set_pt(hullPts, nHullPts, tailX - 10.0f, rideY);

        set_pt(cabPts, nCabPts, noseX + 50.0f, rideY - 36.0f);
        set_pt(cabPts, nCabPts, noseX + 70.0f, rideY - 62.0f);
        set_pt(cabPts, nCabPts, tailX - 12.0f, rideY - 62.0f);
        set_pt(cabPts, nCabPts, tailX - 2.0f,  rideY - 32.0f);

        frontTopY = rideY - 35.0f;
        rearTopY  = rideY - 62.0f;
    }

    // Wind streamlines curving smoothly around the chosen profile
    auto eval_stream_y = [&](float x, int lane) -> float {
        float baseH = (lane == 0) ? 14.0f : (lane == 1 ? 26.0f : 39.0f);
        if (x < noseX - 18.0f) return rideY - 12.0f - lane * 13.0f;
        float roofPeak = (shape == 2) ? (rideY - 39.0f) : ((shape == 3) ? (rideY - 62.0f) : (rideY - 48.0f));
        float tailH    = (shape == 3) ? (rideY - 56.0f) : ((shape == 2) ? (rideY - 38.0f) : (rideY - 30.0f));
        float t = clamp_cfg_f((x - (noseX - 18.0f)) / (carLen + 26.0f), 0.0f, 1.0f);
        float arch = (t < 0.45f)
                   ? (t / 0.45f)
                   : (1.0f - ((t - 0.45f) / 0.55f) * (shape == 3 ? 0.15f : 0.60f));
        float targetY = (rideY - 10.0f) + (roofPeak - (rideY - 10.0f)) * clamp_cfg_f(arch, 0.0f, 1.1f);
        if (x > tailX) {
            float post = clamp_cfg_f((x - tailX) / 75.0f, 0.0f, 1.0f);
            float wakeSink = (shape == 3) ? 8.0f : ((shape == 2) ? 4.0f : 14.0f);
            targetY = tailH + post * wakeSink - baseH * 0.45f;
            if (shape == 3) targetY += std::sin(post * 9.0f - phase * 6.0f) * (3.5f + lane * 1.5f);
        } else {
            targetY -= baseH * 0.45f;
        }
        return clamp_cfg_f(targetY, p0.y + 8.0f, groundY - 6.0f);
    };

    float streamStart = p0.x + 14.0f;
    float streamEnd   = splitX - 12.0f;
    for (int lane = 0; lane < 3; ++lane) {
        ImVec2 prevPt(streamStart, eval_stream_y(streamStart, lane));
        const int segs = 28;
        for (int sIdx = 1; sIdx <= segs; ++sIdx) {
            float sx = streamStart + (streamEnd - streamStart) * (static_cast<float>(sIdx) / segs);
            ImVec2 curPt(sx, eval_stream_y(sx, lane));
            bool inWake = (sx > tailX + 4.0f && shape == 3);
            ImU32 lineCol = inWake ? IM_COL32(235, 130, 65, 135) : col_u32(pal.accent, 0.28f);
            dl->AddLine(prevPt, curPt, lineCol, 1.2f);
            prevPt = curPt;
        }
        // Flowing wind pulse along curve
        float pulseT = std::fmod(phase * 0.72f + lane * 0.33f, 1.0f);
        float px0 = streamStart + (streamEnd - streamStart - 28.0f) * pulseT;
        float px1 = px0 + 24.0f;
        ImU32 pCol = (px1 > tailX && shape == 3) ? IM_COL32(245, 150, 75, 225) : col_u32(pal.accent, 0.88f);
        dl->AddLine(ImVec2(px0, eval_stream_y(px0, lane)), ImVec2(px1, eval_stream_y(px1, lane)), pCol, 2.0f);
    }

    // Wake turbulence curls behind SUV / Hatch
    if (shape == 3 || shape == 1) {
        int curls = (shape == 3) ? 3 : 1;
        for (int c = 0; c < curls; ++c) {
            float wx = tailX + 16.0f + c * 17.0f;
            float wy = rideY - (shape == 3 ? 22.0f + c * 11.0f : 20.0f);
            float r  = 6.5f + std::sin(phase * 4.0f + c) * 1.5f;
            dl->AddCircle(ImVec2(wx, wy), r, shape == 3 ? IM_COL32(235, 120, 65, 180) : col_u32(pal.accent, 0.45f), 14, 1.3f);
        }
    }

    // Lead-car dirty air cue on left edge when slipstream active
    float slpPct = g_tel.dbg_slipstream_pct.load(std::memory_order_relaxed);
    if (g_cfg.slipstream_enabled && slpPct > 0.05f) {
        dl->AddRectFilled(ImVec2(p0.x + 8.0f, rideY - 34.0f), ImVec2(p0.x + 26.0f, rideY), col_u32(pal.accentSoft, 0.5f), 3.0f);
        dl->AddText(ImVec2(p0.x + 8.0f, p0.y + 8.0f), col_u32(pal.accent), "DRAFT");
    }

    // Draw body silhouette fill & crisp outline
    dl->AddConvexPolyFilled(hullPts, nHullPts, IM_COL32(34, 41, 52, 235));
    dl->AddConvexPolyFilled(cabPts,  nCabPts,  IM_COL32(34, 41, 52, 235));
    dl->AddPolyline(bodyPts, nBodyPts, col_u32(pal.text, 0.88f), ImDrawFlags_Closed, 1.8f);

    // Supercar rear wing on pylons
    if (shape == 2) {
        dl->AddLine(ImVec2(tailX - 18.0f, rideY - 24.0f), ImVec2(tailX - 14.0f, rideY - 43.0f), col_u32(pal.text), 1.8f);
        dl->AddQuadFilled(ImVec2(tailX - 24.0f, rideY - 45.0f), ImVec2(tailX + 4.0f, rideY - 49.0f),
                          ImVec2(tailX + 3.0f, rideY - 44.0f), ImVec2(tailX - 22.0f, rideY - 42.0f), col_u32(pal.accent));
    }

    // Wheels
    auto draw_side_wheel = [&](float wx) {
        dl->AddCircleFilled(ImVec2(wx, groundY - wRad), wRad, IM_COL32(14, 17, 22, 255), 20);
        dl->AddCircle(ImVec2(wx, groundY - wRad), wRad, col_u32(pal.text, 0.85f), 20, 1.8f);
        dl->AddCircle(ImVec2(wx, groundY - wRad), wRad * 0.56f, col_u32(pal.accent, 0.80f), 16, 1.3f);
    };
    draw_side_wheel(flX);
    draw_side_wheel(rlX);

    // Real front / rear aero downforce arrows scaled by balance + body ceiling
    float fShare = clamp_cfg_f(g_cfg.aero_front_pct / 50.0f, 0.5f, 1.3f);
    float rShare = clamp_cfg_f((100.0f - g_cfg.aero_front_pct) / 50.0f, 0.5f, 1.5f);
    float bodyMul = (shape == 2) ? 1.15f : ((shape == 1) ? 0.85f : ((shape == 0) ? 0.65f : 0.45f));
    auto draw_df_arrow = [&](float ax, float tipY, float len, const char* lbl) {
        float topY = std::max(p0.y + 14.0f, tipY - len);
        dl->AddLine(ImVec2(ax, topY), ImVec2(ax, tipY - 3.0f), col_u32(pal.accent, 0.95f), 2.2f);
        dl->AddTriangleFilled(ImVec2(ax, tipY), ImVec2(ax - 4.5f, tipY - 7.0f), ImVec2(ax + 4.5f, tipY - 7.0f), col_u32(pal.accent));
        dl->AddText(ImVec2(ax - 14.0f, topY - 14.0f), col_u32(pal.textDim), lbl);
    };
    char fLbl[16], rLbl[16];
    std::snprintf(fLbl, sizeof(fLbl), "F %.0f%%", g_cfg.aero_front_pct);
    std::snprintf(rLbl, sizeof(rLbl), "R %.0f%%", 100.0f - g_cfg.aero_front_pct);
    draw_df_arrow(frontVecX, frontTopY - 2.0f, 14.0f * bodyMul * fShare, fLbl);
    draw_df_arrow(rearVecX,  rearTopY  - 2.0f, 14.0f * bodyMul * rShare, rLbl);

    // Right pane: exact aerodynamic traits & pros/cons of selected body
    float rx = splitX + 12.0f;
    float rw = p1.x - rx - 8.0f;
    const char* sTitle = L(body_shape_name_en(static_cast<BodyShape>(shape)), body_shape_name_ru(static_cast<BodyShape>(shape)));
    const char* maxStr = (shape == 0) ? "Max 0.14 G | >100 km/h"
                       : (shape == 1) ? "Max 0.23 G | >90 km/h"
                       : (shape == 2) ? "Max 0.28 G | >90 km/h"
                                      : "Max 0.08 G | >110 km/h";
    const char* proTxt = (shape == 0) ? L("+ Clean laminar flow\n+ Top straight speed", "+ Чистый поток, низкий Cd\n+ Макс. скорость по прямой")
                       : (shape == 1) ? L("+ Balanced corner grip\n+ Predictable lift-off", "+ Баланс прижима и драга\n+ Стабильный вход в поворот")
                       : (shape == 2) ? L("+ Strong splitter + wing\n+ High-speed corner stability", "+ Макс. прижим на дуге 150+\n+ Стойкость к сносу/рысканью")
                                      : L("+ High ground clearance\n+ Soft speed limit feel", "+ Большой клиренс на ямах\n+ Нейтральный баланс осей");
    const char* conTxt = (shape == 0) ? L("- Light downforce >220", "- Мало прижима свыше 220")
                       : (shape == 1) ? L("- Moderate wake drag", "- Срыв потока за кормой")
                       : (shape == 2) ? L("- Wing drag trims Vmax", "- Крыло режет максималку")
                                      : L("- Heavy drag wall >150", "- Стена воздуха выше 150");

    ImGui::PushClipRect(ImVec2(rx, p0.y + 6.0f), ImVec2(p1.x - 6.0f, p1.y - 6.0f), true);
    dl->AddText(ImVec2(rx, p0.y + 10.0f), col_u32(pal.accent), sTitle);
    dl->AddText(ImVec2(rx, p0.y + 28.0f), col_u32(pal.textDim), maxStr);
    dl->AddLine(ImVec2(rx, p0.y + 46.0f), ImVec2(rx + rw, p0.y + 46.0f), col_u32(pal.border, 0.6f), 1.0f);
    dl->AddText(ImVec2(rx, p0.y + 52.0f), IM_COL32(115, 220, 145, 240), proTxt);
    dl->AddText(ImVec2(rx, p0.y + 98.0f), IM_COL32(235, 145, 95, 240), conTxt);
    ImGui::PopClipRect();

    ImGui::Dummy(ImVec2(w, h));
    ImGui::Spacing();

    ImGui::TextUnformatted(L("Body Silhouette (sets realistic downforce ceiling):", "Тип кузова (задаёт честный потолок прижима):"));
    const char* bNames[4] = {
        L("Sedan", "Седан"),
        L("Hatch / Coupe", "Хэтч / Купе"),
        L("Supercar", "Суперкар"),
        L("Classic / SUV", "Классика / SUV")
    };
    float bw = (ImGui::GetContentRegionAvail().x - 18.0f) * 0.25f;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 6.0f);
        char bb[32]; std::snprintf(bb, sizeof(bb), "%s##bs%d", bNames[i], i);
        if (pill_button(bb, g_cfg.body_shape == i, ImVec2(bw, 28), pal)) {
            apply_body_shape(i, true);
        }
    }

    ImGui::Spacing();
    if (ImGui::Checkbox(L("Auto Cd from Body / Wiki", "Авто Cd от кузова / Вики"), &g_cfg.aero_cd_auto) && g_cfg.aero_cd_auto) {
        apply_body_shape(g_cfg.body_shape, true);
    }
    ImGui::BeginDisabled(g_cfg.aero_cd_auto);
    ImGui::SliderFloat(L("Drag Coefficient (Cd)", "Коэффициент сопротивления Cd"), &g_cfg.aero_cd, 0.22f, 0.55f, "%.2f");
    ImGui::EndDisabled();

    ImGui::SliderFloat(L("Aero Balance (Front %)", "Баланс прижима (Перёд %)"), &g_cfg.aero_front_pct, 25.0f, 65.0f, "%.0f%% F / Rear");
    ImGui::Checkbox(L("Traffic Slipstream (Draft behind traffic)", "Слипстрим (Воздушный мешок за авто)"), &g_cfg.slipstream_enabled);

    float dfG = g_tel.dbg_downforce_g.load(std::memory_order_relaxed);
    float drG = g_tel.dbg_drag_g.load(std::memory_order_relaxed);
    float slp = g_tel.dbg_slipstream_pct.load(std::memory_order_relaxed) * 100.0f;
    float sDist = g_tel.dbg_slipstream_dist.load(std::memory_order_relaxed);
    ImGui::TextDisabled(L("Live Aero -> Downforce: %.3f G | Drag: %.3f G | Slipstream: %.0f%% (%.1f m)",
                          "Сейчас -> Прижим: %.3f G | Сопротивление: %.3f G | Слипстрим: %.0f%% (%.1f м)"),
                        dfG, drG, slp, sDist);
}

void draw_page_brakes(const ThemePalette& pal) {
    draw_section_label(L("BRAKES & THERMAL FADE", "ТОРМОЗА И ПЕРЕГРЕВ"), pal);
    ImGui::Spacing();

    const char* bNames[4] = {
        L("Cast Iron", "Чугун"),
        L("Sport Drilled", "Перфорация"),
        L("Slotted Ceramic", "Керамика"),
        L("Carbon-Ceramic", "Карбон-керамика")
    };
    const char* bSub[4] = {
        L("Fade >430 C", "Перегрев >430 C"),
        L("Fade >560 C", "Перегрев >560 C"),
        L("Fade >700 C", "Перегрев >700 C"),
        L("Cold <130 C | Max 850 C", "Холод <130 C | До 850 C")
    };

    float cardW = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
    for (int i = 0; i < 4; ++i) {
        if (i % 2 == 1) ImGui::SameLine(0.0f, 10.0f);
        char id[16]; std::snprintf(id, sizeof(id), "brk_%d", i);
        if (select_card(id, bNames[i], bSub[i], g_cfg.brake_type == i, ImVec2(cardW, 48.0f), pal)) {
            apply_brake_type(i);
        }
    }

    ImGui::Spacing();
    // Brake rotor visual preview (distinct visual per rotor type!) + live 4-corner temps
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float rw = ImGui::GetContentRegionAvail().x;
    float rh = 92.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + rw, p0.y + rh), col_u32(pal.card), 8.0f);
    dl->AddRect(p0, ImVec2(p0.x + rw, p0.y + rh), col_u32(pal.border), 8.0f, 0, 1.0f);

    float maxBT = g_tel.dbg_brake_temp[0].load(std::memory_order_relaxed);
    for (int i = 1; i < 4; ++i) {
        float t = g_tel.dbg_brake_temp[i].load(std::memory_order_relaxed);
        if (t > maxBT) maxBT = t;
    }
    int btIdx = clamp_cfg_i(g_cfg.brake_type, 0, 3);
    ImVec2 rc(p0.x + 56.0f, p0.y + rh * 0.5f);
    ImU32 rCol = brake_temp_color(maxBT, btIdx);
    float outerR = (btIdx == 3) ? 31.0f : (btIdx >= 1 ? 28.5f : 26.0f);
    float hatR   = (btIdx == 3) ? 14.0f : 12.5f;
    ImU32 faceFill = (btIdx == 0) ? IM_COL32(95, 102, 114, 210)
                   : (btIdx == 1) ? IM_COL32(125, 134, 148, 220)
                   : (btIdx == 2) ? IM_COL32(148, 154, 165, 225)
                                  : IM_COL32(62, 60, 68, 235);
    dl->AddCircleFilled(rc, outerR, faceFill, 32);
    dl->AddCircle(rc, outerR, rCol, 32, (btIdx >= 2) ? 3.5f : 2.5f);
    dl->AddCircleFilled(rc, hatR, IM_COL32(24, 27, 34, 245), 24);
    dl->AddCircle(rc, hatR, col_u32(pal.border), 24, 1.8f);

    if (btIdx == 1) {
        for (int s = 0; s < 8; ++s) {
            float a = s * 0.785398f;
            for (int r = 0; r < 2; ++r) {
                float rad = 17.5f + r * 5.8f;
                float aa = a + r * 0.16f;
                dl->AddCircleFilled(ImVec2(rc.x + std::cos(aa) * rad, rc.y + std::sin(aa) * rad),
                                    1.6f, IM_COL32(14, 17, 22, 240), 8);
            }
        }
    } else if (btIdx == 2) {
        dl->AddCircle(rc, outerR - 4.0f, IM_COL32(45, 50, 58, 180), 28, 1.0f);
        for (int s = 0; s < 8; ++s) {
            float a = s * 0.785398f;
            ImVec2 i0(rc.x + std::cos(a) * 15.0f, rc.y + std::sin(a) * 15.0f);
            ImVec2 i1(rc.x + std::cos(a + 0.30f) * (outerR - 2.0f), rc.y + std::sin(a + 0.30f) * (outerR - 2.0f));
            dl->AddLine(i0, i1, IM_COL32(16, 20, 26, 235), 2.1f);
        }
    } else if (btIdx == 3) {
        dl->AddCircle(rc, (outerR + hatR) * 0.5f, IM_COL32(85, 82, 74, 120), 28, 1.2f);
        for (int s = 0; s < 10; ++s) {
            float a = s * 0.628318f;
            dl->AddCircleFilled(ImVec2(rc.x + std::cos(a) * (hatR + 1.5f), rc.y + std::sin(a) * (hatR + 1.5f)),
                                1.6f, IM_COL32(200, 165, 75, 235), 8);
            for (int r = 0; r < 2; ++r) {
                float rad = 19.0f + r * 5.8f;
                float aa = a + r * 0.14f;
                dl->AddCircleFilled(ImVec2(rc.x + std::cos(aa) * rad, rc.y + std::sin(aa) * rad),
                                    1.5f, IM_COL32(18, 20, 24, 245), 8);
            }
        }
    }

    ImU32 calCol = (btIdx == 0) ? IM_COL32(130, 140, 155, 245)
                 : (btIdx == 1) ? IM_COL32(215, 65, 65, 245)
                 : (btIdx == 2) ? col_u32(pal.accent)
                                : IM_COL32(225, 175, 55, 250);
    dl->PathArcTo(rc, outerR + 1.5f, (btIdx >= 2 ? -0.78f : -0.58f), (btIdx >= 2 ? 0.72f : 0.55f), 14);
    dl->PathStroke(calCol, 0, (btIdx == 3) ? 10.0f : (btIdx >= 1 ? 8.5f : 7.0f));

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 108.0f, p0.y + 16.0f));
    ImGui::BeginGroup();
    const char* lbl[4] = { "FL", "FR", "RL", "RR" };
    for (int i = 0; i < 4; ++i) {
        float t = g_tel.dbg_brake_temp[i].load(std::memory_order_relaxed);
        if (i % 2 == 1) ImGui::SameLine(0.0f, 24.0f);
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(brake_temp_color(t, btIdx)), "%s: %.0f C", lbl[i], t);
    }
    ImGui::TextDisabled(L("Peak temp: %.0f C | %s", "Макс. температура: %.0f C | %s"), maxBT, bNames[btIdx]);
    ImGui::EndGroup();

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + rh + 8.0f));
    ImGui::SliderFloat(L("Brake Bias (Front %)", "Тормозной баланс (Перёд %)"), &g_cfg.brake_bias_pct, 50.0f, 75.0f, "%.0f%% F");
    ImGui::SliderFloat(L("Pedal Force (%)", "Усилие педали (%)"), &g_cfg.brake_force_pct, 60.0f, 130.0f, "%.0f%%");
}

void draw_page_ffb(const ThemePalette& pal) {
    draw_section_label(L("FORCE FEEDBACK MIXER", "НАСТРОЙКА ОТДАЧИ РУЛЯ (FFB)"), pal);
    ImGui::Spacing();

    ImGui::Checkbox(L("Enable Car FFB", "Включить отдачу руля (FFB)"), &g_cfg.ffb_enabled);
    ImGui::SameLine(0.0f, 20.0f);
    ImGui::Checkbox(L("Invert FFB", "Инверсия FFB"), &g_cfg.ffb_invert);
    ImGui::SameLine(0.0f, 20.0f);
    if (pill_button(L("Reset Defaults", "Сброс настроек"), false, ImVec2(125, 24), pal)) {
        reset_ffb_stock_preset();
    }

    ImGui::Spacing();
    bool dReady  = g_tel.dbg_ffb_ready.load(std::memory_order_relaxed);
    bool dAttach = g_tel.dbg_dinput_attached.load(std::memory_order_relaxed);
    bool hwDamp  = g_tel.dbg_hw_damper_ok.load(std::memory_order_relaxed);
    bool hwFric  = g_tel.dbg_hw_friction_ok.load(std::memory_order_relaxed);
    ImGui::TextColored(dReady ? ImVec4(0.45f, 0.88f, 0.55f, 1.0f) : pal.textDim, "%s",
                       dReady ? (hwDamp || hwFric
                                    ? L("Status: Native DirectInput8 FFB Active (HW Damper/Friction)", "Статус: Нативный DI8 FFB активен (HW Демпфер/Трение)")
                                    : L("Status: DirectInput8 FFB Active (Pure Force)", "Статус: DI8 FFB активен (Pure Force)"))
                              : (dAttach ? L("Status: Ready (Waiting for driving / wheel)", "Статус: Готово (Ожидание выезда / руля)")
                                         : L("Status: FFB Steering Wheel Not Found", "Статус: Руль с отдачей (FFB) не найден")));

    // Live FFB force + clipping bar
    float ffbTot = g_tel.dbg_ffb_total.load(std::memory_order_relaxed);
    bool  ffbClip = g_tel.dbg_ffb_clip.load(std::memory_order_relaxed);
    ImVec2 b0 = ImGui::GetCursorScreenPos();
    float bw = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(b0, ImVec2(b0.x + bw, b0.y + 14.0f), col_u32(pal.card), 4.0f);
    float mag = std::fabs(ffbTot);
    if (mag > 1.0f) mag = 1.0f;
    dl->AddRectFilled(b0, ImVec2(b0.x + bw * mag, b0.y + 14.0f),
                      ffbClip ? IM_COL32(235, 65, 65, 245) : col_u32(pal.accent), 4.0f);
    dl->AddRect(b0, ImVec2(b0.x + bw, b0.y + 14.0f), col_u32(pal.border), 4.0f, 0, 1.0f);
    ImGui::Dummy(ImVec2(bw, 16.0f));
    ImGui::TextDisabled(L("Output Force: %.0f%% | Clipping: %s", "Сила на руле: %.0f%% | Перегруз: %s"),
                        mag * 100.0f, ffbClip ? "CLIP!" : "OK");

    ImGui::Separator();
    ImGui::BeginDisabled(!g_cfg.ffb_enabled);
    ImGui::SliderFloat(L("Overall Gain (%)", "Общая сила (Overall Gain)"), &g_cfg.ffb_overall_gain, 0.0f, 200.0f, "%.0f%%");
    ImGui::SliderFloat(L("Steering Weight (%)", "Усилие и тяжесть руля (%)"), &g_cfg.ffb_sat_gain, 20.0f, 180.0f, "%.0f%%");
    ImGui::SliderFloat(L("Understeer Lightening (%)", "Ослабление при сносе передка (%)"), &g_cfg.ffb_understeer_drop, 0.0f, 80.0f, "%.0f%%");
    ImGui::SliderFloat(L("Oversteer Countersteer (%)", "Самовозврат при заносе (%)"), &g_cfg.ffb_oversteer_sat, 0.0f, 180.0f, "%.0f%%");
    ImGui::SliderFloat(L("Kerb & Bump Impacts (%)", "Поребрики и удары (Kerb / Bump %)"), &g_cfg.ffb_bump_gain, 0.0f, 150.0f, "%.0f%%");
    ImGui::SliderFloat(L("Road Surface Effects (%)", "Покрытие и обочина (Road Effects %)"), &g_cfg.ffb_road_gain, 0.0f, 150.0f, "%.0f%%");
    ImGui::SliderFloat(L("Tire Scrub & Brake Lockup (%)", "Вибрация скольжения и блокировки (%)"), &g_cfg.ffb_scrub_gain, 0.0f, 150.0f, "%.0f%%");
    ImGui::SliderFloat(L("Min Force (Gear Wheels)", "Мин. усилие (для шестерёнчатых рулей)"), &g_cfg.ffb_min_force, 0.0f, 25.0f, "%.1f%%");
    ImGui::SliderFloat(L("Steering Damper & Friction", "Демпфер руля и трение шин"), &g_cfg.ffb_damper, 0.0f, 60.0f, "%.0f%%");
    ImGui::SliderFloat(L("Engine & Column Resonance", "Резонанс двигателя и рулевой"), &g_cfg.ffb_engine_res, 0.0f, 100.0f, "%.0f%%");
    ImGui::EndDisabled();
}

void draw_page_suspension(const ThemePalette& pal) {
    draw_section_label(L("SUSPENSION, WEIGHT DISTRIBUTION & COILOVERS", "ПОДВЕСКА, РАЗВЕСОВКА И КОЙЛОВЕРЫ"), pal);
    ImGui::Spacing();

    const char* sNames[3] = { L("Comfort", "Комфорт"), L("Sport", "Спорт"), L("Track", "Трек") };
    const char* sSub[3] = {
        L("+ Smooth bumps | - Soft roll", "+ Мягкие кочки | - Крены"),
        L("+ Balanced road/canyon", "+ Баланс трасса/город"),
        L("+ Zero roll | - Harsh bumps", "+ Ноль крена | - Жёстко")
    };
    float cw = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 8.0f);
        char id[16]; std::snprintf(id, sizeof(id), "susp_%d", i);
        if (select_card(id, sNames[i], sSub[i], g_cfg.susp_preset == i, ImVec2(cw, 48.0f), pal)) {
            apply_susp_preset(i);
        }
    }

    ImGui::Spacing();
    ImGui::Checkbox(L("Curb & Bump Stabilization", "Стабилизация на стыках и бордюрах"), &g_cfg.bump_stability);
    ImGui::SliderFloat(L("Anti-Roll Bars (Corner Tilt)", "Стабилизаторы (крен в поворотах)"), &g_cfg.anti_roll, 0.0f, 1.50f, "%.2f");
    ImGui::SliderFloat(L("Anti-Pitch (Brake Dive / Squat)", "Анти-клевок (при торможении / старте)"), &g_cfg.anti_pitch, 0.0f, 1.50f, "%.2f");
    ImGui::SliderFloat(L("Weight Transfer Sensitivity", "Перенос веса (Weight Transfer)"), &g_cfg.weight_transfer, 0.0f, 1.50f, "%.2f");
    ImGui::SliderFloat(L("Anti-Bounce (Highway waves)", "Анти-подскок на волнах"), &g_cfg.anti_bounce, 0.0f, 1.00f, "%.2f");
    ImGui::SliderFloat(L("Chassis Bump & Slip Feedback", "Отклик стыков в кузов"), &g_cfg.speed_rumble, 0.0f, 1.00f, "%.2f");

    ImGui::Separator();
    if (ImGui::Checkbox(L("Auto Static Weight (F/R)", "Авто-развесовка П/З"), &g_cfg.weight_front_auto) && g_cfg.weight_front_auto) {
        g_cfg.weight_front_pct = auto_front_weight_for_class(static_cast<CarClass>(g_tel.detected_class.load(std::memory_order_relaxed)));
    }
    ImGui::BeginDisabled(g_cfg.weight_front_auto);
    ImGui::SliderFloat(L("Static Front Weight (%)", "Развесовка (Перёд %)"), &g_cfg.weight_front_pct, 40.0f, 62.0f, "%.0f%% F");
    ImGui::EndDisabled();
}

void draw_page_system(const ThemePalette& pal) {
    draw_section_label(L("ELECTRONICS, DIFFERENTIAL, DRIVETRAIN & GEARBOX", "ЭЛЕКТРОНИКА, ДИФФЕРЕНЦИАЛ И ПРИВОД"), pal);
    ImGui::Spacing();

    // Compact OFF/ON + Slider 1..10 (as refined with critic)
    bool absOn = (g_cfg.abs_level > 0);
    if (pill_button(absOn ? "ABS: ON##abstog" : "ABS: OFF##abstog", absOn, ImVec2(92, 24), pal)) {
        apply_abs_level(absOn ? 0 : 6);
    }
    ImGui::SameLine();
    int absVal = absOn ? g_cfg.abs_level : 1;
    ImGui::BeginDisabled(!absOn);
    ImGui::SetNextItemWidth(210.0f);
    if (ImGui::SliderInt(L("ABS Level (1 Soft - 10 Track)", "Уровень ABS (1 Soft - 10 Track)"), &absVal, 1, 10)) {
        apply_abs_level(absVal);
    }
    ImGui::EndDisabled();

    bool espOn = (g_cfg.esp_level > 0);
    if (pill_button(espOn ? "TC/ESP: ON##tctog" : "TC/ESP: OFF##tctog", espOn, ImVec2(92, 24), pal)) {
        apply_esp_level(espOn ? 0 : 5);
    }
    ImGui::SameLine();
    int espVal = espOn ? g_cfg.esp_level : 1;
    ImGui::BeginDisabled(!espOn);
    ImGui::SetNextItemWidth(210.0f);
    if (ImGui::SliderInt(L("TC / ESP Level (1 Loose - 10 Strict)", "Уровень TC/ESP (1 Loose - 10 Строгий)"), &espVal, 1, 10)) {
        apply_esp_level(espVal);
    }
    ImGui::EndDisabled();

    const char* assistDesc = (!absOn && !espOn) ? L("Raw mechanical driving (no assists).", "Чистая механика без помощников.")
        : (g_cfg.esp_level <= 3 ? L("Sport/Loose: allows playful tail angles & late ABS.", "Спорт-допуск: позволяет заносить корму и поздно срабатывает.")
        : (g_cfg.esp_level <= 7 ? L("Balanced Road/Track stability.", "Оптимальный баланс для трассы и серпантинов.")
                                 : L("Strict Track/Wet cut: instant yaw & slip catch.", "Жёсткий контроль: мгновенно тушит занос и срыв.")));
    ImGui::TextDisabled("%s", assistDesc);

    ImGui::Separator();
    // 3 Diff Cards
    const char* dNames[3] = { L("Open Diff", "Открытый"), L("1.5-2 Way LSD", "Блокировка LSD"), L("Welded", "Заварка") };
    const char* dSub[3]   = { L("Inside wheel spins", "Тяга уходит в букс"), L("Controlled lock", "Стабильный докрут"), L("Locked >15 km/h", "Мягко до 15 км/ч") };
    float cw = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 8.0f);
        char id[16]; std::snprintf(id, sizeof(id), "diff_%d", i);
        if (select_card(id, dNames[i], dSub[i], g_cfg.diff_type == i, ImVec2(cw, 44.0f), pal)) {
            g_cfg.diff_type = i;
        }
    }
    if (g_cfg.diff_type == 1) {
        ImGui::SliderFloat(L("LSD Lock (%)", "Жёсткость LSD (%)"), &g_cfg.lsd_lock_pct, 10.0f, 95.0f, "%.0f%%");
    }

    ImGui::SliderFloat(L("Steering Stabilizer", "Стабилизация руля"), &g_cfg.steer_stabilizer, 0.0f, 1.0f, "%.2f");

    // Drivetrain selector
    int detDrv = g_tel.detected_drive.load(std::memory_order_relaxed);
    char autoLbl[32];
    std::snprintf(autoLbl, sizeof(autoLbl), "%s (%s)", L("Auto", "Авто"), drive_type_name(detDrv ? static_cast<DriveType>(detDrv) : DriveType::RWD));
    ImGui::TextUnformatted(L("Drivetrain:", "Привод:"));
    const char* drvBtns[4] = { autoLbl, "FWD", "RWD", "AWD" };
    for (int i = 0; i < 4; ++i) {
        ImGui::SameLine();
        char db[48]; std::snprintf(db, sizeof(db), "%s##dr%d", drvBtns[i], i);
        if (pill_button(db, g_cfg.drive_override == i, ImVec2(i == 0 ? 96.0f : 56.0f, 24.0f), pal)) {
            g_cfg.drive_override = i;
        }
    }

    ImGui::Separator();
    // Gearbox + Shift-Lock guard
    ControlShifterType cst = static_cast<ControlShifterType>(g_tel.control_shifter.load(std::memory_order_relaxed));
    bool isManualShift = (cst == ControlShifterType::Manual || cst == ControlShifterType::HShifter);
    ImGui::TextUnformatted(L("Gearbox Mode:", "Режим КПП:"));
    const char* shNames[3] = { L("Normal", "Обычный"), "Shift-Lock", "Rev-Match" };
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        bool lockedOut = (i == 1 && !isManualShift && cst != ControlShifterType::Unknown);
        ImGui::BeginDisabled(lockedOut);
        char sb[32]; std::snprintf(sb, sizeof(sb), "%s##sh%d", shNames[i], i);
        if (pill_button(sb, g_cfg.shifter_mode == i, ImVec2(92, 24), pal)) {
            g_cfg.shifter_mode = i;
        }
        ImGui::EndDisabled();
    }
    if (!isManualShift && cst != ControlShifterType::Unknown) {
        ImGui::TextDisabled("%s", L("Shift-Lock blocked on Automatic/Arcade gearbox.", "Shift-Lock заблокирован на АКПП (только механика/секвенталка)."));
        if (g_cfg.shifter_mode == 1) g_cfg.shifter_mode = 0;
    }

    ImGui::Checkbox(L("Downshift Protection (Sequential)", "Защита от перекрута при сбросе (Секвенталка)"), &g_cfg.downshift_protect);
    if (g_cfg.downshift_protect) {
        ImGui::Indent(18.0f);
        char dsTxt[96];
        if (g_ui.binding_downshift_btn) {
            std::snprintf(dsTxt, sizeof(dsTxt), "%s", L("Press Shift-Down paddle/key...", "Нажмите лепесток/клавишу сброса..."));
        } else if (g_cfg.seq_down_joy_btn > 0) {
            std::snprintf(dsTxt, sizeof(dsTxt), L("Downshift: Wheel Btn #%d", "Сброс: Кнопка руля #%d"), g_cfg.seq_down_joy_btn);
        } else if (g_cfg.seq_down_dik > 0) {
            std::snprintf(dsTxt, sizeof(dsTxt), L("Downshift: Key #%d", "Сброс: Клавиша #%d"), g_cfg.seq_down_dik);
        } else {
            std::snprintf(dsTxt, sizeof(dsTxt), "%s", L("Downshift: Auto-learn on first downshift", "Сброс: Авто-захват при первом понижении"));
        }
        ImGui::TextColored(g_ui.binding_downshift_btn ? pal.accent : pal.textDim, "%s", dsTxt);
        ImGui::SameLine();
        if (pill_button(g_ui.binding_downshift_btn ? L("Cancel##dsb", "Отмена##dsb") : L("Bind##dsb", "Назначить##dsb"),
                        g_ui.binding_downshift_btn, ImVec2(92, 22), pal))
        {
            g_ui.binding_downshift_btn = !g_ui.binding_downshift_btn;
            if (g_ui.binding_downshift_btn) {
                g_ui.binding_joy_btn = false;
                g_tel.last_di_kbd_ofs.store(0, std::memory_order_relaxed);
                g_tel.last_di_kbd_ms.store(0, std::memory_order_relaxed);
            }
        }
        if (g_cfg.seq_down_joy_btn > 0 || g_cfg.seq_down_dik > 0) {
            ImGui::SameLine();
            if (pill_button(L("Reset##dsr", "Сброс##dsr"), false, ImVec2(64, 22), pal)) {
                g_cfg.seq_down_joy_btn = 0;
                g_cfg.seq_down_dik = 0;
                g_tel.active_seq_down_btn.store(0, std::memory_order_relaxed);
                g_tel.active_seq_down_dev.store(nullptr, std::memory_order_relaxed);
                g_tel.active_seq_down_dik.store(0, std::memory_order_relaxed);
                save_config();
            }
        }
        ImGui::Unindent(18.0f);
    }

    ImGui::Checkbox(L("Launch Control", "Launch Control"), &g_cfg.launch_control);
    if (g_cfg.launch_control) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("##lrpm", &g_cfg.launch_rpm, 2800.0f, 6200.0f, "%.0f RPM");
    }
    ImGui::Checkbox(L("Drift Mode & Hydro Handbrake", "Режим Дрифта и Гидроручник"), &g_cfg.drift_mode);
    if (g_cfg.drift_mode) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat(L("Strength", "Усилие"), &g_cfg.handbrake_strength, 0.30f, 1.30f, "%.2f");
    }
}

void draw_page_settings(const ThemePalette& pal) {
    draw_section_label(L("SETTINGS, OVERLAYS & GAME SETUP", "НАСТРОЙКИ, ОВЕРЛЕЙ И СОВЕТЫ ПО ИГРЕ"), pal);
    ImGui::Spacing();

    ImGui::TextUnformatted(L("Language:", "Язык:"));
    ImGui::SameLine();
    if (pill_button("English##lg0", g_cfg.ui_lang == 0, ImVec2(80, 24), pal)) g_cfg.ui_lang = 0;
    ImGui::SameLine();
    if (pill_button("Русский##lg1", g_cfg.ui_lang == 1, ImVec2(80, 24), pal)) g_cfg.ui_lang = 1;

    ImGui::TextUnformatted(L("Color Theme:", "Цветовая тема:"));
    const char* tNames[4] = { "Hydrogen Dark", "Carbon Slate", "Cobalt Steel", "Ember Dark" };
    for (int i = 0; i < 4; ++i) {
        ImGui::SameLine();
        char tb[32]; std::snprintf(tb, sizeof(tb), "%s##th%d", tNames[i], i);
        if (pill_button(tb, g_cfg.ui_theme == i, ImVec2(102, 24), pal)) {
            g_cfg.ui_theme = i;
            apply_hydrogen_theme(i);
        }
    }

    ImGui::Separator();
    ImGui::Checkbox(L("Mini-HUD Telemetry", "Показывать Mini-HUD"), &g_cfg.mini_hud_enabled);
    ImGui::SameLine();
    if (pill_button(g_cfg.mini_hud_mode == 1 ? L("Mode: Full HUD", "Вид: Полный HUD") : L("Mode: Compact", "Вид: Компакт"),
                    true, ImVec2(150, 22), pal)) {
        g_cfg.mini_hud_mode = (g_cfg.mini_hud_mode == 1) ? 0 : 1;
    }
    ImGui::SameLine();
    if (pill_button(L("Reset Position", "Сброс позиции"), false, ImVec2(115, 22), pal)) {
        g_cfg.mini_hud_x = -1.0f;
        g_cfg.mini_hud_y = -1.0f;
        g_ui.reset_hud_pos = true;
    }
    ImGui::SliderFloat(L("Mini-HUD Scale", "Масштаб Mini-HUD"), &g_cfg.mini_hud_scale, 0.70f, 1.80f, "%.2fx");

    ImGui::Checkbox(L("Speed Motion Blur (Alt+F9)", "Размытие скорости (Alt+F9)"), &g_cfg.blur_enabled);
    if (g_cfg.blur_enabled) {
        ImGui::SliderFloat(L("Blur Start (km/h)", "Старт размытия (км/ч)"), &g_cfg.start_kmh, 30.0f, 180.0f, "%.0f km/h");
        ImGui::SliderFloat(L("Blur Strength", "Сила размытия"), &g_cfg.strength, 0.005f, 0.080f, "%.3f");
        ImGui::SliderInt(L("Blur Quality", "Качество размытия"), &g_cfg.samples, 4, 16);
    }
    ImGui::Checkbox(L("Auto-apply Class Presets on Car Change", "Авто-пресеты класса при смене авто"), &g_cfg.auto_preset);

    ImGui::Separator();
    if (g_ui.binding_joy_btn) {
        ImGui::TextColored(pal.accent, "%s", L("Press any wheel button now...", "Нажми любую кнопку на руле..."));
        ImGui::SameLine();
        if (pill_button(L("Cancel", "Отмена"), false, ImVec2(80, 22), pal)) g_ui.binding_joy_btn = false;
    } else {
        ImGui::Text(L("Menu Hotkey: b%d | Insert | Alt+F6", "Кнопка меню: b%d | Insert | Alt+F6"), g_cfg.menu_joy_btn);
        ImGui::SameLine();
        if (pill_button(L("Bind Wheel Button", "Назначить на руль"), false, ImVec2(140, 24), pal)) {
            g_ui.binding_joy_btn = true;
        }
    }

    ImGui::Checkbox(L("Internet Access (Car Lookup & Updates)", "Доступ в сеть (Поиск авто и обновы)"), &g_cfg.allow_net);
    ImGui::SameLine();
    ImGui::Checkbox(L("Update Notifications", "Уведомления об обновах"), &g_cfg.show_update_toast);

    // Reference ETS2 in-game slider settings (so physics matches for all users!)
    ImGui::Separator();
    draw_section_label(L("Recommended ETS2 Game Settings:", "Рекомендуемые настройки в самой ETS2:"), pal);
    ImGui::TextWrapped("%s", L(
        "Braking Intensity: 50% | Truck Stability: 75-100% | Trailer Stability: 50-75% | "
        "Suspension Stiffness: 75-100% | Driveshaft Torque: 30-50% | Steering Sensitivity: 100%. Disable third-party physics.sii mods.",
        "Интенсивность торможения: 50% | Устойчивость тягача: 75-100% | Жёсткость подвески: 75-100% | "
        "Момент кардана: 30-50% | Чувствительность руля: 100%. Отключите сторонние моды на физику!"));

    if (ImGui::TreeNode(L("Advanced Modules & Diagnostics", "Дополнительные модули и диагностика"))) {
        ImGui::Checkbox(L("Force Feedback Override", "Перехват отдачи руля (FFB)"), &g_cfg.mod_ffb_hook);
        ImGui::Checkbox(L("Differential Simulation", "Симуляция дифференциала"), &g_cfg.mod_diff_hook);
        ImGui::Checkbox(L("Launch Control & Rev-Match", "Launch Control и перегазовка"), &g_cfg.mod_gas_hook);
        ImGui::Checkbox(L("Traffic Slipstream", "Слипстрим за трафиком"), &g_cfg.mod_raycast);
        ImGui::Checkbox(L("Surface Grip Physics", "Сцепление по типам покрытия"), &g_cfg.mod_surfaces);
        ImGui::TextDisabled(L("Ticks: %u | Wheel Sync: %d | Traffic Radar: %d",
                              "Тики физики: %u | Синхр. колёс: %d | Радар трафика: %d"),
                            g_tel.dbg_ticks.load(), g_tel.dbg_angvel_hook_ok.load() ? 1 : 0, g_tel.dbg_raycast_ready.load() ? 1 : 0);
        ImGui::TreePop();
    }
}

void draw_page_updater(const ThemePalette& pal) {
    draw_section_label(L("CAR SPEC LOOKUP & UPDATES", "ПОИСК ХАРАКТЕРИСТИК АВТО И ОБНОВЫ"), pal);
    ImGui::Spacing();

    char remote[32];
    github_upd::get_remote_ver(remote, sizeof(remote));
    bool updAvail = github_upd::g_available.load(std::memory_order_relaxed);
    ImGui::Text(L("Current Version: v%s | Latest GitHub: %s", "Текущая версия: v%s | На GitHub: %s"),
                PLUGIN_VERSION_STR, remote[0] ? remote : (github_upd::g_checking.load() ? L("Checking...", "Проверка...") : L("Up to date / Unknown", "Актуальна / Нет связи")));
    if (pill_button(L("Check Updates Now", "Проверить обновы"), false, ImVec2(145, 26), pal)) {
        github_upd::start(true);
    }
    if (updAvail) {
        ImGui::SameLine();
        if (pill_button(L("Open GitHub Release", "Открыть релиз"), true, ImVec2(150, 26), pal)) {
            ShellExecuteA(nullptr, "open", "https://github.com/Fel1neee/ets2-car-enhance/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    char carNm[128], slug[96];
    get_car_name(carNm, sizeof(carNm));
    get_car_slug(slug, sizeof(slug));
    static uint32_t s_lastWikiGen = 0;
    uint32_t curGen = g_tel.config_gen.load(std::memory_order_relaxed);
    if ((!g_wikiInitFromCar || s_lastWikiGen != curGen) && std::strcmp(carNm, "Not loaded") != 0) {
        wiki_parser::split_car_fields(carNm, g_wikiBrand, sizeof(g_wikiBrand),
                                      g_wikiModel, sizeof(g_wikiModel),
                                      g_wikiGen, sizeof(g_wikiGen));
        g_wikiInitFromCar = true;
        s_lastWikiGen = curGen;
    }

    ImGui::TextUnformatted(L("Car Spec Search (Built-in Database + Wikipedia):", "Поиск авто (Встроенная база + Wikipedia):"));
    float halfW = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
    ImGui::SetNextItemWidth(halfW);
    ImGui::InputTextWithHint("##wbrand", L("Brand (e.g. Chevrolet)", "Марка (напр. Chevrolet)"), g_wikiBrand, sizeof(g_wikiBrand));
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::SetNextItemWidth(halfW);
    ImGui::InputTextWithHint("##wmodel", L("Model (e.g. Corvette)", "Модель (напр. Corvette)"), g_wikiModel, sizeof(g_wikiModel));

    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    ImGui::InputTextWithHint("##wgen", L("Generation / Year / Trim (e.g. C8 2020 / LP580 / Mk7 GTI / G90)",
                                         "Поколение / Год / Комплектация (напр. C8 2020 / LP580 / Mk7 GTI)"),
                             g_wikiGen, sizeof(g_wikiGen));

    char combinedQ[168];
    std::snprintf(combinedQ, sizeof(combinedQ), "%s%s%s%s%s",
                  g_wikiBrand, (g_wikiBrand[0] && g_wikiModel[0]) ? " " : "",
                  g_wikiModel, ((g_wikiBrand[0] || g_wikiModel[0]) && g_wikiGen[0]) ? " " : "",
                  g_wikiGen);

    char cleanQ[128], shortQ[128];
    wiki_parser::sanitize_car_query(combinedQ, cleanQ, sizeof(cleanQ), shortQ, sizeof(shortQ));
    ImGui::TextDisabled(L("Query: '%s'", "Запрос: '%s'"), cleanQ[0] ? cleanQ : "-");

    bool busy = wiki_parser::is_busy();
    ImGui::BeginDisabled(busy || !cleanQ[0]);
    if (pill_button(busy ? L("Searching...", "Ищем...") : L("Find (DB + Wiki)", "Найти (База + Wiki)"), true, ImVec2(165, 28), pal)) {
        wiki_parser::request_lookup(combinedQ, slug, true);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (pill_button(L("Search in Browser", "Поиск в браузере"), false, ImVec2(175, 28), pal)) {
        wiki_parser::open_browser_search(combinedQ);
    }

    wiki_parser::WikiResult wr = wiki_parser::get_last_result();
    if (wr.valid) {
        ImGui::Spacing();
        ImGui::TextColored(wr.found ? pal.accent : ImVec4(0.9f, 0.55f, 0.45f, 1.0f), "%s", wr.status_msg);
        if (wr.found) {
            char cdBuf[16];
            if (wr.has_cd) std::snprintf(cdBuf, sizeof(cdBuf), "%.2f", wr.cd);
            else std::snprintf(cdBuf, sizeof(cdBuf), "-");
            ImGui::TextDisabled(L("Parsed -> Body: %s | Drive: %s | Cd: %s | Weight: %.0f kg",
                                  "Найдено -> Кузов: %s | Привод: %s | Cd: %s | Масса: %.0f кг"),
                                L(body_shape_name_en(wr.body_shape), body_shape_name_ru(wr.body_shape)),
                                wr.has_drive ? drive_type_name(wr.drive) : "-",
                                cdBuf,
                                wr.has_weight ? wr.weight_kg : 0.0f);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted(L("Manual Car Setup:", "Точная ручная настройка характеристик:"));
    const char* bOpts[] = { "Sedan", "Hatch/Coupe", "Supercar", "Classic/SUV" };
    ImGui::SetNextItemWidth(halfW);
    int bs = g_cfg.body_shape;
    if (ImGui::Combo(L("##mbody", "##mbody"), &bs, bOpts, 4)) apply_body_shape(bs, true);
    ImGui::SameLine(0.0f, 10.0f);
    const char* dOpts[] = { "Auto", "FWD", "RWD", "AWD" };
    ImGui::SetNextItemWidth(halfW);
    ImGui::Combo(L("##mdrv", "##mdrv"), &g_cfg.drive_override, dOpts, 4);

    ImGui::SetNextItemWidth(halfW);
    if (ImGui::SliderFloat(L("##mcd", "##mcd"), &g_cfg.aero_cd, 0.22f, 0.55f, L("Cd %.2f", "Cd %.2f"))) g_cfg.aero_cd_auto = false;
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::SetNextItemWidth(halfW);
    if (ImGui::SliderFloat(L("##mwt", "##mwt"), &g_cfg.weight_front_pct, 40.0f, 62.0f, L("Front %.0f%%", "Перёд %.0f%%"))) g_cfg.weight_front_auto = false;

    ImGui::SetNextItemWidth(halfW);
    if (ImGui::SliderFloat(L("##mtw", "##mtw"), &g_cfg.tire_width_mm, 195.0f, 325.0f, L("Front %.0f mm", "Ширина П %.0f мм"))) g_cfg.tire_width_auto = false;
    ImGui::SameLine(0.0f, 10.0f);
    ImGui::SetNextItemWidth(halfW);
    ImGui::SliderFloat(L("##mstg", "##mstg"), &g_cfg.staggered_rear_mm, 0.0f, 80.0f, L("Rear +%.0f mm", "Зад +%.0f мм"));

    if (pill_button(L("Save Car Profile", "Сохранить профиль авто"), true, ImVec2(240, 28), pal)) {
        save_car_profile(slug);
        std::snprintf(g_lastSlugBanner, sizeof(g_lastSlugBanner), "%s.ini", slug);
        g_saveBannerUntil = ImGui::GetTime() + 2.5;
    }
}

void draw_hub_grid(const ThemePalette& pal) {
    struct TileDef {
        const char* title;
        char        sub[48];
        bool        comingSoon;
    };

    int detDrv = g_tel.detected_drive.load(std::memory_order_relaxed);
    DriveType actDrv = (g_cfg.drive_override != 0) ? static_cast<DriveType>(g_cfg.drive_override)
                                                 : (detDrv != 0 ? static_cast<DriveType>(detDrv) : DriveType::RWD);

    TileDef tiles[9] = {};
    tiles[0].title = L("Tires", "Шины");
    std::snprintf(tiles[0].sub, sizeof(tiles[0].sub), "%s | %.0fmm", L(tire_type_name_en(static_cast<TireType>(g_cfg.tire_type)), tire_type_name_ru(static_cast<TireType>(g_cfg.tire_type))), g_cfg.tire_width_mm);

    tiles[1].title = L("Aerodynamics", "Аэродинамика");
    std::snprintf(tiles[1].sub, sizeof(tiles[1].sub), "%s | Cd %.2f", L(body_shape_name_en(static_cast<BodyShape>(g_cfg.body_shape)), body_shape_name_ru(static_cast<BodyShape>(g_cfg.body_shape))), g_cfg.aero_cd);

    tiles[2].title = L("Brakes", "Тормоза");
    const char* brNames[4] = { L("Cast Iron", "Чугун"), L("Drilled", "Перфорация"), L("Ceramic", "Керамика"), L("Carbon-Cer", "Карбон-Кер") };
    std::snprintf(tiles[2].sub, sizeof(tiles[2].sub), "%s | %.0f/%.0f", brNames[clamp_cfg_i(g_cfg.brake_type, 0, 3)], g_cfg.brake_bias_pct, 100.0f - g_cfg.brake_bias_pct);

    tiles[3].title = L("Steering FFB", "Отдача руля");
    std::snprintf(tiles[3].sub, sizeof(tiles[3].sub), "%s %.0f%%", g_cfg.ffb_enabled ? L("On", "Вкл") : L("Off", "Выкл"), g_cfg.ffb_overall_gain);

    tiles[4].title = L("Suspension", "Подвеска");
    const char* suNames[3] = { L("Comfort", "Комфорт"), L("Sport", "Спорт"), L("Track", "Трек") };
    std::snprintf(tiles[4].sub, sizeof(tiles[4].sub), "%s | %.0f/%.0f", suNames[clamp_cfg_i(g_cfg.susp_preset, 0, 2)], g_cfg.weight_front_pct, 100.0f - g_cfg.weight_front_pct);

    tiles[5].title = L("System & Diff", "Система и Дифф");
    std::snprintf(tiles[5].sub, sizeof(tiles[5].sub), "%s | %s | A%d/T%d", drive_type_name(actDrv), diff_type_name(static_cast<DiffType>(g_cfg.diff_type)), g_cfg.abs_level, g_cfg.esp_level);

    tiles[6].title = L("Settings", "Настройки");
    std::snprintf(tiles[6].sub, sizeof(tiles[6].sub), "%s | HUD %s", g_cfg.ui_lang == 1 ? "RU" : "EN", g_cfg.mini_hud_enabled ? "ON" : "OFF");

    tiles[7].title = L("Car Lookup & Updates", "База авто и обновы");
    std::snprintf(tiles[7].sub, sizeof(tiles[7].sub), "v%s | Wiki", PLUGIN_VERSION_STR);

    tiles[8].title = L("Activities", "Активности");
    std::snprintf(tiles[8].sub, sizeof(tiles[8].sub), "COMING SOON");
    tiles[8].comingSoon = true;

    float availW = ImGui::GetContentRegionAvail().x;
    float availH = ImGui::GetContentRegionAvail().y - 6.0f;
    float gap = 10.0f;
    float tw = (availW - gap * 2.0f) / 3.0f;
    float th = (availH - gap * 2.0f) / 3.0f;
    if (th < 96.0f) th = 96.0f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < 9; ++i) {
        int row = i / 3;
        int col = i % 3;
        if (col > 0) ImGui::SameLine(0.0f, gap);
        if (col == 0 && row > 0) ImGui::Dummy(ImVec2(0, gap - ImGui::GetStyle().ItemSpacing.y));

        ImGui::PushID(i);
        ImVec2 p0 = ImGui::GetCursorScreenPos();
        bool clicked = ImGui::InvisibleButton("##tile", ImVec2(tw, th));
        bool hovered = ImGui::IsItemHovered() && !tiles[i].comingSoon;
        ImVec2 p1(p0.x + tw, p0.y + th);

        dl->AddRectFilled(p0, p1, hovered ? col_u32(pal.cardHover) : col_u32(pal.card, tiles[i].comingSoon ? 0.65f : 0.96f), 10.0f);
        dl->AddRect(p0, p1, hovered ? col_u32(pal.accent, 0.85f) : col_u32(pal.border, tiles[i].comingSoon ? 0.45f : 0.85f), 10.0f, 0, hovered ? 1.5f : 1.0f);

        // Embedded PNG icon centered in upper portion of tile
        float icSz = (th > 112.0f) ? 54.0f : 44.0f;
        float icX  = 0.5f * (p0.x + p1.x) - icSz * 0.5f;
        float icY  = p0.y + 10.0f;
        if (plugin_assets::g_tex.tiles[i]) {
            ImU32 tint = tiles[i].comingSoon ? IM_COL32(180, 190, 205, 110)
                                             : (hovered ? IM_COL32(255, 255, 255, 255) : IM_COL32(230, 238, 248, 225));
            dl->AddImage((ImTextureID)(intptr_t)plugin_assets::g_tex.tiles[i],
                         ImVec2(icX, icY), ImVec2(icX + icSz, icY + icSz), ImVec2(0, 0), ImVec2(1, 1), tint);
        }

        // Title & subtitle centered below icon
        ImVec2 tSz = ImGui::CalcTextSize(tiles[i].title);
        dl->AddText(ImVec2(0.5f * (p0.x + p1.x) - tSz.x * 0.5f, icY + icSz + 4.0f),
                    tiles[i].comingSoon ? col_u32(pal.textDim) : col_u32(pal.text), tiles[i].title);

        if (tiles[i].comingSoon) {
            ImVec2 bSz = ImGui::CalcTextSize(tiles[i].sub);
            float bx = 0.5f * (p0.x + p1.x) - bSz.x * 0.5f - 8.0f;
            float by = p1.y - 24.0f;
            dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bSz.x + 16.0f, by + 17.0f), col_u32(pal.accentSoft, 0.75f), 4.0f);
            dl->AddText(ImVec2(bx + 8.0f, by + 1.0f), col_u32(pal.accent), tiles[i].sub);
        } else {
            ImVec2 sSz = ImGui::CalcTextSize(tiles[i].sub);
            dl->AddText(ImVec2(0.5f * (p0.x + p1.x) - sSz.x * 0.5f, p1.y - 22.0f), col_u32(pal.textDim), tiles[i].sub);
        }

        if (clicked && !tiles[i].comingSoon) {
            g_page = static_cast<Page>(i);
        }
        ImGui::PopID();
    }
}

void draw_update_toast(const ThemePalette& pal, float displayW, double uptimeSec) {
    if (!g_cfg.show_update_toast) return;
    if (!github_upd::g_available.load(std::memory_order_relaxed)) return;
    if (github_upd::g_dismissed.load(std::memory_order_relaxed)) return;

    double startT = github_upd::g_toastStartTime.load(std::memory_order_relaxed);
    if (startT <= 0.0) {
        github_upd::g_toastStartTime.store(uptimeSec, std::memory_order_relaxed);
        startT = uptimeSec;
    }
    if (uptimeSec - startT > 14.0) {
        github_upd::g_dismissed.store(true, std::memory_order_relaxed);
        return;
    }

    char rem[32];
    github_upd::get_remote_ver(rem, sizeof(rem));
    ImGui::SetNextWindowPos(ImVec2(displayW - 310.0f, 18.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(292.0f, 76.0f), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, pal.bg);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.accent);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.2f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    if (ImGui::Begin("##UpdateToast", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::TextColored(pal.accent, L("Update available: v%s", "Доступно обновление: v%s"), rem[0] ? rem : "new");
        if (pill_button(L("Open Release", "Открыть"), true, ImVec2(120, 24), pal)) {
            ShellExecuteA(nullptr, "open", "https://github.com/Fel1neee/ets2-car-enhance/releases/latest", nullptr, nullptr, SW_SHOWNORMAL);
            github_upd::g_dismissed.store(true, std::memory_order_relaxed);
        }
        ImGui::SameLine();
        if (pill_button(L("Hide", "Скрыть"), false, ImVec2(80, 24), pal)) {
            github_upd::g_dismissed.store(true, std::memory_order_relaxed);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

} // namespace

void apply_hydrogen_theme(int themeIdx) {
    ThemePalette p = get_palette(themeIdx);
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 10.0f;
    st.FrameRounding  = 6.0f;
    st.GrabRounding   = 6.0f;
    st.ChildRounding  = 8.0f;
    st.PopupRounding  = 8.0f;
    st.WindowBorderSize = 1.0f;
    st.FrameBorderSize  = 1.0f;
    st.Alpha = 0.96f;

    st.Colors[ImGuiCol_WindowBg]      = p.bg;
    st.Colors[ImGuiCol_ChildBg]       = p.card;
    st.Colors[ImGuiCol_Border]        = p.border;
    st.Colors[ImGuiCol_FrameBg]       = p.card;
    st.Colors[ImGuiCol_FrameBgHovered]= p.cardHover;
    st.Colors[ImGuiCol_FrameBgActive] = p.accentSoft;
    st.Colors[ImGuiCol_SliderGrab]    = p.accent;
    st.Colors[ImGuiCol_SliderGrabActive] = p.text;
    st.Colors[ImGuiCol_CheckMark]     = p.accent;
    st.Colors[ImGuiCol_Button]        = p.card;
    st.Colors[ImGuiCol_ButtonHovered] = p.cardHover;
    st.Colors[ImGuiCol_ButtonActive]  = p.accentSoft;
    st.Colors[ImGuiCol_Header]        = p.accentSoft;
    st.Colors[ImGuiCol_HeaderHovered] = p.cardHover;
    st.Colors[ImGuiCol_Text]          = p.text;
    st.Colors[ImGuiCol_TextDisabled]  = p.textDim;
    st.Colors[ImGuiCol_Separator]     = p.border;
}

void draw_hud_and_menu(bool paused, float kmh, float displayW, float displayH, double uptimeSec) {
    ThemePalette pal = get_palette(g_cfg.ui_theme);

    if (!paused) {
        draw_mini_hud(pal);
        draw_update_toast(pal, displayW, uptimeSec);
    }

    if (!g_ui.menu_open) {
        ImGui::GetIO().MouseDrawCursor = false;
        g_tel.block_di_keyboard.store(false, std::memory_order_relaxed);
        return;
    }

    ImGui::GetIO().MouseDrawCursor = true;
    g_tel.block_di_keyboard.store(ImGui::GetIO().WantTextInput, std::memory_order_relaxed);
    ImGui::SetNextWindowPos(ImVec2(displayW * 0.5f, displayH * 0.5f), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(680.0f, 540.0f), ImGuiCond_FirstUseEver);

    ImGuiWindowFlags wFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##ETS2CarEnhanceV3", nullptr, wFlags)) {
        // 1. Custom Header: [Back] + Title + [EN/RU] + [Close]
        if (g_page != Page::Hub) {
            if (icon_nav_button("back", true, ImVec2(30, 26), pal)) g_page = Page::Hub;
            ImGui::SameLine(0.0f, 10.0f);
        }
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
        ImGui::TextColored(pal.text, "ETS2 CAR ENHANCE");
        ImGui::SameLine();
        ImGui::TextColored(pal.accent, "v" PLUGIN_VERSION_STR);

        float rightStart = ImGui::GetWindowWidth() - 108.0f;
        ImGui::SameLine(rightStart);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 3.0f);
        if (pill_button(g_cfg.ui_lang == 1 ? "RU" : "EN", false, ImVec2(48, 26), pal)) {
            g_cfg.ui_lang = (g_cfg.ui_lang == 1) ? 0 : 1;
        }
        ImGui::SameLine(0.0f, 8.0f);
        if (icon_nav_button("close", false, ImVec2(30, 26), pal)) {
            g_ui.menu_open = false;
            save_config();
        }

        ImGui::Spacing();
        // 2. Active car status strip + Save Car Profile button
        char carName[128], slug[96];
        get_car_name(carName, sizeof(carName));
        get_car_slug(slug, sizeof(slug));
        CarClass cls = static_cast<CarClass>(g_tel.detected_class.load(std::memory_order_relaxed));
        int detDrv = g_tel.detected_drive.load(std::memory_order_relaxed);
        DriveType actDrv = (g_cfg.drive_override != 0) ? static_cast<DriveType>(g_cfg.drive_override)
                                                     : (detDrv != 0 ? static_cast<DriveType>(detDrv) : DriveType::RWD);
        bool hasProf = g_tel.has_car_profile.load(std::memory_order_relaxed);

        ImGui::BeginChild("##CarBar", ImVec2(0, 34), true, ImGuiWindowFlags_NoScrollbar);
        float saveBtnW = 148.0f;
        float infoW = std::max(100.0f, ImGui::GetContentRegionAvail().x - saveBtnW - 8.0f);
        ImGui::BeginChild("##CarInfo", ImVec2(infoW, 22), false, ImGuiWindowFlags_NoScrollbar);
        ImGui::TextColored(pal.text, "%s", carName);
        ImGui::SameLine();
        ImGui::TextDisabled("| %s | %s | %s",
                            L(car_class_name_en(cls), car_class_name_ru(cls)),
                            drive_type_name(actDrv),
                            hasProf ? L("Profile: ON", "Профиль: ЕСТЬ") : L("Profile: Default", "Профиль: База"));
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 8.0f);
        if (pill_button(L("Save Profile", "Сохранить профиль"), hasProf, ImVec2(saveBtnW, 20), pal)) {
            save_car_profile(slug);
            save_config();
            std::snprintf(g_lastSlugBanner, sizeof(g_lastSlugBanner), "%s.ini", slug);
            g_saveBannerUntil = ImGui::GetTime() + 2.5;
        }
        ImGui::EndChild();

        if (ImGui::GetTime() < g_saveBannerUntil) {
            ImGui::TextColored(pal.accent, L("Saved profile: profiles/%s", "Профиль сохранён: profiles/%s"), g_lastSlugBanner);
        }
        ImGui::Spacing();

        // 3. Body: 3x3 Hub OR Sub-page
        ImGui::BeginChild("##MenuBody", ImVec2(0, 0), false);
        switch (g_page) {
            case Page::Hub:        draw_hub_grid(pal); break;
            case Page::Tires:      draw_page_tires(pal); break;
            case Page::Aero:       draw_page_aero(pal); break;
            case Page::Brakes:     draw_page_brakes(pal); break;
            case Page::FFB:        draw_page_ffb(pal); break;
            case Page::Suspension: draw_page_suspension(pal); break;
            case Page::System:     draw_page_system(pal); break;
            case Page::Settings:   draw_page_settings(pal); break;
            case Page::Updater:    draw_page_updater(pal); break;
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

} // namespace ui_menu

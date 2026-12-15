#pragma once

struct ImFont;

namespace ui_menu {

struct MenuRuntimeState {
    bool    menu_open              = false;
    bool    binding_joy_btn        = false;
    bool    binding_downshift_btn  = false;
    bool    reset_hud_pos          = false;
    bool    reset_hud2_pos         = false;
    ImFont* font_big_modern        = nullptr;
    ImFont* font_big_bosch         = nullptr;
    ImFont* font_med_bosch         = nullptr;
};

inline MenuRuntimeState g_ui;

void apply_hydrogen_theme(int themeIdx);
void draw_hud_and_menu(bool paused, float kmh, float displayW, float displayH, double uptimeSec);

} // namespace ui_menu

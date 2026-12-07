#pragma once

namespace ui_menu {

struct MenuRuntimeState {
    bool menu_open              = false;
    bool binding_joy_btn        = false;
    bool binding_downshift_btn  = false;
    bool reset_hud_pos          = false;
};

inline MenuRuntimeState g_ui;

void apply_hydrogen_theme(int themeIdx);
void draw_hud_and_menu(bool paused, float kmh, float displayW, float displayH, double uptimeSec);

} // namespace ui_menu

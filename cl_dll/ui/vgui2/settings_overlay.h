#pragma once

#include <vgui/VGUI2.h>

namespace vgui2 { class ISurface; }

class CCS16SettingsOverlay
{
public:
    void Open();
    void Paint(vgui2::ISurface* surface, int width, int height, int mouseX, int mouseY,
        vgui2::HFont title, vgui2::HFont font);
    bool Press(int x, int y, int width, int height);
    void Drag(int x, int width, bool down);
    void Paste();
    void Copy();

private:
    enum class Tab { Crosshair, Viewmodel, Radar, Hud, Menus, Gameplay };
    Tab m_tab = Tab::Crosshair;
    const char* m_status = "";
    bool m_error = false;
    int m_slider = -1;
};

#include "settings_overlay.h"
#include "hud/crosshair_profile.h"
#include "spatial_audio.h"

#include <algorithm>
#include <cstdio>
#include <SDL2/SDL_clipboard.h>
#include <SDL2/SDL_stdinc.h>
#include <vgui/ISurface.h>

namespace
{
using Profile = CS16CrosshairProfile;
using GuiColor = CS16CrosshairColor;
constexpr GuiColor Ink{236, 234, 228, 255};
constexpr GuiColor Muted{166, 167, 163, 255};
constexpr GuiColor Accent{250, 184, 88, 255};
constexpr GuiColor Line{69, 71, 69, 255};
constexpr GuiColor ErrorInk{255, 135, 117, 255};

struct Box
{
    int x, y, w, h;
    bool Has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

constexpr Box Panel{24, 22, 592, 436};
constexpr Box Close{566, 39, 26, 24};
constexpr Box CrosshairTab{48, 79, 112, 27}, AudioTab{168, 79, 86, 27};
constexpr Box HRTFToggle{482, 124, 110, 30};
constexpr Box HRTFRetry{482, 203, 110, 30};
constexpr Box StylePrev{145, 120, 23, 23}, StyleNext{303, 120, 23, 23};
constexpr Box OutlinePrev{145, 296, 23, 23}, OutlineNext{303, 296, 23, 23};
constexpr Box Dot{48, 341, 75, 26}, Tee{132, 341, 88, 26}, Recoil{229, 341, 97, 26};
constexpr Box PasteCode{48, 392, 136, 28}, CopyCode{194, 392, 136, 28}, Reset{340, 392, 148, 28};
constexpr Box Preview{347, 122, 245, 119};
constexpr const char* Styles[]{"Dynamic cross", "Dynamic circle", "Legacy dynamic", "Static circle",
    "Static cross", "Shot feedback", "Dot only", "Dynamic quad", "Static square", "Static quad"};
constexpr const char* Outlines[]{"Off", "Full", "Half"};

struct Slider
{
    const char* name;
    Box box;
    int low, high;
    int Profile::*value;
    int GuiColor::*channel;

    int& Value(Profile& p) const { return value ? p.*value : p.color.*channel; }
};

constexpr Slider Sliders[]{
    {"Length", {145, 155, 181, 23}, 0, 32, &Profile::length, nullptr},
    {"Gap", {145, 190, 181, 23}, -12, 32, &Profile::gap, nullptr},
    {"Thickness", {145, 225, 181, 23}, 0, 12, &Profile::thickness, nullptr},
    {"Opacity", {145, 260, 181, 23}, 0, 255, nullptr, &GuiColor::a},
    {"R", {372, 255, 220, 23}, 0, 255, nullptr, &GuiColor::r},
    {"G", {372, 289, 220, 23}, 0, 255, nullptr, &GuiColor::g},
    {"B", {372, 323, 220, 23}, 0, 255, nullptr, &GuiColor::b}
};

struct Canvas
{
    vgui2::ISurface* surface;
    int width, height, mouseX, mouseY;
    vgui2::HFont title, font;

    int X(int n) const { return n * width / 640; }
    int Y(int n) const { return n * height / 480; }

    void Rect(Box b, const GuiColor& c, bool outline = false) const
    {
        surface->DrawSetColor(c.r, c.g, c.b, c.a);
        if (outline)
            surface->DrawOutlinedRect(X(b.x), Y(b.y), X(b.x + b.w), Y(b.y + b.h));
        else
            surface->DrawFilledRect(X(b.x), Y(b.y), X(b.x + b.w), Y(b.y + b.h));
    }

    void Text(int x, int y, const char* text, const GuiColor& c, bool large = false) const
    {
        wchar_t buffer[128];
        int length = 0;
        while (*text && length < 128)
            buffer[length++] = static_cast<unsigned char>(*text++);
        surface->DrawSetTextFont(large ? title : font);
        surface->DrawSetTextColor(c.r, c.g, c.b, c.a);
        surface->DrawSetTextPos(X(x), Y(y));
        surface->DrawPrintText(buffer, length);
    }

    void Button(Box b, const char* text, bool selected = false) const
    {
        const bool hovered = b.Has(mouseX, mouseY);
        Rect(b, selected ? GuiColor{72, 54, 33, 255} :
            hovered ? GuiColor{51, 53, 52, 255} : GuiColor{33, 36, 36, 255});
        Rect(b, hovered || selected ? Accent : Line, true);
        Text(b.x + 7, b.y + (b.h - 12) / 2, text, selected ? Accent : Ink);
    }
};

// Keep room for the value at the right of each slider. A profile imported
// from a large reference resolution can have values outside the slider range.
void SetSlider(int index, int x)
{
    const Slider& slider = Sliders[index];
    const int track = slider.box.w - 42;
    const int step = std::clamp(x - slider.box.x, 0, track);
    const int value = slider.low + (step * (slider.high - slider.low) + track / 2) / track;
    auto profile = CS16Crosshair_GetProfile();
    if (CS16Crosshair_Active() && slider.Value(profile) == value)
        return;
    slider.Value(profile) = value;
    CS16Crosshair_Apply(profile);
}
}

void CCS16SettingsOverlay::Open()
{
    m_status = "";
    m_error = false;
    m_slider = -1;
}

void CCS16SettingsOverlay::Paint(vgui2::ISurface* surface, int width, int height, int mouseX, int mouseY,
    vgui2::HFont title, vgui2::HFont font)
{
    if (width <= 0 || height <= 0)
        return;
    const Canvas c{surface, width, height, mouseX * 640 / width, mouseY * 480 / height, title, font};
    c.Rect({0, 0, 640, 480}, {7, 8, 8, 120});
    c.Rect(Panel, {21, 24, 24, 249});
    c.Rect(Panel, Line, true);
    c.Text(48, 44, "CLIENT SETTINGS", Ink, true);
    c.Button(Close, "X");
    c.Rect({48, 106, 544, 1}, Line);
    c.Button(CrosshairTab, "Crosshair", m_tab == Tab::Crosshair);
    c.Button(AudioTab, "Audio", m_tab == Tab::Audio);
    if (m_tab == Tab::Audio)
    {
        const bool enabled = CS16HRTF_Enabled();
        const bool canRetry = CS16HRTF_CanRetry();
        c.Text(48, 127, "Headphone HRTF", Ink, true);
        c.Button(HRTFToggle, enabled ? "On" : "Off", enabled);
        c.Text(48, 163, "Spatial audio for predicted footsteps and client weapon sounds.", Muted);
        c.Rect({48, 191, 544, 1}, Line);
        c.Text(48, 209, CS16HRTF_Status(), canRetry ? ErrorInk : enabled ? Accent : Muted);
        if (canRetry)
            c.Button(HRTFRetry, "Retry audio");
        c.Text(48, 245, canRetry || !enabled ? "Using standard GoldSrc audio." :
            "Other sounds still use standard GoldSrc audio.", Muted);
        surface->DrawFlushText();
        return;
    }

    auto profile = CS16Crosshair_GetProfile();
    c.Text(48, 125, "Style", Ink);
    c.Button(StylePrev, "<");
    c.Button(StyleNext, ">");
    c.Text(175, 125, Styles[profile.style], Accent);
    for (const auto& slider : Sliders)
    {
        const auto& b = slider.box;
        const int value = slider.Value(profile);
        const int track = b.w - 42;
        const int handle = (std::clamp(value, slider.low, slider.high) - slider.low) *
            track / (slider.high - slider.low);
        c.Text(b.x < 300 ? 48 : 348, b.y + 5, slider.name, Ink);
        c.Rect({b.x, b.y + 11, track, 2}, Line);
        c.Rect({b.x, b.y + 11, handle, 2}, Accent);
        c.Rect({b.x + handle - 3, b.y + 7, 7, 10}, Accent);
        char display[16];
        snprintf(display, sizeof(display), "%d", value);
        c.Text(b.x + track + 10, b.y + 5, display, Ink);
    }
    c.Text(48, 302, "Outline", Ink);
    c.Button(OutlinePrev, "<");
    c.Button(OutlineNext, ">");
    c.Text(175, 302, Outlines[profile.outlineMode], Accent);
    c.Button(Dot, "Dot", profile.dot);
    c.Button(Tee, "T shape", profile.tee);
    c.Button(Recoil, "Follow recoil", profile.recoil);

    c.Rect(Preview, {51, 56, 56, 255});
    c.Rect({Preview.x + Preview.w / 2, Preview.y, Preview.w / 2, Preview.h}, {91, 93, 86, 255});
    c.Rect(Preview, Line, true);
    c.Text(Preview.x + 10, Preview.y + 9, "Preview 3x", Ink);
    surface->DrawFlushText();
    CS16Crosshair_Preview(profile, c.X(Preview.x), c.Y(Preview.y + 24),
        c.X(Preview.x + Preview.w) - c.X(Preview.x), c.Y(Preview.h - 25), height * 3,
        [](void* context, int x, int y, int w, int h, const GuiColor& color) {
            auto* target = static_cast<vgui2::ISurface*>(context);
            target->DrawSetColor(color.r, color.g, color.b, color.a);
            target->DrawFilledRect(x, y, x + w, y + h);
        }, surface);

    c.Rect({48, 379, 544, 1}, Line);
    c.Button(PasteCode, "Paste code");
    c.Button(CopyCode, "Copy CS2 code");
    c.Button(Reset, "Restore classic");
    const char* status = *m_status ? m_status : CS16Crosshair_Active() ? "" : "Edit or paste a code to enable a custom crosshair.";
    if (*status)
        c.Text(48, 432, status, m_error ? ErrorInk : Muted);
    surface->DrawFlushText();
}

bool CCS16SettingsOverlay::Press(int px, int py, int width, int height)
{
    if (width <= 0 || height <= 0)
        return false;
    const int x = px * 640 / width, y = py * 480 / height;
    if (Close.Has(x, y))
        return true;
    if (CrosshairTab.Has(x, y) || AudioTab.Has(x, y))
    {
        m_tab = AudioTab.Has(x, y) ? Tab::Audio : Tab::Crosshair;
        m_slider = -1;
        return false;
    }
    if (m_tab == Tab::Audio)
    {
        if (HRTFToggle.Has(x, y))
            CS16HRTF_SetEnabled(!CS16HRTF_Enabled());
        else if (HRTFRetry.Has(x, y))
            CS16HRTF_Retry();
        return false;
    }
    if (PasteCode.Has(x, y))
        Paste();
    else if (CopyCode.Has(x, y))
        Copy();
    else if (Reset.Has(x, y))
    {
        CS16Crosshair_Reset();
        m_status = "Classic crosshair restored.";
        m_error = false;
    }
    else
    {
        for (int i = 0; i < static_cast<int>(sizeof(Sliders) / sizeof(Sliders[0])); ++i)
            if (Sliders[i].box.Has(x, y))
            {
                m_slider = i;
                SetSlider(i, x);
                m_status = "";
                return false;
            }
        auto profile = CS16Crosshair_GetProfile();
        if (StylePrev.Has(x, y) || StyleNext.Has(x, y))
            profile.style = (profile.style + (StylePrev.Has(x, y) ? 9 : 1)) % 10;
        else if (OutlinePrev.Has(x, y) || OutlineNext.Has(x, y))
            profile.outlineMode = (profile.outlineMode + (OutlinePrev.Has(x, y) ? 2 : 1)) % 3;
        else if (Dot.Has(x, y))
            profile.dot = !profile.dot;
        else if (Tee.Has(x, y))
            profile.tee = !profile.tee;
        else if (Recoil.Has(x, y))
            profile.recoil = !profile.recoil;
        else
            return false;
        CS16Crosshair_Apply(profile);
        m_status = "";
    }
    return false;
}

void CCS16SettingsOverlay::Drag(int x, int width, bool down)
{
    if (!down)
        m_slider = -1;
    if (m_slider >= 0 && width > 0)
        SetSlider(m_slider, x * 640 / width);
}

void CCS16SettingsOverlay::Paste()
{
    if (m_tab != Tab::Crosshair)
        return;
    char* text = SDL_GetClipboardText();
    m_error = !CS16Crosshair_Import(text);
    SDL_free(text);
    m_status = m_error ? "Clipboard does not contain a supported crosshair code." : "Crosshair imported.";
}

void CCS16SettingsOverlay::Copy()
{
    if (m_tab != Tab::Crosshair)
        return;
    char code[CS16CrosshairCodeCapacity];
    if (!CS16Crosshair_Export(code))
    {
        m_status = "Edit or import a profile before copying.";
        m_error = true;
        return;
    }
    m_error = SDL_SetClipboardText(code) != 0;
    m_status = m_error ? "Could not copy the code." : "CS2 code copied.";
}

#include "settings_overlay.h"
#include "hud/crosshair_profile.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <SDL2/SDL_clipboard.h>
#include <SDL2/SDL_stdinc.h>
#include <vgui/ISurface.h>

#include "cs_vgui.h"
#include "ui/common/cs_localize.h"
#include "menu_preview.h"
#include "platform/discord_rpc.h"

namespace
{
using Profile = CS16CrosshairProfile;
using GuiColor = CS16CrosshairColor;
constexpr GuiColor Ink{236, 234, 228, 255};
constexpr GuiColor Muted{166, 167, 163, 255};
constexpr GuiColor Accent{250, 184, 88, 255};
constexpr GuiColor Line{69, 71, 69, 255};

struct Box
{
    int x, y, w, h;
    bool Has(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

constexpr Box Panel{24, 22, 592, 436};
constexpr Box Close{566, 39, 26, 24};
constexpr Box Tabs[]{
    {48, 79, 98, 27},
    {152, 79, 100, 27},
    {258, 79, 72, 27},
    {336, 79, 64, 27},
    {406, 79, 76, 27},
    {488, 79, 104, 27}
};
constexpr const char* TabNames[]{"#CS16_Setting_Crosshair", "#CS16_Setting_Viewmodel", "#CS16_Setting_Radar", "#CS16_Setting_Hud", "#CS16_Setting_Menus", "#CS16_Setting_Gameplay"};
static_assert(sizeof(Tabs) / sizeof(Tabs[0]) == sizeof(TabNames) / sizeof(TabNames[0]),
    "Tab geometry and names must match");
constexpr Box StylePrev{145, 120, 23, 23}, StyleNext{303, 120, 23, 23};
constexpr Box OutlinePrev{145, 296, 23, 23}, OutlineNext{303, 296, 23, 23};
constexpr Box Dot{48, 341, 75, 26}, Tee{132, 341, 88, 26}, Recoil{229, 341, 97, 26};
constexpr Box PasteCode{48, 392, 136, 28}, CopyCode{194, 392, 136, 28}, Reset{340, 392, 148, 28};
constexpr Box Preview{347, 122, 245, 119};
constexpr const char* Styles[]{"#CS16_Setting_DynamicCross", "#CS16_Setting_DynamicCircle", "#CS16_Setting_LegacyDynamic", "#CS16_Setting_StaticCircle",
    "#CS16_Setting_StaticCross", "#CS16_Setting_ShotFeedback", "#CS16_Setting_DotOnly", "#CS16_Setting_DynamicQuad", "#CS16_Setting_StaticSquare", "#CS16_Setting_StaticQuad"};
constexpr const char* Outlines[]{"#CS16_Setting_Off", "#CS16_Setting_Full", "#CS16_Setting_Half"};

struct Choices
{
    const char* title;
    int y;
    const char* labels[3];
};

struct CvarChoices
{
    Choices row;
    const char* cvar;
};

constexpr CvarChoices ViewmodelOptions[]{
    {{"#CS16_Setting_WeaponHand", 113, {"#CS16_Setting_Left", "#CS16_Setting_Right"}}, "cl_righthand"},
    {{"#CS16_Setting_SmoothBlend", 141, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_viewmodel_blend"},
    {{"#CS16_Setting_BobStyle", 197, {"#CS16_Setting_Classic", "#CS16_Setting_Modern"}}, "cl_viewmodel_bob_style"},
    {{"#CS16_Setting_StrafeLean", 278, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_viewmodel_strafe_lean"}
};
constexpr Choices BobChoice{"#CS16_Setting_ViewmodelBob", 169, {"#CS16_Setting_Off", "#CS16_Setting_Minimal", "#CS16_Setting_Normal"}};
constexpr float BobValues[]{0.0f, 0.002f, 0.01f};
constexpr Box PresetClassic{48, 445, 108, 28};
constexpr Box PresetDesktop{166, 445, 128, 28};
constexpr Box PresetCS2Classic{304, 445, 124, 28};
constexpr Box PresetReset{438, 445, 108, 28};
constexpr Box ViewmodelViewport{48, 111, 544, 331};
constexpr Box ViewmodelScrollTrack{597, ViewmodelViewport.y, 9, ViewmodelViewport.h};
constexpr int InspectHintY = 482;
constexpr int ViewmodelContentBottom = InspectHintY + 18;
constexpr int ViewmodelScrollMax = ViewmodelContentBottom - (ViewmodelViewport.y + ViewmodelViewport.h);
constexpr int ViewmodelThumbHeight = ViewmodelScrollTrack.h * ViewmodelViewport.h /
    (ViewmodelViewport.h + ViewmodelScrollMax);
constexpr int ViewmodelThumbTravel = ViewmodelScrollTrack.h - ViewmodelThumbHeight;

constexpr Choices RadarVisibility{"#CS16_Setting_ShowRadar", 116, {"#CS16_Setting_Off", "#CS16_Setting_On"}};
constexpr CvarChoices RadarOptions[]{
    {{"#CS16_Setting_RadarMode", 146, {"#CS16_Setting_FollowHud", "#CS16_Setting_Classic", "#CS16_Setting_Overview"}}, "cl_radar_overview"},
    {{"#CS16_Setting_TeammateColors", 176, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_radar_teammate_colors"},
    {{"#CS16_Setting_RadarGuides", 206, {"#CS16_Setting_FollowHud", "#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_radar_style"},
    {{"#CS16_Setting_RadarBackground", 236, {"#CS16_Setting_Translucent", "#CS16_Setting_Opaque"}}, "cl_radartype"},
    {{"#CS16_Setting_LocationLabel", 266, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_radar_show_location"}
};

constexpr CvarChoices HudOptions[]{
    {{"#CS16_Setting_DefaultStyle", 120, {"#CS16_Setting_Classic", "#CS16_Setting_Modern"}}, "cl_hud_modern"},
    {{"#CS16_Setting_Roster", 160, {"#CS16_Setting_FollowHud", "#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_team_roster"},
    {{"#CS16_Setting_ScoreAvatars", 190, {"#CS16_Setting_FollowHud", "#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_scoreboard_avatars"},
    {{"#CS16_Setting_SpectatorLayout", 220, {"#CS16_Setting_FollowHud", "#CS16_Setting_Classic", "#CS16_Setting_Modern"}}, "cl_spectator_hud_modern"},
    {{"#CS16_Setting_KillFeed", 250, {"#CS16_Setting_FollowHud", "#CS16_Setting_Classic", "#CS16_Setting_Modern"}}, "cl_killfeed_modern"},
    {{"#CS16_Setting_VoiceDisplay", 280, {"#CS16_Setting_FollowHud", "#CS16_Setting_Classic", "#CS16_Setting_Modern"}}, "cl_voice_modern"},
    {{"#CS16_Setting_Inventory", 310, {"#CS16_Setting_FollowHud", "#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_hud_inventory"},
    {{"#CS16_Setting_HudFont", 352, {"#CS16_Setting_GameFont", "#CS16_Setting_Bitmap"}}, "cl_hud_font"}
};

constexpr Choices PreviewOption{"#CS16_Setting_ModelPreviews", 122, {"#CS16_Setting_Off", "#CS16_Setting_On"}};
constexpr CvarChoices MenuOptions[]{
    {{"#CS16_Setting_GameMenus", 211, {"#CS16_Setting_Text", "#CS16_Setting_Graphical"}}, "cs_vgui_enable"}
};

constexpr CvarChoices GameplayOptions[]{
    {{"#CS16_Setting_ClassicRecoil", 120, {"#CS16_Setting_Pinned", "#CS16_Setting_Follow"}}, "cl_recoil_crosshair_scale"},
    {{"#CS16_Setting_UniformModels", 152, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_minmodels"},
    {{"#CS16_Setting_MuteEnemy", 184, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_mute_enemy_team"},
    {{"#CS16_Setting_MuteChat", 216, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_mute_chat"},
    {{"#CS16_Setting_ScoreHealth", 259, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "scoreboard_showhealth"},
    {{"#CS16_Setting_ScoreMoney", 291, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "scoreboard_showmoney"},
    {{"#CS16_Setting_SteamPresence", 334, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_steam_rich_presence"},
    {{"#CS16_Setting_DiscordPresence", 366, {"#CS16_Setting_Off", "#CS16_Setting_On"}}, "cl_discord_rpc"}
};

enum class SliderFmt { Int, Percent, Tenths, FourDecimals, InversePercent };

struct CvarSlider
{
    const char* label;
    const char* cvar;
    Box box;
    int low, high;
    float scale;
    SliderFmt fmt;

    int CurrentStep() const
    {
        const float value = CS16VGUI_GetCvarValue(cvar);
        if (fmt != SliderFmt::InversePercent)
            return static_cast<int>(std::lround(value / scale));
        if (!(value > 0.0f))
            return low - 1;
        const float percent = std::clamp(scale / value, static_cast<float>(low - 1), static_cast<float>(high + 1));
        return static_cast<int>(std::lround(percent));
    }
};

constexpr CvarSlider ViewmodelSliders[]{
    {"#CS16_Setting_BobStrength", "cl_bob", {303, 226, 285, 20}, 0, 200, 0.0001f, SliderFmt::FourDecimals},
    // The default cl_bobcycle of 0.8 is shown as 100% frequency.
    {"#CS16_Setting_BobFrequency", "cl_bobcycle", {303, 250, 285, 20}, 50, 200, 80.0f, SliderFmt::InversePercent},
    {"#CS16_Setting_StrafeLeanAngle", "cl_viewmodel_strafe_lean_angle", {303, 306, 285, 20}, 0, 70, 0.1f, SliderFmt::Tenths},
    {"#CS16_Setting_StrafeLeanSpeed", "cl_viewmodel_strafe_lean_speed", {303, 329, 285, 20}, 25, 300, 0.01f, SliderFmt::Percent},
    {"#CS16_Setting_OffsetX", "viewmodel_offset_x", {303, 355, 285, 20}, -25, 25, 0.1f, SliderFmt::Tenths},
    {"#CS16_Setting_OffsetY", "viewmodel_offset_y", {303, 377, 285, 20}, -20, 20, 0.1f, SliderFmt::Tenths},
    {"#CS16_Setting_OffsetZ", "viewmodel_offset_z", {303, 399, 285, 20}, -20, 20, 0.1f, SliderFmt::Tenths}
};

constexpr CvarSlider RadarSliders[]{
    {"#CS16_Setting_OverviewSize", "cl_radar_overview_size", {303, 305, 285, 22}, 70, 160, 1.0f, SliderFmt::Percent},
    {"#CS16_Setting_OverviewZoom", "cl_radar_overview_zoom", {303, 330, 285, 22}, 100, 250, 0.01f, SliderFmt::Percent},
    {"#CS16_Setting_RadarRange", "cl_radar_scale", {303, 355, 285, 22}, 4, 128, 1.0f, SliderFmt::Int},
    {"#CS16_Setting_MapOpacity", "cl_radar_alpha", {303, 380, 285, 22}, 40, 255, 1.0f, SliderFmt::Int}
};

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
    {"#CS16_Setting_Length", {145, 155, 181, 23}, 0, 32, &Profile::length, nullptr},
    {"#CS16_Setting_Gap", {145, 190, 181, 23}, -12, 32, &Profile::gap, nullptr},
    {"#CS16_Setting_Thickness", {145, 225, 181, 23}, 0, 12, &Profile::thickness, nullptr},
    {"#CS16_Setting_Opacity", {145, 260, 181, 23}, 0, 255, nullptr, &GuiColor::a},
    {"R", {372, 255, 220, 23}, 0, 255, nullptr, &GuiColor::r},
    {"G", {372, 289, 220, 23}, 0, 255, nullptr, &GuiColor::g},
    {"B", {372, 323, 220, 23}, 0, 255, nullptr, &GuiColor::b}
};

int SliderTrack(Box box)
{
    return box.w - 42;
}

int SliderValue(Box box, int low, int high, int x)
{
    const int track = SliderTrack(box);
    const int step = std::clamp(x - box.x, 0, track);
    return low + (step * (high - low) + track / 2) / track;
}

Box ChoiceBox(const Choices& row, int index)
{
    return {303 + 96 * index, row.y, 93, 26};
}

int ChoiceAt(const Choices& row, int x, int y)
{
    for (int index = 0; index < 3 && row.labels[index]; ++index)
        if (ChoiceBox(row, index).Has(x, y))
            return index;
    return -1;
}

struct Canvas
{
    vgui2::ISurface* surface;
    int width, height, mouseX, mouseY;
    vgui2::HFont title, font;
    int scroll = 0;
    const Box* viewport = nullptr;

    int X(int n) const { return n * width / 640; }
    int Y(int n) const { return n * height / 480; }

    void Rect(Box b, const GuiColor& c, bool outline = false) const
    {
        b.y -= scroll;
        if (viewport)
        {
            const int top = (std::max)(b.y, viewport->y);
            const int bottom = (std::min)(b.y + b.h, viewport->y + viewport->h);
            if (bottom <= top)
                return;
            b.y = top;
            b.h = bottom - top;
        }
        surface->DrawSetColor(c.r, c.g, c.b, c.a);
        if (outline)
            surface->DrawOutlinedRect(X(b.x), Y(b.y), X(b.x + b.w), Y(b.y + b.h));
        else
            surface->DrawFilledRect(X(b.x), Y(b.y), X(b.x + b.w), Y(b.y + b.h));
    }

    void Text(int x, int y, const char* text, const GuiColor& c, bool large = false) const
    {
        y -= scroll;
        const auto textFont = large ? title : font;
        if (viewport && (y < viewport->y ||
            Y(y) + surface->GetFontTall(textFont) > Y(viewport->y + viewport->h)))
            return;
        if (*text == '#')
            text = CS16_Localize(text);
        wchar_t buffer[256];
        const int length = CS16_VguiTextToWide(text, buffer, sizeof(buffer) / sizeof(buffer[0]), true);
        surface->DrawSetTextFont(textFont);
        surface->DrawSetTextColor(c.r, c.g, c.b, c.a);
        surface->DrawSetTextPos(X(x), Y(y));
        surface->DrawPrintText(buffer, length);
    }

    void Button(Box b, const char* text, bool selected = false) const
    {
        const bool hovered = (!viewport || viewport->Has(mouseX, mouseY)) &&
            b.Has(mouseX, mouseY + scroll);
        Rect(b, selected ? GuiColor{72, 54, 33, 255} :
            hovered ? GuiColor{51, 53, 52, 255} : GuiColor{33, 36, 36, 255});
        Rect(b, hovered || selected ? Accent : Line, true);
        Text(b.x + 7, b.y + (b.h - 12) / 2, text, selected ? Accent : Ink);
    }

    void ChoiceRow(const Choices& row, int selected) const
    {
        Text(48, row.y + 7, row.title, Ink);
        for (int index = 0; index < 3 && row.labels[index]; ++index)
            Button(ChoiceBox(row, index), row.labels[index], index == selected);
    }

    void SliderRow(Box b, int labelX, const char* label, int value, int low, int high,
        SliderFmt fmt = SliderFmt::Int, float scale = 1.0f) const
    {
        const int track = SliderTrack(b);
        const int handle = (std::clamp(value, low, high) - low) * track / (high - low);
        const int textY = b.y + (b.h - 13) / 2;
        const int trackY = b.y + b.h / 2;
        Text(labelX, textY, label, Ink);
        Rect({b.x, trackY, track, 2}, Line);
        Rect({b.x, trackY, handle, 2}, Accent);
        Rect({b.x + handle - 3, trackY - 4, 7, 10}, Accent);
        char display[16];
        if (fmt == SliderFmt::Percent || fmt == SliderFmt::InversePercent)
            std::snprintf(display, sizeof(display), "%d%%", value);
        else if (fmt == SliderFmt::Tenths)
            std::snprintf(display, sizeof(display), "%.1f", value * scale);
        else if (fmt == SliderFmt::FourDecimals)
            std::snprintf(display, sizeof(display), "%.4f", value * scale);
        else
            std::snprintf(display, sizeof(display), "%d", value);
        Text(b.x + track + 10, textY, display, Ink);
    }
};

int BobSelected()
{
    const float bob = CS16VGUI_GetCvarValue("cl_bob");
    for (int i = 0; i < static_cast<int>(sizeof(BobValues) / sizeof(BobValues[0])); ++i)
        if (std::fabs(bob - BobValues[i]) < 0.00005f)
            return i;
    return -1;
}

Box ViewmodelThumb(int scroll)
{
    return {ViewmodelScrollTrack.x, ViewmodelScrollTrack.y + scroll * ViewmodelThumbTravel / ViewmodelScrollMax,
        ViewmodelScrollTrack.w, ViewmodelThumbHeight};
}

void ApplyViewmodelPreset(float ox, float oy, float oz, float bob)
{
    CS16VGUI_SetCvarValue("viewmodel_offset_x", ox);
    CS16VGUI_SetCvarValue("viewmodel_offset_y", oy);
    CS16VGUI_SetCvarValue("viewmodel_offset_z", oz);
    CS16VGUI_SetCvarValue("cl_bob", bob);
}

template <size_t N>
void DrawCvarSliders(const Canvas& canvas, const CvarSlider (&sliders)[N])
{
    for (const auto& slider : sliders)
    {
        const int step = std::clamp(slider.CurrentStep(), slider.low, slider.high);
        canvas.SliderRow(slider.box, 48, slider.label, step, slider.low, slider.high,
            slider.fmt, slider.scale);
    }
}

template <size_t N>
void SetCvarSlider(const CvarSlider (&sliders)[N], int index, int x)
{
    const auto& slider = sliders[index];
    const int step = SliderValue(slider.box, slider.low, slider.high, x);
    if (step != slider.CurrentStep())
    {
        const float value = slider.fmt == SliderFmt::InversePercent ? slider.scale / step : step * slider.scale;
        CS16VGUI_SetCvarValue(slider.cvar, value);
    }
}

template <size_t N>
int PressCvarSliders(const CvarSlider (&sliders)[N], int x, int y)
{
    for (int index = 0; index < static_cast<int>(N); ++index)
    {
        if (sliders[index].box.Has(x, y))
        {
            SetCvarSlider(sliders, index, x);
            return index;
        }
    }
    return -1;
}

int ChoiceSelected(const CvarChoices& option)
{
    const float value = CS16VGUI_GetCvarValue(option.cvar);
    const bool followsHud = option.row.labels[2] != nullptr;
    return followsHud ? (value < 0.0f ? 0 : value == 0.0f ? 1 : 2) : (value > 0.0f ? 1 : 0);
}

template <size_t N>
void DrawChoices(const Canvas& canvas, const CvarChoices (&settings)[N])
{
    for (const auto& option : settings)
        canvas.ChoiceRow(option.row, ChoiceSelected(option));
}

template <size_t N>
bool ApplyChoice(const CvarChoices (&settings)[N], int x, int y)
{
    for (const auto& option : settings)
    {
        const int selected = ChoiceAt(option.row, x, y);
        if (selected >= 0)
        {
            if (selected != ChoiceSelected(option))
            {
                const int firstValue = option.row.labels[2] ? -1 : 0;
                CS16VGUI_SetCvarValue(option.cvar, static_cast<float>(firstValue + selected));
            }
            return true;
        }
    }
    return false;
}

// Keep room for the value at the right of each slider. A profile imported
// from a large reference resolution can have values outside the slider range.
void SetCrosshairSlider(int index, int x)
{
    const Slider& slider = Sliders[index];
    const int value = SliderValue(slider.box, slider.low, slider.high, x);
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
    m_viewmodelScroll = 0;
    m_scrollGrab = -1;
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
    c.Text(48, 44, "#CS16_Setting_Title", Ink, true);
    c.Button(Close, "X");
    c.Rect({48, 106, 544, 1}, Line);
    for (int index = 0; index < static_cast<int>(sizeof(Tabs) / sizeof(Tabs[0])); ++index)
        c.Button(Tabs[index], TabNames[index], static_cast<Tab>(index) == m_tab);

    if (m_tab == Tab::Viewmodel)
    {
        Canvas body = c;
        body.scroll = m_viewmodelScroll;
        body.viewport = &ViewmodelViewport;
        DrawChoices(body, ViewmodelOptions);
        body.ChoiceRow(BobChoice, BobSelected());
        body.Rect({48, 274, 544, 1}, Line);
        body.Rect({48, 351, 544, 1}, Line);
        DrawCvarSliders(body, ViewmodelSliders);
        body.Rect({48, 440, 544, 1}, Line);
        body.Button(PresetClassic, "#CS16_Setting_Classic");
        body.Button(PresetDesktop, "CS2 Desktop");
        body.Button(PresetCS2Classic, "CS2 Classic");
        body.Button(PresetReset, "#CS16_Setting_Reset");
        body.Text(48, InspectHintY, "#CS16_Setting_InspectHint", Muted);
        c.Rect(ViewmodelScrollTrack, Line);
        c.Rect(ViewmodelThumb(m_viewmodelScroll), m_scrollGrab >= 0 ? Accent : Muted);
        surface->DrawFlushText();
        return;
    }
    if (m_tab == Tab::Radar)
    {
        c.ChoiceRow(RadarVisibility, CS16VGUI_IsRadarEnabled());
        DrawChoices(c, RadarOptions);
        c.Rect({48, 298, 544, 1}, Line);
        DrawCvarSliders(c, RadarSliders);
        c.Text(48, 414, "#CS16_Setting_RadarHint", Muted);
        surface->DrawFlushText();
        return;
    }
    if (m_tab == Tab::Hud)
    {
        c.Rect({48, 152, 544, 1}, Line);
        c.Rect({48, 342, 544, 1}, Line);
        DrawChoices(c, HudOptions);
        c.Text(48, 408, "#CS16_Setting_HudHint", Muted);
        surface->DrawFlushText();
        return;
    }
    if (m_tab == Tab::Menus)
    {
        c.ChoiceRow(PreviewOption, CS16MenuPreview_Enabled());
        c.Text(48, 158, "#CS16_Setting_ModelsHint", Muted);
        c.Rect({48, 193, 544, 1}, Line);
        DrawChoices(c, MenuOptions);
        surface->DrawFlushText();
        return;
    }
    if (m_tab == Tab::Gameplay)
    {
        c.Rect({48, 250, 544, 1}, Line);
        c.Rect({48, 325, 544, 1}, Line);
        DrawChoices(c, GameplayOptions);
        const bool discordMissingAppId =
            CS16VGUI_GetCvarValue("cl_discord_rpc") > 0.0f && !CS16Discord_HasValidAppId();
        c.Text(48, 408,
            discordMissingAppId
                ? "#CS16_Setting_DiscordHint"
                : "#CS16_Setting_TabHint",
            discordMissingAppId ? GuiColor{255, 135, 117, 255} : Muted);
        surface->DrawFlushText();
        return;
    }

    auto profile = CS16Crosshair_GetProfile();
    c.Text(48, 125, "#CS16_Setting_Style", Ink);
    c.Button(StylePrev, "<");
    c.Button(StyleNext, ">");
    c.Text(175, 125, Styles[profile.style], Accent);
    for (const auto& slider : Sliders)
        c.SliderRow(slider.box, slider.box.x < 300 ? 48 : 348, slider.name,
            slider.Value(profile), slider.low, slider.high);
    c.Text(48, 302, "#CS16_Setting_Outline", Ink);
    c.Button(OutlinePrev, "<");
    c.Button(OutlineNext, ">");
    c.Text(175, 302, Outlines[profile.outlineMode], Accent);
    c.Button(Dot, "#CS16_Setting_Dot", profile.dot);
    c.Button(Tee, "#CS16_Setting_Tee", profile.tee);
    c.Button(Recoil, "#CS16_Setting_Recoil", profile.recoil);

    c.Rect(Preview, {51, 56, 56, 255});
    c.Rect({Preview.x + Preview.w / 2, Preview.y, Preview.w / 2, Preview.h}, {91, 93, 86, 255});
    c.Rect(Preview, Line, true);
    c.Text(Preview.x + 10, Preview.y + 9, "#CS16_Setting_Preview", Ink);
    surface->DrawFlushText();
    CS16Crosshair_Preview(profile, c.X(Preview.x), c.Y(Preview.y + 24),
        c.X(Preview.x + Preview.w) - c.X(Preview.x), c.Y(Preview.h - 25), height * 3,
        [](void* context, int x, int y, int w, int h, const GuiColor& color) {
            auto* target = static_cast<vgui2::ISurface*>(context);
            target->DrawSetColor(color.r, color.g, color.b, color.a);
            target->DrawFilledRect(x, y, x + w, y + h);
        }, surface);

    c.Rect({48, 379, 544, 1}, Line);
    c.Button(PasteCode, "#CS16_Setting_Paste");
    c.Button(CopyCode, "#CS16_Setting_Copy");
    c.Button(Reset, "#CS16_Setting_Restore");
    const char* status = *m_status ? m_status : CS16Crosshair_Active() ? "" : "#CS16_Setting_EnableHint";
    if (*status)
        c.Text(48, 432, status, m_error ? GuiColor{255, 135, 117, 255} : Muted);
    surface->DrawFlushText();
}

bool CCS16SettingsOverlay::Press(int px, int py, int width, int height)
{
    if (width <= 0 || height <= 0)
        return false;
    const int x = px * 640 / width, y = py * 480 / height;
    if (Close.Has(x, y))
        return true;
    for (int index = 0; index < static_cast<int>(sizeof(Tabs) / sizeof(Tabs[0])); ++index)
        if (Tabs[index].Has(x, y))
        {
            m_tab = static_cast<Tab>(index);
            m_slider = -1;
            m_scrollGrab = -1;
            return false;
        }
    if (m_tab == Tab::Viewmodel)
    {
        if (ViewmodelScrollTrack.Has(x, y))
        {
            const Box thumb = ViewmodelThumb(m_viewmodelScroll);
            m_scrollGrab = thumb.Has(x, y) ? y - thumb.y : thumb.h / 2;
            ScrollThumbTo(y);
            return false;
        }
        if (!ViewmodelViewport.Has(x, y))
            return false;
        const int contentY = y + m_viewmodelScroll;
        if (!ApplyChoice(ViewmodelOptions, x, contentY))
        {
            const int bobChoice = ChoiceAt(BobChoice, x, contentY);
            if (bobChoice >= 0)
            {
                if (bobChoice != BobSelected())
                    CS16VGUI_SetCvarValue("cl_bob", BobValues[bobChoice]);
            }
            else if (PresetClassic.Has(x, contentY) || PresetReset.Has(x, contentY))
                ApplyViewmodelPreset(0.0f, 0.0f, 0.0f, 0.01f);
            else if (PresetDesktop.Has(x, contentY))
                ApplyViewmodelPreset(1.5f, 1.0f, -0.8f, 0.002f);
            else if (PresetCS2Classic.Has(x, contentY))
                ApplyViewmodelPreset(2.0f, 1.5f, -1.2f, 0.002f);
            else
                m_slider = PressCvarSliders(ViewmodelSliders, x, contentY);
        }
        return false;
    }
    if (m_tab == Tab::Radar)
    {
        const int visibility = ChoiceAt(RadarVisibility, x, y);
        if (visibility >= 0)
            CS16VGUI_SetRadarEnabled(visibility);
        else if (!ApplyChoice(RadarOptions, x, y))
            m_slider = PressCvarSliders(RadarSliders, x, y);
        return false;
    }
    if (m_tab == Tab::Hud)
    {
        ApplyChoice(HudOptions, x, y);
        return false;
    }
    if (m_tab == Tab::Menus)
    {
        const int preview = ChoiceAt(PreviewOption, x, y);
        if (preview >= 0)
            CS16MenuPreview_SetEnabled(preview != 0);
        else
            ApplyChoice(MenuOptions, x, y);
        return false;
    }
    if (m_tab == Tab::Gameplay)
    {
        ApplyChoice(GameplayOptions, x, y);
        return false;
    }
    if (PasteCode.Has(x, y))
        Paste();
    else if (CopyCode.Has(x, y))
        Copy();
    else if (Reset.Has(x, y))
    {
        CS16Crosshair_Reset();
        m_status = "#CS16_Setting_Restored";
        m_error = false;
    }
    else
    {
        for (int i = 0; i < static_cast<int>(sizeof(Sliders) / sizeof(Sliders[0])); ++i)
            if (Sliders[i].box.Has(x, y))
            {
                m_slider = i;
                SetCrosshairSlider(i, x);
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

void CCS16SettingsOverlay::Drag(int x, int y, int width, int height, bool down)
{
    if (!down)
    {
        m_slider = -1;
        m_scrollGrab = -1;
    }
    if (m_scrollGrab >= 0 && height > 0)
    {
        ScrollThumbTo(y * 480 / height);
        return;
    }
    if (m_slider < 0 || width <= 0)
        return;
    if (m_tab == Tab::Viewmodel)
        SetCvarSlider(ViewmodelSliders, m_slider, x * 640 / width);
    else if (m_tab == Tab::Radar)
        SetCvarSlider(RadarSliders, m_slider, x * 640 / width);
    else if (m_tab == Tab::Crosshair)
        SetCrosshairSlider(m_slider, x * 640 / width);
}

void CCS16SettingsOverlay::Scroll(int delta)
{
    if (m_tab == Tab::Viewmodel && m_slider < 0 && m_scrollGrab < 0)
        m_viewmodelScroll = std::clamp(m_viewmodelScroll - std::clamp(delta, -3, 3) * 32, 0, ViewmodelScrollMax);
}

void CCS16SettingsOverlay::ScrollThumbTo(int y)
{
    const int position = std::clamp(y - ViewmodelScrollTrack.y - m_scrollGrab, 0, ViewmodelThumbTravel);
    m_viewmodelScroll = (position * ViewmodelScrollMax + ViewmodelThumbTravel / 2) / ViewmodelThumbTravel;
}

void CCS16SettingsOverlay::Paste()
{
    if (m_tab != Tab::Crosshair)
        return;
    char* text = SDL_GetClipboardText();
    m_error = !CS16Crosshair_Import(text);
    SDL_free(text);
    m_status = m_error ? "#CS16_Setting_BadClipboard" : "#CS16_Setting_Imported";
}

void CCS16SettingsOverlay::Copy()
{
    if (m_tab != Tab::Crosshair)
        return;
    char code[CS16CrosshairCodeCapacity];
    if (!CS16Crosshair_Export(code))
    {
        m_status = "#CS16_Setting_CopyHint";
        m_error = true;
        return;
    }
    m_error = SDL_SetClipboardText(code) != 0;
    m_status = m_error ? "#CS16_Setting_CopyFailed" : "#CS16_Setting_Copied";
}

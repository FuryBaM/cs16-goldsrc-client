#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "hud.h"
#include "cl_util.h"
#include "hud/crosshair_profile.h"

namespace
{
// Wire layouts: https://github.com/akiver/csgo-sharecode/blob/main/doc/code_layout.md
constexpr char Alphabet[] = "ABCDEFGHJKLMNOPQRSTUVWXYZabcdefhijkmnopqrstuvwxyz23456789";
constexpr int Radix = sizeof(Alphabet) - 1;
constexpr int LegacySize = 18;
constexpr int CodeSize = 32;
constexpr int CodeCapacity = CS16CrosshairCodeCapacity;
constexpr int CodeDigits = CodeCapacity - 3;
using Payload = std::array<unsigned char, CodeSize>;
using Color = CS16CrosshairColor;
using Profile = CS16CrosshairProfile;

char Setting[] = "cl_crosshair_code";
const cvar_t* g_setting;
char g_previous[CodeCapacity];
bool g_loaded;
Profile g_profile;

int Read16(const Payload& bytes, int pos)
{
    return bytes[pos] | bytes[pos + 1] << 8;
}

std::uint32_t Read32(const Payload& bytes, int pos)
{
    return Read16(bytes, pos) | std::uint32_t(Read16(bytes, pos + 2)) << 16;
}

int Signed(int value, int limit)
{
    return value < limit / 2 ? value : value - limit;
}

int Checksum(const Payload& bytes, int size)
{
    unsigned sum = 0;
    for (int i = 1; i < size; ++i)
        sum += bytes[i];
    return sum & 255;
}

bool Unpack(const char* code, Payload& bytes, bool& legacy)
{
    const size_t length = strnlen(code, CodeCapacity);
    legacy = length < CodeDigits + 2 && !strncmp(code, "CSGO", 4);
    if (length >= CodeCapacity)
        return false;
    if (!legacy && strncmp(code, "CS", 2))
        return false;
    code += legacy ? 4 : 2;
    const int count = legacy ? 25 : CodeDigits;
    const int size = legacy ? LegacySize : CodeSize;
    int digits[CodeDigits];
    for (int i = 0; i < count; ++i)
    {
        if (legacy && i % 5 == 0 && *code == '-')
            ++code;
        if (!*code)
            return false;
        const char* digit = strchr(Alphabet, *code++);
        if (!digit)
            return false;
        digits[i] = static_cast<int>(digit - Alphabet);
    }
    if (*code)
        return false;

    for (int i = count - 1; i >= 0; --i)
    {
        int carry = digits[i];
        for (int pos = size - 1; pos >= 0; --pos)
        {
            carry += bytes[pos] * Radix;
            bytes[pos] = static_cast<unsigned char>(carry);
            carry >>= 8;
        }
        if (carry)
            return false;
    }
    return Checksum(bytes, size) == bytes[0];
}

Color ReadColor(const Payload& bytes, int pos)
{
    return {bytes[pos], bytes[pos + 1], bytes[pos + 2], bytes[pos + 3]};
}

bool Decode(const char* code, Profile& profile)
{
    Payload bytes{};
    bool legacy;
    if (!Unpack(code, bytes, legacy))
        return false;

    const int version = bytes[1];
    if (legacy && version == 1)
    {
        const int style = (bytes[13] >> 1) & 7;
        const int styles[] = {0, 4, 2, 0, 4, 5};
        if (style >= ARRAYSIZE(styles))
            return false;
        profile.style = styles[style];
        profile.length = static_cast<int>(std::nearbyint(bytes[14] * 0.1));
        profile.thickness = max(1, static_cast<int>(std::nearbyint(bytes[12] * 0.1)));
        const int gap = Signed(bytes[style < 2 ? 9 : 2], 256);
        profile.gap = (40 + gap) / 10 + (profile.thickness + 1) / 2;
        profile.color = ReadColor(bytes, 4);
        const Color presets[] = {{250,50,50,255}, {50,250,50,255}, {250,250,50,255},
            {50,50,250,255}, {50,250,250,255}};
        const int preset = bytes[10] & 7;
        const int alpha = bytes[13] & 64 ? profile.color.a : 255;
        if (preset < ARRAYSIZE(presets))
            profile.color = presets[preset];
        profile.color.a = alpha;
        profile.outlineMode = (bytes[10] & 8) ? 1 : 0;
        profile.dot = (bytes[13] & 16) != 0;
        profile.weaponGap = (bytes[13] & 32) != 0;
        profile.tee = (bytes[13] & 128) != 0;
        profile.recoil = (bytes[8] & 128) != 0;
        profile.splitDistance = bytes[8] & 7;
        profile.splitInner = min(100, (bytes[10] >> 4) * 10);
        profile.splitOuter = bound(30, (bytes[11] & 15) * 10, 100);
        profile.splitRatio = min(100, (bytes[11] >> 4) * 10);
    }
    else if (legacy && (version == 3 || version == 4))
    {
        profile.height = Read16(bytes, 14);
        profile.style = bytes[2] & 15;
        if (profile.style > (version == 3 ? 7 : 8))
            return false;
        profile.recoil = (bytes[2] & 16) != 0;
        profile.dot = (bytes[2] & 64) != 0;
        profile.tee = (bytes[2] & 128) != 0;
        profile.color = ReadColor(bytes, 3);
        profile.gap = bytes[7];
        profile.length = bytes[8];
        profile.spreadLimit = bytes[9];
        const auto packed = Read32(bytes, 10);
        profile.splitDistance = packed & 127;
        profile.splitInner = min(100, int((packed >> 7) & 31) * 5);
        profile.splitOuter = min(100, int((packed >> 12) & 15) * 5 + 30);
        profile.splitRatio = min(100, int((packed >> 16) & 127));
        profile.thickness = (packed >> 23) & 31;
        profile.outlineMode = version == 3 ? ((bytes[2] & 32) != 0) : ((packed >> 28) & 3);
    }
    else if (!legacy && version == 1)
    {
        profile.height = Read16(bytes, 2);
        profile.style = bytes[4] & 31;
        if (profile.style > 9)
            return false;
        profile.recoil = (bytes[4] & 32) != 0;
        profile.dot = (bytes[4] & 64) != 0;
        profile.tee = (bytes[4] & 128) != 0;
        profile.color = ReadColor(bytes, 5);
        profile.outline = ReadColor(bytes, 9);
        profile.thickness = min(32, bytes[13] & 63);
        profile.outlineMode = bytes[13] >> 6;
        profile.gap = bound(-3840, Signed(Read16(bytes, 14), 65536), 3840);
        profile.length = bytes[16];
        profile.spreadLimit = bytes[17];
        const auto packed = Read32(bytes, 18);
        profile.splitDistance = packed & 127;
        profile.splitInner = min(100, int((packed >> 7) & 127));
        profile.splitOuter = min(100, int((packed >> 14) & 127) + 30);
        profile.splitRatio = min(100, int((packed >> 21) & 127));
        profile.scopeColor = (packed & (1u << 28)) != 0;
        profile.scopeDot = min(200, bytes[22] + 10);
    }
    else
        return false;

    return profile.height >= 240 && profile.outlineMode <= 2;
}

void WriteColor(Payload& bytes, int pos, const Color& color)
{
    bytes[pos] = color.r;
    bytes[pos + 1] = color.g;
    bytes[pos + 2] = color.b;
    bytes[pos + 3] = color.a;
}

void Encode(const Profile& profile, char (&code)[CodeCapacity])
{
    Payload bytes{};
    bytes[1] = 1;
    bytes[2] = static_cast<unsigned char>(profile.height);
    bytes[3] = profile.height >> 8;
    bytes[4] = profile.style | (profile.recoil ? 32 : 0) | (profile.dot ? 64 : 0) |
        (profile.tee ? 128 : 0);
    WriteColor(bytes, 5, profile.color);
    WriteColor(bytes, 9, profile.outline);
    bytes[13] = profile.thickness | (profile.outlineMode << 6);
    const auto gap = static_cast<std::uint16_t>(profile.gap);
    bytes[14] = static_cast<unsigned char>(gap);
    bytes[15] = gap >> 8;
    bytes[16] = profile.length;
    bytes[17] = profile.spreadLimit;
    const std::uint32_t packed = profile.splitDistance | (profile.splitInner << 7) |
        ((profile.splitOuter - 30) << 14) | (profile.splitRatio << 21) |
        (profile.scopeColor ? (1u << 28) : 0);
    for (int i = 0; i < 4; ++i)
        bytes[18 + i] = static_cast<unsigned char>(packed >> (8 * i));
    bytes[22] = profile.scopeDot - 10;
    bytes[0] = Checksum(bytes, CodeSize);

    code[0] = 'C';
    code[1] = 'S';
    for (int digit = 0; digit < CodeDigits; ++digit)
    {
        int remainder = 0;
        for (unsigned char& value : bytes)
        {
            const int dividend = (remainder << 8) | value;
            value = static_cast<unsigned char>(dividend / Radix);
            remainder = dividend % Radix;
        }
        code[digit + 2] = Alphabet[remainder];
    }
    code[CodeCapacity - 1] = '\0';
}

const Profile* ActiveProfile()
{
    if (!g_setting || !g_setting->string)
        return nullptr;
    const char* code = g_setting->string;
    const size_t length = strnlen(code, CodeCapacity);
    if (length >= CodeCapacity)
        return nullptr;
    if (strcmp(code, g_previous))
    {
        memcpy(g_previous, code, length + 1);
        g_profile = {};
        g_loaded = *code && Decode(code, g_profile);
    }
    return g_loaded ? &g_profile : nullptr;
}

void ImportCommand()
{
    if (gEngfuncs.Cmd_Argc() != 2)
    {
        gEngfuncs.Con_Printf("Usage: crosshair_import <CSGO-... or CS... code>\n");
        return;
    }
    if (!CS16Crosshair_Import(gEngfuncs.Cmd_Argv(1)))
    {
        gEngfuncs.Con_Printf("Invalid or unsupported crosshair code.\n");
        return;
    }
    gEngfuncs.Con_Printf("Crosshair imported.\n");
}

void ExportCommand()
{
    char code[CodeCapacity];
    if (!CS16Crosshair_Export(code))
    {
        gEngfuncs.Con_Printf("Import a crosshair before exporting a CS2 code.\n");
        return;
    }
    gEngfuncs.Con_Printf("CS2 crosshair: %s\n", code);
}

struct Rect { int x, y, w, h; };

struct Painter
{
    Rect clip;
    const Profile& profile;
    CS16CrosshairFill fill;
    void* context;

    void Fill(Rect r, const Color& color, int opacity = 100) const
    {
        const int left = max(clip.x, r.x), top = max(clip.y, r.y);
        const int right = min(clip.x + clip.w, r.x + r.w), bottom = min(clip.y + clip.h, r.y + r.h);
        if (right > left && bottom > top && opacity > 0)
            fill(context, left, top, right - left, bottom - top,
                {color.r, color.g, color.b, color.a * opacity / 100});
    }

    void Stroke(Rect r, int opacity = 100) const
    {
        if (r.w <= 0 || r.h <= 0)
            return;
        if (profile.outlineMode)
        {
            const int extra = profile.outlineMode == 1 ? 1 : 0;
            Fill({r.x - 1, r.y - 1, r.w + 1 + extra, 1}, profile.outline, opacity);
            Fill({r.x - 1, r.y, 1, r.h}, profile.outline, opacity);
            if (extra)
            {
                Fill({r.x + r.w, r.y, 1, r.h}, profile.outline, opacity);
                Fill({r.x - 1, r.y + r.h, r.w + 2, 1}, profile.outline, opacity);
            }
        }
        Fill(r, profile.color, opacity);
    }

    void Cross(int x, int y, int gap, int length, int thick, int opacity = 100) const
    {
        const int half = thick / 2, other = thick - half;
        if (!profile.tee)
            Stroke({x - half, y - gap - length, thick, length}, opacity);
        Stroke({x - half, y + gap, thick, length}, opacity);
        Stroke({x - gap - length, y - half, length, thick}, opacity);
        Stroke({x + gap, y - half, length, thick}, opacity);
    }

    void Quad(int x, int y, int gap, int length, int thick) const
    {
        for (int sy : {-1, 1})
        {
            if (sy < 0 && profile.tee)
                continue;
            for (int sx : {-1, 1})
            {
                const int hx = sx < 0 ? x - gap - length : x + gap;
                const int hy = sy < 0 ? y - gap - length : y + gap;
                Stroke({hx, sy < 0 ? hy : hy + length - thick, length, thick});
                Stroke({sx < 0 ? hx : hx + length - thick, sy < 0 ? hy + thick : hy,
                    thick, length - thick});
            }
        }
    }

    void Square(int x, int y, int radius, int thick) const
    {
        const int side = radius * 2 + thick;
        const int startX = x - radius - thick / 2, startY = y - radius - thick / 2;
        Stroke({startX, startY, side, thick});
        Stroke({startX, startY + side - thick, side, thick});
        Stroke({startX, startY + thick, thick, side - 2 * thick});
        Stroke({startX + side - thick, startY + thick, thick, side - 2 * thick});
    }

    void Circle(int x, int y, int radius, int thick) const
    {
        const auto ring = [&](int outer, int inner, int ox, int oy, const Color& color)
        {
            const int lastRow = min(outer, clip.y + clip.h - 1 - oy);
            for (int row = max(-outer, clip.y - oy); row <= lastRow; ++row)
            {
                const int edge = static_cast<int>(sqrtf(float(outer) * outer - float(row) * row));
                if (abs(row) >= inner)
                    Fill({ox - edge, oy + row, edge * 2 + 1, 1}, color);
                else
                {
                    const int hole = static_cast<int>(sqrtf(float(inner * inner - row * row)));
                    Fill({ox - edge, oy + row, edge - hole, 1}, color);
                    Fill({ox + hole + 1, oy + row, edge - hole, 1}, color);
                }
            }
        };
        if (profile.outlineMode)
        {
            const int shift = profile.outlineMode == 2 ? -1 : 0;
            ring(radius + 1, max(0, radius - thick - 1), x + shift, y + shift, profile.outline);
        }
        ring(radius, max(0, radius - thick), x, y, profile.color);
    }
};

void DrawProfile(const Profile& profile, Rect clip, int screenHeight, int x, int y,
    float movement, float shots, int weaponGap, CS16CrosshairFill fill, void* context)
{
    const Painter paint{clip, profile, fill, context};
    const float scale = static_cast<float>(screenHeight) / profile.height;
    const auto px = [scale](float value) { return static_cast<int>(lroundf(value * scale)); };
    const int thick = max(1, px(static_cast<float>(profile.thickness)));
    const int length = px(static_cast<float>(profile.length));
    const int style = profile.style;
    const float spread = (style == 5 ? shots : movement + shots) * screenHeight / 480.0f;
    const int dynamic = min(px(static_cast<float>(profile.spreadLimit)), static_cast<int>(lroundf(spread)));
    const int base = px(static_cast<float>(profile.gap)) +
        (profile.weaponGap ? (weaponGap - 4) * screenHeight / 480 : 0);
    const bool moves = style == 0 || style == 1 || style == 2 || style == 5 || style == 7;
    const int gap = base + (moves ? dynamic : 0);

    switch (style)
    {
    case 1:
    case 3:
        paint.Circle(x, y, bound(thick, gap, max(clip.w, clip.h)), thick);
        break;
    case 6:
        break;
    case 7:
    case 9:
        if (length > 0)
            paint.Quad(x, y, gap, length, min(thick, length));
        break;
    case 8:
        paint.Square(x, y, max(0, gap), thick);
        break;
    default:
    {
        const int threshold = px(static_cast<float>(profile.splitDistance));
        const int outer = length * profile.splitRatio / 100;
        if (style == 2 && dynamic > threshold && outer > 0)
        {
            const int inner = length - outer;
            paint.Cross(x, y, base + threshold, inner, thick, profile.splitInner);
            paint.Cross(x, y, gap + inner, outer, thick, profile.splitOuter);
        }
        else
            paint.Cross(x, y, gap, length, thick);
        break;
    }
    }
    if (profile.dot || style == 6)
        paint.Stroke({x - thick / 2, y - thick / 2, thick, thick});
}
}

void CS16Crosshair_Init()
{
    g_setting = CVAR_CREATE(Setting, "", FCVAR_ARCHIVE);
    gEngfuncs.pfnAddCommand("crosshair_import", ImportCommand);
    gEngfuncs.pfnAddCommand("crosshair_export", ExportCommand);
    gEngfuncs.pfnAddCommand("crosshair_reset", CS16Crosshair_Reset);
}

bool CS16Crosshair_Active()
{
    return ActiveProfile() != nullptr;
}

CS16CrosshairProfile CS16Crosshair_GetProfile()
{
    const auto* active = ActiveProfile();
    return active ? *active : Profile{};
}

void CS16Crosshair_Apply(const CS16CrosshairProfile& profile)
{
    char code[CodeCapacity];
    Encode(profile, code);
    gEngfuncs.Cvar_Set(Setting, code);
}

bool CS16Crosshair_Import(const char* code)
{
    if (!code)
        return false;
    char clean[CodeCapacity];
    code += strspn(code, " \t\r\n");
    const size_t length = strcspn(code, " \t\r\n");
    if (!length || length >= CodeCapacity || code[length + strspn(code + length, " \t\r\n")])
        return false;
    memcpy(clean, code, length);
    clean[length] = '\0';
    Profile profile;
    if (!Decode(clean, profile))
        return false;
    gEngfuncs.Cvar_Set(Setting, clean);
    return true;
}

bool CS16Crosshair_Export(char (&code)[CS16CrosshairCodeCapacity])
{
    const auto* profile = ActiveProfile();
    if (!profile)
        return false;
    Encode(*profile, code);
    return true;
}

void CS16Crosshair_Reset()
{
    gEngfuncs.Cvar_Set(Setting, "");
}

void CS16Crosshair_Preview(const CS16CrosshairProfile& profile, int x, int y,
    int width, int height, int screenHeight, CS16CrosshairFill fill, void* context)
{
    DrawProfile(profile, {x, y, width, height}, screenHeight, x + width / 2, y + height / 2,
        0.0f, 0.0f, 4, fill, context);
}

bool CS16Crosshair_Draw(int width, int height, float movement, float shots, int weaponGap, bool visible)
{
    const auto* profile = ActiveProfile();
    if (!profile || width <= 0 || height <= 0)
        return false;
    if (!visible)
        return true;
    int dx = 0, dy = 0;
    if (profile->recoil)
        CS16Crosshair_RecoilOffset(width, height, 1.0f, dx, dy);
    DrawProfile(*profile, {0, 0, width, height}, height, width / 2 + dx, height / 2 + dy,
        movement, shots, weaponGap,
        [](void*, int x, int y, int w, int h, const Color& color) {
            FillRGBABlend(x, y, w, h, color.r, color.g, color.b, color.a);
        }, nullptr);
    return true;
}

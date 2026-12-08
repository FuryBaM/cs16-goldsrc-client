#pragma once

constexpr int CS16CrosshairCodeCapacity = 47;

struct CS16CrosshairColor { int r, g, b, a; };

struct CS16CrosshairProfile
{
    int height = 480;
    int style = 4;
    int gap = 4;
    int length = 5;
    int thickness = 1;
    CS16CrosshairColor color{50, 250, 50, 255};
    CS16CrosshairColor outline{0, 0, 0, 255};
    int outlineMode = 0;
    int spreadLimit = 255;
    int splitDistance = 3;
    int splitInner = 100;
    int splitOuter = 50;
    int splitRatio = 30;
    int scopeDot = 100;
    bool scopeColor = false;
    bool dot = false;
    bool tee = false;
    bool recoil = false;
    bool weaponGap = false;
};

using CS16CrosshairFill = void (*)(void*, int x, int y, int wide, int tall, const CS16CrosshairColor&);

void CS16Crosshair_Init();
bool CS16Crosshair_Active();
CS16CrosshairProfile CS16Crosshair_GetProfile();
void CS16Crosshair_Apply(const CS16CrosshairProfile& profile);
bool CS16Crosshair_Import(const char* code);
bool CS16Crosshair_Export(char (&code)[CS16CrosshairCodeCapacity]);
void CS16Crosshair_Reset();
void CS16Crosshair_Preview(const CS16CrosshairProfile& profile, int x, int y,
    int width, int height, int screenHeight, CS16CrosshairFill fill, void* context);
bool CS16Crosshair_Draw(int width, int height, float movement, float shots, int weaponGap, bool visible);
bool CS16Crosshair_RecoilOffset(int width, int height, float scale, int& x, int& y);

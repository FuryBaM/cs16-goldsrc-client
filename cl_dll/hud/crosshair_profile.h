#pragma once

void CS16Crosshair_Init();
bool CS16Crosshair_Active();
bool CS16Crosshair_Draw(int width, int height, float movement, float shots, int weaponGap, bool visible);
bool CS16Crosshair_RecoilOffset(int width, int height, float scale, int& x, int& y);

// Steam GoldSrc VGUI2 interface bootstrap.
//
// Keep the VGUI2 interfaces opaque here. The Steam DLL uses a Microsoft C++
// ABI, so ordinary client code should not depend on its C++ headers.

#ifndef CS16_VGUI2_H
#define CS16_VGUI2_H

#ifdef __cplusplus
extern "C" {
#endif

int CS16VGUI2_Startup(void);
void CS16VGUI2_Shutdown(void);
void CS16VGUI2_RegisterCommands(void);

int CS16VGUI2_IsAvailable(void);
void* CS16VGUI2_GetInterface(const char* versionName);

int CS16VGUI2_IsViewportReady(void);
int CS16VGUI2_ShowMenu(int menuId);
void CS16VGUI2_HideMenu(void);
int CS16VGUI2_IsMenuVisible(void);
int CS16VGUI2_IsSettingsVisible(void);
int CS16VGUI2_ToggleSettings(void);
int CS16VGUI2_GetCurrentMenu(void);
int CS16VGUI2_KeyInput(int down, int keynum, const char* currentBinding);
void CS16VGUI2_SetTeam(int team);
void CS16VGUI2_SetLegacyCursorVisible(int visible, int scoreboard);
int CS16VGUI2_GetCursorPosition(int* x, int* y);
void CS16VGUI2_BeginHudTextFrame(void);
int CS16VGUI2_BeginHudScoreboard(void);
void CS16VGUI2_EndHudScoreboard(void);
int CS16VGUI2_QueueScoreboardCharacter(int x, int y, int ch, int r, int g, int b);
int CS16VGUI2_QueueScoreboardRect(int x, int y, int wide, int tall,
    int r, int g, int b, int a);
void CS16VGUI2_SetHudAvatar(int playerIndex, unsigned long long steamId,
    int image, const unsigned char* rgba, int wide, int tall);
void CS16VGUI2_DrawHudAvatar(int playerIndex, int x, int y, int size, int alpha);
int CS16VGUI2_DrawHudOverview(const char* filename, int rotateClockwise,
    int x, int y, int wide, int tall, int alpha);
int CS16VGUI2_DrawHudOverviewRegion(const char* filename, int rotateClockwise,
    int x, int y, int wide, int tall, int alpha,
    float u0, float v0, float u1, float v1);
void CS16VGUI2_DrawHudRect(int x, int y, int wide, int tall,
    int r, int g, int b, int a);
void CS16VGUI2_DrawHudOverlayRect(int x, int y, int wide, int tall,
    int r, int g, int b, int a);
int CS16VGUI2_DrawHudString(int x, int y, const char* text,
    int r, int g, int b, int a);
int CS16VGUI2_DrawHudOverlayString(int x, int y, const char* text,
    int r, int g, int b, int a);
int CS16VGUI2_GetHudStringSize(const char* text, int* wide, int* tall);
// Height of the font HUD strings are drawn with, 0 when VGUI2 is unavailable.
int CS16VGUI2_GetHudFontTall(void);
void CS16VGUI2_ShutdownViewport(void);

#ifdef __cplusplus
}
#endif

#endif

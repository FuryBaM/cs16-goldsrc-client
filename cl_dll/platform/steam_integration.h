#pragma once

void CS16Steam_Init(void);
void CS16Steam_Frame(double time);
void CS16Steam_Shutdown(void);
const char* CS16Steam_Status(void);
bool CS16Steam_OpenProfile(unsigned long long steamId);
bool CS16Steam_CopyProfileLink(unsigned long long steamId);
bool CS16Steam_FormatSteamId(unsigned long long steamId, char* out, int outSize);
bool CS16Steam_CopySteamId(unsigned long long steamId);
void CS16Steam_QueueAvatar(int playerIndex, unsigned long long steamId,
    int x, int y, int size, int alpha, float time);

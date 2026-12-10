#include "steam_integration.h"

#include "../hud.h"
#include "../cl_util.h"
#include "../ui/vgui2/cs_vgui2.h"

#include <windows.h>
#include <shellapi.h>
#include <SDL2/SDL_clipboard.h>
#include <stdio.h>
#include <string.h>

namespace
{
typedef void* (__cdecl* SteamInterfaceFn)();
typedef int (__cdecl* GetFriendAvatarFn)(void*, unsigned long long);
typedef bool (__cdecl* RequestUserInformationFn)(void*, unsigned long long, bool);
typedef bool (__cdecl* GetImageSizeFn)(void*, int, unsigned int*, unsigned int*);
typedef bool (__cdecl* GetImageRGBAFn)(void*, int, unsigned char*, int);
typedef bool (__cdecl* SetRichPresenceFn)(void*, const char*, const char*);
typedef void (__cdecl* ClearRichPresenceFn)(void*);

struct SteamApi
{
    void* friends;
    void* utils;
    GetFriendAvatarFn getFriendAvatar;
    RequestUserInformationFn requestUserInformation;
    GetImageSizeFn getImageSize;
    GetImageRGBAFn getImageRGBA;
    SetRichPresenceFn setRichPresence;
    ClearRichPresenceFn clearRichPresence;
    bool ready;
};

struct AvatarCache
{
    unsigned long long steamId;
    double nextRetry;
    int image;
    int wide, tall;
    bool userInformationRequested;
    bool valid;
    unsigned char rgba[64 * 64 * 4];
};

SteamApi g_steam;
AvatarCache g_avatars[33];
cvar_t* g_steamPresence = NULL;
double g_nextApiRetry = 0.0;
double g_nextPresenceUpdate = 0.0;
char g_lastStatus[128];

template <typename T>
T SteamProc(HMODULE module, const char* name)
{
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

bool ResolveModernSteamApi(HMODULE module, SteamApi& api)
{
    SteamInterfaceFn getFriends = SteamProc<SteamInterfaceFn>(module, "SteamAPI_SteamFriends_v017");
    SteamInterfaceFn getUtils = SteamProc<SteamInterfaceFn>(module, "SteamAPI_SteamUtils_v010");
    if (!getFriends || !getUtils)
        return false;

    api.getFriendAvatar = SteamProc<GetFriendAvatarFn>(module,
        "SteamAPI_ISteamFriends_GetMediumFriendAvatar");
    if (!api.getFriendAvatar)
        api.getFriendAvatar = SteamProc<GetFriendAvatarFn>(module,
            "SteamAPI_ISteamFriends_GetSmallFriendAvatar");
    api.requestUserInformation = SteamProc<RequestUserInformationFn>(module,
        "SteamAPI_ISteamFriends_RequestUserInformation");
    api.getImageSize = SteamProc<GetImageSizeFn>(module, "SteamAPI_ISteamUtils_GetImageSize");
    api.getImageRGBA = SteamProc<GetImageRGBAFn>(module, "SteamAPI_ISteamUtils_GetImageRGBA");

    if (!api.getFriendAvatar || !api.getImageSize || !api.getImageRGBA)
        return false;

    api.friends = getFriends();
    api.utils = getUtils();
    api.setRichPresence = SteamProc<SetRichPresenceFn>(module,
        "SteamAPI_ISteamFriends_SetRichPresence");
    api.clearRichPresence = SteamProc<ClearRichPresenceFn>(module,
        "SteamAPI_ISteamFriends_ClearRichPresence");
    return api.friends && api.utils;
}

// Steamworks SDK 1.23, Win32. The explicitly requested interfaces below
// pin these vtable slots. SteamFriends013 takes CSteamID by value as 64 bits.
template <typename T>
T LegacySteamMethod(void* instance, int slot)
{
    return reinterpret_cast<T>((*static_cast<void***>(instance))[slot]);
}

constexpr int STEAM_CLIENT_012_GET_FRIENDS = 8;
constexpr int STEAM_CLIENT_012_GET_UTILS = 9;
constexpr int STEAM_FRIENDS_013_GET_MEDIUM_AVATAR = 28;
constexpr int STEAM_FRIENDS_013_REQUEST_USER_INFORMATION = 30;
constexpr int STEAM_UTILS_005_GET_IMAGE_SIZE = 5;
constexpr int STEAM_UTILS_005_GET_IMAGE_RGBA = 6;

int LegacyGetFriendAvatar(void* friends, unsigned long long steamId)
{
    using Method = int (__thiscall*)(void*, unsigned long long);
    return LegacySteamMethod<Method>(friends, STEAM_FRIENDS_013_GET_MEDIUM_AVATAR)(friends, steamId);
}

bool LegacyRequestUserInformation(void* friends, unsigned long long steamId, bool nameOnly)
{
    using Method = bool (__thiscall*)(void*, unsigned long long, bool);
    return LegacySteamMethod<Method>(friends, STEAM_FRIENDS_013_REQUEST_USER_INFORMATION)(
        friends, steamId, nameOnly);
}

bool LegacyGetImageSize(void* utils, int image, unsigned int* wide, unsigned int* tall)
{
    using Method = bool (__thiscall*)(void*, int, unsigned int*, unsigned int*);
    return LegacySteamMethod<Method>(utils, STEAM_UTILS_005_GET_IMAGE_SIZE)(utils, image, wide, tall);
}

bool LegacyGetImageRGBA(void* utils, int image, unsigned char* rgba, int bytes)
{
    using Method = bool (__thiscall*)(void*, int, unsigned char*, int);
    return LegacySteamMethod<Method>(utils, STEAM_UTILS_005_GET_IMAGE_RGBA)(utils, image, rgba, bytes);
}

bool ResolveLegacySteamApi(HMODULE module, SteamApi& api)
{
    // The unversioned accessors identify the legacy Steam API. Keep waiting
    // for the modern accessors if its Steam connection is still starting.
    if (!GetProcAddress(module, "SteamFriends") || !GetProcAddress(module, "SteamUtils"))
        return false;

    using GetHandleFn = int (__cdecl*)();
    using CreateInterfaceFn = void* (__cdecl*)(const char*, int*);
    GetHandleFn getUser = SteamProc<GetHandleFn>(module, "SteamAPI_GetHSteamUser");
    GetHandleFn getPipe = SteamProc<GetHandleFn>(module, "SteamAPI_GetHSteamPipe");
    CreateInterfaceFn createInterface = SteamProc<CreateInterfaceFn>(
        GetModuleHandleA("steamclient.dll"), "CreateInterface");
    if (!getUser || !getPipe || !createInterface)
        return false;

    const int user = getUser();
    const int pipe = getPipe();
    if (!user || !pipe)
        return false;

    // Reuse the engine's connection and request the exact ABI by name.
    void* client = createInterface("SteamClient012", nullptr);
    if (!client)
        return false;

    using GetFriends = void* (__thiscall*)(void*, int, int, const char*);
    using GetUtils = void* (__thiscall*)(void*, int, const char*);
    api.friends = LegacySteamMethod<GetFriends>(client, STEAM_CLIENT_012_GET_FRIENDS)(
        client, user, pipe, "SteamFriends013");
    api.utils = LegacySteamMethod<GetUtils>(client, STEAM_CLIENT_012_GET_UTILS)(
        client, pipe, "SteamUtils005");
    if (!api.friends || !api.utils)
        return false;

    api.getFriendAvatar = LegacyGetFriendAvatar;
    api.requestUserInformation = LegacyRequestUserInformation;
    api.getImageSize = LegacyGetImageSize;
    api.getImageRGBA = LegacyGetImageRGBA;
    return true;
}

double SteamClock(double fallback)
{
    return gEngfuncs.GetAbsoluteTime ? gEngfuncs.GetAbsoluteTime() : fallback;
}

bool ResolveSteamApi(double now)
{
    if (g_steam.ready)
        return true;
    if (now < g_nextApiRetry)
        return false;

    g_nextApiRetry = now + 1.0;

    HMODULE module = GetModuleHandleA("steam_api.dll");
    if (!module)
        return false;

    SteamApi api{};
    if (!ResolveModernSteamApi(module, api))
    {
        api = SteamApi{};
        if (!ResolveLegacySteamApi(module, api))
            return false;
    }

    api.ready = true;
    g_steam = api;
    return true;
}

const char* CurrentMapName()
{
    const char* level = gEngfuncs.pfnGetLevelName();
    if (!level || !level[0])
        return NULL;
    const char* name = strrchr(level, '/');
    if (!name)
        name = strrchr(level, '\\');
    return name ? name + 1 : level;
}
}

void CS16Steam_Init(void)
{
    memset(&g_steam, 0, sizeof(g_steam));
    memset(g_avatars, 0, sizeof(g_avatars));
    g_lastStatus[0] = '\0';
    g_nextApiRetry = 0.0;
    g_nextPresenceUpdate = 0.0;
    g_steamPresence = CVAR_CREATE("cl_steam_rich_presence", "1", FCVAR_ARCHIVE);
}

void CS16Steam_QueueAvatar(int playerIndex, unsigned long long steamId,
    int x, int y, int size, int alpha, float time)
{
    const bool individualAccount = ((steamId >> 52) & 0xf) == 1 &&
        static_cast<unsigned int>(steamId) != 0;
    if (playerIndex <= 0 || playerIndex >= 33 || !individualAccount ||
        !CS16VGUI2_IsViewportReady())
        return;

    AvatarCache& avatar = g_avatars[playerIndex];
    if (avatar.steamId != steamId)
    {
        memset(&avatar, 0, sizeof(avatar));
        avatar.steamId = steamId;
    }

    // The HUD clock can restart when changing maps while Steam is still
    // fetching this player's avatar.
    const double now = SteamClock(time);
    if (now >= avatar.nextRetry && ResolveSteamApi(now))
    {
        bool waitingForPersona = false;
        if (!avatar.userInformationRequested && g_steam.requestUserInformation)
        {
            waitingForPersona = g_steam.requestUserInformation(g_steam.friends, steamId, false);
            avatar.userInformationRequested = true;
        }

        const int image = waitingForPersona ? 0 : g_steam.getFriendAvatar(g_steam.friends, steamId);
        // Legacy Steam can return its question-mark image before the profile
        // image arrives. Recheck the handle without decoding the same image.
        avatar.nextRetry = now + (image > 0 ? 5.0 : 1.0);
        if (image > 0 && image != avatar.image)
        {
            unsigned int wide = 0, tall = 0;
            if (g_steam.getImageSize(g_steam.utils, image, &wide, &tall) &&
                wide > 0 && tall > 0 && wide <= 64 && tall <= 64 &&
                g_steam.getImageRGBA(g_steam.utils, image, avatar.rgba,
                    static_cast<int>(wide * tall * 4)))
            {
                avatar.wide = static_cast<int>(wide);
                avatar.tall = static_cast<int>(tall);
                avatar.image = image;
                avatar.valid = true;
            }
            else
            {
                avatar.nextRetry = now + 2.0;
            }
        }
    }

    if (avatar.valid)
    {
        CS16VGUI2_SetHudAvatar(playerIndex, steamId, avatar.image, avatar.rgba,
            avatar.wide, avatar.tall);
        CS16VGUI2_DrawHudAvatar(playerIndex, x, y, size, alpha);
    }
}

void CS16Steam_Frame(double time)
{
    if (!g_steamPresence || g_steamPresence->value == 0.0f)
    {
        if (g_lastStatus[0])
        {
            if (g_steam.ready && g_steam.clearRichPresence && g_steam.friends)
                g_steam.clearRichPresence(g_steam.friends);
            g_lastStatus[0] = '\0';
            g_nextPresenceUpdate = 0.0;
        }
        return;
    }

    if (time < g_nextPresenceUpdate || !ResolveSteamApi(SteamClock(time)) ||
        !g_steam.setRichPresence)
        return;

    g_nextPresenceUpdate = time + 15.0;
    char status[128];
    const char* map = CurrentMapName();
    if (map)
    {
        char cleanMap[64];
        strncpy(cleanMap, map, sizeof(cleanMap));
        cleanMap[sizeof(cleanMap) - 1] = '\0';
        char* extension = strrchr(cleanMap, '.');
        if (extension)
            *extension = '\0';
        sprintf(status, "Counter-Strike 1.6 - %s", cleanMap);
    }
    else
    {
        strcpy(status, "Counter-Strike 1.6");
    }

    if (strcmp(status, g_lastStatus))
    {
        g_steam.setRichPresence(g_steam.friends, "status", status);
        strncpy(g_lastStatus, status, sizeof(g_lastStatus));
        g_lastStatus[sizeof(g_lastStatus) - 1] = '\0';
    }
}

static void FormatProfileLink(char (&url)[64], unsigned long long steamId)
{
    snprintf(url, sizeof(url), "https://steamcommunity.com/profiles/%llu", steamId);
}

bool CS16Steam_OpenProfile(unsigned long long steamId)
{
    char steamUrl[64];
    snprintf(steamUrl, sizeof(steamUrl), "steam://url/SteamIDPage/%llu", steamId);
    if (reinterpret_cast<INT_PTR>(ShellExecuteA(nullptr, "open", steamUrl,
        nullptr, nullptr, SW_SHOWNORMAL)) > 32)
        return true;

    char url[64];
    FormatProfileLink(url, steamId);
    return reinterpret_cast<INT_PTR>(ShellExecuteA(nullptr, "open", url,
        nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

bool CS16Steam_CopyProfileLink(unsigned long long steamId)
{
    char url[64];
    FormatProfileLink(url, steamId);
    return SDL_SetClipboardText(url) == 0;
}

bool CS16Steam_FormatSteamId(unsigned long long steamId, char* out, int outSize)
{
    if (!out || outSize <= 0)
        return false;
    out[0] = '\0';
    if ((steamId >> 56) != 1 || ((steamId >> 52) & 0xf) != 1)
        return false;
    const unsigned int accountId = static_cast<unsigned int>(steamId & 0xFFFFFFFFULL);
    if (accountId == 0)
        return false;
    const int written = snprintf(out, static_cast<size_t>(outSize),
        "STEAM_0:%u:%u", accountId & 1u, accountId >> 1);
    return written > 0 && written < outSize;
}

bool CS16Steam_CopySteamId(unsigned long long steamId)
{
    char id[32];
    if (!CS16Steam_FormatSteamId(steamId, id, static_cast<int>(sizeof(id))))
        return false;
    return SDL_SetClipboardText(id) == 0;
}

const char* CS16Steam_Status(void)
{
    if (!g_steam.ready)
        return "API unavailable";
    if (!g_steam.setRichPresence)
        return "API ready, presence unsupported";
    return g_steamPresence && g_steamPresence->value != 0.0f
        ? "API ready, presence enabled" : "API ready, presence disabled";
}

void CS16Steam_Shutdown(void)
{
    if (g_steam.ready && g_steam.clearRichPresence && g_steam.friends)
        g_steam.clearRichPresence(g_steam.friends);
    memset(&g_steam, 0, sizeof(g_steam));
    memset(g_avatars, 0, sizeof(g_avatars));
}

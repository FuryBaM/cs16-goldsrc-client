#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "hud/crosshair_profile.h"
#include "ui/common/cs_localize.h"
#include "voice_banmgr.h"

cl_enginefunc_t gEngfuncs{};
bool CS16Crosshair_RecoilOffset(int, int, float, int&, int&) { return false; }

namespace
{
cvar_t crosshair{};
cvar_t language{};
cvar_t uiLanguage{};
std::string crosshairCode;
std::string languageName{"english"};
std::string uiLanguageName{"auto"};
std::string customLocalization;
std::string englishOverride;
bool loadClientUiFiles = true;
void (*reloadLocalization)();
void PrintToConsole(char*, ...) {}

void Check(bool condition, const char* expression, int line)
{
    if (condition)
        return;
    std::fprintf(stderr, "client_tests.cpp(%d): %s failed\n", line, expression);
    std::exit(1);
}

#define CHECK(expression) Check((expression), #expression, __LINE__)

void InstallEngineStubs()
{
    gEngfuncs.pfnRegisterVariable = [](char* name, char*, int) -> cvar_t* {
        if (!std::strcmp(name, "cs_ui_language"))
        {
            uiLanguage.string = uiLanguageName.data();
            return &uiLanguage;
        }
        crosshair.string = crosshairCode.data();
        return &crosshair;
    };
    gEngfuncs.Cvar_Set = [](char*, char* value) {
        crosshairCode = value;
        crosshair.string = crosshairCode.data();
    };
    gEngfuncs.pfnAddCommand = [](char* name, void (*command)()) -> int {
        if (!std::strcmp(name, "cs_localize_reload"))
            reloadLocalization = command;
        return 1;
    };
    gEngfuncs.pfnGetCvarPointer = [](const char* name) -> cvar_t* {
        if (std::strcmp(name, "cl_language"))
            return nullptr;
        language.string = languageName.data();
        return &language;
    };
    gEngfuncs.COM_LoadFile = [](char* path, int, int* size) -> byte* {
        static char english[] = "\"lang\" { \"Tokens\" { \"Sample\" \"English text\" } }";
        static char russian[] = u8"\"lang\" { \"Tokens\" { \"Sample\" \"\u0422\u0435\u043a\u0441\u0442\" } }";
        static std::string loadedResource;
        if (!std::strcmp(path, "resource/cstrike_english.txt"))
            loadedResource = english;
        else if (!std::strcmp(path, "resource/cstrike_russian.txt"))
            loadedResource = russian;
        else if (!loadClientUiFiles)
            return nullptr;
        else if (!std::strcmp(path, "resource/cs16_client_custom.res"))
            loadedResource = customLocalization;
        else if (!std::strcmp(path, "resource/cs16_client_english.res") && !englishOverride.empty())
            loadedResource = englishOverride;
        else if (!std::strcmp(path, "resource/cs16_client_english.res") ||
                 !std::strcmp(path, "resource/cs16_client_russian.res"))
        {
            std::ifstream file(path, std::ios::binary);
            CHECK(file.good());
            loadedResource.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
        else
            return nullptr;
        *size = static_cast<int>(loadedResource.size());
        return reinterpret_cast<byte*>(loadedResource.data());
    };
    gEngfuncs.COM_FreeFile = [](void*) {};
}

void TestMessageReader()
{
    unsigned char payload[]{26, 0x11, 0x02, 'o', 'k', 0, 0x7f};
    BufferReader reader(payload, sizeof(payload));
    CHECK(reader.ReadByte() == 26);
    CHECK(reader.ReadShort() == 0x0211);
    CHECK(!std::strcmp(reader.ReadString(), "ok"));
    CHECK(reader.Remaining() == 1);
    CHECK(reader.ReadByte() == 0x7f);
    CHECK(!reader.Bad() && reader.Remaining() == 0);
    reader.ReadByte();
    CHECK(reader.Bad());

    unsigned char unterminated[]{'a', 'b'};
    BufferReader string(unterminated, sizeof(unterminated));
    CHECK(!*string.ReadString());
    CHECK(string.Bad());
    BufferReader part(payload, 1);
    CHECK(!part.CanRead(2) && !part.Bad());
    part.ReadShort();
    CHECK(part.Bad() && part.Remaining() == 1);
    BufferReader missing(nullptr, 1);
    CHECK(missing.Bad());
}

void TestCrosshairCodes()
{
    CS16Crosshair_Init();
    CHECK(!CS16Crosshair_Active());
    CHECK(CS16Crosshair_Import(" CSGO-wAD3c-ykt5L-zvZ98-vBisR-6sWPA "));
    CS16CrosshairProfile profile = CS16Crosshair_GetProfile();
    CHECK(profile.style == 4 && profile.length == 1 && profile.thickness == 1);
    CHECK(profile.color.r == 50 && profile.color.g == 250 && profile.color.b == 250);

    constexpr char cs2[] = "CSvbPubOq37zTGqtsPTP5QTrp5CB4xFXiKRLfzJsm49ZRe";
    CHECK(CS16Crosshair_Import(cs2));
    char exported[CS16CrosshairCodeCapacity];
    CHECK(CS16Crosshair_Export(exported));
    CHECK(!std::strcmp(exported, cs2));
    exported[2] = '!';
    CHECK(!CS16Crosshair_Import(exported));
    CHECK(!CS16Crosshair_Import("CSvbPubOq37zTGqtsPTP5QTrp5CB4xFXiKRLfzJsm49ZRd"));
    CHECK(CS16Crosshair_Export(exported) && !std::strcmp(exported, cs2));
    CS16Crosshair_Reset();
    CHECK(!CS16Crosshair_Active() && !CS16Crosshair_Export(exported));
}

void TestLocalization()
{
    CS16_LocalizeRegisterCommands();
    CHECK(reloadLocalization != nullptr);
    gEngfuncs.Con_Printf = PrintToConsole;
    loadClientUiFiles = false;
    CHECK(!std::strcmp(CS16_Localize("#Sample"), "English text"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"), "Crosshair"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Scoreboard_MuteVoice"), "Mute voice"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Menu_Buy"), "#CS16_Menu_Buy"));

    englishOverride = "\"lang\" { \"Tokens\" { \"CS16_Setting_Crosshair\" \"External English\" } }";
    loadClientUiFiles = true;
    reloadLocalization();
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"), "External English"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Scoreboard_MuteVoice"), "Mute voice"));
    loadClientUiFiles = false;
    reloadLocalization();
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"), "Crosshair"));

    loadClientUiFiles = true;
    englishOverride.clear();
    languageName = "russian";
    reloadLocalization();
    CHECK(!std::strcmp(CS16_Localize("#Sample"), u8"\u0422\u0435\u043a\u0441\u0442"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"),
        u8"\u041f\u0440\u0438\u0446\u0435\u043b"));
    languageName = "english";
    reloadLocalization();
    CHECK(!std::strcmp(CS16_Localize("#CS16_Scoreboard_MuteVoice"), "Mute voice"));
    uiLanguageName = "russian";
    uiLanguage.string = uiLanguageName.data();
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"),
        u8"\u041f\u0440\u0438\u0446\u0435\u043b"));
    customLocalization = u8"\"lang\" { \"Tokens\" { \"CS16_Setting_Crosshair\" \"Vis\u00e9e\" "
        "\"CS16_Custom_Only\" \"Custom text\" \"Sample\" \"Must not override the game\" } }";
    uiLanguageName = "CUSTOM";
    uiLanguage.string = uiLanguageName.data();
    const char* savedTranslation = CS16_Localize("#CS16_Setting_Crosshair");
    CHECK(!std::strcmp(savedTranslation, u8"Vis\u00e9e"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Scoreboard_MuteVoice"), "Mute voice"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Custom_Only"), "Custom text"));
    CHECK(!std::strcmp(CS16_Localize("#Sample"), "English text"));

    customLocalization = "\"lang\" { \"Tokens\" { \"CS16_Setting_Crosshair\" \"Edited\" } }";
    reloadLocalization();
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"), "Edited"));
    CHECK(!std::strcmp(CS16_Localize("#CS16_Custom_Only"), "#CS16_Custom_Only"));
    CHECK(!std::strcmp(savedTranslation, u8"Vis\u00e9e"));
    uiLanguageName = "missing";
    uiLanguage.string = uiLanguageName.data();
    CHECK(!std::strcmp(CS16_Localize("#CS16_Setting_Crosshair"), "Crosshair"));
    uiLanguageName = "auto";
    uiLanguage.string = uiLanguageName.data();

    const char* args[]{"one", "two"};
    char formatted[32];
    CHECK(CS16_LocalizeFormat(formatted, sizeof(formatted), "%%s2 %s1 100%%", args, 2) == 12);
    CHECK(!std::strcmp(formatted, "two one 100%"));
    char shortBuffer[4];
    CHECK(CS16_LocalizeFormat(shortBuffer, sizeof(shortBuffer), "abcdef", args, 2) == 3);
    CHECK(!std::strcmp(shortBuffer, "abc"));
    wchar_t wide[4];
    CHECK(CS16_VguiTextToWide("\xCF\xB8", wide, 4) == 2);
    CHECK(wide[0] == 0x041f && wide[1] == 0x0451 && !wide[2]);
    CHECK(CS16_VguiTextToWide(u8"\u00e9\u041f", wide, 4, true) == 2);
    CHECK(wide[0] == 0x00e9 && wide[1] == 0x041f && !wide[2]);
}

void TestVoiceMutePersistence()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() / ("cs16-voice-test-" + std::to_string(stamp));
    CHECK(std::filesystem::create_directory(dir));
    const std::string directory = dir.string();
    const char first[16]{1, 2};
    const char sameHash[16]{2, 1};
    CVoiceBanMgr mute;
    CHECK(mute.Init(directory.c_str()));
    mute.SetPlayerBan(first, true);
    mute.SetPlayerBan(first, true);
    CHECK(mute.GetPlayerBan(first));
    CHECK(!mute.GetPlayerBan(sameHash));
    mute.SaveState(directory.c_str());
    CHECK(mute.Init(directory.c_str()));
    CHECK(mute.GetPlayerBan(first) && !mute.GetPlayerBan(sameHash));
    mute.SetPlayerBan(sameHash, true);
    mute.SetPlayerBan(first, false);
    CHECK(!mute.GetPlayerBan(first) && mute.GetPlayerBan(sameHash));
    mute.SaveState(directory.c_str());
    CHECK(mute.Init(directory.c_str()));
    CHECK(!mute.GetPlayerBan(first) && mute.GetPlayerBan(sameHash));
    CHECK(std::filesystem::remove(dir / "voice_ban.dt"));
    CHECK(std::filesystem::remove(dir));
}
}

int main()
{
    InstallEngineStubs();
    TestMessageReader();
    TestCrosshairCodes();
    TestLocalization();
    TestVoiceMutePersistence();
    std::puts("PASS: message reader, crosshair codes, localization, voice mute persistence");
}

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>

#define NOMINMAX
#include <windows.h>

#include "hud.h"
#include "const.h"
#include "event_api.h"
#include "pm_defs.h"
#include "pm_shared.h"
#include "spatial_audio.h"

#undef clamp

namespace
{
// OpenAL 1.1 and ALC_SOFT_HRTF. Resolve the small ABI we use from the
// optional Win32 runtime so client.dll also loads without OpenAL installed.
struct AlcDevice;
struct AlcContext;
using AlId = unsigned int;
constexpr int AL_PITCH = 0x1003, AL_POSITION = 0x1004, AL_GAIN = 0x100A;
constexpr int AL_ORIENTATION = 0x100F, AL_SOURCE_RELATIVE = 0x202;
constexpr int AL_BUFFER = 0x1009, AL_SOURCE_STATE = 0x1010, AL_PLAYING = 0x1012;
constexpr int AL_FORMAT_MONO8 = 0x1100, AL_FORMAT_MONO16 = 0x1101;
constexpr int ALC_CONNECTED = 0x313, ALC_HRTF_SOFT = 0x1992, ALC_HRTF_STATUS_SOFT = 0x1993;

struct OpenAL
{
    AlcDevice* (__cdecl* alcOpenDevice)(const char*);
    char (__cdecl* alcCloseDevice)(AlcDevice*);
    AlcContext* (__cdecl* alcCreateContext)(AlcDevice*, const int*);
    void (__cdecl* alcDestroyContext)(AlcContext*);
    char (__cdecl* alcMakeContextCurrent)(AlcContext*);
    char (__cdecl* alcIsExtensionPresent)(AlcDevice*, const char*);
    void (__cdecl* alcGetIntegerv)(AlcDevice*, int, int, int*);
    int (__cdecl* alGetError)();
    void (__cdecl* alDistanceModel)(int);
    void (__cdecl* alListenerf)(int, float);
    void (__cdecl* alListenerfv)(int, const float*);
    void (__cdecl* alGenBuffers)(int, AlId*);
    void (__cdecl* alDeleteBuffers)(int, const AlId*);
    void (__cdecl* alBufferData)(AlId, int, const void*, int, int);
    void (__cdecl* alGenSources)(int, AlId*);
    void (__cdecl* alDeleteSources)(int, const AlId*);
    void (__cdecl* alSourcei)(AlId, int, int);
    void (__cdecl* alSourcef)(AlId, int, float);
    void (__cdecl* alSourcefv)(AlId, int, const float*);
    void (__cdecl* alGetSourcei)(AlId, int, int*);
    void (__cdecl* alSourcePlay)(AlId);
    void (__cdecl* alSourceStop)(AlId);

    bool Load(HMODULE module)
    {
#define LOAD_AL(name) ((name = reinterpret_cast<decltype(name)>(GetProcAddress(module, #name))) != nullptr)
        return LOAD_AL(alcOpenDevice) && LOAD_AL(alcCloseDevice) && LOAD_AL(alcCreateContext) &&
            LOAD_AL(alcDestroyContext) && LOAD_AL(alcMakeContextCurrent) &&
            LOAD_AL(alcIsExtensionPresent) && LOAD_AL(alcGetIntegerv) &&
            LOAD_AL(alGetError) && LOAD_AL(alDistanceModel) && LOAD_AL(alListenerf) &&
            LOAD_AL(alListenerfv) && LOAD_AL(alGenBuffers) && LOAD_AL(alDeleteBuffers) &&
            LOAD_AL(alBufferData) && LOAD_AL(alGenSources) && LOAD_AL(alDeleteSources) && LOAD_AL(alSourcei) &&
            LOAD_AL(alSourcef) && LOAD_AL(alSourcefv) && LOAD_AL(alGetSourcei) &&
            LOAD_AL(alSourcePlay) && LOAD_AL(alSourceStop);
#undef LOAD_AL
    }
};

struct Sound
{
    char sample[128];
    AlId buffer;
};

struct Source
{
    AlId id;
    int entity, channel;
    float origin[3];
    float volume, attenuation;
    bool relative, active;
};

struct Wave
{
    const unsigned char* data = nullptr;
    int size = 0, frequency = 0, format = 0;
};

cvar_t* g_hrtf;
OpenAL g_al{};
HMODULE g_module;
AlcDevice* g_device;
AlcContext* g_context;
std::array<Sound, 96> g_sounds{};
std::array<Source, 32> g_sources{};
char g_level[260]{};
float g_listener[3]{};
bool g_hasListener, g_requested, g_canCheckDevice;
int g_hrtfStatus;
unsigned int g_steps, g_shots, g_fallbacks;
const char* g_status = "Off";
playermove_t* g_move;
decltype(playermove_t::PM_PlaySound) g_nativeMoveSound;

unsigned int Read16(const unsigned char* bytes)
{
    return bytes[0] | (static_cast<unsigned int>(bytes[1]) << 8);
}

std::uint32_t Read32(const unsigned char* bytes)
{
    return Read16(bytes) | (static_cast<std::uint32_t>(Read16(bytes + 2)) << 16);
}

Wave ParseWave(const unsigned char* bytes, int length)
{
    if (length < 12 || std::memcmp(bytes, "RIFF", 4) || std::memcmp(bytes + 8, "WAVE", 4))
        return {};
    const auto riffSize = Read32(bytes + 4);
    if (riffSize < 4 || riffSize > static_cast<unsigned int>(length - 8))
        return {};
    const auto* end = bytes + 8 + riffSize;
    Wave wave;
    unsigned int bits = 0;
    for (auto* chunk = bytes + 12; end - chunk >= 8;)
    {
        const auto size = Read32(chunk + 4);
        const auto* data = chunk + 8;
        if (size > static_cast<unsigned int>(end - data))
            return {};
        if (!std::memcmp(chunk, "fmt ", 4))
        {
            if (size < 16 || Read16(data) != 1 || Read16(data + 2) != 1)
                return {};
            const auto frequency = Read32(data + 4);
            bits = Read16(data + 14);
            if ((bits != 8 && bits != 16) || frequency < 8000 || frequency > 96000 ||
                Read16(data + 12) != bits / 8)
                return {};
            wave.format = bits == 8 ? AL_FORMAT_MONO8 : AL_FORMAT_MONO16;
            wave.frequency = static_cast<int>(frequency);
        }
        else if (!std::memcmp(chunk, "data", 4))
        {
            wave.data = data;
            wave.size = static_cast<int>(size);
        }
        chunk = data + size;
        if ((size & 1) && chunk < end)
            ++chunk;
    }
    if (!wave.format || !wave.data || !wave.size || (bits == 16 && (wave.size & 1)))
        return {};
    return wave;
}

void ClearLevel()
{
    if (g_context && g_sources.front().id)
    {
        for (auto& source : g_sources)
        {
            g_al.alSourceStop(source.id);
            g_al.alSourcei(source.id, AL_BUFFER, 0);
            source.active = false;
        }
        for (auto& sound : g_sounds)
            if (sound.buffer)
                g_al.alDeleteBuffers(1, &sound.buffer);
    }
    g_sounds = {};
    g_hasListener = false;
}

void CloseBackend()
{
    if (g_context)
    {
        if (g_sources.front().id)
        {
            ClearLevel();
            std::array<AlId, g_sources.size()> ids{};
            for (size_t i = 0; i < ids.size(); ++i)
                ids[i] = g_sources[i].id;
            g_al.alDeleteSources(static_cast<int>(ids.size()), ids.data());
        }
        g_al.alcMakeContextCurrent(nullptr);
        g_al.alcDestroyContext(g_context);
        g_context = nullptr;
    }
    if (g_device)
    {
        g_al.alcCloseDevice(g_device);
        g_device = nullptr;
    }
    if (g_module)
    {
        FreeLibrary(g_module);
        g_module = nullptr;
    }
    g_sources = {};
    g_sounds = {};
    g_hrtfStatus = 0;
    g_canCheckDevice = false;
    g_hasListener = false;
}

const char* OpenBackend()
{
    char noSound[] = "-nosound";
    if (gEngfuncs.CheckParm(noSound, nullptr))
        return "Game audio is disabled (-nosound)";
    HMODULE client = nullptr;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&g_hrtf), &client))
        return "Could not locate client.dll";
    const auto length = GetModuleFileNameW(client, path, MAX_PATH);
    if (!length || length == MAX_PATH)
        return "Could not locate client.dll";
    auto* name = std::wcsrchr(path, L'\\');
    if (!name || wcscpy_s(name + 1, MAX_PATH - (name + 1 - path), L"cs16_openal.dll"))
        return "Could not locate cs16_openal.dll";
    g_module = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!g_module)
        return GetLastError() == ERROR_MOD_NOT_FOUND ? "Missing cs16_openal.dll" : "Could not load cs16_openal.dll";
    if (!g_al.Load(g_module))
        return "Invalid OpenAL runtime";
    g_device = g_al.alcOpenDevice(nullptr);
    if (!g_device)
        return "Could not open the audio device";
    if (!g_al.alcIsExtensionPresent(g_device, "ALC_SOFT_HRTF"))
        return "OpenAL HRTF is unavailable";
    const int attributes[]{ALC_HRTF_SOFT, 1, 0};
    g_context = g_al.alcCreateContext(g_device, attributes);
    if (!g_context || !g_al.alcMakeContextCurrent(g_context))
        return "Could not start OpenAL";
    int enabled = 0;
    g_al.alcGetIntegerv(g_device, ALC_HRTF_SOFT, 1, &enabled);
    g_al.alcGetIntegerv(g_device, ALC_HRTF_STATUS_SOFT, 1, &g_hrtfStatus);
    if (!enabled)
        return "The audio device did not enable HRTF";
    g_canCheckDevice = g_al.alcIsExtensionPresent(g_device, "ALC_EXT_disconnect") != 0;
    std::array<AlId, g_sources.size()> ids{};
    g_al.alDistanceModel(0);
    g_al.alGenSources(static_cast<int>(ids.size()), ids.data());
    if (g_al.alGetError())
        return "Could not create OpenAL sources";
    for (size_t i = 0; i < ids.size(); ++i)
        g_sources[i].id = ids[i];
    return nullptr;
}

void SyncSetting()
{
    const bool enabled = CS16HRTF_Enabled();
    if (enabled == g_requested)
        return;
    g_requested = enabled;
    if (!enabled)
    {
        CloseBackend();
        g_status = "Off";
        return;
    }
    if (const char* error = OpenBackend())
    {
        CloseBackend();
        g_status = error;
        return;
    }
    g_status = "Active";
}

AlId BufferFor(const char* sample)
{
    auto sound = std::find_if(g_sounds.begin(), g_sounds.end(), [sample](const Sound& entry)
    {
        return !entry.buffer || std::strcmp(entry.sample, sample) == 0;
    });
    if (sound == g_sounds.end())
        return 0;
    if (sound->buffer)
        return sound->buffer;
    const size_t length = std::strlen(sample);
    if (length < 4 || length >= sizeof(sound->sample) || std::strcmp(sample + length - 4, ".wav") ||
        std::strstr(sample, "..") || std::strpbrk(sample, "\\:"))
        return 0;
    char path[sizeof(sound->sample) + 6];
    std::snprintf(path, sizeof(path), "sound/%s", sample);
    int bytes = 0;
    // COM_LoadFile storage mode 5 allocates memory for COM_FreeFile.
    auto* file = gEngfuncs.COM_LoadFile(path, 5, &bytes);
    if (!file)
        return 0;
    const auto wave = bytes <= 1024 * 1024 ? ParseWave(file, bytes) : Wave{};
    AlId buffer = 0;
    if (wave.data)
    {
        g_al.alGenBuffers(1, &buffer);
        if (buffer)
            g_al.alBufferData(buffer, wave.format, wave.data, wave.size, wave.frequency);
    }
    gEngfuncs.COM_FreeFile(file);
    if (g_al.alGetError() && buffer)
    {
        g_al.alDeleteBuffers(1, &buffer);
        return 0;
    }
    std::memcpy(sound->sample, sample, length + 1);
    sound->buffer = buffer;
    return buffer;
}

void ToOpenAL(const float* goldsrc, float* openal)
{
    openal[0] = goldsrc[0];
    openal[1] = goldsrc[2];
    openal[2] = -goldsrc[1];
}

float SourceGain(const Source& source)
{
    if (source.relative)
        return source.volume;
    const float x = source.origin[0] - g_listener[0];
    const float y = source.origin[1] - g_listener[1];
    const float z = source.origin[2] - g_listener[2];
    const float distance = std::sqrt(x * x + y * y + z * z);
    return source.volume * std::clamp(1.0f - distance * source.attenuation / 1000.0f, 0.0f, 1.0f);
}

Source* FindSource(int entity, int channel)
{
    Source* freeSource = nullptr;
    for (auto& source : g_sources)
    {
        if (source.active && source.entity == entity && source.channel == channel)
            return &source;
        int state = 0;
        if (source.active)
            g_al.alGetSourcei(source.id, AL_SOURCE_STATE, &state);
        if (state != AL_PLAYING && !freeSource)
            freeSource = &source;
    }
    return freeSource;
}

bool Play(int entity, int channel, const char* sample, const float* origin,
    float volume, float attenuation, int pitch, bool relative)
{
    if (!g_context || !g_hasListener || !CS16HRTF_Enabled())
        return false;
    const auto buffer = BufferFor(sample);
    auto* source = buffer ? FindSource(entity, channel) : nullptr;
    if (!source)
        return false;

    // Preserve GoldSrc's per-entity channel replacement for rapid fire.
    const AlId id = source->id;
    g_al.alSourceStop(id);
    *source = {id, entity, channel, {}, volume, attenuation, relative, false};
    if (relative)
        std::copy_n(origin, 3, source->origin);
    else
        ToOpenAL(origin, source->origin);
    g_al.alSourcei(id, AL_BUFFER, buffer);
    g_al.alSourcei(id, AL_SOURCE_RELATIVE, relative);
    g_al.alSourcefv(id, AL_POSITION, source->origin);
    g_al.alSourcef(id, AL_GAIN, SourceGain(*source));
    g_al.alSourcef(id, AL_PITCH, pitch / 100.0f);
    g_al.alSourcePlay(id);
    source->active = g_al.alGetError() == 0;
    if (!source->active)
        g_al.alSourceStop(id);
    return source->active;
}

void PlayStep(int channel, const char* sample, float volume, float attenuation, int flags, int pitch)
{
    const bool step = flags == 0 && channel == CHAN_BODY && std::strncmp(sample, "player/pl_", 10) == 0;
    if (step && g_context)
    {
        const float feet[]{0.0f, g_move->usehull == 1 ? -30.0f : -64.0f, 0.0f};
        if (Play(g_move->player_index + 1, channel, sample, feet, volume, attenuation, pitch, true))
        {
            ++g_steps;
            return;
        }
        ++g_fallbacks;
    }
    g_nativeMoveSound(channel, sample, volume, attenuation, flags, pitch);
}

void PrintStatus()
{
    CS16HRTF_Frame();
    gEngfuncs.Con_Printf("HRTF: %s (OpenAL status %d, steps %u, shots %u, fallback %u)\n",
        CS16HRTF_Status(), g_hrtfStatus, g_steps, g_shots, g_fallbacks);
}
}

void CS16HRTF_Init()
{
    g_hrtf = gEngfuncs.pfnRegisterVariable("cl_hrtf", "0", FCVAR_ARCHIVE);
    gEngfuncs.pfnAddCommand("hrtf_status", PrintStatus);
}

void CS16HRTF_Shutdown()
{
    CloseBackend();
    g_hrtf = nullptr;
    g_requested = false;
    g_status = "Off";
    g_level[0] = '\0';
    g_steps = g_shots = g_fallbacks = 0;
}

void CS16HRTF_ResetLevel()
{
    ClearLevel();
}

void CS16HRTF_Frame()
{
    SyncSetting();
    if (!g_context)
        return;
    int connected = 1;
    if (g_canCheckDevice)
        g_al.alcGetIntegerv(g_device, ALC_CONNECTED, 1, &connected);
    if (!connected)
    {
        CloseBackend();
        g_status = "Audio device disconnected";
        return;
    }
    const char* level = gEngfuncs.pfnGetLevelName();
    if (std::strcmp(g_level, level) != 0)
    {
        ClearLevel();
        strncpy_s(g_level, level, _TRUNCATE);
    }
    g_al.alListenerf(AL_GAIN, std::clamp(gEngfuncs.pfnGetCvarFloat("volume"), 0.0f, 1.0f));
}

void CS16HRTF_Listener(const float* origin, const float* angles)
{
    if (!g_context || !*g_level)
        return;
    float forward[3], right[3], up[3], orientation[6];
    gEngfuncs.pfnAngleVectors(angles, forward, right, up);
    ToOpenAL(origin, g_listener);
    ToOpenAL(forward, orientation);
    ToOpenAL(up, orientation + 3);
    g_al.alListenerfv(AL_POSITION, g_listener);
    g_al.alListenerfv(AL_ORIENTATION, orientation);
    g_hasListener = true;

    for (auto& source : g_sources)
    {
        if (!source.active)
            continue;
        int state = 0;
        g_al.alGetSourcei(source.id, AL_SOURCE_STATE, &state);
        source.active = state == AL_PLAYING;
        if (source.active && !source.relative)
            g_al.alSourcef(source.id, AL_GAIN, SourceGain(source));
    }
}

void CS16HRTF_PlayerMove(playermove_t* move, int server)
{
    if (server || !g_context || !g_hasListener || !CS16HRTF_Enabled() || !move->PM_PlaySound)
    {
        PM_Move(move, server);
        return;
    }
    g_move = move;
    g_nativeMoveSound = move->PM_PlaySound;
    move->PM_PlaySound = PlayStep;
    PM_Move(move, server);
    move->PM_PlaySound = g_nativeMoveSound;
    g_nativeMoveSound = nullptr;
    g_move = nullptr;
}

void CS16HRTF_WeaponSound(int entity, float* origin, const char* sample, int pitch)
{
    if (g_context && CS16HRTF_Enabled())
    {
        // GoldSrc's event helper takes a zero-based player index.
        const bool local = g_iUser1 == OBS_IN_EYE ? g_iUser2 == entity :
            gEngfuncs.pEventAPI->EV_IsLocal(entity - 1) != 0;
        const float muzzle[]{0.0f, -8.0f, -24.0f};
        if (Play(entity, CHAN_WEAPON, sample, local ? muzzle : origin, VOL_NORM, ATTN_NORM, pitch, local))
        {
            ++g_shots;
            return;
        }
        ++g_fallbacks;
    }
    gEngfuncs.pEventAPI->EV_PlaySound(entity, origin, CHAN_WEAPON, sample, VOL_NORM, ATTN_NORM, 0, pitch);
}

bool CS16HRTF_Enabled()
{
    return g_hrtf && g_hrtf->value != 0.0f;
}

void CS16HRTF_SetEnabled(bool enabled)
{
    if (g_hrtf)
        gEngfuncs.Cvar_SetValue("cl_hrtf", enabled ? 1.0f : 0.0f);
    SyncSetting();
}

const char* CS16HRTF_Status()
{
    return g_status;
}

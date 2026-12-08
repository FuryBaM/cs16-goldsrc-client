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
#include "parsemsg.h"
#include "pm_defs.h"
#include "pm_shared.h"
#include "spatial_audio.h"

#undef clamp

namespace
{
// OpenAL 1.1, ALC_SOFT_HRTF and optional EFX. Resolve the ABI from the
// optional Win32 runtime so client.dll also loads without OpenAL installed.
struct AlcDevice;
struct AlcContext;
using AlId = unsigned int;
constexpr int AL_PITCH = 0x1003, AL_POSITION = 0x1004, AL_GAIN = 0x100A;
constexpr int AL_ORIENTATION = 0x100F, AL_SOURCE_RELATIVE = 0x202;
constexpr int AL_BUFFER = 0x1009, AL_SOURCE_STATE = 0x1010, AL_PLAYING = 0x1012;
constexpr int AL_FORMAT_MONO8 = 0x1100, AL_FORMAT_MONO16 = 0x1101;
constexpr int ALC_CONNECTED = 0x313, ALC_HRTF_SOFT = 0x1992, ALC_HRTF_STATUS_SOFT = 0x1993;
constexpr int AL_DIRECT_FILTER = 0x20005, AL_FILTER_TYPE = 0x8001, AL_FILTER_LOWPASS = 0x0001;
constexpr int AL_LOWPASS_GAINHF = 0x0002;
constexpr float ObstructionFadeSeconds = 0.12f;
constexpr double ObstructionTraceInterval = 0.06;

struct OpenAL
{
    AlcDevice* (__cdecl* alcOpenDevice)(const char*);
    char (__cdecl* alcCloseDevice)(AlcDevice*);
    AlcContext* (__cdecl* alcCreateContext)(AlcDevice*, const int*);
    void (__cdecl* alcDestroyContext)(AlcContext*);
    char (__cdecl* alcMakeContextCurrent)(AlcContext*);
    AlcContext* (__cdecl* alcGetCurrentContext)();
    char (__cdecl* alcIsExtensionPresent)(AlcDevice*, const char*);
    void* (__cdecl* alcGetProcAddress)(AlcDevice*, const char*);
    void (__cdecl* alcGetIntegerv)(AlcDevice*, int, int, int*);
    void* (__cdecl* alGetProcAddress)(const char*);
    int (__cdecl* alGetError)();
    void (__cdecl* alDistanceModel)(int);
    void (__cdecl* alListenerf)(int, float);
    void (__cdecl* alListenerfv)(int, const float*);
    void (__cdecl* alGenBuffers)(int, AlId*);
    void (__cdecl* alDeleteBuffers)(int, const AlId*);
    void (__cdecl* alBufferData)(AlId, int, const void*, int, int);
    void (__cdecl* alGenSources)(int, AlId*);
    void (__cdecl* alSourcei)(AlId, int, int);
    void (__cdecl* alSourcef)(AlId, int, float);
    void (__cdecl* alSourcefv)(AlId, int, const float*);
    void (__cdecl* alGetSourcei)(AlId, int, int*);
    void (__cdecl* alSourcePlay)(AlId);
    void (__cdecl* alSourceStop)(AlId);
    void (__cdecl* alGenFilters)(int, AlId*);
    void (__cdecl* alFilteri)(AlId, int, int);
    void (__cdecl* alFilterf)(AlId, int, float);
    decltype(alcMakeContextCurrent) alcSetThreadContext;
    decltype(alcGetCurrentContext) alcGetThreadContext;

    bool Load(HMODULE module)
    {
#define LOAD_AL(name) ((name = reinterpret_cast<decltype(name)>(GetProcAddress(module, #name))) != nullptr)
        return LOAD_AL(alcOpenDevice) && LOAD_AL(alcCloseDevice) && LOAD_AL(alcCreateContext) &&
            LOAD_AL(alcDestroyContext) && LOAD_AL(alcMakeContextCurrent) &&
            LOAD_AL(alcGetCurrentContext) && LOAD_AL(alcIsExtensionPresent) &&
            LOAD_AL(alcGetProcAddress) && LOAD_AL(alcGetIntegerv) &&
            LOAD_AL(alGetError) && LOAD_AL(alDistanceModel) && LOAD_AL(alListenerf) &&
            LOAD_AL(alListenerfv) && LOAD_AL(alGenBuffers) && LOAD_AL(alDeleteBuffers) &&
            LOAD_AL(alBufferData) && LOAD_AL(alGenSources) && LOAD_AL(alSourcei) &&
            LOAD_AL(alSourcef) && LOAD_AL(alSourcefv) && LOAD_AL(alGetSourcei) &&
            LOAD_AL(alSourcePlay) && LOAD_AL(alSourceStop);
#undef LOAD_AL
    }

    bool LoadFilters(AlcDevice* device)
    {
        if (!alGetProcAddress || !alcIsExtensionPresent(device, "ALC_EXT_EFX"))
            return false;
        alGenFilters = reinterpret_cast<decltype(alGenFilters)>(alGetProcAddress("alGenFilters"));
        alFilteri = reinterpret_cast<decltype(alFilteri)>(alGetProcAddress("alFilteri"));
        alFilterf = reinterpret_cast<decltype(alFilterf)>(alGetProcAddress("alFilterf"));
        return alGenFilters && alFilteri && alFilterf;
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
    double nextTrace = 0.0;
    float obstruction = 0.0f;
    float highFrequencyGain = 1.0f;
    float targetObstruction = 0.0f;
    bool networkStep = false;
};

struct Wave
{
    const unsigned char* data = nullptr;
    int size = 0, frequency = 0, format = 0;
};

struct Impact
{
    char sample[sizeof(Sound::sample)];
    float origin[3], normal[3];
    float volume, attenuation;
    int entity, channel, pitch;
};

cvar_t* g_hrtf;
OpenAL g_al{};
HMODULE g_module;
AlcDevice* g_device;
AlcContext* g_context;
// Include the stock impact samples in addition to weapons and footsteps.
std::array<Sound, 128> g_sounds{};
std::array<Source, 32> g_sources{};
std::array<Impact, 64> g_impacts{};
size_t g_pendingImpacts;
AlId g_lowPass;
char g_level[260]{};
float g_listener[3]{};
double g_listenerTime;
bool g_hasListener, g_requested, g_canCheckDevice;
int g_hrtfStatus;
unsigned int g_steps, g_shots, g_impactSounds, g_fallbacks;
unsigned int g_networkSteps, g_obstructedSteps, g_nativeNetworkSteps;
const char* g_status = "Off";
playermove_t* g_move;
decltype(playermove_t::PM_PlaySound) g_nativeMoveSound;

// Leave the engine's current OpenAL context intact between client audio calls.
class ScopedContext
{
public:
    ScopedContext()
    {
        if (!g_context)
            return;
        const bool threadLocal = g_al.alcSetThreadContext && g_al.alcGetThreadContext;
        m_set = threadLocal ? g_al.alcSetThreadContext : g_al.alcMakeContextCurrent;
        m_previous = threadLocal ? g_al.alcGetThreadContext() : g_al.alcGetCurrentContext();
        m_changed = m_previous != g_context;
        m_active = !m_changed || m_set(g_context);
    }

    ~ScopedContext()
    {
        if (m_active && m_changed)
            m_set(m_previous);
    }

    ScopedContext(const ScopedContext&) = delete;
    ScopedContext& operator=(const ScopedContext&) = delete;
    explicit operator bool() const { return m_active; }

private:
    decltype(OpenAL::alcMakeContextCurrent) m_set = nullptr;
    AlcContext* m_previous = nullptr;
    bool m_active = false;
    bool m_changed = false;
};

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

bool ClearLevel()
{
    g_hasListener = false;
    g_listenerTime = 0.0;
    g_pendingImpacts = 0;
    if (g_context)
    {
        const ScopedContext context;
        if (!context)
            return false;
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
    return true;
}

void CloseBackend()
{
    if (g_context)
    {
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
    g_al = {};
    g_sources = {};
    g_sounds = {};
    g_lowPass = 0;
    g_hrtfStatus = 0;
    g_canCheckDevice = false;
    g_hasListener = false;
    g_listenerTime = 0.0;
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
    g_al.alGetProcAddress = reinterpret_cast<decltype(g_al.alGetProcAddress)>(
        GetProcAddress(g_module, "alGetProcAddress"));
    g_device = g_al.alcOpenDevice(nullptr);
    if (!g_device)
        return "Could not open the audio device";
    if (!g_al.alcIsExtensionPresent(g_device, "ALC_SOFT_HRTF"))
        return "OpenAL HRTF is unavailable";
    const int attributes[]{ALC_HRTF_SOFT, 1, 0};
    g_context = g_al.alcCreateContext(g_device, attributes);
    if (!g_context)
        return "Could not start OpenAL";
    if (g_al.alcIsExtensionPresent(g_device, "ALC_EXT_thread_local_context"))
    {
        g_al.alcSetThreadContext = reinterpret_cast<decltype(g_al.alcSetThreadContext)>(
            g_al.alcGetProcAddress(g_device, "alcSetThreadContext"));
        g_al.alcGetThreadContext = reinterpret_cast<decltype(g_al.alcGetThreadContext)>(
            g_al.alcGetProcAddress(g_device, "alcGetThreadContext"));
    }
    const ScopedContext context;
    if (!context)
        return "Could not activate the OpenAL context";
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
    if (g_al.LoadFilters(g_device))
    {
        g_al.alGenFilters(1, &g_lowPass);
        if (g_lowPass)
            g_al.alFilteri(g_lowPass, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
        if (g_al.alGetError())
            g_lowPass = 0;
    }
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

double AudioTime()
{
    return gEngfuncs.GetAbsoluteTime ? gEngfuncs.GetAbsoluteTime() : gEngfuncs.GetClientTime();
}

float TraceSoundObstruction(const Source& source, float x, float y)
{
    auto* events = gEngfuncs.pEventAPI;
    if (!events || !events->EV_PushPMStates || !events->EV_PopPMStates ||
        !events->EV_SetTraceHull || !events->EV_PlayerTrace)
        return 0.0f;

    constexpr float edgeOffset = 8.0f;
    const float horizontalDistance = std::sqrt(x * x + y * y);
    const float sideX = horizontalDistance > 0.0f ? -y / horizontalDistance * edgeOffset : edgeOffset;
    const float sideY = horizontalDistance > 0.0f ? x / horizontalDistance * edgeOffset : 0.0f;
    const float offsets[][3]{{0.0f, 0.0f, 0.0f}, {sideX, sideY, 0.0f},
        {-sideX, -sideY, 0.0f}, {0.0f, 0.0f, edgeOffset}};
    const int rays = source.networkStep ? 4 : 1;
    int blocked = 0;
    events->EV_PushPMStates();
    events->EV_SetTraceHull(2);
    for (int ray = 0; ray < rays; ++ray)
    {
        const auto& offset = offsets[ray];
        float start[]{g_listener[0] + offset[0], g_listener[1] + offset[1], g_listener[2] + offset[2]};
        float end[]{source.origin[0] + offset[0], source.origin[1] + offset[1], source.origin[2] + offset[2]};
        pmtrace_t trace{};
        trace.fraction = 1.0f;
        events->EV_PlayerTrace(start, end, PM_WORLD_ONLY, -1, &trace);
        if ((!trace.startsolid || ray != 0) && trace.fraction < 0.999f)
            ++blocked;
    }
    events->EV_PopPMStates();
    return static_cast<float>(blocked) / rays;
}

void UpdateWorldSound(Source& source, double now, float elapsed, bool firstSample)
{
    const float x = source.origin[0] - g_listener[0];
    const float y = source.origin[1] - g_listener[1];
    const float z = source.origin[2] - g_listener[2];
    const float distance = std::sqrt(x * x + y * y + z * z);
    const float distanceGain = std::clamp(1.0f - distance * source.attenuation / 1000.0f, 0.0f, 1.0f);
    if (now >= source.nextTrace)
    {
        source.targetObstruction = distanceGain > 0.0f ? TraceSoundObstruction(source, x, y) : 0.0f;
        source.nextTrace = now + ObstructionTraceInterval;
    }

    const float target = source.targetObstruction;
    const float step = elapsed / ObstructionFadeSeconds;
    source.obstruction = firstSample ? target :
        source.obstruction + std::clamp(target - source.obstruction, -step, step);
    g_al.alSourcef(source.id, AL_GAIN, source.volume * distanceGain * (1.0f - 0.38f * source.obstruction));

    const float distant = std::clamp((distance - 144.0f) / 736.0f, 0.0f, 1.0f);
    const float highFrequencyGain = (1.0f - 0.32f * distant) * (1.0f - 0.76f * source.obstruction);
    if (g_lowPass && highFrequencyGain != source.highFrequencyGain)
    {
        // OpenAL copies the filter settings onto each source at attachment.
        g_al.alFilterf(g_lowPass, AL_LOWPASS_GAINHF, highFrequencyGain);
        g_al.alSourcei(source.id, AL_DIRECT_FILTER, highFrequencyGain < 1.0f ? g_lowPass : 0);
        source.highFrequencyGain = highFrequencyGain;
    }
}

Source* FindSource(int entity, int channel)
{
    Source* freeSource = nullptr;
    for (auto& source : g_sources)
    {
        if (channel != CHAN_AUTO && source.active && source.entity == entity && source.channel == channel)
            return &source;
        int state = 0;
        if (source.active)
            g_al.alGetSourcei(source.id, AL_SOURCE_STATE, &state);
        if (state != AL_PLAYING && !freeSource)
            freeSource = &source;
    }
    return freeSource;
}

Source* Play(int entity, int channel, const char* sample, const float* origin,
    float volume, float attenuation, int pitch, bool relative, bool networkStep = false)
{
    if (!g_context || !g_hasListener || !CS16HRTF_Enabled())
        return nullptr;
    const ScopedContext context;
    if (!context)
        return nullptr;
    const auto buffer = BufferFor(sample);
    auto* source = buffer ? FindSource(entity, channel) : nullptr;
    if (!source)
        return nullptr;

    // Preserve GoldSrc's per-entity channel replacement for rapid fire.
    const AlId id = source->id;
    const bool continuing = !relative && !networkStep && !source->relative && source->active &&
        channel != CHAN_AUTO && source->entity == entity && source->channel == channel;
    const float obstruction = continuing ? source->obstruction : 0.0f;
    g_al.alSourceStop(id);
    if (g_lowPass)
        g_al.alSourcei(id, AL_DIRECT_FILTER, 0);
    *source = {id, entity, channel, {}, volume, attenuation, relative, false};
    source->obstruction = obstruction;
    source->networkStep = networkStep;
    std::copy_n(origin, 3, source->origin);
    float position[3];
    if (relative)
        std::copy_n(origin, 3, position);
    else
        ToOpenAL(origin, position);
    g_al.alSourcei(id, AL_BUFFER, buffer);
    g_al.alSourcei(id, AL_SOURCE_RELATIVE, relative);
    g_al.alSourcefv(id, AL_POSITION, position);
    if (relative)
        g_al.alSourcef(id, AL_GAIN, volume);
    else
        UpdateWorldSound(*source, AudioTime(), 0.0f, !continuing);
    g_al.alSourcef(id, AL_PITCH, pitch / 100.0f);
    g_al.alSourcePlay(id);
    source->active = g_al.alGetError() == 0;
    if (!source->active)
        g_al.alSourceStop(id);
    return source->active ? source : nullptr;
}

void PlayPendingImpacts()
{
    for (size_t i = 0; i < g_pendingImpacts; ++i)
    {
        auto& impact = g_impacts[i];
        // Keep the emitter on the struck side, outside the collision plane.
        const float position[]{impact.origin[0] + impact.normal[0],
            impact.origin[1] + impact.normal[1], impact.origin[2] + impact.normal[2]};
        if (Play(impact.entity, CHAN_AUTO, impact.sample, position, impact.volume, impact.attenuation,
            impact.pitch, false))
        {
            ++g_impactSounds;
        }
        else
        {
            ++g_fallbacks;
            gEngfuncs.pEventAPI->EV_PlaySound(impact.entity, impact.origin, impact.channel, impact.sample,
                impact.volume, impact.attenuation, 0, impact.pitch);
        }
    }
    g_pendingImpacts = 0;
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

int MsgNetworkStep(const char* name, int size, void* data)
{
    // C16Step v1: entity, volume, attenuation * 64, pitch, three GoldSrc
    // coordinates, then a NUL-terminated stock player/pl_ sound path.
    constexpr char prefix[] = "player/pl_";
    constexpr char suffix[] = ".wav";
    constexpr size_t prefixSize = sizeof(prefix) - 1;
    constexpr size_t suffixSize = sizeof(suffix) - 1;
    BufferReader message(name, data, size);
    const int entity = message.ReadByte();
    const float volume = message.ReadByte() / 255.0f;
    const float attenuation = message.ReadByte() / 64.0f;
    const int pitch = message.ReadByte();
    float origin[]{message.ReadCoord(), message.ReadCoord(), message.ReadCoord()};
    const auto* sample = message.ReadString();
    const size_t length = std::strlen(sample);
    if (message.Bad() || message.Remaining() || length <= prefixSize + suffixSize ||
        length >= sizeof(Sound::sample) ||
        entity < 1 || entity > gEngfuncs.GetMaxClients() || volume == 0.0f || pitch == 0)
        return 0;

    const auto* extension = sample + length - suffixSize;
    if (std::memcmp(sample, prefix, prefixSize) ||
        std::memcmp(extension, suffix, suffixSize) ||
        !std::all_of(sample + prefixSize, extension, [](char ch) {
            return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_';
        }))
        return 0;

    const auto* local = gEngfuncs.GetLocalPlayer();
    if (local && local->index == entity)
        return 1;

    if (const auto* source = Play(entity, CHAN_BODY, sample, origin, volume, attenuation, pitch, false, true))
    {
        ++g_networkSteps;
        if (source->obstruction > 0.0f)
            ++g_obstructedSteps;
    }
    else
    {
        ++g_nativeNetworkSteps;
        gEngfuncs.pEventAPI->EV_PlaySound(entity, origin, CHAN_BODY, sample, volume, attenuation, 0, pitch);
    }
    return 1;
}

void PrintStatus()
{
    CS16HRTF_Frame();
    gEngfuncs.Con_Printf("HRTF: %s (OpenAL status %d, steps %u, shots %u, impacts %u, fallback %u)\n",
        CS16HRTF_Status(), g_hrtfStatus, g_steps, g_shots, g_impactSounds, g_fallbacks);
    gEngfuncs.Con_Printf("HRTF server steps: %u OpenAL, %u obstructed, %u native\n",
        g_networkSteps, g_obstructedSteps, g_nativeNetworkSteps);
}
}

void CS16HRTF_Init()
{
    g_hrtf = gEngfuncs.pfnRegisterVariable("cl_hrtf", "0", FCVAR_ARCHIVE);
    gEngfuncs.pfnRegisterVariable("cl_cs16_step_protocol", "1", FCVAR_CLIENTDLL);
    gEngfuncs.pfnHookUserMsg("C16Step", MsgNetworkStep);
    gEngfuncs.pfnAddCommand("hrtf_status", PrintStatus);
    gEngfuncs.pfnAddCommand("hrtf_retry", CS16HRTF_Retry);
}

void CS16HRTF_Shutdown()
{
    CloseBackend();
    g_hrtf = nullptr;
    g_requested = false;
    g_status = "Off";
    g_level[0] = '\0';
    g_pendingImpacts = 0;
    g_steps = g_shots = g_impactSounds = g_fallbacks = 0;
    g_networkSteps = g_obstructedSteps = g_nativeNetworkSteps = 0;
}

void CS16HRTF_ResetLevel()
{
    if (!ClearLevel())
    {
        CloseBackend();
        g_status = "Could not activate the OpenAL context";
    }
}

namespace
{
void UpdateBackendFrame()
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
        CS16HRTF_ResetLevel();
        if (!g_context)
            return;
        strncpy_s(g_level, level, _TRUNCATE);
    }
    const ScopedContext context;
    if (!context)
    {
        CloseBackend();
        g_status = "Could not activate the OpenAL context";
        return;
    }
    g_al.alListenerf(AL_GAIN, std::clamp(gEngfuncs.pfnGetCvarFloat("volume"), 0.0f, 1.0f));
}
}

void CS16HRTF_Frame()
{
    UpdateBackendFrame();
    PlayPendingImpacts();
}

void CS16HRTF_Listener(const float* origin, const float* angles)
{
    if (!g_context || !*g_level)
        return;
    const ScopedContext context;
    if (!context)
    {
        g_hasListener = false;
        return;
    }
    float forward[3], right[3], up[3], orientation[6], position[3];
    gEngfuncs.pfnAngleVectors(angles, forward, right, up);
    std::copy_n(origin, 3, g_listener);
    ToOpenAL(origin, position);
    ToOpenAL(forward, orientation);
    ToOpenAL(up, orientation + 3);
    g_al.alListenerfv(AL_POSITION, position);
    g_al.alListenerfv(AL_ORIENTATION, orientation);
    const double now = AudioTime();
    const float elapsed = g_hasListener ?
        static_cast<float>(std::clamp(now - g_listenerTime, 0.0, 0.12)) : 0.0f;
    g_listenerTime = now;
    g_hasListener = true;

    for (auto& source : g_sources)
    {
        if (!source.active)
            continue;
        int state = 0;
        g_al.alGetSourcei(source.id, AL_SOURCE_STATE, &state);
        source.active = state == AL_PLAYING;
        if (source.active && !source.relative)
            UpdateWorldSound(source, now, elapsed, false);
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

void CS16HRTF_ImpactSound(int entity, int channel, const pmtrace_s& trace,
    const char* sample, float volume, float attenuation, int pitch)
{
    if (g_context && g_hasListener && CS16HRTF_Enabled())
    {
        // The bullet trace already owns GoldSrc's prediction state. Wait until
        // HUD_Frame before tracing sound occlusion so we can safely push it.
        const size_t length = std::strlen(sample);
        if (g_pendingImpacts < g_impacts.size() && length < sizeof(Impact::sample))
        {
            auto& impact = g_impacts[g_pendingImpacts++];
            impact = {{},
                {trace.endpos[0], trace.endpos[1], trace.endpos[2]},
                {trace.plane.normal[0], trace.plane.normal[1], trace.plane.normal[2]},
                volume, attenuation, entity, channel, pitch};
            std::memcpy(impact.sample, sample, length + 1);
            return;
        }
        ++g_fallbacks;
    }

    float origin[]{trace.endpos[0], trace.endpos[1], trace.endpos[2]};
    gEngfuncs.pEventAPI->EV_PlaySound(entity, origin, channel, sample, volume, attenuation, 0, pitch);
}

bool CS16HRTF_StudioStep(const float* origin, const char* sample)
{
    if (std::strncmp(sample, "player/pl_", 10) != 0 || !g_context || !CS16HRTF_Enabled())
        return false;
    if (!Play(0, CHAN_AUTO, sample, origin, VOL_NORM, ATTN_NORM, PITCH_NORM, false))
    {
        ++g_fallbacks;
        return false;
    }
    ++g_steps;
    return true;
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

bool CS16HRTF_CanRetry()
{
    return g_requested && CS16HRTF_Enabled() && !g_context;
}

void CS16HRTF_Retry()
{
    if (!CS16HRTF_CanRetry())
        return;
    g_requested = false;
    SyncSetting();
}

const char* CS16HRTF_Status()
{
    return g_status;
}

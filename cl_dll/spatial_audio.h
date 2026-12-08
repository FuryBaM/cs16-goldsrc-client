#pragma once

struct playermove_s;
struct pmtrace_s;

void CS16HRTF_Init();
void CS16HRTF_Shutdown();
void CS16HRTF_ResetLevel();
void CS16HRTF_Frame();
void CS16HRTF_Listener(const float* origin, const float* angles);
void CS16HRTF_PlayerMove(playermove_s* move, int server);
void CS16HRTF_WeaponSound(int entity, float* origin, const char* sample, int pitch);
void CS16HRTF_ImpactSound(int entity, int channel, const pmtrace_s& trace,
    const char* sample, float volume, float attenuation, int pitch);
bool CS16HRTF_StudioStep(const float* origin, const char* sample);

bool CS16HRTF_Enabled();
void CS16HRTF_SetEnabled(bool enabled);
bool CS16HRTF_CanRetry();
void CS16HRTF_Retry();
const char* CS16HRTF_Status();

#include <cmath>
#include <cstring>

#include "hud.h"
#include "cl_util.h"
#include "cl_entity.h"
#include "com_model.h"
#include "studio.h"
#include "r_studioint.h"
#include "demo_api.h"
#include "Exports.h"
#include "activity.h"
#include "weapon_inspect.h"

extern engine_studio_api_t IEngineStudio;
bool CL_IsDead();

namespace
{
constexpr double ReloadBlendSeconds = 0.14;

struct InspectAnimation
{
    const model_t* model = nullptr;
    const studiohdr_t* header = nullptr;
    int sequence = 0;
    int lastFrame = 0;
    float fps = 0.0f;
    double started = 0.0;
    double blendStarted = -1.0;
    bool poseDrawn = false;
};

InspectAnimation g_inspect;

const mstudioseqdesc_t* Sequences(const studiohdr_t* header)
{
    if (!header)
        return nullptr;
    // GoldSrc can keep the embedded textures in a separate cache allocation.
    const int length = header->textureindex > 0 ? min(header->textureindex, header->length) : header->length;
    if (header->numseq <= 0 || header->seqindex < static_cast<int>(sizeof(studiohdr_t)) ||
        header->seqindex > length ||
        header->numseq > (length - header->seqindex) / static_cast<int>(sizeof(mstudioseqdesc_t)))
        return nullptr;
    return reinterpret_cast<const mstudioseqdesc_t*>(
        reinterpret_cast<const unsigned char*>(header) + header->seqindex);
}

bool IsIdle(const mstudioseqdesc_t* sequences, int count, int sequence)
{
    if (!sequences || sequence < 0 || sequence >= count)
        return false;
    const auto& current = sequences[sequence];
    // CS keeps the primary idle at slot zero even when a replacement model
    // gives the sequence a different name.
    return sequence == 0 || current.activity == ACT_IDLE || !_strnicmp(current.label, "idle", 4);
}

int FindInspect(const mstudioseqdesc_t* sequences, int count)
{
    // Prefer an explicitly named full sequence over numbered variants.
    const char* const names[] = {"inspect", "inspect_weapon", "weapon_inspect",
        "lookatweapon", "look_at_weapon", "lookat"};
    int numbered = -1;
    for (int i = 0; i < count; ++i)
    {
        const auto& sequence = sequences[i];
        if (sequence.numframes <= 1 || !std::isfinite(sequence.fps) || sequence.fps <= 0)
            continue;
        char label[sizeof(sequence.label) + 1]{};
        memcpy(label, sequence.label, sizeof(sequence.label));
        for (const char* name : names)
            if (!_stricmp(label, name))
                return i;
        if (numbered < 0 && !_strnicmp(label, "inspect", 7))
        {
            const char* suffix = label + 7;
            if (*suffix == '_')
                ++suffix;
            if (*suffix && suffix[strspn(suffix, "0123456789")] == '\0')
                numbered = i;
        }
    }
    return numbered;
}

bool CanInspect()
{
    return !g_iUser1 && !gHUD.m_iIntermission && !CL_IsDead() && !CL_IsThirdPerson() &&
        (!gEngfuncs.pDemoAPI || !gEngfuncs.pDemoAPI->IsPlayingback());
}

void InspectCommand()
{
    if (g_inspect.model || !CanInspect() || !IEngineStudio.Mod_Extradata)
        return;
    const cl_entity_t* view = gEngfuncs.GetViewModel();
    if (!view || !view->model || view->model->type != mod_studio)
        return;
    const auto* header = static_cast<const studiohdr_t*>(IEngineStudio.Mod_Extradata(view->model));
    const auto* sequences = Sequences(header);
    if (!sequences || !IsIdle(sequences, header->numseq, view->curstate.sequence))
        return;
    const int index = FindInspect(sequences, header->numseq);
    if (index < 0)
        return;
    const auto& sequence = sequences[index];
    g_inspect = {view->model, header, index, sequence.numframes - 1, sequence.fps,
        gEngfuncs.GetClientTime()};
}
}

void CS16WeaponInspect_Register()
{
    gEngfuncs.pfnAddCommand("inspect", InspectCommand);
}

void CS16WeaponInspect_Cancel()
{
    g_inspect = {};
}

void CS16WeaponInspect_InterruptForReload()
{
    if (!g_inspect.model)
        return;
    if (!g_inspect.poseDrawn)
        CS16WeaponInspect_Cancel();
    else if (g_inspect.blendStarted < 0.0)
        g_inspect.blendStarted = gEngfuncs.GetClientTime();
}

bool CS16WeaponInspect_Pose(const cl_entity_t* entity, const void* studioHeader,
    double time, CS16WeaponInspectPose& pose)
{
    if (!g_inspect.model || entity != gEngfuncs.GetViewModel())
        return false;
    if (entity->model != g_inspect.model || studioHeader != g_inspect.header || !CanInspect() ||
        time < g_inspect.started)
    {
        CS16WeaponInspect_Cancel();
        return false;
    }

    if (g_inspect.blendStarted >= 0.0)
    {
        const double progress = (time - g_inspect.blendStarted) / ReloadBlendSeconds;
        if (progress >= 1.0)
        {
            CS16WeaponInspect_Cancel();
            return false;
        }
        const float t = static_cast<float>(max(0.0, progress));
        pose.blend = 1.0f - t * t * (3.0f - 2.0f * t);
        return true;
    }

    const double currentFrame = (time - g_inspect.started) * g_inspect.fps;
    if (currentFrame >= g_inspect.lastFrame ||
        !IsIdle(Sequences(g_inspect.header), g_inspect.header->numseq, entity->curstate.sequence))
    {
        CS16WeaponInspect_Cancel();
        return false;
    }
    pose.sequence = g_inspect.sequence;
    pose.frame = static_cast<float>(currentFrame);
    g_inspect.poseDrawn = true;
    return true;
}

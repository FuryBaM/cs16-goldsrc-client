#include <amxmodx>
#include <fakemeta>
#include <reapi>

new const StepProtocolCvar[] = "cl_cs16_step_protocol";
new bool:g_supportsSteps[MAX_PLAYERS + 1];
new g_stepMessage;

public plugin_init()
{
    register_plugin("CS16 Client HRTF Steps", "1.0", "CS16 GoldSrc Client");
    if (!is_rehlds())
        set_fail_state("CS16 HRTF Steps requires ReHLDS");

    g_stepMessage = engfunc(EngFunc_RegUserMsg, "C16Step", -1);
    if (!g_stepMessage)
        set_fail_state("Could not register the C16Step user message");

    RegisterHookChain(RH_SV_StartSound, "OnStartSound");
}

public client_putinserver(id)
{
    g_supportsSteps[id] = false;
    if (!is_user_bot(id) && !is_user_hltv(id))
        query_client_cvar(id, StepProtocolCvar, "OnStepProtocol");
}

public client_disconnected(id)
{
    g_supportsSteps[id] = false;
}

public OnStepProtocol(id, const cvar[], const value[])
{
    if (is_user_connected(id) && equal(cvar, StepProtocolCvar))
        g_supportsSteps[id] = bool:equal(value, "1");
}

public OnStartSound(recipients, emitter, channel, const sample[], volume, Float:attenuation, flags, pitch)
{
    // Movement sounds exclude the emitting player, who predicts their own steps.
    if (recipients != 1 || emitter < 1 || emitter > MaxClients || channel != CHAN_BODY ||
        flags != 0 || volume <= 0 || pitch <= 0 || !equal(sample, "player/pl_", 10) ||
        get_entvar(emitter, var_groupinfo) != 0)
        return HC_CONTINUE;

    new Float:origin[3], Float:mins[3], Float:maxs[3];
    get_entvar(emitter, var_origin, origin);
    get_entvar(emitter, var_mins, mins);
    get_entvar(emitter, var_maxs, maxs);
    for (new axis = 0; axis < 3; ++axis)
        origin[axis] += (mins[axis] + maxs[axis]) * 0.5;

    new replacements;
    for (new listener = 1; listener <= MaxClients; ++listener)
    {
        if (listener != emitter && g_supportsSteps[listener] && is_user_alive(listener) &&
            CheckVisibilityInOrigin(listener, origin, VisibilityInPAS))
            replacements |= 1 << (listener - 1);
    }
    if (!replacements)
        return HC_CONTINUE;

    // Send exactly one message per listener. The native send also checks PAS.
    for (new listener = 1; listener <= MaxClients; ++listener)
    {
        if (listener == emitter || !is_user_connected(listener) || is_user_bot(listener))
            continue;

        if (replacements & (1 << (listener - 1)))
        {
            // AMX Mod X's message helpers only accept message IDs it knows
            // about. C16Step was registered directly with the engine.
            engfunc(EngFunc_MessageBegin, MSG_ONE_UNRELIABLE, g_stepMessage, origin, listener);
            write_byte(emitter);
            write_byte(clamp(volume, 0, 255));
            write_byte(clamp(floatround(attenuation * 64.0, floatround_floor), 0, 255));
            write_byte(clamp(pitch, 0, 255));
            for (new axis = 0; axis < 3; ++axis)
                write_coord_f(origin[axis]);
            write_string(sample);
            message_end();
        }
        else
        {
            rh_emit_sound2(emitter, listener, channel, sample, float(volume) / 255.0,
                attenuation, flags, pitch);
        }
    }
    return HC_SUPERCEDE;
}

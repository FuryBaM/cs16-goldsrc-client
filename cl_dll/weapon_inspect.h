#pragma once

struct cl_entity_s;

struct CS16WeaponInspectPose
{
    int sequence = -1;
    float frame = 0.0f;
    float blend = 0.0f;
};

void CS16WeaponInspect_Register();
void CS16WeaponInspect_Cancel();
void CS16WeaponInspect_InterruptForReload();
bool CS16WeaponInspect_Pose(const cl_entity_s* entity, const void* studioHeader,
    double time, CS16WeaponInspectPose& pose);

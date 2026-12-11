#pragma once

struct cl_entity_s;

struct CS16WeaponInspectPose
{
    int sequence = -1;
    float frame = 0.0f;
    float blend = 0.0f;
    bool captureBlendFrom = false;
    bool trackViewPose = false;
    bool resetPoseCache = false;
    bool skipNativeBlend = false;
};

struct CS16WeaponInspectWeaponState
{
    int weaponId = 0;
    int weaponState = 0;
    bool holdingShield = false;
    bool inReload = false;
    bool inSpecialReload = false;
    bool pinPulled = false;
    bool shieldDrawn = false;
    bool zoomed = false;
    bool hasSecondaryAnim = false;
    float nextPrimaryAttack = 0.0f;
    double updatedTime = -1.0;
};

void CS16WeaponInspect_Register();
void CS16WeaponInspect_Cancel();
bool CS16WeaponInspect_OnKey(bool down, int key, const char* binding);
void CS16WeaponInspect_ClearKeyStates();
void CS16WeaponInspect_OnReloadPressed();
void CS16WeaponInspect_OnButtons(int pressedButtons);
void CS16WeaponInspect_UpdateWeaponState(const CS16WeaponInspectWeaponState& state);
bool CS16WeaponInspect_Pose(const cl_entity_s* entity, const void* studioHeader,
    double time, CS16WeaponInspectPose& pose);
bool CS16WeaponInspect_SuppressNativeEvents(const cl_entity_s* entity, const void* studioHeader);

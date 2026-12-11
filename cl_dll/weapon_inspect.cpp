#include <algorithm>
#include <bitset>
#include <cctype>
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
#include "keydefs.h"
#include "wpn_shared.h"
#include "weapon_inspect.h"

extern engine_studio_api_t IEngineStudio;
bool CL_IsDead();

namespace
{
constexpr double InspectBlendInSeconds = 0.16;
constexpr double InspectCancelBlendSeconds = 0.16;
constexpr double InspectEndBlendSeconds = 0.14;
constexpr double KnifeAttackBlendSeconds = 0.07;
constexpr double AttackCancelBlendSeconds = 0.10;
constexpr double NormalSequenceBlendSeconds = 0.14;
constexpr double ShootSettleSeconds = 0.18;
constexpr double MaxRenderGapSeconds = 0.20;
constexpr double WeaponStateMaxAgeSeconds = 0.25;
constexpr int MaxInspectCandidates = 16;

// Mirrors WeaponIdType / WeaponState from dlls/weapontype.h without pulling in
// server-side weapon headers.
enum WeaponId
{
    kWeaponNone = 0,
    kWeaponP228 = 1,
    kWeaponScout = 3,
    kWeaponHEGrenade = 4,
    kWeaponXM1014 = 5,
    kWeaponC4 = 6,
    kWeaponMAC10 = 7,
    kWeaponAUG = 8,
    kWeaponSmokeGrenade = 9,
    kWeaponElite = 10,
    kWeaponFiveSeven = 11,
    kWeaponUMP45 = 12,
    kWeaponSG550 = 13,
    kWeaponGalil = 14,
    kWeaponFamas = 15,
    kWeaponUSP = 16,
    kWeaponGlock18 = 17,
    kWeaponAWP = 18,
    kWeaponMP5N = 19,
    kWeaponM249 = 20,
    kWeaponM3 = 21,
    kWeaponM4A1 = 22,
    kWeaponTMP = 23,
    kWeaponG3SG1 = 24,
    kWeaponFlashbang = 25,
    kWeaponDeagle = 26,
    kWeaponSG552 = 27,
    kWeaponAK47 = 28,
    kWeaponKnife = 29,
    kWeaponP90 = 30
};

enum WeaponStateBits
{
    kWpnStateUspSilenced = 1 << 0,
    kWpnStateM4A1Silenced = 1 << 2
};

enum ShieldgunSeq
{
    kShieldIdle = 0,
    kShieldShoot1 = 1,
    kShieldShoot2 = 2,
    kShieldShootEmpty = 3,
    kShieldReload = 4,
    kShieldDraw = 5,
    kShieldDrawnIdle = 6,
    kShieldUp = 7,
    kShieldDown = 8
};

enum ShieldGrenSeq
{
    kShieldGrenIdle = 4,
    kShieldGrenUp = 5,
    kShieldGrenDown = 6
};

enum class SeqKind
{
    Idle,
    Draw,
    Reload,
    FirearmShoot,
    KnifeAttack,
    Silencer,
    Blocking,
    Other
};

struct InspectState
{
    bool active = false;
    const model_t* model = nullptr;
    const studiohdr_t* header = nullptr;
    int sequence = -1;
    int lastFrame = 0;
    float fps = 0.0f;
    double started = 0.0;
    bool pendingStart = false;
    float lastEventFrame = -1.0f;
};

struct ViewAnimation
{
    int sequence = -1;
    float animtime = 0.0f;
    float frame = 0.0f;
    float framerate = 1.0f;
};

struct ViewTrackState
{
    const model_t* model = nullptr;
    const studiohdr_t* header = nullptr;
    int numBones = 0;
    ViewAnimation animation;
    double lastRenderTime = -1.0;
};

struct BlendState
{
    bool active = false;
    bool pendingCapture = false;
    double started = -1.0;
    double duration = 0.0;
};

struct InspectCandidateList
{
    int standard[MaxInspectCandidates]{};
    int standardCount = 0;
    int unsil[MaxInspectCandidates]{};
    int unsilCount = 0;
};

InspectState g_inspect;
ViewTrackState g_view;
BlendState g_blend;
CS16WeaponInspectWeaponState g_weapon;
std::bitset<K_PAUSE + 1> g_inspectKeysDown;
cvar_t* g_viewmodelBlendCvar = nullptr;

float BlendWeight(double elapsed, double duration)
{
    if (duration <= 0.0 || elapsed >= duration)
        return 0.0f;
    if (elapsed <= 0.0)
        return 1.0f;
    const float rem = static_cast<float>(1.0 - elapsed / duration);
    return rem * rem * rem;
}

int HeaderDataLength(const studiohdr_t* header)
{
    if (!header || header->length <= 0)
        return 0;
    // GoldSrc can keep the embedded textures in a separate cache allocation.
    return (header->textureindex > 0 && header->textureindex < header->length)
        ? header->textureindex
        : header->length;
}

const mstudioseqdesc_t* Sequences(const studiohdr_t* header)
{
    const int length = HeaderDataLength(header);
    if (length <= 0 || header->numseq <= 0 ||
        header->seqindex < static_cast<int>(sizeof(studiohdr_t)) ||
        header->seqindex > length ||
        header->numseq > (length - header->seqindex) / static_cast<int>(sizeof(mstudioseqdesc_t)))
        return nullptr;
    return reinterpret_cast<const mstudioseqdesc_t*>(
        reinterpret_cast<const unsigned char*>(header) + header->seqindex);
}

const mstudioevent_t* SequenceEvents(const studiohdr_t* header, const mstudioseqdesc_t& seq)
{
    const int length = HeaderDataLength(header);
    if (length <= 0 || seq.numevents <= 0 ||
        seq.eventindex < static_cast<int>(sizeof(studiohdr_t)) ||
        seq.eventindex > length ||
        seq.numevents > (length - seq.eventindex) / static_cast<int>(sizeof(mstudioevent_t)))
        return nullptr;
    return reinterpret_cast<const mstudioevent_t*>(
        reinterpret_cast<const unsigned char*>(header) + seq.eventindex);
}

void ExtractLabel(const mstudioseqdesc_t& seq, char (&out)[33])
{
    memcpy(out, seq.label, sizeof(seq.label));
    out[sizeof(seq.label)] = '\0';
}

bool ContainsI(const char* haystack, const char* needle)
{
    if (!haystack || !needle || !*needle)
        return false;
    const size_t needleLen = std::strlen(needle);
    for (const char* p = haystack; *p; ++p)
    {
        size_t i = 0;
        while (i < needleLen && p[i] &&
            std::tolower(static_cast<unsigned char>(p[i])) ==
                std::tolower(static_cast<unsigned char>(needle[i])))
            ++i;
        if (i == needleLen)
            return true;
    }
    return false;
}

bool StartsWithI(const char* str, const char* prefix)
{
    return str && prefix && !_strnicmp(str, prefix, std::strlen(prefix));
}

bool HasFreshWeaponState(double now)
{
    return g_weapon.weaponId != kWeaponNone && g_weapon.updatedTime >= 0.0 &&
        now >= g_weapon.updatedTime - 0.05 &&
        (now - g_weapon.updatedTime) <= WeaponStateMaxAgeSeconds;
}

bool ClassifyRifle(int sequence, int idleSeq, int reloadSeq, int drawSeq,
    int shootFirst, int shootLast, SeqKind& out)
{
    if (sequence == idleSeq)
        out = SeqKind::Idle;
    else if (sequence == reloadSeq)
        out = SeqKind::Reload;
    else if (sequence == drawSeq)
        out = SeqKind::Draw;
    else if (sequence >= shootFirst && sequence <= shootLast)
        out = SeqKind::FirearmShoot;
    else
        return false;
    return true;
}

bool ClassifySniper(int sequence, int idleSeq, int shootFirst, int shootLast,
    int reloadSeq, int drawSeq, SeqKind& out)
{
    if (sequence == idleSeq)
        out = SeqKind::Idle;
    else if (sequence >= shootFirst && sequence <= shootLast)
        out = SeqKind::FirearmShoot;
    else if (sequence == reloadSeq)
        out = SeqKind::Reload;
    else if (sequence == drawSeq)
        out = SeqKind::Draw;
    else
        return false;
    return true;
}

bool ClassifyShieldPistol(int sequence, SeqKind& out)
{
    if (sequence == kShieldIdle)
        out = SeqKind::Idle;
    else if (sequence >= kShieldShoot1 && sequence <= kShieldShootEmpty)
        out = SeqKind::FirearmShoot;
    else if (sequence == kShieldReload)
        out = SeqKind::Reload;
    else if (sequence == kShieldDraw)
        out = SeqKind::Draw;
    else if (sequence >= kShieldDrawnIdle && sequence <= kShieldDown)
        out = SeqKind::Blocking;
    else
        return false;
    return true;
}

bool ClassifyGrenade(int sequence, bool holdingShield, bool shieldDrawn, SeqKind& out)
{
    if (sequence == HEGRENADE_IDLE)
        out = SeqKind::Idle;
    else if (sequence == HEGRENADE_PULLPIN || sequence == HEGRENADE_THROW)
        out = SeqKind::Blocking;
    else if (sequence == HEGRENADE_DRAW)
        out = SeqKind::Draw;
    else if (holdingShield && sequence == kShieldGrenIdle)
        out = shieldDrawn ? SeqKind::Blocking : SeqKind::Idle;
    else if (holdingShield && (sequence == kShieldGrenUp || sequence == kShieldGrenDown))
        out = SeqKind::Blocking;
    else
        return false;
    return true;
}

bool ClassifyByWeaponId(int weaponId, bool holdingShield, bool shieldDrawn,
    int sequence, SeqKind& out)
{
    switch (weaponId)
    {
    case kWeaponAK47:
        return ClassifyRifle(sequence, AK47_IDLE1, AK47_RELOAD, AK47_DRAW, AK47_SHOOT1, AK47_SHOOT3, out);
    case kWeaponAUG:
        return ClassifyRifle(sequence, AUG_IDLE1, AUG_RELOAD, AUG_DRAW, AUG_SHOOT1, AUG_SHOOT3, out);
    case kWeaponFamas:
        return ClassifyRifle(sequence, FAMAS_IDLE1, FAMAS_RELOAD, FAMAS_DRAW, FAMAS_SHOOT1, FAMAS_SHOOT3, out);
    case kWeaponGalil:
        return ClassifyRifle(sequence, GALIL_IDLE1, GALIL_RELOAD, GALIL_DRAW, GALIL_SHOOT1, GALIL_SHOOT3, out);
    case kWeaponMAC10:
        return ClassifyRifle(sequence, MAC10_IDLE1, MAC10_RELOAD, MAC10_DRAW, MAC10_SHOOT1, MAC10_SHOOT3, out);
    case kWeaponMP5N:
        return ClassifyRifle(sequence, MP5N_IDLE1, MP5N_RELOAD, MP5N_DRAW, MP5N_SHOOT1, MP5N_SHOOT3, out);
    case kWeaponP90:
        return ClassifyRifle(sequence, P90_IDLE1, P90_RELOAD, P90_DRAW, P90_SHOOT1, P90_SHOOT3, out);
    case kWeaponSG552:
        return ClassifyRifle(sequence, SG552_IDLE1, SG552_RELOAD, SG552_DRAW, SG552_SHOOT1, SG552_SHOOT3, out);
    case kWeaponTMP:
        return ClassifyRifle(sequence, TMP_IDLE1, TMP_RELOAD, TMP_DRAW, TMP_SHOOT1, TMP_SHOOT3, out);
    case kWeaponUMP45:
        return ClassifyRifle(sequence, UMP45_IDLE1, UMP45_RELOAD, UMP45_DRAW, UMP45_SHOOT1, UMP45_SHOOT3, out);
    case kWeaponAWP:
        return ClassifySniper(sequence, AWP_IDLE, AWP_SHOOT, AWP_SHOOT3, AWP_RELOAD, AWP_DRAW, out);
    case kWeaponScout:
        return ClassifySniper(sequence, SCOUT_IDLE, SCOUT_SHOOT, SCOUT_SHOOT2, SCOUT_RELOAD, SCOUT_DRAW, out);
    case kWeaponG3SG1:
        return ClassifySniper(sequence, G3SG1_IDLE, G3SG1_SHOOT, G3SG1_SHOOT2, G3SG1_RELOAD, G3SG1_DRAW, out);
    case kWeaponSG550:
        return ClassifySniper(sequence, SG550_IDLE, SG550_SHOOT, SG550_SHOOT2, SG550_RELOAD, SG550_DRAW, out);
    case kWeaponM249:
        return ClassifySniper(sequence, M249_IDLE1, M249_SHOOT1, M249_SHOOT2, M249_RELOAD, M249_DRAW, out);
    case kWeaponDeagle:
        return holdingShield
            ? ClassifyShieldPistol(sequence, out)
            : ClassifySniper(sequence, DEAGLE_IDLE1, DEAGLE_SHOOT1, DEAGLE_SHOOT_EMPTY, DEAGLE_RELOAD, DEAGLE_DRAW, out);
    case kWeaponFiveSeven:
        return holdingShield
            ? ClassifyShieldPistol(sequence, out)
            : ClassifySniper(sequence, FIVESEVEN_IDLE, FIVESEVEN_SHOOT1, FIVESEVEN_SHOOT_EMPTY, FIVESEVEN_RELOAD, FIVESEVEN_DRAW, out);
    case kWeaponP228:
        return holdingShield
            ? ClassifyShieldPistol(sequence, out)
            : ClassifySniper(sequence, P228_IDLE, P228_SHOOT1, P228_SHOOT_EMPTY, P228_RELOAD, P228_DRAW, out);
    case kWeaponElite:
        if (sequence == ELITE_IDLE || sequence == ELITE_IDLE_LEFTEMPTY)
            out = SeqKind::Idle;
        else if (sequence >= ELITE_SHOOTLEFT1 && sequence <= ELITE_SHOOTRIGHTLAST)
            out = SeqKind::FirearmShoot;
        else if (sequence == ELITE_RELOAD)
            out = SeqKind::Reload;
        else if (sequence == ELITE_DRAW)
            out = SeqKind::Draw;
        else
            return false;
        return true;
    case kWeaponGlock18:
        if (holdingShield)
            return ClassifyShieldPistol(sequence, out);
        if (sequence >= GLOCK18_IDLE1 && sequence <= GLOCK18_IDLE3)
            out = SeqKind::Idle;
        else if (sequence >= GLOCK18_SHOOT && sequence <= GLOCK18_SHOOT_EMPTY)
            out = SeqKind::FirearmShoot;
        else if (sequence == GLOCK18_RELOAD || sequence == GLOCK18_RELOAD2)
            out = SeqKind::Reload;
        else if (sequence == GLOCK18_DRAW || sequence == GLOCK18_DRAW2)
            out = SeqKind::Draw;
        else if (sequence == GLOCK18_HOLSTER)
            out = SeqKind::Blocking;
        else if (sequence == GLOCK18_ADD_SILENCER)
            out = SeqKind::Silencer;
        else
            return false;
        return true;
    case kWeaponUSP:
        if (holdingShield)
            return ClassifyShieldPistol(sequence, out);
        if (sequence == USP_IDLE || sequence == USP_UNSIL_IDLE)
            out = SeqKind::Idle;
        else if ((sequence >= USP_SHOOT1 && sequence <= USP_SHOOT_EMPTY) ||
            (sequence >= USP_UNSIL_SHOOT1 && sequence <= USP_UNSIL_SHOOT_EMPTY))
            out = SeqKind::FirearmShoot;
        else if (sequence == USP_RELOAD || sequence == USP_UNSIL_RELOAD)
            out = SeqKind::Reload;
        else if (sequence == USP_DRAW || sequence == USP_UNSIL_DRAW)
            out = SeqKind::Draw;
        else if (sequence == USP_ATTACH_SILENCER || sequence == USP_DETACH_SILENCER)
            out = SeqKind::Silencer;
        else
            return false;
        return true;
    case kWeaponM4A1:
        if (sequence == M4A1_IDLE || sequence == M4A1_UNSIL_IDLE)
            out = SeqKind::Idle;
        else if ((sequence >= M4A1_SHOOT1 && sequence <= M4A1_SHOOT3) ||
            (sequence >= M4A1_UNSIL_SHOOT1 && sequence <= M4A1_UNSIL_SHOOT3))
            out = SeqKind::FirearmShoot;
        else if (sequence == M4A1_RELOAD || sequence == M4A1_UNSIL_RELOAD)
            out = SeqKind::Reload;
        else if (sequence == M4A1_DRAW || sequence == M4A1_UNSIL_DRAW)
            out = SeqKind::Draw;
        else if (sequence == M4A1_ATTACH_SILENCER || sequence == M4A1_DETACH_SILENCER)
            out = SeqKind::Silencer;
        else
            return false;
        return true;
    case kWeaponM3:
        if (sequence == M3_IDLE)
            out = SeqKind::Idle;
        else if (sequence == M3_FIRE1 || sequence == M3_FIRE2)
            out = SeqKind::FirearmShoot;
        else if (sequence == M3_RELOAD || sequence == M3_PUMP || sequence == M3_START_RELOAD)
            out = SeqKind::Reload;
        else if (sequence == M3_DRAW)
            out = SeqKind::Draw;
        else if (sequence == M3_HOLSTER)
            out = SeqKind::Blocking;
        else
            return false;
        return true;
    case kWeaponXM1014:
        if (sequence == XM1014_IDLE)
            out = SeqKind::Idle;
        else if (sequence == XM1014_FIRE1 || sequence == XM1014_FIRE2)
            out = SeqKind::FirearmShoot;
        else if (sequence == XM1014_RELOAD || sequence == XM1014_PUMP || sequence == XM1014_START_RELOAD)
            out = SeqKind::Reload;
        else if (sequence == XM1014_DRAW)
            out = SeqKind::Draw;
        else
            return false;
        return true;
    case kWeaponKnife:
        if (holdingShield)
        {
            if (sequence == KNIFE_SHIELD_IDLE)
                out = SeqKind::Idle;
            else if (sequence == KNIFE_SHIELD_SLASH || sequence == KNIFE_SHIELD_ATTACKHIT)
                out = SeqKind::KnifeAttack;
            else if (sequence == KNIFE_SHIELD_DRAW)
                out = SeqKind::Draw;
            else if (sequence >= KNIFE_SHIELD_UPIDLE && sequence <= KNIFE_SHIELD_DOWN)
                out = SeqKind::Blocking;
            else
                return false;
            return true;
        }
        if (sequence == KNIFE_IDLE)
            out = SeqKind::Idle;
        else if (sequence == KNIFE_DRAW)
            out = SeqKind::Draw;
        else if (sequence >= KNIFE_ATTACK1HIT && sequence <= KNIFE_MIDATTACK2HIT)
            out = SeqKind::KnifeAttack;
        else
            return false;
        return true;
    case kWeaponC4:
        if (sequence == C4_IDLE1)
            out = SeqKind::Idle;
        else if (sequence == C4_DRAW)
            out = SeqKind::Draw;
        else if (sequence == C4_DROP || sequence == C4_ARM)
            out = SeqKind::Blocking;
        else
            return false;
        return true;
    case kWeaponHEGrenade:
    case kWeaponFlashbang:
    case kWeaponSmokeGrenade:
        return ClassifyGrenade(sequence, holdingShield, shieldDrawn, out);
    default:
        return false;
    }
}

SeqKind ClassifyByMetadata(const mstudioseqdesc_t* sequences, int count, int sequence, bool isKnife)
{
    if (!sequences || sequence < 0 || sequence >= count)
        return SeqKind::Other;

    const auto& seq = sequences[sequence];
    char label[33]{};
    ExtractLabel(seq, label);

    if (seq.activity == ACT_DISARM || ContainsI(label, "holster") ||
        ContainsI(label, "pullpin") || ContainsI(label, "pinpull") ||
        ContainsI(label, "throw") || ContainsI(label, "plant") ||
        ContainsI(label, "drop") || ContainsI(label, "shield_up") ||
        ContainsI(label, "shield_down") || ContainsI(label, "upidle") ||
        ContainsI(label, "idle_up") || StartsWithI(label, "arm") ||
        ContainsI(label, "_arm"))
        return SeqKind::Blocking;

    if (ContainsI(label, "silencer") || ContainsI(label, "add_sil") ||
        ContainsI(label, "detach_sil") || ContainsI(label, "attach_sil"))
        return SeqKind::Silencer;

    if (seq.activity == ACT_RELOAD || ContainsI(label, "reload") ||
        ContainsI(label, "insert") || ContainsI(label, "pump"))
        return SeqKind::Reload;

    if (seq.activity == ACT_ARM || ContainsI(label, "draw") || ContainsI(label, "deploy"))
        return SeqKind::Draw;

    if (seq.activity == ACT_MELEE_ATTACK1 || seq.activity == ACT_MELEE_ATTACK2 ||
        ContainsI(label, "stab") || ContainsI(label, "slash") ||
        ContainsI(label, "midslash") || ContainsI(label, "swing") ||
        ContainsI(label, "midattack") || (isKnife && ContainsI(label, "attack")))
        return SeqKind::KnifeAttack;

    if (seq.activity == ACT_RANGE_ATTACK1 || ContainsI(label, "shoot") ||
        ContainsI(label, "fire"))
        return SeqKind::FirearmShoot;

    if (sequence == 0 || seq.activity == ACT_IDLE ||
        (!ContainsI(label, "inspect") && (StartsWithI(label, "idle") || ContainsI(label, "_idle"))))
        return SeqKind::Idle;

    return SeqKind::Other;
}

SeqKind ClassifySequence(const mstudioseqdesc_t* sequences, int count, int sequence, double now)
{
    if (!sequences || sequence < 0 || sequence >= count)
        return SeqKind::Other;

    const bool fresh = HasFreshWeaponState(now);
    if (fresh)
    {
        SeqKind kind = SeqKind::Other;
        if (ClassifyByWeaponId(g_weapon.weaponId, g_weapon.holdingShield,
                g_weapon.shieldDrawn, sequence, kind))
            return kind;
    }

    const bool isKnife = !fresh || g_weapon.weaponId == kWeaponKnife;
    return ClassifyByMetadata(sequences, count, sequence, isKnife);
}

bool IsCurrentKnife(double now)
{
    return HasFreshWeaponState(now) && g_weapon.weaponId == kWeaponKnife;
}

double EstimateSeqFrame(const mstudioseqdesc_t& seq, const ViewAnimation& animation, double time)
{
    if (seq.numframes <= 1)
        return 0.0;
    const double dfdt = time < animation.animtime
        ? 0.0
        : (time - animation.animtime) * animation.framerate * seq.fps;
    double f = (animation.frame * (seq.numframes - 1)) / 256.0 + dfdt;
    if (seq.flags & STUDIO_LOOPING)
    {
        const double span = seq.numframes - 1;
        f -= static_cast<int>(f / span) * span;
        if (f < 0.0)
            f += span;
        return f;
    }
    const double maxFrame = seq.numframes - 1.001;
    if (f >= maxFrame)
        f = maxFrame;
    if (f < 0.0)
        f = 0.0;
    return f;
}

bool IsSequenceFinished(const mstudioseqdesc_t* sequences, int count,
    const ViewAnimation& animation, double time)
{
    if (animation.sequence < 0 || animation.sequence >= count)
        return true;
    const auto& seq = sequences[animation.sequence];
    if (seq.flags & STUDIO_LOOPING)
        return false;
    if (seq.numframes <= 1)
        return true;
    return EstimateSeqFrame(seq, animation, time) >= (seq.numframes - 1.05);
}

bool IsFragmentLabel(const char* label)
{
    return ContainsI(label, "start") || ContainsI(label, "end") ||
        ContainsI(label, "loop") || ContainsI(label, "hold") ||
        ContainsI(label, "cancel") || ContainsI(label, "empty");
}

void AppendCandidate(int* items, int& count, int index)
{
    if (count >= MaxInspectCandidates)
        return;
    for (int i = 0; i < count; ++i)
    {
        if (items[i] == index)
            return;
    }
    items[count++] = index;
}

bool IsInspectVariantLabel(const char* label)
{
    return ContainsI(label, "inspect") || ContainsI(label, "lookat") ||
        ContainsI(label, "look_at");
}

bool IsInspectSequence(const mstudioseqdesc_t* sequences, int count, int index)
{
    if (index < 0 || index >= count)
        return false;
    char label[33]{};
    ExtractLabel(sequences[index], label);
    return IsInspectVariantLabel(label);
}

InspectCandidateList FindInspectCandidates(const mstudioseqdesc_t* sequences, int count)
{
    InspectCandidateList list;
    if (!sequences || count <= 0)
        return list;

    const char* const canonicalNames[] = {
        "inspect", "inspect_weapon", "weapon_inspect",
        "lookatweapon", "look_at_weapon", "lookat"
    };

    // Canonical exact matches first so default inspect starts with the primary sequence.
    for (const char* name : canonicalNames)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& seq = sequences[i];
            if (seq.numframes <= 1 || !std::isfinite(seq.fps) || seq.fps <= 0.0f)
                continue;
            char label[33]{};
            ExtractLabel(seq, label);
            if (!_stricmp(label, name))
                AppendCandidate(list.standard, list.standardCount, i);
        }
    }

    for (int i = 0; i < count; ++i)
    {
        const auto& seq = sequences[i];
        if (seq.numframes <= 1 || !std::isfinite(seq.fps) || seq.fps <= 0.0f)
            continue;
        char label[33]{};
        ExtractLabel(seq, label);
        if (!IsInspectVariantLabel(label) || IsFragmentLabel(label))
            continue;

        if (ContainsI(label, "unsil"))
            AppendCandidate(list.unsil, list.unsilCount, i);
        else
            AppendCandidate(list.standard, list.standardCount, i);
    }

    return list;
}

bool IsWeaponUnsilenced(const mstudioseqdesc_t* sequences, int count,
    int curSequence, double now)
{
    if (HasFreshWeaponState(now))
    {
        if (g_weapon.weaponId == kWeaponM4A1)
            return (g_weapon.weaponState & kWpnStateM4A1Silenced) == 0;
        if (g_weapon.weaponId == kWeaponUSP && !g_weapon.holdingShield)
            return (g_weapon.weaponState & kWpnStateUspSilenced) == 0;
        return false;
    }
    if (!sequences || curSequence < 0 || curSequence >= count)
        return false;
    char label[33]{};
    ExtractLabel(sequences[curSequence], label);
    return ContainsI(label, "unsil");
}

ViewAnimation GameplayAnimation(const cl_entity_t* view, const studiohdr_t* header,
    const mstudioseqdesc_t* sequences, double now)
{
    const auto& state = view->curstate;
    if (!IsInspectSequence(sequences, header->numseq, state.sequence))
        return {state.sequence, state.animtime, state.frame, state.framerate};

    // Keep an interrupted gameplay animation moving on its original timeline.
    if (g_view.model == view->model && g_view.header == header &&
        g_view.lastRenderTime >= 0.0 && now >= g_view.lastRenderTime &&
        now - g_view.lastRenderTime <= MaxRenderGapSeconds &&
        g_view.animation.sequence >= 0 && g_view.animation.sequence < header->numseq)
        return g_view.animation;

    const bool unsilenced = IsWeaponUnsilenced(sequences, header->numseq, -1, now);
    int idle = -1;
    for (int i = 0; i < header->numseq; ++i)
    {
        if (IsInspectSequence(sequences, header->numseq, i) ||
            ClassifySequence(sequences, header->numseq, i, now) != SeqKind::Idle)
            continue;
        if (idle < 0)
            idle = i;
        char label[33]{};
        ExtractLabel(sequences[i], label);
        if (ContainsI(label, "unsil") == unsilenced)
            return {i, static_cast<float>(now)};
    }
    // Malformed custom models can have no idle. Use a neutral frame.
    return {idle < 0 ? 0 : idle, static_cast<float>(now), 0.0f, 0.0f};
}

int SelectInspectSequence(const mstudioseqdesc_t* sequences, int count,
    int curSequence, double now)
{
    const InspectCandidateList candidates = FindInspectCandidates(sequences, count);
    const bool unsil = IsWeaponUnsilenced(sequences, count, curSequence, now);
    if (unsil && candidates.unsilCount > 0)
        return candidates.unsil[0];
    return candidates.standardCount > 0 ? candidates.standard[0] : -1;
}

void StartBlend(double duration)
{
    g_blend.active = true;
    g_blend.pendingCapture = true;
    g_blend.started = -1.0;
    g_blend.duration = duration;
}

bool CanInspect()
{
    return !g_iUser1 && !gHUD.m_iIntermission && !CL_IsDead() && !CL_IsThirdPerson() &&
        (!gEngfuncs.pDemoAPI || !gEngfuncs.pDemoAPI->IsPlayingback());
}

bool CanStartInspectNow(const mstudioseqdesc_t* sequences, int count,
    const ViewAnimation& animation, double now)
{
    if (HasFreshWeaponState(now) && (g_weapon.zoomed || g_weapon.shieldDrawn ||
        g_weapon.pinPulled || g_weapon.inReload || g_weapon.inSpecialReload))
        return false;

    switch (ClassifySequence(sequences, count, animation.sequence, now))
    {
    case SeqKind::Idle:
    case SeqKind::Draw:
        return true;
    case SeqKind::FirearmShoot:
    case SeqKind::KnifeAttack:
        return now - animation.animtime >= ShootSettleSeconds ||
            IsSequenceFinished(sequences, count, animation, now);
    default:
        return IsSequenceFinished(sequences, count, animation, now);
    }
}


void PlayInspectEvents(const studiohdr_t* header, const mstudioseqdesc_t& seq,
    double currentFrame)
{
    const mstudioevent_t* events = SequenceEvents(header, seq);
    if (!events)
    {
        g_inspect.lastEventFrame = static_cast<float>(currentFrame);
        return;
    }

    for (int i = 0; i < seq.numevents; ++i)
    {
        const auto& ev = events[i];
        if (ev.event != 5004)
            continue;
        if (ev.frame >= 0 && ev.frame > g_inspect.lastEventFrame &&
            ev.frame <= currentFrame)
        {
            char sound[sizeof(ev.options) + 1]{};
            memcpy(sound, ev.options, sizeof(ev.options));
            if (sound[0] != '\0' && gEngfuncs.pfnPlaySoundByName)
                gEngfuncs.pfnPlaySoundByName(sound, 1.0f);
        }
    }
    g_inspect.lastEventFrame = static_cast<float>(currentFrame);
}

void TryStartInspect()
{
    if (!CanInspect() || !IEngineStudio.Mod_Extradata)
        return;

    const cl_entity_t* view = gEngfuncs.GetViewModel();
    if (!view || !view->model || view->model->type != mod_studio)
        return;

    const auto* header = static_cast<const studiohdr_t*>(IEngineStudio.Mod_Extradata(view->model));
    const auto* sequences = Sequences(header);
    if (!sequences)
        return;

    if (g_inspect.active)
    {
        if (g_inspect.model == view->model && g_inspect.header == header)
            return;
        g_inspect = {};
    }

    const double now = gEngfuncs.GetClientTime();
    const ViewAnimation animation = GameplayAnimation(view, header, sequences, now);
    if (!CanStartInspectNow(sequences, header->numseq, animation, now))
        return;

    const int index = SelectInspectSequence(sequences, header->numseq, animation.sequence, now);
    if (index < 0)
        return;

    g_inspect = {};
    g_inspect.active = true;
    g_inspect.model = view->model;
    g_inspect.header = header;
    g_inspect.sequence = index;
    g_inspect.lastFrame = sequences[index].numframes - 1;
    g_inspect.fps = sequences[index].fps;
    g_inspect.pendingStart = true;
    StartBlend(InspectBlendInSeconds);
}


void IgnoreInspectCommand()
{
}
} // namespace

void CS16WeaponInspect_Register()
{
    // The command buffer has no source information. Only the key callback
    // is allowed to start an inspect.
    gEngfuncs.pfnAddCommand("inspect", IgnoreInspectCommand);
    gEngfuncs.pfnAddCommand("+lookatweapon", IgnoreInspectCommand);
    gEngfuncs.pfnAddCommand("-lookatweapon", IgnoreInspectCommand);
    g_viewmodelBlendCvar = gEngfuncs.pfnRegisterVariable("cl_viewmodel_blend", "1", FCVAR_ARCHIVE);
}

bool CS16WeaponInspect_OnKey(bool down, int key, const char* binding)
{
    if (key < 0 || key > K_PAUSE)
        return false;
    if (!down)
    {
        g_inspectKeysDown.reset(key);
        return false;
    }
    if (!binding || (_stricmp(binding, "inspect") && _stricmp(binding, "+lookatweapon")))
        return false;
    if (!g_inspectKeysDown[key])
    {
        g_inspectKeysDown.set(key);
        TryStartInspect();
    }
    return true;
}

void CS16WeaponInspect_ClearKeyStates()
{
    g_inspectKeysDown.reset();
}

void CS16WeaponInspect_Cancel()
{
    g_inspect = {};
    g_blend = {};
    g_view = {};
}

void CS16WeaponInspect_OnReloadPressed()
{
    if (g_inspect.active)
    {
        g_inspect.active = false;
        StartBlend(InspectCancelBlendSeconds);
    }
}

void CS16WeaponInspect_OnButtons(int pressedButtons)
{
    if (!g_inspect.active)
        return;

    const double now = gEngfuncs.GetClientTime();
    const bool knife = IsCurrentKnife(now);
    if (pressedButtons & IN_ATTACK)
    {
        g_inspect.active = false;
        StartBlend(knife ? KnifeAttackBlendSeconds : AttackCancelBlendSeconds);
    }
    else if ((pressedButtons & IN_ATTACK2) &&
        (!HasFreshWeaponState(now) || g_weapon.hasSecondaryAnim))
    {
        g_inspect.active = false;
        StartBlend(knife ? KnifeAttackBlendSeconds : InspectCancelBlendSeconds);
    }
}

void CS16WeaponInspect_UpdateWeaponState(const CS16WeaponInspectWeaponState& state)
{
    g_weapon = state;
}

bool CS16WeaponInspect_Pose(const cl_entity_t* entity, const void* studioHeader,
    double time, CS16WeaponInspectPose& pose)
{
    pose = {};
    if (!entity || entity != gEngfuncs.GetViewModel())
        return false;

    const auto* header = static_cast<const studiohdr_t*>(studioHeader);
    const auto* sequences = Sequences(header);
    if (!CanInspect() || !entity->model || !sequences)
    {
        CS16WeaponInspect_Cancel();
        pose.resetPoseCache = true;
        return false;
    }

    pose.trackViewPose = true;

    const ViewAnimation animation = GameplayAnimation(entity, header, sequences, time);
    const int curSeq = animation.sequence;
    const float curAnimTime = animation.animtime;
    if (IsInspectSequence(sequences, header->numseq, entity->curstate.sequence))
    {
        pose.sequence = curSeq;
        pose.frame = static_cast<float>(EstimateSeqFrame(sequences[curSeq], animation, time));
    }
    pose.skipNativeBlend = IsInspectSequence(sequences, header->numseq, entity->latched.prevsequence);
    const bool modelChanged = g_view.model != entity->model || g_view.header != header ||
        g_view.numBones != header->numbones;
    const bool timeDiscontinuity = g_view.lastRenderTime >= 0.0 &&
        (time < g_view.lastRenderTime - 0.01 || time - g_view.lastRenderTime > MaxRenderGapSeconds);

    if (modelChanged || timeDiscontinuity)
    {
        if (timeDiscontinuity || g_inspect.model != entity->model || g_inspect.header != header)
            g_inspect = {};
        g_blend = {};
        g_view.model = entity->model;
        g_view.header = header;
        g_view.numBones = header->numbones;
        g_view.animation = animation;
        g_view.lastRenderTime = time;
        pose.resetPoseCache = true;

        if (timeDiscontinuity || !g_inspect.active)
            return true;
    }
    else
    {
        const bool seqChanged = curSeq != g_view.animation.sequence ||
            std::fabs(curAnimTime - g_view.animation.animtime) > 0.0005f;
        const int oldSeq = g_view.animation.sequence;
        g_view.animation = animation;

        if (seqChanged)
        {
            const bool loopingIdleRestart = curSeq == oldSeq && curSeq >= 0 &&
                curSeq < header->numseq && (sequences[curSeq].flags & STUDIO_LOOPING) &&
                ClassifyByMetadata(sequences, header->numseq, curSeq, false) == SeqKind::Idle;
            const SeqKind kind = loopingIdleRestart ? SeqKind::Idle
                : ClassifySequence(sequences, header->numseq, curSeq, time);
            if (g_inspect.active)
            {
                if (kind == SeqKind::FirearmShoot)
                {
                    g_inspect.active = false;
                    g_blend = {};
                }
                else if (kind != SeqKind::Idle)
                {
                    g_inspect.active = false;
                    StartBlend(kind == SeqKind::KnifeAttack
                        ? KnifeAttackBlendSeconds
                        : InspectCancelBlendSeconds);
                }
            }
            else
            {
                if (kind == SeqKind::FirearmShoot)
                {
                    g_blend = {};
                }
                else if (loopingIdleRestart)
                {
                    // Smooth the pose change while the engine restarts its own sequence.
                    if (!g_blend.pendingCapture && g_viewmodelBlendCvar && g_viewmodelBlendCvar->value != 0.0f)
                        StartBlend(NormalSequenceBlendSeconds);
                }
                else if (!(curSeq == oldSeq && kind == SeqKind::Idle) &&
                    !g_blend.pendingCapture)
                {
                    if (g_blend.active)
                        StartBlend(InspectCancelBlendSeconds);
                    else if (g_viewmodelBlendCvar && g_viewmodelBlendCvar->value != 0.0f)
                        StartBlend(NormalSequenceBlendSeconds);
                }
            }
        }
    }

    if (g_inspect.active && HasFreshWeaponState(time))
    {
        if (g_weapon.zoomed)
        {
            g_inspect.active = false;
            g_blend = {};
        }
        else if (g_weapon.shieldDrawn || g_weapon.pinPulled ||
            g_weapon.inReload || g_weapon.inSpecialReload)
        {
            g_inspect.active = false;
            StartBlend(InspectCancelBlendSeconds);
        }
    }

    if (g_inspect.active)
    {
        if (g_inspect.pendingStart)
        {
            g_inspect.started = time;
            g_inspect.pendingStart = false;
            g_inspect.lastEventFrame = -1.0f;
        }

        const double currentFrame = time > g_inspect.started
            ? (time - g_inspect.started) * g_inspect.fps
            : 0.0;
        if (currentFrame >= g_inspect.lastFrame)
        {
            g_inspect.active = false;
            StartBlend(InspectEndBlendSeconds);
        }
        else
        {
            PlayInspectEvents(header, sequences[g_inspect.sequence], currentFrame);
            pose.sequence = g_inspect.sequence;
            pose.frame = static_cast<float>(currentFrame);
        }
    }

    if (g_blend.active)
    {
        if (g_blend.pendingCapture)
        {
            g_blend.pendingCapture = false;
            g_blend.started = time;
            pose.captureBlendFrom = true;
            pose.blend = 1.0f;
        }
        else
        {
            const float w = BlendWeight(time - g_blend.started, g_blend.duration);
            if (w <= 0.0005f)
            {
                g_blend.active = false;
                pose.blend = 0.0f;
            }
            else
            {
                pose.blend = w;
            }
        }
    }

    g_view.lastRenderTime = time;
    return true;
}

bool CS16WeaponInspect_SuppressNativeEvents(const cl_entity_s* entity, const void* studioHeader)
{
    if (!CanInspect())
        return false;
    const auto* header = static_cast<const studiohdr_t*>(studioHeader);
    const auto* sequences = Sequences(header);
    return sequences && IsInspectSequence(sequences, header->numseq, entity->curstate.sequence);
}

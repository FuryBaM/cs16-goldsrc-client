#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "hud.h"
#include "cl_util.h"
#include "com_model.h"
#include "studio.h"
#include "studio_util.h"
#include "menu_preview.h"

namespace
{
constexpr int Size = CS16_MENU_PREVIEW_SIZE;
constexpr char CvarName[] = "cs_vgui_3d_preview";

struct StudioFile
{
    std::vector<unsigned char> bytes;

    bool Load(const char* path, studiohdr_t& header)
    {
        int length = 0;
        char filename[128];
        snprintf(filename, sizeof(filename), "%s", path);
        unsigned char* data = gEngfuncs.COM_LoadFile(filename, 5, &length);
        if (!data)
            return false;
        if (length >= static_cast<int>(sizeof(header)))
            memcpy(&header, data, sizeof(header));
        const bool valid = length >= static_cast<int>(sizeof(header)) && !memcmp(data, "IDST", 4) &&
            header.version == 10 && header.length >= static_cast<int>(sizeof(header)) &&
            header.length <= length && header.length <= 16 * 1024 * 1024;
        if (valid)
            bytes.assign(data, data + header.length);
        gEngfuncs.COM_FreeFile(data);
        return valid;
    }

    bool Contains(int offset, size_t length) const
    {
        return offset >= 0 && static_cast<size_t>(offset) <= bytes.size() &&
            length <= bytes.size() - offset;
    }

    template<typename T>
    bool Read(int offset, T& value) const
    {
        if (!Contains(offset, sizeof(T)))
            return false;
        memcpy(&value, bytes.data() + offset, sizeof(T));
        return true;
    }
};

struct Vertex { float local[3]; unsigned char bone; };
struct Corner { int vertex, s, t; };
struct Triangle { Corner corners[3]; int texture; };
struct Point { float x, y, z; };
struct WeaponOrientation { int heading = 0; float roll = 0.0f; };

struct PreviewModel
{
    StudioFile model, separateTextures;
    std::vector<mstudiobone_t> bones;
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;
    std::vector<mstudiotexture_t> textures;
    std::vector<Point> points;
    mstudioseqdesc_t idle{};
    Point center{};
    float radiusX = 1.0f, radiusY = 1.0f;
    float yaw = 0.0f, tilt = 0.0f;
    float weaponSine = 0.0f, weaponCosine = 1.0f, weaponRoll = 0.0f;

    bool Load(const char* path, bool player, const WeaponOrientation& weapon);
    void Pose(double time);
    Point ViewPoint(const Point& point, float sine, float cosine) const;
    void Render(double time, float aspect);
};

PreviewModel g_model;
char g_path[128];
bool g_valid;
double g_started, g_lastDraw = -1.0;
float g_aspect;
unsigned g_revision;
unsigned char g_pixels[Size * Size * 4];
float g_depth[Size * Size];

bool ModelPath(const char* command, const char* playerClass, char (&path)[128], bool& player,
    WeaponOrientation& weapon)
{
    char alias[32]{};
    if (!command || sscanf(command, "%31s", alias) != 1)
        return false;
    player = !strcmp(alias, "jointeam") || !strcmp(alias, "joinclass");
    if (player)
    {
        if (!strcmp(alias, "jointeam"))
        {
            int team = 0;
            sscanf(command, "%*s %d", &team);
            playerClass = team == 1 ? "terror" : team == 2 ? "urban" : team == 3 ? "vip" : nullptr;
        }
        const char* classes[] = { "terror", "leet", "arctic", "guerilla", "militia",
            "urban", "gsg9", "sas", "gign", "spetsnaz", "vip" };
        if (playerClass)
            for (const char* name : classes)
                if (!_stricmp(playerClass, name))
                {
                    snprintf(path, sizeof(path), "models/player/%s/%s.mdl", name, name);
                    return true;
                }
        return false;
    }
    // Stock weapon pickups lie flat with different barrel headings. Align each
    // barrel before rolling the model upright for the menu.
    const struct { const char* alias; const char* model; WeaponOrientation weapon; } items[] = {
        {"glock", "glock18", {-110, 1}}, {"elites", "elite", {180, 1}},
        {"fiveseven", "fiveseven", {-45, 1}}, {"mp5", "mp5", {11, -1}},
        {"vest", "kevlar"}, {"vesthelm", "assault"},
        {"defuser", "thighpack"}, {"flash", "flashbang"},
        {"hegren", "hegrenade"}, {"sgren", "smokegrenade"},
        {"usp", "usp", {-65, 1}}, {"p228", "p228", {-64, 1}},
        {"deagle", "deagle", {-110, 1}}, {"m3", "m3", {-128, 1}},
        {"xm1014", "xm1014", {-4, -1}}, {"mac10", "mac10", {180, 1}},
        {"tmp", "tmp", {-133, 1}}, {"ump45", "ump45", {-71, 1}},
        {"p90", "p90", {-127, 1}}, {"galil", "galil", {14, 1}},
        {"ak47", "ak47", {-109, 1}}, {"scout", "scout", {-71, 1}},
        {"sg552", "sg552", {-133, 1}}, {"awp", "awp", {-111, 1}},
        {"g3sg1", "g3sg1", {-114, 1}}, {"famas", "famas", {-31, 1}},
        {"m4a1", "m4a1", {-57, 1}}, {"aug", "aug", {-119, 1}},
        {"sg550", "sg550", {-116, 1}}, {"m249", "m249", {-106, 1}}, {"shield", "shield"}
    };
    for (const auto& item : items)
        if (!strcmp(alias, item.alias))
        {
            snprintf(path, sizeof(path), "models/w_%s.mdl", item.model);
            weapon = item.weapon;
            return true;
        }
    return false;
}

bool PreviewModel::Load(const char* path, bool player, const WeaponOrientation& weapon)
{
    studiohdr_t header{}, skinHeader{};
    if (!model.Load(path, header) || header.numbones <= 0 || header.numbones > MAXSTUDIOBONES ||
        header.numbodyparts <= 0 || header.numbodyparts > MAXSTUDIOBODYPARTS ||
        !model.Contains(header.boneindex, header.numbones * sizeof(mstudiobone_t)) ||
        !model.Contains(header.bodypartindex, header.numbodyparts * sizeof(mstudiobodyparts_t)))
        return false;

    const StudioFile* skin = &model;
    skinHeader = header;
    if (!header.numtextures)
    {
        char filename[128];
        snprintf(filename, sizeof(filename), "%.*sT.mdl", static_cast<int>(strlen(path)) - 4, path);
        if (!separateTextures.Load(filename, skinHeader))
            return false;
        skin = &separateTextures;
    }
    if (skinHeader.numtextures <= 0 || skinHeader.numtextures > MAXSTUDIOSKINS ||
        skinHeader.numskinref <= 0 || skinHeader.numskinref > MAXSTUDIOSKINS ||
        !skin->Contains(skinHeader.textureindex, skinHeader.numtextures * sizeof(mstudiotexture_t)) ||
        !skin->Contains(skinHeader.skinindex, skinHeader.numskinref * sizeof(short)))
        return false;

    textures.resize(skinHeader.numtextures);
    for (int i = 0; i < skinHeader.numtextures; ++i)
    {
        auto& texture = textures[i];
        skin->Read(skinHeader.textureindex + i * sizeof(texture), texture);
        if (texture.width <= 0 || texture.height <= 0 || texture.width > 2048 ||
            texture.height > 2048 ||
            !skin->Contains(texture.index, texture.width * texture.height + 768))
            return false;
    }

    bones.resize(header.numbones);
    for (int i = 0; i < header.numbones; ++i)
    {
        auto& bone = bones[i];
        model.Read(header.boneindex + i * sizeof(bone), bone);
        if (bone.parent < -1 || bone.parent >= i)
            return false;
        for (int axis = 0; axis < 6; ++axis)
            if (!std::isfinite(bone.value[axis]) || fabs(bone.value[axis]) > 10000 ||
                !std::isfinite(bone.scale[axis]) || fabs(bone.scale[axis]) > 10)
                return false;
    }

    for (int part = 0; part < header.numbodyparts; ++part)
    {
        mstudiobodyparts_t body{};
        mstudiomodel_t meshModel{};
        model.Read(header.bodypartindex + part * sizeof(body), body);
        if (body.nummodels <= 0 || !model.Read(body.modelindex, meshModel) ||
            meshModel.numverts < 0 || meshModel.numverts > MAXSTUDIOVERTS ||
            meshModel.nummesh < 0 || meshModel.nummesh > MAXSTUDIOMESHES ||
            !model.Contains(meshModel.vertindex, meshModel.numverts * sizeof(vec3_t)) ||
            !model.Contains(meshModel.vertinfoindex, meshModel.numverts) ||
            !model.Contains(meshModel.meshindex, meshModel.nummesh * sizeof(mstudiomesh_t)))
            return false;
        const int firstVertex = static_cast<int>(vertices.size());
        for (int i = 0; i < meshModel.numverts; ++i)
        {
            Vertex vertex{};
            model.Read(meshModel.vertindex + i * sizeof(vec3_t), vertex.local);
            vertex.bone = model.bytes[meshModel.vertinfoindex + i];
            if (vertex.bone >= bones.size())
                return false;
            for (float coordinate : vertex.local)
                if (!std::isfinite(coordinate) || fabs(coordinate) > 10000)
                    return false;
            vertices.push_back(vertex);
        }
        for (int m = 0; m < meshModel.nummesh; ++m)
        {
            mstudiomesh_t mesh{};
            short texture = 0;
            model.Read(meshModel.meshindex + m * sizeof(mesh), mesh);
            if (mesh.skinref < 0 || mesh.skinref >= skinHeader.numskinref ||
                !skin->Read(skinHeader.skinindex + mesh.skinref * sizeof(short), texture) ||
                texture < 0 || static_cast<size_t>(texture) >= textures.size())
                return false;
            int offset = mesh.triindex;
            for (;;)
            {
                short encodedCount;
                if (!model.Read(offset, encodedCount))
                    return false;
                offset += sizeof(encodedCount);
                if (!encodedCount)
                    break;
                const int count = abs(static_cast<int>(encodedCount));
                if (count < 3 || triangles.size() + count - 2 > MAXSTUDIOTRIANGLES ||
                    !model.Contains(offset, count * 4 * sizeof(short)))
                    return false;
                Corner first{}, older{}, previous{};
                for (int i = 0; i < count; ++i)
                {
                    short corner[4];
                    model.Read(offset, corner);
                    offset += sizeof(corner);
                    if (corner[0] < 0 || corner[0] >= meshModel.numverts)
                        return false;
                    const Corner current{firstVertex + corner[0], corner[2], corner[3]};
                    if (i >= 2)
                        triangles.push_back({{encodedCount < 0 ? first : older, previous, current}, texture});
                    if (i == 0)
                        first = current;
                    older = previous;
                    previous = current;
                }
            }
        }
    }
    if (triangles.empty())
        return false;

    if (header.numseq > 0 && header.numseq <= MAXSTUDIOSEQUENCES &&
        model.Contains(header.seqindex, header.numseq * sizeof(mstudioseqdesc_t)))
    {
        for (int i = 0; i < header.numseq; ++i)
        {
            mstudioseqdesc_t sequence{};
            model.Read(header.seqindex + i * sizeof(sequence), sequence);
            if (sequence.seqgroup == 0 && sequence.numframes > 0 && sequence.numframes <= 2048 &&
                sequence.fps > 0 && sequence.fps <= 120 &&
                (!_strnicmp(sequence.label, "idle", 4) || i == 0) &&
                model.Contains(sequence.animindex, bones.size() * sizeof(mstudioanim_t)))
            {
                idle = sequence;
                if (!_strnicmp(sequence.label, "idle", 4))
                    break;
            }
        }
    }
    points.resize(vertices.size());
    constexpr float radiansPerDegree = 0.0174532925f;
    weaponSine = sinf(weapon.heading * radiansPerDegree);
    weaponCosine = cosf(weapon.heading * radiansPerDegree);
    weaponRoll = weapon.roll;
    Pose(0);
    Point low = points.front(), high = low;
    for (const Point& p : points)
    {
        low = {min(low.x, p.x), min(low.y, p.y), min(low.z, p.z)};
        high = {max(high.x, p.x), max(high.y, p.y), max(high.z, p.z)};
    }
    center = {(low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f};
    yaw = player ? 0.30f : 1.35f;
    tilt = player ? 0.09f : 0.30f;
    // Fit once for all three camera angles so a rotating model never
    // zooms in and out as its projected size changes.
    for (float offset : {-0.24f, 0.0f, 0.24f})
    {
        const float sine = sinf(yaw + offset), cosine = cosf(yaw + offset);
        for (const Point& p : points)
        {
            const Point view = ViewPoint(p, sine, cosine);
            radiusX = max(radiusX, fabsf(view.x));
            radiusY = max(radiusY, fabsf(view.y));
        }
    }
    return true;
}

int AnimationValue(const StudioFile& file, int offset, int frame)
{
    for (;;)
    {
        mstudioanimvalue_t span;
        if (!file.Read(offset, span) || !span.num.valid || span.num.valid > span.num.total)
            return 0;
        if (frame < span.num.total)
        {
            mstudioanimvalue_t value{};
            file.Read(offset + (1 + min(frame, span.num.valid - 1)) * sizeof(value), value);
            return value.value;
        }
        frame -= span.num.total;
        offset += (1 + span.num.valid) * sizeof(span);
    }
}

void PreviewModel::Pose(double time)
{
    const double frameTime = idle.numframes > 1
        ? fmod(time * idle.fps, idle.numframes - 1) : 0.0;
    const int frame = static_cast<int>(frameTime);
    const float fraction = static_cast<float>(frameTime - frame);
    float matrices[MAXSTUDIOBONES][3][4];
    for (size_t i = 0; i < bones.size(); ++i)
    {
        const auto& bone = bones[i];
        float channels[6];
        memcpy(channels, bone.value, sizeof(channels));
        if (idle.numframes > 0)
        {
            mstudioanim_t animation{};
            const int offset = idle.animindex + i * sizeof(animation);
            model.Read(offset, animation);
            for (int axis = 0; axis < 6; ++axis)
                if (animation.offset[axis])
                {
                    const int data = offset + animation.offset[axis];
                    const int current = AnimationValue(model, data, frame);
                    const int next = fraction > 0 ? AnimationValue(model, data, frame + 1) : current;
                    channels[axis] += (current + (next - current) * fraction) * bone.scale[axis];
                }
        }
        vec4_t rotation;
        float transform[3][4];
        AngleQuaternion(channels + 3, rotation);
        QuaternionMatrix(rotation, transform);
        for (int axis = 0; axis < 3; ++axis)
            transform[axis][3] = channels[axis];
        if (bone.parent < 0)
            MatrixCopy(transform, matrices[i]);
        else
            ConcatTransforms(matrices[bone.parent], transform, matrices[i]);
    }
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        vec3_t world;
        const Vertex& vertex = vertices[i];
        VectorTransform(vertex.local, matrices[vertex.bone], world);
        if (weaponRoll != 0.0f)
        {
            points[i] = {weaponCosine * world[0] - weaponSine * world[1],
                -weaponRoll * world[2], weaponRoll * (weaponSine * world[0] + weaponCosine * world[1])};
        }
        else
            points[i] = {world[0], world[1], world[2]};
    }
}

Point PreviewModel::ViewPoint(const Point& p, float sine, float cosine) const
{
    const float pitch = sqrtf(1.0f - tilt * tilt);
    const float x = p.x - center.x, y = p.y - center.y, z = p.z - center.z;
    const float forward = x * cosine + y * sine;
    return {-x * sine + y * cosine, z * pitch - forward * tilt, forward * pitch + z * tilt};
}

void PreviewModel::Render(double time, float aspect)
{
    Pose(time);
    memset(g_pixels, 0, sizeof(g_pixels));
    for (float& depth : g_depth)
        depth = -1.0e9f;

    const float angle = yaw + 0.24f * sinf(static_cast<float>(time) * 0.8f);
    const float sine = sinf(angle), cosine = cosf(angle);
    const float scale = 0.41f * Size / max(radiusX / aspect, radiusY);
    for (Point& p : points)
    {
        const Point view = ViewPoint(p, sine, cosine);
        p = {Size * 0.5f + scale * view.x / aspect,
            Size * 0.5f - scale * view.y, scale * view.z};
    }

    const auto& textureBytes = separateTextures.bytes.empty() ? model.bytes : separateTextures.bytes;
    for (const Triangle& triangle : triangles)
    {
        const Point a = points[triangle.corners[0].vertex];
        const Point b = points[triangle.corners[1].vertex];
        const Point c = points[triangle.corners[2].vertex];
        const Point u{b.x - a.x, b.y - a.y, b.z - a.z};
        const Point v{c.x - a.x, c.y - a.y, c.z - a.z};
        const float area = u.x * v.y - u.y * v.x;
        if (fabs(area) < 0.01f)
            continue;
        const int x0 = max(0, static_cast<int>(floorf(min(a.x, min(b.x, c.x)))));
        const int y0 = max(0, static_cast<int>(floorf(min(a.y, min(b.y, c.y)))));
        const int x1 = min(Size - 1, static_cast<int>(ceilf(max(a.x, max(b.x, c.x)))));
        const int y1 = min(Size - 1, static_cast<int>(ceilf(max(a.y, max(b.y, c.y)))));
        const float nx = u.y * v.z - u.z * v.y;
        const float ny = (u.z * v.x - u.x * v.z) * aspect;
        const float nz = area * aspect;
        const float normal = sqrtf(nx * nx + ny * ny + nz * nz);
        const auto& tex = textures[triangle.texture];
        const float diffuse = (0.30f * nx - 0.43f * ny + 0.75f * nz) /
            (area > 0 ? normal : -normal);
        const float light = tex.flags & STUDIO_NF_FULLBRIGHT ? 1.0f : 0.80f + 0.20f * max(0.0f, diffuse);
        const unsigned char* indices = textureBytes.data() + tex.index;
        const unsigned char* palette = indices + tex.width * tex.height;
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                const float px = x + 0.5f - a.x, py = y + 0.5f - a.y;
                const float wb = (px * v.y - py * v.x) / area;
                const float wc = (u.x * py - u.y * px) / area;
                const float wa = 1.0f - wb - wc;
                if (wa < 0 || wb < 0 || wc < 0)
                    continue;
                const float depth = a.z + wb * u.z + wc * v.z;
                const int pixel = y * Size + x;
                if (depth <= g_depth[pixel])
                    continue;
                const Corner* uv = triangle.corners;
                const int s = static_cast<int>(wa * uv[0].s + wb * uv[1].s + wc * uv[2].s);
                const int t = static_cast<int>(wa * uv[0].t + wb * uv[1].t + wc * uv[2].t);
                const int index = indices[((t % tex.height + tex.height) % tex.height) * tex.width +
                    (s % tex.width + tex.width) % tex.width];
                if (index == 255 && (tex.flags & STUDIO_NF_MASKED))
                    continue;
                const unsigned char* rgb = palette + index * 3;
                for (int channel = 0; channel < 3; ++channel)
                    g_pixels[4 * pixel + channel] = static_cast<unsigned char>(rgb[channel] * light);
                g_pixels[4 * pixel + 3] = 255;
                g_depth[pixel] = depth;
            }
    }
}
}

extern "C" int CS16MenuPreview_Enabled()
{
    const cvar_t* cvar = gEngfuncs.pfnGetCvarPointer(CvarName);
    return cvar && cvar->value != 0.0f;
}

extern "C" void CS16MenuPreview_Toggle()
{
    gEngfuncs.Cvar_SetValue(CvarName, CS16MenuPreview_Enabled() ? 0.0f : 1.0f);
}

extern "C" void CS16MenuPreview_Reset()
{
    g_model = {};
    g_path[0] = '\0';
    g_valid = false;
}

extern "C" const unsigned char* CS16MenuPreview_Frame(
    const char* command, const char* playerClass, int wide, int tall, unsigned* revision)
{
    // Rasterize to a small RGBA image. Both VGUI backends paint it using their
    // existing texture API without touching GoldSrc's world/viewmodel state.
    if (wide <= 0 || tall <= 0 || !CS16MenuPreview_Enabled() ||
        !gEngfuncs.COM_LoadFile || !gEngfuncs.COM_FreeFile)
        return nullptr;
    char path[128];
    bool player;
    WeaponOrientation weapon;
    if (!ModelPath(command, playerClass, path, player, weapon))
        return nullptr;
    const double now = gEngfuncs.GetAbsoluteTime ? gEngfuncs.GetAbsoluteTime() : gHUD.m_flTime;
    if (strcmp(g_path, path))
    {
        g_model = {};
        strcpy(g_path, path);
        g_valid = g_model.Load(path, player, weapon);
        g_started = now;
        g_lastDraw = -1.0;
    }
    if (!g_valid)
        return nullptr;
    const float aspect = wide / static_cast<float>(tall);
    if (g_aspect != aspect || g_lastDraw < 0.0 || now < g_lastDraw || now - g_lastDraw >= 1.0 / 15.0)
    {
        if (now < g_started)
            g_started = now;
        g_model.Render(now - g_started, aspect);
        g_aspect = aspect;
        g_lastDraw = now;
        ++g_revision;
    }
    *revision = g_revision;
    return g_pixels;
}

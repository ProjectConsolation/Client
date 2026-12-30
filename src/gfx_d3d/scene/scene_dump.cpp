// What the front end made of a view, as text: one name and its values on each line, floats as the bits in hex.
// work/agent_render/scenecmp.py runs the DLL's own code on the same zone and camera and compares.

#ifdef QOS_SCENE_CHECK

#include "r_scene_local.h"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace qos
{

static FILE *s_dump;

static void WriteWords(const char *name, const void *data, size_t count)
{
    const uint32_t *words = (const uint32_t *)data;
    fprintf(s_dump, "%s", name);
    for (size_t i = 0; i < count; ++i)
        fprintf(s_dump, " %08x", words[i]);
    fputc('\n', s_dump);
}

static void WriteWords(const std::string &name, const void *data, size_t count)
{
    WriteWords(name.c_str(), data, count);
}

static void WriteBytes(const std::string &name, const uint8_t *data, size_t count)
{
    fprintf(s_dump, "%s ", name.c_str());
    for (size_t i = 0; i < count; ++i)
        fprintf(s_dump, "%02x", data[i]);
    fputc('\n', s_dump);
}

static void WriteList(const std::string &name, const GfxDrawSurfListInfo &info)
{
    fprintf(s_dump, "%s %i", name.c_str(), info.baseTechType);
    for (int32_t i = 0; info.drawSurfs && i < info.drawSurfCount; ++i)
        fprintf(s_dump, " %08x%08x", info.drawSurfs[i].packed[1], info.drawSurfs[i].packed[0]);
    fputc('\n', s_dump);
}

static void WriteViewParms(const std::string &name, const GfxViewParms &viewParms)
{
    WriteWords(name, &viewParms, sizeof(viewParms) / 4);
}

static void WriteSunShadow(const std::string &name, const GfxSunShadow &shadow, int32_t partitionCount)
{
    const float clip[2] = { shadow.farClip, shadow.nearClip };
    WriteWords(name + ".clip", clip, 2);
    const int32_t size[2] = { shadow.width, shadow.height };
    WriteWords(name + ".size", size, 2);
    WriteWords(name + ".partitionFraction", shadow.partitionFraction, 4);
    WriteWords(name + ".viewMatrix", &shadow.viewMatrix, 16);
    WriteWords(name + ".viewOrigin", shadow.viewOriginInClipSpace, 4);
    WriteWords(name + ".switchPartition", shadow.switchPartition, 4);
    WriteWords(name + ".snapDelta", shadow.snapDelta, 2);
    WriteWords(name + ".points", shadow.points, 2 * (size_t)shadow.pointCount);
    WriteWords(name + ".lookup", &shadow.lookupMatrix, 16);
    for (int32_t i = 0; i < partitionCount; ++i)
    {
        WriteViewParms(name + ".viewParms" + std::to_string(i), shadow.partition[i].viewParms);
        WriteList(name + ".list" + std::to_string(i), shadow.partition[i].info);
    }
}

// The light of the grid at points around the camera.
static void WriteLighting(const float *origin)
{
    static const float offsets[][3] = { { 0, 0, 0 }, { 40, 0, 0 }, { -70, 30, 0 }, { 0, 200, 20 }, { 150, -90, 60 }, { -300, 0, 100 },
        { 10, -400, -30 }, { 600, 600, 0 }, { 5, 5, -58 }, { 0, 0, 500 } };
    for (const float(&offset)[3] : offsets)
    {
        const float point[3] = { origin[0] + offset[0], origin[1] + offset[1], origin[2] + offset[2] };
        uint8_t primaryLight = 0;
        const uint16_t entity = R_AllocModelLighting(point, 0, nullptr, 0.0f, &primaryLight);
        if (!entity)
            return;
        struct
        {
            float point[3];
            uint32_t primaryLight;
            float effectColor[3];
            uint32_t texels[64];
        } out;
        Copy3(point, out.point);
        out.primaryLight = primaryLight;
        int32_t lightCount;
        const GfxLight *lights = R_GetWorldLights(&lightCount);
        R_GetEffectLightingAtPoint(point, lights, lightCount, out.effectColor);
        R_ReadModelLighting(entity, out.texels);
        WriteWords("lighting", &out, sizeof(out) / 4);
    }
}

void SceneDump_Open(const std::string &path)
{
    s_dump = fopen(path.c_str(), "wb");
    if (!s_dump)
        throw std::runtime_error("cannot write " + path);
}

void SceneDump_Close()
{
    fclose(s_dump);
    s_dump = nullptr;
}

void SceneDump_View(const std::string &name, const GfxSceneView &view)
{
    const GfxSceneFrame &frame = R_GetSceneFrame();
    const GfxViewInfo &viewInfo = frame.viewInfos[0];
    const GfxWorld &world = *frame.world;
    fprintf(s_dump, "view %s\n", name.c_str());
    WriteWords("viewOrigin", view.viewOrigin, 3);
    WriteWords("viewAxis", view.viewAxis, 9);
    const float fov[2] = { view.tanHalfFovX, view.tanHalfFovY };
    WriteWords("tanHalfFov", fov, 2);
    fprintf(s_dump, "time %i\nsize %i %i\ncell %i\n", view.time, view.width, view.height, R_CellForPoint(view.viewOrigin));
    WriteViewParms("viewParms", viewInfo.viewParms);
    for (int32_t i = 0; i < SCENE_VIEW_WORLD_COUNT; ++i)
    {
        const std::string index = std::to_string(i);
        const DpvsView &dpvs = R_GetDpvsView(i);
        fprintf(s_dump, "planes%i %i", i, dpvs.frustumPlaneCount);
        for (int32_t k = 0; k < dpvs.planeCount; ++k)
            for (const float value : dpvs.planes[k].coeffs)
                fprintf(s_dump, " %08x", *(const uint32_t *)&value);
        fputc('\n', s_dump);
        WriteBytes("surfaceVis" + index, world.surfaceVisData[i], world.models[0].surfaceCount);
        WriteBytes("smodelVis" + index, world.smodelVisData[i], world.smodelCount);
    }
    WriteWords("sunLight", &frame.sunLight.color, 9);
    WriteWords("fog", &frame.fog, sizeof(frame.fog) / 4);
    WriteWords("lightHasShadowMap", frame.lightHasShadowMap, 8);
    WriteWords("frustum", viewInfo.frustumPlanes, 16);
    WriteWords("dof", &viewInfo.dof, sizeof(viewInfo.dof) / 4);
    WriteWords("film", &viewInfo.film, sizeof(viewInfo.film) / 4);
    WriteList("lit", viewInfo.litInfo);
    WriteList("resolved", viewInfo.resolvedInfo);
    WriteList("emissive", viewInfo.emissiveInfo);
    WriteWords("prim", frame.primDrawSurfData, frame.primDrawSurfPos);
    if (viewInfo.useShadowMaps && world.sunPrimaryLightIndex && viewInfo.sunShadow.partition[0].info.drawSurfs)
        WriteSunShadow("sun", viewInfo.sunShadow, SUN_SHADOW_PARTITION_COUNT);
    for (int32_t i = 0; i < viewInfo.spotShadowCount; ++i)
    {
        const GfxSpotShadow &shadow = viewInfo.spotShadows[i];
        const std::string prefix = "spot" + std::to_string(i);
        fprintf(s_dump, "%s.light %u\n", prefix.c_str(), shadow.lightIndex);
        WriteWords(prefix + ".fade", &shadow.fade, 1);
        WriteViewParms(prefix + ".viewParms", shadow.viewParms);
        WriteWords(prefix + ".lookup", &shadow.lookupMatrix, 16);
        WriteList(prefix + ".list", shadow.info);
    }
    WriteLighting(view.viewOrigin);
}

// What stays the same while the map is loaded.
void SceneDump_World()
{
    const GfxWorld &world = *R_GetSceneFrame().world;
    fprintf(s_dump, "world %s\n", world.name);
    for (int32_t i = 0; i < MAX_SORTED_MATERIALS && g_sortedMaterials[i]; ++i)
    {
        const Material &material = *g_sortedMaterials[i];
        fprintf(s_dump, "material %08x%08x %s\n", material.drawSurf.packed[1], material.drawSurf.packed[0], material.name);
    }
    WriteWords("surfaceMaterials", world.surfaceMaterials, 2 * (size_t)world.models[0].surfaceCount);
    WriteWords("castsSunShadow", world.surfaceCastsSunShadow, ((size_t)world.models[0].surfaceCount + 31) / 32);
    int32_t lightCount;
    const GfxLight *lights = R_GetWorldLights(&lightCount);
    for (int32_t i = 0; i < lightCount; ++i)
    {
        const GfxLight &light = lights[i];
        fprintf(s_dump, "light%i %u %u %i %u %u", i, light.type, light.canUseShadowMap, light.unknown_02, light.unknown_04, light.unknown_06);
        const float *values = light.color;
        for (int32_t k = 0; k < 13; ++k)
            fprintf(s_dump, " %08x", *(const uint32_t *)&values[k]);
        fputc('\n', s_dump);
    }
    for (int32_t i = 0; i < (int32_t)world.primaryLightCount; ++i)
    {
        const GfxShadowGeometry &geometry = world.shadowGeom[i];
        fprintf(s_dump, "shadowGeometry%i %u %u\n", i, geometry.surfaceCount, geometry.smodelCount);
    }
}

} // namespace qos

#endif // QOS_SCENE_CHECK

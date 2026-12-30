// Offline check of the 3D scene: loads a map, draws it from its spawn points on a device whose window is never shown,
// saves the pictures and prints what each pass drew. Entities, effects and view models are not there: only the world, its
// static models, sky, sun, lights and shadows.
//
//   scene_check -game <game folder> -map mp_docks -out <folder> [-language english] [-views 4] [-size 1280x720]
//               [-pos "x y z" [-angles "pitch yaw roll"]] [-fov 65] [-set <renderer dvar>=<value>]... [-dump <file>]
//               [-d3dlog <file>] [-reload <times>]
//
// -dump writes what the front end made of each view, to compare it with the DLL's own code in an emulator (scene_dump.cpp).
// -d3dlog writes the calls of Direct3D for each view (scene_d3dlog.cpp).
// -reload loads the map again so many times, draws it each time and prints what is in use: it must not grow.
// The exit code is 0 when every view had lit surfaces and nothing failed. Only built with QOS_SCENE_CHECK.

#ifdef QOS_SCENE_CHECK

#include "r_scene_local.h"

#include "../r_assets.h"
#include "../r_init.h"

#include "database/zone/zone_registry.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include <windows.h>

#include <psapi.h>

namespace qos
{

struct SceneCheckOptions
{
    std::string game;
    std::string language = "english";
    std::string map;
    std::string out;
    std::string dump;
    std::string d3dLog;
    int32_t viewCount = 4;
    int32_t reloadCount = 0;
    float fov = 65.0f;
    bool hasPosition = false;
    float position[3] = {};
    float angles[3] = {};
    std::vector<std::string> dvars;
    GfxToolDeviceOptions device{ 1280, 720, true };
};
static SceneCheckOptions s_options;

// scene_dump.cpp
void SceneDump_Open(const std::string &path);
void SceneDump_World();
void SceneDump_View(const std::string &name, const GfxSceneView &view);
void SceneDump_Close();
// scene_d3dlog.cpp
void SceneD3DLog_Open(const std::string &path);
void SceneD3DLog_BeginView(const std::string &name);
void SceneD3DLog_EndView();
void SceneD3DLog_Close();

static int32_t s_failures;

static void Fail(const char *what, const char *name, const char *detail)
{
    ++s_failures;
    printf("FAIL %s '%s': %s\n", what, name, detail);
}

static void HostPrint(int32_t, const char *text)
{
    fputs(text, stdout);
}

static void HostError(GfxErrorCode, const char *text)
{
    throw std::runtime_error(text);
}

static void HostFatal(const char *, const char *)
{
    throw std::runtime_error("Direct3D failed, see above");
}

static void DatabaseError(const char *text)
{
    printf("FAIL database: %s\n", text);
    fflush(stdout);
    std::_Exit(1);
}

static const char *GetBasePath()
{
    return s_options.game.c_str();
}

static const char *GetLanguageFolder()
{
    return s_options.language.c_str();
}

template <typename T>
static std::vector<T *> GetAssets(XAssetType type)
{
    std::vector<void *> assets(DB_GetXAssetHandler(type).poolSize);
    const int32_t count = std::min(DB_GetAllXAssetOfType(type, assets.data(), (int32_t)assets.size()), (int32_t)assets.size());
    std::vector<T *> result;
    for (int32_t i = 0; i < count; ++i)
        result.push_back((T *)assets[i]);
    return result;
}

constexpr int32_t MAP_ZONE_FLAG = 8;

static void LoadZones(const std::vector<std::string> &names)
{
    for (const std::string &name : names)
    {
        const std::string folder = s_options.game + "\\zone\\";
        const bool isLocalized = GetFileAttributesA((folder + s_options.language + "\\" + name + ".ff").c_str()) != INVALID_FILE_ATTRIBUTES;
        if (!isLocalized && GetFileAttributesA((folder + name + ".ff").c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            Fail("zone", name.c_str(), "not found");
            continue;
        }
        const bool isMap = name == s_options.map;
        XZoneInfo zone{ name.c_str(), isMap ? MAP_ZONE_FLAG : 1, isMap ? MAP_ZONE_FLAG : 0 };
        DB_LoadXAssets(&zone, 1, isLocalized);
        DB_SyncXAssets();
    }
    for (GfxImage *image : GetAssets<GfxImage>(ASSET_TYPE_IMAGE))
        if (image->texture.loadDef)
            Load_Texture(image);
    for (MaterialTechniqueSet *techniqueSet : GetAssets<MaterialTechniqueSet>(ASSET_TYPE_TECHNIQUE_SET))
        Load_CreateTechniqueSetObjects(techniqueSet);
    Material_DirtyTechniqueSetOverrides();
}

static void LoadFirstZones()
{
    LoadZones({ "code_post_gfx_mp", "common_mp", "ui_mp", s_options.map });
}

// ---- cameras ----

struct Camera
{
    std::string name;
    float origin[3];
    float angles[3];
};

// The next word or quoted string.
static std::string ReadToken(const char **text)
{
    const char *at = *text;
    while (*at && (unsigned char)*at <= ' ')
        ++at;
    std::string token;
    if (*at == '"')
    {
        for (++at; *at && *at != '"'; ++at)
            token += *at;
        if (*at)
            ++at;
    }
    else
    {
        for (; (unsigned char)*at > ' '; ++at)
            token += *at;
    }
    *text = at;
    return token;
}

static std::vector<Camera> GetSpawnPoints()
{
    std::vector<Camera> cameras;
    for (const MapEnts *mapEnts : GetAssets<MapEnts>(ASSET_TYPE_MAP_ENTS))
    {
        const char *text = mapEnts->entityString;
        if (!text)
            continue;
        for (std::string token = ReadToken(&text); token == "{"; token = ReadToken(&text))
        {
            Camera camera{};
            bool hasOrigin = false;
            for (std::string key = ReadToken(&text); !key.empty() && key != "}"; key = ReadToken(&text))
            {
                const std::string value = ReadToken(&text);
                if (key == "classname")
                    camera.name = value;
                else if (key == "origin")
                    hasOrigin = sscanf(value.c_str(), "%f %f %f", &camera.origin[0], &camera.origin[1], &camera.origin[2]) == 3;
                else if (key == "angles")
                    sscanf(value.c_str(), "%f %f %f", &camera.angles[0], &camera.angles[1], &camera.angles[2]);
            }
            camera.origin[2] += 60.0f; // eyes of someone who stands
            if (hasOrigin && camera.name.compare(0, 3, "mp_") == 0 && camera.name.find("spawn") != std::string::npos)
                cameras.push_back(camera);
        }
    }
    return cameras;
}

static std::vector<Camera> GetCameras()
{
    if (s_options.hasPosition)
    {
        Camera camera{ "position", {}, {} };
        Copy3(s_options.position, camera.origin);
        Copy3(s_options.angles, camera.angles);
        return { camera };
    }
    const std::vector<Camera> spawns = GetSpawnPoints();
    printf("spawn points: %i\n", (int32_t)spawns.size());
    std::vector<Camera> cameras;
    const int32_t count = std::min(s_options.viewCount, (int32_t)spawns.size());
    for (int32_t i = 0; i < count; ++i)
        cameras.push_back(spawns[spawns.size() * i / count]);
    return cameras;
}

static void AnglesToAxis(const float *angles, float axis[3][3])
{
    constexpr float toRadians = 0.017453292f;
    const float sp = sinf(angles[0] * toRadians), cp = cosf(angles[0] * toRadians);
    const float sy = sinf(angles[1] * toRadians), cy = cosf(angles[1] * toRadians);
    const float sr = sinf(angles[2] * toRadians), cr = cosf(angles[2] * toRadians);
    axis[0][0] = cp * cy;
    axis[0][1] = cp * sy;
    axis[0][2] = -sp;
    axis[1][0] = sr * sp * cy - cr * sy;
    axis[1][1] = sr * sp * sy + cr * cy;
    axis[1][2] = sr * cp;
    Cross3(axis[0], axis[1], axis[2]);
}

// ---- pictures ----

static void SaveFrameBuffer(const std::string &path)
{
    IDirect3DSurface9 *source = gfxRenderTargets[R_RENDERTARGET_FRAME_BUFFER].surface.color;
    D3DSURFACE_DESC desc;
    source->GetDesc(&desc);
    IDirect3DSurface9 *copy = nullptr;
    HRESULT hr = dx.device->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr);
    if (SUCCEEDED(hr))
        hr = dx.device->GetRenderTargetData(source, copy);
    D3DLOCKED_RECT rect{};
    if (SUCCEEDED(hr))
        hr = copy->LockRect(&rect, nullptr, D3DLOCK_READONLY);
    if (FAILED(hr))
    {
        R_ReleaseCom(copy);
        throw std::runtime_error(std::string("cannot read the frame buffer: ") + R_ErrorDescription(hr));
    }
    const int32_t width = (int32_t)desc.Width, height = (int32_t)desc.Height;
    const size_t stride = (size_t)(width * 3 + 3) & ~(size_t)3;
    std::vector<uint8_t> bgr(stride * height);
    for (int32_t y = 0; y < height; ++y)
    {
        const uint8_t *from = (const uint8_t *)rect.pBits + (ptrdiff_t)rect.Pitch * (height - 1 - y);
        for (int32_t x = 0; x < width; ++x)
            memcpy(&bgr[stride * y + 3 * x], from + 4 * x, 3);
    }
    copy->UnlockRect();
    copy->Release();

    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = width;
    info.biHeight = height;
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biSizeImage = (DWORD)bgr.size();
    file.bfType = 0x4D42; // BM
    file.bfOffBits = sizeof(file) + sizeof(info);
    file.bfSize = file.bfOffBits + info.biSizeImage;
    FILE *out = fopen(path.c_str(), "wb");
    if (!out)
        throw std::runtime_error("cannot write " + path);
    fwrite(&file, sizeof(file), 1, out);
    fwrite(&info, sizeof(info), 1, out);
    fwrite(bgr.data(), 1, bgr.size(), out);
    fclose(out);
}

static void DrawFrame(const Camera &camera, int32_t time, bool isSecond)
{
    R_BeginFrame();
    R_BeginSceneFrame();
    R_ClearScene(0);
    GfxSceneView view;
    R_InitSceneView(&view, (int32_t)vidConfig.displayWidth, (int32_t)vidConfig.displayHeight, s_options.fov);
    view.time = time;
    Copy3(camera.origin, view.viewOrigin);
    AnglesToAxis(camera.angles, view.viewAxis);
    R_RenderScene(&view);
    if (isSecond && !s_options.dump.empty())
        SceneDump_View(camera.name, view);

    // Drawn here and not by R_EndFrame, so that this works before the back end calls RB_Draw3D.
    frontEndDataOut->viewInfoCount = 0;
    dx.device->BeginScene();
    dx.inScene = true;
    if (isSecond && !s_options.d3dLog.empty())
        SceneD3DLog_BeginView(camera.name);
    R_BeginFrameState(frontEndDataOut);
    R_UnbindAllImages(&gfxCmdBufState);
    RB_Draw3D(frontEndDataOut);
    SceneD3DLog_EndView();
    dx.device->EndScene();
    dx.inScene = false;
}

static void DrawView(const Camera &camera, int32_t index)
{
    // Twice: what the first frame asks the card about the sun is known in the second.
    DrawFrame(camera, 1000 + 100 * index, false);
    R_EndFrameWithoutSwap();
    DrawFrame(camera, 1050 + 100 * index, true);
    const std::string path = s_options.out + "\\" + s_options.map + "_" + std::to_string(index) + ".bmp";
    SaveFrameBuffer(path);

    const GfxScenePassStats *stats;
    const int32_t count = RB_GetScenePassStats(&stats);
    printf("view %i, %s at %.0f %.0f %.0f, cell %i: %s\n", index, camera.name.c_str(), camera.origin[0], camera.origin[1], camera.origin[2],
        R_CellForPoint(camera.origin), path.c_str());
    int32_t litSurfaces = 0;
    for (int32_t i = 0; i < count; ++i)
    {
        printf("  %-22s surfaces %5i  batches %5i  triangles %7i  without a technique %i\n", stats[i].name, stats[i].surfaces,
            stats[i].batches, stats[i].triangles, stats[i].missingTechniques);
        if (!strcmp(stats[i].name, "lit"))
            litSurfaces = stats[i].surfaces;
    }
    if (!litSurfaces)
        Fail("view", camera.name.c_str(), "no lit surfaces");
    R_EndFrameWithoutSwap();
}

static void SetDvars()
{
    for (const std::string &setting : s_options.dvars)
    {
        const size_t split = setting.find('=');
        const std::string name = setting.substr(0, split);
        const float value = split == std::string::npos ? 1.0f : (float)atof(setting.c_str() + split + 1);
        GfxDvar *found = nullptr;
        // The struct is nothing but dvars.
        GfxDvar *dvars = (GfxDvar *)&rdv;
        for (size_t i = 0; i < sizeof(rdv) / sizeof(GfxDvar); ++i)
            if (dvars[i].name && name == dvars[i].name)
                found = &dvars[i];
        if (!found)
        {
            Fail("dvar", name.c_str(), "not one of the renderer");
            continue;
        }
        if (found->type == GFX_DVAR_TYPE_BOOL)
            found->current.enabled = value != 0.0f;
        else if (found->type == GFX_DVAR_TYPE_INT || found->type == GFX_DVAR_TYPE_ENUM)
            found->current.integer = (int32_t)value;
        else if (found->type == GFX_DVAR_TYPE_FLOAT)
            found->current.value = value;
        else
            Fail("dvar", name.c_str(), "only numbers can be set");
        found->modified = true;
    }
}

static void PrintUse(int32_t load)
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&counters, sizeof(counters));
    printf("load %i: %llu MB, %zu textures\n", load, (unsigned long long)counters.PrivateUsage >> 20, Image_GetTextureCount());
}

static void DrawMap()
{
    SetDvars();
    R_InitScene();
    // An empty frame first, for the constants that come from dvars.
    R_BeginFrame();
    R_EndFrameWithoutSwap();
    const std::vector<GfxWorld *> worlds = GetAssets<GfxWorld>(ASSET_TYPE_GFXWORLD);
    if (worlds.empty())
        return Fail("map", s_options.map.c_str(), "has no GfxWorld");
    int32_t checksum = 0;
    R_LoadWorld(worlds[0]->name, &checksum);
    printf("world '%s': %i surfaces, %i static models, %i cells, %i lights, sun is light %i\n", worlds[0]->name, worlds[0]->surfaceCount,
        worlds[0]->smodelCount, worlds[0]->cellCount, worlds[0]->primaryLightCount, worlds[0]->sunPrimaryLightIndex);
    const std::vector<Camera> cameras = GetCameras();
    if (cameras.empty())
        Fail("map", s_options.map.c_str(), "has no spawn points; use -pos");
    if (!s_options.dump.empty())
        SceneDump_Open(s_options.dump);
    if (!s_options.d3dLog.empty())
        SceneD3DLog_Open(s_options.d3dLog);
    for (size_t i = 0; i < cameras.size(); ++i)
    {
        try
        {
            DrawView(cameras[i], (int32_t)i);
        }
        catch (const std::exception &error)
        {
            Fail("view", cameras[i].name.c_str(), error.what());
            break; // the frame is half done
        }
    }
    if (!s_options.dump.empty())
    {
        SceneDump_World();
        SceneDump_Close();
    }
    SceneD3DLog_Close();
    for (int32_t i = 1; i <= s_options.reloadCount && !cameras.empty(); ++i)
    {
        R_UnloadWorld();
        LoadZones({ s_options.map });
        R_LoadWorld(GetAssets<GfxWorld>(ASSET_TYPE_GFXWORLD)[0]->name, &checksum);
        for (size_t k = 0; k < cameras.size(); ++k)
            DrawView(cameras[k], (int32_t)k);
        PrintUse(i);
    }
}

// ---- command line ----

static bool ParseOptions(int argc, char **argv)
{
    for (int i = 1; i + 1 < argc; i += 2)
    {
        const std::string option = argv[i];
        const char *value = argv[i + 1];
        if (option == "-game")
            s_options.game = value;
        else if (option == "-language")
            s_options.language = value;
        else if (option == "-map")
            s_options.map = value;
        else if (option == "-out")
            s_options.out = value;
        else if (option == "-dump")
            s_options.dump = value;
        else if (option == "-d3dlog")
            s_options.d3dLog = value;
        else if (option == "-views")
            s_options.viewCount = atoi(value);
        else if (option == "-reload")
            s_options.reloadCount = atoi(value);
        else if (option == "-fov")
            s_options.fov = (float)atof(value);
        else if (option == "-set")
            s_options.dvars.push_back(value);
        else if (option == "-size")
        {
            if (sscanf(value, "%ix%i", &s_options.device.width, &s_options.device.height) != 2)
                return false;
        }
        else if (option == "-pos")
        {
            float *position = s_options.position;
            s_options.hasPosition = sscanf(value, "%f %f %f", &position[0], &position[1], &position[2]) == 3;
            if (!s_options.hasPosition)
                return false;
        }
        else if (option == "-angles")
        {
            if (sscanf(value, "%f %f %f", &s_options.angles[0], &s_options.angles[1], &s_options.angles[2]) != 3)
                return false;
        }
        else
            return false;
    }
    return argc % 2 == 1 && !s_options.game.empty() && !s_options.map.empty() && !s_options.out.empty();
}

static int Run()
{
    DBHooks databaseHooks;
    databaseHooks.print = HostPrint;
    databaseHooks.error = DatabaseError;
    databaseHooks.basePath = GetBasePath;
    databaseHooks.languageFolder = GetLanguageFolder;
    databaseHooks.unbindRenderer = R_UnbindAssets;
    R_ConnectAssets();
    DB_SetHooks(databaseHooks);

    GfxHost host;
    host.print = HostPrint;
    host.printWarning = HostPrint;
    host.error = HostError;
    host.fatalInitError = HostFatal;
    host.allowWindowed = true;
    R_SetHost(host);
    try
    {
        if (!R_InitForTool(s_options.device, LoadFirstZones))
            Fail("device", "Direct3D 9", "could not be started");
        else
            DrawMap();
    }
    catch (const std::exception &error)
    {
        Fail("renderer", "start", error.what());
    }
    printf("%s: %i failures\n", s_failures ? "FAIL" : "OK", s_failures);
    fflush(stdout);
    return s_failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    if (!qos::ParseOptions(argc, argv))
    {
        printf("scene_check -game <game folder> -map mp_docks -out <folder> [-language english] [-views 4] [-size 1280x720]\n"
               "            [-pos \"x y z\" [-angles \"pitch yaw roll\"]] [-fov 65] [-set <renderer dvar>=<value>]...\n");
        return 2;
    }
    const int result = qos::Run();
    // Without unwinding the database thread and the device: the process ends here.
    std::_Exit(result);
}

#endif // QOS_SCENE_CHECK

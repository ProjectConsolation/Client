// What shakes and blurs the view: shell shocks and flashbangs, camera shakes, blurs. cgame/cg_shellshock.cpp and
// cg_camerashake.cpp of the original, and the shock files of bgame/bg_misc.cpp.

#include "cg_local.h"
#include "cg_math.h"
#include "cg_text.h"

#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"
#include "sound/snd_public.h"
#include "universal/snap_float.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace qos
{

using namespace bg_math;

// ---- shock files ----

shellshock_parms_t cg_shellshockParms[CG_MAX_SHOCKS + 1];

// Names: snd_draw's list at the dvar bg_shock_soundRoomType. The value in a file is a name or a number.
static const char *const shockRoomTypes[] = { "generic", "paddedcell", "room", "bathroom", "livingroom", "stoneroom",
    "auditorium", "concerthall", "cave", "arena", "hangar", "carpetedhallway", "hallway", "stonecorridor", "alley",
    "forest", "city", "mountains", "quarry", "plain", "parkinglot", "sewerpipe", "underwater", "drugged", "dizzy",
    "psychotic" };

static int32_t ShockMsec(float seconds)
{
    return SnapFloatToInt((float)(seconds * 1000.0));
}

// One "bg_shock_<name> <value>" of a file. The limits are those of the dvars that the DLL reads the files into.
static bool CG_SetShockValue(shellshock_parms_t *parms, const char *name, const char *value, float *period)
{
    if (_strnicmp(name, "bg_shock_", 9))
        return false;
    name += 9;
    const float number = (float)std::atof(value);
    auto limited = [number](float min, float max) { return ClampFloat(number, min, max); };
    auto &blend = parms->screenBlend;
    auto &sound = parms->sound;
    auto &look = parms->lookControl;
    const bool on = std::atoi(value) != 0;
    if (!_strnicmp(name, "volume_", 7))
    {
        const int32_t bus = SND_GetBusFromName(name + 7);
        if (bus >= 0)
            sound.busVolume[bus] = limited(0.0f, 1.0f);
    }
    else if (!_stricmp(name, "screenType"))
        blend.type = !_stricmp(value, "flashed") || on ? SHELLSHOCK_VIEWTYPE_FLASHED : SHELLSHOCK_VIEWTYPE_BLURRED;
    else if (!_stricmp(name, "screenBlurBlendTime"))
        blend.blurredEffectTime = ShockMsec(limited(0.001f, 10.0f));
    else if (!_stricmp(name, "screenBlurBlendFadeTime"))
        blend.blurredFadeTime = ShockMsec(limited(0.001f, 1000.0f));
    else if (!_stricmp(name, "screenFlashWhiteFadeTime"))
        blend.flashWhiteFadeTime = ShockMsec(limited(0.0f, 1000.0f));
    else if (!_stricmp(name, "screenFlashShotFadeTime"))
        blend.flashShotFadeTime = ShockMsec(limited(0.0f, 1000.0f));
    else if (!_stricmp(name, "viewKickPeriod"))
        *period = limited(0.001f, 1000.0f);
    else if (!_stricmp(name, "viewKickRadius"))
        parms->view.kickRadius = limited(0.0f, 1.0f);
    else if (!_stricmp(name, "viewKickFadeTime"))
        parms->view.fadeTime = ShockMsec(limited(0.001f, 1000.0f));
    else if (!_stricmp(name, "sound"))
        sound.affect = on;
    else if (!_stricmp(name, "soundLoop"))
        CG_CopyString(sound.loop, value);
    else if (!_stricmp(name, "soundLoopSilent"))
        CG_CopyString(sound.loopSilent, value);
    else if (!_stricmp(name, "soundEnd"))
        CG_CopyString(sound.end, value);
    else if (!_stricmp(name, "soundEndAbort"))
        CG_CopyString(sound.endAbort, value);
    else if (!_stricmp(name, "soundFadeInTime"))
        sound.fadeInTime = ShockMsec(limited(0.001f, 1000.0f));
    else if (!_stricmp(name, "soundFadeOutTime"))
        sound.fadeOutTime = ShockMsec(limited(0.001f, 1000.0f));
    else if (!_stricmp(name, "soundLoopFadeTime"))
        sound.loopFadeTime = ShockMsec(limited(0.001f, 1000.0f));
    else if (!_stricmp(name, "soundLoopEndDelay"))
        sound.loopEndDelay = ShockMsec(limited(-10.0f, 1000.0f));
    else if (!_stricmp(name, "soundModEndDelay"))
        sound.modEndDelay = ShockMsec(limited(-1000.0f, 1000.0f));
    else if (!_stricmp(name, "soundDryLevel"))
        sound.drylevel = limited(0.0f, 1.0f);
    else if (!_stricmp(name, "soundWetLevel"))
        sound.wetlevel = limited(0.0f, 1.0f);
    else if (!_stricmp(name, "soundRoomType"))
    {
        const bool isNumber = value[0] >= '0' && value[0] <= '9';
        const int32_t index = std::atoi(value);
        if (!isNumber)
            CG_CopyString(sound.roomtype, value);
        else if (index < (int32_t)(sizeof(shockRoomTypes) / sizeof(shockRoomTypes[0])))
            CG_CopyString(sound.roomtype, shockRoomTypes[index]);
    }
    else if (!_stricmp(name, "lookControl"))
        look.affect = on;
    else if (!_stricmp(name, "lookControl_fadeTime"))
        look.fadeTime = ShockMsec(limited(0.001f, 1000.0f));
    else if (!_stricmp(name, "lookControl_mousesensitivityscale"))
        look.mouseSensitivity = limited(0.0f, 2.0f);
    else if (!_stricmp(name, "lookControl_maxpitchspeed"))
        look.maxPitchSpeed = limited(0.0f, 3.4e38f);
    else if (!_stricmp(name, "lookControl_maxyawspeed"))
        look.maxYawSpeed = limited(0.0f, 3.4e38f);
    else if (!_stricmp(name, "movement"))
        parms->affectsMovement = on;
    else
        return false;
    return true;
}

// BG_LoadShellShockDvars and BG_SetShellShockParmsFromDvars, without the dvars between them: a value that a file does
// not have is the default here, in the DLL it is what the last file set. jb_mp_s: 0x102106B0
bool CG_LoadShellShock(const char *name, shellshock_parms_t *parms)
{
    const char *path = CG_va("shock/%s.shock", name);
    const RawFile *file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, path);
    if (!file || !file->buffer)
    {
        CG_PrintError(CON_CHANNEL_SYSTEM, "couldn't open '%s'.\n", path);
        file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, "shock/default.shock");
        if (!file || !file->buffer)
        {
            CG_PrintError(CON_CHANNEL_SYSTEM,
                "couldn't open 'shock/default.shock'. This is a default shock file that you should have.\n");
            return false;
        }
    }
    *parms = {};
    parms->screenBlend = { 1000, 400, 1000, 1000, SHELLSHOCK_VIEWTYPE_BLURRED };
    parms->view = { 3000, 0.0f, 0.05f };
    parms->sound.affect = true;
    CG_CopyString(parms->sound.loop, "shellshock_loop");
    CG_CopyString(parms->sound.loopSilent, "shellshock_loop_silent");
    CG_CopyString(parms->sound.end, "shellshock_end");
    CG_CopyString(parms->sound.endAbort, "shellshock_end_abort");
    parms->sound.fadeInTime = 250;
    parms->sound.fadeOutTime = 2500;
    parms->sound.drylevel = 1.0f;
    parms->sound.wetlevel = 0.5f;
    CG_CopyString(parms->sound.roomtype, "generic");
    for (float &volume : parms->sound.busVolume)
        volume = 0.5f;
    parms->sound.modEndDelay = 2000;
    parms->sound.loopFadeTime = 1500;
    parms->sound.loopEndDelay = -3000;
    parms->lookControl = { true, 2000, 0.5f, 90.0f, 90.0f };
    parms->affectsMovement = true;
    float period = 0.75f;
    const char *text = file->buffer;
    while (true)
    {
        char key[MAX_TOKEN_SIZE];
        std::strcpy(key, CG_ParseToken(&text));
        if (!key[0])
            break;
        const char *value = CG_ParseTokenOnLine(&text);
        if (!CG_SetShockValue(parms, key, value, &period))
            CG_PrintWarning(CON_CHANNEL_SYSTEM, "WARNING: unknown dvar '%s' in file '%s'\n", key, path);
        CG_SkipRestOfLine(&text);
    }
    parms->view.kickRate = (float)(1.0 / (period * 1000.0));
    return true;
}

// ---- shell shock ----

// The noise that the view follows: 128 points on a loop. jb_mp_s: 0x104B72C8
static const float shellshockOffset[128 + 3][2] = {
// 0x104B72C8
    { -0.563551f, -0.00443f },
    { -0.282062f, -0.757933f },
    { 0.413047f, 0.244246f },
    { 0.527895f, -0.723897f },
    { -0.329777f, 0.6698f },
    { -0.394248f, -0.76309f },
    { 0.126207f, 0.497769f },
    { 0.004986f, -0.01413f },
    { 0.559913f, 0.112825f },
    { -0.333089f, -0.573283f },
    { 0.335404f, -0.107176f },
    { -0.56906f, -0.213141f },
    { -0.166676f, 0.785084f },
    { 0.299592f, 0.037593f },
    { -0.516867f, 0.510759f },
    { 0.138009f, 0.034823f },
    { -0.156167f, 0.829048f },
    { -0.999458f, 0.020317f },
    { 0.300029f, 0.252944f },
    { 0.030215f, -0.295732f },
    { -0.917362f, -0.050711f },
    { 0.044177f, -0.269289f },
    { 0.588424f, 0.362577f },
    { -0.379913f, 0.619214f },
    { 0.204432f, -0.019423f },
    { 0.018499f, 0.468079f },
    { 0.916187f, -0.247878f },
    { 0.003799f, 0.10821f },
    { 0.057363f, 0.60624f },
    { 0.324595f, 0.158733f },
    { -0.130529f, -0.183388f },
    { 0.715672f, -0.363858f },
    { 0.984258f, 0.106096f },
    { -0.003313f, 0.345535f },
    { -0.320351f, -0.573936f },
    { 0.063455f, -0.003239f },
    { -0.570173f, -0.759313f },
    { 0.106456f, 0.283726f },
    { -0.668163f, 0.142388f },
    { -0.501119f, -0.720006f },
    { -0.253281f, 0.524032f },
    { -0.064084f, -0.165943f },
    { -0.194672f, 0.43355f },
    { -0.2818f, -0.417744f },
    { 0.045786f, 0.402986f },
    { 0.105064f, -0.558937f },
    { 0.312244f, 0.688318f },
    { -0.263294f, -0.256811f },
    { 0.659186f, 0.070672f },
    { 0.093625f, -0.046812f },
    { -0.87502f, 0.288509f },
    { 0.329359f, 0.105941f },
    { -0.181309f, 0.259865f },
    { 0.261597f, -0.07407f },
    { -0.296082f, 0.031858f },
    { 0.038584f, 0.565947f },
    { -0.253445f, -0.717865f },
    { -0.211836f, 0.336521f },
    { 0.890123f, 0.00495f },
    { -0.979825f, -0.17079f },
    { 0.045346f, 0.02224f },
    { -0.345796f, 0.522712f },
    { 0.108525f, 0.165424f },
    { -0.572796f, -0.473399f },
    { 0.368605f, -0.865844f },
    { 0.075571f, -0.327703f },
    { -0.466353f, -0.565594f },
    { -0.358837f, 0.610302f },
    { 0.603884f, 0.440023f },
    { 0.002465f, -0.144449f },
    { -0.294915f, 0.79997f },
    { -0.028347f, -0.112071f },
    { -0.009472f, 0.686061f },
    { 0.07115f, 0.01991f },
    { 0.96269f, 0.024926f },
    { 0.309208f, 0.871549f },
    { -0.123782f, -0.312301f },
    { -0.433055f, -0.895981f },
    { 0.962495f, -0.263777f },
    { -0.51146f, -0.359478f },
    { -0.044013f, 0.02021f },
    { -0.10934f, -0.76123f },
    { 0.171003f, -0.107461f },
    { 0.418912f, 0.435294f },
    { 0.44494f, -0.139643f },
    { 0.518574f, 0.365965f },
    { -0.506997f, 0.655597f },
    { 0.510525f, 0.508961f },
    { -0.296173f, -0.675837f },
    { 0.851332f, 0.307192f },
    { -0.008474f, -0.188744f },
    { 0.552703f, 0.427086f },
    { 0.080334f, -0.002805f },
    { 0.035656f, 0.610991f },
    { 0.770593f, 0.398874f },
    { -0.522137f, 0.324362f },
    { 0.006045f, 0.042788f },
    { 0.482456f, 0.848994f },
    { 0.226058f, -0.522367f },
    { -0.674606f, -0.547814f },
    { -0.441998f, 0.59884f },
    { -0.183957f, -0.270234f },
    { 0.51885f, 0.634946f },
    { 0.430386f, 0.125257f },
    { -0.185496f, -0.264459f },
    { 0.02369f, 0.312978f },
    { -0.444287f, 0.849928f },
    { 0.291978f, -0.897679f },
    { -0.045826f, -0.047128f },
    { -0.114246f, 0.511975f },
    { 0.738133f, 0.607667f },
    { -0.786889f, -0.384057f },
    { 0.182993f, 0.265086f },
    { -0.39945f, -0.309031f },
    { -0.482895f, 0.265662f },
    { 0.059671f, 0.09776f },
    { 0.793174f, -0.015972f },
    { 0.201658f, 0.492445f },
    { -0.707371f, -0.02619f },
    { -0.320882f, 0.37228f },
    { 0.572813f, -0.537255f },
    { 0.337619f, 0.116293f },
    { -0.606537f, 0.173373f },
    { -0.166593f, -0.335112f },
    { -0.583993f, 0.182916f },
    { -0.573519f, -0.623348f },
    { -0.392707f, 0.449474f },
    { 0.151474f, 0.840401f },
    { -0.563551f, -0.00443f },
    { -0.282062f, -0.757933f },
    { 0.413047f, 0.244246f },
};

// jb_mp_s: 0x10293D00
bool CG_IsFlashbanged()
{
    return cg.shellshock.duration + cg.shellshock.startTime - cg.time > 0
        && cg.shellshock.parms->screenBlend.type != SHELLSHOCK_VIEWTYPE_BLURRED;
}

// jb_mp_s: 0x10293DD0
static void UpdateShellShockCamera(const shellshock_parms_t *parms, int32_t time, int32_t duration)
{
    const int32_t left = duration - time;
    if (left <= 0)
    {
        cg.shellshock.viewDelta[0] = 0.0f;
        cg.shellshock.viewDelta[1] = 0.0f;
        return;
    }
    float t = 1.0f;
    if (left < parms->view.fadeTime)
        t = (float)left / (float)parms->view.fadeTime;
    const float scale = (float)((3.0 - t * 2.0) * t * t) * parms->view.kickRadius;
    const float position = parms->view.kickRate * (float)time;
    const int32_t whole = (int32_t)std::floor(position);
    const float f = position - (float)whole;
    // The place where the noise starts comes from the length of the shock.
    const int32_t i = (whole + 61 * duration) & 127;
    for (int32_t axis = 0; axis < 2; ++axis)
    {
        const float p0 = shellshockOffset[i][axis];
        const float p1 = shellshockOffset[i + 1][axis];
        const float p2 = shellshockOffset[i + 2][axis];
        const float p3 = shellshockOffset[i + 3][axis];
        const float a = p3 - p2 + p1 - p0;
        const float b = p0 - p1 - a;
        const float c = p2 - p0;
        cg.shellshock.viewDelta[axis] = (((b + a * f) * f + c) * f + p1) * scale;
    }
}

// jb_mp_s: 0x10294050
static void UpdateShellShockLookControl(const shellshock_parms_t *parms, int32_t time, int32_t duration)
{
    const auto &look = parms->lookControl;
    float fade = 0.0f;
    if (look.affect)
    {
        const int32_t left = duration - time;
        fade = left >= look.fadeTime ? 1.0f : left > 0 ? (float)left / (float)look.fadeTime : 0.0f;
    }
    if (fade <= 0.0f)
    {
        cg.shellshock.sensitivity = 1.0f;
        cgi.setShockLookSpeed(0.0f, 0.0f);
        return;
    }
    cg.shellshock.sensitivity = (float)((look.mouseSensitivity - 1.0) * fade + 1.0);
    cgi.setShockLookSpeed(look.maxPitchSpeed / fade, look.maxYawSpeed / fade);
}

// jb_mp_s: 0x10294820
static void EndShellShockSound()
{
    cgi.deactivateBusVolumes(SND_BUSVOLPRIO_SHELLSHOCK, 0);
    cgi.deactivateReverb(SND_ENVEFFECTSPRIO_SHELLSHOCK, 0);
    if (!cg.shellshock.loopEndTime)
        return;
    cg.shellshock.loopEndTime = 0;
    cgi.playLocalSoundByName("shellshock_end_abort", 0);
}

// jb_mp_s: 0x102948B0
static void UpdateShellShockSound(const shellshock_parms_t *parms, int32_t time, int32_t duration)
{
    const auto &sound = parms->sound;
    if (!sound.affect)
    {
        EndShellShockSound();
        return;
    }
    const int32_t modLeft = duration + sound.fadeOutTime + sound.modEndDelay - time;
    if (time < sound.fadeInTime)
    {
        cgi.setReverb(SND_ENVEFFECTSPRIO_SHELLSHOCK, sound.roomtype, sound.drylevel, sound.wetlevel,
            sound.fadeInTime - time);
        cgi.setBusVolumes(SND_BUSVOLPRIO_SHELLSHOCK, sound.busVolume, sound.fadeInTime - time);
    }
    else if (modLeft > sound.fadeOutTime)
    {
        cgi.setReverb(SND_ENVEFFECTSPRIO_SHELLSHOCK, sound.roomtype, sound.drylevel, sound.wetlevel, 0);
        cgi.setBusVolumes(SND_BUSVOLPRIO_SHELLSHOCK, sound.busVolume, 0);
    }
    else if (modLeft >= 0 && modLeft < sound.fadeOutTime)
    {
        cgi.deactivateReverb(SND_ENVEFFECTSPRIO_SHELLSHOCK, modLeft);
        cgi.deactivateBusVolumes(SND_BUSVOLPRIO_SHELLSHOCK, modLeft);
    }

    const int32_t loopLeft = duration + sound.loopEndDelay + sound.loopFadeTime - time;
    if (loopLeft > 0)
    {
        float lerp = 0.0f;
        if (sound.loopFadeTime && loopLeft <= sound.loopFadeTime)
            lerp = 1.0f - (float)loopLeft / (float)sound.loopFadeTime;
        cgi.playBlendedLocalSound(sound.loop, sound.loopSilent, lerp);
    }
    const int32_t endTime = duration + cg.time + sound.loopEndDelay - time;
    if (cg.time >= endTime)
    {
        if (endTime != cg.shellshock.loopEndTime)
        {
            cg.shellshock.loopEndTime = endTime;
            cgi.playLocalSoundByName(sound.end, cg.time - endTime);
        }
    }
    else if (cg.shellshock.loopEndTime)
    {
        cg.shellshock.loopEndTime = 0;
        cgi.playLocalSoundByName(sound.endAbort, 0);
    }
}

// jb_mp_s: 0x10294B90
void CG_UpdateShellShock(const shellshock_parms_t *parms, int32_t start, int32_t duration)
{
    const int32_t time = cg.time - start;
    if (start && time >= 0)
    {
        UpdateShellShockSound(parms, time, duration);
        UpdateShellShockLookControl(parms, time, duration);
        UpdateShellShockCamera(parms, time, duration);
        return;
    }
    EndShellShockSound();
    cg.shellshock.sensitivity = 1.0f;
    cgi.setShockLookSpeed(0.0f, 0.0f);
    cg.shellshock.viewDelta[0] = 0.0f;
    cg.shellshock.viewDelta[1] = 0.0f;
    cg.shellshock.hasSavedScreen = 0;
}

// jb_mp_s: 0x10294350
void CG_ApplyShellShockKick()
{
    if (cg.shellshock.viewDelta[0] == 0.0f && cg.shellshock.viewDelta[1] == 0.0f)
        return;
    float forward[3] = { 1.0f, cg.shellshock.viewDelta[0], cg.shellshock.viewDelta[1] };
    Vec3Normalize(forward);
    const float up[3] = { 0.0f, 0.0f, 1.0f };
    float kick[3][3];
    Vec3Copy(forward, kick[0]);
    Vec3Cross(up, kick[0], kick[1]);
    Vec3Normalize(kick[1]);
    Vec3Cross(kick[0], kick[1], kick[2]);
    float axis[3][3];
    std::memcpy(axis, cg.refdef.viewaxis, sizeof(axis));
    for (int32_t i = 0; i < 3; ++i)
    {
        for (int32_t j = 0; j < 3; ++j)
        {
            cg.refdef.viewaxis[i][j] = (float)((double)kick[i][0] * axis[0][j] + (double)kick[i][1] * axis[1][j]
                + (double)kick[i][2] * axis[2][j]);
        }
    }
    AxisToAngles(cg.refdef.viewaxis, cg.refdefViewAngles);
}

// 0 to 1 with a soft end. jb_mp_s: 0x10293D60
static float ShockFlashCurve(float value)
{
    return (float)((1.0 - std::cos(value * 3.141592741012573)) * 0.5);
}

// jb_mp_s: 0x102A07F0, 0x10294160, 0x10294270
void CG_DrawShellShockBlend()
{
    if (!cgv.cg_drawShellshock.enabled || !cg.shellshock.parms)
        return;
    const auto &blend = cg.shellshock.parms->screenBlend;
    const int32_t left = cg.shellshock.duration + cg.shellshock.startTime - cg.time;
    if (!cg.shellshock.startTime || cg.shellshock.duration <= 0 || left <= 0)
    {
        cg.shellshock.hasSavedScreen = 0;
        return;
    }
    if (blend.type == SHELLSHOCK_VIEWTYPE_FLASHED)
    {
        const float white = left < blend.flashWhiteFadeTime ? (float)left / (float)blend.flashWhiteFadeTime : 1.0f;
        const float shot = left < blend.flashShotFadeTime ? (float)left / (float)blend.flashShotFadeTime : 1.0f;
        // The picture that was there when it flashed stays and fades.
        if (cg.shellshock.hasSavedScreen)
            cgi.drawShockFlashed(ShockFlashCurve(white), ShockFlashCurve(shot));
        else
            cgi.saveScreen();
    }
    else
    {
        int32_t fadeMsec = blend.blurredEffectTime;
        if (left < blend.blurredFadeTime)
            fadeMsec = SnapFloatToInt((float)left / (float)blend.blurredFadeTime * (float)fadeMsec);
        if (cg.shellshock.hasSavedScreen)
            cgi.drawShockBlurred(fadeMsec);
        cgi.saveScreen();
    }
    cg.shellshock.hasSavedScreen = 1;
}

// ---- camera shakes ----

struct CameraShake
{
    int32_t time;
    float scale;
    float length; // ms
    float radius;
    float src[3];
    float size;
    float rumbleScale;
};
constexpr int32_t MAX_CAMERA_SHAKE = 4;
static struct
{
    CameraShake shakes[MAX_CAMERA_SHAKE];
    float phase;
} s_cameraShakeSet; // 0x114931A0

void CG_ClearCameraShakes()
{
    // The phase stays, as in the DLL.
    std::memset(s_cameraShakeSet.shakes, 0, sizeof(s_cameraShakeSet.shakes));
}

// False: the shake is over, or has not begun. jb_mp_s: 0x10285E70
static bool CG_UpdateCameraShake(CameraShake *shake)
{
    const int32_t passed = cg.time - shake->time;
    if (passed < 0 || (float)passed >= shake->length)
        return false;
    const float variation = (float)(1.0 - (float)passed / shake->length) * shake->scale;
    if (variation <= 0.0f)
        return false;
    const float distance = (float)(1.0 - std::sqrt(Vec3DistanceSq(cg.refdef.vieworg, shake->src)) / shake->radius);
    shake->size = distance < 0.0f ? distance / variation : distance * variation;
    shake->rumbleScale = variation;
    return true;
}

// jb_mp_s: 0x10286300
void CG_StartShakeCamera(float scale, int32_t duration, const float *source, float radius)
{
    CameraShake shake{ cg.time, scale, (float)duration, radius, { source[0], source[1], source[2] }, 0.0f, 0.0f };
    CG_UpdateCameraShake(&shake);
    // A free place, or that of the weakest one.
    CameraShake *slot = nullptr;
    for (CameraShake &old : s_cameraShakeSet.shakes)
    {
        if (old.time > cg.time || (float)cg.time >= old.length + (float)old.time)
        {
            slot = &old;
            break;
        }
    }
    if (!slot)
    {
        float smallest = shake.size;
        for (CameraShake &old : s_cameraShakeSet.shakes)
        {
            if (old.size < smallest)
            {
                smallest = old.size;
                slot = &old;
            }
        }
    }
    if (slot)
        *slot = shake;
}

// jb_mp_s: 0x10285FD0
void CG_ShakeCamera()
{
    float size = 0.0f;
    float rumble = 0.0f;
    for (CameraShake &shake : s_cameraShakeSet.shakes)
    {
        if (CG_UpdateCameraShake(&shake) && shake.size > size)
        {
            size = shake.size;
            rumble = shake.rumbleScale;
        }
    }
    if (cg.rumbleScale > size)
        size = rumble = cg.rumbleScale;
    if (size <= 0.0f)
    {
        s_cameraShakeSet.phase = (float)(CG_CRandom() * 3.141592741012573);
        return;
    }
    if (size > 1.0f)
        size = 1.0f;
    const float t = (float)(cg.time / 600.0f);
    const float phase = s_cameraShakeSet.phase;
    const auto swing = [&](double speed, double angle) {
        return (float)((float)std::sin((float)(t * speed + phase)) * rumble * angle * size);
    };
    cg.refdefViewAngles[0] += swing(25.13274192810059, 18.0);
    cg.refdefViewAngles[1] += swing(47.1238899230957, 16.0);
    cg.refdefViewAngles[2] += swing(37.69911193847656, 10.0);
}

// ---- blurs that a script asks for ----

static struct
{
    int32_t priority;
    int32_t timeType; // 1: real time, else that of the game
    int32_t timeStart;
    int32_t timeEnd;
    float start;
    float end;
    float current;
} s_blur; // 0x114936D8

void CG_ClearBlur()
{
    s_blur = {};
}

float CG_GetBlur()
{
    return s_blur.current;
}

// Each frame, from CG_Draw2D. jb_mp_s: 0x10282EC0
void CG_UpdateBlur()
{
    const int32_t now = s_blur.timeType == 1 ? cgi.milliseconds() : cg.time;
    if (!s_blur.timeStart)
        return;
    if (s_blur.timeStart > now)
    {
        // Time went back.
        s_blur.timeStart = 0;
    }
    else if (now >= s_blur.timeEnd)
    {
        s_blur.timeStart = 0;
        s_blur.timeEnd = 0;
        s_blur.priority = 0;
        s_blur.current = s_blur.end;
    }
    else
    {
        const float frac = (float)(now - s_blur.timeStart) / (float)(s_blur.timeEnd - s_blur.timeStart);
        s_blur.current = (float)((1.0 - frac) * s_blur.start + s_blur.end * frac);
    }
}

// jb_mp_s: 0x10282C70
void CG_Blur(int32_t time, float endBlur, int32_t timeType, int32_t priority)
{
    if (priority < s_blur.priority)
        return;
    s_blur.timeStart = timeType == 1 ? cgi.milliseconds() : cg.time;
    s_blur.timeEnd = s_blur.timeStart + time;
    s_blur.start = cg.refdef.blurRadius;
    s_blur.end = endBlur;
    s_blur.timeType = timeType;
    s_blur.priority = priority;
}

} // namespace qos

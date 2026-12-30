// The reliable commands of the server and the configstrings. cgame_mp/cg_servercmds_mp.cpp of the original.

#include "cg_local.h"
#include "cg_text.h"

#include "sound/snd_public.h"
#include "universal/snap_float.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace qos
{

// The value of a key in "\key\value\key\value".
static const char *CG_InfoValue(const char *info, const char *key)
{
    static char values[2][1024];
    static int32_t next;
    char *value = values[next++ & 1];
    value[0] = 0;
    while (*info)
    {
        if (*info == '\\')
            ++info;
        const char *nameEnd = std::strchr(info, '\\');
        if (!nameEnd)
            break;
        const char *text = nameEnd + 1;
        const char *end = std::strchr(text, '\\');
        if (!end)
            end = text + std::strlen(text);
        if (std::strlen(key) == (size_t)(nameEnd - info) && !_strnicmp(info, key, nameEnd - info))
        {
            const size_t size = (size_t)(end - text) < sizeof(values[0]) - 1 ? end - text : sizeof(values[0]) - 1;
            std::memcpy(value, text, size);
            value[size] = 0;
            break;
        }
        info = end;
    }
    return value;
}

// jb_mp_s: 0x1028BD50
void CG_ParseServerInfo()
{
    const char *info = CG_ConfigString(CS_SERVERINFO);
    CG_CopyString(cgs.szHostName, CG_InfoValue(info, "sv_hostname"));
    CG_CopyString(cgs.gametype, CG_InfoValue(info, "g_gametype"));
    if (!cgs.localServer)
        cgi.setDvar("g_gametype", cgs.gametype);
    cgs.maxclients = std::atoi(CG_InfoValue(info, "sv_maxclients"));
    std::snprintf(cgs.mapname, sizeof(cgs.mapname), "maps/mp/%s.d3dbsp", CG_InfoValue(info, "mapname"));
    cgs.privateClients = std::atoi(CG_InfoValue(info, "sv_privateClientsForClients"));
    // With an online session the DLL also gives it the new number of slots.
    cgi.sessionSlotsChanged(cgs.maxclients - cgs.privateClients, cgs.privateClients);
}

// The dvars that the server or its scripts gave to the clients. jb_mp_s: 0x1028BF80
void CG_SetDvarsFromConfigStrings()
{
    if (cgs.localServer)
        return;
    for (int32_t i = 0; i < CS_CODINFO_VALUES - CS_CODINFO; ++i)
    {
        const char *name = CG_ConfigString(CS_CODINFO + i);
        if (!name[0])
            break;
        cgi.setDvar(name, CG_ConfigString(CS_CODINFO_VALUES + i));
    }
}

// jb_mp_s: 0x102C19E0
void CG_ParseVote()
{
    cgs.voteTime = CG_ConfigStringInt(CS_VOTE_TIME);
    cgs.voteYes = CG_ConfigStringInt(CS_VOTE_YES);
    cgs.voteNo = CG_ConfigStringInt(CS_VOTE_NO);
    CG_CopyString(cgs.voteString, cgi.localizeMessage(CG_ConfigString(CS_VOTE_STRING), "vote string"));
}

// Names of maps and game types in the text get their display names. jb_mp_s: 0x1028ABA0
static void CG_UpdateVoteString(const char *text)
{
    char buffer[1024];
    int32_t out = 0;
    for (int32_t i = 0; i < 256 && out < (int32_t)sizeof(buffer) - 1; ++i)
    {
        int32_t matched = 0;
        const char *displayName = cgi.mapDisplayNameAtStart(text + i, &matched);
        if (displayName)
        {
            while (*displayName && out < (int32_t)sizeof(buffer) - 1)
                buffer[out++] = *displayName++;
            i += matched;
        }
        buffer[out++] = text[i];
        if (!text[i])
            break;
    }
    buffer[out < 255 ? out : 255] = 0;
    CG_CopyString(cgs.voteString, cgi.localizeMessage(buffer, "vote string"));
}

// "<start or density> [<far> <red> <green> <blue> <ms>]". jb_mp_s: 0x1028AF00
void CG_ParseFog()
{
    const char *text = CG_ConfigString(CS_FOGVARS);
    const float start = (float)std::atof(CG_ParseToken(&text));
    const char *token = CG_ParseToken(&text);
    if (!token[0])
    {
        cgi.setFog(false, nullptr, (int32_t)start, cg.time);
        return;
    }
    auto toByte = [](const char *value) { return (uint8_t)SnapFloatToInt((float)((float)std::atof(value) * 255.0)); };
    CgFog fog;
    fog.start = start;
    fog.density = (float)std::atof(token);
    fog.maxFog = (float)std::atof(CG_ParseToken(&text));
    fog.color[0] = toByte(CG_ParseToken(&text));
    fog.color[1] = toByte(CG_ParseToken(&text));
    fog.color[2] = toByte(CG_ParseToken(&text));
    fog.color[3] = 255;
    cgi.setFog(true, &fog, std::atoi(CG_ParseToken(&text)), cg.time);
}

// Everything of the configstrings that has no other place. jb_mp_s: 0x1028D230
void CG_SetConfigValues()
{
    float mapCenter[3]{};
    sscanf_s(CG_ConfigString(CS_MAP_CENTER), "%f %f %f", &mapCenter[0], &mapCenter[1], &mapCenter[2]);
    cgi.setMapCenter(mapCenter);
    cg.teamScores[TEAM_AXIS] = CG_ConfigStringInt(CS_SCORES1);
    cg.teamScores[TEAM_ALLIES] = CG_ConfigStringInt(CS_SCORES2);
    cgi.setFog(false, nullptr, 0, cg.time);
    for (int32_t i = 0; i < 32; ++i)
    {
        const char *menu = CG_ConfigString(CS_SCRIPT_MENUS + i);
        if (menu[0] && !cgi.loadScriptMenu(menu))
            CG_Error("Could not load script menu file '%s'\n", menu);
    }
    for (int32_t i = CS_STATUS_ICONS; i < CS_TAGS; ++i)
    {
        if (CG_ConfigString(i)[0])
            CG_RegisterMaterial(CG_ConfigString(i));
    }
    for (int32_t i = CS_SERVER_MATERIALS + 1; i < CS_ITEMS; ++i)
    {
        if (CG_ConfigString(i)[0])
            CG_RegisterMaterial(CG_ConfigString(i));
    }
    cgs.gameEndTime = CG_ConfigStringInt(CS_GAMEENDTIME);
    CG_VisionSetConfigString_Naked();
    CG_VisionSetConfigString_Night();
}

// The network addresses of the players of an online game: "%8x" 9 times. jb_mp_s: 0x1028AC80, 0x1028BFC0
void CG_ParsePlayerInfos()
{
    for (int32_t i = 0; i < STOCK_MAX_CLIENTS; ++i)
        cgi.setPlayerNetInfo(i, CG_ConfigString(CS_PLAYERINFO + i), CG_ConfigString(CS_ONLINE_KEYS + i));
}

// jb_mp_s: 0x102B4280
void CG_SetNorthYaw()
{
    cg.compassNorthYaw = (float)std::atof(CG_ConfigString(CS_NORTHYAW));
    const float radians = (float)(cg.compassNorthYaw * 0.01745329238474369);
    cg.compassNorth[0] = std::cos(radians);
    cg.compassNorth[1] = std::sin(radians);
    CG_ParseMinimap();
}

// jb_mp_s: 0x1028C3C0
void CG_ConfigStringModified(int32_t localClientNum)
{
    const int32_t num = CG_ArgvInt(1);
    const char *str = CG_ConfigString(num);
    if (num == CS_SERVERINFO)
        CG_ParseServerInfo();
    else if (num == CS_SCORES1)
        cg.teamScores[TEAM_AXIS] = std::atoi(str);
    else if (num == CS_SCORES2)
        cg.teamScores[TEAM_ALLIES] = std::atoi(str);
    else if (num == CS_FOGVARS)
        CG_ParseFog();
    else if (num == CS_GAMEENDTIME)
        cgs.gameEndTime = std::atoi(str);
    else if (num == CS_MAP_CENTER)
    {
        float mapCenter[3]{};
        sscanf_s(str, "%f %f %f", &mapCenter[0], &mapCenter[1], &mapCenter[2]);
        cgi.setMapCenter(mapCenter);
    }
    else if (num == CS_VOTE_TIME)
        cgs.voteTime = std::atoi(str);
    else if (num == CS_VOTE_STRING)
        CG_UpdateVoteString(str);
    else if (num == CS_VOTE_YES)
        cgs.voteYes = std::atoi(str);
    else if (num == CS_VOTE_NO)
        cgs.voteNo = std::atoi(str);
    else if (num >= CS_CODINFO && num < CS_CODINFO + 320)
        CG_SetDvarsFromConfigStrings();
    else if (num == CS_REDCROSSHAIRS)
        cgs.unknown_298 = std::atoi(str);
    else if (num >= CS_PLAYERINFO && num < CS_PLAYERINFO + STOCK_MAX_CLIENTS)
        CG_ParsePlayerInfos();
    else if (num >= CS_ONLINE_KEYS && num < CS_ONLINE_KEYS + STOCK_MAX_CLIENTS)
        CG_ParsePlayerInfos();
    else if (num == CS_ONLINE_NONCE)
        cgi.setServerNonce(CG_Argv(2));
    else if (num == CS_NORTHYAW)
        CG_SetNorthYaw();
    else if (num == CS_MINIMAP)
        CG_ParseMinimap();
    else if (num == CS_VISIONSET_ALLIES || num == CS_VISIONSET_AXIS)
    {
        const bool axis = cg.bgs.clientinfo[cg.clientNum].team == TEAM_AXIS;
        if (axis == (num == CS_VISIONSET_AXIS))
            CG_VisionSetConfigString_Naked();
    }
    else if (num == CS_VISIONSET_NIGHT)
        CG_VisionSetConfigString_Night();
    else if (num >= CS_MODELS && num < CS_MODELS + MAX_GAME_MODELS)
        cgs.gameModels[num - CS_MODELS] = cgi.registerModel(str);
    else if (num >= CS_EFFECT_NAMES && num < CS_EFFECT_NAMES + MAX_GAME_EFFECTS)
        cgs.fxs[num - CS_EFFECT_NAMES] = cgi.registerEffect(str);
    else if (num >= CS_SHELLSHOCKS && num < CS_SHELLSHOCKS + CG_MAX_SHOCKS)
    {
        if (str[0])
            CG_LoadShellShock(str, &cg_shellshockParms[num - CS_SHELLSHOCKS + 1]);
    }
    else if (num >= CS_SERVER_MATERIALS && num < CS_SERVER_MATERIALS + 128)
    {
        if (str[0])
            CG_RegisterMaterial(str);
    }
    else if (num == CS_ITEMS)
        CG_SetupWeaponDef();
    else if (num >= CS_STATUS_ICONS && num < CS_TAGS)
        CG_RegisterMaterial(str);
    else if (num == CS_WEAPONS)
        CG_RegisterItems(localClientNum);
    else if (num >= CS_CUSTOM_IMPACTS && num < CS_CUSTOM_IMPACTS + MAX_CUSTOM_EFFECTS)
        cgMedia.customEffects[num - CS_CUSTOM_IMPACTS] = cgi.registerEffect(str);
}

// jb_mp_s: 0x1028A8A0
void CG_ClearEntityEffects()
{
    for (centity_t &cent : cg_entities)
    {
        if (cent.nextState.eType != ET_FX && cent.nextState.eType != ET_LOOP_FX)
            continue;
        cent.pose.info.fx.effect = nullptr;
        cent.pose.info.fx.triggerTime = 0;
    }
}

// jb_mp_s: 0x1028C6E0
void CG_MapRestart(int32_t localClientNum, bool savePersist)
{
    if (cgv.cg_showmiss.integer)
        CG_Printf(CON_CHANNEL_CLIENT, "CG_MapRestart\n");
    CG_ClearCenterPrint();
    cg.cursorHintFade = 0;
    cg.lastHealthPulseReset = 1;
    CG_InitLocalEntities();
    cgi.initDynamicEntities(localClientNum);
    cgi.initLights();
    cgi.initEffects(localClientNum);
    CG_ClearEntityEffects();
    CG_VisionSetConfigString_Naked();
    CG_VisionSetConfigString_Night();
    cgi.resetDynamicEntities(localClientNum);
    cgs.voteTime = 0;
    cg.mapRestart = 1;
    cgi.stopSounds(SND_STOP_ALL);
    cg.v_dmg_time = 0;
    std::memset(cg.viewDamage, 0, sizeof(cg.viewDamage));
    cgi.setDvar("cg_thirdPerson", "0");
    cgi.resetStance();
    cgi.resetAds();
    if (!savePersist)
    {
        cgi.closeScriptMenu(localClientNum); // without an answer to the server
        cgi.closeMenusForRestart(localClientNum);
        std::memset(cg.scores, 0, sizeof(cg.scores));
        std::memset(cg.teamScores, 0, sizeof(cg.teamScores));
    }
    if (cgi.isScoreboardMenuOpen())
    {
        cg.showScores = 0;
        cg.scoreFadeTime = cg.time;
    }
    cg.objectiveText[0] = 0;
    if (cgi.connectionState() == 10)
        cgi.closeScoreboard(localClientNum);
}

// Fades a part of the hud in. jb_mp_s: 0x1028AD00
// The DLL has a second set of names, with _mp behind, for when no client is active. The stock files do not have those
// menus.
void CG_MenuShowNotify(int32_t localClientNum, int32_t menuToShow)
{
    switch (menuToShow)
    {
    case MENU_SHOW_HEALTH:
        if (cg.healthFadeTime < cg.time)
        {
            cg.healthFadeTime = cg.time;
            if (cg.time > cg.stanceFadeTime)
            {
                if (!cg.stanceFadeTime)
                    cgi.showHudMenu("stance");
                cg.stanceFadeTime = cg.healthFadeTime;
            }
        }
        break;
    case MENU_SHOW_AMMO:
    case MENU_SHOW_OFFHAND:
        if (cg.ammoFadeTime < cg.time)
        {
            cg.ammoFadeTime = cg.time;
            cgi.showHudMenu("weaponinfo");
            cgi.showHudMenu("weaponinfo_lowdef");
        }
        if (cg.offhandFadeTime < cg.time)
        {
            cg.offhandFadeTime = cg.time;
            cgi.showHudMenu("offhandinfo");
        }
        break;
    case MENU_SHOW_COMPASS:
        if (cg.compassFadeTime < cg.time)
        {
            cg.compassFadeTime = cg.time;
            cgi.showHudMenu("Compass");
        }
        break;
    case MENU_SHOW_STANCE:
        if (cg.stanceFadeTime < cg.time)
        {
            cg.stanceFadeTime = cg.time < cg.healthFadeTime ? cg.healthFadeTime : cg.time;
            cgi.showHudMenu("stance");
        }
        break;
    case MENU_SHOW_SCOREBOARD:
        if (cg.scoreFadeTime < cg.time)
        {
            cg.scoreFadeTime = cg.time;
            cgi.showHudMenu("scoreboard");
        }
        break;
    case MENU_SHOW_SPRINT:
        if (cg.sprintFadeTime < cg.time)
        {
            cg.sprintFadeTime = cg.time;
            cgi.showHudMenu("sprintMeter");
        }
        break;
    default:
        break;
    }
}

// The chat lines: at most 90 characters, broken at a space, each with the colour that was on. jb_mp_s: 0x1028AA50
void CG_AddToTeamChat(const char *text)
{
    const int32_t chatHeight = cgv.cg_chatHeight.integer < TEAM_CHAT_LINES ? cgv.cg_chatHeight.integer : TEAM_CHAT_LINES;
    if (!chatHeight || cgv.cg_chatTime.integer <= 0)
    {
        cgs.teamLastChatPos = 0;
        cgs.teamChatPos = 0;
        return;
    }
    int32_t length = 0;
    char lastColor = '7';
    char *line = cgs.teamChatMsgs[cgs.teamChatPos % chatHeight];
    char *out = line;
    char *lastSpace = nullptr;
    *out = 0;
    while (*text)
    {
        if (length > 89)
        {
            if (lastSpace)
            {
                text -= out - lastSpace;
                ++text;
                out = lastSpace;
            }
            *out = 0;
            cgs.teamChatMsgTimes[cgs.teamChatPos % chatHeight] = cg.time;
            ++cgs.teamChatPos;
            out = cgs.teamChatMsgs[cgs.teamChatPos % chatHeight];
            *out++ = '^';
            *out++ = lastColor;
            length = 0;
            lastSpace = nullptr;
        }
        if (text[0] == '^' && text[1] >= '0' && text[1] <= '9')
        {
            lastColor = text[1];
            *out++ = *text++;
            *out++ = *text++;
            continue;
        }
        if (*text == ' ')
            lastSpace = out;
        *out++ = *text++;
        ++length;
    }
    *out = 0;
    cgs.teamChatMsgTimes[cgs.teamChatPos % chatHeight] = cg.time;
    ++cgs.teamChatPos;
    if (cgs.teamChatPos - cgs.teamLastChatPos > chatHeight)
        cgs.teamLastChatPos = cgs.teamChatPos - chatHeight;
}

// A text from a player: no line breaks and other control characters.
static void CG_RemoveChatEscapeChar(char *text)
{
    char *out = text;
    for (; *text; ++text)
    {
        if (*text != 0x19)
            *out++ = *text;
    }
    *out = 0;
}

static void CG_ChatCommand(const char *messageType)
{
    char text[150];
    CG_CopyString(text, cgi.localizeMessage(CG_Argv(1), messageType));
    CG_RemoveChatEscapeChar(text);
    CG_AddToTeamChat(text);
    CG_Printf(CON_CHANNEL_CLIENT, "%s\n", text);
}

// Keeps a score's place in the list right after it changed: by score, the spectators last. jb_mp_s: 0x1028A8D0
static void CG_SortScore(int32_t index)
{
    auto isBetter = [](const score_t &a, const score_t &b) {
        if (a.team != b.team && (a.team == TEAM_SPECTATOR || b.team == TEAM_SPECTATOR))
            return false;
        return a.score > b.score || (a.score == b.score && a.deaths < b.deaths);
    };
    for (; index > 0 && isBetter(cg.scores[index], cg.scores[index - 1]); --index)
        std::swap(cg.scores[index], cg.scores[index - 1]);
    for (; index < cg.numScores - 1 && isBetter(cg.scores[index + 1], cg.scores[index]); ++index)
        std::swap(cg.scores[index], cg.scores[index + 1]);
}

// "b <count> <axis score> <allies score> <limit>", then 7 numbers for each player. jb_mp_s: 0x1028B830
static void CG_ParseScores()
{
    if (cg.numScores <= 0)
        cg.scoresTop = -1;
    cg.numScores = CG_ArgvInt(1);
    if (cg.numScores > com_playerSlots)
        cg.numScores = com_playerSlots;
    std::memset(cg.teamScores, 0, sizeof(cg.teamScores));
    cg.teamScores[TEAM_AXIS] = CG_ArgvInt(2);
    cg.teamScores[TEAM_ALLIES] = CG_ArgvInt(3);
    cg.scoreLimit = CG_ArgvInt(4);
    std::memset(cg.scores, 0, sizeof(cg.scores));
    std::memset(cg.teamPings, 0, sizeof(cg.teamPings));
    std::memset(cg.teamPlayers, 0, sizeof(cg.teamPlayers));
    for (int32_t i = 0; i < cg.numScores; ++i)
    {
        score_t *score = &cg.scores[i];
        const int32_t arg = 5 + 7 * i;
        score->client = CG_ArgvInt(arg);
        score->score = CG_ArgvInt(arg + 1);
        score->ping = CG_ArgvInt(arg + 2);
        score->deaths = CG_ArgvInt(arg + 3);
        const int32_t statusIcon = CG_ArgvInt(arg + 4);
        score->kills = CG_ArgvInt(arg + 5);
        score->assists = CG_ArgvInt(arg + 6);
        if (score->client < 0 || score->client >= com_playerSlots)
            score->client = 0;
        clientInfo_t *ci = &cg.bgs.clientinfo[score->client];
        if (statusIcon >= 1 && statusIcon <= 8)
            score->hStatusIcon = CG_RegisterMaterial(CG_ConfigString(CS_STATUS_ICONS + statusIcon - 1));
        score->rank = ci->rank;
        score->hRankIcon = cgi.getRankIcon(ci->rank, ci->prestige);
        ci->score = score->score;
        score->team = ci->infoValid ? ci->team : TEAM_FREE;
        ++cg.teamPlayers[score->team];
        cg.teamPings[score->team] += score->ping;
    }
    for (int32_t team = 0; team < 4; ++team)
    {
        cg.teamPings[team] = cg.teamPlayers[team] < 1 || cg.teamPings[team] < 1
            ? 0
            : cg.teamPings[team] / cg.teamPlayers[team];
    }
}

// jb_mp_s: the end of 0x1028BC50, and 0x102897D0
void CG_RequestScores(int32_t localClientNum)
{
    if (cg.scoresRequestTime + 2000 >= cg.time)
        return;
    cg.scoresRequestTime = cg.time;
    cgi.addReliableCommand(localClientNum, "score");
}

// "U <client> <score>". jb_mp_s: 0x1028BC50
static void CG_ParsePlayerScore(int32_t localClientNum)
{
    const int32_t client = CG_ArgvInt(1);
    for (int32_t i = 0; i < cg.numScores; ++i)
    {
        if (cg.scores[i].client != client)
            continue;
        cg.scores[i].score = CG_ArgvInt(2);
        CG_SortScore(i);
        return;
    }
    if (!cg.scoresRequestTime || cg.scoresRequestTime + 10000 < cg.time)
        CG_RequestScores(localClientNum);
}

static int32_t CG_SecondsArgToMsec(int32_t arg)
{
    const int32_t msec = SnapFloatToInt((float)(CG_ArgvFloat(arg) * 1000.0));
    return msec < 0 ? 0 : msec;
}

// jb_mp_s: 0x1028B350
static void CG_DeactivateReverbCmd()
{
    if (cgi.commandArgc() != 3)
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "ERROR: CG_DeactivateReverbCmd called with %i args (should be 3)\n",
            cgi.commandArgc());
        return;
    }
    cgi.deactivateReverb(CG_ArgvInt(1), CG_SecondsArgToMsec(2));
}

// jb_mp_s: 0x1028B560
static void CG_ReverbCmd()
{
    if (cgi.commandArgc() != 6)
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "ERROR: CG_ReverbCmd called with %i args (should be 6)\n", cgi.commandArgc());
        return;
    }
    cgi.setReverb(CG_ArgvInt(1), CG_Argv(2), CG_ArgvFloat(3), CG_ArgvFloat(4), CG_SecondsArgToMsec(5));
}

// jb_mp_s: 0x1028B250
static void CG_SetBusVolCmd()
{
    if (cgi.commandArgc() != 4)
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "ERROR: CG_SetBusVolCmd called with %i args (should be 4)\n",
            cgi.commandArgc());
        return;
    }
    cgi.setBusVolumesFromShock(CG_ArgvInt(1), CG_ArgvInt(2), CG_SecondsArgToMsec(3));
}

// jb_mp_s: 0x1028B190
static void CG_DeactivateBusVolCmd()
{
    if (cgi.commandArgc() != 3)
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "ERROR: CG_DeactivateBusVolCmd called with %i args (should be 3)\n",
            cgi.commandArgc());
        return;
    }
    cgi.deactivateBusVolumes(CG_ArgvInt(1), CG_SecondsArgToMsec(2));
}

// jb_mp_s: 0x1028BCC0
static void CG_LocalSoundCmd()
{
    if (cgi.commandArgc() != 2)
    {
        CG_PrintError(CON_CHANNEL_CLIENT, "ERROR: CG_LocalSound called with %i args (should be 2)\n",
            cgi.commandArgc());
        return;
    }
    const int32_t index = CG_ArgvInt(1);
    if (index < 1 || index > MAX_SOUND_ALIASES)
    {
        CG_PrintError(CON_CHANNEL_CLIENT,
            "ERROR: CG_LocalSound called with index %i (should be in range[1,%i])\n", index, MAX_SOUND_ALIASES);
        return;
    }
    cgi.playSoundByName(cg.nextSnap->ps.clientNum, cg.nextSnap->ps.origin, CG_ConfigString(CS_SOUND_ALIASES + index));
}

// "v <dvar> <value> ...": setClientDvar and setClientDvars. jb_mp_s: 0x1028BED0
static void CG_SetClientDvars()
{
    for (int32_t i = 1; i < cgi.commandArgc(); i += 2)
    {
        char name[150];
        CG_CopyString(name, CG_Argv(i));
        const char *value = CG_Argv(i + 1);
        if (!_stricmp(name, "cg_objectiveText"))
            CG_CopyString(cg.objectiveText, value);
        else if (!_stricmp(name, "cg_drawHud"))
            cg.drawHud = std::atoi(value);
        else if (!_stricmp(name, "g_scriptMainMenu"))
            CG_CopyString(cg.scriptMainMenu, value);
        else
            cgi.setDvar(name, value);
    }
}

static void CG_PhysicsHitCmd(int32_t localClientNum)
{
    const int32_t entnum = (uint16_t)CG_ArgvInt(1);
    const int32_t part = CG_ArgvInt(2);
    const float position[3] = { CG_ArgvFloat(3), CG_ArgvFloat(4), CG_ArgvFloat(5) };
    const float force[3] = { CG_ArgvFloat(6), CG_ArgvFloat(7), CG_ArgvFloat(8) };
    cgi.launchPhysics(localClientNum, entnum, part, position, force);
}

// jb_mp_s: 0x1028C860
static void CG_DeployServerCommand(int32_t localClientNum)
{
    char message[1024];
    const char *command = CG_Argv(0);
    switch (command[0])
    {
    case 0:
        return;
    case 'A': // the DLL reads the number and does nothing with it
        return;
    case 'B':
        CG_MapRestart(localClientNum, false);
        return;
    case 'n':
        CG_MapRestart(localClientNum, true);
        return;
    case 'C':
    {
        const int32_t weapon = CG_ArgvInt(1);
        if (!weapon || cgi.getWeaponDef(weapon)->inventoryType == WEAPINVENTORY_OFFHAND)
            CG_SetEquippedOffHand(localClientNum, weapon);
        return;
    }
    case 'D':
        CG_DeactivateReverbCmd();
        return;
    case 'E':
        CG_SetBusVolCmd();
        return;
    case 'F':
        CG_DeactivateBusVolCmd();
        return;
    case 'G':
        cg.teamScores[TEAM_AXIS] = CG_ArgvInt(1);
        return;
    case 'H':
        cg.teamScores[TEAM_ALLIES] = CG_ArgvInt(1);
        return;
    case 'I':
        CG_MenuShowNotify(localClientNum, CG_ArgvInt(1));
        return;
    case 'K':
        cgi.closeInGameMenu(localClientNum);
        return;
    case 'L':
        // "L <count>", then client, rank and score of each: the skill update of a ranked match.
        for (int32_t i = 0; i < CG_ArgvInt(1); ++i)
            cgi.updatePlayerSkill(CG_ArgvInt(2 + 3 * i), CG_ArgvInt(3 + 3 * i), CG_ArgvInt(4 + 3 * i));
        return;
    case 'M':
        cgi.setStat(localClientNum, CG_ArgvInt(1), CG_ArgvInt(2));
        return;
    case 'N':
        cgi.setPlayerType(localClientNum, CG_ArgvInt(1));
        return;
    case 'O':
        if (!cgi.uploadStats(localClientNum))
        {
            CG_PrintError(CON_CHANNEL_CLIENT, "there was an error uploading player stats for local client %i\n",
                localClientNum);
        }
        return;
    case 'Q':
        CG_Blur(CG_ArgvInt(1), CG_ArgvFloat(2), CG_ArgvInt(3), CG_ArgvInt(4));
        return;
    case 'R':
        cg.cameraEntity[0] = 0;
        cg.cameraEntity[1] = 0;
        cg.cameraEntity[CG_ArgvInt(2) ? 1 : 0] = CG_ArgvInt(1);
        return;
    case 'S':
        cgi.physicsCommand(localClientNum);
        return;
    case 'T':
        CG_CustomCameraServerCommand(localClientNum);
        return;
    case 'U':
        CG_ParsePlayerScore(localClientNum);
        return;
    case 'V':
        cgi.awardAchievement(localClientNum, CG_Argv(1));
        return;
    case 'a':
        CG_SelectWeaponIndex(localClientNum, (uint32_t)CG_ArgvInt(1));
        return;
    case 'b':
        CG_ParseScores();
        return;
    case 'c':
        CG_TranslateHudElemMessage(localClientNum, CG_Argv(1), "announcement message", message, sizeof(message));
        CG_BoldGameMessage(localClientNum, message, 0);
        return;
    case 'd':
        CG_ConfigStringModified(localClientNum);
        return;
    case 'e':
    case 'f':
        CG_TranslateHudElemMessage(localClientNum, CG_Argv(1), "game message", message, sizeof(message));
        CG_GameMessage(localClientNum, message, 0);
        return;
    case 'g':
        CG_TranslateHudElemMessage(localClientNum, CG_Argv(1), "bold game message", message, sizeof(message));
        CG_BoldGameMessage(localClientNum, message, 0);
        return;
    case 'h':
        if (!cgv.cg_teamChatsOnly.enabled)
            CG_ChatCommand("chat message");
        return;
    case 'i':
        CG_ChatCommand("team chat message");
        return;
    case 'j':
        CG_PhysicsHitCmd(localClientNum);
        return;
    case 'k':
        CG_TranslateHudElemMessage(localClientNum, CG_Argv(1), "game message", message, sizeof(message));
        cgi.gameMessage(localClientNum, message, 1);
        return;
    case 'l':
        cg.inputBlockedUntil = CG_ArgvInt(1);
        cg.inputBlockedStart = cg.time;
        return;
    case 'm':
        CG_AbortPhoneMode(localClientNum);
        return;
    case 'o':
        cgi.playMusic(localClientNum, CG_Argv(1), CG_ArgvInt(2), CG_ArgvInt(3));
        return;
    case 'p':
        cgi.stopMusic(CG_ArgvInt(1), CG_ArgvInt(2));
        return;
    case 'q':
        cgi.fadeAllSounds(CG_ArgvFloat(1), CG_ArgvInt(2));
        return;
    case 'r':
        CG_ReverbCmd();
        return;
    case 's':
        CG_LocalSoundCmd();
        return;
    case 't':
        cgi.openScriptMenu(localClientNum);
        return;
    case 'u':
        cgi.closeScriptMenu(localClientNum);
        return;
    case 'v':
        CG_SetClientDvars();
        return;
    default:
        CG_Printf(CON_CHANNEL_CLIENT, "Unknown client game command: %s\n", command);
        if (cgi.commandArgc() > 1)
        {
            CG_Printf(CON_CHANNEL_CLIENT, "Arguments(%i):", cgi.commandArgc() - 1);
            for (int32_t i = 1; i < cgi.commandArgc(); ++i)
                CG_Printf(CON_CHANNEL_CLIENT, " %s", CG_Argv(i));
            CG_Printf(CON_CHANNEL_CLIENT, "\n");
        }
        return;
    }
}

// jb_mp_s: 0x1028D170
void CG_ExecuteNewServerCommands(int32_t localClientNum, int32_t latestSequence)
{
    while (cgs.serverCommandSequence < latestSequence)
    {
        ++cgs.serverCommandSequence;
        if (cgi.beginServerCommand(localClientNum, cgs.serverCommandSequence))
        {
            CG_DeployServerCommand(localClientNum);
            cgi.endServerCommand();
        }
    }
}

} // namespace qos

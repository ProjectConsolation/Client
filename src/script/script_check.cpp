// Offline script checker. It is its own program: it links src/script (without scr_debugger.cpp and
// scr_evaluate.cpp) and universal/q_parse.cpp, and defines what those need from the engine below.
//
//   script_check <folder> [folder...]              compile every .gsc in the first folder and what it includes
//   script_check --run <script> <folder> [...]     compile <script> and run its main()
//   script_check --compile <script> <folder> [...]  compile <script>, print the checksum of its code
//   script_check --selftest                        run the built-in language test
//
// '--settings <developer> <developer_script>' before these sets the two dvars; both are 1 otherwise.
//
// Script and animtree files are looked up in the folders in the given order, by the name they have in the zone.
// Link it with the stack size of the engine (/STACK:8388608): every nested #include needs several KB.
// Exit code: 0 no errors, 1 errors found, 2 wrong usage or the checker itself failed.
#ifdef SUQOS_SCRIPT_CHECK

#define ASSERTIVE_IMPLEMENTATION

#include <universal/q_shared.h>
#include <universal/assertive.h>
#include <universal/com_memory.h>
#include <universal/com_files.h>
#include <qcommon/qcommon.h>
#include <qcommon/threads.h>
#include <win32/win_local.h>

#include "scr_animtree.h"
#include "scr_compiler.h"
#include "scr_host.h"
#include "scr_main.h"
#include "scr_parser.h"
#include "scr_parsetree.h"
#include "scr_stringlist.h"
#include "scr_variable.h"
#include "scr_vm.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#undef GetObject

constexpr int EXIT_OK = 0;
constexpr int EXIT_ERRORS = 1;
constexpr int EXIT_FAILED = 2;

constexpr int SERVER_FPS = 10; // default of sv_fps, jb_mp_s: 0x102F7540
constexpr int FRAME_MSEC = 1000 / SERVER_FPS;
constexpr int MAX_RUN_FRAMES = 36000;

struct SourceFile
{
    std::string name;
    std::string text;
};

static std::vector<std::string> s_folders;
static std::map<std::string, std::unique_ptr<SourceFile>, std::less<>> s_files;

static std::string s_currentScript;
static std::string s_errorFile;
static int s_errorLine;
static std::string s_scriptOutput;
static bool s_reportToParent;
static int s_levelTime;
static int s_developer = 1;
static int s_developerScript = 1;
static bool s_printCompiled; // --compile: animation trees and the checksum

// ---- files ----

static SourceFile *FindSourceFile(const char *name)
{
    const auto known = s_files.find(std::string_view(name));
    if (known != s_files.end())
        return known->second.get();

    std::unique_ptr<SourceFile> file;
    for (const std::string &folder : s_folders)
    {
        std::ifstream stream(folder + "/" + name, std::ios::binary);
        if (!stream)
            continue;
        file = std::make_unique<SourceFile>();
        file->name = name;
        file->text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        break;
    }
    return s_files.emplace(name, std::move(file)).first->second.get();
}

static void AddVirtualFile(const char *name, const char *text)
{
    auto file = std::make_unique<SourceFile>();
    file->name = name;
    file->text = text;
    s_files[name] = std::move(file);
}

// ---- errors ----

static std::string OneLine(std::string text)
{
    for (char &c : text)
    {
        if (c == '\n' || c == '\r' || c == '\t')
            c = ' ';
    }
    while (!text.empty() && text.back() == ' ')
        text.pop_back();
    return text;
}

// "\x15script compile error\n<message>\n<source line>\n(see console for details)\n" -> "<message>"
static std::string ErrorText(std::string text)
{
    if (!text.empty() && text.front() == '\x15')
        text.erase(0, 1);
    constexpr std::string_view header = "script compile error\n";
    if (text.starts_with(header))
    {
        text.erase(0, header.size());
        text.erase((std::min)(text.find('\n'), text.size()));
    }
    return OneLine(std::move(text));
}

[[noreturn]] static void Fail(const std::string &message)
{
    const std::string file = s_errorFile.empty() ? s_currentScript + ".gsc" : s_errorFile;
    fprintf(stdout, "%s%s(%d): error: %s\n", s_reportToParent ? "ERROR " : "", file.c_str(), s_errorLine, message.c_str());
    fflush(stdout);
    fflush(stderr);
    _exit(EXIT_ERRORS);
}

static std::string FormatArgs(const char *fmt, va_list args)
{
    va_list copy;
    va_copy(copy, args);
    const int length = _vscprintf(fmt, copy);
    va_end(copy);
    if (length <= 0)
        return {};
    std::string text(static_cast<size_t>(length) + 1, '\0');
    vsnprintf(text.data(), text.size(), fmt, args);
    text.pop_back();
    return text;
}

// The compiler prints the place of an error as "(file '<name>', line <n>)" before it raises the error.
static void NoteErrorPlace(const char *text)
{
    constexpr std::string_view begin = "(file '";
    if (strncmp(text, begin.data(), begin.size()) != 0)
        return;
    const char *const name = text + begin.size();
    const char *const nameEnd = strchr(name, '\'');
    const char *const line = nameEnd ? strstr(nameEnd, "line ") : nullptr;
    if (!line)
        return;
    s_errorFile.assign(name, nameEnd);
    s_errorLine = atoi(line + 5);
}

// ---- memory ----

static std::unordered_set<void *> s_debugMemory;
static std::vector<std::unique_ptr<uint8_t[]>> s_tempMemory;

// ---- builtins ----

struct BuiltinName
{
    const char *name;
    uint32_t address; // of the handler in jb_mp_s.dll
    bool developerOnly;
};

// jb_mp_s: 0x10553568
constexpr BuiltinName s_functions[] = {
    { "createprintchannel", 0x101A1730, true },
    { "setprintchannel", 0x101A1600, true },
    { "print", 0x101A15B0, true },
    { "println", 0x101A17E0, true },
    { "iprintln", 0x101A82E0, false },
    { "iprintlnbold", 0x101A82C0, false },
    { "print3d", 0x101A1450, true },
    { "line", 0x10199630, true },
    { "sphere", 0x101994F0, true },
    { "logstring", 0x101976E0, false },
    { "getent", 0x10187950, false },
    { "getentarray", 0x10187850, false },
    { "entsearch", 0x10187460, false },
    { "spawn", 0x101A8690, false },
    { "spawnplane", 0x101A8530, false },
    { "spawnturret", 0x101A8200, false },
    { "precacheturret", 0x101A73B0, false },
    { "spawnstruct", 0x10235840, false },
    { "spawnhelicopter", 0x101A8860, false },
    { "assert", 0x101994A0, true },
    { "assertex", 0x101A13E0, true },
    { "assertmsg", 0x101A1380, true },
    { "isdefined", 0x10199450, false },
    { "isstring", 0x10199400, false },
    { "isarray", 0x101993D0, false },
    { "isalive", 0x1019A820, false },
    { "getdvar", 0x101A1340, false },
    { "getdvarint", 0x101A1260, false },
    { "getdvarfloat", 0x101A11E0, false },
    { "getdvarvector", 0x101A12D0, false },
    { "setdvar", 0x101A7580, false },
    { "gettime", 0x10199380, false },
    { "getentbynum", 0x101A11A0, true },
    { "getweaponmodel", 0x101A74C0, false },
    { "getanimlength", 0x1019A750, false },
    { "animhasnotetrack", 0x1019F8B0, false },
    { "getnotetracktimes", 0x1019F870, false },
    { "getbrushmodelcenter", 0x1019F7B0, false },
    { "objective_add", 0x101A7A40, false },
    { "objective_delete", 0x1019A680, false },
    { "objective_state", 0x101A0AB0, false },
    { "objective_icon", 0x101A79C0, false },
    { "objective_position", 0x1019A5A0, false },
    { "objective_onentity", 0x1019A4E0, false },
    { "objective_current", 0x1019A410, false },
    { "fake_objective", 0x101A6D10, false },
    { "missile_createattractorent", 0x10175150, false },
    { "missile_createattractororigin", 0x10174F80, false },
    { "missile_createrepulsorent", 0x10175070, false },
    { "missile_createrepulsororigin", 0x10174E90, false },
    { "missile_deleteattractor", 0x10174E10, false },
    { "bullettrace", 0x101A0480, false },
    { "bullettracepassed", 0x1019A350, false },
    { "sighttracepassed", 0x1019A260, false },
    { "physicstrace", 0x1019F370, false },
    { "playerphysicstrace", 0x1019F260, false },
    { "getmovedelta", 0x1019E3E0, false },
    { "getangledelta", 0x10199E80, false },
    { "getnorthyaw", 0x101A4420, false },
    { "randomint", 0x10199080, false },
    { "randomfloat", 0x10198FE0, false },
    { "randomintrange", 0x10198EF0, false },
    { "randomfloatrange", 0x10198DD0, false },
    { "sin", 0x10198D60, false },
    { "cos", 0x10198CE0, false },
    { "tan", 0x10198BF0, false },
    { "asin", 0x10198B20, false },
    { "acos", 0x10198A50, false },
    { "atan", 0x101989D0, false },
    { "int", 0x101A03E0, false },
    { "abs", 0x10198970, false },
    { "min", 0x101988E0, false },
    { "max", 0x10198850, false },
    { "floor", 0x101987A0, false },
    { "ceil", 0x10198720, false },
    { "sqrt", 0x101986B0, false },
    { "weaponfiretime", 0x101A68F0, false },
    { "isweaponcliponly", 0x101A6880, false },
    { "vectorfromlinetopoint", 0x1019F040, false },
    { "pointonsegmentnearesttopoint", 0x1019EDF0, false },
    { "distance", 0x101985B0, false },
    { "distance2d", 0x101984E0, false },
    { "distancesquared", 0x101983F0, false },
    { "length", 0x10198360, false },
    { "lengthsquared", 0x101982D0, false },
    { "closer", 0x10198150, false },
    { "vectordot", 0x101980A0, false },
    { "vectornormalize", 0x1019ECD0, false },
    { "vectortoangles", 0x1019EC60, false },
    { "vectorlerp", 0x1019EB50, false },
    { "anglestoup", 0x1019E9E0, false },
    { "anglestoright", 0x1019E860, false },
    { "anglestoforward", 0x1019E770, false },
    { "combineangles", 0x1019E4E0, false },
    { "issubstr", 0x101A0350, false },
    { "getsubstr", 0x101A0200, false },
    { "tolower", 0x101A0130, false },
    { "strtok", 0x1019FF90, false },
    { "setblur", 0x1019A140, false },
    { "musicplay", 0x1019FE90, false },
    { "musicstop", 0x1019A060, false },
    { "soundfade", 0x10198020, false },
    { "precachemodel", 0x101A4610, false },
    { "precacheshellshock", 0x101A66D0, false },
    { "precacheitem", 0x101A78E0, false },
    { "precacheallbuyableitems", 0x101A77D0, false },
    { "precacheshader", 0x101A6620, false },
    { "precachestring", 0x101A65B0, false },
    { "precacherumble", 0x10197590, false },
    { "loadfx", 0x101A64A0, false },
    { "playfx", 0x101A6230, false },
    { "playfxontag", 0x101A4020, false },
    { "playloopedfx", 0x101A5EE0, false },
    { "spawnfx", 0x101A5C10, false },
    { "triggerfx", 0x10199D80, false },
    { "setfxtintcolor", 0x10199CA0, false },
    { "setfxtintalpha", 0x10199BE0, false },
    { "physicsexplosionsphere", 0x101A3EC0, false },
    { "physicsexplosioncylinder", 0x101A3A10, false },
    { "physicsjolt", 0x101A3D20, false },
    { "physicsjitter", 0x101A3B70, false },
    { "setexpfog", 0x101A5A40, false },
    { "grenadeexplosioneffect", 0x101A44C0, false },
    { "radiusdamage", 0x101A8820, false },
    { "setplayerignoreradiusdamage", 0x10198010, false },
    { "getnumparts", 0x1019FD80, false },
    { "getpartname", 0x1019FC90, false },
    { "earthquake", 0x101A2FA0, false },
    { "newhudelem", 0x1015C030, false },
    { "newclienthudelem", 0x1015BF60, false },
    { "newteamhudelem", 0x1015BE70, false },
    { "resettimeout", 0x10234C20, false },
    { "weaponclipsize", 0x101A6BA0, false },
    { "weaponissemiauto", 0x101A6B30, false },
    { "weaponisboltaction", 0x101A6AC0, false },
    { "weapontype", 0x101A6A50, false },
    { "weaponclass", 0x101A69E0, false },
    { "weaponinventorytype", 0x101A6810, false },
    { "weaponstartammo", 0x101A6770, false },
    { "isremovedentity", 0x10197D20, false },
    { "isplayer", 0x10199B60, false },
    { "isplayernumber", 0x10197CC0, false },
    { "setwinningplayer", 0x101A3290, false },
    { "setwinningteam", 0x101A3160, false },
    { "announcement", 0x101A59D0, false },
    { "clientannouncement", 0x101A5950, false },
    { "getteamscore", 0x1019E340, false },
    { "setteamscore", 0x1019E2A0, false },
    { "setclientnamemode", 0x1019E260, false },
    { "updateclientnames", 0x101A5860, false },
    { "getteamplayersalive", 0x1019E180, false },
    { "objective_team", 0x1019F480, false },
    { "logprint", 0x101A09A0, false },
    { "worldentnumber", 0x10199340, false },
    { "obituary", 0x101A6C10, false },
    { "positionwouldtelefrag", 0x10199170, false },
    { "getstarttime", 0x10199120, false },
    { "precachemenu", 0x101A4FD0, false },
    { "precachestatusicon", 0x101A4CE0, false },
    { "precacheheadicon", 0x101A4A40, false },
    { "precachelocationselector", 0x101A47A0, false },
    { "map_restart", 0x10197C40, false },
    { "exitlevel", 0x101A21C0, false },
    { "addtestclient", 0x101A87C0, false },
    { "makedvarserverinfo", 0x101A5740, false },
    { "setarchive", 0x10197530, false },
    { "allclientsprint", 0x1019FBB0, false },
    { "clientprint", 0x1019FAB0, false },
    { "mapexists", 0x1019FB90, false },
    { "isvalidgametype", 0x1019FB20, false },
    { "matchend", 0x101974F0, false },
    { "setplayerteamrank", 0x101999B0, false },
    { "sendranks", 0x10197A30, false },
    { "endparty", 0x101974E0, false },
    { "setteamradar", 0x1019DAA0, false },
    { "getteamradar", 0x1019D9F0, false },
    { "getassignedteam", 0x101998D0, false },
    { "enablevoicepipe", 0x10199820, false },
    { "disablevoicepipe", 0x10199770, false },
    { "setvotestring", 0x101A2C80, false },
    { "setvotetime", 0x101A2C20, false },
    { "setvoteyescount", 0x101A2BE0, false },
    { "setvotenocount", 0x101A2BB0, false },
    { "openfile", 0x10197580, true },
    { "closefile", 0x10197570, true },
    { "fprintln", 0x10197750, true },
    { "fprintfields", 0x10197740, true },
    { "freadln", 0x10197550, true },
    { "fgetarg", 0x10197540, true },
    { "kick", 0x10197C10, false },
    { "ban", 0x10197BE0, false },
    { "map", 0x1019FC00, false },
    { "playrumbleonposition", 0x10197520, false },
    { "playrumblelooponposition", 0x10197510, false },
    { "stopallrumbles", 0x10197500, false },
    { "soundexists", 0x101A0D60, false },
    { "issplitscreen", 0x10197BD0, false },
    { "setminimap", 0x101A2950, false },
    { "setmapcenter", 0x101A5680, false },
    { "getarraykeys", 0x1019FA40, false },
    { "searchforonlinegames", 0x10197900, false },
    { "quitlobby", 0x101978F0, false },
    { "quitparty", 0x101978E0, false },
    { "startparty", 0x101978D0, false },
    { "startprivatematch", 0x101978C0, false },
    { "visionsetnaked", 0x101A3740, false },
    { "visionsetallied", 0x101A3670, false },
    { "visionsetaxis", 0x101A35A0, false },
    { "visionsetnight", 0x101A34D0, false },
    { "visionsetdarkness", 0x101A3400, false },
    { "visionsetsecondary", 0x101A3350, false },
    { "tablelookup", 0x1019FDF0, false },
    { "stringtofloat", 0x1019F9D0, false },
    { "setwatersplashfx", 0x101A2910, false },
    { "setwaterfootsplashfx", 0x101A28D0, false },
    { "setwaterwadeidlefx", 0x101A2890, false },
    { "setwaterwadefx", 0x101A2850, false },
    { "getgameweaponnameforloadoutnum", 0x1019D8E0, false },
    { "dynent_startphysics", 0x104585E0, false },
    { "dynent_stopphysics", 0x104585A0, false },
    { "dynent_addforce", 0x10458520, false },
    { "dynent_changegravitydir", 0x104584A0, false },
    { "dynent_changegravityscale", 0x10458440, false },
    { "dynent_removeconstraint", 0x104583E0, false },
    { "dynent_removeallconstraints", 0x104583A0, false },
    { "dynent_reattachstaticconstraint", 0x10458340, false },
    { "dynent_createdynamicpointconstraint", 0x104582B0, false },
    { "dynent_createdynamicdistanceconstraint", 0x10458210, false },
    { "dynent_createdynamichingeconstraint", 0x10458130, false },
    { "dynent_createdynamicentitypointconstraint", 0x10458090, false },
    { "dynent_createdynamicentitydistanceconstraint", 0x10457FE0, false },
    { "dynent_createdynamicentityhingeconstraint", 0x10457F00, false },
    { "dynent_linkdynamicconstrainttoentity", 0x10457E90, false },
    { "phys_changedefaultgravitydir", 0x10457E00, false },
    { "phys_changedefaultgravityscale", 0x10457D90, false },
};

// jb_mp_s: 0x104B21B0, 0x104B2710, 0x104B20C0, 0x104B25E0, 0x10554078, in the order of the lookup (0x101976F0)
constexpr BuiltinName s_methods[] = {
    { "giveweapon", 0x10161E20, false },
    { "takeweapon", 0x101615E0, false },
    { "returnweapon", 0x10161A80, false },
    { "takeallweapons", 0x101619A0, false },
    { "takeweaponsandphone", 0x1015E130, false },
    { "getcurrentweapon", 0x1015E8A0, false },
    { "getcurrentoffhand", 0x1015E820, false },
    { "hasweapon", 0x1015F470, false },
    { "switchtoweapon", 0x101614A0, false },
    { "switchtooffhand", 0x10161360, false },
    { "givestartammo", 0x10161D60, false },
    { "givemaxammo", 0x10161B60, false },
    { "getfractionstartammo", 0x10161200, false },
    { "getfractionmaxammo", 0x10161090, false },
    { "setorigin", 0x1015E000, false },
    { "getvelocity", 0x1015E7B0, false },
    { "setplayerangles", 0x1015DF80, false },
    { "getplayerangles", 0x1015E740, false },
    { "usebuttonpressed", 0x1015DF00, false },
    { "jumpbuttonpressed", 0x1015DE50, false },
    { "attackbuttonpressed", 0x1015DDD0, false },
    { "meleebuttonpressed", 0x1015DD50, false },
    { "fragbuttonpressed", 0x1015DCD0, false },
    { "secondaryoffhandbuttonpressed", 0x1015DC50, false },
    { "playerads", 0x1015DBB0, false },
    { "isonground", 0x1015DB30, false },
    { "isincover", 0x1015DAB0, false },
    { "pingplayer", 0x1015DA30, false },
    { "setviewmodel", 0x10160180, false },
    { "getviewmodel", 0x1015D9C0, false },
    { "beginlocationselection", 0x1015F9C0, false },
    { "endlocationselection", 0x1015D110, false },
    { "buttonpressed", 0x1015D060, false },
    { "sayall", 0x1015FBC0, false },
    { "sayteam", 0x1015FB10, false },
    { "showscoreboard", 0x1015E260, false },
    { "setspawnweapon", 0x10161840, false },
    { "dropitem", 0x10161720, false },
    { "finishplayerdamage", 0x10160830, false },
    { "suicide", 0x10161690, false },
    { "openmenu", 0x101600C0, false },
    { "openmenunomouse", 0x10160000, false },
    { "closemenu", 0x1015D960, false },
    { "closeingamemenu", 0x1015D900, false },
    { "spinin", 0x1015D030, false },
    { "setcamera", 0x1015CF70, false },
    { "freezecontrols", 0x1015D780, false },
    { "disableweapons", 0x1015D710, false },
    { "enableweapons", 0x1015D6A0, false },
    { "setreverb", 0x1015F050, false },
    { "deactivatereverb", 0x1015E630, false },
    { "setbusvolumes", 0x1015FC70, false },
    { "deactivatebusvolumes", 0x1015E4E0, false },
    { "setweaponammoclip", 0x10160740, false },
    { "setweaponammostock", 0x10160630, false },
    { "getweaponammoclip", 0x10160570, false },
    { "getweaponammostock", 0x10160490, false },
    { "anyammoforweaponmodes", 0x10160380, false },
    { "iprintln", 0x10160320, false },
    { "iprintlnbold", 0x101602C0, false },
    { "spawn", 0x10161CE0, false },
    { "setentertime", 0x1015D8A0, false },
    { "cloneplayer", 0x1015F550, false },
    { "setclientdvar", 0x1015FE20, false },
    { "setclientdvars", 0x1015F1F0, false },
    { "islookingat", 0x1015E1C0, false },
    { "playlocalsound", 0x10160240, false },
    { "istalking", 0x1015D7E0, false },
    { "allowspectateteam", 0x1015E410, false },
    { "getguid", 0x1015D430, false },
    { "allowads", 0x1015F900, false },
    { "setspreadoverride", 0x1015D5C0, false },
    { "resetspreadoverride", 0x1015D510, false },
    { "setactionslot", 0x1015ECC0, false },
    { "getweaponslist", 0x1015E370, false },
    { "getweaponslistprimaries", 0x1015E2C0, false },
    { "setplayertype", 0x1015D250, false },
    { "getplayertype", 0x1015D360, false },
    { "setanimscriptevent", 0x1015EF90, false },
    { "clearanimscriptevent", 0x1015D190, false },
    { "setperk", 0x1015EC20, false },
    { "hasperk", 0x1015EB10, false },
    { "clearperks", 0x1015D0A0, false },
    { "unsetperk", 0x1015EA30, false },
    { "giveachievement", 0x1015E920, false },
    { "moveto", 0x10180D50, false },
    { "movex", 0x10180E60, false },
    { "movey", 0x10180E50, false },
    { "movez", 0x10180E40, false },
    { "movegravity", 0x101805E0, false },
    { "rotateto", 0x10180AE0, false },
    { "rotatepitch", 0x10180E30, false },
    { "rotateyaw", 0x10180E20, false },
    { "rotateroll", 0x10180E10, false },
    { "devaddpitch", 0x1017EFA0, false },
    { "devaddyaw", 0x1017EF90, false },
    { "devaddroll", 0x1017EF80, false },
    { "vibrate", 0x101802E0, false },
    { "rotatevelocity", 0x10180910, false },
    { "solid", 0x10180080, false },
    { "notsolid", 0x1017FFD0, false },
    { "setcandamage", 0x10180250, false },
    { "physicslaunch", 0x10180150, false },
    { "setconveyor", 0x10180740, false },
    { "settext", 0x1015C930, false },
    { "clearalltextafterhudelem", 0x1015C500, false },
    { "setplayernamestring", 0x1015B990, false },
    { "setmapnamestring", 0x1015C380, false },
    { "setgametypestring", 0x1015C430, false },
    { "setshader", 0x1015C810, false },
    { "settimer", 0x1015BAA0, false },
    { "settimerup", 0x1015BA80, false },
    { "settenthstimer", 0x1015BA60, false },
    { "settenthstimerup", 0x1015BA40, false },
    { "setclock", 0x1015CA80, false },
    { "setclockup", 0x1015CA60, false },
    { "setvalue", 0x1015B7E0, false },
    { "setwaypoint", 0x1015B7A0, false },
    { "fadeovertime", 0x1015B670, false },
    { "scaleovertime", 0x1015B500, false },
    { "moveovertime", 0x1015B3D0, false },
    { "reset", 0x1015B3A0, false },
    { "destroy", 0x1015C230, false },
    { "setpulsefx", 0x1015AD80, false },
    { "freehelicopter", 0x10170E90, false },
    { "setspeed", 0x101848D0, false },
    { "getspeed", 0x10184850, false },
    { "getspeedmph", 0x101847C0, false },
    { "resumespeed", 0x10184720, false },
    { "setyawspeed", 0x101845C0, false },
    { "setmaxpitchroll", 0x101844A0, false },
    { "setturningability", 0x10184410, false },
    { "setairresistance", 0x10184450, false },
    { "sethoverparams", 0x101843A0, false },
    { "setneargoalnotifydist", 0x10184360, false },
    { "setvehgoalpos", 0x10184270, false },
    { "setgoalyaw", 0x10184220, false },
    { "cleargoalyaw", 0x101841E0, false },
    { "settargetyaw", 0x10184190, false },
    { "cleartargetyaw", 0x10184150, false },
    { "setlookatent", 0x10183D90, false },
    { "clearlookatent", 0x10183D40, false },
    { "setvehweapon", 0x10184A40, false },
    { "fireweapon", 0x10186100, false },
    { "setturrettargetvec", 0x10184020, false },
    { "setturrettargetent", 0x10183F30, false },
    { "clearturrettarget", 0x10183EB0, false },
    { "setvehicleteam", 0x10184AB0, false },
    { "setdamagestage", 0x10170E40, false },
    { "attach", 0x101A80A0, false },
    { "detach", 0x101A7F20, false },
    { "detachall", 0x101A7EE0, false },
    { "getattachsize", 0x1019CEE0, false },
    { "getattachmodelname", 0x1019CE40, false },
    { "getattachtagname", 0x1019CDA0, false },
    { "getattachignorecollision", 0x1019CCC0, false },
    { "getammocount", 0x101A7430, false },
    { "getclanid", 0x1019F940, false },
    { "getclanname", 0x1019F930, false },
    { "hidepart", 0x101A0FD0, false },
    { "showpart", 0x101A0DF0, false },
    { "showallparts", 0x1019CBF0, false },
    { "linkto", 0x101A1F20, false },
    { "unlink", 0x1019D860, false },
    { "enablelinkto", 0x1019CB30, false },
    { "setbroadcast", 0x1019CAE0, false },
    { "setnobaseline", 0x1019CAA0, false },
    { "getorigin", 0x1019F670, false },
    { "getplayervelocity", 0x1019F5F0, false },
    { "geteye", 0x1019F570, false },
    { "useby", 0x101A1950, false },
    { "setstablemissile", 0x1019C030, false },
    { "istouching", 0x1019C830, false },
    { "noactivatemsgtime", 0x1019C7E0, false },
    { "playsound", 0x101A7E80, false },
    { "playsoundasmaster", 0x101A7270, false },
    { "playsoundtoteam", 0x101A7D40, false },
    { "playsoundtoplayer", 0x101A7CD0, false },
    { "playloopsound", 0x101A7170, false },
    { "playloopsoundtoplayer", 0x101A7000, false },
    { "stoploopsound", 0x1019C6F0, false },
    { "stoploopsoundtoplayer", 0x1019C560, false },
    { "playrumbleonentity", 0x10197660, false },
    { "playrumblelooponentity", 0x10197650, false },
    { "stoprumble", 0x10197640, false },
    { "delete", 0x101A1880, false },
    { "setblinkrate", 0x1019C4D0, false },
    { "setmodel", 0x101A7C00, false },
    { "getnormalhealth", 0x1019C400, false },
    { "setnormalhealth", 0x1019C2F0, false },
    { "show", 0x1019C2B0, false },
    { "hide", 0x1019C260, false },
    { "laseron", 0x1019C220, false },
    { "laseroff", 0x1019C1E0, false },
    { "showtoplayer", 0x1019C150, false },
    { "setcontents", 0x1019C0C0, false },
    { "setcursorhint", 0x101A0BF0, false },
    { "sethintstring", 0x101A6E90, false },
    { "setbondawareness", 0x1019BFE0, false },
    { "usetriggerrequirelookat", 0x1019BF60, false },
    { "shellshock", 0x101A2D00, false },
    { "gettagorigin", 0x101A23C0, false },
    { "gettagangles", 0x101A2360, false },
    { "stopshellshock", 0x1019D5E0, false },
    { "setdepthoffield", 0x1019D250, false },
    { "viewkick", 0x1019D0E0, false },
    { "localtoworldcoords", 0x1019E000, false },
    { "worldtolocalcoords", 0x1019DC70, false },
    { "setrightarc", 0x1019BB40, false },
    { "setleftarc", 0x1019BAB0, false },
    { "settoparc", 0x1019BA10, false },
    { "setbottomarc", 0x1019B980, false },
    { "radiusdamage", 0x101A87E0, false },
    { "detonate", 0x101A8300, false },
    { "damageconetrace", 0x101A24F0, false },
    { "sightconetrace", 0x101A24D0, false },
    { "getentitynumber", 0x1019BEF0, false },
    { "enablegrenadetouchdamage", 0x1019BE70, false },
    { "disablegrenadetouchdamage", 0x1019BDF0, false },
    { "enablegrenadebounce", 0x1019BDB0, false },
    { "disablegrenadebounce", 0x1019BD70, false },
    { "enableaimassist", 0x1019BC60, false },
    { "disableaimassist", 0x1019BBE0, false },
    { "placespawnpoint", 0x1019B680, false },
    { "updatescores", 0x1019B600, false },
    { "setteamfortrigger", 0x1019DB30, false },
    { "clientclaimtrigger", 0x1019B030, false },
    { "clientreleasetrigger", 0x1019AF30, false },
    { "releaseclaimedtrigger", 0x1019AE90, false },
    { "getstat", 0x1019B290, false },
    { "setstat", 0x1019B140, false },
    { "sendleaderboards", 0x1019B3D0, false },
    { "setlbstatmapping", 0x1019B460, false },
    { "setmovespeedscale", 0x1019D7E0, false },
    { "logstring", 0x101976D0, false },
    { "playeranimscriptevent", 0x1019F6E0, false },
    { "playersetforcecover", 0x1019D740, false },
    { "isblindaiming", 0x1019D6D0, false },
    { "missile_settarget", 0x1019BCE0, false },
    { "startragdoll", 0x1019AB70, false },
    { "isragdoll", 0x1019AB00, false },
    { "getcorpseanim", 0x1019A9B0, false },
    { "setuseable", 0x1019AA70, false },
    { "gettargetanim", 0x1019D980, false },
    { "getselfanim", 0x1019D910, false },
    { "hasperkrevive", 0x1019D850, false },
    { "hasperkselfrevive", 0x1019D840, false },
    { "hasperkproxmine", 0x1019D830, false },
    { "hasperkextrafrags", 0x1019D820, false },
    { "hasperkextraspecial", 0x1019D810, false },
    { "itemweaponsetammo", 0x101A0800, false },
    { "customcamera_push", 0x1018C500, false },
    { "customcamera_pop", 0x1018BA90, false },
    { "customcamera_checkcollisions", 0x1018B130, false },
    { "customcamera_freeze", 0x1018BA80, false },
    { "customcamera_unfreeze", 0x1018BA70, false },
    { "customcamera_change", 0x1018C4F0, false },
    { "customcamera_setdof", 0x1018BA60, false },
    { "customcamera_setfov", 0x1018BA50, false },
    { "securitycustomcamera_push", 0x1018C4E0, false },
    { "securitycustomcamera_pop", 0x1018BA40, false },
    { "securitycustomcamera_change", 0x1018C4D0, false },
    { "securitycustomcamera_setdof", 0x1018BA30, false },
    { "securitycustomcamera_setfov", 0x1018BA20, false },
};

static void NotAvailable(const BuiltinName &builtin)
{
    Scr_Error(va("builtin '%s' (0x%08X) is not available in the script checker", builtin.name, builtin.address));
}

// One handler for each name, because the compiler stores handlers and not names.
template <size_t Index>
static void FunctionNotAvailable()
{
    NotAvailable(s_functions[Index]);
}

template <size_t Index>
static void MethodNotAvailable(scr_entref_t)
{
    NotAvailable(s_methods[Index]);
}

using FunctionHandler = void(__cdecl *)();
using MethodHandler = void(__cdecl *)(scr_entref_t);

template <size_t... Index>
constexpr std::array<FunctionHandler, sizeof...(Index)> MakeFunctionHandlers(std::index_sequence<Index...>)
{
    return { FunctionNotAvailable<Index>... };
}

template <size_t... Index>
constexpr std::array<MethodHandler, sizeof...(Index)> MakeMethodHandlers(std::index_sequence<Index...>)
{
    return { MethodNotAvailable<Index>... };
}

const auto s_functionHandlers = MakeFunctionHandlers(std::make_index_sequence<std::size(s_functions)>());
const auto s_methodHandlers = MakeMethodHandlers(std::make_index_sequence<std::size(s_methods)>());

static void WriteScriptOutput(const char *text)
{
    s_scriptOutput += text;
    fputs(text, stdout);
}

// jb_mp_s: 0x101A15B0
static void Check_Print()
{
    const uint32_t count = Scr_GetNumParam();
    for (uint32_t i = 0; i < count; ++i)
        WriteScriptOutput(Scr_GetDebugString(i));
}

// jb_mp_s: 0x101A17E0
static void Check_PrintLn()
{
    Check_Print();
    WriteScriptOutput("\n");
}

// jb_mp_s: 0x101994A0
static void Check_Assert()
{
    if (!Scr_GetInt(0))
        Scr_Error("assert fail");
}

// jb_mp_s: 0x101A13E0
static void Check_AssertEx()
{
    if (!Scr_GetInt(0))
        Scr_Error(va("assert fail: %s", Scr_GetString(1)));
}

// jb_mp_s: 0x101A1380
static void Check_AssertMsg()
{
    Scr_Error(va("assert fail: %s", Scr_GetString(0)));
}

// jb_mp_s: 0x10199450
static void Check_IsDefined()
{
    const int type = Scr_GetType(0);
    if (type != VAR_POINTER)
    {
        Scr_AddInt(type != VAR_UNDEFINED);
        return;
    }
    const uint32_t pointerType = Scr_GetPointerType(0);
    Scr_AddInt(pointerType < FIRST_DEAD_OBJECT && pointerType != VAR_DEAD_ENTITY);
}

// jb_mp_s: 0x10199400
static void Check_IsString()
{
    Scr_AddInt(Scr_GetType(0) == VAR_STRING);
}

// jb_mp_s: 0x101993D0
static void Check_IsArray()
{
    Scr_AddInt(Scr_GetType(0) == VAR_POINTER && Scr_GetPointerType(0) == VAR_ARRAY);
}

static void Check_Int()
{
    switch (Scr_GetType(0))
    {
    case VAR_STRING:
        Scr_AddInt(atoi(Scr_GetString(0)));
        break;
    case VAR_FLOAT:
        Scr_AddInt(static_cast<int>(Scr_GetFloat(0)));
        break;
    case VAR_INTEGER:
        Scr_AddInt(Scr_GetInt(0));
        break;
    default:
        Scr_ParamError(0, va("cannot cast %s to int", Scr_GetTypeName(0)));
        break;
    }
}

static void Check_GetTime()
{
    Scr_AddInt(s_levelTime);
}

static void Check_GetArrayKeys()
{
    if (Scr_GetPointerType(0) != VAR_ARRAY)
        Scr_ParamError(0, va("Parameter (%s) must be an array", Scr_GetTypeName(0)));
    Scr_AddArrayKeys(Scr_GetObject(0));
}

struct AvailableFunction
{
    const char *name;
    FunctionHandler handler;
};

constexpr AvailableFunction s_availableFunctions[] = {
    { "print", Check_Print },
    { "println", Check_PrintLn },
    { "assert", Check_Assert },
    { "assertex", Check_AssertEx },
    { "assertmsg", Check_AssertMsg },
    { "isdefined", Check_IsDefined },
    { "isstring", Check_IsString },
    { "isarray", Check_IsArray },
    { "int", Check_Int },
    { "gettime", Check_GetTime },
    { "getarraykeys", Check_GetArrayKeys },
    { "spawnstruct", Scr_AddStruct },
};

// ---- engine session ----

static void *__cdecl AllocAnimTree(int size)
{
    return calloc(1, static_cast<size_t>(size));
}

static void ConnectHost();

static void StartScriptEngine()
{
    ConnectHost();
    SL_Init();
    Scr_InitProgramHunkUser();
    Scr_InitAllocNodeUser();
    Scr_InitVariables();
    Scr_Init();
    Scr_Settings(s_developer, s_developerScript, 0);
    SL_GetString("origin", 0); // the game does this with all its names
}

// Compiles the script and everything it needs. Does not return when there is an error.
static int CompileScript(const std::string &script)
{
    s_currentScript = script;
    Scr_BeginLoadScripts();
    if (!Scr_LoadScript(script.c_str()))
        Fail("could not find script '" + script + "'");
    const int mainHandle = Scr_GetFunctionHandle(script.c_str(), "main");
    Scr_PostCompileScripts();
    Scr_EndLoadScripts();
    Scr_PrecacheAnimTrees(AllocAnimTree, 1);
    Scr_EndLoadAnimTrees();
    return mainHandle;
}

// The order of a server frame, jb_mp_s: 0x101AC360.
static void RunScript(const std::string &script)
{
    StartScriptEngine();
    const int mainHandle = CompileScript(script);
    if (!mainHandle)
        Fail("the script has no function 'main'");

    Scr_InitSystem(1);
    Scr_SetLoading(0);
    Scr_AllocGameVariable();
    Scr_FreeThread(Scr_ExecThread(mainHandle, 0));

    int frame = 0;
    do
    {
        Scr_RunCurrentThreads();
        Scr_IncTime();
        s_levelTime += FRAME_MSEC;
    } while (FindFirstSibling(scrVarPub.timeArrayId) && ++frame < MAX_RUN_FRAMES);

    if (frame == MAX_RUN_FRAMES)
        fprintf(stderr, "stopped after %d frames\n", frame);
    Scr_ShutdownSystem(1);
}

// ---- language test ----

constexpr const char *SELFTEST_SCRIPT = "script_check_selftest";

constexpr const char *SELFTEST_SOURCE = R"gsc(
main()
{
	level.start = gettime();
	arithmetic();
	strings();
	arrays();
	flow();
	errors();
	waits();
	frame_end();
	notifies();
	println( "done" );
}

arithmetic()
{
	a = 7;
	b = 2;
	println( a / b );
	println( a % b );
	println( a + b * 3 );
	println( -1 * a );
	println( a << b );
	println( a & 3 );
	println( a | 8 );
	println( a ^ 2 );
	println( ~a );
	println( !a );
	println( a == 7.0 );
	println( 1.5 + a );
	println( int( 3.9 ), " ", int( -3.9 ), " ", int( "12" ) + 1 );
	a++;
	b--;
	a += b;
	println( a );
}

strings()
{
	s = "hello";
	println( s.size );
	println( s[ 1 ] );
	println( s == "hello" );
	println( "n" + 1 + " " + 2.5 );
	v = ( 1, 2, 3 );
	println( v[ 2 ] );
	println( v + ( 1, 1.5, 1 ) );
}

print_keys( list )
{
	keys = getarraykeys( list );
	text = "";
	for ( i = 0; i < keys.size; i++ )
		text = text + keys[ i ] + " ";
	println( text );
}

arrays()
{
	a = [];
	a[ "one" ] = 1;
	a[ "two" ] = 2;
	a[ 3 ] = "x";
	println( a.size );
	print_keys( a );
	b = a;
	b[ "four" ] = 4;
	println( a.size, " ", b.size );
	print_keys( b );
	a[ "one" ] = undefined;
	println( a.size, " ", isdefined( a[ "one" ] ) );
	s = spawnstruct();
	t = s;
	t.x = 1;
	t.x++;
	println( s.x );
	println( isarray( a ), isarray( s ), isstring( "s" ) );
}

add( a, b )
{
	return a + b;
}

flow()
{
	for ( i = 0; i < 5; i++ )
	{
		if ( i == 1 )
			continue;
		if ( i == 3 )
			break;
		switch ( i )
		{
			case 0:
				println( "zero" );
			case 1:
				println( "falls through" );
				break;
			default:
				println( "default" );
				break;
		}
	}
	switch ( "b" )
	{
		case "a":
			println( "wrong" );
			break;
		case "b":
			println( "b" );
			break;
	}
	f = ::add;
	println( [[ f ]]( 2, 3 ) );
	println( isdefined( level.nothing ) );
	if ( false && level.nothing.x )
		println( "wrong" );
}

errors()
{
	y = level.nothing + 1;
	println( isdefined( y ) );
}

later( name, time )
{
	wait time;
	println( name, " ", gettime() - level.start );
}

waits()
{
	level thread later( "one", 0.1 );
	level thread later( "two", 0.1 );
	level thread later( "half", 0.05 );
	level thread later( "next", 0.16 );
	wait 0.3;
	println( gettime() - level.start );
}

at_end( name )
{
	waittillframeend;
	println( name );
}

frame_end()
{
	level thread at_end( "end a" );
	level thread at_end( "end b" );
	wait 0;
	println( "main" );
	wait 0.1;
}

waiter( name )
{
	level waittill( "go", a, b );
	println( name, " ", a, " ", b );
}

ender()
{
	level endon( "go" );
	level waittill( "never" );
	println( "wrong" );
}

matcher()
{
	level waittillmatch( "note", "end" );
	println( "matched" );
}

notifies()
{
	level thread waiter( "w1" );
	level thread waiter( "w2" );
	level thread ender();
	level notify( "go", 5, "x" );
	level notify( "never" );
	println( "after notify" );
	wait 0.1;
	level thread matcher();
	level notify( "note", "start" );
	wait 0.1;
	println( "not yet" );
	level notify( "note", "end" );
	wait 0.1;
}
)gsc";

constexpr const char *SELFTEST_EXPECTED =
    // arithmetic
    "3.5\n1\n13\n-7\n28\n3\n15\n5\n-8\n0\n1\n8.5\n3 -3 13\n9\n"
    // strings
    "5\ne\n1\nn1 2.5\n3\n(2, 3.5, 4)\n"
    // arrays: newest key first, and a copy has the reverse order
    "3\n3 two one \n3 4\nfour one two 3 \n2 0\n2\n101\n"
    // flow
    "zero\nfalls through\ndefault\nb\n5\n0\n"
    // a runtime error leaves undefined and the thread goes on
    "0\n"
    // waits: newest thread first
    "half 100\ntwo 100\none 100\nnext 200\n300\n"
    // waittillframeend goes behind everything of the frame
    "main\nend a\nend b\n"
    // notify
    "after notify\nw2 5 x\nw1 5 x\nnot yet\nmatched\n"
    "done\n";

static int RunSelfTest()
{
    AddVirtualFile("script_check_selftest.gsc", SELFTEST_SOURCE);
    printf("(one script runtime error is part of the test)\n");
    RunScript(SELFTEST_SCRIPT);

    if (s_scriptOutput == SELFTEST_EXPECTED)
    {
        printf("selftest: ok\n");
        return EXIT_OK;
    }

    const std::string expected = SELFTEST_EXPECTED;
    size_t gotPos = 0;
    size_t wantPos = 0;
    int line = 1;
    while (gotPos < s_scriptOutput.size() || wantPos < expected.size())
    {
        const size_t gotEnd = (std::min)(s_scriptOutput.find('\n', gotPos), s_scriptOutput.size());
        const size_t wantEnd = (std::min)(expected.find('\n', wantPos), expected.size());
        const std::string got = s_scriptOutput.substr(gotPos, gotEnd - gotPos);
        const std::string want = expected.substr(wantPos, wantEnd - wantPos);
        if (got != want)
        {
            printf("selftest: FAILED at output line %d: expected '%s', got '%s'\n", line, want.c_str(), got.c_str());
            break;
        }
        gotPos = (std::min)(gotEnd + 1, s_scriptOutput.size());
        wantPos = (std::min)(wantEnd + 1, expected.size());
        ++line;
    }
    return EXIT_ERRORS;
}

// ---- check a folder ----

// The compiler stops at the first error and leaves its state behind, so every script gets its own process.
static std::string ChildCommand(const std::string &script)
{
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, sizeof(exe));
    std::string command = "\"\"" + std::string(exe) + "\" --one \"" + script + "\"";
    for (const std::string &folder : s_folders)
        command += " \"" + folder + "\"";
    return command + " 2>nul\"";
}

struct CheckResults
{
    std::mutex mutex;
    std::set<std::string> errors;
    int failedScripts = 0;
};

static void CheckInChild(const std::string &script, CheckResults &results)
{
    FILE *const pipe = _popen(ChildCommand(script).c_str(), "r");
    if (!pipe)
    {
        const std::lock_guard lock(results.mutex);
        results.errors.insert(script + ".gsc(0): error: could not start the checker");
        ++results.failedScripts;
        return;
    }

    std::string error;
    char line[4096];
    while (fgets(line, sizeof(line), pipe))
    {
        if (strncmp(line, "ERROR ", 6) == 0)
            error = OneLine(line + 6);
    }
    const int exitCode = _pclose(pipe);
    if (exitCode == EXIT_OK)
        return;

    if (error.empty())
        error = script + ".gsc(0): error: the checker ended with code " + std::to_string(exitCode);
    const std::lock_guard lock(results.mutex);
    results.errors.insert(error);
    ++results.failedScripts;
}

static int CheckFolder()
{
    std::vector<std::string> scripts;
    std::error_code ec;
    const std::filesystem::path root = s_folders.front();
    for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file() || it->path().extension() != ".gsc")
            continue;
        std::string name = std::filesystem::relative(it->path(), root).generic_string();
        name.erase(name.size() - 4);
        scripts.push_back(std::move(name));
    }
    if (ec || scripts.empty())
    {
        fprintf(stderr, "no .gsc files in '%s'\n", s_folders.front().c_str());
        return EXIT_FAILED;
    }
    std::sort(scripts.begin(), scripts.end());

    CheckResults results;
    std::atomic<size_t> next = 0;
    std::vector<std::thread> workers;
    const unsigned workerCount = (std::max)(1u, std::thread::hardware_concurrency() / 2);
    for (unsigned i = 0; i < workerCount; ++i)
    {
        workers.emplace_back([&] {
            for (size_t index = next++; index < scripts.size(); index = next++)
                CheckInChild(scripts[index], results);
        });
    }
    for (std::thread &worker : workers)
        worker.join();

    for (const std::string &error : results.errors)
        printf("%s\n", error.c_str());
    printf("%zu scripts, %d with errors, %zu different errors\n", scripts.size(), results.failedScripts, results.errors.size());
    return results.errors.empty() ? EXIT_OK : EXIT_ERRORS;
}

static int Usage()
{
    fprintf(stderr, "script_check <folder> [folder...]\n"
                    "script_check --run <script> <folder> [folder...]\n"
                    "script_check --compile <script> <folder> [folder...]\n"
                    "script_check --selftest\n");
    return EXIT_FAILED;
}

static void AddFolders(int argc, char **argv, int first)
{
    for (int i = first; i < argc; ++i)
    {
        std::string folder = std::filesystem::absolute(argv[i]).generic_string();
        while (folder.size() > 3 && folder.back() == '/')
            folder.pop_back();
        s_folders.push_back(std::move(folder));
    }
}

int main(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[1], "--settings"))
    {
        s_developer = atoi(argv[2]);
        s_developerScript = atoi(argv[3]);
        argv += 3;
        argc -= 3;
    }
    if (argc < 2)
        return Usage();

    const std::string_view mode = argv[1];
    if (mode == "--selftest")
        return RunSelfTest();

    if (mode == "--run" || mode == "--one" || mode == "--compile")
    {
        if (argc < 4)
            return Usage();
        AddFolders(argc, argv, 3);
        if (mode == "--run")
        {
            RunScript(argv[2]);
            return EXIT_OK;
        }
        s_reportToParent = mode == "--one";
        s_printCompiled = mode == "--compile";
        StartScriptEngine();
        CompileScript(argv[2]);
        if (s_printCompiled)
            printf("checksum %08X\n", scrVarPub.checksum);
        return EXIT_OK;
    }

    if (mode.starts_with("--"))
        return Usage();
    AddFolders(argc, argv, 1);
    return CheckFolder();
}

// ==== What src/script and q_parse.cpp need from the rest of the engine ====

int alwaysfails;
int com_errorEntered;
HunkUser *g_user;

void MyAssertHandler(const char *filename, int line, int, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const std::string text = FormatArgs(fmt, args);
    va_end(args);
    Fail(std::string("assert ") + filename + ":" + std::to_string(line) + ": " + OneLine(text));
}

void QDECL Com_Error(errorParm_t, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const std::string text = FormatArgs(fmt, args);
    va_end(args);
    Fail(ErrorText(text));
}

void Sys_Error(const char *error, ...)
{
    va_list args;
    va_start(args, error);
    const std::string text = FormatArgs(error, args);
    va_end(args);
    Fail(ErrorText(text));
}

void __cdecl Com_PrintMessage(int, const char *msg, int)
{
    NoteErrorPlace(msg);
    fputs(msg, stderr);
}

void QDECL Com_Printf(int, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
}

void Com_PrintError(int, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
}

void Com_PrintWarning(int, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
}

// ---- strings, as in q_shared.cpp ----

int I_strnicmp(const char *s0, const char *s1, int n)
{
    const auto lower = [](int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
    for (; n > 0; --n, ++s0, ++s1)
    {
        const int c0 = lower(static_cast<uint8_t>(*s0));
        const int c1 = lower(static_cast<uint8_t>(*s1));
        if (c0 != c1)
            return c0 < c1 ? -1 : 1;
        if (!c0)
            break;
    }
    return 0;
}

int I_stricmp(const char *s0, const char *s1)
{
    return I_strnicmp(s0, s1, 0x7FFFFFFF);
}

const char *__cdecl I_stristr(const char *s0, const char *substr)
{
    const int length = static_cast<int>(strlen(substr));
    for (; *s0; ++s0)
    {
        if (I_strnicmp(s0, substr, length) == 0)
            return s0;
    }
    return nullptr;
}

int I_iscsym(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

void I_strncpyz(char *dest, const char *src, int destsize)
{
    strncpy(dest, src, static_cast<size_t>(destsize) - 1);
    dest[destsize - 1] = 0;
}

void I_strncat(char *dest, int size, const char *src)
{
    const int length = static_cast<int>(strlen(dest));
    if (length + static_cast<int>(strlen(src)) >= size)
        Com_Error(ERR_FATAL, "\x15I_strncat: already overflowed");
    I_strncpyz(&dest[length], src, size - length);
}

int Com_sprintf(char *dest, int size, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const int length = _vsnprintf(dest, static_cast<size_t>(size), fmt, args);
    va_end(args);
    if (size > 0)
        dest[size - 1] = 0;
    return length >= size ? -1 : length;
}

char *QDECL va(const char *format, ...)
{
    static char buffers[2][1024];
    static int index;

    char *const buffer = buffers[index];
    index ^= 1;
    va_list args;
    va_start(args, format);
    const int length = _vsnprintf(buffer, sizeof(buffers[0]), format, args);
    va_end(args);
    buffer[sizeof(buffers[0]) - 1] = 0;
    if (length < 0 || length >= static_cast<int>(sizeof(buffers[0])))
        Com_Error(ERR_DROP, "\x15" "Attempted to overrun string in call to va()");
    return buffer;
}

void Com_Memset(void *dest, const int val, const size_t count)
{
    memset(dest, val, count);
}

void Com_Memcpy(void *dest, const void *src, const size_t count)
{
    memcpy(dest, src, count);
}

// ---- memory ----

void *Hunk_AllocDebugMem(uint32_t size)
{
    void *const memory = calloc(1, size);
    s_debugMemory.insert(memory);
    return memory;
}

// A call without a pointer is how the engine drops a block that it has replaced: it stays until the end.
void __cdecl Hunk_FreeDebugMem(void *ptr)
{
    if (ptr && s_debugMemory.erase(ptr))
        free(ptr);
}

void *__cdecl Hunk_AllocateTempMemoryHigh(size_t size, const char *)
{
    return s_tempMemory.emplace_back(std::make_unique<uint8_t[]>(size + 1)).get();
}

void Hunk_ClearTempMemoryHigh()
{
    s_tempMemory.clear();
}

void Hunk_CheckTempMemoryClear()
{
}

void Hunk_CheckTempMemoryHighClear()
{
}

HunkUser *__cdecl Hunk_UserCreate(int maxSize, const char *name, bool fixed, int type)
{
    auto *const user = static_cast<HunkUser *>(VirtualAlloc(nullptr, static_cast<size_t>(maxSize), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!user)
        Com_Error(ERR_FATAL, "out of memory for '%s'", name);
    user->current = user;
    user->next = nullptr;
    user->maxSize = maxSize;
    user->end = reinterpret_cast<intptr_t>(user) + maxSize;
    user->pos = reinterpret_cast<intptr_t>(user->buf);
    user->name = name;
    user->fixed = fixed;
    user->type = type;
    return user;
}

void *Hunk_UserAlloc(HunkUser *user, int size, int alignment)
{
    HunkUser *current = user->current;
    for (;;)
    {
        const intptr_t pos = (current->pos + alignment - 1) & ~static_cast<intptr_t>(alignment - 1);
        if (pos + size <= current->end)
        {
            current->pos = pos + size;
            return reinterpret_cast<void *>(pos);
        }
        if (user->fixed || size > user->maxSize - static_cast<int>(offsetof(HunkUser, buf)))
            Com_Error(ERR_FATAL, "Hunk_UserAlloc: out of memory for '%s'", user->name);
        current->next = Hunk_UserCreate(user->maxSize, user->name, false, user->type);
        current = current->next;
        user->current = current;
    }
}

void *Hunk_UserAllocAlignStrict(HunkUser *user, uint32_t size)
{
    return Hunk_UserAlloc(user, static_cast<int>(size), 1);
}

void __cdecl Hunk_UserSetPos(HunkUser *user, uint8_t *pos)
{
    user->pos = reinterpret_cast<intptr_t>(pos);
}

void __cdecl Hunk_UserDestroy(HunkUser *user)
{
    while (user)
    {
        HunkUser *const next = user->next;
        VirtualFree(user, 0, MEM_RELEASE);
        user = next;
    }
}

void __cdecl Hunk_UserReset(HunkUser *user)
{
    Hunk_UserDestroy(user->next);
    user->next = nullptr;
    user->current = user;
    user->pos = reinterpret_cast<intptr_t>(user->buf);
    memset(user->buf, 0, static_cast<size_t>(user->end - user->pos));
}

// The script code only saves and restores the mark; nothing here uses the large local buffer.
int32_t __cdecl LargeLocalGetMark()
{
    return 0;
}

void __cdecl LargeLocalReset()
{
}

void __cdecl LargeLocalResetToMark(int32_t)
{
}

void *Z_Malloc(int size, const char *, int)
{
    return calloc(1, static_cast<size_t>(size));
}

void Z_Free(void *ptr, int)
{
    free(ptr);
}

char *__cdecl Z_TryVirtualAlloc(int size, const char *, int)
{
    return static_cast<char *>(calloc(1, static_cast<size_t>(size)));
}

void __cdecl Z_VirtualFree(void *ptr)
{
    free(ptr);
}

// ---- files and dvars ----

// Only Scr_GetStringList uses these, for a list of the debugger. The checker has no such file.
int32_t __cdecl FS_FOpenFileByMode(char *, fileHandle_t *f, fsMode_t)
{
    *f = 0;
    return -1;
}

uint32_t __cdecl FS_Read(uint8_t *, uint32_t, fileHandle_t)
{
    return 0;
}

void __cdecl FS_FCloseFile(fileHandle_t)
{
}

const dvar_s *__cdecl Dvar_RegisterBool(const char *dvarName, bool value, uint32_t flags, const char *description)
{
    static std::map<std::string, dvar_s> dvars;
    dvar_s &dvar = dvars[dvarName];
    dvar.name = dvars.find(dvarName)->first.c_str();
    dvar.flags = flags;
    dvar.description = description;
    dvar.current.enabled = value;
    return &dvar;
}

const dvar_s *__cdecl Dvar_FindVar(const char *dvarName)
{
    static dvar_s sv_fps;
    if (I_stricmp(dvarName, "sv_fps") != 0)
        return nullptr;
    sv_fps.name = "sv_fps";
    sv_fps.current.integer = SERVER_FPS;
    return &sv_fps;
}

// ---- system: one thread ----

bool __cdecl Sys_IsMainThread()
{
    return true;
}

bool __cdecl Sys_IsRenderThread()
{
    return false;
}

bool __cdecl Sys_IsServerThread()
{
    return false;
}

bool __cdecl Sys_IsDatabaseThread()
{
    return false;
}

void Sys_EnterCriticalSection(int)
{
}

void Sys_LeaveCriticalSection(int)
{
}

int __cdecl Sys_Milliseconds()
{
    return static_cast<int>(GetTickCount64());
}

// ---- builtins ----

// jb_mp_s: 0x10197460
static void (*GetFunction(const char **pName, int32_t *type))()
{
    *type = BUILTIN_ANY;
    for (size_t i = 0; i < std::size(s_functions); ++i)
    {
        if (strcmp(*pName, s_functions[i].name) != 0)
            continue;
        *pName = s_functions[i].name;
        if (s_functions[i].developerOnly)
            *type = BUILTIN_DEVELOPER_ONLY;
        for (const AvailableFunction &available : s_availableFunctions)
        {
            if (strcmp(available.name, s_functions[i].name) == 0)
                return available.handler;
        }
        return s_functionHandlers[i];
    }
    return nullptr;
}

// jb_mp_s: 0x101976F0
static void (*GetMethod(const char **pName, int32_t *type))(scr_entref_t)
{
    *type = BUILTIN_ANY;
    for (size_t i = 0; i < std::size(s_methods); ++i)
    {
        if (strcmp(*pName, s_methods[i].name) != 0)
            continue;
        *pName = s_methods[i].name;
        if (s_methods[i].developerOnly)
            *type = BUILTIN_DEVELOPER_ONLY;
        return s_methodHandlers[i];
    }
    return nullptr;
}

// Animation trees are parsed and their names checked, but no animation is loaded.
static void ConnectHost()
{
    scr_host.readRawFile = [](const char *name) -> const char * {
        const SourceFile *file = FindSourceFile(name);
        return file ? file->text.c_str() : nullptr;
    };
    scr_host.getFunction = GetFunction;
    scr_host.getMethod = GetMethod;
    // There are no entities in the checker, so no field of one can be reached.
    scr_host.setObjectField = [](uint32_t, int32_t, int32_t) {
        Scr_Error("entity fields are not available in the script checker");
        return false;
    };
    scr_host.getObjectField = [](uint32_t, int32_t, int32_t) {
        Scr_Error("entity fields are not available in the script checker");
    };
    scr_host.createAnims = [](const char *name, uint32_t size, void *(*alloc)(int)) {
        if (s_printCompiled)
            printf("tree %s %u\n", name, size);
        return (XAnim_s *)alloc(1);
    };
    scr_host.blendAnim = [](XAnim_s *, uint32_t index, const char *name, uint32_t children, uint32_t count, uint32_t flags) {
        if (s_printCompiled)
            printf("blend %u %s %u %u %u\n", index, name, children, count, flags);
    };
    scr_host.createAnim = [](XAnim_s *, uint32_t index, const char *name) {
        if (s_printCompiled)
            printf("anim %u %s\n", index, name);
    };
    scr_host.setupSyncNodes = [](XAnim_s *) {};
    scr_host.animDebugName = [](const XAnim_s *, uint32_t index) -> const char * { return va("animation %u", index); };
    scr_host.getTreeAnims = [](const XAnimTree_s *) -> XAnim_s * { return nullptr; };
    scr_host.animTreeName = [](const XAnim_s *) { return "animtree"; };
}

#endif // SUQOS_SCRIPT_CHECK

#pragma once

// The base's part of the engine (dvars, commands, files, printing) for the QoS systems. This header has no base
// headers: 36 of their macros have the names of QoS constants. com_base.cpp is the only file that sees both sides.

#include <cstdint>
#include <string>
#include <vector>

struct dvar_s;

namespace qos::base
{

// ---- start and end ----
void Base_Init(char *commandLine); // up to the file system, no zones and no window
// Runs func so that a base Com_Error comes back here. False after an error; text is what it said.
bool Base_Protect(void (*func)(), const char **text);
[[noreturn]] void Base_FatalError(const char *text);
void Base_ReportExit(const char *why); // with the stack to SUQOS_error.txt
void Base_AddStartupCommands(); // the + commands of the command line, but not "set"
// The memory and settings of the script engine; from then on every base error is an exception. After the raw files.
void Base_InitScripts();
bool Base_IsUnattended(); // +unattended: no message boxes

// ---- printing ----
void Print(int32_t channel, const char *fmt, ...);
void PrintWarning(int32_t channel, const char *fmt, ...);
void PrintError(int32_t channel, const char *fmt, ...);
// Gets everything that is printed, from any thread. severity: 0 normal, 2 a warning, 3 an error
void Base_SetPrintSink(void (*sink)(int32_t severity, const char *text));

// ---- time, folders, language ----
int32_t Milliseconds();
const char *GameFolder();  // without a trailing slash
const char *HomeFolder();  // where the program may write
std::string ProfileFilePath(const char *fileName); // in the folder of the player's profile
const char *LanguageFolder();
int32_t SystemMemoryMB();
const char *LocalizeRef(const char *ref); // zone\<language>\localization.txt

// ---- dvars ----
enum class DvarType : uint8_t
{
    Bool = 0,
    Float = 1,
    Vec2 = 2,
    Vec3 = 3,
    Vec4 = 4,
    Int = 5,
    Enum = 6,
    String = 7,
    Color = 8,
};

struct DvarValue
{
    bool enabled = false;
    int32_t integer = 0;
    float vector[4]{};
    const char *string = "";
};

struct DvarDef
{
    const char *name = nullptr;
    DvarType type = DvarType::Bool;
    DvarValue reset;
    float floatMin = 0.0f, floatMax = 0.0f;
    int32_t intMin = 0, intMax = 0;
    const char *const *enumNames = nullptr; // ends with null, must stay
    uint32_t flags = 0;
    uint16_t configFlags = 0; // the DLL's second flag word
    const char *description = "";
};

dvar_s *Dvar_Register(const DvarDef &def);
dvar_s *Dvar_Find(const char *name);
DvarType Dvar_TypeOf(const dvar_s *dvar);
void Dvar_Read(const dvar_s *dvar, DvarValue *value);
const void *Dvar_Current(const dvar_s *dvar); // the value in the dvar, which changes with it
bool Dvar_IsModified(const dvar_s *dvar);
bool Dvar_TakeModified(dvar_s *dvar); // and clears it
// The dvars with one of these flags, sorted by name.
void Dvar_Visit(uint32_t flags, void (*visitor)(const char *name, const char *value));
uint32_t Dvar_ModifiedFlags();
void Dvar_ClearModifiedFlags(uint32_t flags);
void Dvar_AddModifiedFlags(uint32_t flags); // something that goes with these dvars has changed
void Dvar_Write(dvar_s *dvar, const DvarValue &value);
double Dvar_Number(const char *name); // 0 when there is none. Takes no buffer of va(), as Dvar_Text does
const char *Dvar_Text(const char *name);            // "" when there is none
void Dvar_SetText(const char *name, const char *value); // makes an external dvar when there is none
int32_t Dvar_EnumCount(const dvar_s *dvar);
const char *Dvar_EnumName(const dvar_s *dvar, int32_t index);

// ---- commands ----
void Command_Add(const char *name, void (*function)());
void Command_Remove(const char *name);
int32_t Command_ArgCount();
const char *Command_Arg(int32_t index);
void Command_AddText(const char *text);
void Command_InsertText(const char *text);
void Command_ExecuteNow(const char *text);
void Command_ExecuteBuffer();
void Command_ResetAfterError(); // the command that ran did not come to its end

// For the consoles: the commands and dvars with this part in the name, those that start with it first.
std::vector<std::string> Console_FindNames(const char *part, bool onlyDvars = false);
// As far as the name is certain, with a space behind it when it is complete. "" when there is none.
std::string Console_CompleteName(const char *start);
std::string Dvar_Description(const char *name); // "" for a command
std::string Dvar_DefaultText(const char *name);
std::string Dvar_LatchedText(const char *name); // "" when none waits
std::string Dvar_DomainText(const char *name);
std::vector<std::string> Console_FindMaps(); // the multiplayer maps among the zones

// ---- files ----
// From the search paths, in malloc'd memory with a 0 behind it. Null when there is no such file.
uint8_t *ReadFile(const char *name, uint32_t *size);
// A text file in the folder of the game's files, which grows. 0: it could not be opened.
intptr_t OpenLogFile(const char *name);
void WriteLogFile(intptr_t file, const char *text);
void CloseLogFile(intptr_t file);

// ---- config files ----
// Raw files of the zones, for exec. Null when there is no such file.
void Base_SetRawFileReader(const char *(*reader)(const char *name));
void Base_SetLooseFileReader(bool (*reader)(const std::string &name, std::string *text)); // for exec, before the others
// Default configs, the profile, then gfxConfig.cfg and the command line again. setDefaults runs before them, when only the
// settings of the machine are known.
void Config_InitProfiles(void (*setDefaults)());
void Config_MarkChanged();        // written with the next Config_WriteIfChanged
void Config_WriteIfChanged(std::string (*writeBindings)());

} // namespace qos::base

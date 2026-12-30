#include <universal/q_shared.h>
#include "files.h"

#include <qcommon/cmd.h>
#include <qcommon/qcommon.h>
#include <stringed/stringed_hooks.h>
#include <universal/com_files.h>

// jb_mp_s: 0x10270BC0
void __cdecl FS_DisplayPath()
{
    Com_Printf(CON_CHANNEL_FILES, "Current language: %s\n", SEH_GetLanguageName(loc_language->current.integer));
    if (fs_ignoreLocalized->current.enabled)
        Com_Printf(CON_CHANNEL_FILES, "    localized assets are being ignored\n");
    Com_Printf(CON_CHANNEL_FILES, "Current search path:\n");
    for (const searchpath_s *s = fs_searchpaths; s; s = s->next)
    {
        if (!FS_UseSearchPath(s))
            continue;
        Com_Printf(CON_CHANNEL_FILES, "%s/%s\n", s->dir->path, s->dir->gamedir);
        if (s->bLocalized)
            Com_Printf(CON_CHANNEL_FILES, "    localized assets game folder for %s\n", SEH_GetLanguageName(s->language));
    }
    FS_DisplayHandles();
}

// jb_mp_s: 0x10415720
static void __cdecl FS_Dir_f()
{
    if (Cmd_Argc() < 2 || Cmd_Argc() > 3)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "usage: dir <directory> [extension]\n");
        return;
    }
    const char *path = Cmd_Argv(1);
    const char *extension = Cmd_Argc() == 2 ? "" : Cmd_Argv(2);
    Com_Printf(CON_CHANNEL_DONT_FILTER, "Directory of %s %s\n", path, extension);
    Com_Printf(CON_CHANNEL_DONT_FILTER, "---------------\n");
    int ndirs;
    const char **dirnames = FS_ListFiles(path, extension, &ndirs, 10);
    for (int i = 0; i < ndirs; ++i)
        Com_Printf(CON_CHANNEL_DONT_FILTER, "%s\n", dirnames[i]);
    FS_FreeFileList(dirnames, 10);
}

// jb_mp_s: 0x10415640
static void __cdecl FS_NewDir_f()
{
    if (Cmd_Argc() < 2)
    {
        Com_Printf(CON_CHANNEL_DONT_FILTER, "usage: fdir <filter>\n");
        Com_Printf(CON_CHANNEL_DONT_FILTER, "example: fdir *q3dm*.bsp\n");
        return;
    }
    Com_Printf(CON_CHANNEL_DONT_FILTER, "---------------\n");
    int ndirs;
    const char **dirnames = FS_ListFilteredFiles(fs_searchpaths, "", "", Cmd_Argv(1), &ndirs);
    FS_SortFileList(dirnames, ndirs);
    for (int i = 0; i < ndirs; ++i)
    {
        FS_ConvertPath((char *)dirnames[i]);
        Com_Printf(CON_CHANNEL_DONT_FILTER, "%s\n", dirnames[i]);
    }
    Com_Printf(CON_CHANNEL_DONT_FILTER, "%d files listed\n", ndirs);
    FS_FreeFileList(dirnames, 10);
}

// jb_mp_s: 0x104155E0
static void __cdecl FS_TouchFile_f()
{
    if (Cmd_Argc() == 2)
        FS_TouchFile(Cmd_Argv(1));
    else
        Com_Printf(CON_CHANNEL_DONT_FILTER, "Usage: touchFile <file>\n");
}

// jb_mp_s: 0x10415800
void __cdecl FS_AddCommands()
{
    static cmd_function_s FS_Dir_f_VAR;
    static cmd_function_s FS_NewDir_f_VAR;
    static cmd_function_s FS_TouchFile_f_VAR;

    Cmd_AddCommandInternal("dir", FS_Dir_f, &FS_Dir_f_VAR);
    Cmd_AddCommandInternal("fdir", FS_NewDir_f, &FS_NewDir_f_VAR);
    Cmd_AddCommandInternal("touchFile", FS_TouchFile_f, &FS_TouchFile_f_VAR);
}


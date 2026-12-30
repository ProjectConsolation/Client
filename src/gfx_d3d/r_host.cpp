#include "r_host.h"

#include <shellapi.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace qos
{

GfxHost g_gfxHost;

void R_SetHost(const GfxHost &host)
{
    g_gfxHost = host;
}

static const char *Localize(const char *ref)
{
    return g_gfxHost.localizeRef ? g_gfxHost.localizeRef(ref) : ref;
}

void R_Printf(int32_t channel, const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (g_gfxHost.print)
        g_gfxHost.print(channel, text);
}

void R_PrintWarning(int32_t channel, const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (g_gfxHost.printWarning)
        g_gfxHost.printWarning(channel, text);
    else if (g_gfxHost.print)
        g_gfxHost.print(channel, text);
}

void R_Error(GfxErrorCode code, const char *fmt, ...)
{
    char text[4096];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    if (g_gfxHost.error)
        g_gfxHost.error(code, text);
    fputs(text, stderr);
    std::exit(-1);
}

// The message box and help page the DLL shows for errors of Direct3D.
[[noreturn]] static void ShowDirectXErrorAndExit()
{
    const char *title = Localize("WIN_DIRECTX_INIT_TITLE");
    const char *body = Localize("WIN_DIRECTX_INIT_BODY");
    if (g_gfxHost.fatalInitError)
        g_gfxHost.fatalInitError(title, body);
    MessageBoxA(GetActiveWindow(), body, title, MB_ICONERROR);
    ShellExecuteA(nullptr, "open", "Docs\\TechHelp\\Tech Help\\Information\\DirectX.htm", nullptr, nullptr, SW_MAXIMIZE);
    std::exit(-1);
}

// jb_mp_s: 0x103BD900
void R_FatalInitError(const char *text)
{
    R_Printf(CON_CHANNEL_GFX, "********** DirectX returned an unrecoverable error code during initialization  **********\n");
    R_Printf(CON_CHANNEL_GFX, "********** Initialization also happens while playing if DirectX loses a device **********\n");
    R_Printf(CON_CHANNEL_GFX, "********** Consult the readme for how to continue from this problem            **********\n");
    R_Printf(CON_CHANNEL_GFX, "\n%s\n", text);
    ShowDirectXErrorAndExit();
}

// jb_mp_s: 0x103BD8D0
void R_FatalLockError(HRESULT hr)
{
    R_Printf(CON_CHANNEL_GFX, "********** DirectX failed a call to lock a vertex buffer or an index buffer **********\n");
    R_Printf(CON_CHANNEL_GFX, "********** error information:  %s\n", R_ErrorDescription(hr));
    ShowDirectXErrorAndExit();
}

// SUQOS: DEVIATION - the DLL links the DirectX SDK's error text library, which exists for old compilers only.
const char *R_ErrorDescription(HRESULT hr)
{
    switch (hr)
    {
    case D3D_OK: return "The function completed successfully";
    case D3DERR_WRONGTEXTUREFORMAT: return "Wrong texture format";
    case D3DERR_UNSUPPORTEDCOLOROPERATION: return "Unsupported color operation";
    case D3DERR_TOOMANYOPERATIONS: return "Too many operations";
    case D3DERR_CONFLICTINGTEXTUREFILTER: return "Conflicting texture filter";
    case D3DERR_CONFLICTINGRENDERSTATE: return "Conflicting render state";
    case D3DERR_CONFLICTINGTEXTUREPALETTE: return "Conflicting texture palette";
    case D3DERR_DRIVERINTERNALERROR: return "Driver internal error";
    case D3DERR_NOTFOUND: return "Not found";
    case D3DERR_MOREDATA: return "More data";
    case D3DERR_DEVICELOST: return "Device lost";
    case D3DERR_DEVICENOTRESET: return "Device not reset";
    case D3DERR_DEVICEREMOVED: return "Hardware adapter removed";
    case D3DERR_NOTAVAILABLE: return "Not available";
    case D3DERR_INVALIDDEVICE: return "Invalid device";
    case D3DERR_INVALIDCALL: return "Invalid call";
    case D3DERR_DRIVERINVALIDCALL: return "Driver invalid call";
    case D3DERR_WASSTILLDRAWING: return "Was Still Drawing";
    case D3DERR_OUTOFVIDEOMEMORY: return "Out of video memory";
    case D3DERR_DEVICEHUNG: return "Device hung";
    case E_OUTOFMEMORY: return "Ran out of memory";
    case E_INVALIDARG: return "An invalid parameter was passed to the returning function";
    case E_FAIL: return "An undetermined error occurred";
    case E_NOTIMPL: return "Not implemented";
    case E_NOINTERFACE: return "No such interface supported";
    default: break;
    }
    static thread_local char text[32];
    snprintf(text, sizeof(text), "error 0x%08lx", (unsigned long)hr);
    return text;
}

} // namespace qos

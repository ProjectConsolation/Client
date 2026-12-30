#include <universal/q_shared.h>
#include "win_configure.h"
#include "win_local.h"
#include "win_localize.h"
#include <qcommon/qcommon.h>
#include <qcommon/com_playerprofile.h>
#include <qcommon/threads.h>

#include <climits>
#include <cfloat>
#include <cstdlib>
#include <intrin.h>

#include <Windows.h>
#include <d3d9.h>
#include <WbemIdl.h>

#pragma comment(lib, "wbemuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

SysInfo sys_info;

static void Sys_CheckLowMemory(uint64_t availVirtual)
{
    if (availVirtual >= 0x8000000)
        return;
    const char *title = Win_LocalizeRef("WIN_LOW_MEMORY_TITLE");
    const char *body = Win_LocalizeRef("WIN_LOW_MEMORY_BODY");
    if (Sys_MessageBox(body, title, MB_YESNO | MB_ICONWARNING, IDYES) != IDYES)
    {
        Sys_NormalExit();
        exit(0);
    }
}

int __cdecl Sys_SystemMemoryMB(bool uncapped)
{
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    GlobalMemoryStatusEx(&status);
    Sys_CheckLowMemory(status.ullAvailVirtual);
    const float totalMB = (float)((double)status.ullTotalPhys * 0.00000095367431640625);
    const int sysMB = (int)nearbyint(totalMB + 0.4999999990686774);
    if (!uncapped && ((double)status.ullTotalPhys > (double)sysMB * 1048576.0 || sysMB > 3072))
        return 3072;
    return sysMB;
}

static uint32_t Sys_GetWmiNumber(IWbemClassObject *object, const wchar_t *property)
{
    VARIANT value;
    VariantInit(&value);
    uint32_t number = 0;
    if (SUCCEEDED(object->Get(property, 0, &value, nullptr, nullptr)) && (value.vt == VT_I4 || value.vt == VT_UI4))
        number = value.ulVal;
    VariantClear(&value);
    return number;
}

template <typename Use>
static void Sys_ForEachWmiObject(IWbemServices *services, const wchar_t *className, Use use)
{
    BSTR name = SysAllocString(className);
    IEnumWbemClassObject *objects = nullptr;
    const HRESULT hr = services->CreateInstanceEnum(name, WBEM_FLAG_SHALLOW, nullptr, &objects);
    SysFreeString(name);
    if (FAILED(hr))
        return;
    for (;;)
    {
        IWbemClassObject *object = nullptr;
        ULONG count = 0;
        const HRESULT next = objects->Next(10000, 1, &object, &count);
        if (next == WBEM_S_NO_ERROR && object)
            use(object);
        if (object)
            object->Release();

        if (next == WBEM_S_FALSE || FAILED(next))
            break;
    }
    objects->Release();
}

static bool Sys_QueryVideoControllerWMI(uint32_t *videoMemoryMB, int *coreCount, int *logicalCount, double *cpuGHz,
    double *configureGHz)
{
    *videoMemoryMB = 0;
    *coreCount = 0;
    *logicalCount = 0;
    *cpuGHz = 0.0;
    *configureGHz = 0.0;

    CoInitialize(nullptr);
    IWbemLocator *locator = nullptr;
    IWbemServices *services = nullptr;
    BSTR server = SysAllocString(L"root\\cimv2");
    const bool connected =
        SUCCEEDED(CoInitializeSecurity(nullptr, -1, nullptr, nullptr, RPC_C_AUTHN_LEVEL_PKT, RPC_C_IMP_LEVEL_IMPERSONATE,
            nullptr, EOAC_NONE, nullptr))
        && SUCCEEDED(CoCreateInstance(__uuidof(WbemLocator), nullptr, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER,
            __uuidof(IWbemLocator), (void **)&locator))
        && SUCCEEDED(locator->ConnectServer(server, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &services))
        && SUCCEEDED(CoSetProxyBlanket(services, RPC_C_AUTHN_DEFAULT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
            RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE));
    if (connected)
    {
        Sys_ForEachWmiObject(services, L"Win32_VideoController", [&](IWbemClassObject *controller) {
            *videoMemoryMB = Sys_GetWmiNumber(controller, L"AdapterRAM") >> 20;
        });
        Sys_ForEachWmiObject(services, L"Win32_Processor", [&](IWbemClassObject *processor) {
            const uint32_t cores = Sys_GetWmiNumber(processor, L"NumberOfCores");
            *coreCount += cores;
            *logicalCount += Sys_GetWmiNumber(processor, L"NumberOfLogicalProcessors");
            const double GHz = Sys_GetWmiNumber(processor, L"CurrentClockSpeed") / 1000.0;
            if (*cpuGHz <= 0.0 || GHz <= *cpuGHz)
                *cpuGHz = GHz;
            *configureGHz += GHz * cores;
        });
    }
    if (services)
        services->Release();
    if (locator)
        locator->Release();
    SysFreeString(server);
    CoUninitialize();
    return connected;
}

static void Sys_DetectVideoCard(IDirect3D9 *d3d9, SysInfo *info)
{
    D3DADAPTER_IDENTIFIER9 id;
    if (SUCCEEDED(d3d9->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &id)))
    {
        I_strncpyz(info->gpuDescription, id.Description, sizeof(info->gpuDescription));
        I_strncpyz(info->gpuDriver, id.Driver, sizeof(info->gpuDriver));
        info->gpuDeviceId = id.DeviceId;
        info->gpuDriverVersionHigh = id.DriverVersion.HighPart;
        info->gpuDriverVersionLow = id.DriverVersion.LowPart;
        info->gpuVendorId = id.VendorId;
    }
    d3d9->Release();
}

static void Sys_CopyCpuidString(char *dest, const char *src, uint32_t srcLen)
{
    uint32_t srcIndex = 0;
    while (srcIndex < srcLen && src[srcIndex] == ' ')
        ++srcIndex;
    uint32_t destIndex = 0;
    while (srcIndex < srcLen && src[srcIndex])
        dest[destIndex++] = src[srcIndex++];
    dest[destIndex] = 0;
}

static void Sys_DetectCpuVendorAndName(char *vendor, char *name)
{
    int regs[4];
    __cpuid(regs, 0);
    const int vendorRegs[3] = { regs[1], regs[3], regs[2] };
    __cpuid(regs, 0x80000000);
    const uint32_t maxExtendedLeaf = regs[0];
    Sys_CopyCpuidString(vendor, (const char *)vendorRegs, sizeof(vendorRegs));
    if (maxExtendedLeaf >= 0x80000004)
    {
        int brand[12];
        __cpuid(&brand[0], 0x80000002);
        __cpuid(&brand[4], 0x80000003);
        __cpuid(&brand[8], 0x80000004);
        Sys_CopyCpuidString(name, (const char *)brand, sizeof(brand));
    }
    else if (!strcmp(vendor, "GenuineIntel"))
        strcpy(name, "Unknown Intel CPU");
    else if (!strcmp(vendor, "AuthenticAMD"))
        strcpy(name, "Unknown AMD CPU");
    else
        strcpy(name, "Unknown CPU");
}

static bool Sys_SupportsSSE()
{
    int regs[4];
    __cpuid(regs, 1);
    return (regs[3] & 0x2000000) != 0;
}

void Sys_FindInfo()
{
    Sys_DetectCpuVendorAndName(sys_info.cpuVendor, sys_info.cpuName);
    Sys_QueryVideoControllerWMI(&sys_info.videoMemoryMB, &sys_info.physicalCpuCount, &sys_info.logicalCpuCount,
        &sys_info.cpuGHz, &sys_info.configureGHz);
    sys_info.sysMB = Sys_SystemMemoryMB(false);
    sys_info.sysMBUncapped = Sys_SystemMemoryMB(true);
    sys_info.SSE = Sys_SupportsSSE();
    strcpy(sys_info.gpuDescription, "Unknown video card");
    strcpy(sys_info.gpuDriver, "Unknown driver");
    if (IDirect3D9 *d3d9 = Direct3DCreate9(D3D_SDK_VERSION))
        Sys_DetectVideoCard(d3d9, &sys_info);
}

void __cdecl Sys_GetInfo(SysInfo *info)
{
    *info = sys_info;
}


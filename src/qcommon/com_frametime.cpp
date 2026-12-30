#include "com_frametime.h"

#include "com_base.h"
#include "universal/snap_float.h"

#include <cmath>
#include <windows.h>

namespace qos
{

static int32_t s_frameTime; // 0x10752C68
static int32_t s_frameStartTime; // 0x10711AFC
static float s_timescaleValue = 1.0f; // 0x10711AC0

// The first part of 0x103F9480 (Com_Frame)
int32_t Com_WaitForFrame(void (*pump)())
{
    // SUQOS: DEVIATION - Sleep(1) sleeps 1 ms, as the Client mod does it. The DLL leaves Windows' timer at up to 16 ms.
    [[maybe_unused]] static const bool s_isPrecise = timeBeginPeriod(1) == TIMERR_NOERROR;
    const int32_t maxFps = (int32_t)base::Dvar_Number("com_maxfps");
    const int32_t minMsec = maxFps > 0 && 1000 / maxFps ? 1000 / maxFps : 1;
    while (true)
    {
        pump();
        const int32_t now = base::Milliseconds();
        s_frameStartTime = now;
        if (now < s_frameTime)
            s_frameTime = now;
        const int32_t msec = now - s_frameTime;
        if (msec > 0)
        {
            const int32_t frameMsec = msec < minMsec ? minMsec : msec;
            s_frameTime += frameMsec;
            return frameMsec;
        }
        Sleep(1);
    }
}

// A frame that was done early was counted as a whole one: the rest of its time passes here. Without this the game runs
// as fast as it draws. jb_mp_s: 0x103C3B30
void Com_WaitForFrameEnd()
{
    while (true)
    {
        const int32_t left = s_frameTime - base::Milliseconds();
        if (left <= 0)
            return;
        // SUQOS: DEVIATION - the DLL only has Sleep(0), which keeps a processor busy.
        Sleep(left > 2 ? 1 : 0);
    }
}

int32_t Com_FrameTime()
{
    return s_frameStartTime;
}

// jb_mp_s: 0x103F6450. SUQOS has no dedicated server.
int32_t Com_ModifyMsec(int32_t msec, bool serverRuns)
{
    const int32_t realMsec = msec;
    bool isScaled = true;
    const float timescale = (float)base::Dvar_Number("timescale");
    if (const int32_t fixedTime = (int32_t)base::Dvar_Number("fixedtime"))
        msec = fixedTime;
    else if (timescale == 1.0f)
        isScaled = false;
    else
        msec = SnapFloatToInt((float)msec * timescale);
    const int32_t maxMsec = serverRuns ? 200 : 5000;
    msec = msec < 1 ? 1 : msec > maxMsec ? maxMsec : msec;
    s_timescaleValue = isScaled && realMsec ? (float)msec / (float)realMsec : 1.0f;
    return msec;
}

float Com_GetTimescale()
{
    return s_timescaleValue;
}

} // namespace qos

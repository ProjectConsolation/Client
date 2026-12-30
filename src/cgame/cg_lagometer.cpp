// The picture of the connection: how late frames and snapshots are.

#include "cg_local.h"

#include <cmath>

namespace qos
{

constexpr int32_t LAG_SAMPLES = 128;
static struct
{
    int32_t frameSamples[LAG_SAMPLES];
    int32_t frameCount;
    int32_t snapshotFlags[LAG_SAMPLES];
    int32_t snapshotSamples[LAG_SAMPLES]; // the ping, -1 for a lost one
    int32_t snapshotCount;
} lagometer; // 0x1149CC68

void CG_AddLagometerFrameInfo()
{
    lagometer.frameSamples[lagometer.frameCount++ & (LAG_SAMPLES - 1)] = cg.time - cg.latestSnapshotTime;
}

// jb_mp_s: 0x1027CC00
void CG_AddLagometerSnapshotInfo(const snapshot_t *snap)
{
    const int32_t slot = lagometer.snapshotCount++ & (LAG_SAMPLES - 1);
    lagometer.snapshotSamples[slot] = snap ? snap->ping : -1;
    if (snap)
        lagometer.snapshotFlags[slot] = snap->snapFlags;
}

// Bars of one unit, the newest at the right. jb_mp_s: 0x1027CE30
void CG_DrawLagometer()
{
    static const float yellow[4] = { 1.0f, 1.0f, 0.0f, 1.0f };
    static const float blue[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    static const float green[4] = { 0.0f, 1.0f, 0.0f, 1.0f };
    static const float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    static const float white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    if (!cgv.cg_drawLagometer.enabled || cgs.localServer)
        return;
    cgi.drawPic(-55.0f, -140.0f, 48.0f, 48.0f, 3, 3, white, cgMedia.lagometerMaterial);
    for (int32_t i = 0; i < 48; ++i)
    {
        const float x = -7.0f - (float)i;
        const int32_t sample = lagometer.frameSamples[(lagometer.frameCount - i - 1) & (LAG_SAMPLES - 1)];
        const float height = std::fmin(std::fabs((float)(sample * 0.0533333346247673)), 16.0f);
        if (sample > 0)
            cgi.drawPic(x, -124.0f - height, 1.0f, height, 3, 3, yellow, cgMedia.whiteMaterial);
        else if (sample < 0)
            cgi.drawPic(x, -124.0f, 1.0f, height, 3, 3, blue, cgMedia.whiteMaterial);

        const int32_t slot = (lagometer.snapshotCount - i - 1) & (LAG_SAMPLES - 1);
        const int32_t ping = lagometer.snapshotSamples[slot];
        if (ping > 0)
        {
            const float pingHeight = std::fmin((float)(ping * 0.02666666731238365), 24.0f);
            const bool delayed = lagometer.snapshotFlags[slot] & SNAPFLAG_RATE_DELAYED;
            cgi.drawPic(x, -92.0f - pingHeight, 1.0f, pingHeight, 3, 3, delayed ? yellow : green,
                cgMedia.whiteMaterial);
        }
        else if (ping < 0)
        {
            cgi.drawPic(x, -116.0f, 1.0f, 24.0f, 3, 3, red, cgMedia.whiteMaterial);
        }
    }
    if (cgv.cg_nopredict.enabled || cgv.g_synchronousClients.enabled)
    {
        const float x = 633.0f - (float)cgi.textWidth("snc", 0x7FFFFFFF, cgMedia.bigDevFont);
        cgi.drawText("snc", 0x7FFFFFFF, cgMedia.bigDevFont, x, 340.0f, 0, 0, (float)cgMedia.bigDevFont->pixelHeight / 48.0f, white, 0); // in its own size
    }
}

} // namespace qos

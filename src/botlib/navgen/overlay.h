#pragma once

namespace qos::bots::navgen
{
    struct OverlayPainter
    {
        void (*line)(float fromX, float fromY, float toX, float toY, float thickness, unsigned int color);
        void (*mark)(float x, float y, float size, unsigned int color);
        void (*label)(float x, float y, unsigned int color, const char* text);
    };

    struct OverlayView // from where the picture is drawn
    {
        float tanHalfFovX;
        float tanHalfFovY;
        float vieworg[3];
        float viewaxis[3][3];
    };

    void RegisterOverlayDvars();

    bool DrawOverlay(const OverlayPainter& painter, const OverlayView& camera, float width, float height);
}

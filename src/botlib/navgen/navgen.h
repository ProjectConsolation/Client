#pragma once

#include "botlib/bot_game.h"

namespace qos::bots::navgen
{
    bool TryLoadFile(const char* mapName);
    bool IsLoadedStale();

    void Generate(const char* mapName, const char* reason);

    void RegisterCommands();
    void ApplyQueuedEdits(const char* mapName);

    bool IsGenQueueActive();
    void RunGenQueue(const char* mapName);

    bool MantleFaceAhead(const float* start, const float* end, float* outNormalZ);

    void RefreshSightBlockers(const char* mapName);
    bool IsRenderBlocked(const float* from, const float* to);
    float PenetrationShare(const float* from, const float* to, int penetrateType, float depthScale);
    bool TryLoadAnnotations(const char* mapName);
    void StartAnnotation(const char* mapName);
    void StepAnnotation(const char* mapName);
    bool IsAnnotating();
    void CancelAnnotation();

    struct WallEdge
    {
        float from[2];
        float to[2];
    };
    void RefreshWalls(const char* mapName);
    bool HasWallGeometry();
    int SliceWallsNear(const float* around, float radius, float z, WallEdge* out, int maxEdges);
    bool TryFindOccludingEdge(const float* from, const float* to, float* outPoint);
}

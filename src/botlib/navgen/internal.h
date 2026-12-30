#pragma once

#include "botlib/bot_game.h"
#include "botlib/waypoints/waypoints.h"
#include "botlib/botcontrol.h"

namespace qos::bots::navgen
{
    static constexpr int generatorRevision = 41;


    struct NavGrid
    {
        static constexpr float step          = 40.0f;
        static constexpr float segmentLength = 20.0f;
    };

    struct NavMove
    {
        static constexpr float trueNormalMin  = 0.7f;
        static constexpr float stepUpMax      = 18.0f;
        static constexpr float walkDropMax    = 40.0f;
        static constexpr float arriveSlack    = 18.0f;
        static constexpr float hopRiseMax     = 36.0f;
        static constexpr float jumpHeight     = 39.0f;
        static constexpr float walkableNormal = 0.7f;
        static constexpr float faceNormalMax  = 0.5f;
        static constexpr float walkSegment    = 12.0f;
        static constexpr float groundLift     = 0.5f;
        static constexpr float shoulderShift  = 4.0f;
        static constexpr float snapReachUp    = 56.0f;
    };

    struct DropLink
    {
        static constexpr float min     = 40.0f;
        static constexpr float stepMin = NavMove::stepUpMax + 2.0f;
        static constexpr float max     = 150.0f;
        static constexpr float deepMax = 250.0f;
    };

    struct MantleLink
    {
        static constexpr float upMax             = 61.0f;
        static constexpr float jumpMax           = upMax + NavMove::jumpHeight;
        static constexpr float jumpReliableMax   = upMax + 20.0f;
        static constexpr float approachStep      = 8.0f;
        static constexpr float approachHalfWidth = 8.0f;
        static constexpr float overDrop          = 36.0f;
        static constexpr float checkBehind       = 14.9f;
    };

    struct NodeDedup
    {
        static constexpr float radius      = 24.0f;
        static constexpr float height      = 44.0f;
        static constexpr float ledgeHeight = 18.0f;
    };

    struct Pruning
    {
        static constexpr float latticeSpacing[6] = { 40.0f, 80.0f, 120.0f, 160.0f, 200.0f, 240.0f };
        static constexpr float latticeSpanScale  = 1.45f;
        static constexpr float mantleDetourMin   = 400.0f;
        static constexpr float mantleDetourMulti = 3.0f;
        static constexpr float crouchDetourMin   = 200.0f;
        static constexpr float crouchDetourMulti = 3.0f;
        static constexpr int   pocketMax         = 8;
        static constexpr int   vantageMin        = 24;
        static constexpr int   islandMin         = 16;
    };

    struct Hull
    {
        static constexpr float standHalfHeight  = 35.0f;
        static constexpr float crouchHalfHeight = 25.0f;
        static constexpr float proneHalfHeight  = 15.0f;
        static constexpr float halfWidth        = 15.0f;
    };

    struct Seeding
    {
        static constexpr float coverage        = 60.0f;
        static constexpr float ringRadius[2]   = { 20.0f, 40.0f };
        static constexpr int   slideReachSteps = 4;
    };


    struct Bridge
    {
        static constexpr int   rimLinks = 5;
        static constexpr float reach    = 240.0f;
        static constexpr float riseMax  = 100.0f;
    };

    struct LadderLink
    {
        static constexpr float probeReach = 60.0f;
        static constexpr float grabMid    = 34.0f;
        static constexpr float grabHalf   = 26.0f;
        static constexpr float topSearch  = 120.0f;
        static constexpr float climbGap   = 2.0f;
        static constexpr float crestLift  = 18.0f;
        static constexpr float standOff   = 20.0f;
    };

    struct NavLimits
    {
        static constexpr int rawNodes      = 65536;
        static constexpr int nodeLinks     = 16;
        static constexpr int finalNodes    = 32768;
        static constexpr int finalChildren = 262144;
        static constexpr int seeds         = 512;
    };

    enum RawLinkFlag : unsigned char
    {
        RawLinkCrouch = 1,
        RawLinkOver   = 4,
        RawLinkJumpFirst = 8,
    };

    struct RawNode
    {
        float origin[3];
        unsigned char type;
        bool removed;
        bool isSeed;
        bool isPlayerSeed;
        unsigned char linkCount;
        unsigned short links[NavLimits::nodeLinks];
        unsigned char linkKind[NavLimits::nodeLinks];
        unsigned char linkFlags[NavLimits::nodeLinks];
        unsigned char removedBy;
        unsigned char fillLinks;
        unsigned char region;
    };

    enum RemoveStage : unsigned char
    {
        RemovedNever = 0,
        RemovedContract,
        RemovedPocket,
        RemovedSpur,
        RemovedIsland,
        RemovedTrap,
        RemovedStranded,
        RemovedHurt,
        RemoveStageCount,
    };

    struct GroundHit
    {
        bool isValid;
        bool needsCrouch;
        bool isSlope;
        bool isRayStartSolid;
        float z;
        float rayZ;
        float normalZ;
        float rayNormalZ;
    };

    struct TraceHit
    {
        float fraction;
        float normalZ;
        float normal[3];
        int hitType;
        int hitId;
        int surfaceFlags;
        int contents;
        bool isStartSolid;
    };

    struct MantleGeometry
    {
        bool hasFace;
        bool isFlagged;
        bool isOver;
        bool isValid;
        bool needsCrouch;
        bool needsJump;
        bool hasFooting;
        float faceDistance;
        float faceNormalZ;
        float ledgeDepth;
        float ledgeZ;
        float ledgeNormalZ;
        float landing[3];
        const char* refusal;
    };

    struct LadderHit
    {
        bool isValid;
        bool needsJump;
        float bottom[3];
        float top[3];
        float normal[2];
    };


    void Report(const char* format, ...);
    void ReportFile(const char* format, ...);
    void ReportCapped(int line, int consoleCap, const char* format, ...);
    void ReportBegin(const char* mapName, bool append);
    void ReportEnd();
    int  NowMs();

    extern bool probeVerbose;
    extern int traceCount;
    extern int statRayMiss;
    extern int statRayStartSolid;
    extern int statRaySlope;
    extern int statRayZero;
    extern int statMantleFaces;
    extern int statMantleUnflagged;
    extern int statMantleSlopes;
    extern int statMantleNoApproach;
    extern int statMantleWalled;
    extern int statMantleLinks;
    extern int statMantleOver;
    extern int statMantleEngineRefused;
    extern int statHopLinks;
    extern int statSlideLinks;
    extern int statLadderLinks;
    extern int statLadderFaces;
    extern int statLadderNoTop;
    extern int statLadderBlocked;
    extern int statLadderJumpLinks;
    void ResetTraceStats();
    float TraceWorld(const float* start, const float* end, const Bounds* bounds, float* outNormalZ);
    TraceHit TraceFull(const float* start, const float* end, const Bounds* bounds, int contentmask);
    bool GroundRay(float x, float y, float fromZ, float depth, float* outZ, float* outNormalZ);
    bool GroundRayBox(float x, float y, float fromZ, float depth, float halfWidth, float* outZ, float* outNormalZ);
    bool IsInsideSolid(float x, float y, float z);
    GroundHit SnapBesideSolid(float x, float y, float fromZ, const float* parent, float* outX, float* outY);
    bool ClearThroughGlass(const float* start, const float* end, const Bounds* bounds);
    GroundHit SnapToGround(float x, float y, float fromZ, float depth);
    GroundHit GroundFitNoGlass(float x, float y, float ledgeZ);
    bool HasShoulderRoom(float x, float y, float z, bool crouch, float* outPushX = nullptr, float* outPushY = nullptr);
    bool HasSolidFooting(float x, float y, float z);
    bool HasPathFooting(float x, float y, float z);
    bool CanWalk(const float* from, const float* to);
    bool CanWalkCrouched(const float* from, const float* to);
    bool CanDrop(const float* from, const float* to);
    bool CanDropDeep(const float* from, const float* to);
    bool MarchFromNode(const float* start, int label, float x, float y, float z, char* outLine, int outSize);
    bool CanSlideDown(const float* from, const float* to);
    bool CanHop(const float* from, const float* to);
    bool CanHopOver(const float* from, const float* to);
    bool FindOpening(const float* from, const float* to, float outNear[3], float outFar[3]);
    struct DoorPath
    {
        GroundHit nearGround;
        GroundHit farGround;
        float nearAt[3];
        float farAt[3];
        bool isFarDrop;
        bool canReturn;
    };
    bool FindDoorPath(const float* from, const float* to, bool allowDrop, DoorPath* out);
    MantleGeometry ProbeMantle(const float* from, float dirX, float dirY);
    bool FindLadder(const float* from, float dirX, float dirY, LadderHit* out);
    bool IsInsidePlayerClip(float x, float y, float z);
    int  SurfaceFlagsUnder(float x, float y, float z);

    unsigned long LoadedStamp();
    static constexpr int annotationRevision = 2;
    static constexpr int annotationRevisionNoWallbangs = 1;

    struct WorldLimits
    {
        static constexpr int hurtVolumes   = 64;
        static constexpr int objectives    = 64;
        static constexpr int dynamicSolids = 64;
    };

    void ScanWorldEntities();
    int  HurtVolumeCount();
    bool IsInHurtVolume(const float* point);
    int  ObjectiveCount();
    const float* ObjectivePosition(int index);
    const char* ObjectiveName(int index);
    const char* ObjectiveGametype(int index);
    int  DynamicSolidCount();
    void SuppressDynamicSolids(bool suppress);
    const char* ClassnameText(unsigned short id);

    extern RawNode rawNodes[NavLimits::rawNodes];
    extern int rawCount;
    void ResetGraph();
    bool PopFrontier(int* outNode);
    bool HasLink(int from, int to);
    void AddLink(int from, int to, waypoints::LinkKind kind = waypoints::LinkWalk, unsigned char flags = 0);
    void RemoveLink(int from, int to);
    waypoints::LinkKind LinkKindOf(int from, int to);
    unsigned char LinkFlagsOf(int from, int to);
    void SetLinkFlags(int from, int to, unsigned char flags);
    bool LinkIfWalkable(int a, int b);
    int FindNearbyNode(float x, float y, float z);
    int FindNearbyNodeWithin(float x, float y, float z, float heightTolerance);
    int FindOtherNearbyNode(float x, float y, float z, int excludedNode);
    int CollectNodesWithin(float x, float y, float radius, int* out, int maxOut);
    int AddNode(const GroundHit& ground, float x, float y);
    void RemoveNode(int nodeIndex);
    void SweepDanglingLinks();
    float Distance3(const float* from, const float* to);
    float Distance2(const float* from, const float* to);
    extern int statNodeCapHits;
    extern int statLinkCapHits;
    int  RefusedLinkCount();
    bool RefusedLinkAt(int index, float outFrom[3], float outTo[3], unsigned char* outKind);
    extern unsigned char removeStage;
    const char* RemoveStageName(unsigned char stage);

    extern float seedPositions[NavLimits::seeds][3];
    extern bool seedIsObjective[NavLimits::seeds];
    extern int seedCount;
    extern int playerSeedCount;
    void SeedGraph();
    void ExpandNode(int nodeIndex);
    void ReportFillStats();

    int TrimMantleShortcuts();
    int TrimMantleDuplicates();
    int TrimMantlePockets();
    int TrimCrouchShortcuts();
    int PruneGraph();
    int BridgeStrandedRegions();
    bool IsProtectedRaw(int nodeIndex);

    void FileNameFor(const char* mapName, char* out, int outSize);
    void SaveActiveGraph(const char* mapName);
    void CheckWorldReader(int rays);
    int  LoadedRevision();
    int  HoleCount();
    bool HoleAt(int index, float outCentre[3], int* outCells, int* outKind);
    int  RegionCount();
}

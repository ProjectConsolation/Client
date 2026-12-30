#pragma once

// The animation player plays single animations by name on a DObj, without an animation tree. Cover, dashes and
// scenes use it. Its animations are kept in priorities; within one, the newest is on top and those under it fade
// away. The original is the C++ namespace Player (AnimationPlayer.cpp and its neighbours).
//
// It also has "meta animations" (MetaAnimLinearBlend, YawPitchMetaAnim), which mix animations by a parameter. No
// function of the multiplayer DLL starts one (its only entry, 0x1034EF10, is never called), so they are not here.
// See docs/ANIMATION.md.

#include "dobj.h"

#include <memory>
#include <mutex>
#include <vector>

namespace qos::Player
{

struct AnimPose
{
    DObjAnimMat matrices[DOBJ_MAX_PARTS];
    uint32_t validBits[DOBJ_MAX_PART_BITS]; // bones that have a matrix

    AnimPose()
    {
        Clear();
    }
    void Clear()
    {
        memset(validBits, 0, sizeof(validBits));
    }
    // Moves this pose towards other; bones only one of them has are taken as they are.
    void BlendWithMe(float weight, const AnimPose &other);
    void ApplyToDObj(DObj_s *obj, const uint32_t *ignorePartBits) const;
};

// Changes how an animation comes in: the blend can follow something else than time.
class AnimModifier
{
public:
    virtual ~AnimModifier() = default;
    virtual void Update(float dtime) = 0;
    virtual void CopyFrom(const AnimModifier &other) = 0;
    virtual std::unique_ptr<AnimModifier> Clone() const = 0;
    virtual bool HasBlend() const = 0;
    virtual float GetBlend(float dtime, float invDuration, float duration, float time) = 0;
    virtual bool IsBlendDone() const = 0;
};

// jb_mp_s: vtable functions 0x101D5690 to 0x101D5810
class CoverAnimModifier final : public AnimModifier
{
public:
    enum BlendType : int32_t
    {
        BLEND_LINEAR = 0,
        BLEND_CURVE = 1,
        BLEND_POWER = 2, // (time / duration) squared power times
    };
    void Update(float dtime) override
    {
        m_time += dtime;
    }
    void CopyFrom(const AnimModifier &other) override;
    std::unique_ptr<AnimModifier> Clone() const override;
    bool HasBlend() const override
    {
        return true;
    }
    float GetBlend(float dtime, float invDuration, float duration, float time) override;
    bool IsBlendDone() const override
    {
        return m_blend >= 1.0f;
    }

    float m_blend = 0.0f;
    float m_time = 0.0f;
    float m_duration = 0.0f;
    BlendType m_type = BLEND_LINEAR;
    int32_t m_graph = 0; // for BLEND_CURVE: one of the input graphs of the aim assist
    int32_t m_power = 1;
};

struct AnimDesc
{
    enum Type : int32_t
    {
        TYPE_XANIM = 0,
        TYPE_XTREE = 1, // the animation tree of the object
    };
    Type type = TYPE_XANIM;
    const char *name = nullptr;
};

// One animation in the pool of the player. Either an animation or the tree.
class CommonInstance
{
public:
    CommonInstance(DObj_s *obj, const AnimDesc &desc);
    CommonInstance(DObj_s *obj, const CommonInstance &other);
    ~CommonInstance();
    CommonInstance &operator=(const CommonInstance &) = delete;

    void AttachToDObj(DObj_s *obj);
    void DetachFromDObj();
    bool DoesAnimMatch(const AnimDesc &desc) const;
    void Advance(float dtime, bool isClient, bool notify);
    void UpdateOldTime(float dtime, bool isClient);
    void ProcessClientSignals(uint32_t notifyName, float time, float oldTime);
    void ProcessServerSignals(uint32_t notifyName, float time, float oldTime, float dtime);
    float ModifyDeltaForServerSignals(float time, float oldTime, float dtime);
    void GetRelTraj(float *rot, float *trans, float time, float oldTime) const;
    void GetAbsTraj(float *rot, float *trans, float time) const;
    // Only for an animation.
    void GetPose(AnimPose *pose, float time, const uint32_t *ignorePartBits);

    AnimDesc::Type type;
    DObj_s *obj;
    XAnimParts *parts = nullptr;
    float duration = 1.0f; // seconds
    float invDuration = 1.0f;
    bool loop = false;

private:
    void SetTimes(float time, float oldTime);
    void SetSignalTimes(float time, float oldTime);
    void SetNotifyName(uint32_t notifyName);

    XAnimInfo m_info = {};
};

class AnimState
{
public:
    enum Status : int32_t
    {
        BLENDING_IN = 0,
        FULL = 1,
        START_BLEND_OUT = 2,
        BLENDING_OUT = 3,
        DONE = 4,
    };

    AnimState(DObj_s *obj, uint32_t id, float priority, const AnimDesc &desc, float startTime, float blendInTime,
              float speed, std::unique_ptr<AnimModifier> modifier);
    AnimState(DObj_s *obj, const AnimState &other);
    ~AnimState();

    void CopyFrom(const AnimState &other);
    // True when it covers what is under it.
    bool Advance(float dtime, bool isClient, bool notify, uint32_t notifyName);
    float ModifyDeltaForServerSignals(float dtime);
    float GetBlend() const;

    float priority;
    uint32_t id;
    Status status = BLENDING_IN;
    // In lengths of the animation; it goes on over 1, also when it does not loop.
    float time;
    float oldTime;
    float unknown_20; // the old time before the last step
    float lastClientTime;
    float blend = 0.0f;
    float blendInTime = 0.0f; // in lengths of the animation
    float blendOutDelta = 0.0f;
    float blendOutStart = 0.0f;
    float blendOutFrac = 0.0f;
    float blendOutRate = 10000.0f;
    float speed;
    CommonInstance instance;
    std::unique_ptr<AnimModifier> modifier;
    bool isLocalPlayer;
    std::shared_ptr<AnimState *> self; // what the handles point to
};

class AnimationPlayer;

// Stays valid when its animation is gone; it then does nothing.
class AnimHandle
{
public:
    AnimHandle() = default;
    bool IsValid() const
    {
        return m_state && *m_state;
    }
    float GetTimeSec() const;
    float GetNormTime() const;
    float GetTimeToEnd() const;
    float GetDuration() const;
    // The newest of its priority, and not on its way out. jb_mp_s: 0x10114470, and the opposite 0x1041E9B0
    bool IsActive() const;
    bool HasEnded() const;              // at the end of an animation that does not loop
    float GetSpeed() const;             // 1 for none
    float GetPositionSec() const;       // within one run of the animation. jb_mp_s: 0x1041E940
    float GetRemainingTime() const;     // of this run, at the speed it has. jb_mp_s: 0x1041E870
    void SetStartTime(float time);      // as if it had always been there; also for the notetracks of the client
    void SetTimeNorm(float time);
    void SetAnimSpeed(float speed);
    void BlendOut(float blendOutTime);
    void KillAnim();

private:
    friend class AnimationPlayer;
    AnimHandle(AnimationPlayer *player, std::shared_ptr<AnimState *> state)
        : m_player(player), m_state(std::move(state))
    {
    }
    AnimationPlayer *m_player = nullptr;
    std::shared_ptr<AnimState *> m_state;
};

class AnimationPlayer
{
public:
    explicit AnimationPlayer(DObj_s *obj);
    ~AnimationPlayer();
    AnimationPlayer(const AnimationPlayer &) = delete;
    AnimationPlayer &operator=(const AnimationPlayer &) = delete;

    // Times are in seconds. forceNew: starts again although the same animation is on top. syncTime: starts at the
    // time of the looping animation that was on top.
    AnimHandle PlayAnim(const AnimDesc &desc, float priority, float blendInTime, float speed, bool forceNew,
                        bool syncTime, float startTime, std::unique_ptr<AnimModifier> modifier = nullptr);
    void SetNotifyName(uint32_t notifyName);
    void SetPaused(bool paused);

    void AttachToDObj(DObj_s *obj);
    void DetachFromDObj();
    // Makes this player play what other plays. States that are in both keep their notify times.
    void TransferFrom(const AnimationPlayer &other);

    // False when a server notetrack cut the step short.
    bool Advance(float dtime, bool isClient, bool notify);
    void UpdateOldTime(float dtime, bool isClient);
    // The motion of the base animation: the newest one of priority 0.
    void GetRelTraj(float *rot, float *trans);
    void GetAbsTraj(float *rot, float *trans);
    float GetBaseAnimTime();
    void GetPose(DObj_s *obj, const uint32_t *partBits);

private:
    friend class AnimHandle;
    using StateList = std::vector<std::unique_ptr<AnimState>>;

    AnimState *GetBaseState();
    size_t EndOfPriority(const StateList &states, size_t first) const;
    void StartBlendOut(AnimState *state, float blendOutTime);
    void RemoveState(const AnimState *state);

    StateList m_states; // highest priority first, newest first within one
    uint32_t m_nextStateId = 0;
    uint16_t m_notifyName;
    DObj_s *m_obj;
    std::recursive_mutex m_mutex; // the DLL's PlayerMutex, which also lets several readers in
    uint32_t m_uniqueId;          // copies share it
    bool m_paused = false;
};

} // namespace qos::Player

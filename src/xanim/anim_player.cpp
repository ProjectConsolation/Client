#include "anim_player.h"

#include "database/zone/zone_registry.h"
#include "database/zone/zone_stream.h"
#include "xanim_math.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace qos::Player
{

using namespace anim_math;

constexpr float NEARLY_ONE = 0.99999988f;
constexpr size_t MAX_STATES_UNDER_NEWEST = 5;

static uint32_t Player_InternString(const char *text)
{
    return g_xanimHooks.internString ? g_xanimHooks.internString(text) : Zone_InternString(text);
}

// Part of a time that is counted in lengths of the animation.
static float Player_WrapTime(float time, bool loop)
{
    if (loop)
        return time - (float)(int32_t)time;
    return time > 1.0f ? 1.0f : time;
}

// ---- AnimPose ----

// jb_mp_s: 0x101D7B60. The angle whose cosine is x, for 0 to 1.
static float Player_FastAcos(float x)
{
    return 1.570796251296997f - (x * 60.0f + x * x * x * -17.0f) / (x * x * -27.0f + 60.0f);
}

// jb_mp_s: 0x101D7AC0
static float Player_FastSin(float x)
{
    const float y = fabsf(x) * x * -0.40528473f + 1.2732395f * x;
    return (fabsf(y) * y - y) * 0.225f + y;
}

// jb_mp_s: 0x101D7C60
void AnimPose::BlendWithMe(float weight, const AnimPose &other)
{
    for (uint32_t bone = 0; bone < (uint32_t)DOBJ_MAX_PARTS; ++bone)
    {
        if (!PartBits_Test(other.validBits, bone))
            continue;
        const DObjAnimMat &from = other.matrices[bone];
        DObjAnimMat &to = matrices[bone];
        if (weight == 1.0f || !PartBits_Test(validBits, bone))
        {
            to = from;
            continue;
        }
        const float dot = from.quat[0] * to.quat[0] + from.quat[1] * to.quat[1] + from.quat[2] * to.quat[2] +
                          from.quat[3] * to.quat[3];
        float toWeight = 1.0f - weight;
        float fromWeight = weight;
        if (fabsf(dot) <= 0.99f)
        {
            const float angle = Player_FastAcos(fabsf(dot));
            const float sinAngle = Player_FastSin(angle);
            toWeight = Player_FastSin(toWeight * angle) / sinAngle;
            fromWeight = Player_FastSin(fromWeight * angle) / sinAngle;
        }
        if (std::signbit(dot))
            fromWeight = -fromWeight;
        for (int32_t i = 0; i < 4; ++i)
            to.quat[i] = from.quat[i] * fromWeight + to.quat[i] * toWeight;
        for (int32_t i = 0; i < 3; ++i)
            to.trans[i] = (from.trans[i] - to.trans[i]) * weight + to.trans[i];
    }
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
        validBits[i] |= other.validBits[i];
}

// jb_mp_s: 0x101D80B0, 0x101D7F20
void AnimPose::ApplyToDObj(DObj_s *obj, const uint32_t *ignorePartBits) const
{
    DObjAnimMat *mat = obj->skel.mat;
    int32_t bone = 0;
    for (int32_t m = 0; m < obj->numModels; ++m)
    {
        const XModel *model = obj->models[m];
        for (int32_t i = 0; i < model->numBones; ++i, ++bone, ++mat)
        {
            if (PartBits_Test(ignorePartBits, bone))
                continue;
            if (PartBits_Test(validBits, bone))
            {
                *mat = matrices[bone];
                continue;
            }
            *mat = {};
            const int32_t child = i - model->numRootBones;
            for (int32_t q = 0; q < 4; ++q)
                mat->quat[q] = child < 0 ? (q == 3 ? 1.0f : 0.0f) : model->quats[child][q] * SHORT_TO_QUAT;
        }
    }
}

// ---- CoverAnimModifier ----

// jb_mp_s: 0x101D56C0
void CoverAnimModifier::CopyFrom(const AnimModifier &other)
{
    const CoverAnimModifier *from = dynamic_cast<const CoverAnimModifier *>(&other);
    if (!from)
        return;
    m_blend = from->m_blend;
    m_duration = from->m_duration;
    m_type = from->m_type;
}

// jb_mp_s: 0x101D5810. The time, curve and power start again.
std::unique_ptr<AnimModifier> CoverAnimModifier::Clone() const
{
    auto clone = std::make_unique<CoverAnimModifier>();
    clone->CopyFrom(*this);
    return clone;
}

// jb_mp_s: 0x101D5740
float CoverAnimModifier::GetBlend(float dtime, float, float, float)
{
    switch (m_type)
    {
    case BLEND_LINEAR:
        m_blend = dtime / m_duration + m_blend;
        break;
    case BLEND_CURVE:
        m_blend = m_time / m_duration;
        if (g_xanimHooks.getBlendGraphValue)
            m_blend = g_xanimHooks.getBlendGraphValue(m_graph, m_blend);
        break;
    case BLEND_POWER:
        m_blend = m_time / m_duration;
        for (int32_t i = 0; i < m_power; ++i)
            m_blend *= m_blend;
        break;
    }
    return m_blend;
}

// ---- CommonInstance ----

// jb_mp_s: 0x101D47C0
CommonInstance::CommonInstance(DObj_s *obj, const AnimDesc &desc) : type(desc.type), obj(obj)
{
    if (type != AnimDesc::TYPE_XANIM)
        return;
    parts = g_xanimHooks.findAnim ? g_xanimHooks.findAnim(desc.name)
                                  : DB_FindXAsset<XAnimParts>(ASSET_TYPE_XANIMPARTS, desc.name);
    duration = 1.0f / parts->frequency;
    invDuration = parts->frequency;
    loop = parts->bLoop;
    AttachToDObj(obj);
}

// jb_mp_s: 0x101D45A0
CommonInstance::CommonInstance(DObj_s *obj, const CommonInstance &other)
    : type(other.type), obj(obj), parts(other.parts), duration(other.duration), invDuration(other.invDuration),
      loop(other.loop)
{
    // The DLL shares the bone map of the other one. Making it anew gives the same map for the same models.
    if (type == AnimDesc::TYPE_XANIM)
        AttachToDObj(obj);
}

CommonInstance::~CommonInstance()
{
    XExtCleanupXAnimInfo(&m_info);
}

// jb_mp_s: 0x101D88E0
void CommonInstance::AttachToDObj(DObj_s *newObj)
{
    obj = newObj;
    if (type != AnimDesc::TYPE_XANIM)
        return;
    XExtCleanupXAnimInfo(&m_info);
    if (!obj)
        return;
    XExtSetupXAnimInfo(&m_info, obj, parts);
    m_info.state.goalWeight = 1.0f;
    m_info.state.weight = 1.0f;
    m_info.state.rate = 1.0f;
}

void CommonInstance::DetachFromDObj()
{
    AttachToDObj(nullptr);
}

// jb_mp_s: 0x101D4300
bool CommonInstance::DoesAnimMatch(const AnimDesc &desc) const
{
    return desc.type == type && (type == AnimDesc::TYPE_XTREE || !strcmp(desc.name, parts->name));
}

// jb_mp_s: 0x101D8330
void CommonInstance::SetTimes(float time, float oldTime)
{
    XAnimState &state = m_info.state;
    if (loop)
    {
        const auto cycles = [](float t) { return (int16_t)((int32_t)t < 0x7FFF ? (int32_t)t : 0x7FFF); };
        state.cycleCount = cycles(time);
        state.oldCycleCount = cycles(oldTime);
        state.currentAnimTime = time - (float)(int32_t)time;
        state.oldTime = oldTime - (float)(int32_t)oldTime;
    }
    else
    {
        state.cycleCount = 0;
        state.oldCycleCount = 0;
        state.currentAnimTime = time >= 1.0f ? NEARLY_ONE : time;
        state.oldTime = oldTime >= 1.0f ? NEARLY_ONE : oldTime;
    }
    m_info.notifyIndex = -1;
}

// The same, but an animation that does not loop reaches 1.
void CommonInstance::SetSignalTimes(float time, float oldTime)
{
    SetTimes(time, oldTime);
    if (!loop)
    {
        m_info.state.currentAnimTime = time >= 1.0f ? 1.0f : time;
        m_info.state.oldTime = oldTime < 1.0f ? oldTime : 1.0f;
    }
}

void CommonInstance::SetNotifyName(uint32_t notifyName)
{
    // Not counted: the player holds the string.
    m_info.notifyName = (uint16_t)notifyName;
}

// jb_mp_s: 0x101D4270
void CommonInstance::Advance(float dtime, bool isClient, bool notify)
{
    if (type != AnimDesc::TYPE_XTREE || !obj->tree || !obj->tree->children)
        return;
    if (isClient)
    {
        XAnimState syncState = {};
        bool childHasTime = false;
        XAnimUpdateOldTime(obj, obj->tree->children, &syncState, dtime, true, &childHasTime);
        if (!obj->tree->children)
            return;
    }
    XAnimUpdateTimeAndNotetrack(obj, obj->tree->children, dtime, notify);
}

// jb_mp_s: 0x101D48E0
void CommonInstance::UpdateOldTime(float dtime, bool isClient)
{
    if (type != AnimDesc::TYPE_XTREE || isClient || !obj || !obj->tree || !obj->tree->children)
        return;
    XAnimState syncState = {};
    bool childHasTime = false;
    XAnimUpdateOldTime(obj, obj->tree->children, &syncState, dtime, true, &childHasTime);
}

// jb_mp_s: 0x101D86E0
void CommonInstance::ProcessClientSignals(uint32_t notifyName, float time, float oldTime)
{
    if (type != AnimDesc::TYPE_XANIM)
        return;
    SetSignalTimes(time, oldTime);
    SetNotifyName(notifyName);
    XExtProcessClientSignals(&m_info, time - oldTime, obj);
}

// jb_mp_s: 0x101D89B0
void CommonInstance::ProcessServerSignals(uint32_t notifyName, float time, float oldTime, float dtime)
{
    if (type != AnimDesc::TYPE_XANIM)
        return;
    SetSignalTimes(time, oldTime);
    SetNotifyName(notifyName);
    XExtProcessServerSignals(&m_info, dtime, obj);
}

// jb_mp_s: 0x101D4510, 0x101D87A0
float CommonInstance::ModifyDeltaForServerSignals(float time, float oldTime, float dtime)
{
    if (type == AnimDesc::TYPE_XTREE)
        return XExtModifyDeltaXTreeForServerSignals(dtime, obj);
    SetSignalTimes(time, oldTime);
    SetNotifyName(0xFFFF); // any name: only the time is wanted
    return XExtModifyDeltaForServerSignals(&m_info, dtime, obj);
}

// jb_mp_s: 0x101D4380, 0x101D85E0
void CommonInstance::GetRelTraj(float *rot, float *trans, float time, float oldTime) const
{
    if (type == AnimDesc::TYPE_XTREE)
        XExtGetTrajFromXTree(obj, 0, false, false, rot, trans);
    else
        XExtGetTrajRelFromXAnim(parts, rot, trans, Player_WrapTime(time, loop), Player_WrapTime(oldTime, loop));
}

// jb_mp_s: 0x101D43F0
void CommonInstance::GetAbsTraj(float *rot, float *trans, float time) const
{
    if (type == AnimDesc::TYPE_XTREE)
        XExtGetTrajFromXTree(obj, 0, true, true, rot, trans);
    else
        XExtGetTrajAbsFromXAnim(parts, rot, trans, Player_WrapTime(time, loop));
}

// Scenes have cuts ("anim_jumpcut"). The frame before one is shown until the cut, not mixed with the frame after it.
// jb_mp_s: 0x101D8230 (the name BG_PlayerToEntityProcessEvents there is wrong)
static void Player_SnapToJumpCut(XAnimInfo *info)
{
    static const uint32_t jumpCut = Player_InternString("anim_jumpcut");
    const XAnimParts *parts = info->parts;
    if (parts->notifyCount <= 1 || !parts->numframes)
        return;
    const float frames = parts->framerate / parts->frequency;
    const int32_t frame = (int32_t)((double)info->state.currentAnimTime * frames);
    const float frameTime = (float)frame / frames;
    for (int32_t i = 0; i < parts->notifyCount - 1; ++i)
    {
        const XAnimNotifyInfo &notify = parts->notify[i];
        if (notify.time < frameTime || (float)(frame + 2) / frames <= notify.time || notify.name != jumpCut)
            continue;
        info->state.currentAnimTime =
            info->state.currentAnimTime <= notify.time ? frameTime : (float)(frame + 1) / frames;
        return;
    }
}

// jb_mp_s: 0x101D8850
void CommonInstance::GetPose(AnimPose *pose, float time, const uint32_t *ignorePartBits)
{
    SetTimes(time, time);
    Player_SnapToJumpCut(&m_info);
    XExtCalcPose(obj, &m_info, ignorePartBits, pose->matrices, pose->validBits);
}

// ---- AnimState ----

// jb_mp_s: 0x101D5200
AnimState::AnimState(DObj_s *obj, uint32_t id, float priority, const AnimDesc &desc, float startTime,
                     float blendInSeconds, float speed, std::unique_ptr<AnimModifier> modifier)
    : priority(priority), id(id), speed(speed), instance(obj, desc), modifier(std::move(modifier)),
      isLocalPlayer((obj->flags & DOBJ_FLAG_LOCAL_PLAYER) != 0), self(std::make_shared<AnimState *>(this))
{
    time = oldTime = unknown_20 = lastClientTime = instance.invDuration * startTime;
    if (blendInSeconds == 0.0f)
    {
        blend = 1.0f;
        status = FULL;
    }
    else
    {
        blendInTime = instance.invDuration * blendInSeconds;
    }
}

// jb_mp_s: 0x101D5010
AnimState::AnimState(DObj_s *obj, const AnimState &other)
    : priority(other.priority), id(other.id), status(other.status), time(other.time), oldTime(other.oldTime),
      unknown_20(other.unknown_20), lastClientTime(other.oldTime), blend(other.blend),
      blendInTime(other.blendInTime), blendOutDelta(other.blendOutDelta), blendOutStart(other.blendOutStart),
      blendOutFrac(other.blendOutFrac), blendOutRate(other.blendOutRate), speed(other.speed),
      instance(obj, other.instance), modifier(other.modifier ? other.modifier->Clone() : nullptr),
      isLocalPlayer((obj->flags & DOBJ_FLAG_LOCAL_PLAYER) != 0), self(std::make_shared<AnimState *>(this))
{
}

AnimState::~AnimState()
{
    *self = nullptr;
}

// jb_mp_s: 0x101D4A10
void AnimState::CopyFrom(const AnimState &other)
{
    priority = other.priority;
    id = other.id;
    status = other.status;
    time = other.time;
    // The local player predicts: it must not show the step again.
    oldTime = isLocalPlayer ? other.time : other.oldTime;
    unknown_20 = other.unknown_20;
    blend = other.blend;
    blendInTime = other.blendInTime;
    blendOutDelta = other.blendOutDelta;
    blendOutStart = other.blendOutStart;
    blendOutFrac = other.blendOutFrac;
    blendOutRate = other.blendOutRate;
    speed = other.speed;
    if (other.modifier)
    {
        if (modifier)
            modifier->CopyFrom(*other.modifier);
        else
            modifier = other.modifier->Clone(); // cannot happen in the DLL, which would crash
    }
}

// jb_mp_s: 0x101D4AC0
float AnimState::GetBlend() const
{
    if (status == FULL)
        return 1.0f;
    const double angle = blend * 3.141592741012573 - 3.141592741012573;
    return (float)((cos(angle) + 1.0) * 0.5);
}

// jb_mp_s: 0x101D4E40
float AnimState::ModifyDeltaForServerSignals(float dtime)
{
    const float step = dtime * speed;
    const float modified = instance.ModifyDeltaForServerSignals(time, oldTime, step);
    return modified == step ? dtime : modified / speed;
}

// jb_mp_s: 0x101D53C0
bool AnimState::Advance(float dtime, bool isClient, bool notify, uint32_t notifyName)
{
    const float timeBefore = time;
    const float step = speed * dtime;
    unknown_20 = oldTime;
    time = step * instance.invDuration + oldTime;
    if (modifier)
        modifier->Update(step);

    if (status == BLENDING_IN)
    {
        bool done;
        if (modifier && modifier->HasBlend())
        {
            blend = modifier->GetBlend(dtime, instance.invDuration, instance.duration, time);
            done = modifier->IsBlendDone();
        }
        else
        {
            blend += blendInTime == 0.0f ? 0.0f : dtime * instance.invDuration / blendInTime;
            done = blend >= 1.0f;
        }
        if (done)
        {
            blend = 1.0f;
            status = FULL;
        }
    }
    else if (status == START_BLEND_OUT || status == BLENDING_OUT)
    {
        status = BLENDING_OUT;
        blendOutFrac = blendOutRate * dtime + blendOutFrac;
        if (blendOutFrac > 1.0f)
            blendOutFrac = 1.0f;
        blend = blendOutFrac * blendOutDelta + blendOutStart;
        if (blendOutFrac == 1.0f)
        {
            blend = 0.0f;
            status = DONE;
        }
    }

    instance.Advance(dtime, isClient, notify);
    if (notify)
    {
        if (!isClient)
        {
            instance.ProcessServerSignals(notifyName, timeBefore, oldTime, step);
        }
        else if (lastClientTime >= 0.0f && time >= lastClientTime)
        {
            instance.ProcessClientSignals(notifyName, time, lastClientTime);
            lastClientTime = time;
        }
    }
    return blend == 1.0f;
}

// ---- AnimHandle ----

float AnimHandle::GetTimeSec() const
{
    return IsValid() ? (*m_state)->time * (*m_state)->instance.duration : 0.0f;
}

float AnimHandle::GetNormTime() const
{
    return IsValid() ? (*m_state)->time : 0.0f;
}

float AnimHandle::GetDuration() const
{
    return IsValid() ? (*m_state)->instance.duration : 0.0f;
}

float AnimHandle::GetTimeToEnd() const
{
    return IsValid() ? (1.0f - (*m_state)->time) * (*m_state)->instance.duration : 0.0f;
}

bool AnimHandle::IsActive() const
{
    if (!IsValid())
        return false;
    std::lock_guard lock(m_player->m_mutex);
    const AnimState *const state = *m_state;
    for (const auto &other : m_player->m_states)
    {
        if (other->priority == state->priority)
            return other.get() == state && state->status != AnimState::BLENDING_OUT;
    }
    return false;
}

bool AnimHandle::HasEnded() const
{
    return IsValid() && !(*m_state)->instance.loop && (*m_state)->time >= 1.0f;
}

float AnimHandle::GetSpeed() const
{
    return IsValid() ? (*m_state)->speed : 1.0f;
}

static float AnimState_GetPosition(const AnimState &state)
{
    if (state.instance.loop)
        return (float)std::fmod((double)state.time, 1.0);
    return std::clamp(state.time, 0.0f, 1.0f);
}

float AnimHandle::GetPositionSec() const
{
    return IsValid() ? (*m_state)->instance.duration * AnimState_GetPosition(**m_state) : 0.0f;
}

float AnimHandle::GetRemainingTime() const
{
    if (!IsValid())
        return 0.0f;
    const AnimState &state = **m_state;
    const float left = (float)(1.0 - AnimState_GetPosition(state));
    return left * state.instance.duration / state.speed;
}

void AnimHandle::SetStartTime(float time)
{
    if (!IsValid())
        return;
    std::lock_guard lock(m_player->m_mutex);
    AnimState *state = *m_state;
    state->time = state->oldTime = state->lastClientTime = time;
}

void AnimHandle::SetTimeNorm(float time)
{
    if (!IsValid())
        return;
    std::lock_guard lock(m_player->m_mutex);
    AnimState *state = *m_state;
    state->time = state->oldTime = state->unknown_20 = time;
}

void AnimHandle::SetAnimSpeed(float speed)
{
    if (IsValid())
        (*m_state)->speed = speed;
}

void AnimHandle::BlendOut(float blendOutTime)
{
    if (IsValid())
        m_player->StartBlendOut(*m_state, blendOutTime);
}

void AnimHandle::KillAnim()
{
    if (IsValid())
        m_player->RemoveState(*m_state);
}

// ---- AnimationPlayer ----

static std::atomic<uint32_t> s_nextPlayerId;

// jb_mp_s: 0x101D6B00
AnimationPlayer::AnimationPlayer(DObj_s *obj)
    : m_notifyName((uint16_t)Player_InternString("anim_notetrack")), m_obj(obj), m_uniqueId(++s_nextPlayerId)
{
}

AnimationPlayer::~AnimationPlayer() = default;

// jb_mp_s: 0x101D68A0
void AnimationPlayer::SetNotifyName(uint32_t notifyName)
{
    std::lock_guard lock(m_mutex);
    if (g_xanimHooks.addRefToString)
        g_xanimHooks.addRefToString(notifyName);
    if (g_xanimHooks.removeRefToString)
        g_xanimHooks.removeRefToString(m_notifyName);
    m_notifyName = (uint16_t)notifyName;
}

// jb_mp_s: 0x101D62D0
void AnimationPlayer::SetPaused(bool paused)
{
    std::lock_guard lock(m_mutex);
    m_paused = paused;
}

size_t AnimationPlayer::EndOfPriority(const StateList &states, size_t first) const
{
    size_t end = first;
    while (end < states.size() && states[end]->priority == states[first]->priority)
        ++end;
    return end;
}

// jb_mp_s: 0x10114AD0
AnimState *AnimationPlayer::GetBaseState()
{
    if (m_states.empty() || m_states.back()->priority != 0.0f)
        return nullptr;
    size_t i = m_states.size() - 1;
    while (i && m_states[i - 1]->priority == 0.0f)
        --i;
    return m_states[i].get();
}

// jb_mp_s: 0x101D7340
AnimHandle AnimationPlayer::PlayAnim(const AnimDesc &desc, float priority, float blendInTime, float speed,
                                     bool forceNew, bool syncTime, float startTime,
                                     std::unique_ptr<AnimModifier> modifier)
{
    std::lock_guard lock(m_mutex);
    if (!std::isfinite(speed))
        speed = 1.0f;
    if (!std::isfinite(startTime))
        startTime = 0.0f;

    size_t place = 0; // the first with this priority or a lower one
    while (place < m_states.size() && m_states[place]->priority > priority)
        ++place;
    AnimState *top =
        place < m_states.size() && m_states[place]->priority == priority ? m_states[place].get() : nullptr;
    if (!forceNew && top && top->instance.DoesAnimMatch(desc))
        return AnimHandle(this, top->self); // it keeps the speed it has

    auto state = std::make_unique<AnimState>(m_obj, m_nextStateId++, priority, desc, startTime, blendInTime, speed,
                                             std::move(modifier));
    if (top && syncTime && state->instance.loop && top->instance.loop)
        state->time = state->oldTime = state->lastClientTime = top->time;
    AnimHandle handle(this, state->self);
    m_states.insert(m_states.begin() + place, std::move(state));

    const size_t end = EndOfPriority(m_states, place);
    const size_t last = place + 1 + MAX_STATES_UNDER_NEWEST;
    if (end > last)
        m_states.erase(m_states.begin() + last, m_states.begin() + end);
    return handle;
}

// Also fades out what is under it in its priority, or it would come up again.
// jb_mp_s: 0x101D4BE0
void AnimationPlayer::StartBlendOut(AnimState *first, float blendOutTime)
{
    std::lock_guard lock(m_mutex);
    size_t i = 0;
    while (i < m_states.size() && m_states[i].get() != first)
        ++i;
    for (; i < m_states.size() && m_states[i]->priority == first->priority; ++i)
    {
        AnimState &state = *m_states[i];
        if (state.status == AnimState::DONE)
            return;
        if (state.status == AnimState::BLENDING_OUT &&
            blendOutTime > 1.0f / state.blendOutRate * (1.0f - state.blendOutFrac))
            return; // it is gone sooner already
        state.status = AnimState::START_BLEND_OUT;
        state.blendOutStart = state.blend;
        state.blendOutDelta = 0.0f - state.blend;
        state.blendOutFrac = 0.0f;
        state.blendOutRate = 1.0f / (blendOutTime > 0.0f ? blendOutTime : 0.0001f);
    }
}

// jb_mp_s: 0x101D51B0. With what is under it in its priority.
void AnimationPlayer::RemoveState(const AnimState *state)
{
    std::lock_guard lock(m_mutex);
    for (size_t i = 0; i < m_states.size(); ++i)
    {
        if (m_states[i].get() == state)
        {
            m_states.erase(m_states.begin() + i, m_states.begin() + EndOfPriority(m_states, i));
            return;
        }
    }
}

// jb_mp_s: 0x101D6EB0
void AnimationPlayer::AttachToDObj(DObj_s *obj)
{
    std::lock_guard lock(m_mutex);
    m_obj = obj;
    for (const auto &state : m_states)
    {
        state->instance.AttachToDObj(obj);
        state->isLocalPlayer = (obj->flags & DOBJ_FLAG_LOCAL_PLAYER) != 0;
    }
}

// jb_mp_s: 0x101D6960
void AnimationPlayer::DetachFromDObj()
{
    std::lock_guard lock(m_mutex);
    m_obj = nullptr;
    for (const auto &state : m_states)
    {
        state->instance.DetachFromDObj();
        state->isLocalPlayer = false;
    }
}

// jb_mp_s: 0x101D6F70, 0x101D6C60, 0x101D6BE0
void AnimationPlayer::TransferFrom(const AnimationPlayer &other)
{
    std::scoped_lock lock(m_mutex, const_cast<AnimationPlayer &>(other).m_mutex);
    m_paused = other.m_paused;
    StateList old;
    old.swap(m_states);
    if (m_uniqueId != other.m_uniqueId)
    {
        // Another player: nothing is taken over.
        m_uniqueId = other.m_uniqueId;
        old.clear();
    }

    size_t mine = 0;
    for (size_t theirs = 0; theirs < other.m_states.size();)
    {
        const float priority = other.m_states[theirs]->priority;
        while (mine < old.size() && old[mine]->priority > priority)
            ++mine;
        for (; theirs < other.m_states.size() && other.m_states[theirs]->priority == priority; ++theirs)
        {
            const AnimState &from = *other.m_states[theirs];
            // Both sides go down their stacks together; one of mine that they do not have holds the place and is
            // dropped at the end.
            if (mine < old.size() && old[mine]->priority == priority && old[mine]->id == from.id)
            {
                old[mine]->CopyFrom(from);
                m_states.push_back(std::move(old[mine++]));
            }
            else
            {
                m_states.push_back(std::make_unique<AnimState>(m_obj, from));
            }
        }
        while (mine < old.size() && (!old[mine] || old[mine]->priority == priority))
            ++mine;
    }
}

// jb_mp_s: 0x101D7820
bool AnimationPlayer::Advance(float dtime, bool isClient, bool notify)
{
    std::lock_guard lock(m_mutex);
    if (m_paused)
        return true;
    float step = dtime;
    const AnimState *base = GetBaseState();
    if (!isClient && notify && base)
        step = GetBaseState()->ModifyDeltaForServerSignals(dtime);

    for (size_t i = 0; i < m_states.size();)
    {
        AnimState *state = m_states[i].get();
        const bool isLastOfPriority = i + 1 == m_states.size() || m_states[i + 1]->priority != state->priority;
        const bool stateNotify = notify && ((isClient && isLastOfPriority) || state == base);
        const bool covers = state->Advance(step, isClient, stateNotify, m_notifyName);
        const bool done = state->status == AnimState::DONE;
        if (covers || done)
            m_states.erase(m_states.begin() + i + 1, m_states.begin() + EndOfPriority(m_states, i));
        if (done)
        {
            if (state == base)
                base = nullptr;
            m_states.erase(m_states.begin() + i);
        }
        else
        {
            ++i;
        }
    }
    return step == dtime;
}

// jb_mp_s: 0x101D76C0
void AnimationPlayer::UpdateOldTime(float dtime, bool isClient)
{
    std::lock_guard lock(m_mutex);
    for (const auto &state : m_states)
    {
        state->instance.UpdateOldTime(dtime, isClient);
        if (state->time > 8000.0f)
        {
            // Keeps the fraction exact.
            state->time -= 4000.0f;
            state->unknown_20 -= 4000.0f;
        }
        state->oldTime = state->time;
    }
}

static void Player_SetNoTraj(float *rot, float *trans)
{
    rot[0] = 0.0f;
    rot[1] = 1.0f;
    Vec3Clear(trans);
}

// jb_mp_s: 0x101D6330
void AnimationPlayer::GetRelTraj(float *rot, float *trans)
{
    std::lock_guard lock(m_mutex);
    Player_SetNoTraj(rot, trans);
    if (const AnimState *base = GetBaseState())
        base->instance.GetRelTraj(rot, trans, base->time, base->oldTime);
}

// jb_mp_s: 0x101D6430
void AnimationPlayer::GetAbsTraj(float *rot, float *trans)
{
    std::lock_guard lock(m_mutex);
    Player_SetNoTraj(rot, trans);
    if (const AnimState *base = GetBaseState())
        base->instance.GetAbsTraj(rot, trans, base->time);
}

// jb_mp_s: 0x101D6210
float AnimationPlayer::GetBaseAnimTime()
{
    std::lock_guard lock(m_mutex);
    const AnimState *base = GetBaseState();
    return base ? base->time : 0.0f;
}

// jb_mp_s: 0x101D65E0
void AnimationPlayer::GetPose(DObj_s *obj, const uint32_t *partBits)
{
    std::lock_guard lock(m_mutex);
    // jb_mp_s: 0x1033D5B0
    uint32_t ignorePartBits[DOBJ_MAX_PART_BITS];
    for (int32_t i = 0; i < DOBJ_MAX_PART_BITS; ++i)
    {
        ignorePartBits[i] = ~partBits[i] | obj->skel.partBits.anim[i];
        obj->skel.partBits.anim[i] |= partBits[i];
    }
    PartBits_Set(ignorePartBits, PART_NOT_IN_MODEL);

    AnimPose composed;
    for (size_t i = m_states.size(); i-- > 0;)
    {
        AnimState &state = *m_states[i];
        AnimPose pose;
        if (state.instance.type == AnimDesc::TYPE_XTREE)
            XExtGetAnimPoseFromXAnimTree(obj, ignorePartBits, pose.matrices, pose.validBits);
        else
            state.instance.GetPose(&pose, state.time, ignorePartBits);
        composed.BlendWithMe(state.GetBlend(), pose);
    }
    composed.ApplyToDObj(obj, ignorePartBits);
}

} // namespace qos::Player

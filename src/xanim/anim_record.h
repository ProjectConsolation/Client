#pragma once

// Models and animations in a record of a check program (qcommon/check_record.h). Each is written once.

#include "database/zone/load_model.h"
#include "qcommon/check_record.h"

#include <cstring>
#include <unordered_set>

namespace qos
{

inline void WriteAnim(const RecordFile &record, const XAnimParts *parts)
{
    static std::unordered_set<const void *> written;
    if (!written.insert(parts).second)
        return;
    record.Write("XANM", parts->name, strlen(parts->name) + 1);
    record.WriteArray(parts, 1);
    record.WriteArray(parts->names, parts->boneCount[PART_TYPE_ALL]);
    record.WriteArray(parts->dataByte, parts->dataByteCount);
    record.WriteArray(parts->dataShort, parts->dataShortCount);
    record.WriteArray(parts->dataInt, parts->dataIntCount);
    record.WriteArray(parts->randomDataShort, parts->randomDataShortCount);
    record.WriteArray(parts->randomDataByte, parts->randomDataByteCount);
    record.WriteArray(parts->randomDataInt, parts->randomDataIntCount);
    record.WriteArray(parts->indices._1, parts->indexCount * (parts->numframes < 256 ? 1u : 2u));
    record.WriteArray(parts->notify, parts->notifyCount);
    const size_t indexSize = parts->numframes < 256 ? 1 : 2;
    const XAnimPartTrans *const trans = parts->deltaPart ? parts->deltaPart->trans : nullptr;
    const XAnimDeltaPartQuat *const quat = parts->deltaPart ? parts->deltaPart->quat : nullptr;
    if (trans)
    {
        const size_t count = (size_t)trans->size + 1;
        record.Write("XTRN", trans, 4);
        record.Write("XTRF", &trans->u, trans->size ? sizeof(float[6]) : sizeof(float[3]));
        if (trans->size)
        {
            record.Write("XTFR", trans->u.frames.frames._1, count * (trans->smallTrans ? 3 : 6));
            record.Write("XTIX", &trans->u.frames.indices, count * indexSize);
        }
    }
    if (quat)
    {
        const size_t count = (size_t)quat->size + 1;
        record.Write("XQUA", quat, 4);
        record.Write("XQFR", quat->size ? (const void *)quat->u.frames.frames : quat->u.frame0, count * 4);
        if (quat->size)
            record.Write("XQIX", &quat->u.frames.indices, count * indexSize);
    }
    record.Write("XEND", nullptr, 0);
}

inline void WriteModel(const RecordFile &record, const XModel *model)
{
    static std::unordered_set<const void *> written;
    if (!written.insert(model).second)
        return;
    const size_t bones = (size_t)(model->numBones - model->numRootBones);
    record.Write("XMOD", model->name, strlen(model->name) + 1);
    record.WriteArray(model, 1);
    record.WriteArray(model->boneNames, model->numBones);
    record.WriteArray(model->parentList, bones);
    record.WriteArray(model->quats, bones);
    record.WriteArray(model->trans, bones);
    record.WriteArray(model->partClassification, model->numBones);
    record.WriteArray(model->baseMat, model->numBones);
    record.Write("XEND", nullptr, 0);
}

} // namespace qos

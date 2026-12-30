#include <universal/q_shared.h>
#include <qcommon/qcommon.h>
#include "scr_animtree.h"

#include <universal/q_parse.h>

#include "scr_main.h"
#include "scr_parser.h"
#include "scr_variable.h"
#include "scr_vm.h"
#include "scr_host.h"
#undef GetObject

static uint32_t __cdecl Scr_UsingTreeInternal(const char *filename, uint32_t *index, int user);

static int __cdecl Scr_GetAnimTreeSize(uint32_t parentNode);

static void __cdecl Scr_EmitAnimationInternal(char *pos, uint32_t animName, uint32_t names, uint32_t sourcePos);

static void __cdecl Scr_CheckAnimsDefined(uint32_t names, uint32_t filename);

static void __cdecl Scr_AnimTreeParse(const char *pos, uint32_t parentNode, uint32_t names);

static __forceinline int __cdecl GetAnimTreeParseProperties();

static void __cdecl AnimTreeCompileError(const char *msg);

enum
{
    SCR_XANIM_CLIENT = 0,
    SCR_XANIM_SERVER = 1,
    SCR_XANIM_COUNT
};
enum
{
    ANIMTREE_NAMES,
    ANIMTREE_XANIM
};

#define ANIMFLAG_LOOPSYNC       1
#define ANIMFLAG_NONLOOPSYNC    2
#define ANIMFLAG_COMPLETE       8
#define ANIMFLAG_ADDITIVE       16
#define ANIMFLAG_FORCELOAD      32

scrAnimGlob_t scrAnimGlob;
scrAnimPub_t scrAnimPub;

void __cdecl SetAnimCheck(int bAnimCheck)
{
    scrAnimGlob.bAnimCheck = bAnimCheck;
}

void __cdecl Scr_EmitAnimation(char *pos, uint32_t animName, uint32_t sourcePos)
{
    if (!scrAnimPub.animTreeNames)
        CompileError(sourcePos, "#using_animtree was not specified");
    else
        Scr_EmitAnimationInternal(pos, animName, scrAnimPub.animTreeNames, sourcePos);
}

// jb_mp_s: 0x1022EAB0
static void __cdecl Scr_EmitAnimationInternal(char *pos, uint32_t animName, uint32_t names, uint32_t sourcePos)
{
    uint32_t NewVariable;
    VariableValueInternal_u *value;
    uint32_t animId;
    VariableValue tempValue;

    iassert(names);
    animId = FindVariable(names, animName);

    if (!animId)
    {
        NewVariable = GetNewVariable(names, animName);
        *(unsigned char**)pos = NULL;
        tempValue.type = VAR_CODEPOS;
        tempValue.u.codePosValue = pos;
        SetVariableValue(names, NewVariable, &tempValue);
    }
    else
    {
        value = GetVariableValueAddress(names, animId);
        *(const char **)pos = value->u.codePosValue;
        value->u.codePosValue = pos;
    }
}

int __cdecl Scr_GetAnimsIndex(const XAnim_s *anims)
{
    int i;

    for (i = scrAnimPub.xanim_num[1]; i && scrAnimPub.xanim_lookup[1][i].anims != anims; --i);

    return i;
}

XAnim_s *__cdecl Scr_GetAnims(uint32_t index)
{
    iassert(index && index <= scrAnimPub.xanim_num[SCR_XANIM_SERVER]);

    return scrAnimPub.xanim_lookup[1][index].anims;
}

void __cdecl Scr_UsingTree(const char *filename, uint32_t sourcePos)
{
    if (!Scr_IsIdentifier(filename))
        CompileError(sourcePos, "bad anim tree name");
    else
        scrAnimPub.animTreeNames = Scr_UsingTreeInternal(filename, &scrAnimPub.animTreeIndex, 1);
}

// jb_mp_s: 0x1022E950
static uint32_t __cdecl Scr_UsingTreeInternal(const char *filename, uint32_t *index, int user)
{
    uint32_t Variable;
    uint32_t name;
    uint32_t names;
    uint32_t i;
    uint32_t fileId;
    uint32_t id;
    uint32_t ida;

    iassert(scrAnimPub.animtree_loading);
    iassert(Scr_IsIdentifier(filename));

    name = Scr_CreateCanonicalFilename(filename);
    id = FindVariable(scrAnimPub.animtrees, name);
    if (!id)
    {
        ida = GetNewVariable(scrAnimPub.animtrees, name);
        fileId = GetObject(scrAnimPub.animtrees, ida);

        scrAnimPub.xanim_num[user]++;

        iassert(scrAnimPub.xanim_num[user] < MAX_XANIMTREE_NUM);

        *index = scrAnimPub.xanim_num[user];
        scrAnimGlob.using_xanim_lookup[user][scrAnimPub.xanim_num[user]] = (uint16_t)ida;
    }
    else
    {
        fileId = FindObject(scrAnimPub.animtrees, id);
        *index = 0;
        const uint16_t *lookup = scrAnimGlob.using_xanim_lookup[user];
        for (i = 1; i <= scrAnimPub.xanim_num[user]; ++i)
        {
            if (lookup[i] == id)
            {
                *index = i;
                break;
            }
        }
        iassert(*index);
    }

    iassert(!FindVariable(fileId, ANIMTREE_XANIM));

    Variable = GetVariable(fileId, 0);
    names = GetArray(fileId, Variable);
    SL_RemoveRefToString(name);
    return names;
}

// jb_mp_s: 0x1022F970
void __cdecl Scr_LoadAnimTreeAtIndex(uint32_t index, void *(__cdecl *Alloc)(int), int user)
{
    const uint32_t id = scrAnimGlob.using_xanim_lookup[user][index];
    iassert(scrAnimPub.animtree_loading);

    Hunk_CheckTempMemoryClear();
    Hunk_CheckTempMemoryHighClear();

    iassert(GetVariableName(scrAnimPub.animtrees, id) < SL_MAX_STRING_INDEX);

    const uint32_t filenameId = (uint16_t)GetVariableName(scrAnimPub.animtrees, id);
    const uint32_t fileId = FindObject(scrAnimPub.animtrees, id);
    iassert(fileId);

    if (FindVariable(fileId, 1))
        return;

    uint32_t names = FindVariable(fileId, 0);
    if (!names)
    {
        scrAnimPub.xanim_lookup[user][index].anims = 0;
        return;
    }
    names = FindObject(fileId, names);

    iassert(names);
    iassert(!scrAnimPub.animtree_node);

    scrAnimPub.animtree_node = Scr_AllocArray();
    const uint32_t animtree_node = scrAnimPub.animtree_node;
    if (!Scr_LoadAnimTreeInternal(SL_ConvertToString(filenameId), animtree_node, names))
        Com_Error(ERR_DROP, va("unknown anim tree '%s'", SL_ConvertToString(filenameId)));
    Hunk_CheckTempMemoryClear();
    Hunk_CheckTempMemoryHighClear();
    const uint32_t size = Scr_GetAnimTreeSize(scrAnimPub.animtree_node);
    iassert(size);
    XAnim_s *animtree = Scr_CreateAnims(SL_ConvertToString(filenameId), size, Alloc);
    const uint32_t name = SL_GetString_("root", 0, MT_TYPE_ANIM_TREE);
    ConnectScriptToAnim(names, 0, filenameId, name, index);
    SL_RemoveRefToString(name);

    const uint32_t size2 = Scr_CreateAnimationTree(scrAnimPub.animtree_node, names, animtree, 1, "root", 0, filenameId, index, 0,
        user);
    iassert(size == size2);

    Scr_SetupSyncNodes(animtree);
    scrAnimPub.xanim_lookup[user][index].anims = animtree;

    Scr_CheckAnimsDefined(names, filenameId);
    RemoveVariable(fileId, 0);
    RemoveRefToObject(scrAnimPub.animtree_node);
    VariableValue tempValue;
    tempValue.type = VAR_CODEPOS;
    scrAnimPub.animtree_node = 0;
    tempValue.u.codePosValue = (const char *)animtree;
    SetVariableValue(fileId, GetVariable(fileId, 1), &tempValue);
}

// jb_mp_s: 0x1022E820
static int __cdecl Scr_GetAnimTreeSize(uint32_t parentNode)
{
    VariableValueInternal_u Object;
    uint32_t node;
    int size;

    size = 0;
    const uint32_t bankBegin = Scr_GetChildBankBegin(parentNode);
    for (node = FindFirstSibling(parentNode); node; node = FindNextSibling(bankBegin, node))
    {
        if (GetVariableName(parentNode, node) < SL_MAX_STRING_INDEX)
        {
            if (GetValueType(bankBegin, node) == VAR_POINTER)
            {
                Object = FindObject(parentNode, node);
                size += Scr_GetAnimTreeSize(Object.u.stringValue);
            }
            else
            {
                ++size;
            }
        }
    }
    if (size)
        ++size;
    return size;
}

void __cdecl ConnectScriptToAnim(
    uint32_t names,
    uint32_t index,
    uint32_t filename,
    uint32_t name,
    int treeIndex)
{
    scr_anim_s anim;
    const char *codePos;
    uint32_t animId;
    VariableValueInternal_u *value;
    const char *nextCodePos;

    animId = FindVariable(names, name);
    if (animId)
    {
        value = GetVariableValueAddress(names, animId);
        if (!value->u.codePosValue)
        {
            Com_Error(ERR_DROP, "\x15" "duplicate animation '%s' in 'animtrees/%s.atr'", SL_ConvertToString(name), SL_ConvertToString(filename));
        }

        anim.index = index;
        anim.tree = treeIndex;

        for (codePos = (char *)value->u.codePosValue; codePos; codePos = nextCodePos)
        {
            nextCodePos = *(const char **)codePos;
            *(scr_anim_s *)codePos = anim;
        }

        value->u.codePosValue = NULL;
    }
}

// jb_mp_s: 0x1022EE10
int __cdecl Scr_CreateAnimationTree(
    uint32_t parentNode,
    uint32_t names,
    XAnim_s *anims,
    uint32_t childIndex,
    const char *parentName,
    uint32_t parentIndex,
    uint32_t filename,
    int treeIndex,
    uint16_t flags,
    int user)
{
    ushort varFlags;
    uint32_t node;
    uint32_t nodeRef;
    uint32_t childRef;
    uint32_t flagsId;
    uint32_t name;
    uint32_t size;
    uint32_t processAdditive;
    uint32_t animIndex;

    size = 0;
    const uint32_t bankBegin = Scr_GetChildBankBegin(parentNode);
    for (nodeRef = FindFirstSibling(parentNode); nodeRef; nodeRef = FindNextSibling(bankBegin, nodeRef))
    {
        if (GetVariableName(parentNode, nodeRef) < SL_MAX_STRING_INDEX)
            ++size;
    }

    iassert(parentIndex == (unsigned short)parentIndex);
    iassert(childIndex == (unsigned short)childIndex);
    iassert(size == (unsigned short)size);

    if (user == 1)
    {
        scrVarPub.checksum *= 31;
        scrVarPub.checksum += parentIndex;

        scrVarPub.checksum *= 31;
        scrVarPub.checksum += childIndex;

        scrVarPub.checksum *= 31;
        scrVarPub.checksum += size;

        scrVarPub.checksum *= 31;
        scrVarPub.checksum += flags;
    }

    Scr_BlendAnim(anims, parentIndex, parentName, childIndex, size, flags);

    animIndex = childIndex;
    childIndex += size;
    for (processAdditive = 0; processAdditive <= 1; ++processAdditive)
    {
        for (childRef = FindFirstSibling(parentNode); childRef; childRef = FindNextSibling(bankBegin, childRef))
        {
            name = GetVariableName(parentNode, childRef);
            if (name >= SL_MAX_STRING_INDEX)
                continue;
            if (GetValueType(bankBegin, childRef) == VAR_POINTER)
            {
                node = FindObject(parentNode, childRef);
                flagsId = FindArrayVariable(node, 0);
                if (flagsId)
                    varFlags = GetVariableValueAddress(node, flagsId)->u.intValue;
                else
                    varFlags = 0;
                if (((varFlags & 0x10) != 0) != processAdditive)
                    continue;
                childIndex = Scr_CreateAnimationTree(
                    node,
                    names,
                    anims,
                    childIndex,
                    SL_ConvertToString(name),
                    animIndex,
                    filename,
                    treeIndex,
                    varFlags,
                    user);
            }
            else
            {
                if (processAdditive)
                    continue;

                iassert(parentIndex == (unsigned short)parentIndex);
                if (user == 1)
                {
                    scrVarPub.checksum *= 31;
                    scrVarPub.checksum += animIndex;
                }
                Scr_CreateAnim(anims, animIndex, SL_ConvertToString(name));
            }
            ConnectScriptToAnim(names, animIndex, filename, (uint16_t)name, treeIndex);
            ++animIndex;
        }
    }
    return childIndex;
}

// jb_mp_s: 0x1022EBF0
static void __cdecl Scr_CheckAnimsDefined(uint32_t names, uint32_t filename)
{
    uint32_t name;
    char *msg;
    uint32_t animId;
    VariableValueInternal_u *value;

    animId = FindFirstSibling(names);
    if (!animId)
        return;
    const uint32_t bankBegin = Scr_GetChildBankBegin(names);
    do
    {
        name = GetVariableName(names, animId);

        iassert(name < SL_MAX_STRING_INDEX);

        value = GetVariableValueAddress(names, animId);
        if (value->u.codePosValue)
        {
            msg = va("animation '%s' not defined in anim tree '%s'", SL_ConvertToString(name), SL_ConvertToString(filename));
            if (Scr_IsInOpcodeMemory(value->u.codePosValue))
                CompileError2((char *)value->u.codePosValue, "%s", msg);
            else
                Com_Error(ERR_DROP, "\x15%s", msg);
        }
        animId = FindNextSibling(bankBegin, animId);
    } while (animId);
}

// jb_mp_s: 0x1022F8C0
bool __cdecl Scr_LoadAnimTreeInternal(const char *filename, uint32_t parentNode, uint32_t names)
{
    char extFilename[64];
    char *sourceBuffer;
    const char *oldFilename;
    const char *oldSourceBuf;

    iassert(strlen(filename) + sizeof("animtrees/.atr") < MAX_QPATH);

    sprintf(extFilename, "animtrees/%s.atr", filename);
    oldSourceBuf = scrParserPub.sourceBuf;
    sourceBuffer = Scr_AddSourceBuffer(0, extFilename, 0, 1);

    if (!sourceBuffer)
        return 0;

    oldFilename = scrParserPub.scriptfilename;
    scrParserPub.scriptfilename = extFilename;
    Scr_AnimTreeParse(sourceBuffer, parentNode, names);
    scrParserPub.scriptfilename = oldFilename;
    scrParserPub.sourceBuf = oldSourceBuf;
    Hunk_ClearTempMemoryHigh();
    return GetArraySize(parentNode) != 0;
}

// jb_mp_s: 0x1022F840
static void __cdecl Scr_AnimTreeParse(const char *pos, uint32_t parentNode, uint32_t names)
{
    Com_BeginParseSession("Scr_AnimTreeParse");
    scrAnimGlob.pos = pos;
    scrAnimGlob.start = pos;
    if (!AnimTreeParseInternal(parentNode, names, 1, 0, 0))
        AnimTreeCompileError("bad token");
    Com_EndParseSession();
}

// jb_mp_s: 0x1022EDB0
static void __cdecl AnimTreeCompileError(const char *msg)
{
    const char *pos;

    pos = Com_GetLastTokenPos();
    Com_EndParseSession();
    CompileError(pos - scrAnimGlob.start, "%s", msg);
}

// jb_mp_s: 0x1022F270
bool __cdecl AnimTreeParseInternal(
    uint32_t parentNode,
    uint32_t names,
    bool bIncludeParent,
    bool bLoop,
    bool bComplete)
{
    uint32_t animName = 0;
    uint32_t currentAnim = 0;
    int32_t flags = 0;
    bool bIgnore = false;
    bool bResult;
    VariableValue tempValue;
    tempValue.type = VAR_INTEGER;

    parseInfo_t *token;
    for (token = Com_Parse(&scrAnimGlob.pos); ; token = Com_Parse(&scrAnimGlob.pos))
    {
        if (!scrAnimGlob.pos)
        {
            bResult = true;
            goto end;
        }
        if (Scr_IsIdentifier(token->token))
        {
            if (bIgnore)
                RemoveVariable(parentNode, animName);
            animName = SL_GetLowercaseString_(token->token, 2u, MT_TYPE_ANIM_TREE);
            if (FindVariable(parentNode, animName))
                AnimTreeCompileError("duplicate animation");
            currentAnim = GetVariable(parentNode, animName);
            bIgnore = !bComplete && !FindVariable(names, animName) && !scrAnimGlob.bAnimCheck;
            flags = 0;
            token = Com_ParseOnLine(&scrAnimGlob.pos);
            if (!token->token[0])
                continue;
            if (Scr_IsIdentifier(token->token))
                AnimTreeCompileError("FIXME: aliases not yet implemented");
            if (token->token[0] != ':' || token->token[1])
                AnimTreeCompileError("bad token");
            flags = GetAnimTreeParseProperties();
            token = Com_Parse(&scrAnimGlob.pos);
            if (token->token[0] != '{' || token->token[1])
                AnimTreeCompileError("properties cannot be applied to primitive animations");
        }
        if (token->token[0] == '{')
        {
            if (token->token[1])
                AnimTreeCompileError("bad token");
            if (Com_ParseOnLine(&scrAnimGlob.pos)->token[0])
                AnimTreeCompileError("token not allowed after '{'");
            if (!currentAnim)
                AnimTreeCompileError("no animation specified for this block");
            const uint32_t currentAnimArray = GetArray(parentNode, currentAnim);
            // "complete" only counts for a block that is used, "forceload" always.
            const bool bChildComplete = bComplete
                || ((flags & ANIMFLAG_COMPLETE) != 0 && ((flags & ANIMFLAG_FORCELOAD) != 0 || !bIgnore));
            if (AnimTreeParseInternal(currentAnimArray, names, !bIgnore, flags & ANIMFLAG_LOOPSYNC, bChildComplete))
            {
                AnimTreeCompileError("unexpected end of file");
            }
            if (GetArraySize(currentAnimArray))
            {
                tempValue.u.intValue = flags;
                SetVariableValue(currentAnimArray, GetArrayVariable(currentAnimArray, 0), &tempValue);
            }
            else
            {
                iassert(bIgnore);
                RemoveVariable(parentNode, animName);
            }
            currentAnim = 0;
            bIgnore = false;
            continue;
        }
        if (token->token[0] == '}')
            break;
        AnimTreeCompileError("bad token");
    }
    if (token->token[1])
        AnimTreeCompileError("bad token");
    if (Com_ParseOnLine(&scrAnimGlob.pos)->token[0])
        AnimTreeCompileError("token not allowed after '}'");
    bResult = false;
end:
    if (bIgnore)
        RemoveVariable(parentNode, animName);
    if (bIncludeParent && !GetArraySize(parentNode))
    {
        animName = SL_GetString_(bLoop ? "void_loop" : "void", 0, MT_TYPE_ANIM_TREE);
        GetVariable(parentNode, animName);
        SL_RemoveRefToString(animName);
    }
    return bResult;
}

// jb_mp_s: 0x1022F040
static __forceinline int __cdecl GetAnimTreeParseProperties()
{
    parseInfo_t *token;
    uint32_t i;
    int flags;

    flags = 0;
    while (1)
    {
        token = Com_ParseOnLine(&scrAnimGlob.pos);
        if (!token->token[0])
            break;

        static const char *propertyNames[5] = { "loopsync", "nonloopsync", "complete", "additive", "forceload" };
        for (i = 0; i < 5 && I_stricmp(token->token, propertyNames[i]); ++i);

        switch (i)
        {
        case 0u:
            flags |= ANIMFLAG_LOOPSYNC;
            break;
        case 1u:
            flags |= ANIMFLAG_NONLOOPSYNC;
            break;
        case 2u:
            flags |= ANIMFLAG_COMPLETE;
            break;
        case 3u:
            flags |= ANIMFLAG_ADDITIVE;
            break;
        case 4u:
            flags |= ANIMFLAG_FORCELOAD | ANIMFLAG_COMPLETE;
            break;
        default:
            AnimTreeCompileError("unknown anim property");
            break;
        }
    }
    return flags;
}

scr_animtree_t __cdecl Scr_FindAnimTree(const char *filename)
{
    VariableValue tempValue;
    uint32_t xanimId;
    uint32_t filenameId;
    uint32_t fileId;
    uint32_t fileIda;
    scr_animtree_t tree;

    iassert(scrAnimPub.animtree_loading);

    filenameId = Scr_CreateCanonicalFilename(filename);
    fileId = FindVariable(scrAnimPub.animtrees, filenameId);

    SL_RemoveRefToString(filenameId);

    if (!fileId)
    {
        tree.anims = NULL;
        return tree;
    }

    iassert(GetVariableName(scrAnimPub.animtrees, fileId) < SL_MAX_STRING_INDEX);

    GetVariableName(scrAnimPub.animtrees, fileId);
    fileIda = FindObject(scrAnimPub.animtrees, fileId);
    iassert(fileIda);
    xanimId = FindVariable(fileIda, ANIMTREE_XANIM);

    if (!xanimId)
    {
        tree.anims = NULL;
        return tree;
    }

    tempValue = Scr_EvalVariable(fileIda, xanimId);
    iassert(tempValue.type == VAR_CODEPOS);
    tree.anims = (XAnim_s *)tempValue.u.codePosValue;
    return tree;
}

// jb_mp_s: 0x1022EB50
void __cdecl Scr_FindAnim(const char *filename, const char *animName, scr_anim_s *anim, int user)
{
    uint32_t name;
    uint32_t index;

    name = SL_GetLowercaseString_(animName, 0, MT_TYPE_ANIM_TREE);
    Scr_EmitAnimationInternal((char *)anim, name, Scr_UsingTreeInternal(filename, &index, user), 0);
    SL_RemoveRefToString(name);
}

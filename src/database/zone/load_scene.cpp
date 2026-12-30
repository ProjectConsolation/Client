#include "load_fx.h"

namespace qos
{

static void Load_xmlNode(xmlNodeDisk *disk, xmlNode *node);

// jb_mp_s: 0x103D10A0
static void Load_xmlAttribute(xmlAttributeDisk *disk, xmlAttribute *attribute)
{
    attribute->unknown_8 = disk->unknown_8;
    Load_XString(disk->name, &attribute->name);
    Load_XString(disk->value, &attribute->value);
}

// jb_mp_s: 0x103D3E20 (Load_xmlAttributePtrArray)
static void Load_xmlAttribList(const xmlAttribListDisk &disk, xmlAttribList *list)
{
    list->count = disk.count;
    // The DLL goes by the pointers, not by the count.
    for (int32_t i = 0; i < XML_MAX_ATTRIBUTES; ++i)
        list->attributes[i] =
            Load_StructInline<xmlAttribute, xmlAttributeDisk>(disk.attributes[i], 3, 1, Load_xmlAttribute);
}

// jb_mp_s: 0x103D6420, 0x103D5F80 (Load_xmlNodePtrArray)
static void Load_xmlNodeList(const xmlNodeListDisk &disk, xmlNodeList *list)
{
    list->count = disk.count;
    list->nodes = Load_StructInline<xmlNode *, DiskPtr>(disk.nodes, 3, disk.count, [](DiskPtr *slot, xmlNode **node) {
        *node = Load_StructInline<xmlNode, xmlNodeDisk>(*slot, 3, 1, Load_xmlNode);
    });
}

static void Load_xmlNodeComplex(xmlNodeComplexDisk *disk, xmlNodeComplex *complex)
{
    Load_XString(disk->name, &complex->name);
    Load_xmlAttribList(disk->attributes, &complex->attributes);
    Load_xmlNodeList(disk->children, &complex->children);
}

// jb_mp_s: 0x103D51F0 (with Load_xmlNodeComplex)
static void Load_xmlNode(xmlNodeDisk *disk, xmlNode *node)
{
    node->type = disk->type;
    Load_XString(disk->value, &node->value);
    node->complex = Load_StructInline<xmlNodeComplex, xmlNodeComplexDisk>(disk->complex, 3, 1, Load_xmlNodeComplex);
}

// jb_mp_s: 0x103D6830
static void Load_XmlTree(XmlTree *tree)
{
    const XmlTreeDisk *disk = Load_Disk<XmlTreeDisk>();
    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_xmlNodeList(disk->nodes, &tree->nodes);
    Load_XString(disk->name, &tree->name);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0B90
static XmlTree *Load_XmlTreeAsset(XmlTree *tree)
{
    return DB_AddXAsset(ASSET_TYPE_XMLTREE, tree, tree->name);
}

// jb_mp_s: 0x103D6B10
void Load_XmlTreePtr(DiskPtr *slot, XmlTree **tree)
{
    Load_AssetPtr(slot, tree, Load_XmlTree, Load_XmlTreeAsset);
}

// jb_mp_s: 0x103D63A0
static void Load_AnimReference(AnimReferenceDisk *disk, AnimReference *reference)
{
    reference->type = disk->type;
    Load_XString(disk->entityName, &reference->entityName);
    Load_ScriptString(&disk->animName);
    reference->animName = disk->animName;
    Load_XAnimPartsPtr(&disk->anim, &reference->anim);
}

// jb_mp_s: 0x103D6A50, 0x103D67D0 (Load_AnimReferenceArray)
static void Load_SceneAnimResource(SceneAnimResource *anim)
{
    const SceneAnimResourceDisk *disk = Load_Disk<SceneAnimResourceDisk>();
    anim->animCount = disk->animCount;
    anim->looping = disk->looping;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &anim->name);
    anim->anims =
        Load_StructInline<AnimReference, AnimReferenceDisk>(disk->anims, 3, disk->animCount, Load_AnimReference);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0B40
static SceneAnimResource *Load_SceneAnimAsset(SceneAnimResource *anim)
{
    return DB_AddXAsset(ASSET_TYPE_SCENE_ANIMATION, anim, anim->name);
}

// jb_mp_s: 0x103D6D70
void Load_SceneAnimResourcePtr(DiskPtr *slot, SceneAnimResource **anim)
{
    Load_AssetPtr(slot, anim, Load_SceneAnimResource, Load_SceneAnimAsset);
}

// jb_mp_s: 0x103D1000
static void Load_ModelAttachment(ModelAttachmentDisk *disk, ModelAttachment *attachment)
{
    Load_XString(disk->modelName, &attachment->modelName);
    Load_XString(disk->tagName, &attachment->tagName);
}

// jb_mp_s: 0x103D3D30, 0x103D2810 (Load_ModelAttachmentArray)
static void Load_EntityDef(EntityDefDisk *disk, EntityDef *entity)
{
    entity->isPlayer = disk->isPlayer;
    entity->endAction = disk->endAction;
    entity->spawn = disk->spawn;
    entity->keepAfterEnd = disk->keepAfterEnd;
    entity->modelCount = disk->modelCount;

    Load_XString(disk->targetName, &entity->targetName);
    Load_XString(disk->animEntityName, &entity->animEntityName);
    Load_ScriptString(&disk->classname);
    entity->classname = disk->classname;
    entity->models = Load_StructInline<ModelAttachment, ModelAttachmentDisk>(
        disk->models, 3, disk->modelCount, Load_ModelAttachment);
}

// jb_mp_s: 0x103D49A0 (Load_EntityDefArray)
static EntityDef *Load_EntityDefs(DiskPtr disk, int32_t count)
{
    return Load_StructInline<EntityDef, EntityDefDisk>(disk, 3, count, Load_EntityDef);
}

// jb_mp_s: 0x103D70E0, 0x103D6F10 (Load_SceneAnimResourcePtrArray)
static void Load_SectionDef(SectionDefDisk *disk, SectionDef *section)
{
    section->entityCount = disk->entityCount;
    section->sceneAnimCount = disk->sceneAnimCount;
    section->entities = Load_EntityDefs(disk->entities, disk->entityCount);
    section->sceneAnims = Load_StructInline<SceneAnimResource *, DiskPtr>(
        disk->sceneAnims, 3, disk->sceneAnimCount, Load_SceneAnimResourcePtr);
}

// jb_mp_s: 0x103D7740, 0x103D7390 (Load_SectionDefArray)
static void Load_CutsceneResource(CutsceneResource *cutscene)
{
    const CutsceneResourceDisk *disk = Load_Disk<CutsceneResourceDisk>();
    cutscene->looping = disk->looping;
    cutscene->skippable = disk->skippable;
    cutscene->unknown_6 = disk->unknown_6;
    cutscene->hidePlayer = disk->hidePlayer;
    cutscene->unknown_8 = disk->unknown_8;
    cutscene->hideHud = disk->hideHud;
    cutscene->unknown_A = disk->unknown_A;
    cutscene->renderPlayerFull = disk->renderPlayerFull;
    cutscene->keepCameraEffects = disk->keepCameraEffects;
    cutscene->entityCount = disk->entityCount;
    cutscene->sectionCount = disk->sectionCount;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &cutscene->name);
    cutscene->entities = Load_EntityDefs(disk->entities, disk->entityCount);
    cutscene->sections =
        Load_StructInline<SectionDef, SectionDefDisk>(disk->sections, 3, disk->sectionCount, Load_SectionDef);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0AF0
static CutsceneResource *Load_CutsceneAsset(CutsceneResource *cutscene)
{
    return DB_AddXAsset(ASSET_TYPE_CUTSCENE, cutscene, cutscene->name);
}

// jb_mp_s: 0x103D7CF0
void Load_CutsceneResourcePtr(DiskPtr *slot, CutsceneResource **cutscene)
{
    Load_AssetPtr(slot, cutscene, Load_CutsceneResource, Load_CutsceneAsset);
}

// jb_mp_s: 0x103D0F10
static void Load_CustomCamera(CustomCameraDisk *disk, CustomCamera *camera)
{
    camera->viewType = disk->viewType;
    memcpy(camera->origin, disk->origin, sizeof(camera->origin));
    memcpy(camera->angles, disk->angles, sizeof(camera->angles));
    memcpy(camera->lookAtOffset, disk->lookAtOffset, sizeof(camera->lookAtOffset));
    camera->lerpTime = disk->lerpTime;
    camera->lerpAccelTime = disk->lerpAccelTime;
    camera->lerpDecelTime = disk->lerpDecelTime;
    camera->dofNearStart = disk->dofNearStart;
    camera->dofNearEnd = disk->dofNearEnd;
    camera->dofFarStart = disk->dofFarStart;
    camera->dofFarEnd = disk->dofFarEnd;
    camera->dofNearBlur = disk->dofNearBlur;
    camera->dofFarBlur = disk->dofFarBlur;
    camera->dofLerpTime = disk->dofLerpTime;
    camera->dofLerpAccelTime = disk->dofLerpAccelTime;
    camera->dofLerpDecelTime = disk->dofLerpDecelTime;
    camera->fov = disk->fov;
    camera->fovLerpTime = disk->fovLerpTime;
    camera->fovLerpAccelTime = disk->fovLerpAccelTime;
    camera->fovLerpDecelTime = disk->fovLerpDecelTime;

    Load_XString(disk->name, &camera->name);
    Load_XString(disk->entityName, &camera->entityName);
    Load_XString(disk->lookAtEntityName, &camera->lookAtEntityName);
}

// jb_mp_s: 0x103D3C70, 0x103D27B0 (Load_CustomCameraArray)
static void Load_CustomCameraList(CustomCameraList *cameras)
{
    const CustomCameraListDisk *disk = Load_Disk<CustomCameraListDisk>();
    cameras->cameraCount = disk->cameraCount;

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->name, &cameras->name);
    cameras->cameras =
        Load_StructInline<CustomCamera, CustomCameraDisk>(disk->cameras, 3, disk->cameraCount, Load_CustomCamera);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0AA0
static CustomCameraList *Load_CustomCameraListAsset(CustomCameraList *cameras)
{
    return DB_AddXAsset(ASSET_TYPE_CUSTOM_CAMERA, cameras, cameras->name);
}

// jb_mp_s: 0x103D48D0
void Load_CustomCameraListPtr(DiskPtr *slot, CustomCameraList **cameras)
{
    Load_AssetPtr(slot, cameras, Load_CustomCameraList, Load_CustomCameraListAsset);
}

static const char *Dump_Text(const char *text)
{
    return text ? text : "<null>";
}

static void Dump_xmlNodeList(FILE *out, int32_t depth, const xmlNodeList &list)
{
    for (int32_t i = 0; list.nodes && i < list.count; ++i)
    {
        const xmlNode *node = list.nodes[i];
        if (!node)
        {
            fprintf(out, "%*s<null node>\n", depth * 2, "");
            continue;
        }
        if (!node->complex)
        {
            fprintf(out, "%*stype %d value \"%s\"\n", depth * 2, "", node->type, Dump_Text(node->value));
            continue;
        }
        const xmlNodeComplex &complex = *node->complex;
        fprintf(out, "%*s<%s", depth * 2, "", Dump_Text(complex.name));
        for (const xmlAttribute *attribute : complex.attributes.attributes)
        {
            if (!attribute)
                continue;
            fprintf(out, " %s=\"%s\"", Dump_Text(attribute->name), Dump_Text(attribute->value));
            if (attribute->unknown_8)
                fprintf(out, "[unknown_8 0x%X]", attribute->unknown_8);
        }
        fputs(">", out);
        if (node->type != 1 || node->value)
            fprintf(out, " type %d value \"%s\"", node->type, Dump_Text(node->value));
        fputc('\n', out);
        Dump_xmlNodeList(out, depth + 1, complex.children);
    }
}

static void Dump_XmlTree(const void *asset, FILE *out)
{
    const XmlTree &tree = *(const XmlTree *)asset;
    Dump_xmlNodeList(out, 1, tree.nodes);
}

static const char *Dump_AnimReferenceType(int32_t type)
{
    switch (type)
    {
    case ANIM_REFERENCE_ENTITY: return "entity";
    case ANIM_REFERENCE_CAMERA: return "camera";
    case ANIM_REFERENCE_NOTIFY: return "notify";
    default: return "<bad type>";
    }
}

static void Dump_SceneAnim(const void *asset, FILE *out)
{
    const SceneAnimResource &anim = *(const SceneAnimResource *)asset;
    fprintf(out, "  looping %u, %d anims\n", anim.looping, anim.animCount);
    for (int32_t i = 0; anim.anims && i < anim.animCount; ++i)
    {
        const AnimReference &reference = anim.anims[i];
        // XAnimParts has its name first.
        const char *partsName = reference.anim ? *(const char *const *)reference.anim : nullptr;
        fprintf(out, "    %s '%s' anim %s (xanim %s)\n", Dump_AnimReferenceType(reference.type),
            Dump_Text(reference.entityName), Zone_ScriptString(reference.animName), Dump_Text(partsName));
    }
}

static void Dump_EntityDefs(FILE *out, const EntityDef *entities, int32_t count)
{
    for (int32_t i = 0; entities && i < count; ++i)
    {
        const EntityDef &entity = entities[i];
        fprintf(out, "      entity '%s' as '%s' isPlayer %u endAction %d spawn %u keepAfterEnd %u classname '%s'\n",
            Dump_Text(entity.targetName), Dump_Text(entity.animEntityName), entity.isPlayer, entity.endAction,
            entity.spawn, entity.keepAfterEnd, Zone_ScriptString(entity.classname));
        for (int32_t model = 0; entity.models && model < entity.modelCount; ++model)
            fprintf(out, "        model %s at %s\n", Dump_Text(entity.models[model].modelName),
                Dump_Text(entity.models[model].tagName));
    }
}

static void Dump_Cutscene(const void *asset, FILE *out)
{
    const CutsceneResource &cutscene = *(const CutsceneResource *)asset;
    fprintf(out, "  looping %u skippable %u hidePlayer %u hideHud %u renderPlayerFull %u keepCameraEffects %u\n",
        cutscene.looping, cutscene.skippable, cutscene.hidePlayer, cutscene.hideHud, cutscene.renderPlayerFull,
        cutscene.keepCameraEffects);
    fprintf(out, "  unknown_6 %u unknown_8 %u unknown_A %u\n", cutscene.unknown_6, cutscene.unknown_8,
        cutscene.unknown_A);
    fprintf(out, "  %d entities, %d sections\n", cutscene.entityCount, cutscene.sectionCount);
    Dump_EntityDefs(out, cutscene.entities, cutscene.entityCount);
    for (int32_t i = 0; cutscene.sections && i < cutscene.sectionCount; ++i)
    {
        const SectionDef &section = cutscene.sections[i];
        fprintf(out, "    section %d: %d entities, %d scene animations\n", i, section.entityCount,
            section.sceneAnimCount);
        Dump_EntityDefs(out, section.entities, section.entityCount);
        for (int32_t anim = 0; section.sceneAnims && anim < section.sceneAnimCount; ++anim)
            fprintf(out, "      scene animation %s\n",
                section.sceneAnims[anim] ? Dump_Text(section.sceneAnims[anim]->name) : "<null>");
    }
}

static const char *const g_customCameraViewTypeNames[CUSTOM_CAMERA_VIEW_COUNT] = {
    "none", "world", "offset", "offset_abs", "entity", "entity_abs", "vehicle_driver", "external",
};

static void Dump_CustomCameraList(const void *asset, FILE *out)
{
    const CustomCameraList &list = *(const CustomCameraList *)asset;
    fprintf(out, "  %d cameras\n", list.cameraCount);
    for (int32_t i = 0; list.cameras && i < list.cameraCount; ++i)
    {
        const CustomCamera &camera = list.cameras[i];
        fprintf(out, "    '%s' %s entity '%s' lookAt '%s'\n", Dump_Text(camera.name),
            (uint32_t)camera.viewType < CUSTOM_CAMERA_VIEW_COUNT ? g_customCameraViewTypeNames[camera.viewType]
                                                                 : "<bad view type>",
            Dump_Text(camera.entityName), Dump_Text(camera.lookAtEntityName));
        fprintf(out, "      origin (%g %g %g) angles (%g %g %g) lookAtOffset (%g %g %g) lerp %g %g %g\n",
            camera.origin[0], camera.origin[1], camera.origin[2], camera.angles[0], camera.angles[1],
            camera.angles[2], camera.lookAtOffset[0], camera.lookAtOffset[1], camera.lookAtOffset[2], camera.lerpTime,
            camera.lerpAccelTime, camera.lerpDecelTime);
        fprintf(out, "      dof near %g %g far %g %g blur %g %g lerp %g %g %g, fov %g lerp %g %g %g\n",
            camera.dofNearStart, camera.dofNearEnd, camera.dofFarStart, camera.dofFarEnd, camera.dofNearBlur,
            camera.dofFarBlur, camera.dofLerpTime, camera.dofLerpAccelTime, camera.dofLerpDecelTime, camera.fov,
            camera.fovLerpTime, camera.fovLerpAccelTime, camera.fovLerpDecelTime);
    }
}

void Dump_RegisterFxScene()
{
    DB_SetDumpFunction(ASSET_TYPE_XMLTREE, Dump_XmlTree);
    DB_SetDumpFunction(ASSET_TYPE_SCENE_ANIMATION, Dump_SceneAnim);
    DB_SetDumpFunction(ASSET_TYPE_CUTSCENE, Dump_Cutscene);
    DB_SetDumpFunction(ASSET_TYPE_CUSTOM_CAMERA, Dump_CustomCameraList);
}

} // namespace qos

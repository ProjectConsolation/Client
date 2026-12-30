#include "load_weapon.h"

namespace qos
{

// From the first pickup sound to the last notetrack sound: one run of names in both structs.
static constexpr int32_t WEAPON_SOUND_COUNT = 53;
static_assert(offsetof(WeaponDefDisk, bounceSound) - offsetof(WeaponDefDisk, pickupSound)
    == WEAPON_SOUND_COUNT * sizeof(DiskPtr));
static_assert(offsetof(WeaponDef, bounceSound) - offsetof(WeaponDef, pickupSound)
    == WEAPON_SOUND_COUNT * sizeof(const char *));

// Copies the fields first to last, a run without pointers that is the same in both structs.
#define WEAPON_COPY(first, last)                                                                                   \
    do                                                                                                             \
    {                                                                                                              \
        constexpr size_t from = offsetof(WeaponDefDisk, first);                                                    \
        constexpr size_t to = offsetof(WeaponDef, first);                                                          \
        constexpr size_t size = offsetof(WeaponDefDisk, last) + sizeof(WeaponDefDisk::last) - from;                \
        static_assert(size == offsetof(WeaponDef, last) + sizeof(WeaponDef::last) - to);                           \
        memcpy((uint8_t *)weapon + to, (const uint8_t *)disk + from, size);                                        \
    } while (0)

static void CopyWeaponDefValues(const WeaponDefDisk *disk, WeaponDef *weapon)
{
    WEAPON_COPY(playerAnimType, fireType);
    WEAPON_COPY(stance, stance);
    WEAPON_COPY(iReticleCenterSize, fProneRotMinSpeed);
    WEAPON_COPY(hudIconRatio, hudIconRatio);
    WEAPON_COPY(ammoCounterIconRatio, iStartAmmo);
    WEAPON_COPY(iAmmoIndex, iAmmoIndex);
    WEAPON_COPY(iClipIndex, shotCount);
    WEAPON_COPY(iSharedAmmoCapIndex, unknown_3B8);
    WEAPON_COPY(overlayReticle, fAdsViewBobMult);
    WEAPON_COPY(nightVisionSetLerpTime, unknown_4BC);
    WEAPON_COPY(bCookOffHold, laserSightDuringNightvision);
    WEAPON_COPY(killIconRatio, flipKillIcon);
    WEAPON_COPY(dpadIconRatio, iReloadStartAdd);
    WEAPON_COPY(altWeaponIndex, altWeaponIndex);
    WEAPON_COPY(silencerWeaponIndex, silencerWeaponIndex);
    WEAPON_COPY(iDropAmmoMin, projectileCurvature);
    WEAPON_COPY(projExplosion, projExplosion);
    WEAPON_COPY(projExplosionEffectForceNormalUp, projExplosionEffectForceNormalUp);
    WEAPON_COPY(bProjImpactExplode, bProjTakesDamage);
    WEAPON_COPY(parallelBounce, perpendicularBounce);
    WEAPON_COPY(vProjectileColor, projIgnitionDelay);
    WEAPON_COPY(fAdsAimPitch, maxDist);
    WEAPON_COPY(accuracyGraphKnotCount, fPlayerPositionDist);
    WEAPON_COPY(iUseHintStringIndex, vertViewJitter);
    WEAPON_COPY(fOOPosAnimLength, locationDamageMultipliers);
    WEAPON_COPY(unknown_924, ikWristRightTwistRotDn);
}

#undef WEAPON_COPY

static void Load_XStringArray(const DiskPtr *disk, const char **strings, int32_t count)
{
    for (int32_t i = 0; i < count; ++i)
        Load_XString(disk[i], &strings[i]);
}

// jb_mp_s: 0x103D07C0
static void Load_AccuracyGraph(DiskPtr disk, float (**knots)[2], int32_t knotCount)
{
    *knots = Load_Data<float[2]>(disk, 3, knotCount);
}

// jb_mp_s: 0x103DA930
static void Load_WeaponDef(WeaponDef *weapon)
{
    WeaponDefDisk *disk = Load_Disk<WeaponDefDisk>();
    CopyWeaponDefValues(disk, weapon);

    DB_PushStreamPos(XFILE_BLOCK_VIRTUAL);
    Load_XString(disk->szInternalName, &weapon->szInternalName);
    Load_XString(disk->szDisplayName, &weapon->szDisplayName);
    Load_XString(disk->szOverlayName, &weapon->szOverlayName);
    Load_XModelPtr(&disk->gunXModel, &weapon->gunXModel);
    Load_XModelPtr(&disk->handXModel, &weapon->handXModel);
    Load_XStringArray(disk->szXAnims, weapon->szXAnims, NUM_WEAP_ANIMS);
    Load_XString(disk->szModeName, &weapon->szModeName);
    Load_XString(disk->szPlayerAnimWeaponName, &weapon->szPlayerAnimWeaponName);
    Load_FxEffectDefHandle(&disk->viewFlashEffect, &weapon->viewFlashEffect);
    Load_FxEffectDefHandle(&disk->worldFlashEffect, &weapon->worldFlashEffect);
    for (int32_t i = 0; i < WEAPON_SOUND_COUNT; ++i)
        Load_SndAliasCustom(&disk->pickupSound + i, &weapon->pickupSound + i);
    // jb_mp_s: 0x103D46E0
    weapon->bounceSound = Load_StructPtr<const char *, DiskPtr>(disk->bounceSound, 3, WEAPON_SURFACE_COUNT,
        Load_SndAliasCustom);
    Load_FxEffectDefHandle(&disk->viewShellEjectEffect, &weapon->viewShellEjectEffect);
    Load_FxEffectDefHandle(&disk->worldShellEjectEffect, &weapon->worldShellEjectEffect);
    Load_FxEffectDefHandle(&disk->viewLastShotEjectEffect, &weapon->viewLastShotEjectEffect);
    Load_FxEffectDefHandle(&disk->worldLastShotEjectEffect, &weapon->worldLastShotEjectEffect);
    Load_MaterialHandle(&disk->reticleCenter, &weapon->reticleCenter);
    Load_MaterialHandle(&disk->reticleSide, &weapon->reticleSide);
    Load_XModelPtr(&disk->worldModel, &weapon->worldModel);
    Load_XModelPtr(&disk->worldClipModel, &weapon->worldClipModel);
    Load_XModelPtr(&disk->rocketModel, &weapon->rocketModel);
    Load_XString(disk->szBulletTagFormat, &weapon->szBulletTagFormat);
    Load_XString(disk->szRocketTag, &weapon->szRocketTag);
    Load_XModelPtr(&disk->knifeModel, &weapon->knifeModel);
    Load_MaterialHandle(&disk->hudIcon, &weapon->hudIcon);
    Load_MaterialHandle(&disk->ammoCounterIcon, &weapon->ammoCounterIcon);
    Load_XString(disk->szAmmoName, &weapon->szAmmoName);
    Load_XString(disk->szClipName, &weapon->szClipName);
    Load_XString(disk->szSharedAmmoCapName, &weapon->szSharedAmmoCapName);
    Load_MaterialHandle(&disk->overlayMaterial, &weapon->overlayMaterial);
    Load_XString(disk->szNightVisionSet, &weapon->szNightVisionSet);
    Load_XString(disk->unknown_4C4, &weapon->unknown_4C4);
    Load_MaterialHandle(&disk->killIcon, &weapon->killIcon);
    Load_MaterialHandle(&disk->dpadIcon, &weapon->dpadIcon);
    Load_XString(disk->szAltWeaponName, &weapon->szAltWeaponName);
    Load_XString(disk->szSilencerWeaponName, &weapon->szSilencerWeaponName);
    for (int32_t i = 0; i < WEAPON_ATTACHMENT_COUNT; ++i)
        Load_XModelPtr(&disk->attachModel[i], &weapon->attachModel[i]);
    Load_XStringArray(disk->szAttachTag, weapon->szAttachTag, WEAPON_ATTACHMENT_COUNT);
    Load_XModelPtr(&disk->projectileModel, &weapon->projectileModel);
    Load_FxEffectDefHandle(&disk->projExplosionEffect, &weapon->projExplosionEffect);
    Load_FxEffectDefHandle(&disk->projDudEffect, &weapon->projDudEffect);
    Load_SndAliasCustom(&disk->projExplosionSound, &weapon->projExplosionSound);
    Load_SndAliasCustom(&disk->projDudSound, &weapon->projDudSound);
    Load_FxEffectDefHandle(&disk->projActivateEffect, &weapon->projActivateEffect);
    Load_FxEffectDefHandle(&disk->projBeepEffect, &weapon->projBeepEffect);
    Load_SndAliasCustom(&disk->projBeepSound, &weapon->projBeepSound);
    Load_FxEffectDefHandle(&disk->projTrailEffect, &weapon->projTrailEffect);
    Load_FxEffectDefHandle(&disk->projIgnitionEffect, &weapon->projIgnitionEffect);
    Load_SndAliasCustom(&disk->projIgnitionSound, &weapon->projIgnitionSound);
    // Both graphs are read with accuracyGraphKnotCount; the DLL never reads the original's count here.
    for (int32_t i = 0; i < 2; ++i)
    {
        const int32_t knotCount = disk->accuracyGraphKnotCount[i];
        Load_XString(disk->accuracyGraphName[i], &weapon->accuracyGraphName[i]);
        Load_AccuracyGraph(disk->accuracyGraphKnots[i], &weapon->accuracyGraphKnots[i], knotCount);
        Load_AccuracyGraph(disk->originalAccuracyGraphKnots[i], &weapon->originalAccuracyGraphKnots[i], knotCount);
    }
    Load_XString(disk->szUseHintString, &weapon->szUseHintString);
    Load_XString(disk->dropHintString, &weapon->dropHintString);
    Load_XString(disk->szScript, &weapon->szScript);
    Load_XString(disk->fireRumble, &weapon->fireRumble);
    Load_XString(disk->meleeImpactRumble, &weapon->meleeImpactRumble);
    DB_PopStreamPos();
}

// jb_mp_s: 0x103E0D20
static WeaponDef *Load_WeaponDefAsset(WeaponDef *weapon)
{
    return DB_AddXAsset(ASSET_TYPE_WEAPON, weapon, weapon->szInternalName);
}

// jb_mp_s: 0x103DBE80
void Load_WeaponDefPtr(DiskPtr *slot, WeaponDef **weapon)
{
    Load_AssetPtr(slot, weapon, Load_WeaponDef, Load_WeaponDefAsset);
}

// Models, materials and effects all begin with their name.
static const char *AssetName(const void *asset)
{
    if (!asset)
        return "-";
    const char *name = *(const char *const *)asset;
    return name ? name : "<no name>";
}

static const char *Text(const char *string)
{
    return string && *string ? string : "-";
}

static void DumpFloats(FILE *out, const char *name, const float *values, int32_t count)
{
    fprintf(out, "  %s:", name);
    for (int32_t i = 0; i < count; ++i)
        fprintf(out, " %g", values[i]);
    fprintf(out, "\n");
}

static void DumpWeaponSounds(const WeaponDef *weapon, FILE *out)
{
    static const char *const names[WEAPON_SOUND_COUNT] = {
        "pickup", "pickupPlayer", "ammoPickup", "ammoPickupPlayer", "projectile", "pullback", "pullbackPlayer",
        "fire", "firePlayer", "fireLoop", "fireLoopPlayer", "fireStop", "fireStopPlayer", "fireLast",
        "fireLastPlayer", "emptyFire", "emptyFirePlayer", "meleeSwipe", "meleeSwipePlayer", "meleeHit", "meleeMiss",
        "rechamber", "rechamberPlayer", "reload", "reloadPlayer", "reloadEmpty", "reloadEmptyPlayer", "reloadStart",
        "reloadStartPlayer", "reloadEnd", "reloadEndPlayer", "detonate", "detonatePlayer", "nightVisionWear",
        "nightVisionWearPlayer", "nightVisionRemove", "nightVisionRemovePlayer", "altSwitch", "altSwitchPlayer",
        "raise", "raisePlayer", "firstRaise", "firstRaisePlayer", "putaway", "putawayPlayer", "silencerAttach",
        "silencerAttachPlayer", "silencerDetach", "silencerDetachPlayer", "noteTrackA", "noteTrackB", "noteTrackC",
        "noteTrackD",
    };
    for (int32_t i = 0; i < WEAPON_SOUND_COUNT; ++i)
        if (const char *sound = (&weapon->pickupSound)[i])
            fprintf(out, "  sound %s: %s\n", names[i], sound);
    if (weapon->bounceSound)
        for (int32_t i = 0; i < WEAPON_SURFACE_COUNT; ++i)
            fprintf(out, "  sound bounce[%d]: %s\n", i, Text(weapon->bounceSound[i]));
    fprintf(out, "  projectile sounds: explosion %s, dud %s, beep %s, ignition %s\n", Text(weapon->projExplosionSound),
        Text(weapon->projDudSound), Text(weapon->projBeepSound), Text(weapon->projIgnitionSound));
}

static void DumpWeaponAssets(const WeaponDef *weapon, FILE *out)
{
    fprintf(out, "  models: gun %s, hands %s, world %s, clip %s, rocket %s, knife %s, projectile %s\n",
        AssetName(weapon->gunXModel), AssetName(weapon->handXModel), AssetName(weapon->worldModel),
        AssetName(weapon->worldClipModel), AssetName(weapon->rocketModel), AssetName(weapon->knifeModel),
        AssetName(weapon->projectileModel));
    for (int32_t i = 0; i < WEAPON_ATTACHMENT_COUNT; ++i)
        if (weapon->attachModel[i])
            fprintf(out, "  attached[%d]: %s at %s\n", i, AssetName(weapon->attachModel[i]),
                Text(weapon->szAttachTag[i]));
    fprintf(out, "  materials: reticle %s / %s, hud %s, ammo %s, overlay %s, kill %s, dpad %s\n",
        AssetName(weapon->reticleCenter), AssetName(weapon->reticleSide), AssetName(weapon->hudIcon),
        AssetName(weapon->ammoCounterIcon), AssetName(weapon->overlayMaterial), AssetName(weapon->killIcon),
        AssetName(weapon->dpadIcon));
    fprintf(out, "  flash: view %s, world %s\n", AssetName(weapon->viewFlashEffect),
        AssetName(weapon->worldFlashEffect));
    fprintf(out, "  shells: view %s, world %s, last view %s, last world %s\n", AssetName(weapon->viewShellEjectEffect),
        AssetName(weapon->worldShellEjectEffect), AssetName(weapon->viewLastShotEjectEffect),
        AssetName(weapon->worldLastShotEjectEffect));
    fprintf(out, "  projectile effects: explosion %s, dud %s, activate %s, beep %s, trail %s, ignition %s\n",
        AssetName(weapon->projExplosionEffect), AssetName(weapon->projDudEffect), AssetName(weapon->projActivateEffect),
        AssetName(weapon->projBeepEffect), AssetName(weapon->projTrailEffect), AssetName(weapon->projIgnitionEffect));
}

static void Dump_WeaponDef(const void *asset, FILE *out)
{
    const WeaponDef *weapon = (const WeaponDef *)asset;
    fprintf(out, "  display %s, overlay %s, mode %s, anims of %s\n", Text(weapon->szDisplayName),
        Text(weapon->szOverlayName), Text(weapon->szModeName), Text(weapon->szPlayerAnimWeaponName));
    fprintf(out, "  animType %d, type %d, class %d, penetrate %d, impact %d, inventory %d, fireType %d, stance %d\n",
        weapon->playerAnimType, weapon->weapType, weapon->weapClass, weapon->penetrateType, weapon->impactType,
        weapon->inventoryType, weapon->fireType, weapon->stance);
    for (int32_t i = 0; i < NUM_WEAP_ANIMS; ++i)
        if (weapon->szXAnims[i] && *weapon->szXAnims[i])
            fprintf(out, "  anim[%d]: %s\n", i, weapon->szXAnims[i]);
    DumpWeaponAssets(weapon, out);
    DumpWeaponSounds(weapon, out);
    fprintf(out, "  ammo %s (start %d, max %d), clip %s (%d), shots %d, shared %s, tags %s / %s\n",
        Text(weapon->szAmmoName), weapon->iStartAmmo, weapon->iMaxAmmo, Text(weapon->szClipName), weapon->iClipSize,
        weapon->shotCount, Text(weapon->szSharedAmmoCapName), Text(weapon->szBulletTagFormat), Text(weapon->szRocketTag));
    fprintf(out, "  damage %d to %d at %g to %g, player %d to %d, melee %d\n", weapon->damage, weapon->minDamage,
        weapon->fMaxDamageRange, weapon->fMinDamageRange, weapon->playerDamage, weapon->minPlayerDamage,
        weapon->iMeleeDamage);
    fprintf(out, "  times: fire %d (anim %d), rechamber %d, hold %d, melee %d, fuse %d\n", weapon->iFireTime,
        weapon->iFireAnimTime, weapon->iRechamberTime, weapon->iHoldFireTime, weapon->iMeleeTime, weapon->fuseTime);
    fprintf(out,
        "  times: reload %d, empty %d, add %d, start %d, end %d, drop %d, raise %d, first raise %d, cover %d / %d\n",
        weapon->iReloadTime, weapon->iReloadEmptyTime, weapon->iReloadAddTime, weapon->iReloadStartTime,
        weapon->iReloadEndTime, weapon->iDropTime, weapon->iRaiseTime, weapon->iFirstRaiseTime, weapon->iCoverDropTime,
        weapon->iCoverRaiseTime);
    fprintf(out, "  ads: fov %g, in %d, out %d, idle %g, spread %g, sight %d, bolt %d\n", weapon->fAdsZoomFov,
        weapon->iAdsTransInTime, weapon->iAdsTransOutTime, weapon->fAdsIdleAmount, weapon->fAdsSpread,
        weapon->aimDownSight, weapon->bBoltAction);
    DumpFloats(out, "scope fov", weapon->fScopeZoomFov, WEAPON_SCOPE_ZOOM_COUNT);
    DumpFloats(out, "hip spread min, max (stand, ducked, cover)", &weapon->fHipSpreadStandMin, 6);
    DumpFloats(out, "ads gun kick", &weapon->adsGunKickReducedKickPercent, 9);
    DumpFloats(out, "ads view kick", &weapon->fAdsViewKickPitchMin, 5);
    DumpFloats(out, "hip gun kick", &weapon->hipGunKickReducedKickPercent, 9);
    DumpFloats(out, "hip view kick", &weapon->fHipViewKickPitchMin, 5);
    fprintf(out, "  move %g, ads move %g, sprint %g, range %g\n", weapon->moveSpeedScale, weapon->adsMoveSpeedScale,
        weapon->sprintDurationScale, weapon->enemyCrosshairRange);
    fprintf(out, "  alt %s, silencer %s, silenced %d, laser %d, drop ammo %d to %d, clip only %d, segmented %d (%d, %d)\n",
        Text(weapon->szAltWeaponName), Text(weapon->szSilencerWeaponName), weapon->silenced, weapon->bLaserSight,
        weapon->iDropAmmoMin, weapon->iDropAmmoMax, weapon->bClipOnly, weapon->bSegmentedReload,
        weapon->iReloadAmmoAdd, weapon->iReloadStartAdd);
    if (weapon->weapType != WEAPTYPE_BULLET)
    {
        fprintf(out, "  projectile: explosion %d, radius %d / %d, damage %d / %d, speed %d up %d, cone %g, sticky %d\n",
            weapon->projExplosion, weapon->iExplosionRadius, weapon->iExplosionRadiusMin, weapon->iExplosionInnerDamage,
            weapon->iExplosionOuterDamage, weapon->iProjectileSpeed, weapon->iProjectileSpeedUp,
            weapon->damageConeAngle, weapon->stickiness);
        DumpFloats(out, "parallel bounce", weapon->parallelBounce, WEAPON_SURFACE_COUNT);
        DumpFloats(out, "perpendicular bounce", weapon->perpendicularBounce, WEAPON_SURFACE_COUNT);
    }
    for (int32_t i = 0; i < 2; ++i)
    {
        fprintf(out, "  accuracy graph %s:", Text(weapon->accuracyGraphName[i]));
        for (int32_t k = 0; weapon->accuracyGraphKnots[i] && k < weapon->accuracyGraphKnotCount[i]; ++k)
            fprintf(out, " (%g %g)", weapon->accuracyGraphKnots[i][k][0], weapon->accuracyGraphKnots[i][k][1]);
        fprintf(out, "\n");
    }
    DumpFloats(out, "hit location damage", weapon->locationDamageMultipliers, WEAPON_HITLOC_COUNT);
    fprintf(out, "  rumble: fire %s, melee %s; hints: use %s, drop %s; script %s; night vision %s\n",
        Text(weapon->fireRumble), Text(weapon->meleeImpactRumble), Text(weapon->szUseHintString),
        Text(weapon->dropHintString), Text(weapon->szScript), Text(weapon->szNightVisionSet));
    fprintf(out, "  fire types: single %d, auto %d, burst %d %d %d\n", weapon->bFireTypeSingleShot,
        weapon->bFireTypeFullAuto, weapon->bFireTypeBurst2, weapon->bFireTypeBurst3, weapon->bFireTypeBurst4);
    DumpFloats(out, "ik offset (hip, ads, ads 3rd, reload)", weapon->ikWeaponOffset, 12);
    DumpFloats(out, "ik angles (hip, ads, ads 3rd, reload)", weapon->ikWeaponOffsetAng, 12);
    DumpFloats(out, "ik recoil (hip, ads)", &weapon->ikRecoilHipForce, 10);
}

void Dump_RegisterSound();

void Dump_RegisterWeapon()
{
    DB_SetDumpFunction(ASSET_TYPE_WEAPON, Dump_WeaponDef);
    Dump_RegisterSound();
}

} // namespace qos

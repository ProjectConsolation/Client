#pragma once

// Weapons and sounds, as jb_mp_s.dll stores them. No WeaponDef field names survive in the DLL; the names are
// CoD4's where the use in the DLL agrees. unknown_<offset> is a field whose meaning is not known.

#include "zone_assets.h"

#include <cstddef>

namespace qos
{

// The same count as the surface types (bark to metalgrate, and default).
constexpr int32_t WEAPON_SURFACE_COUNT = 30;
constexpr int32_t WEAPON_ATTACHMENT_COUNT = 16;
constexpr int32_t WEAPON_SCOPE_ZOOM_COUNT = 6;
constexpr int32_t WEAPON_HITLOC_COUNT = 19;

// Names at 0x105566FC.
enum weapType_t : int32_t
{
    WEAPTYPE_BULLET = 0,
    WEAPTYPE_GRENADE = 1,
    WEAPTYPE_PROJECTILE = 2,
    WEAPTYPE_BINOCULARS = 3,
    WEAPTYPE_NUM = 4,
};

// Names at 0x10556614.
enum weapClass_t : int32_t
{
    WEAPCLASS_UNARMED = 0,
    WEAPCLASS_RIFLE = 1,
    WEAPCLASS_MG = 2,
    WEAPCLASS_SMG = 3,
    WEAPCLASS_SPREAD = 4,
    WEAPCLASS_PISTOL = 5,
    WEAPCLASS_GRENADE = 6,
    WEAPCLASS_ROCKETLAUNCHER = 7,
    WEAPCLASS_TURRET = 8,
    WEAPCLASS_NON_PLAYER = 9,
    WEAPCLASS_ITEM = 10,
    WEAPCLASS_TASER = 11,
    WEAPCLASS_PHONE = 12,
    WEAPCLASS_NUM = 13,
};

// Names at 0x10556738.
enum PenetrateType : int32_t
{
    PENETRATE_TYPE_NONE = 0,
    PENETRATE_TYPE_SMALL = 1,
    PENETRATE_TYPE_MEDIUM = 2,
    PENETRATE_TYPE_LARGE = 3,
    PENETRATE_TYPE_COUNT = 4,
};

// Names at 0x1055670C.
enum weapInventoryType_t : int32_t
{
    WEAPINVENTORY_PRIMARY = 0,
    WEAPINVENTORY_OFFHAND = 1,
    WEAPINVENTORY_ITEM = 2,
    WEAPINVENTORY_ALTMODE = 3,
    WEAPINVENTORY_SIDEARM = 4,
    WEAPINVENTORY_POWER = 5,
    WEAPINVENTORYCOUNT = 6,
};

// Names at 0x10556724.
enum weapFireType_t : int32_t
{
    WEAPON_FIRETYPE_FULLAUTO = 0,
    WEAPON_FIRETYPE_SINGLESHOT = 1,
    WEAPON_FIRETYPE_BURSTFIRE2 = 2,
    WEAPON_FIRETYPE_BURSTFIRE3 = 3,
    WEAPON_FIRETYPE_BURSTFIRE4 = 4,
    WEAPON_FIRETYPECOUNT = 5,
};

enum WeapStickinessType : int32_t
{
    WEAPSTICKINESS_NONE = 0,
    WEAPSTICKINESS_ALL = 1,
    WEAPSTICKINESS_GROUND = 2,
    WEAPSTICKINESS_GROUND_WITH_YAW = 3,
    WEAPSTICKINESS_COUNT = 4,
};

// Index into WeaponDef::szXAnims. Names at 0x10557040.
enum weapAnimFiles_t : int32_t
{
    WEAP_ANIM_ROOT = 0,
    WEAP_ANIM_IDLE = 1,
    WEAP_ANIM_EMPTY_IDLE = 2,
    WEAP_ANIM_FIRE = 3,
    WEAP_ANIM_HOLD_FIRE = 4,
    WEAP_ANIM_LASTSHOT = 5,
    WEAP_ANIM_RECHAMBER = 6,
    WEAP_ANIM_MELEE = 7,
    WEAP_ANIM_MELEE2 = 8,
    WEAP_ANIM_RELOAD = 9,
    WEAP_ANIM_RELOAD_EMPTY = 10,
    WEAP_ANIM_RELOAD_START = 11,
    WEAP_ANIM_RELOAD_END = 12,
    WEAP_ANIM_RAISE = 13,
    WEAP_ANIM_FIRST_RAISE = 14,
    WEAP_ANIM_DROP = 15,
    WEAP_ANIM_ALT_RAISE = 16,
    WEAP_ANIM_ALT_DROP = 17,
    WEAP_ANIM_QUICK_RAISE = 18,
    WEAP_ANIM_QUICK_DROP = 19,
    WEAP_ANIM_EMPTY_RAISE = 20,
    WEAP_ANIM_EMPTY_DROP = 21,
    WEAP_ANIM_SPRINT_IN = 22,
    WEAP_ANIM_SPRINT_LOOP = 23,
    WEAP_ANIM_SPRINT_OUT = 24,
    WEAP_ANIM_DETONATE = 25,
    WEAP_ANIM_NIGHTVISION_WEAR = 26,
    WEAP_ANIM_NIGHTVISION_REMOVE = 27,
    WEAP_ANIM_ADS_FIRE = 28,
    WEAP_ANIM_ADS_LASTSHOT = 29,
    WEAP_ANIM_ADS_RECHAMBER = 30,
    WEAP_ANIM_SILENCER_ON = 31,
    WEAP_ANIM_SILENCER_OFF = 32,
    WEAP_ANIM_ADS_UP = 33,
    WEAP_ANIM_ADS_DOWN = 34,
    NUM_WEAP_ANIMS = 35,
};

// The sounds of a weapon are only named: the DLL replaces the name by the alias list it finds.
struct WeaponDef
{
    const char *szInternalName;
    const char *szDisplayName;
    const char *szOverlayName;
    XModel *gunXModel;
    XModel *handXModel;
    const char *szXAnims[NUM_WEAP_ANIMS];
    const char *szModeName;
    int32_t playerAnimType;
    weapType_t weapType;
    weapClass_t weapClass;
    PenetrateType penetrateType;
    int32_t impactType;
    int32_t unknown_0B8;
    weapInventoryType_t inventoryType;
    weapFireType_t fireType;
    const char *szPlayerAnimWeaponName; // the weapon the player animation script is matched against, when not this one
    int32_t stance;
    FxEffectDef *viewFlashEffect;
    FxEffectDef *worldFlashEffect;
    const char *pickupSound;
    const char *pickupSoundPlayer;
    const char *ammoPickupSound;
    const char *ammoPickupSoundPlayer;
    const char *projectileSound;
    const char *pullbackSound;
    const char *pullbackSoundPlayer;
    const char *fireSound;
    const char *fireSoundPlayer;
    const char *fireLoopSound;
    const char *fireLoopSoundPlayer;
    const char *fireStopSound;
    const char *fireStopSoundPlayer;
    const char *fireLastSound;
    const char *fireLastSoundPlayer;
    const char *emptyFireSound;
    const char *emptyFireSoundPlayer;
    const char *meleeSwipeSound;
    const char *meleeSwipeSoundPlayer;
    const char *meleeHitSound;
    const char *meleeMissSound;
    const char *rechamberSound;
    const char *rechamberSoundPlayer;
    const char *reloadSound;
    const char *reloadSoundPlayer;
    const char *reloadEmptySound;
    const char *reloadEmptySoundPlayer;
    const char *reloadStartSound;
    const char *reloadStartSoundPlayer;
    const char *reloadEndSound;
    const char *reloadEndSoundPlayer;
    const char *detonateSound;
    const char *detonateSoundPlayer;
    const char *nightVisionWearSound;
    const char *nightVisionWearSoundPlayer;
    const char *nightVisionRemoveSound;
    const char *nightVisionRemoveSoundPlayer;
    const char *altSwitchSound;
    const char *altSwitchSoundPlayer;
    const char *raiseSound;
    const char *raiseSoundPlayer;
    const char *firstRaiseSound;
    const char *firstRaiseSoundPlayer;
    const char *putawaySound;
    const char *putawaySoundPlayer;
    const char *silencerAttachSound;
    const char *silencerAttachSoundPlayer;
    const char *silencerDetachSound;
    const char *silencerDetachSoundPlayer;
    const char *noteTrackSound[4]; // played by the notetracks noteTrackSoundA to noteTrackSoundD
    const char **bounceSound; // [WEAPON_SURFACE_COUNT]
    FxEffectDef *viewShellEjectEffect;
    FxEffectDef *worldShellEjectEffect;
    FxEffectDef *viewLastShotEjectEffect;
    FxEffectDef *worldLastShotEjectEffect;
    Material *reticleCenter;
    Material *reticleSide;
    int32_t iReticleCenterSize;
    int32_t iReticleSideSize;
    int32_t iReticleMinOfs;
    int32_t activeReticleType;
    float vStandMove[3];
    float vStandRot[3];
    float vDuckedOfs[3];
    float vDuckedMove[3];
    float vDuckedRot[3];
    float vProneOfs[3];
    float vProneMove[3];
    float vProneRot[3];
    float fPosMoveRate;
    float fPosProneMoveRate;
    float fStandMoveMinSpeed;
    float fDuckedMoveMinSpeed;
    float fProneMoveMinSpeed;
    float fPosRotRate;
    float fPosProneRotRate;
    float fStandRotMinSpeed;
    float fDuckedRotMinSpeed;
    float fProneRotMinSpeed;
    XModel *worldModel;
    XModel *worldClipModel;
    XModel *rocketModel;
    const char *szBulletTagFormat; // tag of each round in the cylinder, "TAG_BULLET_0%d_SW500"
    const char *szRocketTag; // where rocketModel is attached
    XModel *knifeModel;
    Material *hudIcon;
    int32_t hudIconRatio;
    Material *ammoCounterIcon;
    int32_t ammoCounterIconRatio;
    int32_t ammoCounterClip;
    int32_t iStartAmmo;
    const char *szAmmoName;
    int32_t iAmmoIndex;
    const char *szClipName;
    int32_t iClipIndex;
    int32_t iMaxAmmo;
    int32_t iClipSize;
    int32_t shotCount;
    const char *szSharedAmmoCapName;
    int32_t iSharedAmmoCapIndex;
    int32_t iSharedAmmoCap;
    int32_t damage;
    int32_t playerDamage;
    int32_t iMeleeDamage;
    int32_t iDamageType;
    int32_t iFireDelay;
    int32_t iMeleeDelay;
    int32_t meleeChargeDelay;
    int32_t iDetonateDelay;
    int32_t iFireTime;
    int32_t iFireAnimTime; // length of the third person fire animation event, iFireTime when 0
    int32_t unknown_2DC;
    int32_t iRechamberTime;
    int32_t iRechamberBoltTime;
    int32_t iHoldFireTime;
    int32_t iDetonateTime;
    int32_t iMeleeTime;
    int32_t meleeChargeTime;
    int32_t iReloadTime;
    int32_t reloadShowRocketTime;
    int32_t iReloadStartEjectTime; // when the empty shells leave the cylinder; not ejected while firing when set
    int32_t iReloadEmptyTime;
    int32_t iReloadAddTime;
    int32_t iReloadStartTime;
    int32_t iReloadStartAddTime;
    int32_t iReloadEndTime;
    int32_t iDropTime;
    int32_t iRaiseTime;
    int32_t iAltDropTime;
    int32_t iAltRaiseTime;
    int32_t quickDropTime;
    int32_t quickRaiseTime;
    int32_t iFirstRaiseTime;
    int32_t iEmptyRaiseTime;
    int32_t iEmptyDropTime;
    int32_t iCoverDropTime;
    int32_t iCoverRaiseTime;
    int32_t sprintInTime;
    int32_t sprintLoopTime;
    int32_t sprintOutTime;
    int32_t iSilencerAttachTime;
    int32_t iSilencerDetachTime;
    int32_t nightVisionWearTime;
    int32_t nightVisionWearTimeFadeOutEnd;
    int32_t nightVisionWearTimePowerUp;
    int32_t nightVisionRemoveTime;
    int32_t nightVisionRemoveTimePowerDown;
    int32_t nightVisionRemoveTimeFadeInStart;
    int32_t fuseTime;
    int32_t aiFuseTime;
    int32_t iClipRotateFireDelay; // the cylinder or drum turns by one round this long after a shot
    int32_t iClipRotateFireTime;
    int32_t iClipRotateReloadDelay;
    int32_t iClipRotateReloadTime;
    float autoAimRange;
    float aimAssistRange;
    float aimAssistRangeAds;
    float aimPadding;
    float enemyCrosshairRange;
    int32_t crosshairColorChange;
    float moveSpeedScale;
    float adsMoveSpeedScale;
    float sprintDurationScale;
    float fAdsZoomFov;
    float fAdsZoomInFrac;
    float fAdsZoomOutFrac;
    float unknown_3B8[3]; // like the three above: 42, 0.5, 0.1. Not used by the DLL
    Material *overlayMaterial;
    int32_t overlayReticle;
    int32_t overlayInterface;
    float overlayWidth;
    float overlayHeight;
    float fAdsBobFactor;
    float fAdsViewBobMult;
    const char *szNightVisionSet; // vision set for night vision, instead of the map's
    int32_t nightVisionSetLerpTime;
    float fScopeZoomFov[WEAPON_SCOPE_ZOOM_COUNT]; // zoom steps of a scope, 0 when there are fewer
    float fHipSpreadStandMin;
    float fHipSpreadDuckedMin;
    float fHipSpreadCoverMin;
    float hipSpreadStandMax;
    float hipSpreadDuckedMax;
    float hipSpreadCoverMax;
    float fHipSpreadDecayRate;
    float fHipSpreadFireAdd;
    float unknown_420;
    float fHipSpreadTurnAdd;
    float fHipSpreadCoverTurnAdd;
    float fHipSpreadMoveAdd;
    float fHipSpreadCoverMoveAdd;
    float fHipSpreadDuckedDecay;
    float fHipSpreadCoverDecay;
    float fHipReticleSidePos;
    int32_t iAdsTransInTime;
    int32_t iAdsTransOutTime;
    float fAdsIdleAmount;
    float fHipIdleAmount;
    float adsIdleSpeed;
    float hipIdleSpeed;
    float fIdleCrouchFactor;
    float fIdleProneFactor;
    float fGunMaxPitch;
    float fGunMaxYaw;
    float swayMaxAngle;
    float swayLerpSpeed;
    float swayPitchScale;
    float swayYawScale;
    float swayHorizScale;
    float swayVertScale;
    float swayShellShockScale;
    float adsSwayMaxAngle;
    float adsSwayLerpSpeed;
    float adsSwayPitchScale;
    float adsSwayYawScale;
    float adsSwayHorizScale;
    float adsSwayVertScale;
    float unknown_49C;
    int32_t bRifleBullet;
    int32_t armorPiercing;
    int32_t bBoltAction;
    int32_t aimDownSight;
    int32_t bRechamberWhileAds;
    float adsViewErrorMin;
    float adsViewErrorMax;
    int32_t unknown_4BC[2];
    const char *unknown_4C4;
    int32_t bCookOffHold;
    int32_t bCanThrowBack; // "HINT_THROWBACKGRENADE"
    int32_t bCanReclaim; // "HINT_RECLAIMGRENADE"
    int32_t bClipOnly;
    int32_t adsFireOnly;
    int32_t bAlwaysAds;
    int32_t cancelAutoHolsterWhenEmpty;
    int32_t bUnloadOnReload; // the rounds left in the clip go back to the stock when a reload starts
    int32_t enhanced;
    int32_t laserSightDuringNightvision;
    Material *killIcon;
    int32_t killIconRatio;
    int32_t flipKillIcon;
    Material *dpadIcon;
    int32_t dpadIconRatio;
    int32_t bNoPartialReload;
    int32_t bSegmentedReload;
    int32_t iReloadAmmoAdd;
    int32_t iReloadStartAdd;
    const char *szAltWeaponName;
    uint32_t altWeaponIndex;
    const char *szSilencerWeaponName; // the same weapon with the silencer on or off
    uint32_t silencerWeaponIndex;
    XModel *attachModel[WEAPON_ATTACHMENT_COUNT];
    const char *szAttachTag[WEAPON_ATTACHMENT_COUNT];
    int32_t iDropAmmoMin;
    int32_t iDropAmmoMax;
    int32_t blocksProne;
    int32_t silenced;
    int32_t bLaserSight;
    int32_t bNoWeaponSwap; // no pickup hint while this weapon is held, except in "os" games
    int32_t iExplosionRadius;
    int32_t iExplosionRadiusMin;
    int32_t iExplosionInnerDamage;
    int32_t iExplosionOuterDamage;
    int32_t unknown_5CC[2];
    float damageConeAngle;
    int32_t iProjectileSpeed;
    int32_t iProjectileSpeedUp;
    int32_t iProjectileSpeedForward;
    int32_t iProjectileActivateDist;
    float projLifetime;
    float timeToAccelerate;
    float projectileCurvature;
    XModel *projectileModel;
    int32_t projExplosion;
    FxEffectDef *projExplosionEffect;
    int32_t projExplosionEffectForceNormalUp;
    FxEffectDef *projDudEffect;
    const char *projExplosionSound;
    const char *projDudSound;
    int32_t bProjImpactExplode;
    WeapStickinessType stickiness;
    int32_t hasDetonator;
    int32_t timedDetonation;
    int32_t rotate;
    int32_t holdButtonToThrow;
    int32_t freezeMovementWhenFiring;
    int32_t bProjTakesDamage; // the thrown entity can be shot
    FxEffectDef *projActivateEffect; // once, when the projectile starts
    FxEffectDef *projBeepEffect; // repeated once it is armed (proximity mine)
    const char *projBeepSound;
    float parallelBounce[WEAPON_SURFACE_COUNT];
    float perpendicularBounce[WEAPON_SURFACE_COUNT];
    FxEffectDef *projTrailEffect;
    float vProjectileColor[3];
    int32_t guidedMissileType;
    float maxSteeringAccel;
    int32_t projIgnitionDelay;
    FxEffectDef *projIgnitionEffect;
    const char *projIgnitionSound;
    float fAdsAimPitch;
    float fAdsCrosshairInFrac;
    float fAdsCrosshairOutFrac;
    int32_t adsGunKickReducedKickBullets;
    float adsGunKickReducedKickPercent;
    float fAdsGunKickPitchMin;
    float fAdsGunKickPitchMax;
    float fAdsGunKickYawMin;
    float fAdsGunKickYawMax;
    float fAdsGunKickAccel;
    float fAdsGunKickSpeedMax;
    float fAdsGunKickSpeedDecay;
    float fAdsGunKickStaticDecay;
    float fAdsViewKickPitchMin;
    float fAdsViewKickPitchMax;
    float fAdsViewKickYawMin;
    float fAdsViewKickYawMax;
    float fAdsViewKickCenterSpeed;
    float fAdsViewScatterMin;
    float fAdsViewScatterMax;
    float fAdsSpread;
    float unknown_7A4[2];
    int32_t hipGunKickReducedKickBullets;
    float hipGunKickReducedKickPercent;
    float fHipGunKickPitchMin;
    float fHipGunKickPitchMax;
    float fHipGunKickYawMin;
    float fHipGunKickYawMax;
    float fHipGunKickAccel;
    float fHipGunKickSpeedMax;
    float fHipGunKickSpeedDecay;
    float fHipGunKickStaticDecay;
    float fHipViewKickPitchMin;
    float fHipViewKickPitchMax;
    float fHipViewKickYawMin;
    float fHipViewKickYawMax;
    float fHipViewKickCenterSpeed;
    float fHipViewScatterMin;
    float fHipViewScatterMax;
    float fCoverAdsViewKickPitchMin;
    float fCoverAdsViewKickPitchMax;
    float fCoverAdsViewKickYawMin;
    float fCoverAdsViewKickYawMax;
    float fCoverAdsViewKickCenterSpeed;
    float fCoverHipViewKickPitchMin;
    float fCoverHipViewKickPitchMax;
    float fCoverHipViewKickYawMin;
    float fCoverHipViewKickYawMax;
    float fCoverHipViewKickCenterSpeed;
    float fightDist;
    float maxDist;
    const char *accuracyGraphName[2];
    float (*accuracyGraphKnots[2])[2];
    float (*originalAccuracyGraphKnots[2])[2];
    int32_t accuracyGraphKnotCount[2];
    int32_t originalAccuracyGraphKnotCount[2];
    int32_t iPositionReloadTransTime;
    float leftArc;
    float rightArc;
    float topArc;
    float bottomArc;
    float accuracy;
    float aiSpread;
    float playerSpread;
    float minTurnSpeed[2];
    float maxTurnSpeed[2];
    float pitchConvergenceTime;
    float yawConvergenceTime;
    float suppressTime;
    float maxRange;
    float fAnimHorRotateInc;
    float fPlayerPositionDist;
    const char *szUseHintString;
    const char *dropHintString;
    int32_t iUseHintStringIndex;
    int32_t dropHintStringIndex;
    float horizViewJitter;
    float vertViewJitter;
    const char *szScript;
    float fOOPosAnimLength[2];
    int32_t minDamage;
    int32_t minPlayerDamage;
    float fMaxDamageRange;
    float fMinDamageRange;
    float destabilizationRateTime;
    float destabilizationCurvatureMax;
    int32_t destabilizeDistance;
    float locationDamageMultipliers[WEAPON_HITLOC_COUNT];
    const char *fireRumble;
    const char *meleeImpactRumble;
    float unknown_924;
    float adsDofStart;
    float adsDofEnd;
    float unknown_930;
    float hipDofStart;
    float hipDofEnd;
    int32_t unknown_93C;
    float unknown_940[2];
    int32_t bFireTypeSingleShot; // the fire types the player can switch to
    int32_t bFireTypeFullAuto;
    int32_t bFireTypeBurst2;
    int32_t bFireTypeBurst3;
    int32_t bFireTypeBurst4;
    int32_t unknown_95C;
    float ikWeaponOffset[3];
    float ikWeaponOffsetAds[3];
    float ikWeaponOffsetAds3rd[3];
    float ikWeaponOffsetReload[3];
    float unknown_990[6];
    float ikWeaponOffsetAng[3];
    float ikWeaponOffsetAdsAng[3];
    float ikWeaponOffsetAds3rdAng[3];
    float ikWeaponOffsetReloadAng[3];
    float ikWeaponDropWallOffset[3];
    float unknown_9E4[3];
    float ikWeaponSightOffset[3];
    float ikRecoilHipForce;
    float ikRecoilHipForceDecel;
    float ikRecoilHipReturnBaseRate;
    float ikRecoilHipReturnMaxRate;
    float ikRecoilHipAngularCap;
    float ikRecoilAdsForce;
    float ikRecoilAdsForceDecel;
    float ikRecoilAdsReturnBaseRate;
    float ikRecoilAdsReturnMaxRate;
    float ikRecoilAdsAngularCap;
    float ikWristLeftClavicleRotUp[3];
    float ikWristLeftClavicleRotMid[3];
    float ikWristLeftClavicleRotDn[3];
    float ikWristLeftShoulderRotUp[3];
    float ikWristLeftShoulderRotMid[3];
    float ikWristLeftShoulderRotDn[3];
    float ikWristLeftTwistRotUp;
    float ikWristLeftTwistRotMid;
    float ikWristLeftTwistRotDn;
    float ikWristRightClavicleRotUp[3];
    float ikWristRightClavicleRotMid[3];
    float ikWristRightClavicleRotDn[3];
    float ikWristRightShoulderRotUp[3];
    float ikWristRightShoulderRotMid[3];
    float ikWristRightShoulderRotDn[3];
    float ikWristRightTwistRotUp;
    float ikWristRightTwistRotMid;
    float ikWristRightTwistRotDn;
};

struct WeaponDefDisk
{
    DiskPtr szInternalName;
    DiskPtr szDisplayName;
    DiskPtr szOverlayName;
    DiskPtr gunXModel;
    DiskPtr handXModel;
    DiskPtr szXAnims[NUM_WEAP_ANIMS];
    DiskPtr szModeName;
    int32_t playerAnimType;
    weapType_t weapType;
    weapClass_t weapClass;
    PenetrateType penetrateType;
    int32_t impactType;
    int32_t unknown_0B8;
    weapInventoryType_t inventoryType;
    weapFireType_t fireType;
    DiskPtr szPlayerAnimWeaponName;
    int32_t stance;
    DiskPtr viewFlashEffect;
    DiskPtr worldFlashEffect;
    DiskPtr pickupSound;
    DiskPtr pickupSoundPlayer;
    DiskPtr ammoPickupSound;
    DiskPtr ammoPickupSoundPlayer;
    DiskPtr projectileSound;
    DiskPtr pullbackSound;
    DiskPtr pullbackSoundPlayer;
    DiskPtr fireSound;
    DiskPtr fireSoundPlayer;
    DiskPtr fireLoopSound;
    DiskPtr fireLoopSoundPlayer;
    DiskPtr fireStopSound;
    DiskPtr fireStopSoundPlayer;
    DiskPtr fireLastSound;
    DiskPtr fireLastSoundPlayer;
    DiskPtr emptyFireSound;
    DiskPtr emptyFireSoundPlayer;
    DiskPtr meleeSwipeSound;
    DiskPtr meleeSwipeSoundPlayer;
    DiskPtr meleeHitSound;
    DiskPtr meleeMissSound;
    DiskPtr rechamberSound;
    DiskPtr rechamberSoundPlayer;
    DiskPtr reloadSound;
    DiskPtr reloadSoundPlayer;
    DiskPtr reloadEmptySound;
    DiskPtr reloadEmptySoundPlayer;
    DiskPtr reloadStartSound;
    DiskPtr reloadStartSoundPlayer;
    DiskPtr reloadEndSound;
    DiskPtr reloadEndSoundPlayer;
    DiskPtr detonateSound;
    DiskPtr detonateSoundPlayer;
    DiskPtr nightVisionWearSound;
    DiskPtr nightVisionWearSoundPlayer;
    DiskPtr nightVisionRemoveSound;
    DiskPtr nightVisionRemoveSoundPlayer;
    DiskPtr altSwitchSound;
    DiskPtr altSwitchSoundPlayer;
    DiskPtr raiseSound;
    DiskPtr raiseSoundPlayer;
    DiskPtr firstRaiseSound;
    DiskPtr firstRaiseSoundPlayer;
    DiskPtr putawaySound;
    DiskPtr putawaySoundPlayer;
    DiskPtr silencerAttachSound;
    DiskPtr silencerAttachSoundPlayer;
    DiskPtr silencerDetachSound;
    DiskPtr silencerDetachSoundPlayer;
    DiskPtr noteTrackSound[4];
    DiskPtr bounceSound;
    DiskPtr viewShellEjectEffect;
    DiskPtr worldShellEjectEffect;
    DiskPtr viewLastShotEjectEffect;
    DiskPtr worldLastShotEjectEffect;
    DiskPtr reticleCenter;
    DiskPtr reticleSide;
    int32_t iReticleCenterSize;
    int32_t iReticleSideSize;
    int32_t iReticleMinOfs;
    int32_t activeReticleType;
    float vStandMove[3];
    float vStandRot[3];
    float vDuckedOfs[3];
    float vDuckedMove[3];
    float vDuckedRot[3];
    float vProneOfs[3];
    float vProneMove[3];
    float vProneRot[3];
    float fPosMoveRate;
    float fPosProneMoveRate;
    float fStandMoveMinSpeed;
    float fDuckedMoveMinSpeed;
    float fProneMoveMinSpeed;
    float fPosRotRate;
    float fPosProneRotRate;
    float fStandRotMinSpeed;
    float fDuckedRotMinSpeed;
    float fProneRotMinSpeed;
    DiskPtr worldModel;
    DiskPtr worldClipModel;
    DiskPtr rocketModel;
    DiskPtr szBulletTagFormat;
    DiskPtr szRocketTag;
    DiskPtr knifeModel;
    DiskPtr hudIcon;
    int32_t hudIconRatio;
    DiskPtr ammoCounterIcon;
    int32_t ammoCounterIconRatio;
    int32_t ammoCounterClip;
    int32_t iStartAmmo;
    DiskPtr szAmmoName;
    int32_t iAmmoIndex;
    DiskPtr szClipName;
    int32_t iClipIndex;
    int32_t iMaxAmmo;
    int32_t iClipSize;
    int32_t shotCount;
    DiskPtr szSharedAmmoCapName;
    int32_t iSharedAmmoCapIndex;
    int32_t iSharedAmmoCap;
    int32_t damage;
    int32_t playerDamage;
    int32_t iMeleeDamage;
    int32_t iDamageType;
    int32_t iFireDelay;
    int32_t iMeleeDelay;
    int32_t meleeChargeDelay;
    int32_t iDetonateDelay;
    int32_t iFireTime;
    int32_t iFireAnimTime;
    int32_t unknown_2DC;
    int32_t iRechamberTime;
    int32_t iRechamberBoltTime;
    int32_t iHoldFireTime;
    int32_t iDetonateTime;
    int32_t iMeleeTime;
    int32_t meleeChargeTime;
    int32_t iReloadTime;
    int32_t reloadShowRocketTime;
    int32_t iReloadStartEjectTime;
    int32_t iReloadEmptyTime;
    int32_t iReloadAddTime;
    int32_t iReloadStartTime;
    int32_t iReloadStartAddTime;
    int32_t iReloadEndTime;
    int32_t iDropTime;
    int32_t iRaiseTime;
    int32_t iAltDropTime;
    int32_t iAltRaiseTime;
    int32_t quickDropTime;
    int32_t quickRaiseTime;
    int32_t iFirstRaiseTime;
    int32_t iEmptyRaiseTime;
    int32_t iEmptyDropTime;
    int32_t iCoverDropTime;
    int32_t iCoverRaiseTime;
    int32_t sprintInTime;
    int32_t sprintLoopTime;
    int32_t sprintOutTime;
    int32_t iSilencerAttachTime;
    int32_t iSilencerDetachTime;
    int32_t nightVisionWearTime;
    int32_t nightVisionWearTimeFadeOutEnd;
    int32_t nightVisionWearTimePowerUp;
    int32_t nightVisionRemoveTime;
    int32_t nightVisionRemoveTimePowerDown;
    int32_t nightVisionRemoveTimeFadeInStart;
    int32_t fuseTime;
    int32_t aiFuseTime;
    int32_t iClipRotateFireDelay;
    int32_t iClipRotateFireTime;
    int32_t iClipRotateReloadDelay;
    int32_t iClipRotateReloadTime;
    float autoAimRange;
    float aimAssistRange;
    float aimAssistRangeAds;
    float aimPadding;
    float enemyCrosshairRange;
    int32_t crosshairColorChange;
    float moveSpeedScale;
    float adsMoveSpeedScale;
    float sprintDurationScale;
    float fAdsZoomFov;
    float fAdsZoomInFrac;
    float fAdsZoomOutFrac;
    float unknown_3B8[3];
    DiskPtr overlayMaterial;
    int32_t overlayReticle;
    int32_t overlayInterface;
    float overlayWidth;
    float overlayHeight;
    float fAdsBobFactor;
    float fAdsViewBobMult;
    DiskPtr szNightVisionSet;
    int32_t nightVisionSetLerpTime;
    float fScopeZoomFov[WEAPON_SCOPE_ZOOM_COUNT];
    float fHipSpreadStandMin;
    float fHipSpreadDuckedMin;
    float fHipSpreadCoverMin;
    float hipSpreadStandMax;
    float hipSpreadDuckedMax;
    float hipSpreadCoverMax;
    float fHipSpreadDecayRate;
    float fHipSpreadFireAdd;
    float unknown_420;
    float fHipSpreadTurnAdd;
    float fHipSpreadCoverTurnAdd;
    float fHipSpreadMoveAdd;
    float fHipSpreadCoverMoveAdd;
    float fHipSpreadDuckedDecay;
    float fHipSpreadCoverDecay;
    float fHipReticleSidePos;
    int32_t iAdsTransInTime;
    int32_t iAdsTransOutTime;
    float fAdsIdleAmount;
    float fHipIdleAmount;
    float adsIdleSpeed;
    float hipIdleSpeed;
    float fIdleCrouchFactor;
    float fIdleProneFactor;
    float fGunMaxPitch;
    float fGunMaxYaw;
    float swayMaxAngle;
    float swayLerpSpeed;
    float swayPitchScale;
    float swayYawScale;
    float swayHorizScale;
    float swayVertScale;
    float swayShellShockScale;
    float adsSwayMaxAngle;
    float adsSwayLerpSpeed;
    float adsSwayPitchScale;
    float adsSwayYawScale;
    float adsSwayHorizScale;
    float adsSwayVertScale;
    float unknown_49C;
    int32_t bRifleBullet;
    int32_t armorPiercing;
    int32_t bBoltAction;
    int32_t aimDownSight;
    int32_t bRechamberWhileAds;
    float adsViewErrorMin;
    float adsViewErrorMax;
    int32_t unknown_4BC[2];
    DiskPtr unknown_4C4;
    int32_t bCookOffHold;
    int32_t bCanThrowBack;
    int32_t bCanReclaim;
    int32_t bClipOnly;
    int32_t adsFireOnly;
    int32_t bAlwaysAds;
    int32_t cancelAutoHolsterWhenEmpty;
    int32_t bUnloadOnReload;
    int32_t enhanced;
    int32_t laserSightDuringNightvision;
    DiskPtr killIcon;
    int32_t killIconRatio;
    int32_t flipKillIcon;
    DiskPtr dpadIcon;
    int32_t dpadIconRatio;
    int32_t bNoPartialReload;
    int32_t bSegmentedReload;
    int32_t iReloadAmmoAdd;
    int32_t iReloadStartAdd;
    DiskPtr szAltWeaponName;
    uint32_t altWeaponIndex;
    DiskPtr szSilencerWeaponName;
    uint32_t silencerWeaponIndex;
    DiskPtr attachModel[WEAPON_ATTACHMENT_COUNT];
    DiskPtr szAttachTag[WEAPON_ATTACHMENT_COUNT];
    int32_t iDropAmmoMin;
    int32_t iDropAmmoMax;
    int32_t blocksProne;
    int32_t silenced;
    int32_t bLaserSight;
    int32_t bNoWeaponSwap;
    int32_t iExplosionRadius;
    int32_t iExplosionRadiusMin;
    int32_t iExplosionInnerDamage;
    int32_t iExplosionOuterDamage;
    int32_t unknown_5CC[2];
    float damageConeAngle;
    int32_t iProjectileSpeed;
    int32_t iProjectileSpeedUp;
    int32_t iProjectileSpeedForward;
    int32_t iProjectileActivateDist;
    float projLifetime;
    float timeToAccelerate;
    float projectileCurvature;
    DiskPtr projectileModel;
    int32_t projExplosion;
    DiskPtr projExplosionEffect;
    int32_t projExplosionEffectForceNormalUp;
    DiskPtr projDudEffect;
    DiskPtr projExplosionSound;
    DiskPtr projDudSound;
    int32_t bProjImpactExplode;
    WeapStickinessType stickiness;
    int32_t hasDetonator;
    int32_t timedDetonation;
    int32_t rotate;
    int32_t holdButtonToThrow;
    int32_t freezeMovementWhenFiring;
    int32_t bProjTakesDamage;
    DiskPtr projActivateEffect;
    DiskPtr projBeepEffect;
    DiskPtr projBeepSound;
    float parallelBounce[WEAPON_SURFACE_COUNT];
    float perpendicularBounce[WEAPON_SURFACE_COUNT];
    DiskPtr projTrailEffect;
    float vProjectileColor[3];
    int32_t guidedMissileType;
    float maxSteeringAccel;
    int32_t projIgnitionDelay;
    DiskPtr projIgnitionEffect;
    DiskPtr projIgnitionSound;
    float fAdsAimPitch;
    float fAdsCrosshairInFrac;
    float fAdsCrosshairOutFrac;
    int32_t adsGunKickReducedKickBullets;
    float adsGunKickReducedKickPercent;
    float fAdsGunKickPitchMin;
    float fAdsGunKickPitchMax;
    float fAdsGunKickYawMin;
    float fAdsGunKickYawMax;
    float fAdsGunKickAccel;
    float fAdsGunKickSpeedMax;
    float fAdsGunKickSpeedDecay;
    float fAdsGunKickStaticDecay;
    float fAdsViewKickPitchMin;
    float fAdsViewKickPitchMax;
    float fAdsViewKickYawMin;
    float fAdsViewKickYawMax;
    float fAdsViewKickCenterSpeed;
    float fAdsViewScatterMin;
    float fAdsViewScatterMax;
    float fAdsSpread;
    float unknown_7A4[2];
    int32_t hipGunKickReducedKickBullets;
    float hipGunKickReducedKickPercent;
    float fHipGunKickPitchMin;
    float fHipGunKickPitchMax;
    float fHipGunKickYawMin;
    float fHipGunKickYawMax;
    float fHipGunKickAccel;
    float fHipGunKickSpeedMax;
    float fHipGunKickSpeedDecay;
    float fHipGunKickStaticDecay;
    float fHipViewKickPitchMin;
    float fHipViewKickPitchMax;
    float fHipViewKickYawMin;
    float fHipViewKickYawMax;
    float fHipViewKickCenterSpeed;
    float fHipViewScatterMin;
    float fHipViewScatterMax;
    float fCoverAdsViewKickPitchMin;
    float fCoverAdsViewKickPitchMax;
    float fCoverAdsViewKickYawMin;
    float fCoverAdsViewKickYawMax;
    float fCoverAdsViewKickCenterSpeed;
    float fCoverHipViewKickPitchMin;
    float fCoverHipViewKickPitchMax;
    float fCoverHipViewKickYawMin;
    float fCoverHipViewKickYawMax;
    float fCoverHipViewKickCenterSpeed;
    float fightDist;
    float maxDist;
    DiskPtr accuracyGraphName[2];
    DiskPtr accuracyGraphKnots[2];
    DiskPtr originalAccuracyGraphKnots[2];
    int32_t accuracyGraphKnotCount[2];
    int32_t originalAccuracyGraphKnotCount[2];
    int32_t iPositionReloadTransTime;
    float leftArc;
    float rightArc;
    float topArc;
    float bottomArc;
    float accuracy;
    float aiSpread;
    float playerSpread;
    float minTurnSpeed[2];
    float maxTurnSpeed[2];
    float pitchConvergenceTime;
    float yawConvergenceTime;
    float suppressTime;
    float maxRange;
    float fAnimHorRotateInc;
    float fPlayerPositionDist;
    DiskPtr szUseHintString;
    DiskPtr dropHintString;
    int32_t iUseHintStringIndex;
    int32_t dropHintStringIndex;
    float horizViewJitter;
    float vertViewJitter;
    DiskPtr szScript;
    float fOOPosAnimLength[2];
    int32_t minDamage;
    int32_t minPlayerDamage;
    float fMaxDamageRange;
    float fMinDamageRange;
    float destabilizationRateTime;
    float destabilizationCurvatureMax;
    int32_t destabilizeDistance;
    float locationDamageMultipliers[WEAPON_HITLOC_COUNT];
    DiskPtr fireRumble;
    DiskPtr meleeImpactRumble;
    float unknown_924;
    float adsDofStart;
    float adsDofEnd;
    float unknown_930;
    float hipDofStart;
    float hipDofEnd;
    int32_t unknown_93C;
    float unknown_940[2];
    int32_t bFireTypeSingleShot;
    int32_t bFireTypeFullAuto;
    int32_t bFireTypeBurst2;
    int32_t bFireTypeBurst3;
    int32_t bFireTypeBurst4;
    int32_t unknown_95C;
    float ikWeaponOffset[3];
    float ikWeaponOffsetAds[3];
    float ikWeaponOffsetAds3rd[3];
    float ikWeaponOffsetReload[3];
    float unknown_990[6];
    float ikWeaponOffsetAng[3];
    float ikWeaponOffsetAdsAng[3];
    float ikWeaponOffsetAds3rdAng[3];
    float ikWeaponOffsetReloadAng[3];
    float ikWeaponDropWallOffset[3];
    float unknown_9E4[3];
    float ikWeaponSightOffset[3];
    float ikRecoilHipForce;
    float ikRecoilHipForceDecel;
    float ikRecoilHipReturnBaseRate;
    float ikRecoilHipReturnMaxRate;
    float ikRecoilHipAngularCap;
    float ikRecoilAdsForce;
    float ikRecoilAdsForceDecel;
    float ikRecoilAdsReturnBaseRate;
    float ikRecoilAdsReturnMaxRate;
    float ikRecoilAdsAngularCap;
    float ikWristLeftClavicleRotUp[3];
    float ikWristLeftClavicleRotMid[3];
    float ikWristLeftClavicleRotDn[3];
    float ikWristLeftShoulderRotUp[3];
    float ikWristLeftShoulderRotMid[3];
    float ikWristLeftShoulderRotDn[3];
    float ikWristLeftTwistRotUp;
    float ikWristLeftTwistRotMid;
    float ikWristLeftTwistRotDn;
    float ikWristRightClavicleRotUp[3];
    float ikWristRightClavicleRotMid[3];
    float ikWristRightClavicleRotDn[3];
    float ikWristRightShoulderRotUp[3];
    float ikWristRightShoulderRotMid[3];
    float ikWristRightShoulderRotDn[3];
    float ikWristRightTwistRotUp;
    float ikWristRightTwistRotMid;
    float ikWristRightTwistRotDn;
};
static_assert(sizeof(WeaponDefDisk) == 2764);
static_assert(offsetof(WeaponDefDisk, weapType) == 0xA8);
static_assert(offsetof(WeaponDefDisk, viewFlashEffect) == 0xCC);
static_assert(offsetof(WeaponDefDisk, bounceSound) == 0x1A8);
static_assert(offsetof(WeaponDefDisk, worldModel) == 0x25C);
static_assert(offsetof(WeaponDefDisk, iAmmoIndex) == 0x290);
static_assert(offsetof(WeaponDefDisk, damage) == 0x2B4);
static_assert(offsetof(WeaponDefDisk, iRechamberTime) == 0x2E0);
static_assert(offsetof(WeaponDefDisk, iReloadEmptyTime) == 0x304);
static_assert(offsetof(WeaponDefDisk, iDropTime) == 0x318);
static_assert(offsetof(WeaponDefDisk, nightVisionWearTime) == 0x358);
static_assert(offsetof(WeaponDefDisk, autoAimRange) == 0x388);
static_assert(offsetof(WeaponDefDisk, overlayMaterial) == 0x3C4);
static_assert(offsetof(WeaponDefDisk, fHipSpreadStandMin) == 0x400);
static_assert(offsetof(WeaponDefDisk, iAdsTransInTime) == 0x440);
static_assert(offsetof(WeaponDefDisk, bRifleBullet) == 0x4A0);
static_assert(offsetof(WeaponDefDisk, bClipOnly) == 0x4D4);
static_assert(offsetof(WeaponDefDisk, killIcon) == 0x4F0);
static_assert(offsetof(WeaponDefDisk, szAltWeaponName) == 0x514);
static_assert(offsetof(WeaponDefDisk, attachModel) == 0x524);
static_assert(offsetof(WeaponDefDisk, szAttachTag) == 0x564);
static_assert(offsetof(WeaponDefDisk, iDropAmmoMin) == 0x5A4);
static_assert(offsetof(WeaponDefDisk, iProjectileSpeed) == 0x5D8);
static_assert(offsetof(WeaponDefDisk, projectileModel) == 0x5F4);
static_assert(offsetof(WeaponDefDisk, projActivateEffect) == 0x630);
static_assert(offsetof(WeaponDefDisk, projTrailEffect) == 0x72C);
static_assert(offsetof(WeaponDefDisk, adsGunKickReducedKickBullets) == 0x75C);
static_assert(offsetof(WeaponDefDisk, hipGunKickReducedKickBullets) == 0x7AC);
static_assert(offsetof(WeaponDefDisk, accuracyGraphKnots) == 0x828);
static_assert(offsetof(WeaponDefDisk, accuracyGraphKnotCount) == 0x838);
static_assert(offsetof(WeaponDefDisk, szUseHintString) == 0x890);
static_assert(offsetof(WeaponDefDisk, szScript) == 0x8A8);
static_assert(offsetof(WeaponDefDisk, minDamage) == 0x8B4);
static_assert(offsetof(WeaponDefDisk, locationDamageMultipliers) == 0x8D0);
static_assert(offsetof(WeaponDefDisk, fireRumble) == 0x91C);
static_assert(offsetof(WeaponDefDisk, bFireTypeSingleShot) == 0x948);
static_assert(offsetof(WeaponDefDisk, ikWeaponOffset) == 0x960);
static_assert(offsetof(WeaponDefDisk, ikRecoilHipForce) == 0x9FC);
static_assert(offsetof(WeaponDefDisk, ikWristLeftClavicleRotUp) == 0xA24);

// Volume over distance: pairs of a fraction of the way from distMin to distMax, and a volume.
struct SndCurve
{
    const char *filename;
    int32_t knotCount;
    float knots[8][2];
};

struct SndCurveDisk
{
    DiskPtr filename;
    int32_t knotCount;
    float knots[8][2];
};
static_assert(sizeof(SndCurveDisk) == 72);

// Miles' AILSOUNDINFO, which the DLL hands to AIL_set_sample_info. Every stock sound is IMA ADPCM.
struct MssSound
{
    int32_t format; // WAVE_FORMAT_*: 17 is WAVE_FORMAT_IMA_ADPCM
    const uint8_t *data;
    uint32_t dataLen;
    uint32_t rate;
    int32_t bits;
    int32_t channels;
    uint32_t channelMask;
    uint32_t samples;
    uint32_t blockSize;
    const uint8_t *initialData;
};

struct MssSoundDisk
{
    int32_t format;
    DiskPtr data; // not used: the data always follows the struct
    uint32_t dataLen;
    uint32_t rate;
    int32_t bits;
    int32_t channels;
    uint32_t channelMask;
    uint32_t samples;
    uint32_t blockSize;
    DiskPtr initialData; // the same
};
static_assert(sizeof(MssSoundDisk) == 40);

// The start of a streamed sound, kept in memory. No stock multiplayer zone has the data.
struct PrimedSound
{
    const char *name;
    const uint8_t *buffer;
    uint32_t size;
};

struct PrimedSoundDisk
{
    DiskPtr name;
    DiskPtr buffer;
    uint32_t size;
};
static_assert(sizeof(PrimedSoundDisk) == 12);

enum snd_alias_type_t : int32_t
{
    SAT_UNKNOWN = 0,
    SAT_LOADED = 1,
    SAT_STREAMED = 2,
    SAT_PRIMED = 3,
};

constexpr int32_t SOUND_LANGUAGE_COUNT = 15; // stock zones only fill the first five
constexpr int32_t SOUND_PACK_NONE = 99;      // not in a pack: play the file sound/<dir>/<name>

union SoundFileRef
{
    MssSound *loadSnd;      // SAT_LOADED, SAT_STREAMED
    PrimedSound *primedSnd; // SAT_PRIMED
};

// A streamed sound is played from main/bxpack<pack>.bin, by language: Miles opens
// "*main/bxpack%03d.bin*<size>*<offset>.mp3".
struct SoundFile
{
    const char *dir;
    const char *name;
    SoundFileRef u;
    bool exists; // a streamed sound that was found when the zone was built
    int32_t pack[SOUND_LANGUAGE_COUNT];
    uint32_t packOffset[SOUND_LANGUAGE_COUNT];
    uint32_t packSize[SOUND_LANGUAGE_COUNT];
    snd_alias_type_t type;
};

struct SoundFileDisk
{
    DiskPtr dir;
    DiskPtr name;
    DiskPtr u;
    bool exists;
    int32_t pack[SOUND_LANGUAGE_COUNT];
    uint32_t packOffset[SOUND_LANGUAGE_COUNT];
    uint32_t packSize[SOUND_LANGUAGE_COUNT];
    snd_alias_type_t type;
};
static_assert(sizeof(SoundFileDisk) == 200);
static_assert(offsetof(SoundFileDisk, exists) == 12);
static_assert(offsetof(SoundFileDisk, pack) == 16);
static_assert(offsetof(SoundFileDisk, packOffset) == 76);
static_assert(offsetof(SoundFileDisk, packSize) == 136);
static_assert(offsetof(SoundFileDisk, type) == 196);

// snd_alias_t::flags, as far as the DLL's use shows them.
constexpr int32_t SNDALIASFLAG_LOOPING = 1 << 0;
constexpr int32_t SNDALIASFLAG_SPATIALIZED = 1 << 2;
constexpr int32_t SNDALIASFLAG_BUS_SHIFT = 15; // the bus, called channel in CoD4
constexpr int32_t SNDALIASFLAG_BUS_MASK = 0x7F;

// CoD4's envelope and speaker map are not in it.
struct snd_alias_t
{
    const char *aliasName;
    const char *subtitle;
    const char *secondaryAliasName;
    const char *chainAliasName;
    SoundFile *soundFile;
    int32_t sequence; // written while playing: which alias of the list was played last
    float volMin;
    float volMax;
    float pitchMin;
    float pitchMax;
    float distMin;
    float distMax;
    int32_t flags;
    float slavePercentage; // -1: not a slave
    float probability;
    float lfePercentage;
    float centerPercentage;
    float reverbPercentage; // scales the wet level of the room
    int32_t startDelay;
    SndCurve *volumeFalloffCurve;
};

struct snd_alias_tDisk
{
    DiskPtr aliasName;
    DiskPtr subtitle;
    DiskPtr secondaryAliasName;
    DiskPtr chainAliasName;
    DiskPtr soundFile;
    int32_t sequence;
    float volMin;
    float volMax;
    float pitchMin;
    float pitchMax;
    float distMin;
    float distMax;
    int32_t flags;
    float slavePercentage;
    float probability;
    float lfePercentage;
    float centerPercentage;
    float reverbPercentage;
    int32_t startDelay;
    DiskPtr volumeFalloffCurve;
};
static_assert(sizeof(snd_alias_tDisk) == 80);
static_assert(offsetof(snd_alias_tDisk, flags) == 48);
static_assert(offsetof(snd_alias_tDisk, volumeFalloffCurve) == 76);

struct snd_alias_list_t
{
    const char *aliasName;
    snd_alias_t *head;
    int32_t count;
};

struct snd_alias_list_tDisk
{
    DiskPtr aliasName;
    DiskPtr head;
    int32_t count;
};
static_assert(sizeof(snd_alias_list_tDisk) == 12);

} // namespace qos

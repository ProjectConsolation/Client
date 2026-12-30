#pragma once

// Everything that the client game needs from the rest of the engine. It calls nothing else but the asset registry
// (src/database/zone) and the animations and DObjs (src/xanim), so that it can run alone (cgame_check.cpp).
// CG_SetImports refuses a table with holes. Addresses are those of the DLL functions that stand behind an import.

#include "database/zone/load_menu.h"
#include "database/zone/load_render.h"
#include "database/zone/load_weapon.h"
#include "qcommon/state_structs.h"

#include <cstddef>
#include <cstdint>

namespace qos
{

struct BulletFireParams;
struct CgDvar;
struct FxBeam;
struct FxPostLight;
struct DObj_s;
struct FxEffect;
struct FxEffectDef;
struct PhysPreset;
struct Ragdoll;
struct XAnim_s;
struct XModel;
struct centity_t;
struct clientInfo_t;
struct cpose_t;
struct refdef_t;
struct snd_alias_list_t;
struct trace_t;

struct CgFog // of the script functions setExpFog and setCullFog. 0x10E27558
{
    float start;
    float density;
    float maxFog;
    uint8_t color[4];
};

struct CgPrimaryLight
{
    float color[3];
    float dir[3]; // from the lit place to the light
    float origin[3];
    float radius;
    float cosHalfFovOuter;
    float cosHalfFovInner;
    int32_t exponent;
};

struct CgUserCmdValues // CL_SetUserCmd...: from 0x11A9FE74
{
    uint32_t weapon;
    int32_t offHandIndex;
    float sensitivity;
    float kickAngles[3];
    int32_t extraButtons;
};

struct cgameImport_t
{
    // ---- general ----

    void (*print)(int32_t channel, const char *text);
    void (*printDeveloper)(int32_t channel, const char *text);
    void (*printWarning)(int32_t channel, const char *text);
    void (*printError)(int32_t channel, const char *text);
    void (*error)(const char *text);              // Com_Error(ERR_DROP), must not return
    int32_t (*milliseconds)();
    void (*registerDvar)(CgDvar *dvar);           // writes the engine's value into it, now and after every change
    void (*setDvar)(const char *name, const char *value); // a new dvar gets the flag EXTERNAL. 0x10278F80
    bool (*getDvarColor)(const char *name, float *color); // false: there is none
    void (*addCommand)(const char *name, void (*function)()); // no function: the command goes to the server
    void (*addCommandText)(const char *text); // Cbuf_AddText
    void (*openQuickMessages)();              // UIMENU_WM_QUICKMESSAGE
    int32_t (*commandArgCount)(); // of the console command that runs
    const char *(*commandArg)(int32_t index);
    const char *(*dvarText)(const char *name); // "" for none. Good for one more call
    bool (*isDvarSet)(const char *name); // the dvar exists and is not 0
    const char *(*localize)(const char *reference);       // UI_SafeTranslateString
    // SEH_LocalizeTextMessage: a text with references and parameters. Valid until the next call.
    const char *(*localizeMessage)(const char *text, const char *messageType);
    uint32_t (*findLowercaseString)(const char *text); // the tags of the weapon files are in capitals, bones are not. 0x1023C8E0
    uint32_t (*internString)(const char *text);   // SL_GetString: a script string that stays

    // ---- the connection ----

    bool (*isLocalServer)();                      // com_sv_running
    int32_t (*connectionState)();                 // 10: in the game
    const char *(*getConfigString)(int32_t index); // "" for an empty one
    void (*getCurrentSnapshotNumber)(int32_t localClientNum, int32_t *number, int32_t *serverTime);
    bool (*getSnapshot)(int32_t localClientNum, int32_t number, snapshot_t *snap); // CL_GetSnapshot, 0x10302B50
    // CL_CGameNeedsServerCommand: updates the configstrings and tokenizes the command. False: nothing to do.
    // endServerCommand drops the tokens again.
    bool (*beginServerCommand)(int32_t localClientNum, int32_t number);
    void (*endServerCommand)();
    int32_t (*commandArgc)();
    const char *(*commandArgv)(int32_t index);
    void (*addReliableCommand)(int32_t localClientNum, const char *text);
    int32_t (*getCurrentCmdNumber)(int32_t localClientNum);
    bool (*getUserCmd)(int32_t localClientNum, int32_t number, usercmd_t *cmd); // false: too old
    void (*setUserCmdValues)(const CgUserCmdValues &values);
    void (*setPredictedData)(const float *origin, const float *velocity, int32_t bobCycle, int32_t movementDir);
    void (*setMapCenter)(const float *center);    // 0x11255D94, for the coordinates of the network
    void (*sessionSlotsChanged)(int32_t publicSlots, int32_t privateSlots); // the end of 0x1028BD50
    void (*setPlayerNetInfo)(int32_t clientNum, const char *address, const char *key); // 0x1028AC80, 0x1028BFC0
    void (*setServerNonce)(const char *text);     // 0x103F2290
    void (*updatePlayerSkill)(int32_t clientNum, int32_t rank, int32_t score); // 0x1028B410
    void (*setStat)(int32_t localClientNum, int32_t index, int32_t value); // LiveStorage_SetStat
    bool (*uploadStats)(int32_t localClientNum);
    void (*awardAchievement)(int32_t localClientNum, const char *name); // 0x1024AEC0
    void (*setPlayerType)(int32_t localClientNum, int32_t playerType);  // server command N
    int32_t (*getPlayerType)();                                         // the one the next commands ask for
    Material *(*getRankIcon)(int32_t rank, int32_t prestige);           // CL_GetRankIcon

    // ---- input ----

    int32_t (*keyCatchers)();
    void (*setKeyCatchers)(int32_t catchers);
    bool (*isHudBehindMenu)();                                   // a menu has the keys, not that of the quick messages
    void (*updateInput)(int32_t localClientNum);                 // 0x102FFD30
    void (*setStance)(int32_t localClientNum, int32_t stance);   // 0 stand, 1 crouch, 2 prone
    void (*resetAds)();                                          // byte_11A7AB8B
    void (*resetStance)();                                       // dword_11A9FE60, not with a stance key held
    void (*setShockLookSpeed)(float maxPitchSpeed, float maxYawSpeed); // 0: no limit
    // The keys of a command as the player reads them, "" when none is bound. GetKeyBindingLocalizedString
    // The names of the keys of a command, for a text of 256 letters. The number of keys. UI_GetKeyBindingLocalizedString
    int32_t (*getKeyBindingText)(int32_t localClientNum, const char *command, char *text, bool colored);
    const char *(*replaceConversion)(const char *source, const char *value); // UI_ReplaceConversionString
    bool (*getKeyBinding)(int32_t localClientNum, const char *command, char *text, int32_t size);

    // ---- menus and messages ----

    void (*consolePrint)(int32_t localClientNum, int32_t channel, const char *text, int32_t duration, int32_t width,
        int32_t flags);                                          // CL_ConsolePrint
    void (*gameMessage)(int32_t localClientNum, const char *text, int32_t typewriter); // 0x102BCB90, 1: 0x102BCB70
    void (*boldGameMessage)(int32_t localClientNum, const char *text);             // 0x102BCB50
    void (*openScoreboard)(int32_t localClientNum);
    bool (*isLiveSignedIn)(int32_t localClientNum);
    void (*showGamerCard)(int32_t localClientNum, int32_t clientNum);
    void (*toggleMutePlayer)(int32_t clientNum);
    bool (*isPlayerMuted)(int32_t clientNum);
    bool (*isPlayerTalking)(int32_t clientNum);              // UI_SetActiveMenu with its number
    void (*killMessage)(int32_t localClientNum, const char *attacker, char attackerColor, const char *target,
        char targetColor, Material *icon, float iconWidth, float iconHeight, bool horzFlipIcon); // 0x10421CC0
    void (*showHudMenu)(const char *name);                       // Menus_ShowByName in the hud's context
    void (*drawHudMenus)(int32_t localClientNum);                // Menu_PaintAll of the hud's context
    void (*loadHudMenus)(int32_t localClientNum);                // UI_LoadIngameMenus and UI_LoadHudMenus
    bool (*getHudMenuRect)(const char *name, float *x, float *y, float *w, float *h);
    float (*getHudMenuBlur)();
    float (*getMenuBlur)();
    void (*retryScriptMenu)(int32_t localClientNum);             // CG_RetryScriptMenu
    bool (*loadScriptMenu)(const char *name);                    // UI_LoadScriptMenu
    void (*openScriptMenu)(int32_t localClientNum);              // CG_OpenScriptMenu, reads the arguments itself
    void (*closeScriptMenu)(int32_t localClientNum);
    void (*closeInGameMenu)(int32_t localClientNum);
    void (*closeMenusForRestart)(int32_t localClientNum);
    bool (*isAnyMenuOpen)();                                     // UiContext::openMenuCount
    bool (*isScoreboardMenuOpen)();                              // dword_113D12E8 == 7
    void (*closeScoreboard)(int32_t localClientNum);
    void (*showWeaponCarousel)(bool show);                       // UIMENU_WEAPONCAROUSEL, or no menu
    // UI_GetMapDisplayNameFromPartialLoadNameMatch: null when the text does not begin with the name of a map.
    const char *(*mapDisplayNameAtStart)(const char *text, int32_t *matchedLength);

    // ---- sound (src/sound) ----

    void (*drawSayLine)(int32_t x, int32_t y); // Con_DrawSay. 0x10315F40
    void (*hideHudMenu)(const char *name);     // Menus_HideByName in cgContext
    int32_t (*playSound)(int32_t entnum, const float *origin, const snd_alias_list_t *list); // returns its playback id
    bool (*getSoundLength)(int32_t playbackId, int32_t *msec); // SND_GetKnownLength. 0x103FAA30
    void (*playSoundByName)(int32_t entnum, const float *origin, const char *name);
    void (*playSoundAsMasterByName)(int32_t entnum, const float *origin, const char *name);
    void (*playBlendedSoundByName)(int32_t entnum, const float *origin, const char *name0, const char *name1,
        float lerp);
    void (*fadeInSoundByName)(int32_t entnum, const float *origin, int32_t msec, const char *name);
    void (*playLocalSoundByName)(const char *name, int32_t timeshift);
    void (*playBlendedLocalSound)(const char *name0, const char *name1, float lerp);
    void (*stopSoundByName)(int32_t entnum, const char *name);
    void (*stopSoundBus)(int32_t entnum, const char *bus);
    void (*stopSounds)(int32_t which);                           // snd_stopsounds_arg_t
    void (*setListener)(int32_t localClientNum, int32_t clientNum, const float *origin, const float (*axis)[3]);
    void (*resetSoundFade)();                                    // the volume is 1 again. 0x106F5E18
    void (*fadeAllSounds)(float volume, int32_t msec);
    void (*playMusic)(int32_t localClientNum, const char *name, int32_t track, int32_t fadeMsec);
    void (*stopMusic)(int32_t track, int32_t fadeMsec);
    void (*setReverb)(int32_t priority, const char *roomType, float dryLevel, float wetLevel, int32_t fadeMsec);
    void (*deactivateReverb)(int32_t priority, int32_t fadeMsec);
    void (*setBusVolumes)(int32_t priority, const float *volumes, int32_t fadeMsec);
    void (*setBusVolumesFromShock)(int32_t priority, int32_t shock, int32_t fadeMsec); // cg_shellshockParms[shock]
    void (*deactivateBusVolumes)(int32_t priority, int32_t fadeMsec);

    // ---- effects (src/EffectsCore) ----

    const FxEffectDef *(*registerEffect)(const char *name);
    void (*initEffects)(int32_t localClientNum);                 // FX_InitSystem
    void (*setEffectsTime)(int32_t time);                        // FX_SetNextUpdateTime
    void (*setEffectsCamera)(const refdef_t *refdef);            // FX_SetNextUpdateCamera
    // Starts the update of the effects that are not bolted: FX_UpdateNonDependent, the job of 0x1045AA50.
    void (*updateEffects)(int32_t localClientNum);
    // When all objects are placed, before renderScene: FX_UpdateRemaining, FX_EndUpdate, the marks of the world,
    // FX_SortEffects and FX_AddNonSpriteDrawSurfs. The job of 0x1045AA00.
    void (*finishEffects)(int32_t localClientNum);
    void (*rewindEffects)(int32_t time);                         // FX_RewindTo
    void (*playOrientedEffect)(const FxEffectDef *def, int32_t startTime, const float *origin, const float (*axis)[3]);
    void (*playBoltedEffect)(const FxEffectDef *def, int32_t startTime, int32_t entnum, int32_t boneIndex);
    FxEffect *(*spawnOrientedEffect)(const FxEffectDef *def, int32_t startTime, const float *origin,
        const float (*axis)[3]);
    void (*retriggerEffect)(FxEffect *effect, int32_t startTime);
    void (*setEffectTint)(FxEffect *effect, uint32_t color);
    void (*stopEffect)(FxEffect *effect);                        // also drops the reference
    void (*throughWithEffect)(FxEffect *effect);
    void (*killEffectDef)(const FxEffectDef *def);
    void (*beginMarksUpdate)(DObj_s *obj);                       // FX_MarkEntBeginDobjUpdate, obj can be null
    void (*endMarksUpdate)(int32_t entnum, DObj_s *obj);
    void (*detachMarks)(int32_t entnum);
    void (*addBeam)(const FxBeam &beam);                         // FX_Beam_Add, 0x1024FF00
    void (*addPostLight)(const FxPostLight &postLight);          // FX_PostLight_Add, 0x1024F630

    // ---- physics (src/physics) and dynamic entities ----

    intptr_t (*createPhysicsObject)(int32_t entnum, const float *origin, const float *angles, const float *velocity,
        const PhysPreset *preset);                               // 0: no room
    // False: it has come to rest and can be destroyed.
    bool (*getPhysicsObjectPose)(intptr_t body, float *origin, float (*axis)[3]);
    void (*destroyPhysicsObject)(intptr_t body);
    Ragdoll *(*createRagdoll)(int32_t localClientNum, int32_t entnum, bool settled, bool forKillcam,
        const float *velocity);                                  // 0x101D3B90
    void (*releaseRagdoll)(Ragdoll *ragdoll);
    void (*getRagdollOrigin)(const Ragdoll *ragdoll, float *origin); // leaves origin alone before it runs
    void (*physicsExplosion)(int32_t localClientNum, bool isCylinder, const float *origin, float innerRadius,
        float outerRadius, const float *impulse, float scale, int32_t innerDamage, int32_t outerDamage,
        bool isServerEvent);                                     // 0x101CF9B0 and DynEntCl_ExplosionEvent
    void (*physicsCommand)(int32_t localClientNum);              // server command S, 0x104569C0
    void (*launchPhysics)(int32_t localClientNum, int32_t entnum, int32_t part, const float *position,
        const float *force);                                     // server command j, 0x102EA290
    void (*initDynamicEntities)(int32_t localClientNum);
    void (*resetDynamicEntities)(int32_t localClientNum);
    void (*processDynamicEntities)(int32_t localClientNum);      // DynEntCl_ProcessEntities: runs the physics to cg.time
    void (*dynEntMeleeEvent)(int32_t localClientNum, int32_t entnum);
    void (*bulletHitDynEntities)(int32_t localClientNum, int32_t sourceEntity, const float *start, const float *end,
        int32_t damage);                                         // DynEntCl_BulletHitEvent, 0x102EB2B0
    void (*destructibleHit)(int32_t entnum, const float *position, const float *direction, int32_t damage);
    void (*freeDestructible)(void *destructible);
    void (*freeIKEntity)(int32_t entnum);

    // ---- collision ----

    void (*loadCollision)(const char *name);                     // CM_LoadMap, and CM_LinkWorld without a server
    const char *(*getSurfaceTypeName)(int32_t surfType);         // "default", "bark", ...

    void (*trace)(trace_t *results, const float *start, const float *mins, const float *maxs, const float *end,
        int32_t passEntityNum, uint32_t contentMask);            // CG_TraceCapsule, 0x10425A60
    // A line against the shapes of models, for bullets. The same function with its last two arguments set.
    void (*traceBullet)(trace_t *results, const float *start, const float *end, int32_t passEntityNum,
        uint32_t contentMask);
    bool (*traceMousetrap)(trace_t *results, const float *start, const float *end, uint32_t contentMask);
    bool (*getAimAssistTargetPos)(int32_t localClientNum, float *pos);
    void (*addDebugLine)(const float *start, const float *end, const float *color, bool depthTest, int32_t duration);
    float (*getVisibility)(const float *start, const float *end); // through smoke: 1 clear
    bool (*getEntityPose)(int32_t entnum, float *origin, float *angles); // of bgs_t, 0x27304
    void (*getBrushModelBounds)(int32_t index, float *mins, float *maxs);

    // ---- the picture ----

    void (*beginFrame)();                                        // R_ClearScene, 0x103C39F0; FX_BeginUpdate; the sprites and
                                                                 // points of local entities of the last frame go
    void (*loadWorld)(const char *name);                         // R_LoadWorld
    void (*clearScene)(int32_t localClientNum);                  // 0x103A4170
    void (*renderScene)(const refdef_t *refdef);                 // 0x103C8320
    XModel *(*registerModel)(const char *name);
    void (*clearSkeletons)();                                    // a new time stamp for the bones, and their memory
    bool (*createSkel)(DObj_s *obj); // bones of this frame, none calculated yet; false when there is no memory (0x103029E0)
    void (*linkEntityToScene)(int32_t localClientNum, int32_t entnum, const float *origin, float radius);
    void (*removeEntityFromScene)(int32_t localClientNum, int32_t entnum);
    void (*addDObjToScene)(DObj_s *obj, const cpose_t *pose, int32_t entnum, uint32_t renderFlags,
        const float *lightingOrigin, float materialTime);        // R_AddDObjToScene, 0x103C7620
    void (*addBrushModelToScene)(int32_t entnum, int32_t model, const float *origin, const float *angles);
    void (*setBrushModelBounds)(int32_t localClientNum, int32_t entnum, int32_t model, const float *mins,
        const float *maxs, bool force);                          // 0x103C4750
    void (*addSprite)(Material *material, const float *origin, float radius, float minScreenRadius, uint8_t alpha,
        bool fixedScreenSize);                                   // the list at 0x115D6490
    void (*addColoredSprite)(Material *material, const float *origin, float radius, const uint8_t *rgba,
        bool fixedScreenSize);                                   // the same list
    void (*initLights)();
    void (*setPrimaryLight)(int32_t index, const CgPrimaryLight &light);
    void (*attachLight)(int32_t index, int32_t entnum, int32_t boneIndex); // entnum -1: free
    void (*setFog)(bool on, const CgFog *fog, int32_t transitionMsec, int32_t time);

    // The 2D parts take the virtual 640x480 screen with the alignments of docs/MENUS.md.
    void (*beginDraw2D)();                                       // R_AddCmdProjectionSet2D
    void (*drawPic)(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, const float *color,
        Material *material);
    void (*drawPicFlipST)(float x, float y, float w, float h, float s0, float t0, float s1, float t1, int32_t horzAlign,
        int32_t vertAlign, const float *color, Material *material); // the picture lies on its side
    // UI_DrawText: a text of scale 1 is 48 virtual pixels high, whatever the font.
    void (*drawText)(const char *text, int32_t maxChars, Font_s *font, float x, float y, int32_t horzAlign,
        int32_t vertAlign, float scale, const float *color, int32_t style);
    // These two take real pixels.
    void (*drawStretchPic)(float x, float y, float w, float h, const float *color, Material *material);
    void (*drawStretchPicST)(float x, float y, float w, float h, float s0, float t0, float s1, float t1,
        const float *color, Material *material);
    void (*drawScreenText)(const char *text, int32_t maxChars, Font_s *font, float x, float y, float xScale,
        float yScale, const float *color, int32_t style);
    void (*applyRect)(float *x, float *y, float *w, float *h, int32_t horzAlign, int32_t vertAlign);
    void (*applyAlign)(float *x, float *y, int32_t horzAlign, int32_t vertAlign); // virtual to real
    void (*getVirtualScale)(float *x, float *y);
    void (*getDisplay)(int32_t *width, int32_t *height, float *aspect);
    void (*drawRotatedPic)(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float angle,
        const float *color, Material *material);
    void (*drawPicRotateST)(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float centerS,
        float centerT, float radiusST, float scaleS, float scaleT, float angle, const float *color,
        Material *material); // a turned part of the picture: 0x10302640
    void (*drawRect)(float x, float y, float w, float h, int32_t horzAlign, int32_t vertAlign, float size,
        const float *color); // UI_DrawRect: a frame
    float (*getViewableWidth)(); // of the virtual screen, without the unsafe area
    Font_s *(*getMenuFont)(int32_t fontEnum, float scale); // UI_GetFontHandle
    void (*drawQuadPic)(const float (*verts)[2], const float *color, Material *material); // 4 corners in real pixels
    void (*showScopeMovie)(bool on);                             // 0x1040E7B0
    Font_s *(*getHudFont)(int32_t font, float scale);            // 0 default, 1 big, 2 small: 0x102BBE40; by real size
    void (*getTextColor)(char color, float *rgba);               // R_GetColorFromIndex
    int32_t (*textWidth)(const char *text, int32_t maxChars, Font_s *font);
    void (*saveScreen)();
    void (*drawShockFlashed)(float whiteFrac, float shotFrac);
    void (*drawShockBlurred)(int32_t fadeMsec);

    // ---- the common part of client and server (src/bgame) ----

    void (*Pmove)(pmove_t *pm, bool replay); // replay: not the first command of this frame
    void (*updateViewAngles)(playerState_t *ps, float msec, const usercmd_t *cmd); // PM_UpdateViewAngles, 0x101DFE80
    void (*playerStateToEntityState)(playerState_t *ps, entityState_t *s, bool snap, bool handler);
    void (*evaluateTrajectory)(const trajectory_t *tr, int32_t atTime, float *result);
    int32_t (*getWeaponIndexForName)(const char *name);          // 0 for none
    int32_t (*getNumWeapons)();                                  // with weapon 0
    int32_t (*getFirstAvailableOffhand)(const playerState_t *ps); // 0 for none
    int32_t (*getNumAmmoClips)();                                // kinds of clips of all loaded weapons
    const WeaponDef *(*getWeaponDef)(int32_t weapon);            // of weapon 0 ("none") too
    void (*setupWeapons)(const char *names);                     // CG_SetupWeaponDef: the names in CS_ITEMS
    bool (*playerTouchesItem)(const playerState_t *ps, const entityState_t *item, int32_t time);
    bool (*canItemBeGrabbed)(const entityState_t *item, const playerState_t *ps, bool touch);
    void (*getPlayerTypeViewKick)(int32_t playerType, float *scale, float *max); // leaves them without a type
    float (*getPlayerTypeBreathHoldTime)(int32_t playerType);    // seconds, player_breath_hold_time without a type
    bool (*takePlayerWeapon)(playerState_t *ps, int32_t weaponIndex, bool takeAwayAmmo); // BG_TakePlayerWeapon
    void (*weaponFireRecoil)(const playerState_t *ps, float *gunSpeed, float *kickVelocity); // BG_WeaponFireRecoil
    int32_t (*getTotalAmmoReserve)(const playerState_t *ps, int32_t weapon); // 0x1021B370
    bool (*areWeaponsFull)(const playerState_t *ps, int32_t weapon); // he has all he can carry of this kind
    int32_t (*getSprintLeft)(const playerState_t *ps, int32_t time); // ms, 0x101DD070
    float (*getSprintTime)(const playerState_t *ps);             // seconds, of the player type
    bool (*isCrouchingAnim)(int32_t animIndex);
    bool (*isWalkingAnim)(int32_t animIndex);
    // BG_SetBulletEndpos and BG_AdvanceTrace of bg_bullet.h
    void (*setBulletEndpos)(BulletFireParams *bp, int32_t seed, float spread, const float *forward, const float *right,
        const float *up, float range);
    bool (*advanceTrace)(BulletFireParams *bp, const trace_t &trace, const float *hitPos, float distance);
    void (*getSpreadForWeapon)(const playerState_t *ps, const WeaponDef *weapDef, float *minSpread, float *maxSpread);
    bool (*usesSniperScope)(const playerState_t *ps);            // 0x1021A310
    bool (*coverUsesSniperScope)(const playerState_t *ps);       // 0x101FE090
    bool (*isCoverAimingWithScope)(const playerState_t *ps);     // 0x1021A310, for the vision set of a scope
    float (*coverDashFov)(const playerState_t *ps, float fov);   // 0x101FEEB0
    float (*coverMoveAimFade)(const playerState_t *ps);          // 0x10200EE0
    bool (*coverShowsReticle)(const playerState_t *ps);          // 0x10202520
    bool (*coverCanFire)(const playerState_t *ps);               // 0x101FE020
    float (*getTowardCoverYaw)(const playerState_t *ps);         // 0x10200810
    bool (*looksAwayFromCover)(const playerState_t *ps);         // 0x10201700
    bool (*isYawInCoverAimRange)(const playerState_t *ps, float yaw); // 0x10201840
    // The same with other limits than those of the player state. 0x10200410 and 0x10200350
    bool (*isViewInCoverCornerRange)(const playerState_t *ps, float nextSurfaceDelta, float cornerAngle,
        float wallAngle);
    float (*getAngleAroundCover)(const playerState_t *ps, float yaw); // 0x102024E0
    void (*getViewAngles)(float *angles);                        // cl_viewangles, 0x11A9FEC0
    void (*setViewAngles)(const float *angles);
    void (*getCoverCameraPos)(const playerState_t *ps, const float *forward, const float *right, const float *up,
        float *cameraPos, float *basePos); // 0x10202560
    void (*setCoverView)(bool normalView);                       // 0x1105C72C
    void (*addLeanToPosition)(float *position, float viewYaw, float leanFrac, float viewRoll, float leanDist);
    void (*createPlayerAnims)();                                 // loads the script and tree into cg.bgs, 0x102196D0
    XAnim_s *(*createTurretAnims)();                             // 0x102B8360
    XAnim_s *(*getHelicopterAnims)();                            // 0x102B8310
    void *(*allocAnimTree)(size_t size);
    void (*freeAnimTree)(void *memory, size_t size);
    void (*updatePlayerDObj)(int32_t localClientNum, DObj_s *obj, const entityState_t *s, clientInfo_t *ci,
        bool attachIgnoreCollision);                             // BG_UpdatePlayerDObj, 0x10215CA0
    void (*playerAnimation)(int32_t localClientNum, const entityState_t *s, clientInfo_t *ci); // 0x102170F0
    void (*coverPlayerAnim)(int32_t localClientNum, const centity_t *cent, clientInfo_t *ci, int32_t msec);
    void (*coverCleanup)(int32_t clientNum, DObj_s *obj);        // Cover_Cleanup, 0x10207C80
    bool (*playerDoControllersSetup)(const entityState_t *s, clientInfo_t *ci, int32_t msec); // 0x10214A90
    void (*doControllers)(const cpose_t *pose, DObj_s *obj, uint32_t *partBits); // 0x1044CAA0
    int32_t (*getPlayerModelPart)(const XModel *model);          // 0 body, 1 head, 2 weapon: the table 0x105762EC
    void (*updateBobSway)(clientInfo_t *ci, const entityState_t *s, int32_t time, bool sprinting); // 0x10213660
    // The bob of the legs and the speed over the ground. Bytes from 0 to 255; from -1: go on from the last one.
    void (*setClientBob)(clientInfo_t *ci, int32_t from, int32_t to, float fraction, float speed); // ci + 0x950
    void (*freeClientScriptData)(clientInfo_t *ci);              // the cover animation of a player who left
    void (*updateIK)(int32_t time, int32_t clientNum);           // 0x1033A800
    void (*setIKTeleportTime)(int32_t clientNum);
    void (*registerIKWeaponFire)(int32_t entnum);                // 0x1033A750
    void (*byteToDir)(uint8_t dir, float *out);                  // 0x1026B2F0

    // ---- aim assist, compass ----

    void (*initAimAssist)(int32_t localClientNum);
    void (*clearAimTargets)(int32_t localClientNum);
    void (*addAimTarget)(int32_t localClientNum, const centity_t *cent); // 0x10279CA0
    void (*updateAimTargets)(int32_t localClientNum, float tanHalfFovX, float tanHalfFovY); // 0x1027C790, all are in
};
static_assert(sizeof(cgameImport_t) % sizeof(void *) == 0);

extern cgameImport_t cgi;
// Copies the table. Stops with an error when a function is missing: an import has no silent default.
void CG_SetImports(const cgameImport_t &imports);

} // namespace qos

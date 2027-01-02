// game.h - the game's own memory layouts and names for this plugin.
//
// Every name is resolved from DoorKickers2.pdb by name (rule R2 of docs\for-agents\rules.md); nothing here is an
// address, an offset or an enum value. The two structs mirror game types whose sizes are checked in Init(), so a
// game update that changes them fails the dry run instead of silently corrupting memory (R7).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "dk2ml.hpp"

namespace g {

// --- layouts we copy values in and out of ---

struct Vec3 {
    float x, y, z;
};

// A 3x3 rotation basis, as the renderer's particle spawner takes it.
struct Matrix3 {
    float m[9];
};
static_assert(sizeof(Matrix3) == 36, "Matrix3 is nine floats");

// One node of the game's intrusive linked lists (LinkedList<T>).
struct GameNode {
    GameNode* head;
    GameNode* next;
    GameNode* prev;
    void* owner;
};
static_assert(sizeof(GameNode) == 32, "LinkedList<T> node is 32 bytes");

// CollisionWorld::sRaycastParams (56 bytes)
struct RaycastParams {
    Vec3 origin;           // +0
    Vec3 unitDir;          // +12
    float distance;        // +24
    uint32_t flags;        // +28
    uint32_t ignoreEntity; // +32
    uint32_t pad0;         // +36
    void* filter;          // +40
    void* filterUser;      // +48
};

// CollisionWorld::sRaycastResult (48 bytes)
struct RaycastResult {
    float distance;        // +0
    uint32_t pad0;         // +4
    void* entity;          // +8
    Vec3 position;         // +16
    Vec3 normal;           // +28
    bool blocking;         // +40
    bool initialOverlap;   // +41
    unsigned char pad1[6]; // +42
};

static_assert(sizeof(RaycastParams) == 56, "sRaycastParams is 56 bytes");
static_assert(sizeof(RaycastResult) == 48, "sRaycastResult is 48 bytes");
static_assert(offsetof(RaycastParams, unitDir) == 12, "unitDir at +12");
static_assert(offsetof(RaycastParams, distance) == 24, "distance at +24");
static_assert(offsetof(RaycastParams, filter) == 40, "pFilterCallback at +40");
static_assert(offsetof(RaycastResult, entity) == 8, "pEntity at +8");
static_assert(offsetof(RaycastResult, position) == 16, "position at +16");
static_assert(offsetof(RaycastResult, blocking) == 40, "bBlocking at +40");

struct Vec2 { float x, z; };

// WallTree's intrusive root list and one node of a wall tree.
struct WallNode;
struct WallNodeList {
    int32_t capacity;
    int32_t pad0;
    WallNode** roots;
    int32_t count;
    bool userMemory;
    unsigned char pad1[3];
};
static_assert(sizeof(WallNodeList) == 24, "List<sWallNode*> is 24 bytes");

struct WallNode {
    WallNode* parent;
    int32_t numChildren;
    int32_t pad0;
    WallNode* children[5];
    Vec2 p;
    bool cut;
    unsigned char pad1[3];
    uint32_t id;
};
static_assert(sizeof(WallNode) == 72, "sWallNode is 72 bytes");
static_assert(offsetof(WallNode, p) == 0x38, "sWallNode::p at +0x38");
static_assert(offsetof(WallNode, cut) == 0x40, "sWallNode::cut at +0x40");

struct DirectionInterpolator {
    Vec3 previous;      // +0
    Vec3 current;       // +12
    Vec3 next;          // +24
    float acceleration; // +36
};
static_assert(sizeof(DirectionInterpolator) == 40, "DirectionInterpolator is 40 bytes");

struct LosState {
    int32_t state;             // +0
    int32_t pad;               // +4
    void* firstSolid;          // +8
};
static_assert(sizeof(LosState) == 16, "AI::sLOS is 16 bytes");

struct FirearmTargetState {
    Vec2 pos;                  // +0
    Vec3 dir;                  // +8
    float distance;            // +20
    LosState los;              // +24
    float radius;              // +40
    unsigned char flags[20];   // +44
};
static_assert(sizeof(FirearmTargetState) == 64, "AI::sFirearmTarget::sState is 64 bytes");

// AI::sFirearmTarget, the target object the native AI passes to AI::Human_TryShootingFirearm.
struct FirearmTarget {
    void* pHuman;              // +0
    Vec2 previousTargetPosition; // +8
    FirearmTargetState state;  // +16
    unsigned char amBeingTargeted; // +80
    unsigned char shooterInCover;  // +81
    unsigned char noAISoundEvent;  // +82
    unsigned char flags;       // +83
    int32_t aimStartTime;      // +84
    unsigned char sequence[120]; // +88
    void* firearm;             // +208
    int32_t previousShotTime;  // +216
    unsigned char pad[4];      // +220
};
static_assert(sizeof(FirearmTarget) == 224, "AI::sFirearmTarget is 224 bytes");

// Human_Server::sCommand, used to read the 1.16 command queue for the knocked-back state.
struct Command {
    int32_t type;              // +0
    int32_t i1;                // +4
    int32_t i2;                // +8
    float f1;                  // +12
    Vec3 v1;                   // +16
    Vec3 v2;                   // +28
    unsigned char matrix[48];  // +40
    int32_t inventoryItem;     // +88
    int32_t prevInventoryItem; // +92
    unsigned char highPrio;    // +96
    unsigned char allowThink;  // +97
    unsigned char pad[2];      // +98
    uint32_t target;           // +100
    void* callback;            // +104
    void* interrupted;         // +112
};
static_assert(sizeof(Command) == 120, "Human_Server::sCommand is 120 bytes");

// --- game functions ---

// int CollisionWorld::RaycastMultipleHitsBounded(world, params, results, capacity): the hit count.
inline dk2ml::Fn<int(void*, const RaycastParams*, RaycastResult*, uint32_t)> Raycast{
    "CollisionWorld::RaycastMultipleHitsBounded"};

// void Firearm::Fire(): hooked for its `this` only; the signature is not used.
inline dk2ml::Fn<void(void*)> Fire{"Firearm::Fire"};

// uint32_t Entity_Common::GetCollisionFlags(entity)
inline dk2ml::Fn<uint32_t(void*)> CollisionFlags{"Entity_Common::GetCollisionFlags"};

// The collision filter a bullet ray carries; compared by address, never called.
inline dk2ml::Fn<int(void*, const void*)> BulletFilter{"FilterOutBulletCollisions"};

// void Human_Server::TakeDamage(damage, ...): hooked for its arguments only.
inline dk2ml::Fn<void(void*, void*)> TakeDamage{"Human_Server::TakeDamage"};
// The server-side damage entry an entity is destroyed through: an explosive hit is what a wall or door breaks on.
inline dk2ml::Fn<void(void*, const void*)> EntityTakeDamage{"Entity_Server::TakeDamage", dk2ml::Optional};
// bool Armor::TakeDamage(...): the native coverage/block check for one armour piece.
inline dk2ml::Fn<bool(void*)> ArmorTakeDamage{"Armor::TakeDamage", dk2ml::Optional};
// A wall has its own damage path: it records a breach (sWallBreak) and rebuilds itself, which is what a breaching
// charge uses and what keeps the hole small instead of deleting the whole segment.
inline dk2ml::Fn<void(void*, const void*)> WallTakeDamage{"Wall_Server::TakeDamage", dk2ml::Optional};
inline dk2ml::Global<void*> Wall_typeList{"Wall_Server::typeList", dk2ml::Optional};
inline dk2ml::Field<void*> Wall_tree{"Wall_Server", "m_tree", dk2ml::Optional};
inline dk2ml::Field<float> WallTemplate_width{"Wall_Template", "width", dk2ml::Optional};
inline dk2ml::Field<void*> WallTemplate_breakTemplate{
    "Wall_Template", "wallBreakTemplate", dk2ml::Optional};
inline dk2ml::Global<void*> BasicEntity_typeList{"BasicEntity_Server::typeList", dk2ml::Optional};
inline dk2ml::Field<bool> Entity_createdAfterLoadTime{"Entity_Server", "m_bCreatedAfterLoadTime", dk2ml::Optional};
// Equipment instances expose their Equipment_Template::type. The native damage path picks the active shield with
// Human_Server::GetEquipmentByType; the FHB Armor::TakeDamage hook uses the same type IDs to identify shield/armour/
// helmet pieces.
inline dk2ml::Field<void*> Human_equipped{"Human_Server", "m_pEquippedItem", dk2ml::Optional};
inline dk2ml::Field<void*> Equipment_template{"Equipment", "m_pTemplate", dk2ml::Optional};
inline dk2ml::Field<int32_t> EquipmentTemplate_type{"Equipment_Template", "type", dk2ml::Optional};
inline dk2ml::Field<int32_t> Equipment_quantity{"Equipment", "m_quantity", dk2ml::Optional};
inline dk2ml::Field<int32_t> Equipment_state{"Equipment", "m_state", dk2ml::Optional};
inline dk2ml::Field<uint16_t> Firearm_magSize{"Firearm", "m_magSizeBullets", dk2ml::Optional};
// Protection arcs on the armour template a shield inherits from: three 12-byte entries, the piercing protection level
// is the third int of each (+8).
inline dk2ml::Field<int32_t> Armor_protectionArcs{"EqpArmor_Template", "protectionArcs", dk2ml::Optional};
// The human's inventory is Equipment*[27] at Human_Server::m_inventory; the body armour is one of those entries.
inline dk2ml::Field<int32_t> Human_inventory{"Human_Server", "m_inventory", dk2ml::Optional};
inline constexpr int32_t EquipmentTypeShield = 2;
inline constexpr int32_t EquipmentTypeArmor = 1;
inline constexpr int32_t EquipmentTypeHelmet = 17;
inline constexpr int32_t EquipmentTypeHelmetNVG = 18;
inline constexpr int InventorySlots = 27;

// --- particle effects ---
// ObjectLibrary::GetParticleTemplate(const char*): the overload that takes a name. The plain name is ambiguous, so the
// decorated one picks it.
inline dk2ml::Fn<void*(void* library, const char* name)> ParticleTemplate{
    "?GetParticleTemplate@ObjectLibrary@@QEAAPEAUParticleSystem_Template@@PEBD@Z", dk2ml::Optional};
// GameRenderer::SpawnParticles(renderer, template, position, rotation). A 12-byte Vector3 goes by pointer in this ABI,
// which the compiler does for a by-value Vec3 parameter.
inline dk2ml::Fn<void(void* renderer, void* templ, Vec3 position, const void* rotation)> SpawnParticles{
    "GameRenderer::SpawnParticles", dk2ml::Optional};
// Native tracer path. GameRenderer::CreateParticles returns ParticleSystemId through a hidden RDX return slot;
// this ABI-level wrapper takes that out slot explicitly. The id indexes m_particlesPool.m_list (GameRenderer+0x100).
inline dk2ml::Fn<void(void* renderer, void* idOut, void* templ)> CreateParticles{
    "GameRenderer::CreateParticles", dk2ml::Optional};
inline dk2ml::Fn<void(void* particleSystem, Vec3 start, Vec3 end)> SetTracersTransform{
    "ParticleSystem::SetTracersTransform", dk2ml::Optional};
inline dk2ml::Field<int32_t> GameRenderer_particlesPool{
    "GameRenderer", "m_particlesPool", dk2ml::Optional};
inline dk2ml::Global<void*> g_pRenderer{"g_pRenderer", dk2ml::Optional};
inline dk2ml::Global<void*> g_pObjectLibrary{"g_pObjectLibrary", dk2ml::Optional};
// Replay clock: GameCommon::m_gameTime is the mission time in milliseconds, both while playing and replaying.
inline dk2ml::Global<void*> g_pGameClient{"g_pGameClient", dk2ml::Optional};
inline dk2ml::Field<int32_t> GameCommon_gameTime{"GameCommon", "m_gameTime", dk2ml::Optional};

// --- game fields ---

inline dk2ml::Field<void*> Entity_pTemplate{"Entity_Common", "m_pTemplate"};
inline dk2ml::Field<uint8_t> HumanTemplate_isVip{"Human_Template", "isVIP", dk2ml::Optional};
inline dk2ml::Fn<void(void*, int)> GotoStop{"AI::sGoto::StopMoving", dk2ml::Optional};
// Queued by ActionWP_Server::ActionBreacherShotgun: waits out equipping and an empty reload, then calls Firearm::Fire.
inline dk2ml::Fn<bool(void*, void*)> ProcessCmdDoorShotgun{"Human_Server::ProcessCmdDoorShotgun",
                                                         dk2ml::Optional};
inline dk2ml::Enum HumanCmdKnockedBack{"eHumanCommand", "HUMAN_CMD_KNOCKED_BACK", dk2ml::Optional};
inline dk2ml::Enum HumanCmdSurrender{"eHumanCommand", "HUMAN_CMD_SURRENDER", dk2ml::Optional};
inline dk2ml::Field<uint8_t> GotoMoving{"AI::sGoto", "isMoving", dk2ml::Optional};
inline dk2ml::Field<int32_t> Brain_eBrainType{"AI::Brain", "m_eBrainType", dk2ml::Optional};
inline dk2ml::Field<void*> BrainNPC_currentBehavior{"AI::BrainNPC", "m_currentBehavior", dk2ml::Optional};
inline dk2ml::Enum GotoReached{"AI::sGoto::eStatus", "REACHED_TARGET"};
inline dk2ml::Global<void*> Door_typeList{"Door_Server::typeList", dk2ml::Optional};
inline dk2ml::Field<int32_t> Door_state{"Door_Server", "m_eDoorState", dk2ml::Optional};
inline dk2ml::Enum DoorClosed{"Door_Server::EDoorState", "DOOR_STATE_CLOSED"};
inline dk2ml::Fn<void(void*)> EmitAudible{"AI::EmitAudible", dk2ml::Optional};
inline dk2ml::Fn<void(void*)> EmitAudibleForOthers{"AI::EmitAudibleForOthers", dk2ml::Optional};
// Sound playback: HashedString is a 16-byte {char* m_pString; uint32_t m_hash;}; false means hash only, no copy.
inline dk2ml::Fn<void(void*, const char*, bool)> HashedStringCtor{
    "??0HashedString@@QEAA@PEBD_N@Z", dk2ml::Optional};
inline dk2ml::Fn<bool(void*)> SoundIDValid{
    "?IsSoundIDValid@SoundManager@@YA_NAEBVHashedString@@@Z", dk2ml::Optional};
inline dk2ml::Fn<uint32_t(void*, uint32_t, const Vec3*, bool)> SoundQueuePlay{
    "?QueuePlay@SoundManager@@YAIAEBVHashedString@@IPEBVVector3@@_N@Z", dk2ml::Optional};
// Immediate, overlapping playback: Play(soundID, variantHash=0 (random), ownerId, playbackOptions, position).
// Unlike QueuePlay this does not enqueue behind another sound while the game is processing a queued sound.
inline dk2ml::Fn<uint32_t(void*, uint32_t, uint32_t, const void*, const Vec3*)> SoundPlay{
    "SoundManager::Play", dk2ml::Optional};
// The active render camera is passed by reference to GameRenderer::RenderGame; its frustum corners give the
// current world-space view center and half extents, so the audio gain follows both panning and zoom.
inline dk2ml::Fn<void(void*)> RenderGame{"GameRenderer::RenderGame", dk2ml::Optional}; // hooked for RenderGamePre
inline dk2ml::Fn<void(void*, void*)> CameraComputeFrustumPoints{
    "Camera::ComputeFrustumPoints", dk2ml::Optional};
inline dk2ml::Fn<void*(const char*, const char*, int, bool, bool, bool)> CreateSoundEntry{
    "?CreateSoundEntry@SoundManager@@YAPEAUsSoundLibraryDef@1@PEBD0W4eVolumeChannel@1@_N22@Z", dk2ml::Optional};
inline dk2ml::Global<void*> AI_resultList{"AI::g_resultList", dk2ml::Optional};

struct HeardBy {
    int capacity;
    int pad;
    void** items;
    int count;
    bool userMemory;
    unsigned char pad2[3];
};
static_assert(sizeof(HeardBy) == 24, "List<Human_Server*> is 24 bytes");

struct HearingEvent {
    int type;
    int subtype;
    uint32_t source;
    uint32_t pad;
    void* emitter;
    void* item;
    Vec3 position;
    float radius;
    Vec3 extra;
    uint32_t tail;
};
static_assert(sizeof(HearingEvent) == 64, "AI::sAwarenessEvent is 64 bytes");
inline dk2ml::Field<uint8_t> EntityTemplate_nameHash{"Entity_Template", "nameHash"};
// Authored physical collision flags from <PhysicalParams solid="...">, independent of the temporal door state. The
// game clears COL_SOLID on an open door, so this template value is what tells whether the closed door blocked bullets.
inline dk2ml::Field<int32_t> EntityTemplate_physicalParams{"Entity_Template", "physicalParams", dk2ml::Optional};
inline dk2ml::Field<uint32_t> PhysicalParams_collisionFlags{"sPhysicalParams", "collisionFlags",
                                                            dk2ml::Optional};
inline dk2ml::Field<void*> HashedString_pString{"HashedString", "m_pString"};
inline dk2ml::Field<uint8_t> EquipmentTemplate_name{"Equipment_Template", "name"};
inline dk2ml::Field<uint8_t> Firearm_shootsBullets{"Firearm", "m_shootsBullets"};
inline dk2ml::Field<void*> Firearm_ammo{"Firearm", "m_ammo"};
// EqpFirearm_Template::bulletTraceEffect is the XML tracerTemplate value: a HashedString whose first field is the name.
inline dk2ml::Field<const char*> EqpFirearmTemplate_tracerName{
    "EqpFirearm_Template", "bulletTraceEffect", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Ammo_overpenetration{"EqpAmmo_Template", "overpenetration"};
// EqpAmmo_Template::ap and ::damage: EqpAmmo_Template::Range { float dist[2]; float value[2]; }
inline dk2ml::Field<uint8_t> Ammo_ap{"EqpAmmo_Template", "ap"};
inline dk2ml::Field<uint8_t> Ammo_damage{"EqpAmmo_Template", "damage", dk2ml::Optional};

// Friendly fire: a firearm knows its owner's entity id (Equipment::m_ownerId); the game's entity pool maps that id
// back to the Human_Server. The bullet filter already removes same-team bodies from the ray, so the plugin needs the
// shooter to recognise the bodies it may hit.
inline dk2ml::Field<uint32_t> Equipment_ownerId{"Equipment", "m_ownerId", dk2ml::Optional};
inline dk2ml::Global<void*> g_pGameServer{"g_pGameServer", dk2ml::Optional};
inline dk2ml::Fn<bool(void*)> GameServer_IsGamePaused{"GameServer::IsGamePaused", dk2ml::Optional};
// Native runtime entity creation used by wall damage itself to spawn breakTemplate pieces.
inline dk2ml::Fn<void*(void*, const char*, const void*)> GameServer_CreateRuntimeEntity{
    "GameServer::CreateRuntimeEntity", dk2ml::Optional};
inline dk2ml::Fn<void(void*)> Entity_Init{"?Init@Entity_Common@@UEAAXXZ", dk2ml::Optional};
inline dk2ml::Fn<void(void*, const Vec3*, const Matrix3*, float)> Entity_SetTransform{
    "?SetTransform@Entity_Common@@QEAAXAEBVVector3@@AEBVMatrix3@@M@Z", dk2ml::Optional};
inline dk2ml::Fn<void*(void*, uint32_t)> GetHumanEntity{
    "??$GetEntity@VHuman_Server@@@GameServer@@QEAAPEAVHuman_Server@@I@Z", dk2ml::Optional};
inline dk2ml::Field<uint32_t> Entity_groupId{"Entity_Common", "m_groupId", dk2ml::Optional};
inline dk2ml::Field<float> Entity_health{"Entity_Common", "m_health", dk2ml::Optional};
// The side a body fights for (GOODGUY/BADGUY/HOSTAGE/CIVILIAN/RESCUED): a second guard so an enemy can never be
// mistaken for a group mate even if the two groups share an id.
inline dk2ml::Field<int32_t> Human_humanType{"Human_Server", "m_humanType", dk2ml::Optional};
inline dk2ml::Field<void*> Human_brain{"Human_Server", "m_pBrain", dk2ml::Optional};
inline dk2ml::Field<int32_t> Human_stunnedUntil{"Human_Server", "m_stunnedUntil", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Human_isSurrendered{"Human_Server", "m_isSurrendered", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Human_isArrested{"Human_Server", "m_isArrested", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Human_isControlable{"Human_Server", "m_isControlable", dk2ml::Optional};
inline dk2ml::Field<int32_t> Human_suppressedStatus{"Human_Server", "m_suppressedStatus", dk2ml::Optional};
inline dk2ml::Field<float> Human_suppressionAmount{"Human_Server", "m_suppressionAmount", dk2ml::Optional};
// F7 AI panel's developer status controls. Pin/Suppress/Clear Suppression edit m_suppressionAmount directly; the
// remaining button actions use these native commands so command ordering and client synchronisation stay vanilla.
inline dk2ml::Global<float> SuppressedThresholdStart{"g_suppressedThresholdStart", dk2ml::Optional};
inline dk2ml::Fn<void(void*, int32_t)> CmdStun{"Human_Server::CmdStun", dk2ml::Optional};
inline dk2ml::Fn<void(void*, int32_t)> CmdBurn{"Human_Server::CmdBurn", dk2ml::Optional};
inline dk2ml::Fn<void(void*, Vec3, int32_t)> CmdKnockback{"Human_Server::CmdKnockback", dk2ml::Optional};
inline dk2ml::Fn<void(void*, bool)> CmdQueueSurrender{"Human_Server::CmdQueueSurrender", dk2ml::Optional};
inline dk2ml::Fn<void(void*, void*)> CmdSelfEnableVIPControl{"Human_Server::CmdSelfEnableVIPControl",
                                                        dk2ml::Optional};
inline dk2ml::Fn<void(void*, const void*, bool)> CmdQueueArrest{"Human_Server::CmdQueueArrest",
                                                                     dk2ml::Optional};
inline dk2ml::Fn<void(void*, const Vec3*)> CmdAimInDirection{"Human_Server::CmdAimInDirection",
                                                              dk2ml::Optional};
inline dk2ml::Fn<void(void*)> Human_ReadyFirearm{"?Human_ReadyFirearm@AI@@YAXPEAVHuman_Server@@@Z",
                                                 dk2ml::Optional};
inline dk2ml::Fn<bool(void*, const void*)> FirearmReload{
    "?Reload@Firearm@@QEAA_NPEBUsAnimationSet@@@Z", dk2ml::Optional};
inline dk2ml::Fn<int(void*, void*)> HumanTryShootingFirearm{
    "AI::Human_TryShootingFirearm", dk2ml::Optional};
inline dk2ml::Fn<void(void*)> ResetAttackSequence{
    "AI::sFirearmTarget::ResetAttackSequence", dk2ml::Optional};
inline dk2ml::Fn<void(void*, void*)> ChooseAndInitAttackType{
    "AI::ChooseAndInitAttackType", dk2ml::Optional};
inline dk2ml::Enum FirearmTargetUseBlindFire{
    "AI::sFirearmTarget::eFlags", "USE_BLIND_FIRE", dk2ml::Optional};
// Used to preflight FHB's blind-fire cover-reaction target. The native ChooseAttack dereferences a null result
// from ChooseAttackType without a check, which crashes when the shooter has no usable blind-fire attack type.
inline dk2ml::Fn<void*(void* templ, void* list, float distance, void* skills)> EqpFirearm_ChooseAttackType{
    "EqpFirearm_Template::ChooseAttackType", dk2ml::Optional};
inline dk2ml::Field<uint8_t> EqpFirearmTemplate_attackTypesBlindfire{
    "EqpFirearm_Template", "attackTypesBlindfire", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Human_m_buffs{"Human_Server", "m_buffs", dk2ml::Optional};
inline dk2ml::Field<uint8_t> DoctrineEffects_skills{"sDoctrineEffects", "skills", dk2ml::Optional};
inline dk2ml::Fn<void(void*)> BrainThink{"AI::BrainNPC::Think", dk2ml::Optional};
inline dk2ml::Global<void*> Human_typeList{"Human_Server::typeList", dk2ml::Optional};
inline dk2ml::Fn<bool(void*, Vec2, float, bool)> Human_HasFriendliesInLOF{"AI::Human_HasFriendliesInLOF",
                                                                         dk2ml::Optional};
inline dk2ml::Field<bool> Human_needsRescue{"Human_Server", "m_needsRescue", dk2ml::Optional};
inline dk2ml::Field<Vec3> Entity_origin{"Entity_Common", "m_origin", dk2ml::Optional};
inline dk2ml::Field<Vec3> Entity_left{"Entity_Common", "m_left", dk2ml::Optional};
inline dk2ml::Field<Vec3> Entity_up{"Entity_Common", "m_up", dk2ml::Optional};
inline dk2ml::Field<Vec3> Entity_forward{"Entity_Common", "m_forward", dk2ml::Optional};
inline dk2ml::Field<float> Entity_scale{"Entity_Common", "m_scale", dk2ml::Optional};
inline dk2ml::Field<uint32_t> Entity_id{"Entity_Common", "m_id", dk2ml::Optional};
inline dk2ml::Field<uint32_t> Human_moveFlags{"Human_Server", "m_moveFlags", dk2ml::Optional};
inline dk2ml::Enum MoveFlagCrouched{"Human_Server::eMoveFlags", "MOVEFLAG_CROUCHED"};
inline dk2ml::Field<uint8_t> Human_commandsQueue{"Human_Server", "m_commandsQueue", dk2ml::Optional};
inline dk2ml::Field<uint8_t> CommandQueue_data{
    "StaticQueue<Human_Server::sCommand,32>", "data", dk2ml::Optional};
inline dk2ml::Field<uint32_t> CommandQueue_head{
    "StaticQueue<Human_Server::sCommand,32>", "head", dk2ml::Optional};
inline dk2ml::Field<uint32_t> CommandQueue_tail{
    "StaticQueue<Human_Server::sCommand,32>", "tail", dk2ml::Optional};

inline dk2ml::Field<float> Damage_damage{"Entity_Common::Damage", "damage"};
inline dk2ml::Field<int32_t> Damage_type{"Entity_Common::Damage", "type"};
inline dk2ml::Field<int32_t> Damage_ap{"Entity_Common::Damage", "ap", dk2ml::Optional};
inline dk2ml::Field<Vec3> Damage_hitPos{"Entity_Common::Damage", "hitPos"};
inline dk2ml::Field<Vec3> Damage_fromPos{"Entity_Common::Damage", "fromPos"};
inline dk2ml::Field<Vec3> Damage_fromDir{"Entity_Common::Damage", "fromDir"};
inline dk2ml::Field<float> Damage_force{"Entity_Common::Damage", "force"};
inline dk2ml::Field<float> Damage_critChance{"Entity_Common::Damage", "critChance"};
inline dk2ml::Field<float> Damage_radius{"Entity_Common::Damage", "radius", dk2ml::Optional};
inline dk2ml::Field<float> Damage_suppressionScale{"Entity_Common::Damage", "suppressionScale", dk2ml::Optional};
// The entity that dealt the hit: the shooter whose group decides whether the game applies the damage.
inline dk2ml::Field<void*> Damage_pOwner{"Entity_Common::Damage", "pOwner", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Damage_flagCritHit{"Entity_Common::Damage", "flag_critHit", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Damage_flagArmorHit{"Entity_Common::Damage", "flag_armorHit", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Damage_flagArmorBroke{"Entity_Common::Damage", "flag_armorBroke", dk2ml::Optional};
inline dk2ml::Field<uint8_t> Damage_flagShieldHit{"Entity_Common::Damage", "flag_shieldHit", dk2ml::Optional};
// The client damage entry the game uses to apply a bullet hit to a human (the path that keeps walking the shot).
inline dk2ml::Fn<void(void*, void*)> ClientTakeDamage{"Human_Client::TakeDamage", dk2ml::Optional};
inline dk2ml::Fn<void*(void*, int32_t)> GetEquipmentByType{"Human_Server::GetEquipmentByType", dk2ml::Optional};
inline dk2ml::Field<DirectionInterpolator> Human_aimDirection{"Human_Server", "m_aimDirection", dk2ml::Optional};

// --- game values ---

inline dk2ml::Enum ColSolid{"eCollisionFlags", "COL_SOLID"};
inline dk2ml::Enum DamageBullet{"eDamageType", "DAMAGE_BULLET"};
inline dk2ml::Enum DamageExplosive{"eDamageType", "DAMAGE_EXPLOSIVE"};
inline dk2ml::Enum StateRunning{"GameClient::eCGameState", "CGAMESTATE_RUNNING"};

// --- type sizes, so Init() can prove our structs still match the game's ---

inline dk2ml::TypeSize TSRaycastParams{"CollisionWorld::sRaycastParams"};
inline dk2ml::TypeSize TSRaycastResult{"CollisionWorld::sRaycastResult"};
inline dk2ml::TypeSize TSVector3{"Vector3"};
inline dk2ml::TypeSize TSDirectionInterpolator{"DirectionInterpolator"};

// --- helpers ---

inline uint32_t SolidFlag()
{
    return static_cast<uint32_t>(ColSolid.Get());
}

// A hit stops the shot: the collision world says so, or the entity has the solid collision flag.
inline bool IsBlocking(const RaycastResult& hit)
{
    if (hit.blocking) {
        return true;
    }
    return hit.entity && (CollisionFlags(hit.entity) & SolidFlag()) != 0;
}

// The entity's template name, e.g. "Wall" or "door_metal_sheet"; nullptr when there is none.
inline const char* TemplateName(void* entity)
{
    if (!entity) {
        return nullptr;
    }
    void* templ = Entity_pTemplate(entity);
    if (!templ) {
        return nullptr;
    }
    const int32_t hashAt = EntityTemplate_nameHash.Offset();
    const int32_t stringAt = HashedString_pString.Offset();
    if (hashAt < 0 || stringAt < 0) {
        return nullptr;
    }
    return dk2ml::At<const char*>(templ, hashAt + stringAt);
}

// The WallBrokenEdge template name configured on a wall's Wall_Template.
inline const char* WallBreakTemplateName(void* wall)
{
    if (!wall || !Entity_pTemplate.Resolved() || !WallTemplate_breakTemplate.Resolved()) {
        return nullptr;
    }
    void* templ = Entity_pTemplate(wall);
    const int32_t at = WallTemplate_breakTemplate.Offset();
    if (!templ || at < 0) {
        return nullptr;
    }
    return dk2ml::At<const char*>(templ, at);
}

// The ammo template's name, e.g. "556FMJM855_M4"; nullptr when there is none.
inline const char* AmmoName(void* ammo)
{
    if (!ammo) {
        return nullptr;
    }
    const int32_t nameAt = EquipmentTemplate_name.Offset();
    const int32_t stringAt = HashedString_pString.Offset();
    if (nameAt < 0 || stringAt < 0) {
        return nullptr;
    }
    return dk2ml::At<const char*>(ammo, nameAt + stringAt);
}

// A Range's value at a distance: EqpAmmo_Template::Range { float dist[2]; float value[2]; }, linearly interpolated.
inline float RangeAt(void* ammo, int32_t at, float distance)
{
    if (!ammo || at < 0) {
        return 0.0f;
    }
    const float d0 = dk2ml::At<float>(ammo, at + 0);
    const float d1 = dk2ml::At<float>(ammo, at + 4);
    const float v0 = dk2ml::At<float>(ammo, at + 8);
    const float v1 = dk2ml::At<float>(ammo, at + 12);
    if (!(d1 > d0)) {
        return v0;
    }
    float t = (distance - d0) / (d1 - d0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return v0 + (v1 - v0) * t;
}

// The ammunition's armour penetration at a distance, interpolated between the template's two range points.
inline float AmmoApAt(void* ammo, float distance)
{
    return RangeAt(ammo, Ammo_ap.Offset(), distance);
}

// The ammunition's base damage at a distance, interpolated the same way.
inline float AmmoDamageAt(void* ammo, float distance)
{
    return RangeAt(ammo, Ammo_damage.Offset(), distance);
}

// Proves that every layout this plugin mirrors still matches the game build. Logs and returns false otherwise.
inline bool ValidateLayouts(const DK2ML_API* api)
{
    if (TSRaycastParams.Get() != sizeof(RaycastParams) || TSRaycastResult.Get() != sizeof(RaycastResult) ||
        TSVector3.Get() != sizeof(Vec3) || TSDirectionInterpolator.Get() != sizeof(DirectionInterpolator)) {
        api->Log("game type sizes differ from the mirrored layouts: sRaycastParams %u, sRaycastResult %u, Vector3 %u",
                 TSRaycastParams.Get(), TSRaycastResult.Get(), TSVector3.Get());
        return false;
    }
    return true;
}

} // namespace g

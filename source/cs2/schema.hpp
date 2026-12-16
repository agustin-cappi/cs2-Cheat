#pragma once

#include <cstdint>

// CS2 schema — offsets validados contra build 14201 (dump 2026-12-14).
// Fuente: cs2dump/output/offsets.hpp + client_dll.hpp (a2x/cs2-dumper).
namespace cs2::schema {

namespace client {
    // Globals rel-to-client.dll (todos son offsets desde client.dll base).
    constexpr std::ptrdiff_t dwEntityList              = 0x27145B0;
    constexpr std::ptrdiff_t dwGameEntitySystem        = 0x27145B0;
    constexpr std::ptrdiff_t dwHighestEntityIndexOfs   = 0x2120;    // dentro del GES
    constexpr std::ptrdiff_t dwGameRules               = 0x255E3F8;
    constexpr std::ptrdiff_t dwGlobalVars              = 0x222AAD0;
    constexpr std::ptrdiff_t dwGlowManager             = 0x255B110;
    constexpr std::ptrdiff_t dwLocalPlayerController   = 0x2536300;
    constexpr std::ptrdiff_t dwLocalPlayerPawn         = 0x255EAB8;
    constexpr std::ptrdiff_t dwPrediction              = 0x255E9C0;
    constexpr std::ptrdiff_t dwSensitivity             = 0x255BBC8;
    constexpr std::ptrdiff_t dwSensitivity_val         = 0x58;
    constexpr std::ptrdiff_t dwViewAngles              = 0x2574BE8;
    constexpr std::ptrdiff_t dwViewMatrix              = 0x25643D0;
    constexpr std::ptrdiff_t dwViewRender              = 0x2564D98;
    constexpr std::ptrdiff_t dwCSGOInput               = 0x2574560;
    constexpr std::ptrdiff_t dwPlantedC4               = 0x24C4F68;
    constexpr std::ptrdiff_t dwWeaponC4                = 0x24C2C00;
}

namespace engine2 {
    constexpr std::ptrdiff_t dwBuildNumber             = 0x6B2D18;
    constexpr std::ptrdiff_t dwNetworkGameClient       = 0x9AFB70;
    constexpr std::ptrdiff_t dwNetworkGameClient_localPlayer    = 0xF8;
    constexpr std::ptrdiff_t dwNetworkGameClient_signOnState    = 0x230;
    constexpr std::ptrdiff_t dwWindowWidth             = 0x9B42D0;
    constexpr std::ptrdiff_t dwWindowHeight            = 0x9B42D4;
}

// Walker config (confirmado para CS2 build 14201).
namespace walker {
    constexpr std::ptrdiff_t chunkArrayOffset   = 0x10;    // dentro del CGameEntitySystem
    constexpr std::ptrdiff_t chunkEntryStride   = 0x8;     // ptr al chunk
    constexpr std::ptrdiff_t identityStride     = 0x70;    // CEntityIdentity stride CS2 build 14201 (validado 2026-12-14 via dump de chunkPtr + localCtrl.identity)
    constexpr std::ptrdiff_t chunkSize          = 512;     // 512 identities por chunk
    constexpr int            maxChunks          = 64;      // cubre ~32768 slots
}

// CEntityInstance (base de todo entity cliente).
namespace CEntityInstance {
    constexpr std::ptrdiff_t m_iszPrivateVScripts = 0x8;
    constexpr std::ptrdiff_t m_pEntity            = 0x10;  // → CEntityIdentity*
    constexpr std::ptrdiff_t m_CScriptComponent   = 0x28;
}

// CEntityIdentity.
namespace CEntityIdentity {
    constexpr std::ptrdiff_t m_nameStringTableIndex = 0x14;
    constexpr std::ptrdiff_t m_name                 = 0x18;  // CUtlSymbolLarge
    constexpr std::ptrdiff_t m_designerName         = 0x20;  // CUtlSymbolLarge (class name)
    constexpr std::ptrdiff_t m_flags                = 0x30;
    constexpr std::ptrdiff_t m_pPrev                = 0x50;
    constexpr std::ptrdiff_t m_pNext                = 0x58;
}

// C_BaseEntity (CRÍTICO).
namespace CBaseEntity {
    constexpr std::ptrdiff_t m_CBodyComponent  = 0x30;
    constexpr std::ptrdiff_t m_pGameSceneNode  = 0x330;
    constexpr std::ptrdiff_t m_pRenderComponent= 0x338;
    constexpr std::ptrdiff_t m_pCollision      = 0x340;
    constexpr std::ptrdiff_t m_iMaxHealth      = 0x348;
    constexpr std::ptrdiff_t m_iHealth         = 0x34C;
    constexpr std::ptrdiff_t m_lifeState       = 0x354;
    constexpr std::ptrdiff_t m_iTeamNum        = 0x3E7;  // uint8 (CS2 build 14201)
    constexpr std::ptrdiff_t m_vecAbsVelocity  = 0x3F8;
    constexpr std::ptrdiff_t m_vecVelocity     = 0x430;
    constexpr std::ptrdiff_t m_hOwnerEntity    = 0x520;
    constexpr std::ptrdiff_t m_fFlags          = 0x3F4;
}

// CBodyComponent — para alcanzar el scene node real.
namespace CBodyComponent {
    constexpr std::ptrdiff_t m_pSceneNode      = 0x8;  // → CGameSceneNode* (puede ser CSkeletonInstance)
}

// CGameSceneNode.
namespace CGameSceneNode {
    constexpr std::ptrdiff_t m_nodeToWorld     = 0x10;
    constexpr std::ptrdiff_t m_pOwner          = 0x30;
    constexpr std::ptrdiff_t m_pParent         = 0x38;
    constexpr std::ptrdiff_t m_pChild          = 0x40;
    constexpr std::ptrdiff_t m_hParent         = 0x70;
    constexpr std::ptrdiff_t m_vecOrigin       = 0x80;   // CNetworkOriginCellCoordQuantizedVector → VEC3 directo
    constexpr std::ptrdiff_t m_angRotation     = 0xB8;
    constexpr std::ptrdiff_t m_flScale         = 0xC4;
    constexpr std::ptrdiff_t m_vecAbsOrigin    = 0xC8;   // VectorWS
    constexpr std::ptrdiff_t m_angAbsRotation  = 0xD4;
    constexpr std::ptrdiff_t m_bDormant        = 0x103;  // bool
}

// CSkeletonInstance (hereda de CGameSceneNode).
namespace CSkeletonInstance {
    constexpr std::ptrdiff_t m_modelState      = 0x140;  // CModelState embedded
    constexpr std::ptrdiff_t m_bUseParentRenderBounds = 0x3F0;
    constexpr std::ptrdiff_t m_nHitboxSet      = 0x3FC;
}

// CModelState — bones. Offset del array se busca por heurística en runtime
// (como en Deadlock), el offset base aquí es del CModelState dentro de CSkeletonInstance.
namespace CModelState {
    constexpr std::ptrdiff_t m_hModel          = 0xA0;  // CStrongHandle
    // El ptr al bone array dentro del scene_node (no modelState) se escanea
    // runtime. En Deadlock vivia en sceneNode+0x1C0, CS2 puede diferir.
}

// Bone array constants — stride CTransform tipico Source 2, 128 cubre
// humanoid + accesorios. Scan radius 200u descarta slots vacios.
constexpr std::size_t    kBoneBulkCount    = 128;
constexpr std::ptrdiff_t kBoneStride       = 32;     // sizeof(CTransform) = pos(12) + pad + rot(16) = 32
constexpr float          kBoneValidRadiusSq = 200.0f * 200.0f;

// Bone indices CS2 player model — validados 2026-12-14 contra dump live
// de un enemy pawn (origin z=+18, bone 0 = feet, bones ascendentes).
namespace Bones {
    constexpr int root       = 0;   // feet level
    constexpr int pelvis     = 1;   // base del torso (Z+38 desde feet)
    constexpr int spine_1    = 2;
    constexpr int spine_2    = 3;
    constexpr int spine_3    = 4;
    constexpr int neck       = 5;
    constexpr int head       = 6;
    constexpr int head_top   = 7;
    constexpr int r_clavicle = 8;
    constexpr int r_upperarm = 9;
    constexpr int r_forearm  = 10;
    constexpr int r_hand     = 11;
    constexpr int l_clavicle = 12;
    constexpr int l_upperarm = 13;
    constexpr int l_forearm  = 14;
    constexpr int l_hand     = 15;
    constexpr int r_hip      = 17;
    constexpr int r_knee     = 18;
    constexpr int r_foot     = 19;
    constexpr int l_hip      = 20;
    constexpr int l_knee     = 21;
    constexpr int l_foot     = 22;
}

// C_BasePlayerPawn.
namespace CBasePlayerPawn {
    constexpr std::ptrdiff_t m_pCameraServices       = 0x1328;
    constexpr std::ptrdiff_t m_pMovementServices     = 0x1330;
    constexpr std::ptrdiff_t v_angle                 = 0x13A8;   // QAngle (view angles del pawn)
    constexpr std::ptrdiff_t m_hController           = 0x14BC;
}

// C_CSPlayerPawnBase.
namespace CCSPlayerPawnBase {
    constexpr std::ptrdiff_t m_iPlayerState          = 0x14E4;
    constexpr std::ptrdiff_t m_bHasMovedSinceSpawn   = 0x14E8;
    constexpr std::ptrdiff_t m_flFlashBangTime       = 0x14FC;
    constexpr std::ptrdiff_t m_flFlashDuration       = 0x1510;
    constexpr std::ptrdiff_t m_hOriginalController   = 0x1560;
}

// C_CSPlayerPawn (hereda de CCSPlayerPawnBase).
namespace CCSPlayerPawn {
    constexpr std::ptrdiff_t m_iShotsFired           = 0x1EE8;
    constexpr std::ptrdiff_t m_ArmorValue            = 0x1F00;
    constexpr std::ptrdiff_t m_angEyeAngles          = 0x3630;
    constexpr std::ptrdiff_t m_bIsScoped             = 0x1ED0;
    constexpr std::ptrdiff_t m_bIsDefusing           = 0x1ED2;
    constexpr std::ptrdiff_t m_iIDEntIndex           = 0x370C;
    constexpr std::ptrdiff_t m_entitySpottedState    = 0x1EB8;  // EntitySpottedState_t
    constexpr std::ptrdiff_t m_pCameraServices       = 0x1328;  // CPlayer_CameraServices*
    constexpr std::ptrdiff_t m_pWeaponServices       = 0x12F0;  // CPlayer_WeaponServices*
}

// CPlayer_WeaponServices — holds active weapon handle.
namespace WeaponServices {
    constexpr std::ptrdiff_t m_hActiveWeapon         = 0x60;    // CHandle<C_BasePlayerWeapon>
}

// CPlayer_CameraServices — contiene el punch angle del weapon kick.
namespace CameraServices {
    constexpr std::ptrdiff_t m_vecCsViewPunchAngle   = 0x48;    // QAngle (pitch, yaw, roll)
}

// C_BaseGrenade — common a todos los projectile types (HE, flash, smoke, molly).
namespace BaseGrenade {
    constexpr std::ptrdiff_t m_bIsLive         = 0x126A;   // bool — true mientras vuela
    constexpr std::ptrdiff_t m_flDetonateTime  = 0x1270;   // GameTime_t
    constexpr std::ptrdiff_t m_hThrower        = 0x1290;   // CHandle<C_CSPlayerPawn>
}

// C_MolotovProjectile — discrimina incendiaria vs molotov.
namespace MolotovProjectile {
    constexpr std::ptrdiff_t m_bIsIncGrenade = 0x1348;     // bool
}

// C_SmokeGrenadeProjectile — detonation position (donde el smoke se queda estatico).
namespace SmokeProjectile {
    constexpr std::ptrdiff_t m_vSmokeDetonationPos = 0x1378; // VectorWS
    constexpr std::ptrdiff_t m_bDidSmokeEffect     = 0x1364; // bool
}

// EntitySpottedState_t embedded en pawn+0x1EB8.
namespace EntitySpottedState {
    constexpr std::ptrdiff_t m_bSpotted              = 0x8;  // bool
    constexpr std::ptrdiff_t m_bSpottedByMask        = 0xC;  // uint32[2]
}

// CBasePlayerController.
namespace CBasePlayerController {
    constexpr std::ptrdiff_t m_hPawn                 = 0x6BC;   // CHandle<C_BasePlayerPawn>
    constexpr std::ptrdiff_t m_hPredictedPawn        = 0x6C4;
    constexpr std::ptrdiff_t m_iConnected            = 0x6F4;
    constexpr std::ptrdiff_t m_iszPlayerName         = 0x6FC;   // char[128]
    constexpr std::ptrdiff_t m_steamID               = 0x788;
    constexpr std::ptrdiff_t m_bIsLocalPlayerController = 0x790;
}

// CCSPlayerController.
namespace CCSPlayerController {
    constexpr std::ptrdiff_t m_iPing                 = 0x838;
    constexpr std::ptrdiff_t m_iPendingTeamNum       = 0x850;
    constexpr std::ptrdiff_t m_szClan                = 0x868;
    constexpr std::ptrdiff_t m_bControllingBot       = 0x920;
    constexpr std::ptrdiff_t m_hPlayerPawn           = 0x92C;   // CHandle<C_CSPlayerPawn>
    constexpr std::ptrdiff_t m_hObserverPawn         = 0x930;
    constexpr std::ptrdiff_t m_bPawnIsAlive          = 0x934;
    constexpr std::ptrdiff_t m_iPawnHealth           = 0x938;
    constexpr std::ptrdiff_t m_iPawnArmor            = 0x93C;
    constexpr std::ptrdiff_t m_iScore                = 0x954;
    constexpr std::ptrdiff_t m_iMVPs                 = 0x970;
}

// CHandle encoding.
inline constexpr std::uint32_t kHandleIndexMask = 0x7FFF;
inline constexpr std::uint32_t kInvalidHandle   = 0xFFFFFFFF;

inline bool handleValid(std::uint32_t h) { return h != 0 && h != kInvalidHandle; }
inline std::uint16_t handleIndex(std::uint32_t h) { return static_cast<std::uint16_t>(h & kHandleIndexMask); }

// Team enum CS2.
enum TeamID : std::uint8_t {
    TEAM_UNASSIGNED = 0,
    TEAM_SPECTATOR  = 1,
    TEAM_T          = 2,
    TEAM_CT         = 3,
};

// Runtime globals — se llenan con `dwXxx + moduleBase` al attach.
struct Globals {
    std::uint64_t entityList           = 0;
    std::uint64_t gameEntitySystem     = 0;
    std::uint64_t viewMatrix           = 0;
    std::uint64_t localPlayerController = 0;
    std::uint64_t localPlayerPawn      = 0;
    std::uint64_t viewAngles           = 0;
    std::uint64_t globalVars           = 0;
    std::uint64_t gameRules            = 0;
};

inline Globals g_globals;

} // namespace cs2::schema

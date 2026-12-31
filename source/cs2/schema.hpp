#pragma once

#include <cstdint>

// CS2 schema — offsets de clases y globales del client.dll / engine2.dll.
//
// Los valores hardcoded son el fallback inicial contra CS2 build 14201 (dump
// 2026-12-14). Al arranque, `schema_sync::apply()` reescribe cada uno con el
// valor del cs2dump/output/*.json fresco — asi un patch de Valve que cambie
// offsets NO rompe el cheat: la proxima run se autosincroniza.
//
// Convencion: los offsets son `inline std::ptrdiff_t` (variable mutable global
// con linkage externa) para que (a) sean escribibles desde schema_sync y (b)
// el acceso sintactico siga siendo `schema::foo` identico al constexpr previo.
// Los indices de bones, item defs y walker config quedan `constexpr` porque no
// vienen del dump (son del items_game.txt / layout del GameEntitySystem).
namespace cs2::schema {

namespace client {
    // Globals rel-to-client.dll. Keys en offsets.json → "client.dll": { ... }.
    inline std::ptrdiff_t dwEntityList              = 0x27145B0;
    inline std::ptrdiff_t dwGameEntitySystem        = 0x27145B0;
    inline std::ptrdiff_t dwHighestEntityIndexOfs   = 0x2120;    // dentro del GES
    inline std::ptrdiff_t dwGameRules               = 0x255E3F8;
    inline std::ptrdiff_t dwGlobalVars              = 0x222AAD0;
    inline std::ptrdiff_t dwGlowManager             = 0x255B110;
    inline std::ptrdiff_t dwLocalPlayerController   = 0x2536300;
    inline std::ptrdiff_t dwLocalPlayerPawn         = 0x255EAB8;
    inline std::ptrdiff_t dwPrediction              = 0x255E9C0;
    inline std::ptrdiff_t dwSensitivity             = 0x255BBC8;
    inline std::ptrdiff_t dwSensitivity_val         = 0x58;
    inline std::ptrdiff_t dwViewAngles              = 0x2574BE8;
    inline std::ptrdiff_t dwViewMatrix              = 0x25643D0;
    inline std::ptrdiff_t dwViewRender              = 0x2564D98;
    inline std::ptrdiff_t dwCSGOInput               = 0x2574560;
    inline std::ptrdiff_t dwPlantedC4               = 0x24C4F68;
    inline std::ptrdiff_t dwWeaponC4                = 0x24C2C00;
}

namespace engine2 {
    inline std::ptrdiff_t dwBuildNumber             = 0x6B2D18;
    inline std::ptrdiff_t dwNetworkGameClient       = 0x9AFB70;
    inline std::ptrdiff_t dwNetworkGameClient_localPlayer    = 0xF8;
    inline std::ptrdiff_t dwNetworkGameClient_signOnState    = 0x230;
    inline std::ptrdiff_t dwWindowWidth             = 0x9B42D0;
    inline std::ptrdiff_t dwWindowHeight            = 0x9B42D4;
}

// Walker config: estaticos por diseño de la estructura, NO del dump.
namespace walker {
    constexpr std::ptrdiff_t chunkArrayOffset   = 0x10;
    constexpr std::ptrdiff_t chunkEntryStride   = 0x8;
    constexpr std::ptrdiff_t identityStride     = 0x70;
    constexpr std::ptrdiff_t chunkSize          = 512;
    constexpr int            maxChunks          = 64;
}

// CEntityInstance.
namespace CEntityInstance {
    inline std::ptrdiff_t m_iszPrivateVScripts = 0x8;
    inline std::ptrdiff_t m_pEntity            = 0x10;
    inline std::ptrdiff_t m_CScriptComponent   = 0x28;
}

// CEntityIdentity.
namespace CEntityIdentity {
    inline std::ptrdiff_t m_nameStringTableIndex = 0x14;
    inline std::ptrdiff_t m_name                 = 0x18;
    inline std::ptrdiff_t m_designerName         = 0x20;
    inline std::ptrdiff_t m_flags                = 0x30;
    inline std::ptrdiff_t m_pPrev                = 0x50;
    inline std::ptrdiff_t m_pNext                = 0x58;
}

// C_BaseEntity (CRÍTICO).
namespace CBaseEntity {
    inline std::ptrdiff_t m_CBodyComponent  = 0x30;
    inline std::ptrdiff_t m_pGameSceneNode  = 0x330;
    inline std::ptrdiff_t m_pRenderComponent= 0x338;
    inline std::ptrdiff_t m_pCollision      = 0x340;
    inline std::ptrdiff_t m_iMaxHealth      = 0x348;
    inline std::ptrdiff_t m_iHealth         = 0x34C;
    inline std::ptrdiff_t m_lifeState       = 0x354;
    inline std::ptrdiff_t m_iTeamNum        = 0x3E7;
    inline std::ptrdiff_t m_vecAbsVelocity  = 0x3F8;
    inline std::ptrdiff_t m_vecVelocity     = 0x430;
    inline std::ptrdiff_t m_hOwnerEntity    = 0x520;
    inline std::ptrdiff_t m_fFlags          = 0x3F4;
}

namespace CBodyComponent {
    inline std::ptrdiff_t m_pSceneNode      = 0x8;
}

namespace CGameSceneNode {
    inline std::ptrdiff_t m_nodeToWorld     = 0x10;
    inline std::ptrdiff_t m_pOwner          = 0x30;
    inline std::ptrdiff_t m_pParent         = 0x38;
    inline std::ptrdiff_t m_pChild          = 0x40;
    inline std::ptrdiff_t m_hParent         = 0x70;
    inline std::ptrdiff_t m_vecOrigin       = 0x80;
    inline std::ptrdiff_t m_angRotation     = 0xB8;
    inline std::ptrdiff_t m_flScale         = 0xC4;
    inline std::ptrdiff_t m_vecAbsOrigin    = 0xC8;
    inline std::ptrdiff_t m_angAbsRotation  = 0xD4;
    inline std::ptrdiff_t m_bDormant        = 0x103;
}

namespace CSkeletonInstance {
    inline std::ptrdiff_t m_modelState               = 0x140;
    inline std::ptrdiff_t m_bUseParentRenderBounds   = 0x3F0;
    inline std::ptrdiff_t m_nHitboxSet               = 0x3FC;
}

namespace CModelState {
    inline std::ptrdiff_t m_hModel          = 0xA0;
}

// Bone array constants — layout del CTransform, no del dump.
constexpr std::size_t    kBoneBulkCount    = 128;
constexpr std::ptrdiff_t kBoneStride       = 32;
constexpr float          kBoneValidRadiusSq = 200.0f * 200.0f;

// Indices del skeleton CS2 — fijos del rig del player model, no del dump.
namespace Bones {
    constexpr int root       = 0;
    constexpr int pelvis     = 1;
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

namespace CBasePlayerPawn {
    inline std::ptrdiff_t m_pCameraServices       = 0x1328;
    inline std::ptrdiff_t m_pMovementServices     = 0x1330;
    inline std::ptrdiff_t v_angle                 = 0x13A8;
    inline std::ptrdiff_t m_vOldOrigin            = 0x14A4;
    inline std::ptrdiff_t m_hController           = 0x14BC;
}

namespace CBaseModelEntity {
    inline std::ptrdiff_t m_vecViewOffset         = 0xF60;
}

namespace CCSPlayerPawnBase {
    inline std::ptrdiff_t m_iPlayerState          = 0x14E4;
    inline std::ptrdiff_t m_bHasMovedSinceSpawn   = 0x14E8;
    inline std::ptrdiff_t m_flFlashBangTime       = 0x14FC;
    inline std::ptrdiff_t m_flFlashDuration       = 0x1510;
    inline std::ptrdiff_t m_hOriginalController   = 0x1560;
}

namespace CCSPlayerPawn {
    inline std::ptrdiff_t m_iShotsFired           = 0x1EE8;
    inline std::ptrdiff_t m_ArmorValue            = 0x1F00;
    inline std::ptrdiff_t m_angEyeAngles          = 0x3630;
    inline std::ptrdiff_t m_bIsScoped             = 0x1ED0;
    inline std::ptrdiff_t m_bIsDefusing           = 0x1ED2;
    inline std::ptrdiff_t m_iIDEntIndex           = 0x370C;
    inline std::ptrdiff_t m_entitySpottedState    = 0x1EB8;
    inline std::ptrdiff_t m_pCameraServices       = 0x1328;
    inline std::ptrdiff_t m_pWeaponServices       = 0x12F0;
}

namespace WeaponServices {
    inline std::ptrdiff_t m_hActiveWeapon         = 0x60;
}

namespace CameraServices {
    inline std::ptrdiff_t m_vecCsViewPunchAngle   = 0x48;
}

namespace BaseGrenade {
    inline std::ptrdiff_t m_bIsLive         = 0x126A;
    inline std::ptrdiff_t m_flDetonateTime  = 0x1270;
    inline std::ptrdiff_t m_hThrower        = 0x1290;
}

namespace MolotovProjectile {
    inline std::ptrdiff_t m_bIsIncGrenade = 0x1348;
}

namespace SmokeProjectile {
    inline std::ptrdiff_t m_vSmokeDetonationPos = 0x1378;
    inline std::ptrdiff_t m_bDidSmokeEffect     = 0x1364;
}

namespace BaseCSGrenade {
    inline std::ptrdiff_t m_fThrowTime       = 0x1F68;
    inline std::ptrdiff_t m_flThrowStrength  = 0x1F70;
}

namespace CEconEntity {
    inline std::ptrdiff_t m_AttributeManager = 0x1290;
}
namespace CAttributeContainer {
    inline std::ptrdiff_t m_Item             = 0x50;
}
namespace CEconItemView {
    inline std::ptrdiff_t m_iItemDefinitionIndex = 0x1BA;
}

// Item definition indices — NO vienen del cs2dump (item_game.txt separado).
// Si cambian, hay que editarlos a mano o parsear items_game.txt del juego.
namespace ItemDefIdx {
    constexpr std::uint16_t Flashbang   = 43;
    constexpr std::uint16_t HEGrenade   = 44;
    constexpr std::uint16_t SmokeGrenade = 45;
    constexpr std::uint16_t Molotov     = 46;
    constexpr std::uint16_t Decoy       = 47;
    constexpr std::uint16_t Incendiary  = 48;
}

namespace EntitySpottedState {
    inline std::ptrdiff_t m_bSpotted              = 0x8;
    inline std::ptrdiff_t m_bSpottedByMask        = 0xC;
}

namespace CBasePlayerController {
    inline std::ptrdiff_t m_hPawn                 = 0x6BC;
    inline std::ptrdiff_t m_hPredictedPawn        = 0x6C4;
    inline std::ptrdiff_t m_iConnected            = 0x6F4;
    inline std::ptrdiff_t m_iszPlayerName         = 0x6FC;
    inline std::ptrdiff_t m_steamID               = 0x788;
    inline std::ptrdiff_t m_bIsLocalPlayerController = 0x790;
}

namespace CCSPlayerController {
    inline std::ptrdiff_t m_iPing                 = 0x838;
    inline std::ptrdiff_t m_iPendingTeamNum       = 0x850;
    inline std::ptrdiff_t m_szClan                = 0x868;
    inline std::ptrdiff_t m_bControllingBot       = 0x920;
    inline std::ptrdiff_t m_hPlayerPawn           = 0x92C;
    inline std::ptrdiff_t m_hObserverPawn         = 0x930;
    inline std::ptrdiff_t m_bPawnIsAlive          = 0x934;
    inline std::ptrdiff_t m_iPawnHealth           = 0x938;
    inline std::ptrdiff_t m_iPawnArmor            = 0x93C;
    inline std::ptrdiff_t m_iScore                = 0x954;
    inline std::ptrdiff_t m_iMVPs                 = 0x970;
}

// CHandle encoding — bitlayout fijo por diseño, no del dump.
inline constexpr std::uint32_t kHandleIndexMask = 0x7FFF;
inline constexpr std::uint32_t kInvalidHandle   = 0xFFFFFFFF;

inline bool handleValid(std::uint32_t h) { return h != 0 && h != kInvalidHandle; }
inline std::uint16_t handleIndex(std::uint32_t h) { return static_cast<std::uint16_t>(h & kHandleIndexMask); }

enum TeamID : std::uint8_t {
    TEAM_UNASSIGNED = 0,
    TEAM_SPECTATOR  = 1,
    TEAM_T          = 2,
    TEAM_CT         = 3,
};

// Runtime globals — se llenan con `dwXxx + moduleBase` al attach, DESPUES de
// schema_sync::apply() haber actualizado los `client::dwX` desde el dump.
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

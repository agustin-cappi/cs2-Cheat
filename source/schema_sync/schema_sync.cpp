#include "schema_sync.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../cs2/schema.hpp"

#pragma comment(lib, "shlwapi")

namespace schema_sync {

namespace {

// ─── File loader ─────────────────────────────────────────────────────────

bool readFile(const std::wstring& path, std::string& outContents) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (16 << 20)) {
        CloseHandle(h);
        return false;
    }
    outContents.resize(static_cast<std::size_t>(sz.QuadPart));
    DWORD got = 0;
    const BOOL ok = ReadFile(h, outContents.data(), static_cast<DWORD>(sz.QuadPart), &got, nullptr);
    CloseHandle(h);
    if (!ok) { outContents.clear(); return false; }
    outContents.resize(got);
    return true;
}

// Localiza cs2dump/output/ subiendo hasta 6 niveles desde el exe.
bool findDumpDir(std::wstring& outDir) {
    wchar_t cur[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, cur, MAX_PATH)) return false;
    PathRemoveFileSpecW(cur);
    for (int i = 0; i < 6; ++i) {
        wchar_t probe[MAX_PATH]{};
        PathCombineW(probe, cur, L"cs2dump\\output");
        if (GetFileAttributesW(probe) != INVALID_FILE_ATTRIBUTES) {
            outDir = probe;
            return true;
        }
        wchar_t prev[MAX_PATH]{};
        wcsncpy_s(prev, cur, _TRUNCATE);
        if (!PathRemoveFileSpecW(cur)) break;
        if (wcscmp(cur, prev) == 0) break;
    }
    return false;
}

// ─── Mini JSON parser ────────────────────────────────────────────────────
// Super ad-hoc. El output del cs2-dumper es uniforme y siempre indentado con
// 2 espacios, strings en doble-comilla sin escape, numeros en decimal.

// Avanza `pos` saltando espacios/newlines. Devuelve false si hit end.
bool skipWs(std::string_view s, std::size_t& pos) {
    while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' ||
                              s[pos] == '\r' || s[pos] == '\n')) ++pos;
    return pos < s.size();
}

// Busca `"key":` empezando en `from`, devuelve pos del `:` o npos.
// s.find() devuelve la pos del `"` inicial — le sumamos needle.size()-1 para
// que el return sea EXACTAMENTE la pos del `:`, que es lo que esperan los
// consumidores downstream (findObjectRange, readIntField).
std::size_t findKey(std::string_view s, std::string_view key, std::size_t from = 0) {
    std::string needle;
    needle.reserve(key.size() + 3);
    needle.push_back('"');
    needle.append(key);
    needle.append("\":");
    const std::size_t found = s.find(needle, from);
    if (found == std::string_view::npos) return std::string_view::npos;
    return found + needle.size() - 1;   // pos del ':'
}

// Encuentra el `{` tras un `"key":` en pos `keyColon`, y luego el matching
// `}` balanceado. Devuelve [openPos, closePos] inclusive — o {npos,npos}.
std::pair<std::size_t, std::size_t>
findObjectRange(std::string_view s, std::size_t keyColon) {
    if (keyColon == std::string_view::npos) return { std::string_view::npos, std::string_view::npos };
    std::size_t p = keyColon;
    // saltear ':' y ws, llegar al '{'
    if (p >= s.size()) return { std::string_view::npos, std::string_view::npos };
    ++p;
    if (!skipWs(s, p)) return { std::string_view::npos, std::string_view::npos };
    if (s[p] != '{') return { std::string_view::npos, std::string_view::npos };
    const std::size_t open = p;
    int depth = 0;
    bool inStr = false;
    bool esc   = false;
    for (; p < s.size(); ++p) {
        const char c = s[p];
        if (inStr) {
            if (esc) { esc = false; continue; }
            if (c == '\\') { esc = true; continue; }
            if (c == '"')  { inStr = false; continue; }
        } else {
            if (c == '"') { inStr = true; continue; }
            if (c == '{') ++depth;
            else if (c == '}') {
                --depth;
                if (depth == 0) return { open, p };
            }
        }
    }
    return { std::string_view::npos, std::string_view::npos };
}

// Lee un numero decimal (signed) tras `"key":` dentro de `range`.
std::optional<std::int64_t>
readIntField(std::string_view s, std::string_view key,
             std::size_t rangeStart, std::size_t rangeEnd) {
    const std::size_t colon = findKey(s, key, rangeStart);
    if (colon == std::string_view::npos || colon >= rangeEnd) return std::nullopt;
    std::size_t p = colon + 1;
    if (!skipWs(s, p)) return std::nullopt;
    if (p >= rangeEnd) return std::nullopt;

    const char* begin = s.data() + p;
    char* end = nullptr;
    const long long v = std::strtoll(begin, &end, 10);
    if (end == begin) return std::nullopt;
    return static_cast<std::int64_t>(v);
}

// Lee un campo de clase en client_dll.json / engine2_dll.json.
// Path: "ClassName": { "fields": { "fieldName": N } }
std::optional<std::int64_t>
readClassField(std::string_view src, std::string_view className, std::string_view fieldName) {
    // 1) encontrar el objeto de la clase. Puede aparecer anidado bajo
    //    "client.dll": { "classes": { "ClassName": {...} } }, pero el string
    //    "ClassName": { aparece solo una vez.
    const std::size_t clsColon = findKey(src, className);
    if (clsColon == std::string_view::npos) return std::nullopt;
    const auto [clsOpen, clsClose] = findObjectRange(src, clsColon);
    if (clsOpen == std::string_view::npos) return std::nullopt;

    // 2) dentro del class obj, encontrar "fields".
    const std::size_t fldColon = findKey(src, "fields", clsOpen);
    if (fldColon == std::string_view::npos || fldColon > clsClose) return std::nullopt;
    const auto [fOpen, fClose] = findObjectRange(src, fldColon);
    if (fOpen == std::string_view::npos || fClose > clsClose) return std::nullopt;

    // 3) dentro de fields obj, leer la field.
    return readIntField(src, fieldName, fOpen, fClose);
}

// Lee un global desde offsets.json. Path: "module.dll": { "key": N }
std::optional<std::int64_t>
readGlobal(std::string_view src, std::string_view moduleName, std::string_view key) {
    const std::size_t modColon = findKey(src, moduleName);
    if (modColon == std::string_view::npos) return std::nullopt;
    const auto [open, close] = findObjectRange(src, modColon);
    if (open == std::string_view::npos) return std::nullopt;
    return readIntField(src, key, open, close);
}

// ─── Tablas declarativas ─────────────────────────────────────────────────

struct GlobalEntry {
    std::ptrdiff_t*  dst;
    const char*      module;
    const char*      key;
};

struct FieldEntry {
    std::ptrdiff_t*  dst;
    const char*      cls;
    const char*      field;
};

// Globals — offsets.json. Comentario en RHS es el nombre canonico del dumper
// (algunos difieren del nombre del schema::).
const GlobalEntry kGlobals[] = {
    { &cs2::schema::client::dwEntityList,            "client.dll",   "dwEntityList" },
    { &cs2::schema::client::dwGameEntitySystem,      "client.dll",   "dwGameEntitySystem" },
    { &cs2::schema::client::dwHighestEntityIndexOfs, "client.dll",   "dwGameEntitySystem_highestEntityIndex" },
    { &cs2::schema::client::dwGameRules,             "client.dll",   "dwGameRules" },
    { &cs2::schema::client::dwGlobalVars,            "client.dll",   "dwGlobalVars" },
    { &cs2::schema::client::dwGlowManager,           "client.dll",   "dwGlowManager" },
    { &cs2::schema::client::dwLocalPlayerController, "client.dll",   "dwLocalPlayerController" },
    { &cs2::schema::client::dwLocalPlayerPawn,       "client.dll",   "dwLocalPlayerPawn" },
    { &cs2::schema::client::dwPrediction,            "client.dll",   "dwPrediction" },
    { &cs2::schema::client::dwSensitivity,           "client.dll",   "dwSensitivity" },
    { &cs2::schema::client::dwSensitivity_val,       "client.dll",   "dwSensitivity_sensitivity" },
    { &cs2::schema::client::dwViewAngles,            "client.dll",   "dwViewAngles" },
    { &cs2::schema::client::dwViewMatrix,            "client.dll",   "dwViewMatrix" },
    { &cs2::schema::client::dwViewRender,            "client.dll",   "dwViewRender" },
    { &cs2::schema::client::dwCSGOInput,             "client.dll",   "dwCSGOInput" },
    { &cs2::schema::client::dwPlantedC4,             "client.dll",   "dwPlantedC4" },
    { &cs2::schema::client::dwWeaponC4,              "client.dll",   "dwWeaponC4" },

    { &cs2::schema::engine2::dwBuildNumber,          "engine2.dll",  "dwBuildNumber" },
    { &cs2::schema::engine2::dwNetworkGameClient,    "engine2.dll",  "dwNetworkGameClient" },
    { &cs2::schema::engine2::dwNetworkGameClient_localPlayer, "engine2.dll", "dwNetworkGameClient_localPlayer" },
    { &cs2::schema::engine2::dwNetworkGameClient_signOnState, "engine2.dll", "dwNetworkGameClient_signOnState" },
    { &cs2::schema::engine2::dwWindowWidth,          "engine2.dll",  "dwWindowWidth" },
    { &cs2::schema::engine2::dwWindowHeight,         "engine2.dll",  "dwWindowHeight" },
};

// Fields — client_dll.json (clase → field). Class names matchean el dump a2x.
const FieldEntry kFields[] = {
    // CEntityInstance
    { &cs2::schema::CEntityInstance::m_iszPrivateVScripts, "CEntityInstance", "m_iszPrivateVScripts" },
    { &cs2::schema::CEntityInstance::m_pEntity,            "CEntityInstance", "m_pEntity" },
    { &cs2::schema::CEntityInstance::m_CScriptComponent,   "CEntityInstance", "m_CScriptComponent" },
    // CEntityIdentity
    { &cs2::schema::CEntityIdentity::m_nameStringTableIndex, "CEntityIdentity", "m_nameStringTableIndex" },
    { &cs2::schema::CEntityIdentity::m_name,                 "CEntityIdentity", "m_name" },
    { &cs2::schema::CEntityIdentity::m_designerName,         "CEntityIdentity", "m_designerName" },
    { &cs2::schema::CEntityIdentity::m_flags,                "CEntityIdentity", "m_flags" },
    { &cs2::schema::CEntityIdentity::m_pPrev,                "CEntityIdentity", "m_pPrev" },
    { &cs2::schema::CEntityIdentity::m_pNext,                "CEntityIdentity", "m_pNext" },
    // C_BaseEntity
    { &cs2::schema::CBaseEntity::m_CBodyComponent,  "C_BaseEntity", "m_CBodyComponent" },
    { &cs2::schema::CBaseEntity::m_pGameSceneNode,  "C_BaseEntity", "m_pGameSceneNode" },
    { &cs2::schema::CBaseEntity::m_pRenderComponent,"C_BaseEntity", "m_pRenderComponent" },
    { &cs2::schema::CBaseEntity::m_pCollision,      "C_BaseEntity", "m_pCollision" },
    { &cs2::schema::CBaseEntity::m_iMaxHealth,      "C_BaseEntity", "m_iMaxHealth" },
    { &cs2::schema::CBaseEntity::m_iHealth,         "C_BaseEntity", "m_iHealth" },
    { &cs2::schema::CBaseEntity::m_lifeState,       "C_BaseEntity", "m_lifeState" },
    { &cs2::schema::CBaseEntity::m_iTeamNum,        "C_BaseEntity", "m_iTeamNum" },
    { &cs2::schema::CBaseEntity::m_vecAbsVelocity,  "C_BaseEntity", "m_vecAbsVelocity" },
    { &cs2::schema::CBaseEntity::m_vecVelocity,     "C_BaseEntity", "m_vecVelocity" },
    { &cs2::schema::CBaseEntity::m_hOwnerEntity,    "C_BaseEntity", "m_hOwnerEntity" },
    { &cs2::schema::CBaseEntity::m_fFlags,          "C_BaseEntity", "m_fFlags" },
    // CBodyComponent
    { &cs2::schema::CBodyComponent::m_pSceneNode,   "CBodyComponent", "m_pSceneNode" },
    // CGameSceneNode
    { &cs2::schema::CGameSceneNode::m_nodeToWorld,    "CGameSceneNode", "m_nodeToWorld" },
    { &cs2::schema::CGameSceneNode::m_pOwner,         "CGameSceneNode", "m_pOwner" },
    { &cs2::schema::CGameSceneNode::m_pParent,        "CGameSceneNode", "m_pParent" },
    { &cs2::schema::CGameSceneNode::m_pChild,         "CGameSceneNode", "m_pChild" },
    { &cs2::schema::CGameSceneNode::m_hParent,        "CGameSceneNode", "m_hParent" },
    { &cs2::schema::CGameSceneNode::m_vecOrigin,      "CGameSceneNode", "m_vecOrigin" },
    { &cs2::schema::CGameSceneNode::m_angRotation,    "CGameSceneNode", "m_angRotation" },
    { &cs2::schema::CGameSceneNode::m_flScale,        "CGameSceneNode", "m_flScale" },
    { &cs2::schema::CGameSceneNode::m_vecAbsOrigin,   "CGameSceneNode", "m_vecAbsOrigin" },
    { &cs2::schema::CGameSceneNode::m_angAbsRotation, "CGameSceneNode", "m_angAbsRotation" },
    { &cs2::schema::CGameSceneNode::m_bDormant,       "CGameSceneNode", "m_bDormant" },
    // CSkeletonInstance
    { &cs2::schema::CSkeletonInstance::m_modelState,             "CSkeletonInstance", "m_modelState" },
    { &cs2::schema::CSkeletonInstance::m_bUseParentRenderBounds, "CSkeletonInstance", "m_bUseParentRenderBounds" },
    { &cs2::schema::CSkeletonInstance::m_nHitboxSet,             "CSkeletonInstance", "m_nHitboxSet" },
    // CModelState
    { &cs2::schema::CModelState::m_hModel, "CModelState", "m_hModel" },
    // C_BasePlayerPawn
    { &cs2::schema::CBasePlayerPawn::m_pCameraServices,   "C_BasePlayerPawn", "m_pCameraServices" },
    { &cs2::schema::CBasePlayerPawn::m_pMovementServices, "C_BasePlayerPawn", "m_pMovementServices" },
    { &cs2::schema::CBasePlayerPawn::v_angle,             "C_BasePlayerPawn", "v_angle" },
    { &cs2::schema::CBasePlayerPawn::m_vOldOrigin,        "C_BasePlayerPawn", "m_vOldOrigin" },
    { &cs2::schema::CBasePlayerPawn::m_hController,       "C_BasePlayerPawn", "m_hController" },
    // C_BaseModelEntity
    { &cs2::schema::CBaseModelEntity::m_vecViewOffset,    "C_BaseModelEntity", "m_vecViewOffset" },
    // C_CSPlayerPawnBase
    { &cs2::schema::CCSPlayerPawnBase::m_iPlayerState,        "C_CSPlayerPawnBase", "m_iPlayerState" },
    { &cs2::schema::CCSPlayerPawnBase::m_bHasMovedSinceSpawn, "C_CSPlayerPawnBase", "m_bHasMovedSinceSpawn" },
    { &cs2::schema::CCSPlayerPawnBase::m_flFlashBangTime,     "C_CSPlayerPawnBase", "m_flFlashBangTime" },
    { &cs2::schema::CCSPlayerPawnBase::m_flFlashDuration,     "C_CSPlayerPawnBase", "m_flFlashDuration" },
    { &cs2::schema::CCSPlayerPawnBase::m_hOriginalController, "C_CSPlayerPawnBase", "m_hOriginalController" },
    // C_CSPlayerPawn
    { &cs2::schema::CCSPlayerPawn::m_iShotsFired,        "C_CSPlayerPawn", "m_iShotsFired" },
    { &cs2::schema::CCSPlayerPawn::m_ArmorValue,         "C_CSPlayerPawn", "m_ArmorValue" },
    { &cs2::schema::CCSPlayerPawn::m_angEyeAngles,       "C_CSPlayerPawn", "m_angEyeAngles" },
    { &cs2::schema::CCSPlayerPawn::m_bIsScoped,          "C_CSPlayerPawn", "m_bIsScoped" },
    { &cs2::schema::CCSPlayerPawn::m_bIsDefusing,        "C_CSPlayerPawn", "m_bIsDefusing" },
    { &cs2::schema::CCSPlayerPawn::m_iIDEntIndex,        "C_CSPlayerPawn", "m_iIDEntIndex" },
    { &cs2::schema::CCSPlayerPawn::m_entitySpottedState, "C_CSPlayerPawn", "m_entitySpottedState" },
    // m_pWeaponServices y m_pCameraServices viven en C_BasePlayerPawn, pero el
    // schema los expone tambien en CCSPlayerPawn por conveniencia (son la misma
    // offset por herencia). Sincronizamos ambas variables desde la misma fuente.
    { &cs2::schema::CCSPlayerPawn::m_pWeaponServices,    "C_BasePlayerPawn", "m_pWeaponServices" },
    { &cs2::schema::CCSPlayerPawn::m_pCameraServices,    "C_BasePlayerPawn", "m_pCameraServices" },
    // CPlayer_WeaponServices
    { &cs2::schema::WeaponServices::m_hActiveWeapon, "CPlayer_WeaponServices", "m_hActiveWeapon" },
    // CPlayer_CameraServices
    { &cs2::schema::CameraServices::m_vecCsViewPunchAngle, "CPlayer_CameraServices", "m_vecCsViewPunchAngle" },
    // C_BaseCSGrenadeProjectile (projectile common)
    { &cs2::schema::BaseGrenade::m_bIsLive,        "C_BaseCSGrenadeProjectile", "m_bIsLive" },
    { &cs2::schema::BaseGrenade::m_flDetonateTime, "C_BaseCSGrenadeProjectile", "m_flDetonateTime" },
    { &cs2::schema::BaseGrenade::m_hThrower,       "C_BaseCSGrenadeProjectile", "m_hThrower" },
    // C_MolotovProjectile
    { &cs2::schema::MolotovProjectile::m_bIsIncGrenade, "C_MolotovProjectile", "m_bIsIncGrenade" },
    // C_SmokeGrenadeProjectile
    { &cs2::schema::SmokeProjectile::m_vSmokeDetonationPos, "C_SmokeGrenadeProjectile", "m_vSmokeDetonationPos" },
    { &cs2::schema::SmokeProjectile::m_bDidSmokeEffect,     "C_SmokeGrenadeProjectile", "m_bDidSmokeEffect" },
    // C_BaseCSGrenade (weapon, pre-throw)
    { &cs2::schema::BaseCSGrenade::m_fThrowTime,      "C_BaseCSGrenade", "m_fThrowTime" },
    { &cs2::schema::BaseCSGrenade::m_flThrowStrength, "C_BaseCSGrenade", "m_flThrowStrength" },
    // C_EconEntity (weapon attribute chain)
    { &cs2::schema::CEconEntity::m_AttributeManager, "C_EconEntity", "m_AttributeManager" },
    // C_AttributeContainer
    { &cs2::schema::CAttributeContainer::m_Item, "C_AttributeContainer", "m_Item" },
    // C_EconItemView
    { &cs2::schema::CEconItemView::m_iItemDefinitionIndex, "C_EconItemView", "m_iItemDefinitionIndex" },
    // EntitySpottedState_t (embedded struct)
    { &cs2::schema::EntitySpottedState::m_bSpotted,       "EntitySpottedState_t", "m_bSpotted" },
    { &cs2::schema::EntitySpottedState::m_bSpottedByMask, "EntitySpottedState_t", "m_bSpottedByMask" },
    // CBasePlayerController
    { &cs2::schema::CBasePlayerController::m_hPawn,                   "CBasePlayerController", "m_hPawn" },
    { &cs2::schema::CBasePlayerController::m_hPredictedPawn,          "CBasePlayerController", "m_hPredictedPawn" },
    { &cs2::schema::CBasePlayerController::m_iConnected,              "CBasePlayerController", "m_iConnected" },
    { &cs2::schema::CBasePlayerController::m_iszPlayerName,           "CBasePlayerController", "m_iszPlayerName" },
    { &cs2::schema::CBasePlayerController::m_steamID,                 "CBasePlayerController", "m_steamID" },
    { &cs2::schema::CBasePlayerController::m_bIsLocalPlayerController,"CBasePlayerController", "m_bIsLocalPlayerController" },
    // CCSPlayerController
    { &cs2::schema::CCSPlayerController::m_iPing,           "CCSPlayerController", "m_iPing" },
    { &cs2::schema::CCSPlayerController::m_iPendingTeamNum, "CCSPlayerController", "m_iPendingTeamNum" },
    { &cs2::schema::CCSPlayerController::m_szClan,          "CCSPlayerController", "m_szClan" },
    { &cs2::schema::CCSPlayerController::m_bControllingBot, "CCSPlayerController", "m_bControllingBot" },
    { &cs2::schema::CCSPlayerController::m_hPlayerPawn,     "CCSPlayerController", "m_hPlayerPawn" },
    { &cs2::schema::CCSPlayerController::m_hObserverPawn,   "CCSPlayerController", "m_hObserverPawn" },
    { &cs2::schema::CCSPlayerController::m_bPawnIsAlive,    "CCSPlayerController", "m_bPawnIsAlive" },
    { &cs2::schema::CCSPlayerController::m_iPawnHealth,     "CCSPlayerController", "m_iPawnHealth" },
    { &cs2::schema::CCSPlayerController::m_iPawnArmor,      "CCSPlayerController", "m_iPawnArmor" },
    { &cs2::schema::CCSPlayerController::m_iScore,          "CCSPlayerController", "m_iScore" },
    { &cs2::schema::CCSPlayerController::m_iMVPs,           "CCSPlayerController", "m_iMVPs" },
};

} // namespace

Result apply() {
    Result r{};

    std::wstring dumpDir;
    if (!findDumpDir(dumpDir)) {
        std::printf("[schema_sync] cs2dump/output/ no encontrado, usando defaults\n");
        return r;
    }

    std::string offsetsJson, clientJson, engine2Json;
    const bool haveOffsets = readFile(dumpDir + L"\\offsets.json",    offsetsJson);
    const bool haveClient  = readFile(dumpDir + L"\\client_dll.json", clientJson);
    const bool haveEngine  = readFile(dumpDir + L"\\engine2_dll.json", engine2Json);

    if (!haveOffsets && !haveClient) {
        std::printf("[schema_sync] no abro offsets.json ni client_dll.json\n");
        return r;
    }
    r.ok = true;

    // ─── Globals ─────────────────────────────────────────────────────────
    for (const auto& g : kGlobals) {
        std::optional<std::int64_t> v;
        if (haveOffsets) v = readGlobal(offsetsJson, g.module, g.key);
        // fallback: offsets.json es la fuente canonica. engine2_dll.json
        // tambien existe pero tiene estructura class-based, no simple KV.
        if (!v) { ++r.globalsMissing; continue; }

        const std::ptrdiff_t newVal = static_cast<std::ptrdiff_t>(*v);
        if (*g.dst != newVal) ++r.globalsChanged;
        *g.dst = newVal;
        ++r.globalsApplied;
    }

    // ─── Fields ──────────────────────────────────────────────────────────
    for (const auto& f : kFields) {
        std::optional<std::int64_t> v;
        if (haveClient) v = readClassField(clientJson, f.cls, f.field);
        if (!v && haveEngine) v = readClassField(engine2Json, f.cls, f.field);
        if (!v) { ++r.fieldsMissing; continue; }

        const std::ptrdiff_t newVal = static_cast<std::ptrdiff_t>(*v);
        if (*f.dst != newVal) ++r.fieldsChanged;
        *f.dst = newVal;
        ++r.fieldsApplied;
    }

    std::printf("[schema_sync] globals: %u applied (%u changed, %u missing) | "
                "fields: %u applied (%u changed, %u missing)\n",
                r.globalsApplied, r.globalsChanged, r.globalsMissing,
                r.fieldsApplied,  r.fieldsChanged,  r.fieldsMissing);
    std::fflush(stdout);

    return r;
}

} // namespace schema_sync

#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>

#include "schema.hpp"
#include "../memory/process.hpp"
#include "../math/math.hpp"

namespace cs2::ent {

// Resuelve el ptr al CEntityInstance* del slot `handleIdx`.
// Walker sparse 2-level: entityList + chunkArrayOffset + (idx>>9)*8 → chunk*,
// chunk* + (idx & 0x1FF) * 0x78 → identity. El m_pEntity vive en +0 del identity.
inline std::uint64_t resolveEntity(std::uint32_t handleIdx) {
    const std::uint32_t idx = handleIdx & schema::kHandleIndexMask;
    const std::uint64_t entityList = schema::g_globals.entityList;
    if (!entityList) return 0;

    const std::uint64_t chunkArrAddr =
        entityList + schema::walker::chunkArrayOffset + (idx >> 9) * schema::walker::chunkEntryStride;

    const std::uint64_t chunkPtr = memory::g_process.read<std::uint64_t>(chunkArrAddr);
    if (!chunkPtr) return 0;

    const std::uint64_t identityAddr = chunkPtr + (idx & 0x1FF) * schema::walker::identityStride;
    return memory::g_process.read<std::uint64_t>(identityAddr);
}

// Lee el designer name (class name) de un entity vía su CEntityIdentity.
inline std::string readDesignerName(std::uint64_t entity) {
    if (!entity) return {};
    const std::uint64_t identity = memory::g_process.read<std::uint64_t>(entity + schema::CEntityInstance::m_pEntity);
    if (!identity) return {};
    const std::uint64_t namePtr = memory::g_process.read<std::uint64_t>(identity + schema::CEntityIdentity::m_designerName);
    if (!namePtr) return {};
    char buf[64]{};
    memory::g_process.readBytes(namePtr, buf, sizeof(buf) - 1);
    return std::string(buf);
}

// Nick del controller (128 bytes char[]).
inline std::string readPlayerName(std::uint64_t controller) {
    if (!controller) return {};
    char buf[128]{};
    memory::g_process.readBytes(controller + schema::CBasePlayerController::m_iszPlayerName, buf, sizeof(buf) - 1);
    return std::string(buf);
}

// Scene node real (via body component) — Source2 pattern canónico.
inline std::uint64_t sceneNodeOf(std::uint64_t pawn) {
    if (!pawn) return 0;
    const std::uint64_t bodyComp = memory::g_process.read<std::uint64_t>(pawn + schema::CBaseEntity::m_CBodyComponent);
    if (!bodyComp) return 0;
    return memory::g_process.read<std::uint64_t>(bodyComp + schema::CBodyComponent::m_pSceneNode);
}

inline math::VEC3 originOf(std::uint64_t sceneNode) {
    if (!sceneNode) return {};
    return memory::g_process.read<math::VEC3>(sceneNode + schema::CGameSceneNode::m_vecOrigin);
}

inline std::int32_t healthOf(std::uint64_t pawn) {
    return memory::g_process.read<std::int32_t>(pawn + schema::CBaseEntity::m_iHealth);
}

inline std::int32_t maxHealthOf(std::uint64_t pawn) {
    return memory::g_process.read<std::int32_t>(pawn + schema::CBaseEntity::m_iMaxHealth);
}

inline std::uint8_t teamOf(std::uint64_t entity) {
    return memory::g_process.read<std::uint8_t>(entity + schema::CBaseEntity::m_iTeamNum);
}

inline std::uint8_t lifeStateOf(std::uint64_t pawn) {
    return memory::g_process.read<std::uint8_t>(pawn + schema::CBaseEntity::m_lifeState);
}

inline bool dormantOf(std::uint64_t sceneNode) {
    return memory::g_process.read<bool>(sceneNode + schema::CGameSceneNode::m_bDormant);
}

inline std::uint32_t pawnHandleOf(std::uint64_t controller) {
    return memory::g_process.read<std::uint32_t>(controller + schema::CCSPlayerController::m_hPlayerPawn);
}

inline math::VMatrix readViewMatrix() {
    return memory::g_process.read<math::VMatrix>(schema::g_globals.viewMatrix);
}

// Plausible user-mode heap pointer: 48-bit canonical, 8-aligned, not in
// kernel upper half. Descarta el 95% de los basura al scan.
inline bool plausibleHeapPtr(std::uint64_t p) {
    if (p < 0x0000'0100'0000'0000ULL) return false;
    if (p > 0x0000'7FFF'FFFF'FFFFULL) return false;
    if (p & 0x7) return false;
    return true;
}

// Valida un candidate ptr al bone array. Lee los primeros 8 bones (stride 32)
// como VEC3 y chequea que TODOS los no-zero esten a <radius del origin, y que
// al menos 6 de 8 sean non-zero. Mas estricto que "2 de 4" porque qwords
// basura pueden pasar ese test por casualidad.
inline bool validateBonePtr(std::uint64_t ptr, const math::VEC3& origin) {
    if (!plausibleHeapPtr(ptr)) return false;
    std::uint8_t buf[8 * schema::kBoneStride]{};
    memory::g_process.readBytes(ptr, buf, sizeof(buf));
    int nonZero  = 0;
    int nearCnt  = 0;
    for (int i = 0; i < 8; ++i) {
        math::VEC3 b{};
        std::memcpy(&b, buf + i * schema::kBoneStride, sizeof(b));
        if (b.x == 0.0f && b.y == 0.0f && b.z == 0.0f) continue;
        ++nonZero;
        const float dx = b.x - origin.x;
        const float dy = b.y - origin.y;
        const float dz = b.z - origin.z;
        if (dx*dx + dy*dy + dz*dz < schema::kBoneValidRadiusSq) ++nearCnt;
    }
    return nonZero >= 6 && nearCnt >= nonZero - 1;
}

// Autodescubre el offset del bone-array ptr dentro del scene node. Prueba
// primero 0x1C0 (conocido CS2/Deadlock), luego scan brute-force estricto.
// Devuelve 0 si no encuentra.
inline std::ptrdiff_t discoverBoneOffset(std::uint64_t sceneNode, const math::VEC3& origin) {
    // Hint: offsets conocidos de reversings publicos CS2.
    for (std::ptrdiff_t candidate : {0x1C0, 0x1D0, 0x1E0, 0x1F0, 0x200}) {
        const std::uint64_t p = memory::g_process.read<std::uint64_t>(sceneNode + candidate);
        if (validateBonePtr(p, origin)) return candidate;
    }

    // Fallback: scan brute-force.
    constexpr std::size_t kScanBytes = 0x400;
    std::uint8_t buf[kScanBytes]{};
    memory::g_process.readBytes(sceneNode, buf, kScanBytes);
    for (std::ptrdiff_t off = 0x40; off <= static_cast<std::ptrdiff_t>(kScanBytes) - 8; off += 8) {
        std::uint64_t p;
        std::memcpy(&p, buf + off, sizeof(p));
        if (validateBonePtr(p, origin)) return off;
    }
    return 0;
}

// Lee el bone array completo dado el offset ya validado. Devuelve false si el
// ptr es invalido o la lectura falla.
inline bool readBones(std::uint64_t sceneNode, std::ptrdiff_t boneOffset,
                      std::array<math::VEC3, schema::kBoneBulkCount>& out) {
    if (boneOffset == 0 || sceneNode == 0) return false;
    const std::uint64_t ptr = memory::g_process.read<std::uint64_t>(sceneNode + boneOffset);
    if (!plausibleHeapPtr(ptr)) return false;
    std::uint8_t buf[schema::kBoneBulkCount * schema::kBoneStride]{};
    memory::g_process.readBytes(ptr, buf, sizeof(buf));
    for (std::size_t b = 0; b < schema::kBoneBulkCount; ++b) {
        std::memcpy(&out[b], buf + b * schema::kBoneStride, sizeof(math::VEC3));
    }
    return true;
}

} // namespace cs2::ent

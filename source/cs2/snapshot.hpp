#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "../math/math.hpp"
#include "schema.hpp"

namespace cs2::snap {

constexpr std::size_t kMaxPlayers = 64;

struct Player {
    std::uint64_t controller = 0;
    std::uint64_t pawn       = 0;
    std::uint64_t sceneNode  = 0;
    math::VEC3    origin{};
    math::VEC3    velocity{};
    std::int32_t  health     = 0;
    std::int32_t  maxHealth  = 100;
    std::uint8_t  team       = 0;
    std::uint8_t  lifeState  = 0;
    bool          dormant    = false;
    bool          isLocal    = false;
    bool          spotted    = false;  // engine 'm_bSpotted' — someone on team can see him
    std::string   name;
    std::array<math::VEC3, schema::kBoneBulkCount> bones{};
    bool          bonesOk    = false;
};

enum GrenadeType : std::uint8_t {
    GT_UNKNOWN = 0,
    GT_HE,
    GT_FLASH,
    GT_SMOKE,
    GT_MOLOTOV,   // molly + incendiary ambos
    GT_DECOY,
};

struct Grenade {
    std::uint64_t entity       = 0;
    GrenadeType   type         = GT_UNKNOWN;
    math::VEC3    origin{};
    bool          isLive       = false;        // true mientras vuela, false al detonar
    bool          hasDetonated = false;        // smoke: posterior a spawn del smoke volume
    math::VEC3    detonationPos{};             // solo valido para smoke despues de detonar
    std::uint8_t  throwerTeam  = 0;
    bool          thrownByLocal = false;
};

struct Frame {
    std::chrono::steady_clock::time_point stamp;
    math::VMatrix viewMatrix{};
    math::VEC3    cameraPos{};
    bool          cameraPosOk = false;

    std::uint64_t localController = 0;
    std::uint64_t localPawn       = 0;
    std::uint8_t  localTeam       = 0;
    float         localYawDeg     = 0.0f;  // global viewAngles (QAngle pitch/yaw/roll). Grados.
    math::VEC3    localOrigin{};           // world pos XY del local (para radar/minimap).
    std::int32_t  localHealth     = 0;     // -1 si no pudo leerse / local no spawneado
    bool          localAlive      = false; // health > 0 && lifeState == 0 (LIFE_ALIVE)
    float         localPunchPitch = 0.0f;  // grados — weapon kick acumulado (QAngle.x)
    float         localPunchYaw   = 0.0f;  // grados — weapon kick acumulado (QAngle.y)
    std::int32_t  localShotsFired = 0;     // counter para detectar frame-del-disparo
    math::VEC3    localEyePos{};           // bone head del local (fallback origin+Z64)
    bool          localEyeOk      = false;
    float         localPitchDeg   = 0.0f;  // viewAngles.pitch (Source: positivo = look DOWN)
    GrenadeType   localHeldGrenade = GT_UNKNOWN;  // tipo de grenade equipada actualmente

    std::vector<Player>   players;
    std::vector<Grenade>  grenades;

    // Diagnostics.
    std::uint32_t pollHz       = 0;
    std::uint32_t walkerUs     = 0;
    std::uint32_t walkedSlots  = 0;
    std::uint32_t enemies      = 0;

    static Frame get();
};

bool start();
void stop();

} // namespace cs2::snap

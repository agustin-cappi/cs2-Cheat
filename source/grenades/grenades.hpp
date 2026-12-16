#pragma once

#include <atomic>
#include <vector>

#include "../math/math.hpp"
#include "../overlay/overlay.hpp"

// Grenade tracer. Lee projectile entities del snapshot (smoke/HE/flash/molotov/
// decoy), mantiene un trail de las posiciones recientes por grenade, y pinta
// la trayectoria en el overlay. Fully read-only (el engine simula, nosotros
// visualizamos).
//
// AOE circles al detonar (smoke): radio 144u — info de volumen smoke real.

namespace grenades {

inline std::atomic<bool>  g_enabled       { true };
inline std::atomic<bool>  g_showEnemyOnly { false };
inline std::atomic<bool>  g_showAoe       { true };
inline std::atomic<int>   g_trailLength   { 40 };   // max puntos del trail

// Preview pre-throw: parabola estimada sin world collision. Linea discontinua
// en color del tipo para distinguir del trail real post-throw. Default OFF —
// sin collision mesh el preview diverge del resultado real en throws con
// bounces (la mayoria de smokes/mollies). Opt-in para quien quiera la
// aproximacion en open-sky throws (HE/flash directos).
inline std::atomic<bool>  g_preview       { false };

void paint(const overlay::Context& ctx);

// Simula la parabola del throw desde startPos con viewAngles pitch/yaw (grados).
// Fills outPoints con posiciones mundo-espacio. Fully stateless — usada por el
// screen renderer Y por el radar. Devuelve el numero de puntos.
std::size_t computePreviewPath(const math::VEC3& startPos,
                               float pitchDeg, float yawDeg,
                               std::vector<math::VEC3>& outPoints);

} // namespace grenades

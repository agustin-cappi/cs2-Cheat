#pragma once

#include <atomic>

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

void paint(const overlay::Context& ctx);

} // namespace grenades

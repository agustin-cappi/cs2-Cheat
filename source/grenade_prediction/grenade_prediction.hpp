#pragma once

#include <atomic>

#include "../overlay/overlay.hpp"

// Grenade throw prediction para el LOCAL player (pre-throw). Lee la arma
// activa, el item definition idx, el throw-strength, los view angles y el
// player velocity, y simula la fisica de la granada tick por tick (64Hz)
// contra la geometria del mapa via vischeck::active(). Dibuja la trayectoria,
// bounces y detonation marker sobre el overlay.
//
// Convive con grenades:: — ese modulo pinta trails de granadas enemigas ya
// tiradas (projectile entities live). Este simula la tuya ANTES de tirarla.
//
// Default OFF porque sin un VisCheck con BSP real la trayectoria sin collision
// diverge en throws con bounces (molly/smoke) — el backend por default es
// NullVisCheck que apaga el raycast interno. Encender cuando este el BSP+BVH.

namespace grenade_prediction {

inline std::atomic<bool>  g_enabled    { false };
inline std::atomic<bool>  g_showBounces{ true  };
inline std::atomic<bool>  g_showEndMark{ true  };
inline std::atomic<float> g_lineWidth  { 2.0f  };

void paint(const overlay::Context& ctx);

} // namespace grenade_prediction

#pragma once

#include <atomic>

#include "../overlay/overlay.hpp"

// Radar/minimap overlay. Pintado despues del ESP por paintBridge en main.cpp.
// World-to-radar: delta = enemy.origin - local.origin, rotado por -(yaw-90)
// para que "forward" del local quede arriba del radar (modo rotating), o
// con yaw=0 fijo para radar norte-arriba (rotate=false).
//
// Range (en CS2 units) controla cuanto mapa cabe. Default 2000u ≈ campo
// de visibilidad medio-largo. Dust2 mid a long = ~2500u, A-site a CT = ~1800u.

namespace radar {

inline std::atomic<bool>  g_enabled { true };
inline std::atomic<bool>  g_rotate  { true };   // forward arriba vs norte arriba
inline std::atomic<float> g_range   { 2000.0f };// unidades CS2 que cabe en el radio
inline std::atomic<int>   g_size    { 240 };    // lado del radar en px

void paint(const overlay::Context& ctx);

} // namespace radar

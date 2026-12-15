#pragma once

#include <atomic>

#include "../overlay/overlay.hpp"

// Off-screen enemy arrows. Flechas triangulares en los bordes de la pantalla
// apuntando hacia enemies que estan fuera del FOV visual (behind/sides).
//
// Direccion derivada igual que el radar: delta XY world rotado por el yaw del
// local, luego proyectado al borde del screen. Robusto contra enemies atras
// del jugador (donde worldToScreen falla).

namespace offscreen {

inline std::atomic<bool>  g_enabled    { true };
inline std::atomic<float> g_arrowSize  { 16.0f };
inline std::atomic<float> g_edgePadding{ 60.0f };  // distancia desde el borde

void paint(const overlay::Context& ctx);

} // namespace offscreen

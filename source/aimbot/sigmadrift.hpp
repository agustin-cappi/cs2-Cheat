#pragma once

#include <cstdint>

// SIGMADRIFT humanization — 3 capas de ruido (Ornstein-Uhlenbeck drift +
// physiological tremor 8-12 Hz + Speed-Dependent Noise de Harris & Wolpert
// 1998) scaleadas por proximity al target. Resetear state en: aim key
// release, no target, driver disconnects, screen size change.

namespace aimbot::sigmadrift {

void reset();

// Un step del algoritmo.
//   mx, my  — PID correction en pixeles float (puede ser fraccional).
//   dt      — delta en segundos desde el ultimo step, clamp a [0.001, 0.1].
//   outDx   — int output clamped a [-127, 127] (HID report limit).
//   outDy   — igual.
// Devuelve true si hay algo que mandar, false si ambos ejes round a 0.
bool step(float mx, float my, float dt, int& outDx, int& outDy);

} // namespace aimbot::sigmadrift

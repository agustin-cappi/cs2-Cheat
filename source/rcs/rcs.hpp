#pragma once

#include <atomic>

// Recoil Control System. Lee el aim punch acumulado del local pawn y aplica
// un contra-movimiento al mouse via driver kernel para que la rafaga full-auto
// quede en el mismo punto on-screen.
//
// Fully read-only del game (no WPM a m_aimPunchAngle = detectable trivialmente).
// Solo HID mouse delta — indistinguible de un pro player con RCS humano aprendido.
//
// Condiciones para activar (todas requeridas):
//   - g_enabled ON
//   - g_requireAimKey OFF, o el aim key held (mismo que aimbot::g_aimKey)
//   - El pawn disparo este tick (m_iShotsFired aumento vs prev)
//
// Esta ultima condicion evita compensar la recovery (cuando el punch cae de
// vuelta hacia cero post-shoot) que tiraria el crosshair en la direccion
// opuesta al kick — un tell visible al observador.

namespace rcs {

inline std::atomic<bool>  g_enabled       { false };
inline std::atomic<float> g_strength      { 1.0f };  // 0-1, factor del delta compensado
inline std::atomic<float> g_fov           { 90.0f }; // FOV horizontal del game (90 default CS2)
inline std::atomic<float> g_sens          { 2.0f };  // in-game sens * dpi factor (ajuste empirico)
inline std::atomic<bool>  g_requireAimKey { false }; // solo compensar si tambien holdeas aim key

void tick();
void reset();

} // namespace rcs

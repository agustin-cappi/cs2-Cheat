#include "rcs.hpp"

#include <windows.h>
#include <cmath>
#include <cstdint>

#include "../aimbot/aimbot.hpp"  // reuso g_aimKey
#include "../cs2/snapshot.hpp"
#include "../memory/process.hpp"
#include "../overlay/overlay.hpp"

namespace rcs {

namespace {

float             g_prevPunchPitch = 0.0f;
float             g_prevPunchYaw   = 0.0f;
std::int32_t      g_prevShots      = -1;
std::uint64_t     g_prevPawn       = 0;
// Residual accumulator — los deltas se truncan al convertir a int mouse delta;
// acumulamos la parte fraccional para no perder precisión en ráfagas cortas.
float             g_accumDx        = 0.0f;
float             g_accumDy        = 0.0f;

inline bool keyHeldNow(int vk) {
    if (vk <= 0 || vk > 255) return false;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

} // namespace

void reset() {
    g_prevPunchPitch = 0.0f;
    g_prevPunchYaw   = 0.0f;
    g_prevShots      = -1;
    g_prevPawn       = 0;
    g_accumDx        = 0.0f;
    g_accumDy        = 0.0f;
}

void tick() {
    if (!g_enabled.load(std::memory_order_relaxed)) {
        if (g_prevPawn) reset();
        return;
    }

    const cs2::snap::Frame snap = cs2::snap::Frame::get();
    if (!snap.localAlive || snap.localPawn == 0) {
        if (g_prevPawn) reset();
        return;
    }

    // Respawn / map change → reset state para no compensar entre vidas.
    if (snap.localPawn != g_prevPawn) {
        reset();
        g_prevPawn       = snap.localPawn;
        g_prevShots      = snap.localShotsFired;
        g_prevPunchPitch = snap.localPunchPitch;
        g_prevPunchYaw   = snap.localPunchYaw;
        return;
    }

    if (g_requireAimKey.load(std::memory_order_relaxed)) {
        const int vk = aimbot::g_aimKey.load(std::memory_order_relaxed);
        if (!keyHeldNow(vk)) {
            g_prevShots      = snap.localShotsFired;
            g_prevPunchPitch = snap.localPunchPitch;
            g_prevPunchYaw   = snap.localPunchYaw;
            g_accumDx = g_accumDy = 0.0f;
            return;
        }
    }

    // Solo compensar cuando el shots counter aumento este tick — evita
    // compensar la recovery (cuando el server baja el punch solo).
    const bool firedThisTick = (snap.localShotsFired > g_prevShots) && (g_prevShots >= 0);

    // Deltas del punch en grados.
    const float dPitchDeg = snap.localPunchPitch - g_prevPunchPitch;
    const float dYawDeg   = snap.localPunchYaw   - g_prevPunchYaw;

    g_prevPunchPitch = snap.localPunchPitch;
    g_prevPunchYaw   = snap.localPunchYaw;
    g_prevShots      = snap.localShotsFired;

    if (!firedThisTick) return;
    if (std::fabs(dPitchDeg) < 0.01f && std::fabs(dYawDeg) < 0.01f) return;

    const int sw = overlay::g_overlay.width();
    if (sw <= 0) return;

    const float fovDeg   = g_fov.load(std::memory_order_relaxed);
    const float strength = g_strength.load(std::memory_order_relaxed);
    const float sens     = g_sens.load(std::memory_order_relaxed);

    // Convertir grados → pixels screen-space asumiendo fov horizontal.
    //   pxPerDeg = screenW / fov
    // Luego aplicar sens para HID mouse delta.
    //   dy_screen = +dPitchDeg * pxPerDeg  (pitch+ = look up; compensar going DOWN)
    //   dx_screen = -dYawDeg   * pxPerDeg  (yaw+ = look left; compensar going RIGHT)
    // Signos: el punch pos sube el view → mouse debe ir OPPOSITE para quedarse fijo.
    const float pxPerDeg = static_cast<float>(sw) / fovDeg;
    const float moveX   = -dYawDeg   * pxPerDeg * sens * strength;
    const float moveY   =  dPitchDeg * pxPerDeg * sens * strength;

    g_accumDx += moveX;
    g_accumDy += moveY;

    const int outDx = static_cast<int>(g_accumDx);
    const int outDy = static_cast<int>(g_accumDy);
    g_accumDx -= static_cast<float>(outDx);
    g_accumDy -= static_cast<float>(outDy);

    if (outDx == 0 && outDy == 0) return;

    memory::g_process.moveMouse(outDx, outDy);
}

} // namespace rcs

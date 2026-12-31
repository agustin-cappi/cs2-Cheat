#pragma once

#include <atomic>
#include <cstdint>

// Aimbot externo con humanizacion SIGMADRIFT. Movimiento del mouse via el
// mouse driver (zhang-wei.sys) — jamas SendInput / mouse_event.
//
// Config via los atomics de abajo (expuestos para que el menu los togglee).
// Flow por tick: target selection por FOV + HP → bone pick 23/57/20
// head/chest/pelvis al lock → rotacion del bone cada 500-750ms dentro del
// mismo lock → flick-tracking adaptativo → PID → SIGMADRIFT → HID clamp
// [-127, 127] → driver mouse move.

namespace aimbot {

enum Hitbox : int {
    HITBOX_HEAD    = 0,
    HITBOX_CHEST   = 1,
    HITBOX_PELVIS  = 2,
    HITBOX_RANDOM  = 3,
};

inline std::atomic<bool>  g_enabled    { false };
inline std::atomic<int>   g_hitbox     { HITBOX_RANDOM };
inline std::atomic<int>   g_aimKey     { 0x06 }; // VK_XBUTTON2 (Mouse5) por default
inline std::atomic<float> g_fov        { 15.0f };  // grados
inline std::atomic<float> g_speed      { 3.0f };   // mayor = mas lento (user pidio smooth lento)
inline std::atomic<float> g_sensitivity{ 1.0f };

// Velocity prediction (lead): aim al bone proyectado adelante en el tiempo
// segun su velocidad world-space. Compensa snapshot staleness + tick latency
// + render pipeline. 0 = off, 40ms matchea el pipeline real medido.
inline std::atomic<float> g_leadMs     { 40.0f };

// D-term del PID. Cuando el target cambia de direccion rapido, kp solo
// arrastra. kd anticipa el cambio del error y elimina ese drag. 0 = off.
inline std::atomic<float> g_kd         { 0.15f };

// Visibility gate: skip enemies cuyo m_bSpotted == false. El server marca
// spotted cuando algun miembro de nuestro team los ve, lo cual elimina la
// mayoria de enemies-fantasma tras pared en engagements 1v1. Default off
// para no cambiar el comportamiento historico sin opt-in.
inline std::atomic<bool>  g_visCheck   { false };

// EMA smoothing del bone position world-space antes del vel estimation y
// final aim target. Mata el jitter sub-pixel del skeletal interp (1-2 px de
// temblor fino incluso con el player quieto) sin agregar latencia perceptible.
//  1.0 = no smoothing (raw bone).  0.7 = light default.  0.5 = pesado.
inline std::atomic<float> g_boneSmooth { 0.7f };

// Pawn occlusion gate: ray desde local eye → candidate target. Si pasa a
// menos de g_pawnBlockerRadius de otro enemy vivo, skip el candidate (hay
// alguien en el medio). No cubre pared del mapa, pero elimina el caso comun
// de stacks apilados en 5v5.
inline std::atomic<bool>  g_pawnOcclusion     { false };
inline std::atomic<float> g_pawnBlockerRadius { 24.0f };

// Cicla el aim key entre opciones comunes. El heartbeat del ESP muestra cual
// esta activo. Llamado desde menu.cpp con F11.
void cycleAimKey();

// Nombre corto del current aim key para mostrar en el heartbeat.
const char* aimKeyName();

void init();
void tick();
void reset();

} // namespace aimbot

#pragma once

#include <atomic>
#include <cstdint>

// Aimbot externo con humanizacion SIGMADRIFT. Movimiento del mouse via
// km::Move_mouse del driver — jamas SendInput / mouse_event.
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

// Cicla el aim key entre opciones comunes. El heartbeat del ESP muestra cual
// esta activo. Llamado desde menu.cpp con F11.
void cycleAimKey();

// Nombre corto del current aim key para mostrar en el heartbeat.
const char* aimKeyName();

void init();
void tick();
void reset();

} // namespace aimbot

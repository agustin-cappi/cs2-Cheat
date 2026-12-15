#pragma once

#include <atomic>
#include <cstdint>

// Trigger-bot externo. Click LMB automatico via driver kernel cuando el
// crosshair ya esta on-target. NO mueve el mouse — solo presiona el boton.
// Separado del aimbot: podes correr solo trigger (holdeando su key), solo
// aim (holdeando su key), o ambos.
//
// State machine por tick:
//   Idle    → vi target on-crosshair → Priming (reaction delay)
//   Priming → reaction done, sigue on-target → click DOWN → Firing (burst)
//   Firing  → burst done → click UP → Cooldown (gap minimo entre shots)
//   Cooldown → wait → Idle
//
// Reset del state en: trigger OFF, key released, no local pawn.

namespace trigger {

enum Hitbox : int {
    HB_HEAD    = 0,
    HB_CHEST   = 1,
    HB_PELVIS  = 2,
    HB_ANY     = 3,   // dispara si cualquiera de los 3 esta on-crosshair
};

inline std::atomic<bool>  g_enabled    { false };
inline std::atomic<int>   g_triggerKey { 0x05 }; // VK_XBUTTON1 (Mouse4) por default
inline std::atomic<int>   g_hitbox     { HB_HEAD };
inline std::atomic<int>   g_reactionMs { 40 };   // delay entre ver target y click
inline std::atomic<int>   g_burstMs    { 80 };   // tiempo del click pressed
inline std::atomic<int>   g_cooldownMs { 150 };  // gap minimo entre shots
inline std::atomic<float> g_toleranceP { 5.0f }; // radio en px alrededor del crosshair
inline std::atomic<bool>  g_visCheck   { false };// skip disparar a enemies no visible (m_bSpotted)

void init();
void tick();
void reset();

// Nombre corto del trigger key — para heartbeat/menu.
const char* triggerKeyName();
void cycleTriggerKey();

} // namespace trigger

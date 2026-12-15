#include "trigger.hpp"

#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstddef>

#include "../cs2/schema.hpp"
#include "../cs2/snapshot.hpp"
#include "../math/math.hpp"
#include "../memory/process.hpp"
#include "../overlay/overlay.hpp"
#include "../../driver/Driver.h"  // WN_MOUSE_LEFT_DOWN / UP

namespace trigger {

namespace {

using clock = std::chrono::steady_clock;

enum class State { Idle, Priming, Firing, Cooldown };

State             g_state       = State::Idle;
clock::time_point g_stateUntil{};
bool              g_prevKeyHeld = false;

struct KeyOption {
    int         vk;
    const char* name;
};

constexpr KeyOption kTriggerKeys[] = {
    { 0x05, "Mouse4" },
    { 0x06, "Mouse5" },
    { 0x12, "Alt"    },
    { 0x10, "Shift"  },
    { 0x43, "C"      },
    { 0x58, "X"      },
};

int currentKeyIndex() {
    const int vk = g_triggerKey.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < sizeof(kTriggerKeys) / sizeof(kTriggerKeys[0]); ++i)
        if (kTriggerKeys[i].vk == vk) return static_cast<int>(i);
    return 0;
}

inline bool keyHeld(int vk) {
    if (vk <= 0 || vk > 255) return false;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

// Bone screen pos a distancia del crosshair. Devuelve +inf si falla w2s o
// si el bone esta fuera del margen razonable.
float boneDistToCrosshair(const math::VMatrix& vm, const math::VEC3& bone,
                          float sw, float sh, float cx, float cy) {
    math::VEC2 sp{};
    if (!math::worldToScreen(vm, bone, sw, sh, sp)) return 1e9f;
    const float dx = sp.x - cx;
    const float dy = sp.y - cy;
    return std::sqrt(dx * dx + dy * dy);
}

// Devuelve true si ALGUN enemigo valido tiene un bone (segun hitbox config)
// dentro del radio de tolerancia del crosshair.
bool onCrosshair(const cs2::snap::Frame& snap) {
    const int sw = overlay::g_overlay.width();
    const int sh = overlay::g_overlay.height();
    if (sw <= 0 || sh <= 0) return false;

    const float fsw = static_cast<float>(sw);
    const float fsh = static_cast<float>(sh);
    const float cx  = fsw * 0.5f;
    const float cy  = fsh * 0.5f;
    const float tol = g_toleranceP.load(std::memory_order_relaxed);

    const int hb = g_hitbox.load(std::memory_order_relaxed);
    const bool chkHead   = (hb == HB_HEAD   || hb == HB_ANY);
    const bool chkChest  = (hb == HB_CHEST  || hb == HB_ANY);
    const bool chkPelvis = (hb == HB_PELVIS || hb == HB_ANY);
    const bool visCheck  = g_visCheck.load(std::memory_order_relaxed);

    for (const auto& p : snap.players) {
        if (p.isLocal || p.pawn == 0)         continue;
        if (p.health <= 0 || p.health > 200)  continue;
        if (!p.bonesOk)                       continue;
        if (p.team == snap.localTeam)         continue;
        if (visCheck && !p.spotted)           continue;

        using namespace cs2::schema::Bones;
        if (chkHead && boneDistToCrosshair(snap.viewMatrix, p.bones[head],
                                           fsw, fsh, cx, cy) <= tol) return true;
        if (chkChest && boneDistToCrosshair(snap.viewMatrix, p.bones[spine_2],
                                            fsw, fsh, cx, cy) <= tol) return true;
        if (chkPelvis && boneDistToCrosshair(snap.viewMatrix, p.bones[pelvis],
                                             fsw, fsh, cx, cy) <= tol) return true;
    }
    return false;
}

void releaseIfNeeded() {
    if (g_state == State::Firing) {
        memory::g_process.mouseClick(WN_MOUSE_LEFT_UP);
    }
    g_state = State::Idle;
}

} // namespace

void init() {
    g_state = State::Idle;
    g_prevKeyHeld = false;
}

void reset() {
    releaseIfNeeded();
    g_prevKeyHeld = false;
}

void cycleTriggerKey() {
    const int next = (currentKeyIndex() + 1) % (sizeof(kTriggerKeys) / sizeof(kTriggerKeys[0]));
    g_triggerKey.store(kTriggerKeys[next].vk, std::memory_order_relaxed);
    reset();
}

const char* triggerKeyName() {
    return kTriggerKeys[currentKeyIndex()].name;
}

void tick() {
    if (!g_enabled.load(std::memory_order_relaxed)) {
        if (g_prevKeyHeld || g_state != State::Idle) reset();
        return;
    }

    const int  vk   = g_triggerKey.load(std::memory_order_relaxed);
    const bool held = keyHeld(vk);

    if (!held) {
        if (g_prevKeyHeld || g_state != State::Idle) reset();
        g_prevKeyHeld = false;
        return;
    }
    g_prevKeyHeld = true;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();

    // Safety: local muerto o cambio de pawn (respawn/mapa) → release click.
    static std::uint64_t s_lastLocalPawn = 0;
    const bool pawnChanged = (snap.localPawn != s_lastLocalPawn);
    s_lastLocalPawn = snap.localPawn;
    if (!snap.localAlive || snap.localPawn == 0 || pawnChanged) {
        releaseIfNeeded();
        return;
    }

    if (snap.players.empty()) { releaseIfNeeded(); return; }

    const auto now = clock::now();

    switch (g_state) {
    case State::Idle:
        if (onCrosshair(snap)) {
            g_state      = State::Priming;
            g_stateUntil = now + std::chrono::milliseconds(
                g_reactionMs.load(std::memory_order_relaxed));
        }
        break;

    case State::Priming:
        if (now < g_stateUntil) break;
        // Reaction cumplida. Si el target sigue on-crosshair, click.
        if (onCrosshair(snap)) {
            memory::g_process.mouseClick(WN_MOUSE_LEFT_DOWN);
            g_state      = State::Firing;
            g_stateUntil = now + std::chrono::milliseconds(
                g_burstMs.load(std::memory_order_relaxed));
        } else {
            g_state = State::Idle;
        }
        break;

    case State::Firing:
        if (now < g_stateUntil) break;
        memory::g_process.mouseClick(WN_MOUSE_LEFT_UP);
        g_state      = State::Cooldown;
        g_stateUntil = now + std::chrono::milliseconds(
            g_cooldownMs.load(std::memory_order_relaxed));
        break;

    case State::Cooldown:
        if (now < g_stateUntil) break;
        g_state = State::Idle;
        break;
    }
}

} // namespace trigger

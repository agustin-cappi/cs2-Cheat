#include "aimbot.hpp"

#include <windows.h>
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>

#include "../cs2/schema.hpp"
#include "../cs2/snapshot.hpp"
#include "../math/math.hpp"
#include "../memory/process.hpp"
#include "../overlay/overlay.hpp"
#include "../raycast/raycast.hpp"
#include "sigmadrift.hpp"

#ifndef M_PI_F
#define M_PI_F 3.14159265358979323846f
#endif

namespace aimbot {

namespace {

using clock = std::chrono::steady_clock;

constexpr int   kStickyTicks       = 3;
constexpr float kCenterLockPx      = 40.0f;
constexpr float kMaxMovePerFrame   = 90.0f;
constexpr float kBoneSanityRadius2 = 200.0f * 200.0f;

// Rotacion del bone dentro del mismo lock — evita el patron "100 shots
// seguidos al torso" en engages prolongados.
constexpr int kBoneRotateMinMs = 500;
constexpr int kBoneRotateMaxMs = 750;

// Flick-tracking adaptativo: snap duro los primeros 50ms, fade a tracking
// normal durante los siguientes 80ms. Matchea el perfil de un pro player
// con target apareciendo lejos del crosshair.
constexpr float kFlickDistPx = 100.0f;
constexpr float kFlickExitPx = 25.0f;
constexpr int   kFlickFullMs = 50;
constexpr int   kFlickFadeMs = 80;
constexpr float kFlickKp     = 0.85f;

enum class Choice : int { Head, Chest, Pelvis };

std::uint64_t     g_lockedPawn   = 0;
Choice            g_lockedBone   = Choice::Chest;
int               g_stickyTicks  = 0;
bool              g_prevKeyHeld  = false;
clock::time_point g_lastTick{};
clock::time_point g_boneRotateAt{};
clock::time_point g_lockStarted{};
bool              g_flickArmed   = false;

// Estado para prediction (lead). g_prevBoneW es world pos del tick previo
// del bone trackeado; g_boneVelFilt es el EMA del vel world-space.
// g_prevBoneTs permite dt variable (soportar tick rate fluctuante).
// g_prevBoneIdx e g_prevSnapStamp cubren dos edge cases:
//   - bone rotation (Random cambia el target bone cada 500-750ms): si rotamos
//     a un bone distinto, la "velocidad" es la delta entre dos bones distintos
//     = nonsense → skip el update.
//   - snapshot stale: aim corre a 100Hz, snapshot a 125Hz → algunos ticks
//     leen el mismo frame y la vel sample sale 0 arrastrando el EMA abajo.
//     Comparando Frame.stamp detectamos frames repetidos y skip.
math::VEC3        g_prevBoneW{};
math::VEC3        g_boneVelFilt{};
math::VEC3        g_boneSmoothed{};   // EMA del rawBoneW
bool              g_boneSmoothInit = false;
clock::time_point g_prevBoneTs{};
int               g_prevBoneIdx = -1;
std::chrono::steady_clock::time_point g_prevSnapStamp{};

// Estado para D-term del PID. prevErr es el error screen-space del tick
// previo; valid=false fuerza D=0 en el primer tick post-reset.
float g_prevErrX = 0.0f;
float g_prevErrY = 0.0f;
bool  g_prevErrValid = false;

constexpr float kBoneVelAlpha    = 0.6f;    // EMA peso al sample nuevo
constexpr float kBoneVelMaxUps   = 2000.0f; // u/s — anything mayor = teleport/respawn

// RNG separado del sigmadrift — ese es sacred, no lo toques.
std::uint32_t g_pickRng = 0xC0FFEEu;
inline std::uint32_t pickXorshift() {
    g_pickRng ^= g_pickRng << 13;
    g_pickRng ^= g_pickRng >> 17;
    g_pickRng ^= g_pickRng << 5;
    return g_pickRng;
}

// 23/57/20 — head sube de 20% a 23% para hitrate; chest dominante contra
// targets en movimiento; pelvis como anti-patron para engages prolongados.
Choice pickBoneRandom() {
    const std::uint32_t roll = pickXorshift() % 100;
    if (roll < 23) return Choice::Head;
    if (roll < 80) return Choice::Chest;
    return Choice::Pelvis;
}

int nextRotateDelayMs() {
    const std::uint32_t r = pickXorshift();
    const int span = kBoneRotateMaxMs - kBoneRotateMinMs;
    return kBoneRotateMinMs + static_cast<int>(r % static_cast<std::uint32_t>(span));
}

Choice menuToChoice(int menu) {
    switch (menu) {
        case HITBOX_HEAD:   return Choice::Head;
        case HITBOX_PELVIS: return Choice::Pelvis;
        default:            return Choice::Chest;
    }
}

int resolveBoneIndex(Choice c) {
    using namespace cs2::schema::Bones;
    switch (c) {
        case Choice::Head:   return head;      // 6
        case Choice::Chest:  return spine_2;   // 3 — centro del torso
        case Choice::Pelvis: return pelvis;    // 1 — base del torso
    }
    return spine_2;
}

inline bool keyHeldNow(int vk) {
    if (vk <= 0 || vk > 255) return false;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

void resetLock() {
    g_lockedPawn     = 0;
    g_stickyTicks    = 0;
    g_flickArmed     = false;
    g_prevBoneTs     = clock::time_point{};
    g_boneVelFilt    = math::VEC3{};
    g_boneSmoothed   = math::VEC3{};
    g_boneSmoothInit = false;
    g_prevBoneIdx    = -1;
    g_prevSnapStamp  = clock::time_point{};
    g_prevErrValid   = false;
}

struct KeyOption {
    int         vk;
    const char* name;
};

constexpr KeyOption kAimKeys[] = {
    { 0x06, "Mouse5" },   // VK_XBUTTON2 — side button, default clasico de cheats
    { 0x05, "Mouse4" },   // VK_XBUTTON1 — otro side button
    { 0x02, "RMB"    },   // VK_RBUTTON
    { 0x01, "LMB"    },   // VK_LBUTTON
    { 0x10, "Shift"  },   // VK_SHIFT
    { 0x12, "Alt"    },   // VK_MENU
    { 0x43, "C"      },   // 'C'
    { 0x58, "X"      },   // 'X'
};

int currentKeyIndex() {
    const int vk = g_aimKey.load(std::memory_order_relaxed);
    for (std::size_t i = 0; i < sizeof(kAimKeys) / sizeof(kAimKeys[0]); ++i) {
        if (kAimKeys[i].vk == vk) return static_cast<int>(i);
    }
    return 0;
}

} // namespace

void cycleAimKey() {
    const int next = (currentKeyIndex() + 1) % (sizeof(kAimKeys) / sizeof(kAimKeys[0]));
    g_aimKey.store(kAimKeys[next].vk, std::memory_order_relaxed);
    reset();  // limpia el lock; evita que el nuevo key herede un lock stale
}

const char* aimKeyName() {
    return kAimKeys[currentKeyIndex()].name;
}

void init() {
    sigmadrift::reset();
    resetLock();
}

void reset() {
    sigmadrift::reset();
    resetLock();
    g_prevKeyHeld = false;
}

void tick() {
    if (!g_enabled.load(std::memory_order_relaxed)) {
        if (g_prevKeyHeld || g_lockedPawn) reset();
        return;
    }

    const int  vk   = g_aimKey.load(std::memory_order_relaxed);
    const bool held = keyHeldNow(vk);

    if (!held) {
        if (g_prevKeyHeld) reset();  // edge release
        g_prevKeyHeld = false;
        g_lastTick    = clock::now();
        return;
    }
    g_prevKeyHeld = true;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();

    // Safety auto-stop: local muerto o pawn pointer cambio (respawn/map
    // change). Reset del lock para no quedar con state stale.
    static std::uint64_t s_lastLocalPawn = 0;
    const bool pawnChanged = (snap.localPawn != s_lastLocalPawn);
    s_lastLocalPawn = snap.localPawn;
    if (!snap.localAlive || snap.localPawn == 0 || pawnChanged) {
        if (g_lockedPawn) resetLock();
        g_lastTick = clock::now();
        return;
    }

    if (snap.players.empty()) {
        if (++g_stickyTicks > kStickyTicks) resetLock();
        g_lastTick = clock::now();
        return;
    }

    const auto now = clock::now();
    float dt = 0.016f;
    if (g_lastTick.time_since_epoch().count() != 0)
        dt = std::chrono::duration<float>(now - g_lastTick).count();
    g_lastTick = now;

    const int sw = overlay::g_overlay.width();
    const int sh = overlay::g_overlay.height();
    if (sw <= 0 || sh <= 0) return;
    const float cx = sw * 0.5f;
    const float cy = sh * 0.5f;

    const float fovDeg      = g_fov.load(std::memory_order_relaxed);
    const float fPersp      = 1.0f / std::tan(90.0f * M_PI_F / 360.0f);
    const float fovRadiusPx = (fovDeg * M_PI_F / 180.0f) * fPersp * (sw * 0.5f);

    const int menuHitbox = g_hitbox.load(std::memory_order_relaxed);
    const Choice menuChoice =
        (menuHitbox == HITBOX_RANDOM) ? Choice::Chest : menuToChoice(menuHitbox);

    int   bestIdx         = -1;
    float bestScore       = FLT_MAX;
    int   lockedIdx       = -1;
    float lockedDistPx    = FLT_MAX;
    int   centerSnapIdx   = -1;
    float centerSnapScore = FLT_MAX;

    const bool  visCheck       = g_visCheck.load(std::memory_order_relaxed);
    const bool  pawnOccCheck   = g_pawnOcclusion.load(std::memory_order_relaxed);
    const float pawnOccRadius  = g_pawnBlockerRadius.load(std::memory_order_relaxed);

    for (std::size_t i = 0; i < snap.players.size(); ++i) {
        const auto& p = snap.players[i];
        if (p.isLocal || p.pawn == 0)             continue;
        if (p.health <= 0 || p.health > 200)      continue;
        if (!p.bonesOk)                           continue;
        if (p.team == snap.localTeam)             continue;
        if (visCheck && !p.spotted)               continue;
        if (pawnOccCheck && raycast::blockedByOtherPawn(
                snap, p.pawn, snap.localEyePos,
                p.bones[cs2::schema::Bones::spine_2], pawnOccRadius)) continue;

        const Choice choice = (p.pawn == g_lockedPawn) ? g_lockedBone : menuChoice;
        const int boneIdx   = resolveBoneIndex(choice);
        if (boneIdx < 0 || boneIdx >= static_cast<int>(cs2::schema::kBoneBulkCount))
            continue;

        const math::VEC3& boneW = p.bones[boneIdx];
        const math::VEC3  rel { boneW.x - p.origin.x, boneW.y - p.origin.y, boneW.z - p.origin.z };
        if (rel.lengthSqr() > kBoneSanityRadius2) continue;

        math::VEC2 sp{};
        if (!math::worldToScreen(snap.viewMatrix, boneW,
                                  static_cast<float>(sw), static_cast<float>(sh), sp))
            continue;

        const float dx     = sp.x - cx;
        const float dy     = sp.y - cy;
        const float distPx = std::sqrt(dx * dx + dy * dy);
        if (distPx > fovRadiusPx) continue;

        const float score = distPx + static_cast<float>(p.health) * 0.001f;

        if (score < bestScore) {
            bestScore = score;
            bestIdx   = static_cast<int>(i);
        }
        if (p.pawn == g_lockedPawn) {
            lockedIdx    = static_cast<int>(i);
            lockedDistPx = distPx;
        }
        if (distPx <= kCenterLockPx && score < centerSnapScore) {
            centerSnapScore = score;
            centerSnapIdx   = static_cast<int>(i);
        }
    }

    int chosenIdx = -1;
    if (lockedIdx >= 0) {
        if (centerSnapIdx >= 0 && centerSnapIdx != lockedIdx &&
            lockedDistPx > kCenterLockPx) {
            chosenIdx = centerSnapIdx;
        } else {
            chosenIdx = lockedIdx;
        }
    } else {
        chosenIdx = (centerSnapIdx >= 0) ? centerSnapIdx : bestIdx;
    }

    if (chosenIdx < 0) {
        if (++g_stickyTicks > kStickyTicks) resetLock();
        return;
    }

    g_stickyTicks = 0;
    const auto& chosen = snap.players[chosenIdx];

    const std::uint64_t prevLockedPawn = g_lockedPawn;

    if (chosen.pawn != g_lockedPawn) {
        g_lockedPawn   = chosen.pawn;
        g_lockedBone   = (menuHitbox == HITBOX_RANDOM)
                            ? pickBoneRandom()
                            : menuToChoice(menuHitbox);
        g_boneRotateAt = now + std::chrono::milliseconds(nextRotateDelayMs());
        sigmadrift::reset();
    } else if (menuHitbox == HITBOX_RANDOM && now >= g_boneRotateAt) {
        g_lockedBone   = pickBoneRandom();
        g_boneRotateAt = now + std::chrono::milliseconds(nextRotateDelayMs());
    }

    const int finalBoneIdx = resolveBoneIndex(g_lockedBone);
    if (finalBoneIdx < 0 || finalBoneIdx >= static_cast<int>(cs2::schema::kBoneBulkCount))
        return;

    const bool       freshLock    = (chosen.pawn != prevLockedPawn);
    const bool       boneSwitched = (finalBoneIdx != g_prevBoneIdx);
    const bool       staleSnap    = (snap.stamp == g_prevSnapStamp);
    math::VEC3       rawBoneW     = chosen.bones[finalBoneIdx];

    // ─── EMA smoothing del bone world-space ───────────────────────────────
    // Alpha = peso al sample nuevo. 1.0 = raw (off), 0.7 default, 0.5 pesado.
    // Reset en lock/bone change para arrancar en el nuevo sample sin arrastre.
    const float sm = g_boneSmooth.load(std::memory_order_relaxed);
    if (sm < 0.999f) {
        if (freshLock || boneSwitched || !g_boneSmoothInit) {
            g_boneSmoothed   = rawBoneW;
            g_boneSmoothInit = true;
        } else if (!staleSnap) {
            g_boneSmoothed.x = sm * rawBoneW.x + (1.0f - sm) * g_boneSmoothed.x;
            g_boneSmoothed.y = sm * rawBoneW.y + (1.0f - sm) * g_boneSmoothed.y;
            g_boneSmoothed.z = sm * rawBoneW.z + (1.0f - sm) * g_boneSmoothed.z;
        }
        rawBoneW = g_boneSmoothed;
    }

    // ─── Velocity prediction (lead) ───────────────────────────────────────
    // Estimamos vel del bone en world-space entre tick previo y actual,
    // EMA-filteramos, clampeamos contra teleports/respawns, y pre-aimamos al
    // punto donde el bone va a estar en leadMs. Compensa snapshot staleness
    // + tick latency + render pipeline del juego.
    //
    // Guards:
    //  - freshLock    : nuevo pawn → no hay prev valido.
    //  - boneSwitched : Random rotamos bone → prev es de OTRO bone, delta nonsense.
    //  - staleSnap    : aim tick vs snapshot tick, a veces leemos 2 veces el
    //                   mismo frame; sample sale 0 y arrastra el EMA abajo.
    math::VEC3 boneW = rawBoneW;
    if (freshLock || boneSwitched || g_prevBoneTs.time_since_epoch().count() == 0) {
        g_boneVelFilt = math::VEC3{};
    } else if (!staleSnap) {
        const float bdt = std::chrono::duration<float>(now - g_prevBoneTs).count();
        if (bdt > 0.001f && bdt < 0.1f) {
            const math::VEC3 rawVel{
                (rawBoneW.x - g_prevBoneW.x) / bdt,
                (rawBoneW.y - g_prevBoneW.y) / bdt,
                (rawBoneW.z - g_prevBoneW.z) / bdt,
            };
            g_boneVelFilt.x = kBoneVelAlpha * rawVel.x + (1.0f - kBoneVelAlpha) * g_boneVelFilt.x;
            g_boneVelFilt.y = kBoneVelAlpha * rawVel.y + (1.0f - kBoneVelAlpha) * g_boneVelFilt.y;
            g_boneVelFilt.z = kBoneVelAlpha * rawVel.z + (1.0f - kBoneVelAlpha) * g_boneVelFilt.z;
            if (std::fabs(g_boneVelFilt.x) > kBoneVelMaxUps) g_boneVelFilt.x = 0.0f;
            if (std::fabs(g_boneVelFilt.y) > kBoneVelMaxUps) g_boneVelFilt.y = 0.0f;
            if (std::fabs(g_boneVelFilt.z) > kBoneVelMaxUps) g_boneVelFilt.z = 0.0f;
        }
    }
    // Aplicar lead usando la mejor estimacion actual (filtrada o cero).
    const float leadSec = g_leadMs.load(std::memory_order_relaxed) * 0.001f;
    boneW.x += g_boneVelFilt.x * leadSec;
    boneW.y += g_boneVelFilt.y * leadSec;
    boneW.z += g_boneVelFilt.z * leadSec;

    // Solo refrescamos prev si el snapshot es nuevo — si no, la proxima dt
    // seria contra el mismo bone que ya tenemos (0 movimiento = 0 vel).
    if (!staleSnap) {
        g_prevBoneW     = rawBoneW;
        g_prevBoneTs    = now;
        g_prevSnapStamp = snap.stamp;
    }
    g_prevBoneIdx = finalBoneIdx;

    math::VEC2 targetSp{};
    if (!math::worldToScreen(snap.viewMatrix, boneW,
                              static_cast<float>(sw), static_cast<float>(sh), targetSp))
        return;

    const float errX         = targetSp.x - cx;
    const float errY         = targetSp.y - cy;
    const float distToTarget = std::sqrt(errX * errX + errY * errY);

    if (freshLock) {
        g_lockStarted = now;
        g_flickArmed  = (distToTarget > kFlickDistPx);
    }

    const float speed  = g_speed.load(std::memory_order_relaxed);
    const float kpBase = 1.0f / (1.0f + speed * 1.5f);
    float       kpEff  = kpBase;
    if (g_flickArmed) {
        if (distToTarget <= kFlickExitPx) {
            g_flickArmed = false;
        } else {
            const auto ageMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - g_lockStarted).count();
            if (ageMs < kFlickFullMs) {
                kpEff = kFlickKp;
            } else if (ageMs < static_cast<long long>(kFlickFullMs) + kFlickFadeMs) {
                const float t = static_cast<float>(ageMs - kFlickFullMs) / kFlickFadeMs;
                kpEff = kFlickKp * (1.0f - t) + kpBase * t;
            } else {
                g_flickArmed = false;
            }
        }
    }

    // ─── PID: P + D ───────────────────────────────────────────────────────
    // D anticipa el cambio del error (velocidad del error) — critico contra
    // targets strafeando. Desactivado durante flick-tracking porque el salto
    // de error en los primeros 50ms generaria un spike que over-corrige.
    float dX = 0.0f, dY = 0.0f;
    if (g_prevErrValid && !freshLock && !g_flickArmed) {
        dX = errX - g_prevErrX;
        dY = errY - g_prevErrY;
    }
    g_prevErrX     = errX;
    g_prevErrY     = errY;
    g_prevErrValid = true;

    const float kd = g_kd.load(std::memory_order_relaxed);
    float moveX = errX * kpEff + dX * kd;
    float moveY = errY * kpEff + dY * kd;

    const float mag = std::sqrt(moveX * moveX + moveY * moveY);
    if (mag > kMaxMovePerFrame) {
        const float s = kMaxMovePerFrame / mag;
        moveX *= s;
        moveY *= s;
    }

    const float sens = g_sensitivity.load(std::memory_order_relaxed);
    moveX *= sens;
    moveY *= sens;

    int outDx = 0, outDy = 0;
    if (!sigmadrift::step(moveX, moveY, dt, outDx, outDy)) return;

    memory::g_process.moveMouse(outDx, outDy);
}

} // namespace aimbot

#include "grenades.hpp"

#include <chrono>
#include <cmath>
#include <deque>
#include <unordered_map>
#include <vector>

#include "../cs2/snapshot.hpp"
#include "../math/math.hpp"

namespace grenades {

namespace {

using clock = std::chrono::steady_clock;

struct TrailState {
    std::deque<math::VEC3> points;
    cs2::snap::GrenadeType type         = cs2::snap::GT_UNKNOWN;
    std::uint8_t           throwerTeam  = 0;
    bool                   thrownByLocal = false;
    bool                   hasDetonated = false;
    math::VEC3             detonationPos{};
    clock::time_point      lastSeen{};
};

std::unordered_map<std::uint64_t, TrailState> g_trails;
constexpr auto kTrailKeepMs = std::chrono::seconds(8);  // mantener trail post-desaparicion

COLORREF colorForType(cs2::snap::GrenadeType t) {
    using namespace cs2::snap;
    switch (t) {
        case GT_SMOKE:    return RGB( 90, 200, 240);
        case GT_HE:       return RGB(255,  80,  60);
        case GT_FLASH:    return RGB(240, 240, 255);
        case GT_MOLOTOV:  return RGB(255, 150,  40);
        case GT_DECOY:    return RGB(170, 170, 180);
        default:          return RGB(200, 200, 200);
    }
}

float aoeRadiusForType(cs2::snap::GrenadeType t) {
    using namespace cs2::snap;
    switch (t) {
        case GT_SMOKE:    return 144.0f;
        case GT_MOLOTOV:  return 150.0f;
        case GT_HE:       return 350.0f;
        default:          return 0.0f;
    }
}

// Pinta un circulo horizontal (ground plane) en world z=center.z alrededor
// del centro, proyectando N puntos via worldToScreen. Overhead chico.
void drawAoeCircle(const overlay::Context& ctx, const math::VMatrix& vm,
                   const math::VEC3& center, float radius, COLORREF col) {
    constexpr int kSegs = 24;
    constexpr float kTau = 6.28318530718f;

    math::VEC2 prev{};
    bool prevOk = false;
    for (int i = 0; i <= kSegs; ++i) {
        const float a = (static_cast<float>(i) / kSegs) * kTau;
        const math::VEC3 pt{
            center.x + std::cos(a) * radius,
            center.y + std::sin(a) * radius,
            center.z,
        };
        math::VEC2 sp{};
        const bool ok = math::worldToScreen(vm, pt,
                                             static_cast<float>(ctx.w),
                                             static_cast<float>(ctx.h), sp);
        if (ok && prevOk) {
            overlay::drawLine(ctx, prev.x, prev.y, sp.x, sp.y, col, 1.5f);
        }
        prev   = sp;
        prevOk = ok;
    }
}

} // namespace

void paint(const overlay::Context& ctx) {
    if (!g_enabled.load(std::memory_order_relaxed)) return;
    if (ctx.w <= 0 || ctx.h <= 0) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();
    const bool enemyOnly = g_showEnemyOnly.load(std::memory_order_relaxed);
    const bool showAoe   = g_showAoe.load(std::memory_order_relaxed);
    const int  maxTrail  = std::max(4, g_trailLength.load(std::memory_order_relaxed));
    const auto now       = clock::now();

    // 1. Update / insert trails con el snapshot actual.
    for (const auto& g : snap.grenades) {
        if (enemyOnly && (g.throwerTeam == snap.localTeam || g.thrownByLocal)) continue;

        auto& t = g_trails[g.entity];
        t.type          = g.type;
        t.throwerTeam   = g.throwerTeam;
        t.thrownByLocal = g.thrownByLocal;
        t.hasDetonated  = g.hasDetonated;
        t.detonationPos = g.detonationPos;
        t.lastSeen      = now;

        // Agregar point si se movio N unidades vs el ultimo (dedup posiciones
        // repetidas cuando la grenade esta estatica).
        const bool addPoint = t.points.empty() ||
            (g.origin - t.points.back()).lengthSqr() > 4.0f;  // > 2u de delta
        if (addPoint) {
            t.points.push_back(g.origin);
            while (static_cast<int>(t.points.size()) > maxTrail) t.points.pop_front();
        }
    }

    // 2. Draw todos los trails vivos (incluyendo expirados recientes).
    for (auto it = g_trails.begin(); it != g_trails.end(); ) {
        auto& t = it->second;
        if (now - t.lastSeen > kTrailKeepMs) {
            it = g_trails.erase(it);
            continue;
        }

        const COLORREF col = colorForType(t.type);

        // Trail: lineas conectando puntos via worldToScreen.
        math::VEC2 prev{};
        bool prevOk = false;
        for (const auto& p3 : t.points) {
            math::VEC2 sp{};
            const bool ok = math::worldToScreen(snap.viewMatrix, p3,
                                                 static_cast<float>(ctx.w),
                                                 static_cast<float>(ctx.h), sp);
            if (ok && prevOk) {
                overlay::drawLine(ctx, prev.x, prev.y, sp.x, sp.y, col, 1.8f);
            }
            prev   = sp;
            prevOk = ok;
        }

        // Dot en current (last) position.
        if (!t.points.empty()) {
            math::VEC2 head{};
            if (math::worldToScreen(snap.viewMatrix, t.points.back(),
                                     static_cast<float>(ctx.w),
                                     static_cast<float>(ctx.h), head)) {
                overlay::drawCircle(ctx, head.x, head.y, 4.0f, RGB(0,0,0), 2.5f);
                overlay::drawCircle(ctx, head.x, head.y, 3.0f, col,        2.0f);
            }
        }

        // AOE circle al detonar (smoke / molly / HE post-detonation).
        if (showAoe && t.hasDetonated) {
            const float r = aoeRadiusForType(t.type);
            if (r > 0.0f) {
                const math::VEC3& c = (t.type == cs2::snap::GT_SMOKE)
                    ? t.detonationPos
                    : (t.points.empty() ? math::VEC3{} : t.points.back());
                drawAoeCircle(ctx, snap.viewMatrix, c, r, col);
            }
        }

        ++it;
    }
}

} // namespace grenades

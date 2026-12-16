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

constexpr float kPi            = 3.14159265358979323846f;
constexpr float kDeg2Rad       = kPi / 180.0f;
constexpr float kGravity       = 800.0f;   // u/s^2 Source engines
constexpr float kThrowForward  = 405.0f;   // u/s full throw forward
constexpr float kThrowUp       = 155.0f;   // u/s full throw up component
constexpr float kPreviewDt     = 1.0f / 64.0f;  // 64Hz = server tick
constexpr int   kPreviewSteps  = 192;      // ~3 segundos de sim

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

std::size_t computePreviewPath(const math::VEC3& startPos,
                               float pitchDeg, float yawDeg,
                               std::vector<math::VEC3>& outPoints) {
    outPoints.clear();
    outPoints.reserve(kPreviewSteps);

    const float pitchRad = pitchDeg * kDeg2Rad;
    const float yawRad   = yawDeg   * kDeg2Rad;
    const float cp = std::cos(pitchRad);
    const math::VEC3 fwd{
        cp * std::cos(yawRad),
        cp * std::sin(yawRad),
        -std::sin(pitchRad),
    };
    math::VEC3 vel{
        fwd.x * kThrowForward,
        fwd.y * kThrowForward,
        fwd.z * kThrowForward + kThrowUp,
    };
    math::VEC3 pos = startPos;

    for (int step = 0; step < kPreviewSteps; ++step) {
        vel.z -= kGravity * kPreviewDt;
        pos.x += vel.x * kPreviewDt;
        pos.y += vel.y * kPreviewDt;
        pos.z += vel.z * kPreviewDt;
        outPoints.push_back(pos);
        if (pos.z < startPos.z - 500.0f) break;   // approximation al "piso"
    }
    return outPoints.size();
}

namespace {

void paintPreview(const overlay::Context& ctx, const cs2::snap::Frame& snap) {
    if (!g_preview.load(std::memory_order_relaxed)) return;
    if (snap.localHeldGrenade == cs2::snap::GT_UNKNOWN) return;
    if (snap.localEyePos.x == 0.0f && snap.localEyePos.y == 0.0f &&
        snap.localEyePos.z == 0.0f) return;

    std::vector<math::VEC3> pts;
    computePreviewPath(snap.localEyePos, snap.localPitchDeg, snap.localYawDeg, pts);

    const COLORREF col = colorForType(snap.localHeldGrenade);
    const float fsw = static_cast<float>(ctx.w);
    const float fsh = static_cast<float>(ctx.h);

    // Linea discontinua simulada: solo segmentos pares.
    math::VEC2 prev{};
    bool prevOk  = false;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        math::VEC2 sp{};
        const bool ok = math::worldToScreen(snap.viewMatrix, pts[i], fsw, fsh, sp);
        if (ok && prevOk && (i % 2 == 0)) {
            overlay::drawLine(ctx, prev.x, prev.y, sp.x, sp.y, col, 1.2f);
        }
        prev   = sp;
        prevOk = ok;
    }
    if (prevOk) {
        overlay::drawCircle(ctx, prev.x, prev.y, 5.0f, RGB(0,0,0), 2.0f);
        overlay::drawCircle(ctx, prev.x, prev.y, 3.5f, col,        1.5f);
    }
}

} // namespace

void paint(const overlay::Context& ctx) {
    if (!g_enabled.load(std::memory_order_relaxed)) return;
    if (ctx.w <= 0 || ctx.h <= 0) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();

    // Preview pre-throw (parabola sin collision).
    paintPreview(ctx, snap);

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

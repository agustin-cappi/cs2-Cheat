#include "radar.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <vector>

#include "../cs2/snapshot.hpp"
#include "../cs2/schema.hpp"
#include "../esp/esp.hpp"   // reuso g_teamCheck para esconder aliados
#include "../grenades/grenades.hpp"  // trails de projectiles live + preview parabolic

namespace radar {

namespace {

constexpr float kMargin     = 20.0f;    // separacion del borde de la pantalla
constexpr float kDotRadius  = 4.0f;
constexpr float kBorderPx   = 1.5f;
constexpr float kPi         = 3.14159265358979323846f;

inline float degToRad(float d) { return d * (kPi / 180.0f); }

COLORREF colorForTeam(std::uint8_t team, std::uint8_t localTeam) {
    if (team == localTeam)                 return RGB(80, 220, 120);  // aliado verde
    if (team == cs2::schema::TEAM_T)       return RGB(255, 200, 60);  // T amarillo
    if (team == cs2::schema::TEAM_CT)      return RGB(90, 175, 255);  // CT azul
    return RGB(220, 70, 70);                                          // fallback rojo
}

// (dx, dy) en coord mundo → coord local del radar (0,0 en centro del radar,
// +Y arriba). Si rotate=true, la "forward" del local queda apuntando arriba.
// Yaw convention Source 2: 0 = +X (east), 90 = +Y (north), CCW positivo.
// Para que "forward" apunte a +Y del radar, hay que rotar los deltas por
// -(yaw - 90) grados.
void worldDeltaToRadar(float dx, float dy, float yawDeg, bool rotate,
                       float& outX, float& outY) {
    if (!rotate) {
        outX = dx;
        outY = dy;
        return;
    }
    const float a = degToRad(90.0f - yawDeg);
    const float ca = std::cos(a);
    const float sa = std::sin(a);
    outX = ca * dx - sa * dy;
    outY = sa * dx + ca * dy;
}

} // namespace

void paint(const overlay::Context& ctx) {
    if (!g_enabled.load(std::memory_order_relaxed)) return;
    if (ctx.w <= 0 || ctx.h <= 0) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();

    const int   size     = std::max(120, g_size.load(std::memory_order_relaxed));
    const float range    = std::max(300.0f, g_range.load(std::memory_order_relaxed));
    const bool  rotate   = g_rotate.load(std::memory_order_relaxed);
    const bool  teamChk  = esp::g_teamCheck.load(std::memory_order_relaxed);

    const float sizeF = static_cast<float>(size);
    const float halfF = sizeF * 0.5f;
    const float scale = halfF / range;

    // Top-right corner.
    const float x0 = static_cast<float>(ctx.w) - sizeF - kMargin;
    const float y0 = kMargin;
    const float cx = x0 + halfF;
    const float cy = y0 + halfF;

    // ─── Fondo + borde cyberpunk ──────────────────────────────────────────
    overlay::drawFilledRect(ctx, x0, y0, sizeF, sizeF, RGB(10, 10, 15));
    // Glow externo (linea gruesa amarilla tenue)
    overlay::drawRect(ctx, x0 - 1.0f, y0 - 1.0f, sizeF + 2.0f, sizeF + 2.0f,
                      RGB(252, 238, 10), kBorderPx);
    // Cruz central tenue
    overlay::drawLine(ctx, x0, cy, x0 + sizeF, cy, RGB(42, 42, 58), 1.0f);
    overlay::drawLine(ctx, cx, y0, cx, y0 + sizeF, RGB(42, 42, 58), 1.0f);

    // Label range en esquina
    wchar_t rangeLabel[32];
    std::swprintf(rangeLabel, 32, L"%.0fu", range);
    overlay::drawText(ctx, x0 + 6.0f, y0 + 4.0f, rangeLabel, RGB(100, 100, 130), false);

    // ─── Player local (cono o dot) ────────────────────────────────────────
    // Si rotate=true, forward siempre arriba → dibujamos un triangulito fijo
    // apuntando a -Y. Si rotate=false, la rotamos segun yaw.
    const float yaw = snap.localYawDeg;
    const float triSize = 7.0f;
    float ax, ay, bx, by, apex_x, apex_y;
    if (rotate) {
        apex_x = cx;              apex_y = cy - triSize;          // adelante arriba
        ax     = cx - triSize*0.6f; ay   = cy + triSize*0.6f;
        bx     = cx + triSize*0.6f; by   = cy + triSize*0.6f;
    } else {
        const float a = degToRad(90.0f - yaw);
        const float ca = std::cos(a), sa = std::sin(a);
        auto rot = [&](float lx, float ly, float& ox, float& oy) {
            ox = cx + (ca * lx - sa * ly);
            oy = cy - (sa * lx + ca * ly);
        };
        rot(0.0f,          triSize,           apex_x, apex_y);
        rot(-triSize*0.6f, -triSize*0.6f,     ax, ay);
        rot( triSize*0.6f, -triSize*0.6f,     bx, by);
    }
    overlay::drawLine(ctx, apex_x, apex_y, ax, ay, RGB(252, 238, 10), 2.0f);
    overlay::drawLine(ctx, apex_x, apex_y, bx, by, RGB(252, 238, 10), 2.0f);
    overlay::drawLine(ctx, ax, ay, bx, by, RGB(252, 238, 10), 2.0f);

    // ─── Dots de players ──────────────────────────────────────────────────
    if (!snap.localPawn) return;  // sin local no hay delta valida

    const math::VEC3& local = snap.localOrigin;

    for (const auto& p : snap.players) {
        if (p.isLocal || p.pawn == 0)      continue;
        if (p.health <= 0 || p.dormant)    continue;
        if (teamChk && p.team == snap.localTeam) continue;

        const float dx = p.origin.x - local.x;
        const float dy = p.origin.y - local.y;

        float rx, ry;
        worldDeltaToRadar(dx, dy, yaw, rotate, rx, ry);

        // Escalar a px del radar
        float px = cx + rx * scale;
        float py = cy - ry * scale;   // y screen crece hacia abajo

        // Clamp al borde: si esta fuera de rango, marcar en el borde con dot
        // chico; adentro, dot normal.
        bool offRange = false;
        if (px < x0 + kDotRadius) { px = x0 + kDotRadius; offRange = true; }
        if (px > x0 + sizeF - kDotRadius) { px = x0 + sizeF - kDotRadius; offRange = true; }
        if (py < y0 + kDotRadius) { py = y0 + kDotRadius; offRange = true; }
        if (py > y0 + sizeF - kDotRadius) { py = y0 + sizeF - kDotRadius; offRange = true; }

        const COLORREF col = colorForTeam(p.team, snap.localTeam);
        const float    r   = offRange ? kDotRadius * 0.6f : kDotRadius;
        overlay::drawCircle(ctx, px, py, r + 1.0f, RGB(0, 0, 0), 2.0f); // halo negro
        overlay::drawCircle(ctx, px, py, r,        col,         2.0f);

        // Indicador de altura relativa: pequeña flecha ^ si el enemy esta mas
        // arriba (dz > 150u), v si esta mas abajo. Z en world no se rota con
        // el yaw (solo XY).
        const float dz = p.origin.z - local.z;
        if (std::fabs(dz) > 150.0f) {
            const bool up = dz > 0.0f;
            const float ay2 = up ? (py - 4.0f) : (py + 4.0f);
            const float by2 = up ? (py - 8.0f) : (py + 8.0f);
            overlay::drawLine(ctx, px - 3.0f, ay2, px, by2, col, 1.5f);
            overlay::drawLine(ctx, px + 3.0f, ay2, px, by2, col, 1.5f);
        }
    }

    // ─── Grenades: trails live + preview parabolic ────────────────────────
    // Helper para convertir world XY a radar px con clamp.
    auto worldToRadar = [&](float wx, float wy, float& px, float& py) -> bool {
        const float dx = wx - local.x;
        const float dy = wy - local.y;
        float rx, ry;
        worldDeltaToRadar(dx, dy, yaw, rotate, rx, ry);
        px = cx + rx * scale;
        py = cy - ry * scale;
        return (px >= x0 && px <= x0 + sizeF && py >= y0 && py <= y0 + sizeF);
    };
    auto colorForGrenade = [](cs2::snap::GrenadeType t) -> COLORREF {
        using namespace cs2::snap;
        switch (t) {
            case GT_SMOKE:   return RGB( 90, 200, 240);
            case GT_HE:      return RGB(255,  80,  60);
            case GT_FLASH:   return RGB(240, 240, 255);
            case GT_MOLOTOV: return RGB(255, 150,  40);
            case GT_DECOY:   return RGB(170, 170, 180);
            default:         return RGB(200, 200, 200);
        }
    };

    // Live grenades: dot por posicion actual.
    for (const auto& g : snap.grenades) {
        float px, py;
        const bool inside = worldToRadar(g.origin.x, g.origin.y, px, py);
        if (!inside) continue;
        const COLORREF gcol = colorForGrenade(g.type);
        overlay::drawCircle(ctx, px, py, 3.5f, RGB(0,0,0), 2.0f);
        overlay::drawCircle(ctx, px, py, 2.5f, gcol,       1.5f);
    }

    // Preview parabolic del throw pre-tiro — desactivado hasta que tengamos
    // world collision real (sin eso diverge en todos los throws con bounces).
    // Los dots de las live grenades (arriba) siguen activos — eso SI funciona
    // bien en el top-down y es la info util real.
}

} // namespace radar

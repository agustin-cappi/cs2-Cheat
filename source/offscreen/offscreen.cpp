#include "offscreen.hpp"

#include <algorithm>
#include <cmath>

#include "../cs2/snapshot.hpp"
#include "../cs2/schema.hpp"
#include "../esp/esp.hpp"   // reuso g_teamCheck

namespace offscreen {

namespace {

constexpr float kPi = 3.14159265358979323846f;

COLORREF colorForTeam(std::uint8_t team, std::uint8_t localTeam) {
    if (team == localTeam)            return RGB(80, 220, 120);
    if (team == cs2::schema::TEAM_T)  return RGB(255, 200, 60);
    if (team == cs2::schema::TEAM_CT) return RGB(90, 175, 255);
    return RGB(220, 70, 70);
}

// Angulo radianes en espacio de pantalla:
//   0    = arriba (enemy al frente)
//   pi/2 = derecha
//   pi   = abajo (detras)
// Rotamos el delta XY por -(yaw - 90) para que "forward" del local quede en +Y,
// luego atan2 convierte a angulo con 0=arriba y rotacion CW.
float angleToEnemy(float dx, float dy, float yawDeg) {
    const float a = (90.0f - yawDeg) * (kPi / 180.0f);
    const float ca = std::cos(a), sa = std::sin(a);
    const float rx = ca * dx - sa * dy;
    const float ry = sa * dx + ca * dy;
    // angulo pantalla con 0=up
    return std::atan2(rx, ry);
}

// Dado un angulo screen (0=up, CW) y un rect [0, w] x [0, h], devuelve el
// punto donde el ray desde el center cruza el rect (con padding desde el borde).
void edgePoint(float angle, float cx, float cy, float halfW, float halfH,
               float& outX, float& outY) {
    const float dx = std::sin(angle);
    const float dy = -std::cos(angle);  // screen Y invertida
    // Calcular factor de escala t tal que |dx*t| == halfW o |dy*t| == halfH,
    // el que se alcance primero.
    const float tx = (dx == 0.0f) ? 1e9f : halfW / std::fabs(dx);
    const float ty = (dy == 0.0f) ? 1e9f : halfH / std::fabs(dy);
    const float t  = std::min(tx, ty);
    outX = cx + dx * t;
    outY = cy + dy * t;
}

void drawArrow(const overlay::Context& ctx, float cx, float cy, float angle,
               float size, COLORREF col) {
    // Triangulo isoceles con tip apuntando en dir `angle` (0=up).
    const float dx   = std::sin(angle);
    const float dy   = -std::cos(angle);
    const float perpX = -dy;
    const float perpY = dx;

    const float tipX = cx + dx * size;
    const float tipY = cy + dy * size;

    const float baseX = cx - dx * size * 0.4f;
    const float baseY = cy - dy * size * 0.4f;
    const float halfBase = size * 0.6f;

    const float lX = baseX + perpX * halfBase;
    const float lY = baseY + perpY * halfBase;
    const float rX = baseX - perpX * halfBase;
    const float rY = baseY - perpY * halfBase;

    // Halo negro para legibilidad
    overlay::drawLine(ctx, tipX, tipY, lX, lY, RGB(0,0,0), 3.5f);
    overlay::drawLine(ctx, tipX, tipY, rX, rY, RGB(0,0,0), 3.5f);
    overlay::drawLine(ctx, lX, lY, rX, rY, RGB(0,0,0), 3.5f);
    // Color team
    overlay::drawLine(ctx, tipX, tipY, lX, lY, col, 2.0f);
    overlay::drawLine(ctx, tipX, tipY, rX, rY, col, 2.0f);
    overlay::drawLine(ctx, lX, lY, rX, rY, col, 2.0f);
}

} // namespace

void paint(const overlay::Context& ctx) {
    if (!g_enabled.load(std::memory_order_relaxed)) return;
    if (ctx.w <= 0 || ctx.h <= 0) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();
    if (!snap.localPawn) return;

    const float sw   = static_cast<float>(ctx.w);
    const float sh   = static_cast<float>(ctx.h);
    const float cx   = sw * 0.5f;
    const float cy   = sh * 0.5f;
    const float pad  = g_edgePadding.load(std::memory_order_relaxed);
    const float halfW = cx - pad;
    const float halfH = cy - pad;
    const float size  = g_arrowSize.load(std::memory_order_relaxed);
    const bool  teamChk = esp::g_teamCheck.load(std::memory_order_relaxed);

    for (const auto& p : snap.players) {
        if (p.isLocal || p.pawn == 0)         continue;
        if (p.health <= 0 || p.dormant)       continue;
        if (teamChk && p.team == snap.localTeam) continue;
        if (!p.bonesOk)                        continue;

        // Chequeo on-screen con el bone chest (centro del cuerpo). Si w2s
        // succeeds y cae dentro del rect visible, el ESP lo cubre — skip.
        using namespace cs2::schema::Bones;
        math::VEC2 sp{};
        const bool onScreen = math::worldToScreen(snap.viewMatrix, p.bones[spine_2],
                                                   sw, sh, sp) &&
                              sp.x > 0.0f && sp.x < sw && sp.y > 0.0f && sp.y < sh;
        if (onScreen) continue;

        const float dx = p.origin.x - snap.localOrigin.x;
        const float dy = p.origin.y - snap.localOrigin.y;
        if (dx == 0.0f && dy == 0.0f) continue;

        const float angle = angleToEnemy(dx, dy, snap.localYawDeg);
        float ex, ey;
        edgePoint(angle, cx, cy, halfW, halfH, ex, ey);

        drawArrow(ctx, ex, ey, angle, size, colorForTeam(p.team, snap.localTeam));
    }
}

} // namespace offscreen

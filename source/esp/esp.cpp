#include "esp.hpp"

#include <cstdio>
#include <string>

#include "../aimbot/aimbot.hpp"
#include "../cs2/snapshot.hpp"
#include "../cs2/schema.hpp"
#include "../math/math.hpp"

namespace esp {

namespace {

constexpr float kHeadZOffset   = 72.0f;
constexpr float kFeetZOffset   = 0.0f;
constexpr float kBoxWidthScale = 0.5f;

COLORREF colorForTeam(std::uint8_t team, std::uint8_t localTeam) {
    if (team == localTeam)                    return RGB(80, 190, 255);   // aliado azul claro
    if (team == cs2::schema::TEAM_CT)         return RGB(90, 165, 255);   // CT azul
    if (team == cs2::schema::TEAM_T)          return RGB(255, 190, 50);   // T amarillo
    return RGB(255, 255, 255);
}

COLORREF colorForHp(std::int32_t hp, std::int32_t maxHp) {
    const float t = hp / static_cast<float>(maxHp > 0 ? maxHp : 100);
    if (t > 0.6f) return RGB(76, 230, 76);
    if (t > 0.3f) return RGB(255, 230, 50);
    return RGB(255, 76, 76);
}

std::wstring widen(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

void paintHeartbeat(const overlay::Context& ctx, const cs2::snap::Frame& snap) {
    unsigned bonesOk = 0;
    for (const auto& p : snap.players) if (p.bonesOk) ++bonesOk;

    const char* hitboxName = "Random";
    switch (aimbot::g_hitbox.load(std::memory_order_relaxed)) {
        case aimbot::HITBOX_HEAD:   hitboxName = "Head";   break;
        case aimbot::HITBOX_CHEST:  hitboxName = "Chest";  break;
        case aimbot::HITBOX_PELVIS: hitboxName = "Pelvis"; break;
        default:                    hitboxName = "Random"; break;
    }

    char buf[320];
    std::snprintf(buf, sizeof(buf),
                   "CS2 ESP | players %zu | enemies %u | bones %u/%zu   ::  AIM %s | key %s | hbx %s",
                   snap.players.size(), snap.enemies, bonesOk, snap.players.size(),
                   aimbot::g_enabled.load() ? "ON" : "off",
                   aimbot::aimKeyName(),
                   hitboxName);
    const std::wstring w = widen(buf);
    overlay::drawText(ctx, 12.0f, 12.0f, w.c_str(), RGB(255, 255, 255), true);
}

bool projectBone(const overlay::Context& ctx, const math::VMatrix& vm,
                 const math::VEC3& world, math::VEC2& out) {
    if (!math::worldToScreen(vm, world,
                             static_cast<float>(ctx.w),
                             static_cast<float>(ctx.h),
                             out)) return false;
    // Margin generoso — un bone casi fuera de pantalla puede ser extremo de linea.
    const float mx = ctx.w * 1.5f;
    const float my = ctx.h * 1.5f;
    if (out.x < -mx || out.x > ctx.w + mx) return false;
    if (out.y < -my || out.y > ctx.h + my) return false;
    return true;
}

// Pairs del esqueleto humano CS2 — indices validados contra memoria live.
struct BonePair { int a; int b; };
constexpr BonePair kSkeletonPairs[] = {
    // spine
    {cs2::schema::Bones::head,       cs2::schema::Bones::neck},
    {cs2::schema::Bones::neck,       cs2::schema::Bones::spine_3},
    {cs2::schema::Bones::spine_3,    cs2::schema::Bones::spine_2},
    {cs2::schema::Bones::spine_2,    cs2::schema::Bones::spine_1},
    {cs2::schema::Bones::spine_1,    cs2::schema::Bones::pelvis},
    // brazo derecho
    {cs2::schema::Bones::neck,       cs2::schema::Bones::r_clavicle},
    {cs2::schema::Bones::r_clavicle, cs2::schema::Bones::r_upperarm},
    {cs2::schema::Bones::r_upperarm, cs2::schema::Bones::r_forearm},
    {cs2::schema::Bones::r_forearm,  cs2::schema::Bones::r_hand},
    // brazo izquierdo
    {cs2::schema::Bones::neck,       cs2::schema::Bones::l_clavicle},
    {cs2::schema::Bones::l_clavicle, cs2::schema::Bones::l_upperarm},
    {cs2::schema::Bones::l_upperarm, cs2::schema::Bones::l_forearm},
    {cs2::schema::Bones::l_forearm,  cs2::schema::Bones::l_hand},
    // pierna derecha
    {cs2::schema::Bones::pelvis,     cs2::schema::Bones::r_hip},
    {cs2::schema::Bones::r_hip,      cs2::schema::Bones::r_knee},
    {cs2::schema::Bones::r_knee,     cs2::schema::Bones::r_foot},
    // pierna izquierda
    {cs2::schema::Bones::pelvis,     cs2::schema::Bones::l_hip},
    {cs2::schema::Bones::l_hip,      cs2::schema::Bones::l_knee},
    {cs2::schema::Bones::l_knee,     cs2::schema::Bones::l_foot},
};

void drawSkeleton(const overlay::Context& ctx, const cs2::snap::Player& p,
                  const math::VMatrix& vm, COLORREF col) {
    if (!p.bonesOk) return;
    for (const auto& pair : kSkeletonPairs) {
        const auto& ba = p.bones[pair.a];
        const auto& bb = p.bones[pair.b];
        if (ba.x == 0.0f && ba.y == 0.0f && ba.z == 0.0f) continue;
        if (bb.x == 0.0f && bb.y == 0.0f && bb.z == 0.0f) continue;
        math::VEC2 pa, pb;
        if (!projectBone(ctx, vm, ba, pa)) continue;
        if (!projectBone(ctx, vm, bb, pb)) continue;
        overlay::drawLine(ctx, pa.x, pa.y, pb.x, pb.y, col, 1.5f);
    }
}

void drawBoneDots(const overlay::Context& ctx, const cs2::snap::Player& p,
                  const math::VMatrix& vm) {
    if (!p.bonesOk) return;
    // Solo los primeros 32 bones — suficiente para identificar los indices del
    // humanoid. Cada dot numerado en amarillo.
    for (int i = 0; i < 32; ++i) {
        const auto& b = p.bones[i];
        if (b.x == 0.0f && b.y == 0.0f && b.z == 0.0f) continue;
        math::VEC2 scr;
        if (!projectBone(ctx, vm, b, scr)) continue;
        overlay::drawFilledRect(ctx, scr.x - 1.5f, scr.y - 1.5f, 3.0f, 3.0f, RGB(255, 230, 0));
        wchar_t lbl[8];
        swprintf(lbl, 8, L"%d", i);
        overlay::drawText(ctx, scr.x + 3.0f, scr.y - 6.0f, lbl, RGB(255, 230, 0), false);
    }
}

} // namespace

void paint(const overlay::Context& ctx) {
    if (!g_enabled.load(std::memory_order_relaxed)) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();
    paintHeartbeat(ctx, snap);

    if (snap.players.empty()) return;

    const bool teamCheck = g_teamCheck.load(std::memory_order_relaxed);
    const float screenW  = static_cast<float>(ctx.w);
    const float screenH  = static_cast<float>(ctx.h);

    for (const auto& p : snap.players) {
        if (p.isLocal) continue;
        if (teamCheck && p.team == snap.localTeam) continue;

        math::VEC2 headScr, feetScr;
        const math::VEC3 head{p.origin.x, p.origin.y, p.origin.z + kHeadZOffset};
        const math::VEC3 feet{p.origin.x, p.origin.y, p.origin.z + kFeetZOffset};

        if (!math::worldToScreen(snap.viewMatrix, head, screenW, screenH, headScr)) continue;
        if (!math::worldToScreen(snap.viewMatrix, feet, screenW, screenH, feetScr)) continue;

        const float height = feetScr.y - headScr.y;
        if (height < 10.0f || height > screenH) continue;

        const float width  = height * kBoxWidthScale;
        const float cx     = (headScr.x + feetScr.x) * 0.5f;
        const float left   = cx - width * 0.5f;
        const float top    = headScr.y;
        const COLORREF col = colorForTeam(p.team, snap.localTeam);

        if (g_drawBoxes.load(std::memory_order_relaxed)) {
            overlay::drawRect(ctx, left - 0.5f, top - 0.5f, width + 1.0f, height + 1.0f,
                              RGB(0, 0, 0), 2.0f);
            overlay::drawRect(ctx, left, top, width, height, col, 1.3f);
        }

        if (g_drawHpBar.load(std::memory_order_relaxed)) {
            const float barW     = 3.0f;
            const float barLeft  = left - barW - 3.0f;
            const float hpRatio  = math::clamp(
                p.health / static_cast<float>(p.maxHealth > 0 ? p.maxHealth : 100), 0.0f, 1.0f);
            overlay::drawFilledRect(ctx, barLeft - 0.5f, top - 0.5f, barW + 1.0f, height + 1.0f,
                                    RGB(0, 0, 0));
            overlay::drawFilledRect(ctx, barLeft, top + (1.0f - hpRatio) * height, barW,
                                    hpRatio * height, colorForHp(p.health, p.maxHealth));
        }

        if (g_drawName.load(std::memory_order_relaxed) && !p.name.empty()) {
            const std::wstring wname = widen(p.name);
            overlay::drawText(ctx, left, top - 16.0f, wname.c_str(), RGB(255, 255, 255), false);
        }

        if (g_drawSnaplines.load(std::memory_order_relaxed)) {
            overlay::drawLine(ctx, screenW * 0.5f, screenH, cx, top + height,
                              col, 1.0f);
        }

        if (g_drawBones.load(std::memory_order_relaxed)) {
            drawSkeleton(ctx, p, snap.viewMatrix, col);
        }

        if (g_drawBoneDots.load(std::memory_order_relaxed)) {
            drawBoneDots(ctx, p, snap.viewMatrix);
        }
    }
}

} // namespace esp

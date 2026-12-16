#include "raycast.hpp"

#include <algorithm>

#include "../cs2/schema.hpp"

namespace raycast {

namespace {

// Distancia entre punto `p` y segmento `a`→`b`. Projección ortogonal clampeada
// a [0, 1] para quedarnos dentro del segmento.
float distPointToSegmentSqr(const math::VEC3& p,
                            const math::VEC3& a,
                            const math::VEC3& b) {
    const math::VEC3 ab = b - a;
    const float      ab2 = ab.dot(ab);
    if (ab2 < 1e-6f) {
        const math::VEC3 d = p - a;
        return d.dot(d);
    }
    const math::VEC3 ap = p - a;
    float t = ap.dot(ab) / ab2;
    t = std::clamp(t, 0.0f, 1.0f);
    const math::VEC3 closest = a + ab * t;
    const math::VEC3 d       = p - closest;
    return d.dot(d);
}

} // namespace

bool blockedByOtherPawn(const cs2::snap::Frame& snap,
                        std::uint64_t ignorePawn,
                        const math::VEC3& start,
                        const math::VEC3& end,
                        float radius) {
    const float r2 = radius * radius;

    // Early out si el segmento es degenerado.
    const math::VEC3 seg = end - start;
    if (seg.dot(seg) < 1.0f) return false;

    for (const auto& p : snap.players) {
        if (p.isLocal || p.pawn == 0)         continue;
        if (p.pawn == ignorePawn)             continue;
        if (p.health <= 0 || p.dormant)       continue;
        if (p.team == snap.localTeam)         continue;  // teammate no bloquea
        if (!p.bonesOk)                       continue;

        // Centro de masa aprox del blocker: spine_2 (bone 3). Mas estable que
        // origin (en el suelo) para rays que van horizontales al torso/head.
        const math::VEC3& center = p.bones[cs2::schema::Bones::spine_2];

        if (distPointToSegmentSqr(center, start, end) < r2) return true;
    }
    return false;
}

} // namespace raycast

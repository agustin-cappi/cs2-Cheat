#include "grenade_prediction.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "../cs2/entities.hpp"
#include "../cs2/schema.hpp"
#include "../cs2/snapshot.hpp"
#include "../debug/debug.hpp"
#include "../math/math.hpp"
#include "../memory/process.hpp"
#include "../vischeck/vischeck.hpp"

#include <cstdio>

namespace grenade_prediction {

namespace {

// Constantes fisicas CS2 — estas son las que usa el engine de Valve para
// granadas y las que replican los throw-line scripts conocidos de la escena.
// gravity scale 0.4 significa que las granadas caen al 40% de la gravity del
// mapa (ejemplo: 320 u/s² con sv_gravity 800).
constexpr float kTickInterval  = 1.0f / 64.0f;
constexpr float kGravityScale  = 0.4f;
constexpr float kElasticity    = 0.45f;
constexpr int   kMaxTicks      = 1024;
constexpr int   kTicksPerPoint = 4;
constexpr int   kMaxBounces    = 20;

constexpr float kThrowVelocity = 750.0f;   // base velocity del weapon_* (same para todas las nades)
constexpr float kHandOffset    = 16.0f;    // u — cuan adelante del eye se spawnea la granada
constexpr float kHandCheckRay  = 22.0f;    // u — distancia que chequeamos para pared pegada

constexpr float kPi      = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;

enum class Kind : std::uint8_t { HE, Flash, Smoke, Molotov, Decoy, Unknown };

struct Point {
    math::VEC3 pos{};
    bool       isBounce = false;
};

struct Trajectory {
    std::vector<Point> points;
    math::VEC3         endPos{};
    int                endTick = -1;
    bool               valid   = false;
};

Kind kindFromItemIdx(std::uint16_t idx) {
    using namespace cs2::schema::ItemDefIdx;
    switch (idx) {
        case HEGrenade:    return Kind::HE;
        case Flashbang:    return Kind::Flash;
        case SmokeGrenade: return Kind::Smoke;
        case Molotov:      return Kind::Molotov;
        case Incendiary:   return Kind::Molotov;
        case Decoy:        return Kind::Decoy;
        default:           return Kind::Unknown;
    }
}

COLORREF colorFor(Kind k) {
    switch (k) {
        case Kind::HE:      return RGB(255,  80,  80);
        case Kind::Flash:   return RGB(255, 255, 100);
        case Kind::Smoke:   return RGB(100, 200, 255);
        case Kind::Molotov: return RGB(255, 140,   0);
        case Kind::Decoy:   return RGB(180, 180, 180);
        default:            return RGB(255, 255, 255);
    }
}

// Lee el weapon entity ptr desde el pawn usando el chain
// pawn → m_pWeaponServices → m_hActiveWeapon → resolve.
std::uint64_t resolveActiveWeapon(std::uint64_t pawn) {
    if (!pawn) return 0;
    const std::uint64_t wpnSvc = memory::g_process.read<std::uint64_t>(
        pawn + cs2::schema::CCSPlayerPawn::m_pWeaponServices);
    if (!wpnSvc) return 0;
    const std::uint32_t hWpn = memory::g_process.read<std::uint32_t>(
        wpnSvc + cs2::schema::WeaponServices::m_hActiveWeapon);
    if (!cs2::schema::handleValid(hWpn)) return 0;
    return cs2::ent::resolveEntity(cs2::schema::handleIndex(hWpn));
}

// Read del item definition index por la chain
// weapon → m_AttributeManager → m_Item → m_iItemDefinitionIndex.
std::uint16_t readItemDefIdx(std::uint64_t weapon) {
    if (!weapon) return 0;
    const std::ptrdiff_t off =
        cs2::schema::CEconEntity::m_AttributeManager +
        cs2::schema::CAttributeContainer::m_Item +
        cs2::schema::CEconItemView::m_iItemDefinitionIndex;
    return memory::g_process.read<std::uint16_t>(weapon + off);
}

// Log del itemIdx leido solo cuando cambia — asi NO spamea la consola con
// el mismo valor cada frame (paint corre a 60+ Hz). Util para confirmar los
// numeros del items_game.txt despues de un patch de Valve, o detectar que el
// chain de offsets se rompio (idx sale 0 o un numero loco cuando no deberia).
void logIdxIfChanged(std::uint64_t weapon, std::uint16_t idx) {
    if (!debug::g_verbose.load(std::memory_order_relaxed)) return;

    static std::uint64_t lastWpn = 0;
    static std::uint16_t lastIdx = 0xFFFF;
    if (weapon == lastWpn && idx == lastIdx) return;
    lastWpn = weapon;
    lastIdx = idx;

    const char* name = "???";
    switch (idx) {
        case cs2::schema::ItemDefIdx::Flashbang:    name = "flash";    break;
        case cs2::schema::ItemDefIdx::HEGrenade:    name = "he";       break;
        case cs2::schema::ItemDefIdx::SmokeGrenade: name = "smoke";    break;
        case cs2::schema::ItemDefIdx::Molotov:      name = "molotov";  break;
        case cs2::schema::ItemDefIdx::Decoy:        name = "decoy";    break;
        case cs2::schema::ItemDefIdx::Incendiary:   name = "inc";      break;
    }
    std::printf("[nadepred] weapon=0x%016llX itemIdx=%u name=%s\n",
                (unsigned long long)weapon, (unsigned)idx, name);
    std::fflush(stdout);
}

// Setup del throw origin + velocity inicial. Replica el calculo que hace el
// engine: eye pos + hand offset (con wall-check), pitch ajustado por el arco
// natural del brazo (10° de bias), throw strength (hold-to-charge), player
// velocity contribucion al 125%.
void setupThrow(std::uint64_t pawn,
                std::uint64_t weapon,
                math::VEC3&   outOrigin,
                math::VEC3&   outVel) {
    // Throw strength del weapon (click tap = 0, hold full = 1). Mid-strength
    // tiene un snap a 0.5 — mismo quantize que usa el engine para que el
    // medium-throw sea predecible.
    float strength = 1.0f;
    if (weapon) {
        float raw = memory::g_process.read<float>(
            weapon + cs2::schema::BaseCSGrenade::m_flThrowStrength);
        if (raw < 0.0f) raw = 0.0f;
        if (raw > 1.0f) raw = 1.0f;
        if (std::fabs(raw - 0.5f) <= 0.1f) raw = 0.5f;
        strength = raw;
    }

    // Eye angles del pawn.
    math::VEC3 ang = memory::g_process.read<math::VEC3>(
        pawn + cs2::schema::CCSPlayerPawn::m_angEyeAngles);

    // Normalizar pitch al rango [-90, 90]. El engine a veces manda pitch
    // >180 o <-180 por rollovers del network state.
    if (ang.x >  90.0f) ang.x -= 360.0f;
    if (ang.x < -90.0f) ang.x += 360.0f;

    // El pitch efectivo de la granada no coincide con el crosshair: el
    // engine le mete un bias de hasta 10° downward dependiendo de que tan
    // lejos del horizonte mires (max al mirar al cenit o al piso). Formula
    // de Valve directa:
    ang.x -= (90.0f - std::fabs(ang.x)) * 10.0f / 90.0f;

    // Eye pos = m_vOldOrigin (feet) + m_vecViewOffset.
    const math::VEC3 feet = memory::g_process.read<math::VEC3>(
        pawn + cs2::schema::CBasePlayerPawn::m_vOldOrigin);
    const math::VEC3 viewOff = memory::g_process.read<math::VEC3>(
        pawn + cs2::schema::CBaseModelEntity::m_vecViewOffset);
    math::VEC3 eye{ feet.x + viewOff.x,
                    feet.y + viewOff.y,
                    feet.z + viewOff.z };

    // Strength-based eye height adjust — el engine baja el spawn un poco
    // cuando el throw es weak (char crouches a bit al preparar un lob).
    eye.z += strength * 12.0f - 12.0f;

    // Forward unitario desde (pitch, yaw).
    const float cp = std::cos(ang.x * kDeg2Rad);
    const float sp = std::sin(ang.x * kDeg2Rad);
    const float cy = std::cos(ang.y * kDeg2Rad);
    const float sy = std::sin(ang.y * kDeg2Rad);
    const math::VEC3 fwd{ cp * cy, cp * sy, -sp };

    // Origin: eye + fwd*16. Si hay una pared adelante dentro de 22u, pegamos
    // el spawn 6u antes del hit para evitar que la granada aparezca EN la
    // pared (lo que haria que el engine la empuje rara).
    math::VEC3 origin{ eye.x + fwd.x * kHandOffset,
                       eye.y + fwd.y * kHandOffset,
                       eye.z + fwd.z * kHandOffset };

    auto& vc = vischeck::active();
    if (vc.isMapLoaded()) {
        vischeck::RayHit h{};
        if (vc.raycastClosest(eye, fwd, kHandCheckRay, h)) {
            origin = { h.point.x - fwd.x * 6.0f,
                       h.point.y - fwd.y * 6.0f,
                       h.point.z - fwd.z * 6.0f };
        }
    }

    // Throw speed final: base 750 * 0.9 = 675 u/s @ full hold, scale lineal
    // con strength (min 30% al tap). Match engine.
    const float throwVel   = std::clamp(kThrowVelocity * 0.9f, 15.0f, kThrowVelocity);
    const float throwSpeed = (strength * 0.7f + 0.3f) * throwVel;

    // Player velocity contribution 125% — moverse al tirar afecta la
    // granada mas que tu own velocity (el engine aplica 1.25x explicit).
    const math::VEC3 pVel = memory::g_process.read<math::VEC3>(
        pawn + cs2::schema::CBaseEntity::m_vecAbsVelocity);

    outOrigin = origin;
    outVel = { fwd.x * throwSpeed + pVel.x * 1.25f,
               fwd.y * throwSpeed + pVel.y * 1.25f,
               fwd.z * throwSpeed + pVel.z * 1.25f };
}

// Integra un tick: new vel = vel + gravity*dt (Euler), pos += vel_avg*dt
// (trapezoidal Z para estabilidad numerica en arco largo). Si hay collision
// mesh y el ray hit algo dentro del move, clipea pos al hit y devuelve
// hit=true + fraction.
void stepTick(math::VEC3& pos, math::VEC3& vel,
              bool& outHit, math::VEC3& outNormal, float& outFraction) {
    outHit = false;
    outFraction = 1.0f;

    const float gravity = 800.0f * kGravityScale;
    const float newVz = vel.z - gravity * kTickInterval;

    const math::VEC3 move{
        vel.x * kTickInterval,
        vel.y * kTickInterval,
        (vel.z + newVz) * 0.5f * kTickInterval,   // trapezoidal Z
    };
    vel.z = newVz;

    auto& vc = vischeck::active();
    if (vc.isMapLoaded()) {
        const float dist = std::sqrt(move.x*move.x + move.y*move.y + move.z*move.z);
        if (dist > 0.01f) {
            const math::VEC3 dir{ move.x / dist, move.y / dist, move.z / dist };
            vischeck::RayHit h{};
            if (vc.raycastClosest(pos, dir, dist, h)) {
                outHit       = true;
                outNormal    = h.normal;
                outFraction  = h.distance / dist;
                pos = { h.point.x + h.normal.x * 0.5f,
                        h.point.y + h.normal.y * 0.5f,
                        h.point.z + h.normal.z * 0.5f };
                return;
            }
        }
    }

    pos.x += move.x;
    pos.y += move.y;
    pos.z += move.z;
}

// Reflexion elastica + floor damping. Si pega en piso y queda con velocidad
// muy chica, se clava (vel=0). Si queda con velocidad alta y el dot con la
// normal es grande (bounce casi vertical), le descontamos un poco mas para
// evitar bounces infinitos hacia arriba.
void resolveBounce(const math::VEC3& normal, float hitFraction,
                   math::VEC3& pos, math::VEC3& vel) {
    const float e = std::clamp(kElasticity, 0.0f, 0.9f);
    const float d = vel.x*normal.x + vel.y*normal.y + vel.z*normal.z;
    const float backoff = d * 2.0f;

    math::VEC3 newVel{
        (vel.x - normal.x * backoff) * e,
        (vel.y - normal.y * backoff) * e,
        (vel.z - normal.z * backoff) * e,
    };

    if (normal.z > 0.7f) {  // floor-like
        const float speedSqr = newVel.x*newVel.x + newVel.y*newVel.y + newVel.z*newVel.z;
        if (speedSqr > 96000.0f) {
            const float len = std::sqrt(speedSqr);
            const math::VEC3 n{ newVel.x / len, newVel.y / len, newVel.z / len };
            const float l = n.x*normal.x + n.y*normal.y + n.z*normal.z;
            if (l > 0.5f) {
                const float scale = 1.5f - l;
                newVel = { newVel.x * scale, newVel.y * scale, newVel.z * scale };
            }
        }
        if (speedSqr < 400.0f) {
            vel = { 0.0f, 0.0f, 0.0f };
            return;
        }
    }

    vel = newVel;

    // Consumir el resto del tick post-bounce. Esto evita que el trail "pise"
    // la pared cuando la fraction de impacto fue chica.
    const float remaining = 1.0f - hitFraction;
    if (remaining <= 0.0f) return;
    auto& vc = vischeck::active();
    if (!vc.isMapLoaded()) return;

    const math::VEC3 postMove{
        newVel.x * remaining * kTickInterval,
        newVel.y * remaining * kTickInterval,
        newVel.z * remaining * kTickInterval,
    };
    const float dist = std::sqrt(postMove.x*postMove.x + postMove.y*postMove.y + postMove.z*postMove.z);
    if (dist < 0.01f) return;
    const math::VEC3 dir{ postMove.x / dist, postMove.y / dist, postMove.z / dist };
    vischeck::RayHit h{};
    if (vc.raycastClosest(pos, dir, dist, h)) {
        pos = { h.point.x + h.normal.x * 0.5f,
                h.point.y + h.normal.y * 0.5f,
                h.point.z + h.normal.z * 0.5f };
    } else {
        pos.x += postMove.x;
        pos.y += postMove.y;
        pos.z += postMove.z;
    }
}

bool shouldDetonate(const math::VEC3& vel, int tick, Kind k) {
    switch (k) {
        case Kind::Smoke:
        case Kind::Decoy: {
            // Smoke/decoy detonan cuando se quedan (casi) quietas. Check
            // 2d speed cada 0.2s para evitar false triggers en mid-flight.
            const float sp2d = std::sqrt(vel.x*vel.x + vel.y*vel.y);
            const float thr  = (k == Kind::Decoy) ? 0.2f : 0.1f;
            const int   per  = static_cast<int>(0.2f / kTickInterval);
            return sp2d < thr && (tick % std::max(per, 1)) == 0;
        }
        case Kind::Molotov:
            // Timer 2s desde el throw (si no hit floor antes).
            return static_cast<float>(tick) * kTickInterval > 2.0f;
        case Kind::HE:
        case Kind::Flash:
            // Fuse 1.5s desde el pin (tick 8 = pin release).
            return static_cast<float>(tick - 8) * kTickInterval > 1.5f;
        default:
            return false;
    }
}

void simulate(const math::VEC3& start, const math::VEC3& velocity,
              Kind k, Trajectory& out) {
    out.points.clear();
    out.points.reserve(kMaxTicks / kTicksPerPoint);
    out.valid   = false;
    out.endTick = -1;

    math::VEC3 pos = start;
    math::VEC3 vel = velocity;
    int bounces = 0;
    int skip    = 0;

    constexpr float kMolotovSlopeZ = 0.7071f;   // cos(45°)

    for (int tick = 0; tick < kMaxTicks; ++tick) {
        if (skip == 0) out.points.push_back({ pos, false });

        bool hit = false;
        math::VEC3 n{};
        float frac = 1.0f;
        stepTick(pos, vel, hit, n, frac);

        if (hit) {
            ++bounces;
            out.points.push_back({ pos, true });

            // Molly detona al tocar piso plano — no rebota, se queda y
            // enciende el area.
            if (k == Kind::Molotov && n.z >= kMolotovSlopeZ) {
                out.endTick = tick;
                out.endPos  = pos;
                out.valid   = true;
                break;
            }

            resolveBounce(n, frac, pos, vel);
        }

        const bool stopped =
            std::fabs(vel.x) < 20.0f &&
            std::fabs(vel.y) < 20.0f &&
            (vel.x*vel.x + vel.y*vel.y + vel.z*vel.z) < 400.0f;

        if (shouldDetonate(vel, tick, k) || bounces > kMaxBounces || stopped) {
            out.endTick = tick;
            out.endPos  = pos;
            out.valid   = true;
            break;
        }

        if (hit || ++skip >= kTicksPerPoint) skip = 0;
    }

    // Garantizar que el ultimo punto sea exactamente endPos (si no, el line
    // del render queda truncado antes del marker de detonation).
    if (!out.points.empty() && out.valid) {
        const math::VEC3& last = out.points.back().pos;
        const float dx = last.x - out.endPos.x;
        const float dy = last.y - out.endPos.y;
        const float dz = last.z - out.endPos.z;
        if (dx*dx + dy*dy + dz*dz > 1.0f) {
            out.points.push_back({ out.endPos, false });
        }
    }
}

} // namespace

void paint(const overlay::Context& ctx) {
    if (ctx.w <= 0 || ctx.h <= 0) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();
    if (!snap.localAlive || !snap.localPawn) return;

    const std::uint64_t weapon = resolveActiveWeapon(snap.localPawn);
    if (!weapon) return;

    // Log de debug — loguea cambios de weapon/idx siempre que debug::g_verbose
    // este on, aunque el feature este OFF. Asi podes confirmar los itemIdx
    // live con `log.flag` sin tener que activar el toggle del menu.
    const std::uint16_t itemIdx = readItemDefIdx(weapon);
    logIdxIfChanged(weapon, itemIdx);

    if (!g_enabled.load(std::memory_order_relaxed)) return;

    const Kind k = kindFromItemIdx(itemIdx);
    if (k == Kind::Unknown) return;

    math::VEC3 origin{}, vel{};
    setupThrow(snap.localPawn, weapon, origin, vel);

    Trajectory traj;
    simulate(origin, vel, k, traj);
    if (!traj.valid || traj.points.size() < 2) return;

    const COLORREF col = colorFor(k);
    const float    lw  = g_lineWidth.load(std::memory_order_relaxed);
    const float    sw  = static_cast<float>(ctx.w);
    const float    sh  = static_cast<float>(ctx.h);

    // Trail con fade lineal: el ultimo 60% del trail se desvanece al 40% alpha.
    math::VEC2 prev{};
    bool       prevOk = false;
    const std::size_t total = traj.points.size();
    for (std::size_t i = 0; i < total; ++i) {
        math::VEC2 sp{};
        const bool ok = math::worldToScreen(snap.viewMatrix, traj.points[i].pos, sw, sh, sp);
        if (ok && prevOk) {
            overlay::drawLine(ctx, prev.x, prev.y, sp.x, sp.y, col, lw);
        }
        prev   = sp;
        prevOk = ok;
    }

    // Bounces markers.
    if (g_showBounces.load(std::memory_order_relaxed)) {
        const COLORREF bounceCol = RGB(255, 165, 0);
        for (const auto& p : traj.points) {
            if (!p.isBounce) continue;
            math::VEC2 sp{};
            if (math::worldToScreen(snap.viewMatrix, p.pos, sw, sh, sp)) {
                overlay::drawFilledRect(ctx, sp.x - 3.0f, sp.y - 3.0f, 6.0f, 6.0f, bounceCol);
                overlay::drawRect(ctx, sp.x - 4.0f, sp.y - 4.0f, 8.0f, 8.0f, RGB(0,0,0), 1.0f);
            }
        }
    }

    // Detonation marker (cuadrado rojo con borde negro).
    if (g_showEndMark.load(std::memory_order_relaxed)) {
        math::VEC2 ep{};
        if (math::worldToScreen(snap.viewMatrix, traj.endPos, sw, sh, ep)) {
            constexpr float sz = 5.0f;
            overlay::drawFilledRect(ctx, ep.x - sz - 1.0f, ep.y - sz - 1.0f,
                                    (sz + 1.0f) * 2.0f, (sz + 1.0f) * 2.0f, RGB(0,0,0));
            overlay::drawFilledRect(ctx, ep.x - sz, ep.y - sz, sz * 2.0f, sz * 2.0f, RGB(255,0,0));
        }
    }
}

} // namespace grenade_prediction

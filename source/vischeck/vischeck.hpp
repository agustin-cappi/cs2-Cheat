#pragma once

#include "../math/math.hpp"

// Visibility / world-collision interface. Hoy es stub (`isMapLoaded() = false`)
// hasta que llegue el BSP parser + BVH propio — mismo contrato que usa el
// grenade_prediction y que va a usar el aim visibility check cuando portemos
// `viscount` de Deadlock.
//
// La idea es que cuando se implemente el backend real, nada downstream tenga
// que cambiar: se dropea el .cpp real con un new VisCheckBSP o similar y
// `g_visCheck` apunta a el.
//
// Convencion: direction es un vector unitario, maxDist en unidades de source
// (game units). hit.distance sale en las mismas unidades. hit.normal es
// unitario (apunta hacia afuera de la superficie).

namespace vischeck {

struct RayHit {
    math::VEC3 point{};
    math::VEC3 normal{};
    float      distance = 0.0f;
    // Future: entity index que golpeamos, material id, etc.
};

class VisCheck {
public:
    virtual ~VisCheck() = default;

    // false mientras no hay geometria disponible (mapa sin parsear, mapa
    // cambiando, vmap no encontrado). El cliente debe chequear esto antes
    // de confiar en los raycasts; si es false los raycasts devuelven false.
    virtual bool isMapLoaded() const = 0;

    // Ray cast contra la geometria estatica del mapa (world + static props,
    // no entities dinamicos). Devuelve true si golpeo algo dentro de maxDist
    // y llena `out`. direction debe ser unitario.
    virtual bool raycastClosest(const math::VEC3& origin,
                                const math::VEC3& direction,
                                float             maxDist,
                                RayHit&           out) const = 0;
};

// Null backend: isMapLoaded() = false, raycastClosest() = false.
// Permite que el consumer corra sin cambios mientras no hay BSP.
class NullVisCheck : public VisCheck {
public:
    bool isMapLoaded() const override { return false; }
    bool raycastClosest(const math::VEC3&, const math::VEC3&, float, RayHit&) const override {
        return false;
    }
};

// Singleton: punto de acceso global. Default NullVisCheck. Se swapea con
// `setBackend(new BspVisCheck(...))` cuando tengamos uno real.
VisCheck& active();
void setBackend(VisCheck* impl);  // transfiere ownership; delete del anterior

} // namespace vischeck

#pragma once

#include <cstdint>

#include "../cs2/snapshot.hpp"
#include "../math/math.hpp"

// Ray vs other-pawn occlusion test. Detecta cuando otro enemy esta entre el
// local y el candidate target (stacks apilados, 5v5 angulos cerrados).
//
// NO detecta geometria del mapa (pared, caja). Para eso haria falta parsear
// el BSP del map + BVH (ver plan). Esto cubre el use case mas comun.

namespace raycast {

// Devuelve true si el segmento `start`→`end` pasa a menos de `radius` del
// torso de algun player enemigo vivo distinto de `ignorePawn`. Default
// radius ~24u cubre el bulk del cuerpo en Source 2.
bool blockedByOtherPawn(const cs2::snap::Frame& snap,
                        std::uint64_t ignorePawn,
                        const math::VEC3& start,
                        const math::VEC3& end,
                        float radius);

} // namespace raycast

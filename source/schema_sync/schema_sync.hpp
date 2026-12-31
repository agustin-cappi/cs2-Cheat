#pragma once

#include <cstdint>

// schema_sync — carga `cs2dump/output/offsets.json` + `client_dll.json` y
// reescribe los `inline std::ptrdiff_t` de `cs2::schema::*` con los valores
// frescos. Llamar al startup, DESPUES de que el dumper haya generado los json
// y ANTES de que se usen los offsets para RPM.
//
// Si un archivo no se encuentra o un campo no esta en el dump, el default
// hardcoded en schema.hpp se conserva. Nunca deja un offset en 0.

namespace schema_sync {

struct Result {
    bool          ok            = false;   // ambos archivos se abrieron
    std::uint32_t globalsApplied = 0;      // claves de offsets.json aplicadas
    std::uint32_t fieldsApplied  = 0;      // campos de client_dll.json aplicados
    std::uint32_t globalsMissing = 0;      // claves no encontradas (se dejo default)
    std::uint32_t fieldsMissing  = 0;
    std::uint32_t globalsChanged = 0;      // valores que DIFIEREN del default
    std::uint32_t fieldsChanged  = 0;
};

// Busca los json junto al exe subiendo hasta 6 niveles (mismo probe que el
// dumper). No-op silencioso si no encuentra. Loguea el resultado en `debug`.
Result apply();

} // namespace schema_sync

#pragma once

// Auto-dump de offsets al arranque. Spawnea cs2-dumper.exe (a2x) en background
// apenas detectamos cs2.exe. No bloquea: corre en su propio thread y logea el
// resultado cuando termina (~1-2s tipico).
//
// Los files en cs2dump/output/ se re-generan cada run, asi tenemos siempre un
// snapshot fresco contra el cual comparar los constexpr baked en schema.hpp.
// Si los offsets cambiaron tras un update de CS2, la proxima build va a
// recompilar con los nuevos valores sin tener que correr el dumper a mano.
namespace dumper {

// Debe llamarse DESPUES de que cs2.exe este corriendo. No-op silencioso si no
// encuentra el exe del dumper en la estructura esperada (cs2dump/ al lado del
// repo root, probado subiendo hasta 6 niveles desde exeDir).
void runAsync();

// Variante sincrona: bloquea hasta que el dumper termine o se llegue al
// timeout. Pensado para correr al startup justo antes de schema_sync::apply,
// asi los JSON que van a leerse YA son del run actual (no de un run previo).
// Devuelve true si el dumper salio con exit code 0 dentro del timeout.
bool runSync(unsigned timeoutMs = 10000);

} // namespace dumper

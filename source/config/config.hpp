#pragma once

#include <string_view>

// Config persistente — guarda/carga los atomics de esp::, aimbot::, radar::
// en un archivo plano "cs2_cheat.cfg" al lado del exe.
//
// Formato: key=val por linea, lineas que empiezan con '#' son comments.
// Valores: "0"/"1" para bool, int o float segun tipo. Compatible con el
// mismo protocolo que usa menu_ui (set:<key>:<val>).

namespace config {

// Parsea y aplica un par key=val. Es el dispatch canonico — usado por
// menu_ui al recibir un "set:" del bridge Y por config::load() al leer
// cada linea del archivo. Un solo lugar define el mapping key -> atomic.
// Devuelve true si la key era conocida.
bool applySet(std::string_view key, std::string_view val);

// Carga el archivo si existe. Idempotente — llamar una vez al arrancar.
// Si el archivo no existe o esta corrupto, no hace nada (deja los defaults
// hardcoded en los atomics).
void load();

// Marcar que algo cambio — el proximo tick despues de 500ms sin cambios
// adicionales va a persistir.
void markDirty();

// Llamar desde el main loop. Si hay cambios pendientes y paso el debounce,
// escribe el archivo. Cheap si no hay nada que hacer.
void tick();

// Flush sincronico — llamar al shutdown para capturar cambios last-second.
void saveNow();

} // namespace config

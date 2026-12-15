#pragma once

#include <atomic>

namespace debug {

enum class Sink { Off, Console, File };

// Lee commandline (--debug / --log) y flag files (debug.flag / log.flag) al
// lado del exe. Activa consola o log file en consecuencia. Llamar antes que
// cualquier printf. Idempotente.
void init();

Sink sink();
bool enabled();   // true si sink != Off

// Hotkey runtime: abre consola on-demand si no esta abierta. Devuelve true si
// la consola quedo abierta tras la llamada.
bool openConsoleNow();

// Verbose mode toggle — el walker dumpea periodicamente slot/players/local addr
// cuando esta activo. Default off hasta que init() detecte debug mode.
inline std::atomic<bool> g_verbose{false};

} // namespace debug

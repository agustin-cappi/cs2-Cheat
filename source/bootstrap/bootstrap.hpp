#pragma once

// Bootstrap del sistema para que el driver pueda vivir en kernel.
//
// Flujo integrado al startup del cheat:
//   1) chequea que Vulnerable Driver Blocklist + HVCI esten apagados. Si
//      estan activos, los apaga via regedit y pide reboot (una sola vez por
//      sistema, las regkeys son persistentes).
//   2) chequea que `\\.\WmPort` este vivo. Si no, spawnea kd2.exe para
//      mapear driver.sys en kernel. Dura hasta el proximo reboot.
//   3) devuelve Ok si el sistema queda listo para que el cheat continue.

namespace bootstrap {

enum class Result {
    Ok,              // seguir con el startup normal
    NeedsReboot,     // escribimos regkeys, el user tiene que rebootear
    MapFailed,       // kd2.exe fallo o no esta en el exe dir
    AlreadyMapped,   // caso raro: el device existia pero no respondia (shouldn't happen)
};

// Corre todos los checks + fixes necesarios. Muestra message boxes nativos
// para prompts (reboot ahora si/no, errores). Debe llamarse DESPUES de
// splash::show() para que el UX quede limpio si todo esta OK.
Result prepareSystem();

} // namespace bootstrap

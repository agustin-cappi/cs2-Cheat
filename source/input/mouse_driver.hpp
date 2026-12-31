#pragma once

// Mouse driver backend (zhang-wei.sys). Expone move/click via DeviceIoControl
// contra el symlink global `\\.\FU0aDYj2AB39H2TbABkFOdpof2a4k42FOD`. El driver
// maneja el payload con ButtonFlags estilo MOUSE_* de ntddmou.h.

#include <cstdint>

namespace input::mouse {

// Button flags — subset de MOUSE_* de ntddmou.h (los unicos que el driver
// acepta en el ButtonFlags del request).
constexpr std::uint16_t kLeftDown   = 0x0001;
constexpr std::uint16_t kLeftUp     = 0x0002;
constexpr std::uint16_t kRightDown  = 0x0004;
constexpr std::uint16_t kRightUp    = 0x0008;
constexpr std::uint16_t kMiddleDown = 0x0010;
constexpr std::uint16_t kMiddleUp   = 0x0020;
constexpr std::uint16_t kWheel      = 0x0400;

// Abre el device. Idempotente. Devuelve false si el service no esta cargado.
bool init();

// Cierra handle. Safe de llamar varias veces.
void close();

bool attached();

// Move relativo en coordenadas raw (como los HID packets reales). Clamp del
// lado del cheat a [-127..127] donde tenga sentido, el driver no clampea.
bool move(std::int32_t dx, std::int32_t dy);

// Pulsa un boton sin movimiento. Para click completo mandar down + up.
bool click(std::uint16_t buttonFlags);

} // namespace input::mouse

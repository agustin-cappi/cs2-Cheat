#pragma once

#include <windows.h>
#include <string>

namespace splash {

enum class Mode { Loading, Ok, Error };

void show();
void close();

// Thread-safe: cualquier thread puede llamar.
void setStatus(const wchar_t* text);
void setMode(Mode m);

// True si el usuario clickeo la X del splash.
bool userClosed();

// Setea el texto a Ok + mode Ok, duerme msHold y cierra.
void finishOk(const wchar_t* finalText, int msHold = 1200);

// Setea el texto a Error + mode Error, se queda abierta hasta que el usuario cierra.
void finishError(const wchar_t* finalText);

} // namespace splash

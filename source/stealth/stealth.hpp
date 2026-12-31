#pragma once

// stealth — helpers chicos para reducir el surface detectable de las windows
// que crea el cheat. Dos cosas:
//
// 1) Class names generados por run: un AC usermode que haga EnumWindows +
//    GetClassName hoy encontraria strings fijas tipo "cs2_overlay_wnd" en
//    .rdata del binario. Aca las generamos pseudo-random al primer uso (un
//    buffer por slot, estable durante la vida del proceso), asi:
//      - no aparecen en `strings cs2_cheat.exe`
//      - cambian en cada arranque
//      - un AC no puede hacer match por class name hardcoded
//
// 2) Display affinity: WDA_EXCLUDEFROMCAPTURE (Win10 2004+) hace que el
//    window sea invisible a BitBlt / DWM / PrintWindow / ShadowPlay / Steam
//    overlay-style capture. Capturas que haga el AC o un admin FACEIT no
//    muestran el overlay. Fallback silencioso si falla (no aplicamos
//    WDA_MONITOR porque eso deja un rect negro y es MAS visible).

#include <windows.h>

#include <mutex>
#include <random>
#include <string>

namespace stealth {

namespace detail {

inline std::wstring makeRandomName() {
    static constexpr wchar_t alph[] =
        L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    static constexpr size_t alphLen = sizeof(alph) / sizeof(alph[0]) - 1;

    // Seed combinado: entropy del OS + tick count. mt19937_64 porque un
    // xoroshiro inline agrega codigo recognizable sin ventaja aca.
    std::random_device rd;
    std::mt19937_64 rng(
        (static_cast<std::uint64_t>(rd()) << 32) ^
        GetTickCount64() ^
        (static_cast<std::uint64_t>(GetCurrentProcessId()) << 16));

    std::wstring out;
    out.reserve(16);
    for (int i = 0; i < 16; ++i) {
        out.push_back(alph[rng() % alphLen]);
    }
    return out;
}

inline const wchar_t* slotName(int slot) {
    static std::wstring names[3];
    static std::once_flag flag;
    std::call_once(flag, [] {
        for (auto& n : names) n = makeRandomName();
    });
    return names[slot].c_str();
}

} // namespace detail

inline const wchar_t* overlayClass() { return detail::slotName(0); }
inline const wchar_t* menuClass()    { return detail::slotName(1); }
inline const wchar_t* splashClass()  { return detail::slotName(2); }

// SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE). El symbolo 0x11
// viene de winuser.h pero no todas las toolchains lo definen, asi que lo
// pasamos literal. No-op silencioso si falla — preferible a WDA_MONITOR
// que deja un rect negro visible en el screenshot.
inline void applyNoCapture(HWND h) {
    if (!h) return;
    constexpr DWORD WDA_EXCLUDEFROMCAPTURE_LITERAL = 0x11u;
    SetWindowDisplayAffinity(h, WDA_EXCLUDEFROMCAPTURE_LITERAL);
}

} // namespace stealth

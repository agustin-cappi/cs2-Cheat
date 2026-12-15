#pragma once

#include <cstddef>
#include <cstdint>

// Compile-time string obfuscation via consteval XOR. El string encriptado vive
// en el binario (no aparece en `strings cs2_cheat.exe | grep ...`), y se
// descencripta a un buffer stack-local cuando se llama decrypt(). El temporary
// se evapora al final de la expresion.
//
// Key per-string derivada de __COUNTER__ — cada ocurrencia con XOR distinto,
// asi un scanner que XORea con un key fijo tampoco pega.
//
// Uso:
//   CreateFileA(skCrypt("\\\\.\\Pipe\\x").decrypt(), ...);
//   const std::wstring svc = skCryptW(L"Service").get();
//   ProcessName(skCryptW(L"cs2.exe").get().c_str());

namespace sk {

constexpr char keyFromCounter(std::uint32_t c) {
    // Mezcla simple — resultado en [0x10, 0xFF] para evitar bytes de control
    // visibles accidentalmente ('\0', '\r', etc).
    const std::uint32_t mixed = (c * 2654435761u) ^ 0xA5A5A5A5u;
    char k = static_cast<char>((mixed ^ (mixed >> 8)) & 0xFF);
    if (static_cast<unsigned char>(k) < 0x10) k = static_cast<char>(k | 0x10);
    return k;
}

constexpr wchar_t wkeyFromCounter(std::uint32_t c) {
    const std::uint32_t mixed = (c * 2246822519u) ^ 0xC3C3C3C3u;
    wchar_t k = static_cast<wchar_t>((mixed ^ (mixed >> 11)) & 0xFFFF);
    if (static_cast<unsigned short>(k) < 0x100) k = static_cast<wchar_t>(k | 0x0100);
    return k;
}

// ─── Narrow (char) ───────────────────────────────────────────────────────────
template <std::size_t N, char K>
struct str_t {
    char data[N];

    consteval str_t(const char (&lit)[N]) : data{} {
        for (std::size_t i = 0; i < N; ++i) data[i] = static_cast<char>(lit[i] ^ K);
    }

    // decrypt in-place sobre el buffer propio. Como esto siempre se construye
    // como rvalue en el call-site (skCrypt("..")), el buffer vive solo la
    // expresion y despues desaparece — no queda plain en el heap/stack vivo.
    const char* decrypt() {
        for (std::size_t i = 0; i < N; ++i) data[i] = static_cast<char>(data[i] ^ K);
        return data;
    }
    const char* c_str() { return decrypt(); }
};

// ─── Wide (wchar_t) ──────────────────────────────────────────────────────────
template <std::size_t N, wchar_t K>
struct wstr_t {
    wchar_t data[N];

    consteval wstr_t(const wchar_t (&lit)[N]) : data{} {
        for (std::size_t i = 0; i < N; ++i) data[i] = static_cast<wchar_t>(lit[i] ^ K);
    }

    const wchar_t* decrypt() {
        for (std::size_t i = 0; i < N; ++i) data[i] = static_cast<wchar_t>(data[i] ^ K);
        return data;
    }
    const wchar_t* c_str() { return decrypt(); }
};

} // namespace sk

// Macros per-site con __COUNTER__ como seed del XOR key.
#define skCrypt(s)  (::sk::str_t <sizeof(s) / sizeof(char),    ::sk::keyFromCounter (__COUNTER__)>{s})
#define skCryptW(s) (::sk::wstr_t<sizeof(s) / sizeof(wchar_t), ::sk::wkeyFromCounter(__COUNTER__)>{s})

// Legacy alias que dejo porque Driver.h y otros usan skCryptDec.
#define skCryptDec(s)  (skCrypt(s).decrypt())
#define skCryptDecW(s) (skCryptW(s).decrypt())

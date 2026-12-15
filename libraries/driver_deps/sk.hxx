#pragma once

#include <cstddef>

namespace sk {

template <typename CharT, std::size_t N>
struct str_t {
    CharT data[N];
    constexpr const CharT* decrypt() const { return data; }
    constexpr const CharT* c_str()   const { return data; }
    constexpr operator const CharT*() const { return data; }
};

template <typename CharT, std::size_t N>
constexpr str_t<CharT, N> make(const CharT (&lit)[N]) {
    str_t<CharT, N> out{};
    for (std::size_t i = 0; i < N; ++i) out.data[i] = lit[i];
    return out;
}

} // namespace sk

#define skCrypt(s) (::sk::make(s))
#define skCryptDec(s) (::sk::make(s).decrypt())

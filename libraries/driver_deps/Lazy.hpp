#pragma once

#include <utility>
#include <windows.h>

// Compatible con el estilo .cached() del Driver original.
// En el cheat de produccion esto obfusca el import; aca lo simplifico
// porque ya estamos corriendo detras del driver kernel.
namespace lazy {

template <typename Fn>
struct LazyFn {
    Fn fn;
    constexpr LazyFn(Fn f) : fn(f) {}
    constexpr LazyFn cached() const { return *this; }
    template <typename... Args>
    auto operator()(Args&&... args) const { return fn(std::forward<Args>(args)...); }
    constexpr operator Fn() const { return fn; }
};

} // namespace lazy

#define LI_FN(name) ::lazy::LazyFn{&name}
#define LI_MODULE(mod) mod
#define LI_FUNCTION(sig, mod, name) ::lazy::LazyFn{reinterpret_cast<sig>(&name)}

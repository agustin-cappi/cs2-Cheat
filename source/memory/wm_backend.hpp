#pragma once

// WmPort backend — habla con driver.sys (Rob-Run, kernel mapper flow).
//
// Protocolo: IOCTLs METHOD_BUFFERED contra `\\.\WmPort`. Cada request lleva
// un ULONG `key` que el driver computa del BootId del sistema al cargar y
// publica en `HKLM\SYSTEM\WmPort\Key`. Sin ese key los IOCTLs vuelven
// STATUS_ACCESS_DENIED. Asumimos que driver.sys ya esta mapeado en kernel
// via kd2.exe antes de lanzar el cheat — no lo cargamos nosotros (no es SCM
// compatible).

#include <cstdint>
#include <cstddef>
#include <mutex>

namespace wm {

class Backend {
public:
    Backend() = default;
    ~Backend();
    Backend(const Backend&) = delete;
    Backend& operator=(const Backend&) = delete;

    // Abre `\\.\WmPort` y lee la key del registry. Devuelve false si el
    // driver no esta cargado o si la key no esta publicada todavia.
    bool init();

    bool attach(std::uint32_t pid);
    void close();

    bool attached() const noexcept { return attached_; }
    std::uint64_t pid()  const noexcept { return pid_; }
    std::uint64_t base() const noexcept { return exeBase_; }
    std::uint64_t cr3()  const noexcept { return 0; } // no aplica — WmPort usa MmCopyVirtualMemory
    std::uint64_t peb()  const noexcept { return peb_; }

    bool readBytes (std::uint64_t address, void* out,  std::size_t length);
    bool writeBytes(std::uint64_t address, const void* src, std::size_t length);

    template <typename T>
    T readValue(std::uint64_t address) {
        T v{};
        readBytes(address, &v, sizeof(T));
        return v;
    }

    template <typename T>
    bool readArray(std::uint64_t address, T* out, std::size_t count) {
        return readBytes(address, out, sizeof(T) * count);
    }

    template <typename T>
    bool writeValue(std::uint64_t address, const T& value) {
        return writeBytes(address, &value, sizeof(T));
    }

    // Camina el PEB_LDR_DATA buscando un modulo por nombre (case-insensitive).
    // nullptr → base del exe principal (equivalente a WM_IO_BASE).
    std::uint64_t moduleBase(const wchar_t* name);

private:
    bool queryImageBase(std::uint64_t& out);
    bool queryPeb(std::uint64_t& out);

    std::mutex     mtx_;
    void*          handle_   = nullptr;   // raw HANDLE
    std::uint32_t  key_      = 0;
    bool           attached_ = false;
    std::uint32_t  pid_      = 0;
    std::uint64_t  exeBase_  = 0;
    std::uint64_t  peb_      = 0;
};

Backend& instance();

} // namespace wm

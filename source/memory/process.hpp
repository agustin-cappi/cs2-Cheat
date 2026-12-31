#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#include <windows.h>
#include <TlHelp32.h>

#include "../input/mouse_driver.hpp"
#include "wm_backend.hpp"

// Fachada que delega a wm::Backend (memoria, via driver.sys / WmPort) + a
// input::mouse (injection, via zhang-wei.sys). El resto del cheat consume
// esta clase y es agnostico al driver de abajo.

namespace memory {

// Helper user-mode para descubrir el PID por nombre de proceso. Toolhelp32
// es user-mode puro, no deja rastros kernel.
inline DWORD findProcess(const wchar_t* exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    DWORD pid = 0;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exeName) == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

class Process {
public:
    bool init() { return wm::instance().init(); }

    bool attach(const wchar_t* name) {
        const DWORD pid = findProcess(name);
        if (!pid) return false;
        return wm::instance().attach(pid);
    }

    void close() {
        wm::instance().close();
    }

    bool attached()           const { return wm::instance().attached(); }
    std::uint64_t base()      const { return wm::instance().base(); }
    std::uint64_t pid()       const { return wm::instance().pid(); }
    std::uint64_t cr3()       const { return wm::instance().cr3(); }

    template <typename T>
    T read(std::uint64_t addr) const { return wm::instance().readValue<T>(addr); }

    template <typename T>
    bool readArray(std::uint64_t addr, T* out, std::size_t count) const {
        return wm::instance().readArray<T>(addr, out, count);
    }

    bool readBytes(std::uint64_t addr, void* out, std::size_t size) const {
        return wm::instance().readBytes(addr, out, size);
    }

    template <typename T>
    bool write(std::uint64_t addr, const T& value) const {
        return wm::instance().writeValue<T>(addr, value);
    }

    bool moveMouse(std::int32_t dx, std::int32_t dy) const {
        return input::mouse::move(dx, dy);
    }

    bool mouseClick(std::uint32_t flags, std::uint32_t /*data*/ = 0) const {
        return input::mouse::click(static_cast<std::uint16_t>(flags));
    }

    // Resuelve base de un modulo usermode por nombre. El PEB walker vive
    // dentro del WmPort backend. nullptr → base del exe principal.
    std::uint64_t moduleBase(const wchar_t* targetName) const {
        return wm::instance().moduleBase(targetName);
    }
};

inline Process g_process;

} // namespace memory

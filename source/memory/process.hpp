#pragma once

#include <cstdint>
#include <cstring>
#include <string>

#include "../../driver/Driver.h"

namespace memory {

class Process {
public:
    bool init() { return km::init(); }

    bool attach(const wchar_t* name) {
        INT32 pid = km::find_process(name);
        if (!pid) return false;
        km::attach_to_process(static_cast<DWORD>(pid));
        return km::cr3_context != 0 && km::base != 0;
    }

    bool attached() const { return km::process_id != 0 && km::cr3_context != 0; }

    std::uint64_t base()   const { return km::base; }
    std::uint64_t pid()    const { return km::process_id; }
    std::uint64_t cr3()    const { return km::cr3_context; }

    template <typename T>
    T read(std::uint64_t addr) const { return km::RPM<T>(addr); }

    template <typename T>
    bool readArray(std::uint64_t addr, T* out, std::size_t count) const {
        km::RPMARRAY<T>(addr, out, count);
        return true;
    }

    bool readBytes(std::uint64_t addr, void* out, std::size_t size) const {
        km::RPMRAW(addr, reinterpret_cast<std::uintptr_t>(out), size);
        return true;
    }

    template <typename T>
    bool write(std::uint64_t addr, const T& value) const {
        km::WPM<T>(addr, value);
        return true;
    }

    bool moveMouse(std::int32_t dx, std::int32_t dy) const {
        km::Move_mouse(dx, dy);
        return true;
    }

    bool mouseClick(std::uint32_t flags, std::uint32_t data = 0) const {
        km::mouse_click(static_cast<std::int16_t>(flags), static_cast<std::int16_t>(data));
        return true;
    }

    // PEB walker — busca la base de un modulo usermode por nombre. km::base
    // es la base del EXE principal, inutil para offsets rel-to-DLL (ej.
    // client.dll en CS2). Offsets PEB_LDR_DATA / LDR_DATA_TABLE_ENTRY son
    // los estandar de Windows x64, estables desde Vista.
    std::uint64_t moduleBase(const wchar_t* targetName) const {
        const std::uint64_t peb = wn::get_peb(static_cast<std::uint32_t>(km::process_id));
        if (!peb) return 0;

        const std::uint64_t ldr = read<std::uint64_t>(peb + 0x18);
        if (!ldr) return 0;

        const std::uint64_t listHead = ldr + 0x10;  // InLoadOrderModuleList
        std::uint64_t cur = read<std::uint64_t>(listHead);

        for (int i = 0; i < 256 && cur && cur != listHead; ++i) {
            const std::uint64_t dllBase = read<std::uint64_t>(cur + 0x30);
            const std::uint16_t nameLen = read<std::uint16_t>(cur + 0x58);
            const std::uint64_t namePtr = read<std::uint64_t>(cur + 0x60);

            if (dllBase && namePtr && nameLen > 0 && nameLen < 512) {
                wchar_t name[256]{};
                const std::size_t copy =
                    std::min<std::size_t>(nameLen, sizeof(name) - sizeof(wchar_t));
                readBytes(namePtr, name, copy);
                name[copy / sizeof(wchar_t)] = L'\0';
                if (_wcsicmp(name, targetName) == 0) return dllBase;
            }

            cur = read<std::uint64_t>(cur);  // Flink → next LDR entry
        }
        return 0;
    }
};

inline Process g_process;

} // namespace memory

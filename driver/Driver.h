#pragma once
#include <Windows.h>
#include <TlHelp32.h>
#include <cstdint>
#include <string>
#include <cstring>
#include <winioctl.h>
#include <sk.hxx>
#include <hv_debug.h>

#define WN_DEVICE skCrypt("\\\\.\\WinNotify").decrypt()

#define IOCTL_WN_READ_VIRT      0x222000
#define IOCTL_WN_WRITE_VIRT     0x222004
#define IOCTL_WN_GET_KMOD       0x22200C
#define IOCTL_WN_GET_PBASE      0x222014
#define IOCTL_WN_READ56         0x222040
#define IOCTL_WN_COPY           0x222044
#define IOCTL_WN_GET_IMAGEBASE  0x222048
#define IOCTL_WN_GET_PEB        0x22204C
#define IOCTL_WN_VALLOC         0x222058
#define IOCTL_WN_VPROTECT       0x22205C
#define IOCTL_WN_COPYVM         0x222060
#define IOCTL_WN_MOUSE_MOVE     0x222054

#define WN_MOUSE_LEFT_DOWN      0x0001
#define WN_MOUSE_LEFT_UP        0x0002
#define WN_MOUSE_RIGHT_DOWN     0x0004
#define WN_MOUSE_RIGHT_UP       0x0008
#define WN_MOUSE_MIDDLE_DOWN    0x0010
#define WN_MOUSE_MIDDLE_UP      0x0020

#pragma pack(push, 8)
typedef struct {
    uint32_t flags;
    uint32_t pad;
    uint64_t f8;
    uint64_t f16;
    uint64_t size;
    uint64_t cr3;
} WN_RW;

typedef struct {
    uint64_t name;
    uint64_t pad;
    uint64_t base;
} WN_GET_KMOD;

typedef struct {
    uint32_t pid;
    uint32_t pad;
    uint64_t out;
    uint8_t  mode;
    uint8_t  pad2[7];
} WN_PBASE;

typedef struct {
    uint64_t offset;
    uint64_t base;
    uint8_t  data[56];
} WN_READ56;

typedef struct {
    uint64_t src;
    uint64_t size;
    uint64_t dst;
} WN_COPY;

typedef struct {
    uint32_t pid;
    uint32_t pad;
    uint64_t out;
} WN_PID64;

typedef struct {
    int32_t  dx;
    uint32_t dy;
    int16_t  button_flags;
    int16_t  button_data;
} WN_MOUSE_MOVE;
#pragma pack(pop)

namespace wn {
    bool open();
    void close();
    HANDLE handle();
    uint64_t get_image_base(uint32_t pid);
    uint64_t get_peb(uint32_t pid);
    uint64_t get_cr3(uint32_t pid);
    uint64_t get_kmod_base(const char* name);
    bool read_virt (uint64_t cr3, uint64_t va, void* dst, uint64_t size);
    bool write_virt(uint64_t cr3, uint64_t va, const void* src, uint64_t size);
    bool read_kernel (uint64_t addr, void* out, size_t size);
    bool write_kernel(uint64_t dst, const void* src, uint64_t size);
    bool mouse_move (int32_t dx, int32_t dy);
    bool mouse_click(int16_t button_flags, int16_t button_data = 0);
}

namespace km {
    inline HANDLE    driver_handle = INVALID_HANDLE_VALUE;
    inline uintptr_t cr3_context   = 0;
    inline uintptr_t base          = 0;
    inline uintptr_t process_id    = 0;
    inline bool      hvci_enabled  = false;

    inline bool init() {
        const bool ok = wn::open();
        driver_handle = ok ? wn::handle() : INVALID_HANDLE_VALUE;
        return ok;
    }

    inline std::uint64_t GetCr3(std::uint32_t pid) {
        const std::uint64_t resolved_cr3 = wn::get_cr3(pid);
        cr3_context = resolved_cr3 ? resolved_cr3 : 0;
        return cr3_context;
    }

    inline std::uint64_t GetBase(std::uint32_t pid) {
        base = wn::get_image_base(pid);
        hv_log("GetBase(%u) -> 0x%I64X", pid, (unsigned long long)base);
        return base;
    }

    inline void attach_to_process(DWORD pid) {
        process_id = pid;
        GetBase(pid);
        GetCr3(pid);
    }

    inline void RPMRAW(uintptr_t address, uintptr_t buffer, size_t size) {
        wn::read_virt(cr3_context, address, reinterpret_cast<void*>(buffer), size);
    }

    template <typename T>
    inline void RPMARRAY(uintptr_t address, T* array, size_t len) {
        RPMRAW(address, reinterpret_cast<uintptr_t>(array), sizeof(T) * len);
    }

    template <typename T>
    inline T RPM(uintptr_t address) {
        T read_data{};
        wn::read_virt(cr3_context, address, &read_data, sizeof(T));
        return read_data;
    }

    template <typename T>
    inline void WPM(uintptr_t address, const T& value) {
        wn::write_virt(cr3_context, address, &value, sizeof(T));
    }

    template <typename T>
    inline void WPM_fast(uintptr_t address, const T& value) {
        wn::write_virt(cr3_context, address, &value, sizeof(T));
    }

    template <typename T>
    inline T RKA(uintptr_t address, size_t additional_size = 0) {
        T read_data{};
        const auto size = sizeof(T) + additional_size;
        wn::read_kernel(address, &read_data, size);
        return read_data;
    }

    inline INT32 find_process(LPCWSTR process_name) {
        PROCESSENTRY32W pt{};
        pt.dwSize = sizeof(PROCESSENTRY32W);
        HANDLE hsnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hsnap == INVALID_HANDLE_VALUE) return 0;
        if (Process32FirstW(hsnap, &pt)) {
            do {
                if (!_wcsicmp(pt.szExeFile, process_name)) {
                    CloseHandle(hsnap);
                    process_id = pt.th32ProcessID;
                    return pt.th32ProcessID;
                }
            } while (Process32NextW(hsnap, &pt));
        }
        CloseHandle(hsnap);
        return 0;
    }

    inline void Move_mouse(int32_t dx, int32_t dy)                  { wn::mouse_move(dx, dy); }
    inline void mouse_click(int16_t button_flags, int16_t button_data = 0) { wn::mouse_click(button_flags, button_data); }
    inline void trigger_click(bool down) {
        wn::mouse_click(down ? WN_MOUSE_LEFT_DOWN : WN_MOUSE_LEFT_UP);
    }
}

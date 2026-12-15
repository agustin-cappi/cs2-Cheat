#include "Driver.h"

#include <cstdio>
#include <cstring>
#include <Lazy.hpp>

namespace wn {

static HANDLE g_dev = INVALID_HANDLE_VALUE;
static auto pDeviceIoControl = LI_FN(DeviceIoControl).cached();
static auto pCreateFileA     = LI_FN(CreateFileA).cached();
static auto pCloseHandle     = LI_FN(CloseHandle).cached();

static bool wnio(DWORD code, void* buf, DWORD size) {
    DWORD returned = 0;
    return pDeviceIoControl(g_dev, code, buf, size, buf, size, &returned, nullptr);
}

bool open() {
    g_dev = pCreateFileA(WN_DEVICE, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_dev == INVALID_HANDLE_VALUE) {
        std::fprintf(stderr, "[wn] CreateFileA(\\\\.\\WinNotify) err=%lu\n", GetLastError());
        return false;
    }
    return true;
}

void close() {
    if (g_dev != INVALID_HANDLE_VALUE) {
        pCloseHandle(g_dev);
        g_dev = INVALID_HANDLE_VALUE;
    }
}

HANDLE handle() { return g_dev; }

uint64_t get_image_base(uint32_t pid) {
    WN_PID64 in = {pid, 0, 0};
    if (!wnio(IOCTL_WN_GET_IMAGEBASE, &in, sizeof(in))) return 0;
    return in.out;
}

uint64_t get_peb(uint32_t pid) {
    WN_PID64 in = {pid, 0, 0};
    if (!wnio(IOCTL_WN_GET_PEB, &in, sizeof(in))) return 0;
    return in.out;
}

uint64_t get_cr3(uint32_t pid) {
    WN_PBASE in{};
    in.pid  = pid;
    in.mode = 0;
    if (!wnio(IOCTL_WN_GET_PBASE, &in, sizeof(in)) || !in.out) return 0;
    return in.out;
}

uint64_t get_kmod_base(const char* name) {
    WN_GET_KMOD in = {(uint64_t)(uintptr_t)name, 0, 0};
    if (!wnio(IOCTL_WN_GET_KMOD, &in, sizeof(in))) return 0;
    return in.base;
}

bool read_virt(uint64_t cr3, uint64_t va, void* dst, uint64_t size) {
    WN_RW in{};
    in.flags = 1;
    in.f8    = va;
    in.f16   = (uint64_t)(uintptr_t)dst;
    in.size  = size;
    in.cr3   = cr3;
    return wnio(IOCTL_WN_READ_VIRT, &in, sizeof(in));
}

bool write_virt(uint64_t cr3, uint64_t va, const void* src, uint64_t size) {
    WN_RW in{};
    in.flags = 1;
    in.f8    = va;
    in.f16   = (uint64_t)(uintptr_t)src;
    in.size  = size;
    in.cr3   = cr3;
    return wnio(IOCTL_WN_WRITE_VIRT, &in, sizeof(in));
}

bool read_kernel(uint64_t addr, void* out, size_t size) {
    uint8_t* dst = static_cast<uint8_t*>(out);
    while (size) {
        WN_READ56 r{};
        r.offset = 0;
        r.base   = addr;
        if (!wnio(IOCTL_WN_READ56, &r, sizeof(r))) return false;
        size_t n = size > 40 ? 40 : size;
        std::memcpy(dst, r.data, n);
        dst  += n;
        addr += n;
        size -= n;
    }
    return true;
}

bool write_kernel(uint64_t dst, const void* src, uint64_t size) {
    WN_COPY in = {(uint64_t)(uintptr_t)src, size, dst};
    return wnio(IOCTL_WN_COPY, &in, sizeof(in));
}

bool mouse_move(int32_t dx, int32_t dy) {
    WN_MOUSE_MOVE in{};
    in.dx           = dx;
    in.dy           = static_cast<uint32_t>(dy);
    in.button_flags = 0;
    in.button_data  = 0;
    return wnio(IOCTL_WN_MOUSE_MOVE, &in, sizeof(in));
}

bool mouse_click(int16_t button_flags, int16_t button_data) {
    WN_MOUSE_MOVE in{};
    in.dx           = 0;
    in.dy           = 0;
    in.button_flags = button_flags;
    in.button_data  = button_data;
    return wnio(IOCTL_WN_MOUSE_MOVE, &in, sizeof(in));
}

} // namespace wn

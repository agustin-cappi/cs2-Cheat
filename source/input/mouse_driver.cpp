#include "mouse_driver.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <mutex>

namespace input::mouse {

namespace {

constexpr wchar_t kDevicePath[] =
    L"\\\\.\\FU0aDYj2AB39H2TbABkFOdpof2a4k42FOD";

constexpr DWORD kIoctlMouseInject = 0x22D04C;

#pragma pack(push, 1)
struct MouseInjectRequest {
    LONG   lastX;
    ULONG  lastY;
    USHORT buttonFlags;
};
#pragma pack(pop)
static_assert(sizeof(MouseInjectRequest) == 10,
              "zhang-wei.sys expected 10-byte system buffer");

std::mutex g_mtx;
HANDLE     g_handle = INVALID_HANDLE_VALUE;

bool send(LONG dx, ULONG dy, USHORT buttonFlags) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_handle == INVALID_HANDLE_VALUE) return false;

    MouseInjectRequest req{ dx, dy, buttonFlags };
    DWORD ret = 0;
    const BOOL ok = DeviceIoControl(
        g_handle, kIoctlMouseInject,
        &req, sizeof(req),
        nullptr, 0,
        &ret, nullptr);
    if (!ok) {
        std::printf("[mouse] DeviceIoControl fail win=%lu\n", GetLastError());
    }
    return ok != FALSE;
}

} // namespace

bool init() {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_handle != INVALID_HANDLE_VALUE) return true;

    g_handle = CreateFileW(
        kDevicePath,
        GENERIC_READ | GENERIC_WRITE,
        0, nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    if (g_handle == INVALID_HANDLE_VALUE) {
        std::printf("[mouse] CreateFile fail win=%lu (driver cargado?)\n",
                    GetLastError());
        return false;
    }
    std::printf("[mouse] device abierto\n");
    return true;
}

void close() {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (g_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(g_handle);
        g_handle = INVALID_HANDLE_VALUE;
    }
}

bool attached() {
    std::lock_guard<std::mutex> lock(g_mtx);
    return g_handle != INVALID_HANDLE_VALUE;
}

bool move(std::int32_t dx, std::int32_t dy) {
    return send(static_cast<LONG>(dx), static_cast<ULONG>(dy), 0);
}

bool click(std::uint16_t buttonFlags) {
    return send(0, 0, static_cast<USHORT>(buttonFlags));
}

} // namespace input::mouse

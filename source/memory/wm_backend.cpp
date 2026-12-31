#include "wm_backend.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <vector>

namespace wm {

namespace {

// IOCTLs calculados del wm.h del driver: WM_CTL(fn) = (0x29 << 16) | (fn << 2).
constexpr DWORD kIoctlRead  = 0x292284; // WM_CTL(0x8A1)
constexpr DWORD kIoctlBase  = 0x292288; // WM_CTL(0x8A2)
constexpr DWORD kIoctlWrite = 0x292290; // WM_CTL(0x8A4)
constexpr DWORD kIoctlPeb   = 0x292294; // WM_CTL(0x8A5)

constexpr std::size_t kMaxTransfer = 0x10000; // WM_MAX_TRANSFER

constexpr wchar_t kDevicePath[] = L"\\\\.\\WmPort";

#pragma pack(push, 1)
struct WmPacket {
    std::uint32_t key;
    std::uint32_t size;
    std::uint32_t pid;
    std::uint32_t pad;
    std::uint64_t address;
};
#pragma pack(pop)
static_assert(sizeof(WmPacket) == 24, "WM_PACKET layout mismatch");

// La key la escribe el driver en el registry al startup. Es un DWORD
// derivado del BootId del sistema — persiste mientras el driver este cargado
// y cambia en cada reboot.
bool readRegistryKey(std::uint32_t& outKey) {
    HKEY key = nullptr;
    LONG st = RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                            L"SYSTEM\\WmPort",
                            0, KEY_READ | KEY_WOW64_64KEY, &key);
    if (st != ERROR_SUCCESS) {
        std::printf("[wm] RegOpenKeyEx(SYSTEM\\WmPort) fail %ld\n", st);
        return false;
    }
    DWORD type = 0;
    DWORD value = 0;
    DWORD size = sizeof(value);
    st = RegQueryValueExW(key, L"Key", nullptr, &type,
                          reinterpret_cast<LPBYTE>(&value), &size);
    RegCloseKey(key);
    if (st != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(value)) {
        std::printf("[wm] RegQueryValueEx(Key) fail %ld type=%lu\n", st, type);
        return false;
    }
    outKey = value;
    return true;
}

} // namespace

Backend::~Backend() { close(); }

bool Backend::init() {
    std::lock_guard<std::mutex> lock(mtx_);
    if (handle_) return true;

    if (!readRegistryKey(key_)) {
        std::printf("[wm] driver no cargado (no hay key en registry)\n");
        return false;
    }

    HANDLE h = CreateFileW(kDevicePath,
                           GENERIC_READ | GENERIC_WRITE,
                           0, nullptr,
                           OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::printf("[wm] CreateFile(%ls) fail win=%lu\n",
                    kDevicePath, GetLastError());
        return false;
    }
    handle_ = h;
    std::printf("[wm] device abierto, key=0x%08X\n", key_);
    return true;
}

bool Backend::attach(std::uint32_t pid) {
    std::lock_guard<std::mutex> lock(mtx_);
    if (!handle_) return false;
    pid_ = pid;
    attached_ = true;   // temporal: necesitamos attached_ para que query* dispare
    if (!queryImageBase(exeBase_) || exeBase_ == 0) {
        std::printf("[wm] attach: imageBase fail pid=%u\n", pid);
        attached_ = false;
        pid_ = 0;
        exeBase_ = 0;
        return false;
    }
    if (!queryPeb(peb_)) {
        std::printf("[wm] attach: peb fail pid=%u (continua sin moduleBase lookup)\n", pid);
        peb_ = 0;
    }
    std::printf("[wm] attached pid=%u exeBase=0x%016llX peb=0x%016llX\n",
                pid,
                (unsigned long long)exeBase_,
                (unsigned long long)peb_);
    return true;
}

void Backend::close() {
    std::lock_guard<std::mutex> lock(mtx_);
    if (handle_) {
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
    attached_ = false;
    pid_ = 0;
    exeBase_ = 0;
    peb_ = 0;
    key_ = 0;
}

bool Backend::queryImageBase(std::uint64_t& out) {
    out = 0;
    if (!handle_ || !attached_ || !pid_) return false;

    WmPacket pkt{};
    pkt.key = key_;
    pkt.pid = pid_;
    std::uint64_t result = 0;
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(static_cast<HANDLE>(handle_),
        kIoctlBase,
        &pkt, sizeof(pkt),
        &result, sizeof(result),
        &returned, nullptr);
    if (!ok || returned != sizeof(result)) {
        std::printf("[wm] IO_BASE fail win=%lu ret=%lu\n", GetLastError(), returned);
        return false;
    }
    out = result;
    return true;
}

bool Backend::queryPeb(std::uint64_t& out) {
    out = 0;
    if (!handle_ || !attached_ || !pid_) return false;

    WmPacket pkt{};
    pkt.key = key_;
    pkt.pid = pid_;
    std::uint64_t result = 0;
    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(static_cast<HANDLE>(handle_),
        kIoctlPeb,
        &pkt, sizeof(pkt),
        &result, sizeof(result),
        &returned, nullptr);
    if (!ok || returned != sizeof(result)) return false;
    out = result;
    return true;
}

bool Backend::readBytes(std::uint64_t address, void* out, std::size_t length) {
    std::lock_guard<std::mutex> lock(mtx_);
    if (!handle_ || !attached_ || !out || length == 0) return false;

    auto* dst = static_cast<std::uint8_t*>(out);
    std::size_t remaining = length;
    std::uint64_t cur = address;

    while (remaining > 0) {
        const std::size_t chunk = std::min(remaining, kMaxTransfer);
        WmPacket pkt{};
        pkt.key = key_;
        pkt.pid = pid_;
        pkt.size = static_cast<std::uint32_t>(chunk);
        pkt.address = cur;

        DWORD returned = 0;
        const BOOL ok = DeviceIoControl(static_cast<HANDLE>(handle_),
            kIoctlRead,
            &pkt, sizeof(pkt),
            dst, static_cast<DWORD>(chunk),
            &returned, nullptr);
        if (!ok || returned != chunk) {
            // No logeamos cada fail — las lecturas spurious estan en el flow
            // normal (pointers vencidos del snapshot). Solo retornamos false.
            return false;
        }
        dst += chunk;
        cur += chunk;
        remaining -= chunk;
    }
    return true;
}

bool Backend::writeBytes(std::uint64_t address, const void* src, std::size_t length) {
    std::lock_guard<std::mutex> lock(mtx_);
    if (!handle_ || !attached_ || !src || length == 0) return false;
    if (length > kMaxTransfer) return false;  // single IOCTL only por simplicidad

    // Input layout: WmPacket | bytes
    std::vector<std::uint8_t> buf(sizeof(WmPacket) + length);
    WmPacket pkt{};
    pkt.key = key_;
    pkt.pid = pid_;
    pkt.size = static_cast<std::uint32_t>(length);
    pkt.address = address;
    std::memcpy(buf.data(), &pkt, sizeof(pkt));
    std::memcpy(buf.data() + sizeof(pkt), src, length);

    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(static_cast<HANDLE>(handle_),
        kIoctlWrite,
        buf.data(), static_cast<DWORD>(buf.size()),
        nullptr, 0,
        &returned, nullptr);
    return ok != FALSE;
}

std::uint64_t Backend::moduleBase(const wchar_t* targetName) {
    if (!attached_) return 0;

    // Sin nombre → base del exe (ya cacheada en attach).
    if (!targetName || !*targetName) return exeBase_;
    if (!peb_) return 0;

    // PEB.Ldr @ +0x18, PEB_LDR_DATA.InLoadOrderModuleList @ +0x10
    const std::uint64_t ldr = readValue<std::uint64_t>(peb_ + 0x18);
    if (!ldr) return 0;
    const std::uint64_t listHead = ldr + 0x10;
    std::uint64_t cur = readValue<std::uint64_t>(listHead);

    const std::size_t targetLen = std::wcslen(targetName);

    for (int i = 0; i < 512 && cur && cur != listHead; ++i) {
        // LDR_DATA_TABLE_ENTRY.DllBase @ +0x30, BaseDllName @ +0x58 (UNICODE_STRING)
        const std::uint64_t dllBase = readValue<std::uint64_t>(cur + 0x30);
        const std::uint16_t nameLen = readValue<std::uint16_t>(cur + 0x58);
        const std::uint64_t namePtr = readValue<std::uint64_t>(cur + 0x60);

        if (dllBase && namePtr && nameLen > 0 && nameLen < 512) {
            wchar_t name[256]{};
            const std::size_t copy =
                std::min<std::size_t>(nameLen, (sizeof(name) - sizeof(wchar_t)));
            if (readBytes(namePtr, name, copy)) {
                name[copy / sizeof(wchar_t)] = L'\0';
                if (_wcsicmp(name, targetName) == 0) return dllBase;
                (void)targetLen; // reservado si decidimos filtrar por len primero
            }
        }
        cur = readValue<std::uint64_t>(cur);  // Flink
    }
    return 0;
}

Backend& instance() {
    static Backend g;
    return g;
}

} // namespace wm

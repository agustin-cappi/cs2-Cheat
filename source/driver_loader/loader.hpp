#pragma once

#include <windows.h>
#include <string>

namespace driverloader {

enum class StartResult {
    Ok,
    FileNotFound,
    SCMAccess,
    CreateFail,
    StartFail,
    TimedOut,
};

struct Status {
    StartResult code = StartResult::Ok;
    DWORD       winError = 0;
    std::wstring detail;
};

inline Status ensureRunning(const wchar_t* svcName, const wchar_t* sysPath) {
    Status st{};

    const DWORD attr  = GetFileAttributesW(sysPath);
    const bool  hasSys = (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);

    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ALL_ACCESS);
    if (!scm) {
        st.code = StartResult::SCMAccess;
        st.winError = GetLastError();
        return st;
    }

    SC_HANDLE svc = OpenServiceW(scm, svcName, SERVICE_ALL_ACCESS);

    // Si el service ya existe y esta RUNNING, el .sys en disco es irrelevante:
    // el driver vive en kernel memory y responde a IOCTLs. Caso tipico post
    // antivirus-ate-the-file sin reboot.
    if (svc) {
        SERVICE_STATUS_PROCESS probe{};
        DWORD probeBytes = 0;
        if (QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO,
                                  reinterpret_cast<LPBYTE>(&probe), sizeof(probe),
                                  &probeBytes)) {
            if (probe.dwCurrentState == SERVICE_RUNNING) {
                CloseServiceHandle(svc);
                CloseServiceHandle(scm);
                return st;  // Ok sin tocar el archivo
            }
        }
    }

    // A partir de aca sí necesitamos el .sys: para crear el service o para
    // arrancarlo desde cero.
    if (!hasSys) {
        if (svc) CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        st.code = StartResult::FileNotFound;
        st.winError = GetLastError();
        st.detail = sysPath;
        return st;
    }

    if (!svc) {
        svc = CreateServiceW(
            scm, svcName, svcName,
            SERVICE_ALL_ACCESS,
            SERVICE_KERNEL_DRIVER,
            SERVICE_DEMAND_START,
            SERVICE_ERROR_NORMAL,
            sysPath,
            nullptr, nullptr, nullptr, nullptr, nullptr);
        if (!svc) {
            st.code = StartResult::CreateFail;
            st.winError = GetLastError();
            CloseServiceHandle(scm);
            return st;
        }
    }

    if (!StartServiceW(svc, 0, nullptr)) {
        const DWORD err = GetLastError();
        if (err != ERROR_SERVICE_ALREADY_RUNNING) {
            st.code = StartResult::StartFail;
            st.winError = err;
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return st;
        }
    }

    SERVICE_STATUS_PROCESS ssp{};
    DWORD bytesNeeded = 0;
    const DWORD deadlineMs = GetTickCount() + 5000;
    while (GetTickCount() < deadlineMs) {
        if (QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO,
                                 reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp),
                                 &bytesNeeded)) {
            if (ssp.dwCurrentState == SERVICE_RUNNING) break;
        }
        Sleep(50);
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);

    if (ssp.dwCurrentState != SERVICE_RUNNING) {
        st.code = StartResult::TimedOut;
        st.winError = 0;
    }
    return st;
}

inline void stopService(const wchar_t* svcName) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return;
    SC_HANDLE svc = OpenServiceW(scm, svcName, SERVICE_STOP | SERVICE_QUERY_STATUS);
    if (svc) {
        SERVICE_STATUS ss{};
        ControlService(svc, SERVICE_CONTROL_STOP, &ss);
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
}

inline std::wstring errorMessage(const Status& st) {
    wchar_t buf[256]{};
    switch (st.code) {
    case StartResult::Ok:             return L"";
    case StartResult::FileNotFound:   return L"WinNotify.sys no encontrado junto al exe.";
    case StartResult::SCMAccess:      swprintf(buf, 256, L"No puedo abrir SCM (err %lu).", st.winError); break;
    case StartResult::CreateFail:     swprintf(buf, 256, L"CreateService fallo (err %lu).", st.winError); break;
    case StartResult::StartFail:
        if (st.winError == 577) return L"Driver no firmado o HVCI/VBS habilitado. Desactiva Memory Integrity.";
        if (st.winError == 1275) return L"Driver bloqueado por policy (Test Signing / HVCI).";
        swprintf(buf, 256, L"StartService fallo (err %lu).", st.winError);
        break;
    case StartResult::TimedOut:       return L"Driver no alcanzo RUNNING en 5s.";
    }
    return std::wstring(buf);
}

} // namespace driverloader

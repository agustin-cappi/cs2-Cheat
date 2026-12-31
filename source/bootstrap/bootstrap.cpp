#include "bootstrap.hpp"

#include <windows.h>
#include <shlwapi.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>

#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "ole32")
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "wbemuuid")

namespace bootstrap {

namespace {

// Lee un DWORD de HKLM. Devuelve defVal si no existe o no es REG_DWORD.
DWORD readDword(const wchar_t* subkey, const wchar_t* name, DWORD defVal) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subkey, 0,
                      KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS) {
        return defVal;
    }
    DWORD type = 0, val = defVal, size = sizeof(val);
    const LONG st = RegQueryValueExW(key, name, nullptr, &type,
                                     reinterpret_cast<LPBYTE>(&val), &size);
    RegCloseKey(key);
    if (st != ERROR_SUCCESS || type != REG_DWORD) return defVal;
    return val;
}

// Escribe un DWORD a HKLM (crea la key si no existe). Requiere admin.
bool writeDword(const wchar_t* subkey, const wchar_t* name, DWORD value) {
    HKEY key = nullptr;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, subkey, 0, nullptr,
                        REG_OPTION_NON_VOLATILE,
                        KEY_WRITE | KEY_WOW64_64KEY,
                        nullptr, &key, &disp) != ERROR_SUCCESS) {
        return false;
    }
    const LONG st = RegSetValueExW(key, name, 0, REG_DWORD,
                                   reinterpret_cast<const BYTE*>(&value),
                                   sizeof(value));
    RegCloseKey(key);
    return st == ERROR_SUCCESS;
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    PathRemoveFileSpecW(buf);
    return std::wstring(buf);
}

// Devuelve true si `\\.\WmPort` esta accesible (driver en kernel).
bool wmPortAlive() {
    const HANDLE h = CreateFileW(L"\\\\.\\WmPort",
        GENERIC_READ | GENERIC_WRITE,
        0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

// Prepara assets\stage.bin (kd2 lee el PE por path, extension libre) copiando
// desde assets\mr.bin. Devuelve path absoluto al archivo stage.
bool stageDriverFile(const std::wstring& dir, std::wstring& outPath) {
    const std::wstring src   = dir + L"\\assets\\mr.bin";
    const std::wstring stage = dir + L"\\assets\\stage.bin";

    if (GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::printf("[bootstrap] falta assets\\mr.bin en %ls\n", dir.c_str());
        return false;
    }
    if (!CopyFileW(src.c_str(), stage.c_str(), FALSE)) {
        const DWORD err = GetLastError();
        // ERROR_SHARING_VIOLATION (32) = ya esta cargado el .sys como imagen
        // kernel (filesystem lo locked). En ese caso el existing file sirve.
        if (err != ERROR_SHARING_VIOLATION) {
            std::printf("[bootstrap] CopyFile stage.bin fail win=%lu\n", err);
            return false;
        }
    }
    outPath = stage;
    return true;
}

// Corre assets\kd2.exe assets\stage.bin y devuelve su exit code.
DWORD runKdMapper(const std::wstring& dir) {
    const std::wstring kd2 = dir + L"\\assets\\kd2.exe";
    const std::wstring km  = dir + L"\\assets\\stage.bin";

    if (GetFileAttributesW(kd2.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::printf("[bootstrap] falta assets\\kd2.exe en %ls\n", dir.c_str());
        return static_cast<DWORD>(-1);
    }

    std::wstring cmdLine = L"\"" + kd2 + L"\" \"" + km + L"\"";
    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(kd2.c_str(), buf.data(),
        nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW,
        nullptr, dir.c_str(), &si, &pi);
    if (!ok) {
        std::printf("[bootstrap] CreateProcess(kd2.exe) fail win=%lu\n",
                    GetLastError());
        return static_cast<DWORD>(-1);
    }

    // kd2 tipicamente completa en 1-3s. Timeout 15s margen holgado.
    const DWORD wait = WaitForSingleObject(pi.hProcess, 15'000);
    DWORD code = static_cast<DWORD>(-1);
    if (wait == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &code);
    } else if (wait == WAIT_TIMEOUT) {
        std::printf("[bootstrap] kd2 timeout, killing\n");
        TerminateProcess(pi.hProcess, 1);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

// Lee Win32_DeviceGuard.VirtualizationBasedSecurityStatus via WMI in-process.
// Devuelve 0 (off), 1 (configured no running) o 2 (running). 0 tambien en
// cualquier error. Via COM: cero spawn de procesos, cero rastro en event log.
DWORD queryVbsStatus() {
    DWORD result = 0;
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool shouldUninit = (hr == S_OK);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE && hr != S_FALSE) return 0;

    IWbemLocator* loc = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IWbemLocator, reinterpret_cast<void**>(&loc))) || !loc) {
        if (shouldUninit) CoUninitialize();
        return 0;
    }

    IWbemServices* svc = nullptr;
    BSTR ns = SysAllocString(L"ROOT\\Microsoft\\Windows\\DeviceGuard");
    hr = loc->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &svc);
    SysFreeString(ns);
    loc->Release();
    if (FAILED(hr) || !svc) {
        if (shouldUninit) CoUninitialize();
        return 0;
    }

    CoSetProxyBlanket(svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
        RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE,
        nullptr, EOAC_NONE);

    BSTR lang  = SysAllocString(L"WQL");
    BSTR query = SysAllocString(
        L"SELECT VirtualizationBasedSecurityStatus FROM Win32_DeviceGuard");
    IEnumWbemClassObject* en = nullptr;
    hr = svc->ExecQuery(lang, query,
        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
        nullptr, &en);
    SysFreeString(lang);
    SysFreeString(query);
    svc->Release();
    if (FAILED(hr) || !en) {
        if (shouldUninit) CoUninitialize();
        return 0;
    }

    IWbemClassObject* obj = nullptr;
    ULONG ret = 0;
    if (SUCCEEDED(en->Next(2000, 1, &obj, &ret)) && ret == 1 && obj) {
        VARIANT vt;
        VariantInit(&vt);
        if (SUCCEEDED(obj->Get(L"VirtualizationBasedSecurityStatus", 0, &vt, nullptr, nullptr))) {
            if      (vt.vt == VT_I4)  result = static_cast<DWORD>(vt.lVal);
            else if (vt.vt == VT_UI4) result = vt.ulVal;
            else if (vt.vt == VT_I2)  result = static_cast<DWORD>(vt.iVal);
            else if (vt.vt == VT_UI2) result = vt.uiVal;
        }
        VariantClear(&vt);
        obj->Release();
    }
    en->Release();
    if (shouldUninit) CoUninitialize();
    return result;
}

// bcdedit /set hypervisorlaunchtype off. Requiere admin (ya lo somos por
// manifest). El cambio toma efecto al proximo reboot — no destruye el
// hypervisor en vivo, solo evita que arranque la proxima vez.
bool disableHypervisorLaunch() {
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"bcdedit.exe /set hypervisorlaunchtype off";
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        std::printf("[bootstrap] bcdedit CreateProcess fail win=%lu\n", GetLastError());
        return false;
    }
    WaitForSingleObject(pi.hProcess, 5000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    std::printf("[bootstrap] bcdedit exit=%lu\n", code);
    return code == 0;
}

} // namespace

Result prepareSystem() {
    // --- Check 1: Vulnerable Driver Blocklist + HVCI apagados ---
    const DWORD vdb  = readDword(
        L"SYSTEM\\CurrentControlSet\\Control\\CI\\Config",
        L"VulnerableDriverBlocklistEnable", 1);
    const DWORD hvci = readDword(
        L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
        L"Enabled", 1);

    std::printf("[bootstrap] vdb=%lu hvci=%lu\n", vdb, hvci);

    bool wroteKeys = false;
    if (vdb != 0) {
        if (!writeDword(L"SYSTEM\\CurrentControlSet\\Control\\CI\\Config",
                        L"VulnerableDriverBlocklistEnable", 0)) {
            MessageBoxW(nullptr,
                L"No pude escribir VulnerableDriverBlocklistEnable en HKLM. "
                L"Lanzaste el cheat sin privilegios?",
                L"cc - bootstrap", MB_ICONERROR | MB_OK);
            return Result::MapFailed;
        }
        wroteKeys = true;
    }
    if (hvci != 0) {
        if (!writeDword(
                L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
                L"Enabled", 0)) {
            MessageBoxW(nullptr,
                L"No pude escribir HVCI.Enabled en HKLM. "
                L"Lanzaste el cheat sin privilegios?",
                L"cc - bootstrap", MB_ICONERROR | MB_OK);
            return Result::MapFailed;
        }
        wroteKeys = true;
    }
    if (wroteKeys) {
        const int choice = MessageBoxW(nullptr,
            L"Windows tenia la Vulnerable Driver Blocklist y/o HVCI activos — "
            L"impedia mapear el driver.\n\n"
            L"Los apague en el registro. Para que Windows lo aplique necesito "
            L"rebootear.\n\n"
            L"\u00bfRebootear ahora?",
            L"cc - reboot requerido",
            MB_ICONINFORMATION | MB_YESNO | MB_DEFBUTTON1);
        if (choice == IDYES) {
            // Necesito SE_SHUTDOWN_NAME privilege (que ya tenemos por admin).
            HANDLE tok = nullptr;
            if (OpenProcessToken(GetCurrentProcess(),
                    TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
                TOKEN_PRIVILEGES tp{};
                tp.PrivilegeCount = 1;
                LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME,
                                      &tp.Privileges[0].Luid);
                tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                AdjustTokenPrivileges(tok, FALSE, &tp, 0, nullptr, nullptr);
                CloseHandle(tok);
            }
            InitiateSystemShutdownExW(nullptr,
                const_cast<LPWSTR>(L"Aplicando cambios del cheat"),
                5, TRUE, TRUE, SHTDN_REASON_MINOR_RECONFIG);
        }
        return Result::NeedsReboot;
    }

    // --- Check 1b: VBS runtime status (hypervisor activo) ---
    // Los registry keys de HVCI/VDB pueden decir 0 pero si el hypervisor de
    // Windows arranco (default en Win11 moderno con hypervisorlaunchtype=auto),
    // VBS sigue corriendo a nivel kernel y bloquea el map del driver vulnerable
    // — kd2 sale con exit -1. Lo chequeamos via WMI y apagamos el hypervisor
    // en el BCD, pidiendo reboot para que tome efecto.
    const DWORD vbs = queryVbsStatus();
    std::printf("[bootstrap] vbs status=%lu (0=off 1=configured 2=running)\n", vbs);

    if (vbs != 0) {
        if (!disableHypervisorLaunch()) {
            MessageBoxW(nullptr,
                L"VBS esta activo pero no pude ejecutar bcdedit para apagarlo. "
                L"Ejecuta manualmente en una PowerShell admin:\n\n"
                L"  bcdedit /set hypervisorlaunchtype off\n\n"
                L"y despues reinicia.",
                L"cc - bootstrap", MB_ICONERROR | MB_OK);
            return Result::MapFailed;
        }
        const int choice = MessageBoxW(nullptr,
            L"El hypervisor de Windows esta corriendo y mantiene VBS activo, "
            L"lo que bloquea el map del driver.\n\n"
            L"Ya lo apague en el BCD. Para que Windows lo aplique necesito "
            L"rebootear.\n\n"
            L"Para recuperar Hyper-V / WSL2 / Sandbox mas adelante:\n"
            L"  bcdedit /set hypervisorlaunchtype auto\n\n"
            L"\u00bfRebootear ahora?",
            L"cc - reboot requerido",
            MB_ICONINFORMATION | MB_YESNO | MB_DEFBUTTON1);
        if (choice == IDYES) {
            HANDLE tok = nullptr;
            if (OpenProcessToken(GetCurrentProcess(),
                    TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
                TOKEN_PRIVILEGES tp{};
                tp.PrivilegeCount = 1;
                LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME,
                                      &tp.Privileges[0].Luid);
                tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                AdjustTokenPrivileges(tok, FALSE, &tp, 0, nullptr, nullptr);
                CloseHandle(tok);
            }
            InitiateSystemShutdownExW(nullptr,
                const_cast<LPWSTR>(L"Aplicando cambios del cheat"),
                5, TRUE, TRUE, SHTDN_REASON_MINOR_RECONFIG);
        }
        return Result::NeedsReboot;
    }

    // --- Check 2: WmPort vivo? Si no, mapear ---
    if (wmPortAlive()) {
        std::printf("[bootstrap] WmPort ya vivo\n");
        return Result::Ok;
    }
    std::printf("[bootstrap] WmPort no esta cargado, mapeando...\n");

    const std::wstring dir = exeDir();
    std::wstring sysPath;
    if (!stageDriverFile(dir, sysPath)) {
        MessageBoxW(nullptr,
            L"Faltan archivos en assets\\. Rebuildeaste sin deploy?",
            L"cc - bootstrap", MB_ICONERROR | MB_OK);
        return Result::MapFailed;
    }

    const DWORD rc = runKdMapper(dir);
    std::printf("[bootstrap] kd2 exit=%lu\n", rc);

    // kd2 devuelve 0 en exito. Validamos ademas que el device aparezca.
    if (rc == 0 && wmPortAlive()) {
        // Post-map cleanup: el PE ya vive en kernel memory, la copia en
        // disco queda huerfana. Best-effort delete — si kd2 todavia mantiene
        // handle, Windows lo libera solo despues.
        const std::wstring km = dir + L"\\assets\\stage.bin";
        DeleteFileW(km.c_str());
        return Result::Ok;
    }

    // Puede que kd2 haya fallado o el symlink no alcanzo a crearse — damos
    // 1s de gracia.
    Sleep(1000);
    if (wmPortAlive()) return Result::Ok;

    wchar_t msg[512]{};
    _snwprintf_s(msg, _TRUNCATE,
        L"Mapper exit=%lu.\n\n"
        L"Causas comunes:\n"
        L"  - HVCI / Memory Integrity sigue activo (requiere reboot si lo apagaste recien)\n"
        L"  - Core Isolation / VBS activo\n"
        L"  - Secure Boot bloqueando firma del vulnerable driver\n"
        L"  - Reboot pendiente de una instalacion previa",
        rc);
    MessageBoxW(nullptr, msg,
        L"cc - fallo mapeo", MB_ICONERROR | MB_OK);
    return Result::MapFailed;
}

} // namespace bootstrap

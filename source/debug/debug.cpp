#include "debug.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <cstdio>
#include <cstring>
#include <io.h>
#include <fcntl.h>
#include <share.h>
#include <string>

#pragma comment(lib, "shlwapi")

namespace debug {

namespace {

Sink  g_sink = Sink::Off;
FILE* g_outRedir = nullptr;
FILE* g_errRedir = nullptr;

std::wstring exeDirectory() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    PathRemoveFileSpecW(buf);
    return std::wstring(buf);
}

bool hasFlagFile(const std::wstring& dir, const wchar_t* name) {
    const std::wstring p = dir + L"\\" + name;
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool cmdHas(const wchar_t* needle) {
    const wchar_t* cl = GetCommandLineW();
    if (!cl) return false;
    return wcsstr(cl, needle) != nullptr;
}

void disableCloseButton(HWND h) {
    if (!h) return;
    HMENU m = GetSystemMenu(h, FALSE);
    if (m) {
        DeleteMenu(m, SC_CLOSE, MF_BYCOMMAND);
        DrawMenuBar(h);
    }
}

bool openConsoleInternal() {
    if (!AllocConsole()) {
        // Puede fallar si ya hay consola del parent; igual intentamos adjuntar.
        AttachConsole(ATTACH_PARENT_PROCESS);
    }
    freopen_s(&g_outRedir, "CONOUT$", "w", stdout);
    freopen_s(&g_errRedir, "CONOUT$", "w", stderr);
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    SetConsoleTitleW(L"CS2 ESP — Debug Console");
    SetConsoleOutputCP(CP_UTF8);
    disableCloseButton(GetConsoleWindow());
    return g_outRedir != nullptr;
}

bool openLogFileInternal(const std::wstring& dir) {
    const std::wstring path = dir + L"\\cs2_cheat.log";
    // En subsystem WINDOWS sin consola, stdout/stderr no tienen fd backing.
    // AllocConsole + ocultar la ventana le da fds reales a stdout/stderr.
    // Despues sobre-escribimos esos fds con el del archivo.
    if (!AllocConsole()) {
        // Tal vez ya hay consola asignada (--debug corrio antes). OK.
    }
    ShowWindow(GetConsoleWindow(), SW_HIDE);
    freopen_s(&g_outRedir, "CONOUT$", "w", stdout);
    freopen_s(&g_errRedir, "CONOUT$", "w", stderr);

    FILE* f = _wfsopen(path.c_str(), L"w", _SH_DENYNO);
    if (!f) return false;
    const int fd = _fileno(f);
    if (fd < 0) { fclose(f); return false; }
    if (_dup2(fd, _fileno(stdout)) != 0) { fclose(f); return false; }
    _dup2(fd, _fileno(stderr));
    // Leak controlado: fclose(f) cerraria el OS handle via refcount
    // y stdout quedaria roto. Dejamos f vivo por toda la run.
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    g_outRedir = f;
    return true;
}

} // namespace

void init() {
    if (g_sink != Sink::Off) return;

    const std::wstring dir = exeDirectory();
    const bool wantDebug = cmdHas(L"--debug") || hasFlagFile(dir, L"debug.flag");
    const bool wantLog   = cmdHas(L"--log")   || hasFlagFile(dir, L"log.flag");

    if (wantDebug) {
        if (openConsoleInternal()) g_sink = Sink::Console;
    } else if (wantLog) {
        if (openLogFileInternal(dir)) g_sink = Sink::File;
    }

    if (g_sink != Sink::Off) {
        g_verbose.store(true);
        SYSTEMTIME st; GetLocalTime(&st);
        std::printf("[debug] CS2 ESP debug sink=%s @ %04u-%02u-%02u %02u:%02u:%02u\n",
            g_sink == Sink::Console ? "console" : "logfile",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        std::fflush(stdout);
    }
}

Sink sink() { return g_sink; }
bool enabled() { return g_sink != Sink::Off; }

bool openConsoleNow() {
    if (g_sink == Sink::Console) return true;

    const bool wasFile = (g_sink == Sink::File);
    if (!openConsoleInternal()) return false;
    g_sink = Sink::Console;
    g_verbose.store(true);
    std::printf("[debug] runtime console activada%s\n",
        wasFile ? " (prev: log file)" : "");
    std::fflush(stdout);
    return true;
}

} // namespace debug

#include "dumper.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "shlwapi")

namespace dumper {

namespace {

// Partiendo del dir del exe, sube hasta encontrar un subdir "cs2dump" con
// cs2-dumper.exe adentro. Cubre tanto el layout tipico (build/Release/exe,
// repo root 2 niveles arriba) como que el exe se mueva a otro lado del repo.
bool findDumper(std::wstring& outDir, std::wstring& outExe) {
    wchar_t cur[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, cur, MAX_PATH)) return false;
    PathRemoveFileSpecW(cur);

    for (int i = 0; i < 6; ++i) {
        wchar_t probe[MAX_PATH]{};
        PathCombineW(probe, cur, L"cs2dump\\cs2-dumper.exe");
        if (GetFileAttributesW(probe) != INVALID_FILE_ATTRIBUTES) {
            wchar_t dir[MAX_PATH]{};
            PathCombineW(dir, cur, L"cs2dump");
            outDir = dir;
            outExe = probe;
            return true;
        }
        wchar_t prev[MAX_PATH]{};
        wcsncpy_s(prev, cur, _TRUNCATE);
        if (!PathRemoveFileSpecW(cur)) break;
        if (wcscmp(cur, prev) == 0) break;  // ya estamos en el root
    }
    return false;
}

// Core: spawnea cs2-dumper, espera con `timeoutMs`, devuelve true si salio 0.
bool runOnce(unsigned timeoutMs) {
    std::wstring dumperDir;
    std::wstring dumperExe;
    if (!findDumper(dumperDir, dumperExe)) {
        std::printf("[dumper] cs2-dumper.exe no encontrado, skip\n");
        return false;
    }
    std::printf("[dumper] launching %ls (cwd=%ls)\n",
                dumperExe.c_str(), dumperDir.c_str());

    std::wstring cmdLine = L"\"" + dumperExe + L"\"";
    std::vector<wchar_t> buf(cmdLine.begin(), cmdLine.end());
    buf.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    BOOL ok = CreateProcessW(
        dumperExe.c_str(),
        buf.data(),
        nullptr, nullptr, FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        dumperDir.c_str(),
        &si, &pi);

    if (!ok) {
        std::printf("[dumper] CreateProcess fail win=%lu\n", GetLastError());
        return false;
    }

    const DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    bool success = false;
    if (wait == WAIT_TIMEOUT) {
        std::printf("[dumper] timeout %ums, killing\n", timeoutMs);
        TerminateProcess(pi.hProcess, 1);
    } else {
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        std::printf("[dumper] done exit=%lu\n", code);
        success = (code == 0);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return success;
}

} // namespace

void runAsync() {
    std::thread([]{ (void)runOnce(30'000); }).detach();
}

bool runSync(unsigned timeoutMs) {
    return runOnce(timeoutMs);
}

} // namespace dumper

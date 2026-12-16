#include <windows.h>
#include <shellscalingapi.h>
#include <shlwapi.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "../aimbot/aimbot.hpp"
#include "../config/config.hpp"
#include "../cs2/schema.hpp"
#include "../cs2/snapshot.hpp"
#include "../debug/debug.hpp"
#include "../driver_loader/loader.hpp"
#include "../esp/esp.hpp"
#include "../memory/process.hpp"
#include "../menu_ui/menu_ui.hpp"
#include "../overlay/overlay.hpp"
#include "../grenades/grenades.hpp"
#include "../offscreen/offscreen.hpp"
#include "../radar/radar.hpp"
#include "../rcs/rcs.hpp"
#include "../splash/splash.hpp"
#include "../trigger/trigger.hpp"
#include "../../menu/menu.hpp"
#include <sk.hxx>

#pragma comment(lib, "shcore")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "advapi32")

namespace {

void paintBridge(const overlay::Context& ctx) {
    esp::paint(ctx);
    // grenades::paint(ctx);  // TODO: reactivar cuando tengamos world collision real.
                              // El trail/preview actual sin BSP se ve feo. La lectura
                              // de projectile entities sigue viva en el snapshot — el
                              // radar los pinta top-down que es donde funciona bien.
    offscreen::paint(ctx);
    radar::paint(ctx);
}

std::wstring exeDirectory() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    PathRemoveFileSpecW(buf);
    return std::wstring(buf);
}

bool waitForProcess(const wchar_t* name, DWORD& outPid) {
    while (true) {
        if (splash::userClosed()) return false;
        outPid = km::find_process(name);
        if (outPid) return true;
        Sleep(300);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    debug::init();
    config::load();

    // Strings sensibles descencriptadas una vez al startup — en el binario
    // viven XOR'd, aqui las resolvemos en wstrings locales para toda la run.
    const std::wstring kProcessName = skCryptW(L"cs2.exe").decrypt();
    const std::wstring kServiceName = skCryptW(L"WinNotify").decrypt();
    const std::wstring kDriverFile  = skCryptW(L"WinNotify.sys").decrypt();

    const std::wstring exeDir = exeDirectory();
    std::printf("[main] exe dir: %ls\n", exeDir.c_str());

    splash::show();
    splash::setStatus(L"Cargando driver...");

    const std::wstring sysPath = exeDir + L"\\" + kDriverFile;
    std::printf("[main] driver .sys: %ls\n", sysPath.c_str());

    driverloader::Status dr = driverloader::ensureRunning(kServiceName.c_str(), sysPath.c_str());
    if (dr.code != driverloader::StartResult::Ok) {
        std::printf("[loader] FAIL code=%d win=%lu\n", (int)dr.code, dr.winError);
        splash::finishError(driverloader::errorMessage(dr).c_str());
        return 1;
    }
    std::printf("[loader] service RUNNING\n");

    splash::setStatus(L"Conectando con el driver...");
    if (!memory::g_process.init()) {
        splash::finishError(L"No puedo abrir \\\\.\\WinNotify. Driver cargado pero sin device.");
        driverloader::stopService(kServiceName.c_str());
        return 2;
    }

    splash::setStatus(L"Esperando Counter-Strike 2...");
    DWORD pid = 0;
    if (!waitForProcess(kProcessName.c_str(), pid)) {
        splash::close();
        driverloader::stopService(kServiceName.c_str());
        return 0;
    }

    splash::setStatus(L"Attach al proceso...");
    if (!memory::g_process.attach(kProcessName.c_str())) {
        std::printf("[main] attach FAIL pid=%lu\n", pid);
        splash::finishError(L"Attach a cs2.exe fallo.");
        driverloader::stopService(kServiceName.c_str());
        return 3;
    }
    std::printf("[main] attached pid=%lu exeBase=0x%016llX cr3=0x%016llX\n",
        (unsigned long)memory::g_process.pid(),
        (unsigned long long)memory::g_process.base(),
        (unsigned long long)memory::g_process.cr3());

    splash::setStatus(L"Iniciando snapshot...");
    if (!cs2::snap::start()) {
        splash::finishError(L"Snapshot start fallo.");
        wn::close();
        driverloader::stopService(kServiceName.c_str());
        return 4;
    }

    splash::setStatus(L"Activando overlay...");
    if (!overlay::g_overlay.start(paintBridge, pid)) {
        splash::finishError(L"Overlay start fallo.");
        cs2::snap::stop();
        wn::close();
        driverloader::stopService(kServiceName.c_str());
        return 5;
    }

    aimbot::init();
    trigger::init();

    splash::finishOk(L"ESP activo. INS menú | F9 aim | END salir", 1500);

    // Main loop a 500Hz (2ms tick). Aim / RCS / trigger corren cada tick para
    // minimizar staleness vs el snapshot (~125Hz). Menu WebView2 message pump
    // bajamos a ~50Hz (cada 10 ticks) — mas que suficiente para UI responsive
    // sin gastar la pump COM en vacio. Config::tick es cheap (atomic check),
    // corre cada tick. km::find_process cada 100 ticks (200ms) — no vale la
    // pena hacerlo mas frecuente.
    auto next = std::chrono::steady_clock::now();
    std::uint64_t loopTick = 0;
    while (true) {
        if (GetAsyncKeyState(VK_END) & 0x8000) break;
        if ((loopTick % 100) == 0 && !km::find_process(kProcessName.c_str())) break;

        menu::handleKeys();
        aimbot::tick();
        rcs::tick();
        trigger::tick();
        if ((loopTick % 10) == 0) menu_ui::tick();
        config::tick();

        ++loopTick;
        next += std::chrono::milliseconds(2);
        std::this_thread::sleep_until(next);
    }

    config::saveNow();
    trigger::reset();
    menu_ui::shutdown();
    aimbot::reset();
    overlay::g_overlay.stop();
    cs2::snap::stop();
    wn::close();
    driverloader::stopService(kServiceName.c_str());
    return 0;
}

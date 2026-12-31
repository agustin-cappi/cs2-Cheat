#include <windows.h>
#include <shellscalingapi.h>
#include <shlwapi.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

#include "../aimbot/aimbot.hpp"
#include "../bootstrap/bootstrap.hpp"
#include "../config/config.hpp"
#include "../cs2/schema.hpp"
#include "../cs2/snapshot.hpp"
#include "../debug/debug.hpp"
#include "../driver_loader/loader.hpp"
#include "../dumper/dumper.hpp"
#include "../esp/esp.hpp"
#include "../input/mouse_driver.hpp"
#include "../memory/process.hpp"
#include "../menu_ui/menu_ui.hpp"
#include "../schema_sync/schema_sync.hpp"
#include "../overlay/overlay.hpp"
#include "../grenades/grenades.hpp"
#include "../grenade_prediction/grenade_prediction.hpp"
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
    // grenades::paint(ctx) sigue off hasta tener BSP real — el trail 3D
    // atraviesa paredes. Los dots en el radar top-down (radar::paint) estan
    // vivos y se ven bien.
    grenade_prediction::paint(ctx);  // off por default; usa vischeck backend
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
        outPid = memory::findProcess(name);
        if (outPid) return true;
        Sleep(300);
    }
}

// Carga un driver via SCM + logea. Se usa solo para el mouse driver — el
// driver de memoria (WmPort) se mapea manualmente via kd2.exe antes.
bool loadDriver(const wchar_t* svcName, const wchar_t* sysPath, const wchar_t* label) {
    std::printf("[main] %ls .sys: %ls\n", label, sysPath);
    driverloader::Status dr = driverloader::ensureRunning(svcName, sysPath);
    if (dr.code != driverloader::StartResult::Ok) {
        std::printf("[loader] %ls FAIL code=%d win=%lu\n",
                    label, (int)dr.code, dr.winError);
        return false;
    }
    std::printf("[loader] %ls RUNNING\n", label);
    return true;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    debug::init();
    config::load();

    // Strings sensibles — en el binario viven XOR'd via skCrypt. El driver de
    // memoria (WmPort) se asume ya mapeado via kd2.exe antes de lanzar — no
    // es SCM-loadable. Solo cargamos el mouse driver por SCM.
    const std::wstring kProcessName   = skCryptW(L"cs2.exe").decrypt();
    const std::wstring kMouseService  = skCryptW(L"HidClassFilter").decrypt();
    const std::wstring kMouseSysFile  = skCryptW(L"assets\\in.bin").decrypt();

    const std::wstring exeDir = exeDirectory();
    std::printf("[main] exe dir: %ls\n", exeDir.c_str());

    splash::show();
    splash::setStatus(L"Chequeo inicial del sistema...");

    // Bootstrap: apaga VDB/HVCI si estan activos (requiere reboot despues) y
    // mapea el driver de memoria si todavia no esta cargado. Automatico — no
    // hace falta correr ningun script previo. Los .bat quedan en el repo como
    // fallback manual para dev.
    switch (bootstrap::prepareSystem()) {
    case bootstrap::Result::Ok:
        break;
    case bootstrap::Result::NeedsReboot:
        splash::close();
        return 0;   // el user rebootea, lanza de nuevo despues
    case bootstrap::Result::MapFailed:
    case bootstrap::Result::AlreadyMapped:
    default:
        splash::finishError(L"No pude preparar el sistema para el driver. "
                            L"Revisa el message box anterior.");
        return 1;
    }

    splash::setStatus(L"Cargando mouse driver...");

    const std::wstring mouseSysPath = exeDir + L"\\" + kMouseSysFile;
    if (!loadDriver(kMouseService.c_str(), mouseSysPath.c_str(), L"MOUSE")) {
        splash::finishError(L"No pude cargar el input driver.");
        return 1;
    }

    splash::setStatus(L"Conectando con el driver de memoria...");
    if (!memory::g_process.init()) {
        splash::finishError(L"El driver de memoria no pudo cargarse. "
                            L"Intenta relanzar el cheat.");
        driverloader::stopService(kMouseService.c_str());
        return 2;
    }
    if (!input::mouse::init()) {
        splash::finishError(L"No puedo abrir el device mouse. Driver cargado pero sin symlink.");
        memory::g_process.close();
        driverloader::stopService(kMouseService.c_str());
        return 2;
    }

    splash::setStatus(L"Esperando Counter-Strike 2...");
    DWORD pid = 0;
    if (!waitForProcess(kProcessName.c_str(), pid)) {
        splash::close();
        input::mouse::close();
        memory::g_process.close();
        driverloader::stopService(kMouseService.c_str());
        return 0;
    }

    // Dump SYNC: bloqueamos 1-2s para que los jsons sean del cs2.exe actual.
    // Esto garantiza que si Valve parcheo CS2 (y nuestros defaults quedaron
    // stale), la proxima run re-sincroniza offsets antes de intentar leer
    // memoria vieja. 10s timeout — corre tipicamente en <2s.
    splash::setStatus(L"Actualizando offsets del juego...");
    const bool dumpOk = dumper::runSync(10'000);
    if (!dumpOk) {
        std::printf("[main] dumper fallo o timeout — usando offsets cacheados\n");
    }

    splash::setStatus(L"Cargando schema...");
    const auto syncRes = schema_sync::apply();
    if (!syncRes.ok) {
        std::printf("[main] schema_sync no encontro JSONs, usando defaults\n");
    } else if (syncRes.globalsChanged + syncRes.fieldsChanged > 0) {
        std::printf("[main] schema offsets cambiaron vs defaults — %u globals + %u fields\n",
                    syncRes.globalsChanged, syncRes.fieldsChanged);
    }

    splash::setStatus(L"Attach al proceso...");
    if (!memory::g_process.attach(kProcessName.c_str())) {
        std::printf("[main] attach FAIL pid=%lu\n", pid);
        splash::finishError(L"Attach a cs2.exe fallo.");
        input::mouse::close();
        memory::g_process.close();
        driverloader::stopService(kMouseService.c_str());
        return 3;
    }
    std::printf("[main] attached pid=%lu exeBase=0x%016llX\n",
        (unsigned long)memory::g_process.pid(),
        (unsigned long long)memory::g_process.base());

    splash::setStatus(L"Iniciando snapshot...");
    if (!cs2::snap::start()) {
        splash::finishError(L"Snapshot start fallo.");
        input::mouse::close();
        memory::g_process.close();
        driverloader::stopService(kMouseService.c_str());
        return 4;
    }

    splash::setStatus(L"Activando overlay...");
    if (!overlay::g_overlay.start(paintBridge, pid)) {
        splash::finishError(L"Overlay start fallo.");
        cs2::snap::stop();
        input::mouse::close();
        memory::g_process.close();
        driverloader::stopService(kMouseService.c_str());
        return 5;
    }

    aimbot::init();
    trigger::init();

    splash::finishOk(L"ESP activo. INS menú | F9 aim | END salir", 1500);

    // Main loop a 500Hz (2ms tick). Aim / RCS / trigger corren cada tick para
    // minimizar staleness vs el snapshot (~125Hz). Menu WebView2 message pump
    // bajamos a ~50Hz (cada 10 ticks) — mas que suficiente para UI responsive
    // sin gastar la pump COM en vacio. Config::tick es cheap (atomic check),
    // corre cada tick. findProcess cada 100 ticks (200ms) — no vale la pena
    // hacerlo mas frecuente.
    auto next = std::chrono::steady_clock::now();
    std::uint64_t loopTick = 0;
    while (true) {
        if (GetAsyncKeyState(VK_END) & 0x8000) break;
        if ((loopTick % 100) == 0 && !memory::findProcess(kProcessName.c_str())) break;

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
    input::mouse::close();
    memory::g_process.close();
    driverloader::stopService(kMouseService.c_str());
    // Nota: no detenemos WmPort — fue cargado manualmente via kd2.exe y vive
    // en kernel memory. Se descarga con WM_IO_UNLOAD si se requiere limpiar,
    // pero tipicamente queda hasta el proximo reboot (y se reusa en sesiones
    // futuras del cheat).
    return 0;
}

#include "config.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#include "../aimbot/aimbot.hpp"
#include "../esp/esp.hpp"
#include "../grenades/grenades.hpp"
#include "../offscreen/offscreen.hpp"
#include "../radar/radar.hpp"
#include "../rcs/rcs.hpp"
#include "../trigger/trigger.hpp"

#pragma comment(lib, "shlwapi")

namespace config {

namespace {

using clock = std::chrono::steady_clock;

constexpr wchar_t kFileName[] = L"cs2_cheat.cfg";
constexpr auto    kDebounce   = std::chrono::milliseconds(500);

std::atomic<bool>              g_dirty{false};
std::atomic<clock::time_point> g_dirtySince{};
// Suprimir markDirty() durante load — de lo contrario cada applySet
// durante la carga marca dirty y re-escribe el archivo inmediatamente.
bool g_suppressDirty = false;

std::wstring configPath() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    PathRemoveFileSpecW(buf);
    return std::wstring(buf) + L"\\" + kFileName;
}

bool parseBool(std::string_view s) {
    return !s.empty() && (s[0] == '1' || s[0] == 't' || s[0] == 'T');
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back()  == ' ' || s.back()  == '\t' || s.back()  == '\r' || s.back()  == '\n'))
        s.remove_suffix(1);
    return s;
}

// Lee un float de un string_view sin alocar un std::string (atof pide null-term).
float toFloat(std::string_view s) {
    char buf[32];
    const std::size_t n = std::min(s.size(), sizeof(buf) - 1);
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
    return static_cast<float>(std::atof(buf));
}
int toInt(std::string_view s) {
    char buf[32];
    const std::size_t n = std::min(s.size(), sizeof(buf) - 1);
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
    return std::atoi(buf);
}

} // namespace

bool applySet(std::string_view key, std::string_view val) {
    // ESP
    if      (key == "esp.enabled")   esp::g_enabled.store(parseBool(val));
    else if (key == "esp.boxes")     esp::g_drawBoxes.store(parseBool(val));
    else if (key == "esp.hpBar")     esp::g_drawHpBar.store(parseBool(val));
    else if (key == "esp.name")      esp::g_drawName.store(parseBool(val));
    else if (key == "esp.snaplines") esp::g_drawSnaplines.store(parseBool(val));
    else if (key == "esp.bones")     esp::g_drawBones.store(parseBool(val));
    else if (key == "esp.boneDots")  esp::g_drawBoneDots.store(parseBool(val));
    else if (key == "esp.teamCheck") esp::g_teamCheck.store(parseBool(val));
    // AIM
    else if (key == "aim.enabled")   aimbot::g_enabled.store(parseBool(val));
    else if (key == "aim.hitbox")    aimbot::g_hitbox.store(toInt(val));
    else if (key == "aim.aimKey")    aimbot::g_aimKey.store(toInt(val));
    else if (key == "aim.fov")       aimbot::g_fov.store(toFloat(val));
    else if (key == "aim.speed")     aimbot::g_speed.store(toFloat(val));
    else if (key == "aim.sens")      aimbot::g_sensitivity.store(toFloat(val));
    else if (key == "aim.leadMs")    aimbot::g_leadMs.store(toFloat(val));
    else if (key == "aim.kd")        aimbot::g_kd.store(toFloat(val));
    else if (key == "aim.visCheck")  aimbot::g_visCheck.store(parseBool(val));
    else if (key == "aim.boneSmooth") aimbot::g_boneSmooth.store(toFloat(val));
    else if (key == "aim.pawnOcclusion")    aimbot::g_pawnOcclusion.store(parseBool(val));
    else if (key == "aim.pawnBlockerRadius") aimbot::g_pawnBlockerRadius.store(toFloat(val));
    // RADAR
    else if (key == "radar.enabled") radar::g_enabled.store(parseBool(val));
    else if (key == "radar.rotate")  radar::g_rotate.store(parseBool(val));
    else if (key == "radar.range")   radar::g_range.store(toFloat(val));
    // OFF-SCREEN
    else if (key == "off.enabled")   offscreen::g_enabled.store(parseBool(val));
    // GRENADES
    else if (key == "nades.enabled")       grenades::g_enabled.store(parseBool(val));
    else if (key == "nades.enemyOnly")     grenades::g_showEnemyOnly.store(parseBool(val));
    else if (key == "nades.showAoe")       grenades::g_showAoe.store(parseBool(val));
    else if (key == "nades.trailLength")   grenades::g_trailLength.store(toInt(val));
    else if (key == "nades.preview")       grenades::g_preview.store(parseBool(val));
    // RCS
    else if (key == "rcs.enabled")       rcs::g_enabled.store(parseBool(val));
    else if (key == "rcs.strength")      rcs::g_strength.store(toFloat(val));
    else if (key == "rcs.fov")           rcs::g_fov.store(toFloat(val));
    else if (key == "rcs.sens")          rcs::g_sens.store(toFloat(val));
    else if (key == "rcs.requireAimKey") rcs::g_requireAimKey.store(parseBool(val));
    // TRIGGER
    else if (key == "trig.enabled")    trigger::g_enabled.store(parseBool(val));
    else if (key == "trig.key")        trigger::g_triggerKey.store(toInt(val));
    else if (key == "trig.hitbox")     trigger::g_hitbox.store(toInt(val));
    else if (key == "trig.reactionMs") trigger::g_reactionMs.store(toInt(val));
    else if (key == "trig.burstMs")    trigger::g_burstMs.store(toInt(val));
    else if (key == "trig.cooldownMs") trigger::g_cooldownMs.store(toInt(val));
    else if (key == "trig.tolerance")  trigger::g_toleranceP.store(toFloat(val));
    else if (key == "trig.visCheck")   trigger::g_visCheck.store(parseBool(val));
    else return false;
    return true;
}

void markDirty() {
    if (g_suppressDirty) return;
    g_dirtySince.store(clock::now(), std::memory_order_relaxed);
    g_dirty.store(true, std::memory_order_relaxed);
}

static void writeToFile(const std::wstring& path) {
    const std::wstring tmp = path + L".tmp";

    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::printf("[config] CreateFile tmp FAIL err=%lu\n", GetLastError());
        return;
    }

    char buf[2048];
    const int n = std::snprintf(buf, sizeof(buf),
        "# cs2_cheat.cfg - auto-generated, edit at own risk\n"
        "# esp\n"
        "esp.enabled=%d\n"
        "esp.boxes=%d\n"
        "esp.hpBar=%d\n"
        "esp.name=%d\n"
        "esp.snaplines=%d\n"
        "esp.bones=%d\n"
        "esp.boneDots=%d\n"
        "esp.teamCheck=%d\n"
        "# aim\n"
        "aim.enabled=%d\n"
        "aim.hitbox=%d\n"
        "aim.aimKey=%d\n"
        "aim.fov=%.2f\n"
        "aim.speed=%.2f\n"
        "aim.sens=%.3f\n"
        "aim.leadMs=%.1f\n"
        "aim.kd=%.3f\n"
        "aim.visCheck=%d\n"
        "aim.boneSmooth=%.2f\n"
        "aim.pawnOcclusion=%d\n"
        "aim.pawnBlockerRadius=%.1f\n"
        "# radar\n"
        "radar.enabled=%d\n"
        "radar.rotate=%d\n"
        "radar.range=%.0f\n"
        "# off-screen\n"
        "off.enabled=%d\n"
        "# grenades\n"
        "nades.enabled=%d\n"
        "nades.enemyOnly=%d\n"
        "nades.showAoe=%d\n"
        "nades.trailLength=%d\n"
        "nades.preview=%d\n"
        "# rcs (recoil control)\n"
        "rcs.enabled=%d\n"
        "rcs.strength=%.2f\n"
        "rcs.fov=%.1f\n"
        "rcs.sens=%.3f\n"
        "rcs.requireAimKey=%d\n"
        "# trigger\n"
        "trig.enabled=%d\n"
        "trig.key=%d\n"
        "trig.hitbox=%d\n"
        "trig.reactionMs=%d\n"
        "trig.burstMs=%d\n"
        "trig.cooldownMs=%d\n"
        "trig.tolerance=%.1f\n"
        "trig.visCheck=%d\n",
        esp::g_enabled.load()       ? 1 : 0,
        esp::g_drawBoxes.load()     ? 1 : 0,
        esp::g_drawHpBar.load()     ? 1 : 0,
        esp::g_drawName.load()      ? 1 : 0,
        esp::g_drawSnaplines.load() ? 1 : 0,
        esp::g_drawBones.load()     ? 1 : 0,
        esp::g_drawBoneDots.load()  ? 1 : 0,
        esp::g_teamCheck.load()     ? 1 : 0,
        aimbot::g_enabled.load()    ? 1 : 0,
        aimbot::g_hitbox.load(),
        aimbot::g_aimKey.load(),
        aimbot::g_fov.load(),
        aimbot::g_speed.load(),
        aimbot::g_sensitivity.load(),
        aimbot::g_leadMs.load(),
        aimbot::g_kd.load(),
        aimbot::g_visCheck.load()   ? 1 : 0,
        aimbot::g_boneSmooth.load(),
        aimbot::g_pawnOcclusion.load() ? 1 : 0,
        aimbot::g_pawnBlockerRadius.load(),
        radar::g_enabled.load()     ? 1 : 0,
        radar::g_rotate.load()      ? 1 : 0,
        radar::g_range.load(),
        offscreen::g_enabled.load() ? 1 : 0,
        grenades::g_enabled.load()       ? 1 : 0,
        grenades::g_showEnemyOnly.load() ? 1 : 0,
        grenades::g_showAoe.load()       ? 1 : 0,
        grenades::g_trailLength.load(),
        grenades::g_preview.load()       ? 1 : 0,
        rcs::g_enabled.load()       ? 1 : 0,
        rcs::g_strength.load(),
        rcs::g_fov.load(),
        rcs::g_sens.load(),
        rcs::g_requireAimKey.load() ? 1 : 0,
        trigger::g_enabled.load()   ? 1 : 0,
        trigger::g_triggerKey.load(),
        trigger::g_hitbox.load(),
        trigger::g_reactionMs.load(),
        trigger::g_burstMs.load(),
        trigger::g_cooldownMs.load(),
        trigger::g_toleranceP.load(),
        trigger::g_visCheck.load()  ? 1 : 0
    );

    DWORD written = 0;
    WriteFile(h, buf, static_cast<DWORD>(n), &written, nullptr);
    CloseHandle(h);

    // Rename atomico: MoveFileExW con MOVEFILE_REPLACE_EXISTING — mas robusto
    // que delete+rename contra crashes mid-swap.
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        std::printf("[config] rename FAIL err=%lu\n", GetLastError());
        DeleteFileW(tmp.c_str());
        return;
    }
    std::printf("[config] saved (%d bytes)\n", n);
}

void saveNow() {
    writeToFile(configPath());
    g_dirty.store(false, std::memory_order_relaxed);
}

void tick() {
    if (!g_dirty.load(std::memory_order_relaxed)) return;
    const auto since = g_dirtySince.load(std::memory_order_relaxed);
    if (clock::now() - since < kDebounce) return;
    saveNow();
}

void load() {
    const std::wstring path = configPath();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::printf("[config] no file (first run? err=%lu)\n", GetLastError());
        return;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart == 0 || size.QuadPart > (1 << 20)) {
        CloseHandle(h);
        return;
    }
    std::string contents(static_cast<std::size_t>(size.QuadPart), '\0');
    DWORD readBytes = 0;
    if (!ReadFile(h, contents.data(), static_cast<DWORD>(size.QuadPart), &readBytes, nullptr)) {
        CloseHandle(h);
        std::printf("[config] ReadFile FAIL err=%lu\n", GetLastError());
        return;
    }
    CloseHandle(h);
    contents.resize(readBytes);

    g_suppressDirty = true;

    int applied = 0, skipped = 0;
    std::size_t pos = 0;
    while (pos < contents.size()) {
        const std::size_t nl = contents.find('\n', pos);
        const std::size_t end = (nl == std::string::npos) ? contents.size() : nl;
        std::string_view line(contents.data() + pos, end - pos);
        pos = end + 1;

        line = trim(line);
        if (line.empty() || line.front() == '#') continue;

        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) { ++skipped; continue; }

        const auto key = trim(line.substr(0, eq));
        const auto val = trim(line.substr(eq + 1));
        if (applySet(key, val)) ++applied; else ++skipped;
    }

    g_suppressDirty = false;
    g_dirty.store(false, std::memory_order_relaxed);
    std::printf("[config] loaded: %d applied, %d skipped\n", applied, skipped);
}

} // namespace config

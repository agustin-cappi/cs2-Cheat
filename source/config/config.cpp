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
#include "../grenade_prediction/grenade_prediction.hpp"
#include "../offscreen/offscreen.hpp"
#include "../radar/radar.hpp"
#include "../rcs/rcs.hpp"
#include "../trigger/trigger.hpp"

#include <sk.hxx>

#pragma comment(lib, "shlwapi")

namespace config {

namespace {

using clock = std::chrono::steady_clock;

constexpr wchar_t kFileName[] = L"state.cfg";
constexpr wchar_t kSubDir[]   = L"CC";
constexpr auto    kDebounce   = std::chrono::milliseconds(500);

std::atomic<bool>              g_dirty{false};
std::atomic<clock::time_point> g_dirtySince{};
// Suprimir markDirty() durante load — de lo contrario cada applySet
// durante la carga marca dirty y re-escribe el archivo inmediatamente.
bool g_suppressDirty = false;

// Resuelve %LOCALAPPDATA%\CC\ y lo crea si falta. Cualquier error devuelve
// string vacio y cae al fallback (exeDir) abajo.
std::wstring appDataDir() {
    wchar_t* env = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&env, &len, L"LOCALAPPDATA") != 0 || !env) return L"";
    std::wstring base(env);
    free(env);
    if (base.empty()) return L"";
    std::wstring dir = base + L"\\" + kSubDir;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring configPath() {
    const std::wstring dir = appDataDir();
    if (!dir.empty()) return dir + L"\\" + kFileName;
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

// Append helpers — construyen "<k>=<v>\n" via snprintf con format generico.
// El key llega desencriptado del skCrypt(...).decrypt() del call-site, asi
// solo los formats "%.*s=%d\n" / "%.*s=%.*f\n" quedan en .rdata, que son
// genericos y no delatan nada.
int emitInt(char* buf, int cap, int pos, const char* k, int klen, int v) {
    if (pos >= cap) return pos;
    const int n = std::snprintf(buf + pos, static_cast<std::size_t>(cap - pos),
                                "%.*s=%d\n", klen, k, v);
    return pos + (n > 0 ? n : 0);
}
int emitFlt(char* buf, int cap, int pos, const char* k, int klen, float v, int prec) {
    if (pos >= cap) return pos;
    const int n = std::snprintf(buf + pos, static_cast<std::size_t>(cap - pos),
                                "%.*s=%.*f\n", klen, k, prec, v);
    return pos + (n > 0 ? n : 0);
}

#define EMIT_INT(K, V)      pos = emitInt(buf, cap, pos, skCrypt(K).decrypt(), (int)sizeof(K) - 1, (V))
#define EMIT_BOOL(K, V)     EMIT_INT(K, (V) ? 1 : 0)
#define EMIT_FLT(K, V, P)   pos = emitFlt(buf, cap, pos, skCrypt(K).decrypt(), (int)sizeof(K) - 1, (V), (P))

#define TRY_BOOL(K, DST)    if (key == skCrypt(K).decrypt()) { (DST).store(parseBool(val)); return true; }
#define TRY_INT(K,  DST)    if (key == skCrypt(K).decrypt()) { (DST).store(toInt(val));    return true; }
#define TRY_FLT(K,  DST)    if (key == skCrypt(K).decrypt()) { (DST).store(toFloat(val));  return true; }

} // namespace

bool applySet(std::string_view key, std::string_view val) {
    // ESP
    TRY_BOOL("esp.enabled",   esp::g_enabled);
    TRY_BOOL("esp.boxes",     esp::g_drawBoxes);
    TRY_BOOL("esp.hpBar",     esp::g_drawHpBar);
    TRY_BOOL("esp.name",      esp::g_drawName);
    TRY_BOOL("esp.snaplines", esp::g_drawSnaplines);
    TRY_BOOL("esp.bones",     esp::g_drawBones);
    TRY_BOOL("esp.boneDots",  esp::g_drawBoneDots);
    TRY_BOOL("esp.teamCheck", esp::g_teamCheck);
    // AIM
    TRY_BOOL("aim.enabled",           aimbot::g_enabled);
    TRY_INT ("aim.hitbox",            aimbot::g_hitbox);
    TRY_INT ("aim.aimKey",            aimbot::g_aimKey);
    TRY_FLT ("aim.fov",               aimbot::g_fov);
    TRY_FLT ("aim.speed",             aimbot::g_speed);
    TRY_FLT ("aim.sens",              aimbot::g_sensitivity);
    TRY_FLT ("aim.leadMs",            aimbot::g_leadMs);
    TRY_FLT ("aim.kd",                aimbot::g_kd);
    TRY_BOOL("aim.visCheck",          aimbot::g_visCheck);
    TRY_FLT ("aim.boneSmooth",        aimbot::g_boneSmooth);
    TRY_BOOL("aim.pawnOcclusion",     aimbot::g_pawnOcclusion);
    TRY_FLT ("aim.pawnBlockerRadius", aimbot::g_pawnBlockerRadius);
    // RADAR
    TRY_BOOL("radar.enabled", radar::g_enabled);
    TRY_BOOL("radar.rotate",  radar::g_rotate);
    TRY_FLT ("radar.range",   radar::g_range);
    // OFF-SCREEN
    TRY_BOOL("off.enabled",   offscreen::g_enabled);
    // GRENADES
    TRY_BOOL("nades.enabled",     grenades::g_enabled);
    TRY_BOOL("nades.enemyOnly",   grenades::g_showEnemyOnly);
    TRY_BOOL("nades.showAoe",     grenades::g_showAoe);
    TRY_INT ("nades.trailLength", grenades::g_trailLength);
    TRY_BOOL("nades.preview",     grenades::g_preview);
    // GRENADE PREDICTION
    TRY_BOOL("nadepred.enabled",   grenade_prediction::g_enabled);
    TRY_BOOL("nadepred.bounces",   grenade_prediction::g_showBounces);
    TRY_BOOL("nadepred.endMark",   grenade_prediction::g_showEndMark);
    TRY_FLT ("nadepred.lineWidth", grenade_prediction::g_lineWidth);
    // RCS
    TRY_BOOL("rcs.enabled",       rcs::g_enabled);
    TRY_FLT ("rcs.strength",      rcs::g_strength);
    TRY_FLT ("rcs.fov",           rcs::g_fov);
    TRY_FLT ("rcs.sens",          rcs::g_sens);
    TRY_BOOL("rcs.requireAimKey", rcs::g_requireAimKey);
    // TRIGGER
    TRY_BOOL("trig.enabled",    trigger::g_enabled);
    TRY_INT ("trig.key",        trigger::g_triggerKey);
    TRY_INT ("trig.hitbox",     trigger::g_hitbox);
    TRY_INT ("trig.reactionMs", trigger::g_reactionMs);
    TRY_INT ("trig.burstMs",    trigger::g_burstMs);
    TRY_INT ("trig.cooldownMs", trigger::g_cooldownMs);
    TRY_FLT ("trig.tolerance",  trigger::g_toleranceP);
    TRY_BOOL("trig.visCheck",   trigger::g_visCheck);
    return false;
}

#undef TRY_BOOL
#undef TRY_INT
#undef TRY_FLT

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
    const int cap = static_cast<int>(sizeof(buf));
    int pos = 0;

    EMIT_BOOL("esp.enabled",   esp::g_enabled.load());
    EMIT_BOOL("esp.boxes",     esp::g_drawBoxes.load());
    EMIT_BOOL("esp.hpBar",     esp::g_drawHpBar.load());
    EMIT_BOOL("esp.name",      esp::g_drawName.load());
    EMIT_BOOL("esp.snaplines", esp::g_drawSnaplines.load());
    EMIT_BOOL("esp.bones",     esp::g_drawBones.load());
    EMIT_BOOL("esp.boneDots",  esp::g_drawBoneDots.load());
    EMIT_BOOL("esp.teamCheck", esp::g_teamCheck.load());

    EMIT_BOOL("aim.enabled",           aimbot::g_enabled.load());
    EMIT_INT ("aim.hitbox",            aimbot::g_hitbox.load());
    EMIT_INT ("aim.aimKey",            aimbot::g_aimKey.load());
    EMIT_FLT ("aim.fov",               aimbot::g_fov.load(), 2);
    EMIT_FLT ("aim.speed",             aimbot::g_speed.load(), 2);
    EMIT_FLT ("aim.sens",              aimbot::g_sensitivity.load(), 3);
    EMIT_FLT ("aim.leadMs",            aimbot::g_leadMs.load(), 1);
    EMIT_FLT ("aim.kd",                aimbot::g_kd.load(), 3);
    EMIT_BOOL("aim.visCheck",          aimbot::g_visCheck.load());
    EMIT_FLT ("aim.boneSmooth",        aimbot::g_boneSmooth.load(), 2);
    EMIT_BOOL("aim.pawnOcclusion",     aimbot::g_pawnOcclusion.load());
    EMIT_FLT ("aim.pawnBlockerRadius", aimbot::g_pawnBlockerRadius.load(), 1);

    EMIT_BOOL("radar.enabled", radar::g_enabled.load());
    EMIT_BOOL("radar.rotate",  radar::g_rotate.load());
    EMIT_FLT ("radar.range",   radar::g_range.load(), 0);

    EMIT_BOOL("off.enabled",   offscreen::g_enabled.load());

    EMIT_BOOL("nades.enabled",     grenades::g_enabled.load());
    EMIT_BOOL("nades.enemyOnly",   grenades::g_showEnemyOnly.load());
    EMIT_BOOL("nades.showAoe",     grenades::g_showAoe.load());
    EMIT_INT ("nades.trailLength", grenades::g_trailLength.load());
    EMIT_BOOL("nades.preview",     grenades::g_preview.load());

    EMIT_BOOL("nadepred.enabled",   grenade_prediction::g_enabled.load());
    EMIT_BOOL("nadepred.bounces",   grenade_prediction::g_showBounces.load());
    EMIT_BOOL("nadepred.endMark",   grenade_prediction::g_showEndMark.load());
    EMIT_FLT ("nadepred.lineWidth", grenade_prediction::g_lineWidth.load(), 1);

    EMIT_BOOL("rcs.enabled",       rcs::g_enabled.load());
    EMIT_FLT ("rcs.strength",      rcs::g_strength.load(), 2);
    EMIT_FLT ("rcs.fov",           rcs::g_fov.load(), 1);
    EMIT_FLT ("rcs.sens",          rcs::g_sens.load(), 3);
    EMIT_BOOL("rcs.requireAimKey", rcs::g_requireAimKey.load());

    EMIT_BOOL("trig.enabled",    trigger::g_enabled.load());
    EMIT_INT ("trig.key",        trigger::g_triggerKey.load());
    EMIT_INT ("trig.hitbox",     trigger::g_hitbox.load());
    EMIT_INT ("trig.reactionMs", trigger::g_reactionMs.load());
    EMIT_INT ("trig.burstMs",    trigger::g_burstMs.load());
    EMIT_INT ("trig.cooldownMs", trigger::g_cooldownMs.load());
    EMIT_FLT ("trig.tolerance",  trigger::g_toleranceP.load(), 1);
    EMIT_BOOL("trig.visCheck",   trigger::g_visCheck.load());

    DWORD written = 0;
    WriteFile(h, buf, static_cast<DWORD>(pos), &written, nullptr);
    CloseHandle(h);

    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        std::printf("[config] rename FAIL err=%lu\n", GetLastError());
        DeleteFileW(tmp.c_str());
        return;
    }
    std::printf("[config] saved (%d bytes)\n", pos);
}

#undef EMIT_INT
#undef EMIT_BOOL
#undef EMIT_FLT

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

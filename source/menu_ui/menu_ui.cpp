#include "menu_ui.hpp"
#include "menu_html.hpp"

#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

// WebView2 headers. En MinGW cargamos WebView2Loader.dll en runtime via
// LoadLibrary y usamos los IIDs explicit-declared del header (no __uuidof).
#include <objbase.h>
#include "WebView2.h"

#include "../aimbot/aimbot.hpp"
#include "../config/config.hpp"
#include "../esp/esp.hpp"
#include "../cs2/schema.hpp"
#include "../cs2/snapshot.hpp"
#include "../math/math.hpp"
#include "../grenades/grenades.hpp"
#include "../grenade_prediction/grenade_prediction.hpp"
#include "../offscreen/offscreen.hpp"
#include "../overlay/overlay.hpp"
#include "../radar/radar.hpp"
#include "../rcs/rcs.hpp"
#include "../stealth/stealth.hpp"
#include "../trigger/trigger.hpp"

#include <chrono>

#pragma comment(lib, "ole32.lib")

namespace menu_ui {

namespace {

using PFN_CreateCoreWebView2EnvironmentWithOptions = HRESULT (STDMETHODCALLTYPE *)(
    PCWSTR browserExecutableFolder,
    PCWSTR userDataFolder,
    ICoreWebView2EnvironmentOptions* environmentOptions,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* environmentCreatedHandler);

// kWindowClass viene de stealth::menuClass() — randomizado por run.
// Titulo vacio: nada que un GetWindowText pueda matchear.
constexpr wchar_t kWindowTitle[] = L"";
constexpr int     kWinWidth      = 900;
constexpr int     kWinHeight     = 600;

std::atomic<bool> g_initialized{false};
std::atomic<bool> g_visible{false};
std::atomic<bool> g_ready{false};

HMODULE                       g_loader   = nullptr;
HWND                          g_hwnd     = nullptr;
ICoreWebView2Controller*      g_ctrl     = nullptr;
ICoreWebView2*                g_webview  = nullptr;
ICoreWebView2Environment*     g_env      = nullptr;
EventRegistrationToken        g_msgToken = {};

// ─── UTF helpers ─────────────────────────────────────────────────────────────

std::wstring utf8ToWide(const char* s) {
    if (!s || !*s) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
    return out;
}

std::string wideToUtf8(const wchar_t* s) {
    if (!s || !*s) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out.data(), n, nullptr, nullptr);
    return out;
}

// ─── Comando parser ──────────────────────────────────────────────────────────
// Protocolo: "set:<key>:<val>" o "ready" o "cycle:<what>".
// key es dot-path (esp.boxes, aim.fov). val es "0"/"1" para bool, "<int>" o
// "<float>" numerico.

void applyCommand(std::string_view op, std::string_view key, std::string_view val) {
    if (op == "set") {
        if (!config::applySet(key, val)) {
            std::printf("[menu_ui] unknown key '%.*s'\n",
                        static_cast<int>(key.size()), key.data());
            return;
        }
        config::markDirty();
    } else if (op == "cycle") {
        if (key == "aimKey") {
            aimbot::cycleAimKey();
            config::markDirty();
        }
    } else if (op == "ready") {
        // handled in caller
    } else {
        std::printf("[menu_ui] unknown op '%.*s'\n",
                    static_cast<int>(op.size()), op.data());
    }
}

void pushCurrentState();
void pushTelemetry();

using telemetry_clock = std::chrono::steady_clock;
telemetry_clock::time_point g_lastTelemetry{};
constexpr auto kTelemetryInterval = std::chrono::milliseconds(500);

void dispatchMessage(const std::wstring& wmsg) {
    const std::string msg = wideToUtf8(wmsg.c_str());
    if (msg == "ready") {
        g_ready.store(true);
        pushCurrentState();
        return;
    }
    // split "op:key:val"
    const auto p1 = msg.find(':');
    if (p1 == std::string::npos) {
        std::printf("[menu_ui] bad msg (no op): %s\n", msg.c_str());
        return;
    }
    std::string_view op(msg.data(), p1);
    const auto p2 = msg.find(':', p1 + 1);
    if (p2 == std::string::npos) {
        // "cycle:aimKey" shape (no value)
        std::string_view key(msg.data() + p1 + 1, msg.size() - p1 - 1);
        applyCommand(op, key, {});
        return;
    }
    std::string_view key(msg.data() + p1 + 1, p2 - p1 - 1);
    std::string_view val(msg.data() + p2 + 1, msg.size() - p2 - 1);
    applyCommand(op, key, val);
}

// Builds JS snippet: window.applyState({...}) con el estado actual.
void pushCurrentState() {
    if (!g_webview) return;

    char buf[2048];
    const int fov    = static_cast<int>(aimbot::g_fov.load() * 10);
    const int speed  = static_cast<int>(aimbot::g_speed.load() * 10);
    const int sens   = static_cast<int>(aimbot::g_sensitivity.load() * 100);
    const int lead   = static_cast<int>(aimbot::g_leadMs.load());
    const int kd     = static_cast<int>(aimbot::g_kd.load() * 100);
    const int bsm    = static_cast<int>(aimbot::g_boneSmooth.load() * 100);
    const int rrange = static_cast<int>(radar::g_range.load());
    const int ttol   = static_cast<int>(trigger::g_toleranceP.load() * 10);
    const int rstren = static_cast<int>(rcs::g_strength.load() * 100);
    const int rfov   = static_cast<int>(rcs::g_fov.load());
    const int rsens  = static_cast<int>(rcs::g_sens.load() * 100);
    const int npLw   = static_cast<int>(grenade_prediction::g_lineWidth.load() * 10);

    // Hand-built JSON — chico, sin libs. Floats con 1-2 decimales via /10 o /100.
    std::snprintf(buf, sizeof(buf),
        "window.applyState({"
        "esp:{"
        "enabled:%d,boxes:%d,hpBar:%d,name:%d,snaplines:%d,bones:%d,boneDots:%d,teamCheck:%d"
        "},"
        "aim:{"
        "enabled:%d,hitbox:%d,aimKey:%d,fov:%d.%d,speed:%d.%d,sens:%d.%02d,"
        "leadMs:%d,kd:0.%02d,visCheck:%d,boneSmooth:0.%02d,"
        "pawnOcclusion:%d,pawnBlockerRadius:%d"
        "},"
        "radar:{"
        "enabled:%d,rotate:%d,range:%d"
        "},"
        "off:{enabled:%d},"
        "nades:{enabled:%d,enemyOnly:%d,showAoe:%d,preview:%d},"
        "nadepred:{enabled:%d,bounces:%d,endMark:%d,lineWidth:%d.%d},"
        "rcs:{enabled:%d,requireAimKey:%d,strength:%d.%02d,fov:%d,sens:%d.%02d},"
        "trig:{"
        "enabled:%d,key:%d,hitbox:%d,tolerance:%d.%d,"
        "reactionMs:%d,burstMs:%d,cooldownMs:%d,visCheck:%d"
        "}"
        "});",
        esp::g_enabled.load()     ? 1 : 0,
        esp::g_drawBoxes.load()   ? 1 : 0,
        esp::g_drawHpBar.load()   ? 1 : 0,
        esp::g_drawName.load()    ? 1 : 0,
        esp::g_drawSnaplines.load() ? 1 : 0,
        esp::g_drawBones.load()   ? 1 : 0,
        esp::g_drawBoneDots.load() ? 1 : 0,
        esp::g_teamCheck.load()   ? 1 : 0,
        aimbot::g_enabled.load()  ? 1 : 0,
        aimbot::g_hitbox.load(),
        aimbot::g_aimKey.load(),
        fov / 10, fov % 10,
        speed / 10, speed % 10,
        sens / 100, sens % 100,
        lead,
        kd,
        aimbot::g_visCheck.load() ? 1 : 0,
        bsm,
        aimbot::g_pawnOcclusion.load() ? 1 : 0,
        static_cast<int>(aimbot::g_pawnBlockerRadius.load()),
        radar::g_enabled.load() ? 1 : 0,
        radar::g_rotate.load()  ? 1 : 0,
        rrange,
        offscreen::g_enabled.load() ? 1 : 0,
        grenades::g_enabled.load() ? 1 : 0,
        grenades::g_showEnemyOnly.load() ? 1 : 0,
        grenades::g_showAoe.load() ? 1 : 0,
        grenades::g_preview.load() ? 1 : 0,
        grenade_prediction::g_enabled.load()     ? 1 : 0,
        grenade_prediction::g_showBounces.load() ? 1 : 0,
        grenade_prediction::g_showEndMark.load() ? 1 : 0,
        npLw / 10, npLw % 10,
        rcs::g_enabled.load() ? 1 : 0,
        rcs::g_requireAimKey.load() ? 1 : 0,
        rstren / 100, rstren % 100,
        rfov,
        rsens / 100, rsens % 100,
        trigger::g_enabled.load() ? 1 : 0,
        trigger::g_triggerKey.load(),
        trigger::g_hitbox.load(),
        ttol / 10, ttol % 10,
        trigger::g_reactionMs.load(),
        trigger::g_burstMs.load(),
        trigger::g_cooldownMs.load(),
        trigger::g_visCheck.load() ? 1 : 0
    );

    const std::wstring wjs = utf8ToWide(buf);
    g_webview->ExecuteScript(wjs.c_str(), nullptr);
}

// Telemetria live — se pushea cada 500ms mientras el menu este visible. Datos
// derivados del snapshot actual + metrics del overlay; cheap de computar.
void pushTelemetry() {
    if (!g_webview) return;

    const cs2::snap::Frame snap = cs2::snap::Frame::get();

    // FPS del overlay desde el loop time promediado (EMA).
    const float loopUs = overlay::g_metrics.loop_us.load();
    const int   fps    = (loopUs > 10.0f) ? static_cast<int>(1'000'000.0f / loopUs) : 0;

    // Snap age en ms vs el stamp del frame leido.
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - snap.stamp).count();
    const int snapAgeMs = static_cast<int>(age);

    // Enemies visibles: w2s succeeds + dentro screen + vivo + enemigo.
    const int sw = overlay::g_overlay.width();
    const int sh = overlay::g_overlay.height();
    int visible = 0;
    if (sw > 0 && sh > 0) {
        using namespace cs2::schema::Bones;
        const float fsw = static_cast<float>(sw);
        const float fsh = static_cast<float>(sh);
        for (const auto& p : snap.players) {
            if (p.isLocal || p.pawn == 0)         continue;
            if (p.health <= 0 || p.dormant)       continue;
            if (p.team == snap.localTeam)         continue;
            if (!p.bonesOk)                       continue;
            math::VEC2 sp{};
            if (math::worldToScreen(snap.viewMatrix, p.bones[spine_2], fsw, fsh, sp) &&
                sp.x > 0 && sp.x < fsw && sp.y > 0 && sp.y < fsh) {
                ++visible;
            }
        }
    }

    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "window.applyTelemetry({"
        "fps:%d,hz:%u,snapAgeMs:%d,"
        "players:%zu,enemies:%u,visible:%d,"
        "localHp:%d,localTeam:%u,localAlive:%d"
        "});",
        fps,
        snap.pollHz,
        snapAgeMs,
        snap.players.size(),
        snap.enemies,
        visible,
        snap.localHealth,
        static_cast<unsigned>(snap.localTeam),
        snap.localAlive ? 1 : 0
    );

    const std::wstring wjs = utf8ToWide(buf);
    g_webview->ExecuteScript(wjs.c_str(), nullptr);
}

// ─── COM callback: WebMessageReceived ───────────────────────────────────────

class WebMessageHandler : public ICoreWebView2WebMessageReceivedEventHandler {
public:
    WebMessageHandler() : m_ref(1) {}
    virtual ~WebMessageHandler() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualGUID(riid, IID_ICoreWebView2WebMessageReceivedEventHandler) ||
            IsEqualGUID(riid, IID_IUnknown)) {
            *out = static_cast<ICoreWebView2WebMessageReceivedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&m_ref);
        if (n == 0) delete this;
        return static_cast<ULONG>(n);
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* /*sender*/,
                                      ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (!args) return S_OK;
        LPWSTR text = nullptr;
        if (SUCCEEDED(args->TryGetWebMessageAsString(&text)) && text) {
            std::wstring msg(text);
            CoTaskMemFree(text);
            dispatchMessage(msg);
        }
        return S_OK;
    }
private:
    volatile LONG m_ref;
};

// ─── COM callback: EnvCreated / CtrlCreated ──────────────────────────────────

class EnvCreatedHandler : public ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler {
public:
    using Fn = HRESULT(*)(HRESULT, ICoreWebView2Environment*);
    explicit EnvCreatedHandler(Fn fn) : m_fn(fn), m_ref(1) {}
    virtual ~EnvCreatedHandler() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualGUID(riid, IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler) ||
            IsEqualGUID(riid, IID_IUnknown)) {
            *out = static_cast<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&m_ref);
        if (n == 0) delete this;
        return static_cast<ULONG>(n);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT err, ICoreWebView2Environment* env) override {
        return m_fn(err, env);
    }
private:
    Fn m_fn;
    volatile LONG m_ref;
};

class CtrlCreatedHandler : public ICoreWebView2CreateCoreWebView2ControllerCompletedHandler {
public:
    using Fn = HRESULT(*)(HRESULT, ICoreWebView2Controller*);
    explicit CtrlCreatedHandler(Fn fn) : m_fn(fn), m_ref(1) {}
    virtual ~CtrlCreatedHandler() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualGUID(riid, IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler) ||
            IsEqualGUID(riid, IID_IUnknown)) {
            *out = static_cast<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&m_ref);
        if (n == 0) delete this;
        return static_cast<ULONG>(n);
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT err, ICoreWebView2Controller* ctrl) override {
        return m_fn(err, ctrl);
    }
private:
    Fn m_fn;
    volatile LONG m_ref;
};

// ─── WndProc ─────────────────────────────────────────────────────────────────

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_SIZE:
        if (g_ctrl) {
            RECT rc; GetClientRect(hwnd, &rc);
            g_ctrl->put_Bounds(rc);
        }
        return 0;
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        g_visible.store(false);
        return 0;  // reusamos ventana en el proximo toggle
    case WM_DESTROY:
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

// ─── Async init callbacks ────────────────────────────────────────────────────

HRESULT STDMETHODCALLTYPE onControllerCreated(HRESULT err, ICoreWebView2Controller* ctrl) {
    if (FAILED(err) || !ctrl) {
        std::printf("[menu_ui] controller create FAIL hr=0x%lx\n", err);
        return err;
    }
    g_ctrl = ctrl;
    g_ctrl->AddRef();

    g_ctrl->get_CoreWebView2(&g_webview);
    if (!g_webview) {
        std::printf("[menu_ui] get_CoreWebView2 FAIL\n");
        return E_FAIL;
    }

    // Registrar handler ANTES de navegar — el JS manda "ready" muy rapido.
    auto* msgHandler = new WebMessageHandler();
    HRESULT hr = g_webview->add_WebMessageReceived(msgHandler, &g_msgToken);
    msgHandler->Release();
    if (FAILED(hr)) {
        std::printf("[menu_ui] add_WebMessageReceived FAIL hr=0x%lx\n", hr);
    }

    RECT rc; GetClientRect(g_hwnd, &rc);
    g_ctrl->put_Bounds(rc);

    const std::wstring html = utf8ToWide(kMenuHtml);
    hr = g_webview->NavigateToString(html.c_str());
    if (FAILED(hr)) {
        std::printf("[menu_ui] NavigateToString FAIL hr=0x%lx\n", hr);
    }
    std::printf("[menu_ui] webview ready, html loaded (%zu bytes)\n", html.size());
    return S_OK;
}

HRESULT STDMETHODCALLTYPE onEnvironmentCreated(HRESULT err, ICoreWebView2Environment* env) {
    if (FAILED(err) || !env) {
        std::printf("[menu_ui] env create FAIL hr=0x%lx\n", err);
        return err;
    }
    g_env = env;
    g_env->AddRef();
    auto* handler = new CtrlCreatedHandler(&onControllerCreated);
    HRESULT hr = g_env->CreateCoreWebView2Controller(g_hwnd, handler);
    handler->Release();
    if (FAILED(hr)) {
        std::printf("[menu_ui] CreateCoreWebView2Controller FAIL hr=0x%lx\n", hr);
    }
    return hr;
}

bool createWindow() {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = wndProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    const wchar_t* klass = stealth::menuClass();
    wc.lpszClassName = klass;
    RegisterClassExW(&wc);

    const int sw = GetSystemMetrics(SM_CXSCREEN);
    const int sh = GetSystemMetrics(SM_CYSCREEN);
    g_hwnd = CreateWindowExW(
        WS_EX_APPWINDOW | WS_EX_TOPMOST,
        klass, kWindowTitle,
        WS_POPUP,
        (sw - kWinWidth) / 2, (sh - kWinHeight) / 2,
        kWinWidth, kWinHeight,
        nullptr, nullptr, inst, nullptr);
    if (g_hwnd) stealth::applyNoCapture(g_hwnd);
    return g_hwnd != nullptr;
}

// Fuerza la ventana al foreground incluso si CS2 tiene el focus.
void bringToFrontForced(HWND h) {
    HWND fg = GetForegroundWindow();
    DWORD fgThread = GetWindowThreadProcessId(fg, nullptr);
    DWORD myThread = GetCurrentThreadId();
    if (fgThread != myThread) AttachThreadInput(fgThread, myThread, TRUE);
    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(h);
    SetForegroundWindow(h);
    SetFocus(h);
    if (fgThread != myThread) AttachThreadInput(fgThread, myThread, FALSE);
}

} // namespace

bool init() {
    if (g_initialized.exchange(true)) return true;

    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(co) && co != RPC_E_CHANGED_MODE) {
        std::printf("[menu_ui] CoInitializeEx FAIL hr=0x%lx\n", co);
        g_initialized.store(false);
        return false;
    }

    g_loader = LoadLibraryW(L"WebView2Loader.dll");
    if (!g_loader) {
        std::printf("[menu_ui] WebView2Loader.dll no encontrado (err %lu)\n", GetLastError());
        return false;
    }

    auto pfn = reinterpret_cast<PFN_CreateCoreWebView2EnvironmentWithOptions>(
        GetProcAddress(g_loader, "CreateCoreWebView2EnvironmentWithOptions"));
    if (!pfn) {
        std::printf("[menu_ui] CreateCoreWebView2EnvironmentWithOptions no exportada\n");
        return false;
    }

    if (!createWindow()) {
        std::printf("[menu_ui] CreateWindowExW FAIL err=%lu\n", GetLastError());
        return false;
    }

    wchar_t exeDir[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exeDir, MAX_PATH);
    for (int i = static_cast<int>(wcslen(exeDir)) - 1; i >= 0; --i) {
        if (exeDir[i] == L'\\' || exeDir[i] == L'/') { exeDir[i] = 0; break; }
    }
    std::wstring userData = std::wstring(exeDir) + L"\\.webview2";

    auto* handler = new EnvCreatedHandler(&onEnvironmentCreated);
    const HRESULT hr = pfn(nullptr, userData.c_str(), nullptr, handler);
    handler->Release();
    if (FAILED(hr)) {
        std::printf("[menu_ui] CreateCoreWebView2EnvironmentWithOptions FAIL hr=0x%lx\n", hr);
        return false;
    }

    std::printf("[menu_ui] init async dispatched\n");
    return true;
}

void tick() {
    if (!g_initialized.load()) return;
    MSG msg{};
    while (PeekMessageW(&msg, g_hwnd, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // Pump messages de thread (WebView2 callbacks llegan aqui).
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Telemetry push cada 500ms — solo cuando el menu es visible y el webview
    // ya recibio el ready inicial. Nunca al arranque para no spamear antes
    // que el DOM este listo.
    if (g_ready.load() && g_visible.load()) {
        const auto now = telemetry_clock::now();
        if (now - g_lastTelemetry >= kTelemetryInterval) {
            pushTelemetry();
            g_lastTelemetry = now;
        }
    }
}

void toggle() {
    if (!g_initialized.load()) {
        if (!init()) {
            std::printf("[menu_ui] toggle: init fallo, no muestro\n");
            return;
        }
    }
    if (!g_hwnd) {
        std::printf("[menu_ui] toggle: hwnd NULL\n");
        return;
    }
    const bool currentlyVisible = g_visible.load();
    if (!currentlyVisible) {
        g_visible.store(true);
        std::printf("[menu_ui] toggle: showing\n");
        bringToFrontForced(g_hwnd);
        // Re-sync UI con el estado actual (por si cambio via hotkeys mientras
        // estaba oculto).
        if (g_ready.load()) pushCurrentState();
    } else {
        std::printf("[menu_ui] toggle: hiding\n");
        ShowWindow(g_hwnd, SW_HIDE);
        g_visible.store(false);
    }
}

bool isVisible() { return g_visible.load(); }

void shutdown() {
    if (g_webview && g_msgToken.value != 0) {
        g_webview->remove_WebMessageReceived(g_msgToken);
        g_msgToken = {};
    }
    if (g_webview) { g_webview->Release(); g_webview = nullptr; }
    if (g_ctrl)    { g_ctrl->Close(); g_ctrl->Release(); g_ctrl = nullptr; }
    if (g_env)     { g_env->Release(); g_env = nullptr; }
    if (g_hwnd)    { DestroyWindow(g_hwnd); g_hwnd = nullptr; }
    if (g_loader)  { FreeLibrary(g_loader); g_loader = nullptr; }
    UnregisterClassW(stealth::menuClass(), GetModuleHandleW(nullptr));
    CoUninitialize();
    g_initialized.store(false);
    g_visible.store(false);
    g_ready.store(false);
}

} // namespace menu_ui

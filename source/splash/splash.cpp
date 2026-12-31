#include "splash.hpp"

#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>

#include "../debug/debug.hpp"
#include "../stealth/stealth.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>
#include <string>
#include <thread>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace splash {

namespace {

constexpr int kW = 440;
constexpr int kH = 180;
// kClass viene de stealth::splashClass() — randomizado por run.

std::mutex           g_textMtx;
std::wstring         g_status  = L"Iniciando...";
std::atomic<Mode>    g_mode    { Mode::Loading };
std::atomic<bool>    g_closed  { false };
std::atomic<HWND>    g_hwnd    { nullptr };
std::atomic<bool>    g_running { false };
std::thread          g_thread;

POINT                g_dragStart{};
bool                 g_dragging = false;

ID2D1Factory*         d2dFactory = nullptr;
ID2D1HwndRenderTarget* rt        = nullptr;
ID2D1SolidColorBrush*  brush     = nullptr;
IDWriteFactory*        dwrite    = nullptr;
IDWriteTextFormat*     fmtTitle  = nullptr;
IDWriteTextFormat*     fmtStatus = nullptr;
IDWriteTextFormat*     fmtHint   = nullptr;

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
        g_closed.store(true);
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        g_hwnd.store(nullptr);
        PostQuitMessage(0);
        return 0;
    case WM_LBUTTONDOWN: {
        // Close button area: top-right 32x32
        const int mx = GET_X_LPARAM(lp);
        const int my = GET_Y_LPARAM(lp);
        if (mx >= kW - 32 && my <= 32) {
            g_closed.store(true);
            DestroyWindow(hwnd);
            return 0;
        }
        SetCapture(hwnd);
        g_dragging = true;
        g_dragStart = { mx, my };
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_dragging) { ReleaseCapture(); g_dragging = false; }
        return 0;
    case WM_MOUSEMOVE:
        if (g_dragging) {
            POINT p; GetCursorPos(&p);
            SetWindowPos(hwnd, nullptr,
                p.x - g_dragStart.x, p.y - g_dragStart.y,
                0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

D2D1_COLOR_F rgba(int r, int g, int b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

void initD2D(HWND hwnd) {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory);
    RECT rc; GetClientRect(hwnd, &rc);
    d2dFactory->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(hwnd,
            D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top)),
        &rt);
    rt->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &brush);

    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&dwrite));
    dwrite->CreateTextFormat(L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        22.0f, L"en-us", &fmtTitle);
    dwrite->CreateTextFormat(L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        13.0f, L"en-us", &fmtStatus);
    dwrite->CreateTextFormat(L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        10.0f, L"en-us", &fmtHint);
}

void render(float t) {
    if (!rt) return;
    rt->BeginDraw();

    const Mode m = g_mode.load();
    D2D1_COLOR_F accent;
    switch (m) {
    case Mode::Ok:      accent = rgba(76, 230, 130); break;
    case Mode::Error:   accent = rgba(255, 80, 80);  break;
    default:            accent = rgba(90, 165, 255); break;
    }

    // Fondo dark
    rt->Clear(rgba(18, 20, 24));

    // Top accent bar
    brush->SetColor(accent);
    rt->FillRectangle(D2D1::RectF(0, 0, (float)kW, 2.0f), brush);

    // Close button (X top-right)
    brush->SetColor(rgba(120, 120, 130));
    rt->DrawLine(D2D1::Point2F(kW - 22, 10), D2D1::Point2F(kW - 10, 22), brush, 1.5f);
    rt->DrawLine(D2D1::Point2F(kW - 10, 10), D2D1::Point2F(kW - 22, 22), brush, 1.5f);

    // DEBUG badge al lado del boton X
    if (debug::enabled()) {
        brush->SetColor(rgba(255, 180, 60, 0.18f));
        rt->FillRectangle(D2D1::RectF(kW - 90, 8, kW - 36, 24), brush);
        brush->SetColor(rgba(255, 190, 90));
        const wchar_t* dbg = L"DEBUG";
        rt->DrawTextW(dbg, (UINT32)wcslen(dbg), fmtHint,
            D2D1::RectF(kW - 90, 10, kW - 36, 24), brush);
    }

    // Title "CS2 ESP"
    brush->SetColor(rgba(230, 232, 238));
    const wchar_t* title = L"CS2 ESP";
    rt->DrawTextW(title, (UINT32)wcslen(title), fmtTitle,
        D2D1::RectF(28, 24, (float)kW - 40, 62), brush);

    // Accent dot al lado del titulo
    brush->SetColor(accent);
    rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(16, 40), 4, 4), brush);

    // Separator
    brush->SetColor(rgba(40, 44, 52));
    rt->FillRectangle(D2D1::RectF(28, 74, (float)kW - 28, 75), brush);

    // Status text
    std::wstring statusCopy;
    { std::scoped_lock lk{g_textMtx}; statusCopy = g_status; }
    brush->SetColor(rgba(200, 204, 212));
    rt->DrawTextW(statusCopy.c_str(), (UINT32)statusCopy.size(), fmtStatus,
        D2D1::RectF(28, 88, (float)kW - 48, 120), brush);

    // Dots animados (solo en loading)
    if (m == Mode::Loading) {
        for (int i = 0; i < 3; ++i) {
            const float phase = t * 2.0f - i * 0.4f;
            const float a = 0.3f + 0.7f * (0.5f + 0.5f * sinf(phase));
            brush->SetColor(D2D1::ColorF(accent.r, accent.g, accent.b, a));
            rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kW - 40 + i * 10.0f, 100), 3, 3), brush);
        }
    }

    // Hint footer
    brush->SetColor(rgba(100, 104, 112));
    const wchar_t* hint = (m == Mode::Error)
        ? L"Clickea la X para cerrar."
        : L"F1 ESP / END salir  |  arrastra para mover";
    rt->DrawTextW(hint, (UINT32)wcslen(hint), fmtHint,
        D2D1::RectF(28, (float)kH - 24, (float)kW - 28, (float)kH - 6), brush);

    // Border
    brush->SetColor(rgba(45, 50, 58));
    rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, kW - 0.5f, kH - 0.5f), brush, 1.0f);

    rt->EndDraw();
}

void threadMain() {
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    const wchar_t* klass = stealth::splashClass();
    wc.lpszClassName = klass;
    RegisterClassExW(&wc);

    const int sw = GetSystemMetrics(SM_CXSCREEN);
    const int sh = GetSystemMetrics(SM_CYSCREEN);
    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        klass, L"",
        WS_POPUP,
        (sw - kW) / 2, (sh - kH) / 2, kW, kH,
        nullptr, nullptr, inst, nullptr);
    if (!hwnd) { g_running = false; return; }

    g_hwnd.store(hwnd);
    initD2D(hwnd);
    stealth::applyNoCapture(hwnd);
    ShowWindow(hwnd, SW_SHOW);

    using clock = std::chrono::steady_clock;
    const auto start = clock::now();

    while (g_running.load()) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { g_running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!g_running.load()) break;
        if (!g_hwnd.load())    break;

        const float t = std::chrono::duration<float>(clock::now() - start).count();
        render(t);

        Sleep(16);
    }

    if (brush)       { brush->Release();      brush = nullptr; }
    if (fmtHint)     { fmtHint->Release();    fmtHint = nullptr; }
    if (fmtStatus)   { fmtStatus->Release();  fmtStatus = nullptr; }
    if (fmtTitle)    { fmtTitle->Release();   fmtTitle = nullptr; }
    if (dwrite)      { dwrite->Release();     dwrite = nullptr; }
    if (rt)          { rt->Release();         rt = nullptr; }
    if (d2dFactory)  { d2dFactory->Release(); d2dFactory = nullptr; }

    HWND h = g_hwnd.exchange(nullptr);
    if (h) DestroyWindow(h);
    UnregisterClassW(stealth::splashClass(), inst);
}

} // namespace

void show() {
    if (g_running.exchange(true)) return;
    g_closed.store(false);
    g_mode.store(Mode::Loading);
    g_thread = std::thread(threadMain);
    // Esperar a que la ventana este creada antes de retornar, asi setStatus
    // no se pierde en race.
    for (int i = 0; i < 100 && !g_hwnd.load(); ++i) Sleep(5);
}

void close() {
    if (!g_running.exchange(false)) return;
    HWND h = g_hwnd.load();
    if (h) PostMessageW(h, WM_CLOSE, 0, 0);
    if (g_thread.joinable()) g_thread.join();
}

void setStatus(const wchar_t* text) {
    if (!text) return;
    std::scoped_lock lk{g_textMtx};
    g_status = text;
}

void setMode(Mode m) { g_mode.store(m); }

bool userClosed() { return g_closed.load(); }

void finishOk(const wchar_t* finalText, int msHold) {
    setMode(Mode::Ok);
    setStatus(finalText);
    Sleep(msHold);
    close();
}

void finishError(const wchar_t* finalText) {
    setMode(Mode::Error);
    setStatus(finalText);
    // Se queda abierta hasta que el usuario clickee la X. Caller decide esperar.
    while (g_running.load() && !g_closed.load()) {
        Sleep(50);
    }
    close();
}

} // namespace splash

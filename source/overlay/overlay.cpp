#include "overlay.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>

#include <timeapi.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>

#include "../stealth/stealth.hpp"

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "gdi32.lib")

namespace overlay {

namespace {

struct EnumCtx {
    DWORD pid;
    HWND  best;
    LONG  bestArea;
};

BOOL CALLBACK enumPickBiggestByPid(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<EnumCtx*>(lp);
    DWORD wndPid = 0;
    GetWindowThreadProcessId(hwnd, &wndPid);
    if (wndPid != ctx->pid)         return TRUE;
    if (!IsWindowVisible(hwnd))     return TRUE;
    if (GetWindow(hwnd, GW_OWNER))  return TRUE;

    RECT r{};
    if (!GetClientRect(hwnd, &r))   return TRUE;
    const LONG area = (r.right - r.left) * (r.bottom - r.top);
    if (area <= 0)                  return TRUE;
    if (area > ctx->bestArea) {
        ctx->best     = hwnd;
        ctx->bestArea = area;
    }
    return TRUE;
}

HWND findWindowByPid(DWORD pid) {
    EnumCtx ctx{ pid, nullptr, 0 };
    EnumWindows(&enumPickBiggestByPid, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

} // namespace

Overlay g_overlay;
Metrics g_metrics;

// kClassName viene de stealth::overlayClass() — randomizado por run, no vive
// en .rdata. Title vacio: no hay nada que un GetWindowText pueda matchear.
static constexpr wchar_t kWindowName[] = L"";

static std::atomic<int> g_interactiveX{ 0 };
static std::atomic<int> g_interactiveY{ 0 };
static std::atomic<int> g_interactiveW{ 0 };
static std::atomic<int> g_interactiveH{ 0 };

// Pos/size que UpdateLayeredWindow debe aplicar — followTarget los escribe,
// el main loop los lee.
static std::atomic<int> g_targetX{ 0 };
static std::atomic<int> g_targetY{ 0 };

void setInteractiveRect(int x, int y, int w, int h) {
    g_interactiveX.store(x);
    g_interactiveY.store(y);
    g_interactiveW.store(w);
    g_interactiveH.store(h);
}

CursorPos cursorClient() {
    HWND h = g_overlay.handle();
    if (!h) return { -10000, -10000 };
    POINT p{};
    if (!GetCursorPos(&p)) return { -10000, -10000 };
    if (!ScreenToClient(h, &p)) return { -10000, -10000 };
    return { p.x, p.y };
}

// D2D1 helpers --------------------------------------------------------------

D2D1_COLOR_F colorFromRGB(COLORREF rgb, float alpha) {
    return D2D1::ColorF(
        GetRValue(rgb) / 255.0f,
        GetGValue(rgb) / 255.0f,
        GetBValue(rgb) / 255.0f,
        alpha);
}

void drawRect(const Context& c, float x, float y, float w, float h, COLORREF color, float thickness) {
    if (!c.rt || !c.brush) return;
    c.brush->SetColor(colorFromRGB(color));
    const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + h);
    c.rt->DrawRectangle(r, c.brush, thickness);
}

void drawFilledRect(const Context& c, float x, float y, float w, float h, COLORREF color) {
    if (!c.rt || !c.brush) return;
    c.brush->SetColor(colorFromRGB(color));
    const D2D1_RECT_F r = D2D1::RectF(x, y, x + w, y + h);
    c.rt->FillRectangle(r, c.brush);
}

void drawCircle(const Context& c, float cx, float cy, float radius, COLORREF color, float thickness) {
    if (!c.rt || !c.brush) return;
    c.brush->SetColor(colorFromRGB(color));
    const D2D1_ELLIPSE e = D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius);
    c.rt->DrawEllipse(e, c.brush, thickness);
}

void drawLine(const Context& c, float x1, float y1, float x2, float y2, COLORREF color, float thickness) {
    if (!c.rt || !c.brush) return;
    c.brush->SetColor(colorFromRGB(color));
    c.rt->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), c.brush, thickness);
}

void drawText(const Context& c, float x, float y, const wchar_t* text, COLORREF color, bool bold) {
    if (!c.rt || !c.brush || !text) return;
    IDWriteTextFormat* fmt = bold && c.textBold ? c.textBold : c.textFmt;
    if (!fmt) return;
    c.brush->SetColor(colorFromRGB(color));
    const UINT32 len = static_cast<UINT32>(wcslen(text));
    const D2D1_RECT_F layout = D2D1::RectF(x, y, x + 2000.0f, y + 40.0f);
    c.rt->DrawText(text, len, fmt, layout, c.brush,
                   D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
}

// Window / thread -----------------------------------------------------------

LRESULT CALLBACK Overlay::wndProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    case WM_NCHITTEST: {
        const int iw = g_interactiveW.load();
        const int ih = g_interactiveH.load();
        if (iw > 0 && ih > 0) {
            const int sx  = GET_X_LPARAM(l);
            const int sy  = GET_Y_LPARAM(l);
            POINT p{ sx, sy };
            if (ScreenToClient(hwnd, &p)) {
                const int ix = g_interactiveX.load();
                const int iy = g_interactiveY.load();
                if (p.x >= ix && p.x < ix + iw && p.y >= iy && p.y < iy + ih)
                    return HTCLIENT;
            }
        }
        return HTTRANSPARENT;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

bool Overlay::start(PaintFn paint, DWORD targetPid) {
    if (running_.load()) return true;
    paint_     = paint;
    targetPid_ = targetPid;
    running_   = true;
    thread_    = std::thread([this]{ threadMain(); });
    return true;
}

void Overlay::stop() {
    if (!running_.exchange(false)) return;
    if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    if (thread_.joinable()) thread_.join();
    hwnd_ = nullptr;
}

void Overlay::followTarget() {
    if (!target_ || !IsWindow(target_)) {
        target_ = targetPid_ ? findWindowByPid(targetPid_) : nullptr;
        if (!target_) {
            width_  = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            height_ = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            g_targetX.store(GetSystemMetrics(SM_XVIRTUALSCREEN));
            g_targetY.store(GetSystemMetrics(SM_YVIRTUALSCREEN));
            return;
        }
        wchar_t cls[64]{}, title[128]{};
        GetClassNameW(target_, cls, 64);
        GetWindowTextW(target_, title, 128);
        std::printf("[overlay] target hwnd=%p pid=%lu class='%ls' title='%ls'\n",
                     (void*)target_, (unsigned long)targetPid_, cls, title);
    }

    RECT r{};
    if (!GetClientRect(target_, &r)) return;
    POINT tl{ r.left, r.top };
    ClientToScreen(target_, &tl);
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    width_  = w;
    height_ = h;
    g_targetX.store(tl.x);
    g_targetY.store(tl.y);
}

void Overlay::threadMain() {
    timeBeginPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    HANDLE hiResTimer = CreateWaitableTimerExW(
        nullptr, nullptr,
        CREATE_WAITABLE_TIMER_HIGH_RESOLUTION | CREATE_WAITABLE_TIMER_MANUAL_RESET,
        TIMER_ALL_ACCESS);
    if (!hiResTimer) hiResTimer = CreateWaitableTimerW(nullptr, FALSE, nullptr);

    HINSTANCE inst = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &Overlay::wndProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    const wchar_t* className = stealth::overlayClass();
    wc.lpszClassName = className;
    RegisterClassExW(&wc);

    // Layered window — DWM-independent path via UpdateLayeredWindow. Pixels
    // vienen de un DIB BGRA premultiplicado, renderizado por D2D1 DC RT.
    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        className, kWindowName,
        WS_POPUP,
        0, 0, 100, 100,
        nullptr, nullptr, inst, nullptr);
    if (!hwnd_) {
        std::printf("[overlay] CreateWindowExW FAIL err=%lu\n", GetLastError());
        running_ = false; return;
    }

    // Excluimos el overlay de screenshots de terceros (BitBlt/DWM/PrintWindow).
    // No afecta la composicion local — vos lo seguis viendo, el AC o un
    // screenshot de admin FACEIT no.
    stealth::applyNoCapture(hwnd_);

    // Layered windows requieren ShowWindow explicito — UpdateLayeredWindow
    // actualiza el contenido pero NO toca el estado de visibility.
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);

    // === GDI + D2D1 DC render target setup ===================================

    HDC screenDC = GetDC(nullptr);
    HDC memDC    = CreateCompatibleDC(screenDC);
    if (!memDC) {
        std::printf("[overlay] CreateCompatibleDC FAIL\n");
        running_ = false;
        ReleaseDC(nullptr, screenDC);
        return;
    }

    HBITMAP     dib        = nullptr;
    HGDIOBJ     dibPrev    = nullptr;
    int         dibW       = 0;
    int         dibH       = 0;
    void*       dibPixels  = nullptr; // no lo usamos directo, D2D1 escribe aca

    ID2D1Factory*         d2dFactory  = nullptr;
    ID2D1DCRenderTarget*  d2dRT       = nullptr;
    ID2D1SolidColorBrush* d2dBrush    = nullptr;
    IDWriteFactory*       dwFactory   = nullptr;
    IDWriteTextFormat*    textFmt     = nullptr;
    IDWriteTextFormat*    textBold    = nullptr;
    IDWriteTextFormat*    menuTitle   = nullptr;
    IDWriteTextFormat*    menuRow     = nullptr;
    IDWriteTextFormat*    menuSmall   = nullptr;
    IDWriteTextFormat*    menuSection = nullptr;

    {
        HRESULT hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory);
        if (FAILED(hr)) {
            std::printf("[overlay] D2D1CreateFactory FAIL hr=0x%lx\n", hr);
            running_ = false; return;
        }

        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            0.0f, 0.0f,
            D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE,
            D2D1_FEATURE_LEVEL_DEFAULT);
        hr = d2dFactory->CreateDCRenderTarget(&props, &d2dRT);
        if (FAILED(hr)) {
            std::printf("[overlay] CreateDCRenderTarget FAIL hr=0x%lx\n", hr);
            running_ = false; return;
        }

        d2dRT->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        d2dRT->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        d2dRT->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White, 1.0f), &d2dBrush);

        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(&dwFactory));
        if (FAILED(hr)) { running_ = false; return; }

        dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            12.0f, L"en-us", &textFmt);
        if (textFmt) {
            textFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            textFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
        dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.0f, L"en-us", &textBold);
        if (textBold) {
            textBold->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            textBold->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
        dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
            DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            14.0f, L"en-us", &menuTitle);
        dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            12.0f, L"en-us", &menuRow);
        dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            10.0f, L"en-us", &menuSmall);
        dwFactory->CreateTextFormat(L"Segoe UI", nullptr,
            DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.0f, L"en-us", &menuSection);
    }

    auto ensureDibSize = [&](int w, int h) -> bool {
        if (w == dibW && h == dibH && dib) return true;

        if (dib) {
            SelectObject(memDC, dibPrev);
            DeleteObject(dib);
            dib = nullptr;
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth       = w;
        bmi.bmiHeader.biHeight      = -h;              // top-down BGRA
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        dib = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &dibPixels, nullptr, 0);
        if (!dib) {
            std::printf("[overlay] CreateDIBSection FAIL err=%lu\n", GetLastError());
            return false;
        }
        dibPrev = SelectObject(memDC, dib);

        RECT bindRect{ 0, 0, w, h };
        HRESULT hr = d2dRT->BindDC(memDC, &bindRect);
        if (FAILED(hr)) {
            std::printf("[overlay] BindDC FAIL hr=0x%lx\n", hr);
            return false;
        }

        dibW = w;
        dibH = h;
        return true;
    };

    // === Loop ================================================================

    using clock = std::chrono::steady_clock;
    auto loopPrev = clock::now();
    constexpr LONGLONG kPeriod100ns = -50000LL; // 5 ms

    bool interactiveApplied = false;

    while (running_.load()) {
        const auto loopStart = clock::now();

        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { running_ = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running_.load()) break;

        {
            const int iw = g_interactiveW.load();
            const int ih = g_interactiveH.load();
            const bool wantInteractive = (iw > 0 && ih > 0);
            if (wantInteractive != interactiveApplied) {
                // En el path layered basta toggle de WS_EX_TRANSPARENT. El
                // hit-test fino lo hace el wndproc via g_interactive{X,Y,W,H}.
                // NO usar SetWindowRgn aca — clipea la salida visible.
                LONG_PTR ex = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
                if (wantInteractive) ex &= ~WS_EX_TRANSPARENT;
                else                 ex |=  WS_EX_TRANSPARENT;
                SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, ex);
                SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                             SWP_NOACTIVATE | SWP_FRAMECHANGED);
                interactiveApplied = wantInteractive;
            }
        }

        const auto followStart = clock::now();
        followTarget();
        const auto followEnd = clock::now();
        const int w = width_.load();
        const int h = height_.load();
        const int posX = g_targetX.load();
        const int posY = g_targetY.load();

        float blitUs = 0.0f;
        if (w > 0 && h > 0 && ensureDibSize(w, h) && d2dRT && d2dBrush) {
            const auto blitStart = clock::now();

            d2dRT->BeginDraw();
            d2dRT->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

            Context ctx{};
            ctx.rt          = d2dRT;
            ctx.brush       = d2dBrush;
            ctx.textFmt     = textFmt;
            ctx.textBold    = textBold;
            ctx.menuTitle   = menuTitle;
            ctx.menuRow     = menuRow;
            ctx.menuSmall   = menuSmall;
            ctx.menuSection = menuSection;
            ctx.dwrite      = dwFactory;
            ctx.w           = w;
            ctx.h           = h;
            if (paint_) paint_(ctx);

            HRESULT hrEnd = d2dRT->EndDraw();
            if (FAILED(hrEnd)) {
                std::printf("[overlay] EndDraw fail hr=0x%lx\n", hrEnd);
            }

            // Fuerza commit del GDI batch antes de UpdateLayeredWindow.
            GdiFlush();

            POINT  ptSrc{ 0, 0 };
            POINT  ptDst{ posX, posY };
            SIZE   sz{ w, h };
            BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            UpdateLayeredWindow(
                hwnd_, screenDC, &ptDst, &sz,
                memDC, &ptSrc, 0, &bf, ULW_ALPHA);

            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

            const auto blitEnd = clock::now();
            blitUs = std::chrono::duration<float, std::micro>(blitEnd - blitStart).count();
        }

        const float followUs = std::chrono::duration<float, std::micro>(followEnd - followStart).count();
        const float loopUs   = std::chrono::duration<float, std::micro>(loopStart - loopPrev).count();
        loopPrev = loopStart;

        g_metrics.follow_us.store(g_metrics.follow_us.load() * 0.9f + followUs * 0.1f);
        g_metrics.blit_us  .store(g_metrics.blit_us  .load() * 0.9f + blitUs   * 0.1f);
        g_metrics.loop_us  .store(g_metrics.loop_us  .load() * 0.9f + loopUs   * 0.1f);

        LARGE_INTEGER due;
        due.QuadPart = kPeriod100ns;
        SetWaitableTimer(hiResTimer, &due, 0, nullptr, nullptr, FALSE);
        WaitForSingleObject(hiResTimer, 20);
    }

    if (hiResTimer) CloseHandle(hiResTimer);

    if (dib) {
        SelectObject(memDC, dibPrev);
        DeleteObject(dib);
    }
    if (memDC)    DeleteDC(memDC);
    if (screenDC) ReleaseDC(nullptr, screenDC);

    if (d2dBrush)    d2dBrush->Release();
    if (d2dRT)       d2dRT->Release();
    if (menuSection) menuSection->Release();
    if (menuSmall)   menuSmall->Release();
    if (menuRow)     menuRow->Release();
    if (menuTitle)   menuTitle->Release();
    if (textBold)    textBold->Release();
    if (textFmt)     textFmt->Release();
    if (dwFactory)   dwFactory->Release();
    if (d2dFactory)  d2dFactory->Release();

    DestroyWindow(hwnd_);
    UnregisterClassW(stealth::overlayClass(), inst);
    timeEndPeriod(1);
}

} // namespace overlay

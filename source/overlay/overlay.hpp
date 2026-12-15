#pragma once

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <thread>

#include <d2d1.h>
#include <dwrite.h>

namespace overlay {

struct Context {
    ID2D1RenderTarget*    rt          = nullptr;
    ID2D1SolidColorBrush* brush       = nullptr;
    IDWriteTextFormat*    textFmt     = nullptr;   // Segoe UI 12 regular
    IDWriteTextFormat*    textBold    = nullptr;   // Segoe UI 11 semibold
    IDWriteTextFormat*    menuTitle   = nullptr;   // Segoe UI 14 bold
    IDWriteTextFormat*    menuRow     = nullptr;   // Segoe UI 12 regular
    IDWriteTextFormat*    menuSmall   = nullptr;   // Segoe UI 10 regular
    IDWriteTextFormat*    menuSection = nullptr;   // Segoe UI 11 bold
    IDWriteFactory*       dwrite      = nullptr;
    int w = 0;
    int h = 0;
};

using PaintFn = void(*)(const Context& ctx);

class Overlay {
public:
    bool start(PaintFn paint, DWORD targetPid);
    void stop();

    int width()  const { return width_.load();  }
    int height() const { return height_.load(); }
    HWND handle() const { return hwnd_; }

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    void threadMain();
    void followTarget();

    std::thread       thread_;
    std::atomic<bool> running_{ false };
    HWND              hwnd_      = nullptr;
    HWND              target_    = nullptr;
    DWORD             targetPid_ = 0;
    PaintFn           paint_     = nullptr;

    std::atomic<int>  width_ { 0 };
    std::atomic<int>  height_{ 0 };
};

extern Overlay g_overlay;

D2D1_COLOR_F colorFromRGB(COLORREF rgb, float alpha = 1.0f);

void drawRect(const Context& c, float x, float y, float w, float h, COLORREF color, float thickness = 1.0f);
void drawFilledRect(const Context& c, float x, float y, float w, float h, COLORREF color);
void drawCircle(const Context& c, float cx, float cy, float radius, COLORREF color, float thickness = 1.0f);
void drawLine(const Context& c, float x1, float y1, float x2, float y2, COLORREF color, float thickness = 1.0f);
void drawText(const Context& c, float x, float y, const wchar_t* text, COLORREF color, bool bold = false);

struct Metrics {
    std::atomic<float> follow_us{ 0.0f };
    std::atomic<float> blit_us  { 0.0f };
    std::atomic<float> loop_us  { 0.0f };
};
extern Metrics g_metrics;

void setInteractiveRect(int x, int y, int w, int h);

struct CursorPos { int x; int y; };
CursorPos cursorClient();

} // namespace overlay

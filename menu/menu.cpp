#include "menu.hpp"

#include <windows.h>
#include <atomic>

#include "../source/aimbot/aimbot.hpp"
#include "../source/config/config.hpp"
#include "../source/debug/debug.hpp"
#include "../source/esp/esp.hpp"
#include "../source/menu_ui/menu_ui.hpp"

namespace menu {

namespace {

template <int Vk>
bool edgeDown() {
    static bool prev = false;
    const bool cur = (GetAsyncKeyState(Vk) & 0x8000) != 0;
    const bool edge = cur && !prev;
    prev = cur;
    return edge;
}

void toggle(std::atomic<bool>& flag) {
    flag.store(!flag.load(std::memory_order_relaxed), std::memory_order_relaxed);
    config::markDirty();
}

} // namespace

void handleKeys() {
    if (edgeDown<VK_F1>()) toggle(esp::g_enabled);
    if (edgeDown<VK_F2>()) toggle(esp::g_drawBoxes);
    if (edgeDown<VK_F3>()) toggle(esp::g_drawHpBar);
    if (edgeDown<VK_F4>()) toggle(esp::g_drawName);
    if (edgeDown<VK_F5>()) toggle(esp::g_drawSnaplines);
    if (edgeDown<VK_F6>()) toggle(esp::g_teamCheck);
    if (edgeDown<VK_F7>()) toggle(esp::g_drawBones);
    if (edgeDown<VK_F8>()) toggle(esp::g_drawBoneDots);

    // F9 — toggle aimbot
    if (edgeDown<VK_F9>()) toggle(aimbot::g_enabled);
    // F10 — ciclar hitbox: Head → Chest → Pelvis → Random
    if (edgeDown<VK_F10>()) {
        int cur = aimbot::g_hitbox.load();
        aimbot::g_hitbox.store((cur + 1) % 4);
        config::markDirty();
    }
    // F11 — ciclar aim key: Mouse5 → Mouse4 → RMB → LMB → Shift → Alt → C → X
    if (edgeDown<VK_F11>()) {
        aimbot::cycleAimKey();
        config::markDirty();
    }

    // INS — toggle menu WebView2 (Cyberpunk UI)
    if (edgeDown<VK_INSERT>()) menu_ui::toggle();

    // Pause/Break — abrir consola debug on-demand.
    // F12 colisiona con Xbox Game Bar (captura video), por eso Pause.
    if (edgeDown<VK_PAUSE>()) debug::openConsoleNow();
}

} // namespace menu

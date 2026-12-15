#pragma once

#include <atomic>

#include "../overlay/overlay.hpp"

namespace esp {

inline std::atomic<bool> g_enabled{true};
inline std::atomic<bool> g_drawBoxes{true};
inline std::atomic<bool> g_drawHpBar{true};
inline std::atomic<bool> g_drawName{true};
inline std::atomic<bool> g_drawSnaplines{false};
inline std::atomic<bool> g_drawBones{true};
inline std::atomic<bool> g_drawBoneDots{false};
inline std::atomic<bool> g_teamCheck{true};

void paint(const overlay::Context& ctx);

} // namespace esp

#pragma once

#include <windows.h>

namespace input {

inline bool held(int vk)  { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

inline bool edgeDown(int vk, bool& prev) {
    const bool cur = held(vk);
    const bool edge = cur && !prev;
    prev = cur;
    return edge;
}

} // namespace input

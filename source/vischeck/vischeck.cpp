#include "vischeck.hpp"

namespace vischeck {

namespace {

NullVisCheck  g_null;
VisCheck*     g_active = &g_null;
VisCheck*     g_owned  = nullptr;  // backend heap-ownership; delete al swap

} // namespace

VisCheck& active() {
    return *g_active;
}

void setBackend(VisCheck* impl) {
    if (g_owned) {
        delete g_owned;
        g_owned = nullptr;
    }
    if (impl) {
        g_owned  = impl;
        g_active = impl;
    } else {
        g_active = &g_null;
    }
}

} // namespace vischeck

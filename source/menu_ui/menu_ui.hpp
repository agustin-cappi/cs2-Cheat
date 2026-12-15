#pragma once

// Menu interactivo WebView2 — HTML/CSS/JS embebido en el exe con estilo
// cyberpunk 2077. Ventana top-level separada del overlay D2D1 (que sigue
// siendo click-through solo para ESP). El menu se toggle con INS; cuando
// visible, mouse interactivo; cuando oculto, no existe la ventana.
//
// Fase 1 MVP: boot WebView2 + HTML inicial "Cyberpunk" + toggle visible.
// Fase 2: UI real con sliders/toggles sincronizados con esp:: y aimbot::
//         atomics via postMessage bridge.

namespace menu_ui {

// Levanta la ventana + inicializa WebView2. Async: la UI aparece al primer
// tick() despues de que el runtime Chromium termine su init (~200-500 ms
// el primer boot, mucho menos en launches posteriores con cache).
bool init();

// Message pump del thread del menu. Llamar desde el main loop cada tick.
// Idempotente si el menu no esta inicializado.
void tick();

// Show/hide toggle. Primera invocacion muestra la ventana (puede arrancar
// con init si no lo hiciste antes).
void toggle();

bool isVisible();

// Shutdown — libera COM/WebView2 handles, destruye window.
void shutdown();

} // namespace menu_ui

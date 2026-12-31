#pragma once

// HTML/CSS/JS del menu. Fase 2: UI real con toggles y sliders por categoria,
// sincronizados en ambas direcciones con los atomics de esp:: y aimbot::.
//
// Protocolo:
//   JS -> C++ : window.chrome.webview.postMessage("set:<key>:<val>")
//               window.chrome.webview.postMessage("cycle:aimKey")
//               window.chrome.webview.postMessage("ready")
//   C++ -> JS : ExecuteScript("window.applyState({...})")
//
// Estilo: cyberpunk 2077 (amarillo neon + cyan, clip-paths angulares,
// fonts Rajdhani + JetBrains Mono, scanlines sutil).

namespace menu_ui {

inline constexpr char kMenuHtml[] = R"HTMLDOC(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<title>CS2 ESP</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Rajdhani:wght@400;600;700&family=JetBrains+Mono:wght@400;600&display=swap" rel="stylesheet">
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  :root {
    --yellow: #fcee0a;
    --cyan: #00ffff;
    --red: #ff003c;
    --green: #39ff14;
    --bg: #0a0a0f;
    --panel: #141420;
    --panel2: #1c1c2a;
    --border: #2a2a3a;
    --text: #d8d8e6;
    --dim: #6a6a80;
  }
  html, body {
    height: 100%;
    background: var(--bg);
    color: var(--text);
    font-family: 'Rajdhani', sans-serif;
    font-weight: 400;
    overflow: hidden;
    user-select: none;
    -webkit-user-select: none;
  }
  body::after {
    content: '';
    position: fixed;
    inset: 0;
    pointer-events: none;
    background: repeating-linear-gradient(
      0deg,
      transparent 0 2px,
      rgba(255,255,255,0.015) 2px 3px);
    mix-blend-mode: overlay;
    z-index: 999;
  }
  .frame {
    display: grid;
    grid-template-rows: 48px 1fr 32px;
    height: 100vh;
    background: var(--bg);
  }
  .titlebar {
    display: flex;
    align-items: center;
    padding: 0 16px;
    background: linear-gradient(90deg, var(--panel) 0%, transparent 100%);
    border-bottom: 1px solid var(--border);
  }
  .brand {
    font-weight: 700;
    font-size: 18px;
    letter-spacing: 0.15em;
    color: var(--yellow);
    text-shadow: 0 0 8px rgba(252,238,10,0.4);
  }
  .brand .sub {
    color: var(--cyan);
    margin-left: 10px;
    font-weight: 400;
    font-size: 14px;
  }
  .accent {
    flex: 1;
    height: 2px;
    margin: 0 16px;
    background: linear-gradient(90deg, transparent, var(--yellow) 40%, transparent);
    opacity: 0.6;
  }
  .version {
    font-family: 'JetBrains Mono', monospace;
    font-size: 11px;
    color: var(--dim);
    letter-spacing: 0.1em;
  }

  .body {
    display: grid;
    grid-template-columns: 180px 1fr;
    overflow: hidden;
  }
  .sidebar {
    background: var(--panel);
    border-right: 1px solid var(--border);
    padding: 16px 0;
  }
  .nav { display: flex; flex-direction: column; }
  .nav-item {
    padding: 10px 20px;
    font-size: 15px;
    letter-spacing: 0.1em;
    color: var(--dim);
    cursor: pointer;
    position: relative;
    text-transform: uppercase;
    transition: color 0.15s, background 0.15s;
  }
  .nav-item::before {
    content: '';
    position: absolute;
    left: 0; top: 0; bottom: 0;
    width: 3px;
    background: transparent;
    transition: background 0.15s;
  }
  .nav-item:hover { color: var(--text); background: var(--panel2); }
  .nav-item.active { color: var(--yellow); background: var(--panel2); }
  .nav-item.active::before { background: var(--yellow); box-shadow: 0 0 8px var(--yellow); }

  .content { padding: 24px 32px; overflow-y: auto; }
  .page { display: none; }
  .page.active { display: block; }

  .section-title {
    font-weight: 700;
    font-size: 22px;
    letter-spacing: 0.1em;
    color: var(--yellow);
    text-transform: uppercase;
    margin-bottom: 4px;
    text-shadow: 0 0 12px rgba(252,238,10,0.3);
  }
  .section-subtitle {
    color: var(--dim);
    font-size: 13px;
    letter-spacing: 0.05em;
    margin-bottom: 24px;
  }
  .panel {
    background: var(--panel);
    border: 1px solid var(--border);
    padding: 20px;
    margin-bottom: 16px;
    clip-path: polygon(0 0, calc(100% - 12px) 0, 100% 12px, 100% 100%, 12px 100%, 0 calc(100% - 12px));
    position: relative;
  }
  .panel-label {
    font-weight: 600;
    font-size: 11px;
    letter-spacing: 0.15em;
    color: var(--cyan);
    text-transform: uppercase;
    margin-bottom: 14px;
  }

  /* Rows */
  .row {
    display: grid;
    grid-template-columns: 1fr auto;
    align-items: center;
    padding: 10px 0;
    border-bottom: 1px solid rgba(42,42,58,0.4);
  }
  .row:last-child { border-bottom: none; }
  .row .label {
    font-size: 15px;
    color: var(--text);
    letter-spacing: 0.03em;
  }
  .row .hint {
    font-family: 'JetBrains Mono', monospace;
    font-size: 11px;
    color: var(--dim);
    margin-top: 2px;
  }
  .row .label-wrap { display: flex; flex-direction: column; }

  /* Toggle */
  .tgl {
    position: relative;
    width: 44px;
    height: 22px;
    background: var(--panel2);
    border: 1px solid var(--border);
    cursor: pointer;
    transition: background 0.15s, border-color 0.15s;
  }
  .tgl::after {
    content: '';
    position: absolute;
    top: 2px; left: 2px;
    width: 16px; height: 16px;
    background: var(--dim);
    transition: left 0.15s, background 0.15s, box-shadow 0.15s;
  }
  .tgl.on { border-color: var(--yellow); background: rgba(252,238,10,0.08); }
  .tgl.on::after {
    left: 24px;
    background: var(--yellow);
    box-shadow: 0 0 8px var(--yellow);
  }

  /* Segmented */
  .seg {
    display: inline-flex;
    border: 1px solid var(--border);
    background: var(--panel2);
  }
  .seg-opt {
    padding: 6px 14px;
    font-size: 13px;
    letter-spacing: 0.08em;
    color: var(--dim);
    cursor: pointer;
    text-transform: uppercase;
    border-right: 1px solid var(--border);
    transition: color 0.1s, background 0.1s;
  }
  .seg-opt:last-child { border-right: none; }
  .seg-opt:hover { color: var(--text); }
  .seg-opt.active {
    color: var(--yellow);
    background: rgba(252,238,10,0.08);
    text-shadow: 0 0 6px rgba(252,238,10,0.5);
  }

  /* Slider */
  .slider-row {
    display: grid;
    grid-template-columns: 180px 1fr 60px;
    align-items: center;
    gap: 14px;
    padding: 12px 0;
    border-bottom: 1px solid rgba(42,42,58,0.4);
  }
  .slider-row:last-child { border-bottom: none; }
  .slider-row .label-wrap { display: flex; flex-direction: column; }
  .slider-row .val {
    font-family: 'JetBrains Mono', monospace;
    font-size: 14px;
    color: var(--yellow);
    text-align: right;
  }
  input[type=range] {
    -webkit-appearance: none;
    appearance: none;
    width: 100%;
    height: 4px;
    background: var(--panel2);
    border: 1px solid var(--border);
    outline: none;
  }
  input[type=range]::-webkit-slider-thumb {
    -webkit-appearance: none;
    appearance: none;
    width: 14px;
    height: 20px;
    background: var(--yellow);
    cursor: pointer;
    box-shadow: 0 0 6px rgba(252,238,10,0.6);
  }

  /* Select (aim key) */
  select {
    background: var(--panel2);
    color: var(--yellow);
    border: 1px solid var(--border);
    padding: 6px 10px;
    font-family: 'JetBrains Mono', monospace;
    font-size: 13px;
    outline: none;
    cursor: pointer;
  }

  /* Preset select — color por nivel de riesgo */
  .preset-sel {
    font-weight: 600;
    letter-spacing: 0.1em;
    min-width: 140px;
    text-align: center;
    text-align-last: center;
  }
  .preset-sel[data-risk="low"]    { color: var(--green); border-color: var(--green); box-shadow: 0 0 6px rgba(57,255,20,0.3); }
  .preset-sel[data-risk="med"]    { color: var(--yellow); border-color: var(--yellow); box-shadow: 0 0 6px rgba(252,238,10,0.3); }
  .preset-sel[data-risk="high"]   { color: var(--red); border-color: var(--red); box-shadow: 0 0 8px rgba(255,0,60,0.4); }
  .preset-sel[data-risk="custom"] { color: var(--cyan); border-color: var(--cyan); box-shadow: 0 0 6px rgba(0,255,255,0.3); }

  /* Status page stats */
  .status-grid {
    display: grid;
    grid-template-columns: 1fr 1fr 1fr;
    gap: 12px;
  }
  .stat {
    display: flex;
    flex-direction: column;
    padding: 10px 12px;
    background: var(--panel2);
    border-left: 2px solid var(--yellow);
  }
  .stat .k {
    font-family: 'JetBrains Mono', monospace;
    font-size: 10px;
    color: var(--dim);
    letter-spacing: 0.1em;
    text-transform: uppercase;
  }
  .stat .v {
    font-weight: 700;
    font-size: 20px;
    color: var(--text);
    margin-top: 2px;
  }

  .footer {
    display: flex;
    align-items: center;
    padding: 0 16px;
    background: var(--panel);
    border-top: 1px solid var(--border);
    font-family: 'JetBrains Mono', monospace;
    font-size: 11px;
    color: var(--dim);
    letter-spacing: 0.08em;
  }
  .footer .dot {
    width: 8px;
    height: 8px;
    border-radius: 50%;
    background: var(--yellow);
    box-shadow: 0 0 8px var(--yellow);
    margin-right: 8px;
    animation: pulse 1.6s infinite;
  }
  @keyframes pulse {
    0%, 100% { opacity: 1; }
    50% { opacity: 0.4; }
  }
</style>
</head>
<body>
  <div class="frame">
    <header class="titlebar">
      <div class="brand">CS2 ESP<span class="sub">// NETRUNNER</span></div>
      <div class="accent"></div>
      <div class="version">v0.2.0 &mdash; PHASE 2</div>
    </header>

    <main class="body">
      <aside class="sidebar">
        <div class="nav">
          <div class="nav-item active" data-page="esp">ESP</div>
          <div class="nav-item" data-page="aim">AIMBOT</div>
          <div class="nav-item" data-page="rcs">RCS</div>
          <div class="nav-item" data-page="trigger">TRIGGER</div>
          <div class="nav-item" data-page="radar">RADAR</div>
          <div class="nav-item" data-page="status">STATUS</div>
        </div>
      </aside>

      <div class="content">
        <!-- ESP PAGE -->
        <section class="page active" data-page="esp">
          <div class="section-title">ESP</div>
          <div class="section-subtitle">Visual overlays &mdash; synced live with the renderer</div>

          <div class="panel">
            <div class="panel-label">// MASTER</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">ESP Enabled</span>
                <span class="hint">Master switch for all overlays</span>
              </div>
              <div class="tgl" data-key="esp.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Team Check</span>
                <span class="hint">Hide teammates</span>
              </div>
              <div class="tgl" data-key="esp.teamCheck"></div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// ELEMENTS</div>
            <div class="row">
              <span class="label">Boxes</span>
              <div class="tgl" data-key="esp.boxes"></div>
            </div>
            <div class="row">
              <span class="label">HP Bar</span>
              <div class="tgl" data-key="esp.hpBar"></div>
            </div>
            <div class="row">
              <span class="label">Name</span>
              <div class="tgl" data-key="esp.name"></div>
            </div>
            <div class="row">
              <span class="label">Snaplines</span>
              <div class="tgl" data-key="esp.snaplines"></div>
            </div>
            <div class="row">
              <span class="label">Skeleton Bones</span>
              <div class="tgl" data-key="esp.bones"></div>
            </div>
            <div class="row">
              <span class="label">Bone Dots</span>
              <div class="tgl" data-key="esp.boneDots"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Off-Screen Arrows</span>
                <span class="hint">Triangle markers at screen edges for enemies behind you</span>
              </div>
              <div class="tgl" data-key="off.enabled"></div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// GRENADES</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Grenade Tracer</span>
                <span class="hint">Live path of projectiles in air + AOE circle on detonate</span>
              </div>
              <div class="tgl" data-key="nades.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Enemy Only</span>
                <span class="hint">Hide your team's grenades (less clutter)</span>
              </div>
              <div class="tgl" data-key="nades.enemyOnly"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Show AOE</span>
                <span class="hint">Draw volume/damage radius circle at landing</span>
              </div>
              <div class="tgl" data-key="nades.showAoe"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Preview Throw</span>
                <span class="hint">Dashed parabolic line pre-throw (no bounces — open sky only)</span>
              </div>
              <div class="tgl" data-key="nades.preview"></div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// GRENADE PREDICTION (LOCAL)</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Predicted Trajectory</span>
                <span class="hint">Shows YOUR throw path with bounces + detonation marker. Needs vischeck backend for bounces.</span>
              </div>
              <div class="tgl" data-key="nadepred.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Bounce Markers</span>
                <span class="hint">Orange squares at each wall/floor bounce point</span>
              </div>
              <div class="tgl" data-key="nadepred.bounces"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Detonation Marker</span>
                <span class="hint">Red square at final impact / fuse point</span>
              </div>
              <div class="tgl" data-key="nadepred.endMark"></div>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Line Width</span>
                <span class="hint">Trajectory line thickness in px</span>
              </div>
              <input type="range" min="1" max="5" step="0.5" data-key="nadepred.lineWidth">
              <span class="val" data-val-for="nadepred.lineWidth">2.0</span>
            </div>
          </div>
        </section>

        <!-- AIMBOT PAGE -->
        <section class="page" data-page="aim">
          <div class="section-title">Aimbot</div>
          <div class="section-subtitle">SIGMADRIFT humanization &mdash; kernel driver mouse</div>

          <div class="panel">
            <div class="panel-label">// PRESET</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Detection Risk Profile</span>
                <span class="hint" id="preset-hint">Balanced &mdash; medium risk</span>
              </div>
              <select id="aim-preset" class="preset-sel">
                <option value="legit"      data-risk="low">LEGIT</option>
                <option value="balanced"   data-risk="med" selected>BALANCED</option>
                <option value="rage"       data-risk="high">RAGE</option>
                <option value="custom"     data-risk="custom">CUSTOM</option>
              </select>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// MASTER</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Aimbot Enabled</span>
                <span class="hint">Hold aim key to engage</span>
              </div>
              <div class="tgl" data-key="aim.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Aim Key</span>
                <span class="hint">Hold to activate the aimbot</span>
              </div>
              <select id="aim-key"></select>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Visibility Check</span>
                <span class="hint">Skip enemies not visible to the team (m_bSpotted)</span>
              </div>
              <div class="tgl" data-key="aim.visCheck"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Pawn Occlusion</span>
                <span class="hint">Skip candidates when another enemy is between you and them</span>
              </div>
              <div class="tgl" data-key="aim.pawnOcclusion"></div>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Blocker Radius</span>
                <span class="hint">Torso radius (u) for the occlusion ray — 24 default</span>
              </div>
              <input type="range" min="10" max="48" step="1" data-key="aim.pawnBlockerRadius">
              <span class="val" data-val-for="aim.pawnBlockerRadius">24</span>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// TARGET</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Hitbox</span>
                <span class="hint">Random = 23/57/20 head/chest/pelvis rotation</span>
              </div>
              <div class="seg" id="aim-hitbox">
                <div class="seg-opt" data-val="0">Head</div>
                <div class="seg-opt" data-val="1">Chest</div>
                <div class="seg-opt" data-val="2">Pelvis</div>
                <div class="seg-opt" data-val="3">Random</div>
              </div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// TUNING</div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">FOV</span>
                <span class="hint">Cone radius in degrees</span>
              </div>
              <input type="range" min="1" max="30" step="0.5" data-key="aim.fov">
              <span class="val" data-val-for="aim.fov">15</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Smoothness</span>
                <span class="hint">Higher = slower (3.0 recommended)</span>
              </div>
              <input type="range" min="0.5" max="10" step="0.1" data-key="aim.speed">
              <span class="val" data-val-for="aim.speed">3.0</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Sensitivity</span>
                <span class="hint">Mouse output multiplier</span>
              </div>
              <input type="range" min="0.1" max="3" step="0.05" data-key="aim.sens">
              <span class="val" data-val-for="aim.sens">1.0</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Prediction (lead)</span>
                <span class="hint">Aim at bone + vel * leadMs (compensates latency)</span>
              </div>
              <input type="range" min="0" max="80" step="1" data-key="aim.leadMs">
              <span class="val" data-val-for="aim.leadMs">25</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">D-term (anti-drag)</span>
                <span class="hint">Derivative gain — kills tracking lag on strafing</span>
              </div>
              <input type="range" min="0" max="0.5" step="0.01" data-key="aim.kd">
              <span class="val" data-val-for="aim.kd">0.15</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Bone Smoothing</span>
                <span class="hint">1.0 = raw (off), 0.7 default, 0.5 heavy. Kills skeletal jitter.</span>
              </div>
              <input type="range" min="0.3" max="1.0" step="0.05" data-key="aim.boneSmooth">
              <span class="val" data-val-for="aim.boneSmooth">0.70</span>
            </div>
          </div>
        </section>

        <!-- RCS PAGE -->
        <section class="page" data-page="rcs">
          <div class="section-title">Recoil Control</div>
          <div class="section-subtitle">Compensates m_aimPunchAngle kick via driver mouse</div>

          <div class="panel">
            <div class="panel-label">// MASTER</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">RCS Enabled</span>
                <span class="hint">Auto-compensate recoil while shooting</span>
              </div>
              <div class="tgl" data-key="rcs.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Require Aim Key</span>
                <span class="hint">Only compensate while aim key is held</span>
              </div>
              <div class="tgl" data-key="rcs.requireAimKey"></div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// TUNING</div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Strength</span>
                <span class="hint">0.0 = off, 1.0 = full compensation</span>
              </div>
              <input type="range" min="0" max="1.5" step="0.05" data-key="rcs.strength">
              <span class="val" data-val-for="rcs.strength">1.00</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Sens Factor</span>
                <span class="hint">Calibrate to your in-game sensitivity (try 1.0-3.0)</span>
              </div>
              <input type="range" min="0.1" max="5" step="0.05" data-key="rcs.sens">
              <span class="val" data-val-for="rcs.sens">2.00</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Game FOV</span>
                <span class="hint">Match your horizontal FOV (default 90)</span>
              </div>
              <input type="range" min="60" max="120" step="1" data-key="rcs.fov">
              <span class="val" data-val-for="rcs.fov">90</span>
            </div>
          </div>
        </section>

        <!-- TRIGGER PAGE -->
        <section class="page" data-page="trigger">
          <div class="section-title">Trigger-bot</div>
          <div class="section-subtitle">Auto-fire when crosshair on-target &mdash; driver kernel click</div>

          <div class="panel">
            <div class="panel-label">// MASTER</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Trigger Enabled</span>
                <span class="hint">Hold trigger key to engage</span>
              </div>
              <div class="tgl" data-key="trig.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Trigger Key</span>
                <span class="hint">Hold to activate auto-fire</span>
              </div>
              <select id="trig-key"></select>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Visibility Check</span>
                <span class="hint">Don't fire at enemies not visible to the team</span>
              </div>
              <div class="tgl" data-key="trig.visCheck"></div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// TARGET</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Hitbox</span>
                <span class="hint">Any = fires when head/chest/pelvis on crosshair</span>
              </div>
              <div class="seg" id="trig-hitbox">
                <div class="seg-opt" data-val="0">Head</div>
                <div class="seg-opt" data-val="1">Chest</div>
                <div class="seg-opt" data-val="2">Pelvis</div>
                <div class="seg-opt" data-val="3">Any</div>
              </div>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Crosshair Tolerance</span>
                <span class="hint">Max distance in px from bone to crosshair</span>
              </div>
              <input type="range" min="1" max="20" step="0.5" data-key="trig.tolerance">
              <span class="val" data-val-for="trig.tolerance">5.0</span>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// TIMING</div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Reaction Delay</span>
                <span class="hint">ms between seeing target and firing (0 = instant)</span>
              </div>
              <input type="range" min="0" max="200" step="5" data-key="trig.reactionMs">
              <span class="val" data-val-for="trig.reactionMs">40</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Burst Length</span>
                <span class="hint">ms the click stays pressed</span>
              </div>
              <input type="range" min="20" max="300" step="10" data-key="trig.burstMs">
              <span class="val" data-val-for="trig.burstMs">80</span>
            </div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Cooldown</span>
                <span class="hint">ms between shots (recoil recovery)</span>
              </div>
              <input type="range" min="0" max="500" step="10" data-key="trig.cooldownMs">
              <span class="val" data-val-for="trig.cooldownMs">150</span>
            </div>
          </div>
        </section>

        <!-- RADAR PAGE -->
        <section class="page" data-page="radar">
          <div class="section-title">Radar</div>
          <div class="section-subtitle">Top-right minimap &mdash; world XY projection</div>

          <div class="panel">
            <div class="panel-label">// DISPLAY</div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Radar Enabled</span>
                <span class="hint">Show the minimap overlay</span>
              </div>
              <div class="tgl" data-key="radar.enabled"></div>
            </div>
            <div class="row">
              <div class="label-wrap">
                <span class="label">Rotate to View</span>
                <span class="hint">Forward always up vs north-up static</span>
              </div>
              <div class="tgl" data-key="radar.rotate"></div>
            </div>
          </div>

          <div class="panel">
            <div class="panel-label">// RANGE</div>
            <div class="slider-row">
              <div class="label-wrap">
                <span class="label">Zoom Distance</span>
                <span class="hint">Game units from center to edge (1000=close, 3000=map-wide)</span>
              </div>
              <input type="range" min="500" max="5000" step="100" data-key="radar.range">
              <span class="val" data-val-for="radar.range">2000</span>
            </div>
          </div>
        </section>

        <!-- STATUS PAGE -->
        <section class="page" data-page="status">
          <div class="section-title">Status</div>
          <div class="section-subtitle">Live runtime telemetry &mdash; 2 Hz push from host</div>
          <div class="panel">
            <div class="panel-label">// PIPELINE</div>
            <div class="status-grid">
              <div class="stat"><span class="k">overlay FPS</span><span class="v" id="t-fps">--</span></div>
              <div class="stat"><span class="k">walker Hz</span><span class="v" id="t-hz">--</span></div>
              <div class="stat"><span class="k">snap age</span><span class="v" id="t-snapage">--</span></div>
            </div>
          </div>
          <div class="panel">
            <div class="panel-label">// WORLD</div>
            <div class="status-grid">
              <div class="stat"><span class="k">players</span><span class="v" id="t-players">--</span></div>
              <div class="stat"><span class="k">enemies</span><span class="v" id="t-enemies">--</span></div>
              <div class="stat"><span class="k">visible</span><span class="v" id="t-visible">--</span></div>
            </div>
          </div>
          <div class="panel">
            <div class="panel-label">// LOCAL PLAYER</div>
            <div class="status-grid">
              <div class="stat"><span class="k">hp</span><span class="v" id="t-hp">--</span></div>
              <div class="stat"><span class="k">team</span><span class="v" id="t-team">--</span></div>
              <div class="stat"><span class="k">state</span><span class="v" id="t-state">--</span></div>
            </div>
          </div>
          <div class="panel">
            <div class="panel-label">// HOTKEYS</div>
            <div class="row"><span class="label">INS</span><span class="hint">Toggle this menu</span></div>
            <div class="row"><span class="label">F1-F8</span><span class="hint">ESP toggles</span></div>
            <div class="row"><span class="label">F9</span><span class="hint">Aimbot on/off</span></div>
            <div class="row"><span class="label">F10</span><span class="hint">Cycle hitbox</span></div>
            <div class="row"><span class="label">F11</span><span class="hint">Cycle aim key</span></div>
            <div class="row"><span class="label">Pause</span><span class="hint">Debug console on-demand</span></div>
            <div class="row"><span class="label">END</span><span class="hint">Close cheat</span></div>
          </div>
        </section>
      </div>
    </main>

    <footer class="footer">
      <div class="dot"></div>
      <span id="status-line">ACTIVE // INS to toggle // END to exit</span>
    </footer>
  </div>

<script>
  "use strict";

  // Tabla de aim keys (debe matchear kAimKeys en aimbot.cpp).
  const AIM_KEYS = [
    { vk: 0x06, name: "Mouse5" },
    { vk: 0x05, name: "Mouse4" },
    { vk: 0x02, name: "RMB" },
    { vk: 0x01, name: "LMB" },
    { vk: 0x10, name: "Shift" },
    { vk: 0x12, name: "Alt" },
    { vk: 0x43, name: "C" },
    { vk: 0x58, name: "X" }
  ];
  // Tabla de trigger keys (debe matchear kTriggerKeys en trigger.cpp).
  const TRIG_KEYS = [
    { vk: 0x05, name: "Mouse4" },
    { vk: 0x06, name: "Mouse5" },
    { vk: 0x12, name: "Alt" },
    { vk: 0x10, name: "Shift" },
    { vk: 0x43, name: "C" },
    { vk: 0x58, name: "X" }
  ];

  // ----- Bridge C++ <-> JS -----
  function send(msg) {
    try {
      if (window.chrome && window.chrome.webview) {
        window.chrome.webview.postMessage(msg);
      }
    } catch (e) {}
  }
  function setKey(key, val) {
    const s = (typeof val === "boolean") ? (val ? "1" : "0") : String(val);
    send("set:" + key + ":" + s);
  }

  // ----- Aim presets (detection risk profiles) -----
  // Cada preset define los params que ESCALAN el riesgo de detectar:
  //   fov, speed (smoothness), sens, hitbox. aimKey / enabled NO cuentan
  //   (son preferencia del user, no riesgo).
  const AIM_PRESETS = {
    legit:    { fov: 4,  speed: 5.5, sens: 0.8, hitbox: 3, hint: "Legit — low risk, max blend-in"       },
    balanced: { fov: 10, speed: 3.0, sens: 1.0, hitbox: 3, hint: "Balanced — medium risk, daily driver" },
    rage:     { fov: 25, speed: 1.2, sens: 1.5, hitbox: 0, hint: "Rage — high risk, max hitrate"        }
  };

  let g_applyingPreset = false;

  function markCustomIfUser() {
    if (g_applyingPreset) return;
    const sel = document.getElementById("aim-preset");
    if (sel.value !== "custom") {
      sel.value = "custom";
      sel.setAttribute("data-risk", "custom");
      document.getElementById("preset-hint").textContent = "Custom — manual tuning";
    }
  }

  function applyPreset(name) {
    const p = AIM_PRESETS[name];
    if (!p) return;
    g_applyingPreset = true;
    try {
      // Hitbox: actualizar UI + bridge
      segOpts.forEach(o => o.classList.toggle("active", parseInt(o.dataset.val, 10) === p.hitbox));
      setKey("aim.hitbox", p.hitbox);

      // Sliders: actualizar UI + bridge
      const slMap = { "aim.fov": p.fov, "aim.speed": p.speed, "aim.sens": p.sens };
      sliders.forEach(s => {
        const k = s.dataset.key;
        if (k in slMap) {
          const v = slMap[k];
          s.value = String(v);
          const valSpan = document.querySelector('[data-val-for="' + k + '"]');
          if (valSpan) {
            const stepFloat = (s.step && parseFloat(s.step) < 1);
            valSpan.textContent = stepFloat ? parseFloat(v).toFixed(1) : String(Math.round(v));
          }
          setKey(k, v);
        }
      });

      // Hint
      document.getElementById("preset-hint").textContent = p.hint;
    } finally {
      g_applyingPreset = false;
    }
  }

  // ----- Nav -----
  const navItems = document.querySelectorAll(".nav-item");
  const pages = document.querySelectorAll(".page");
  navItems.forEach(item => {
    item.addEventListener("click", () => {
      const target = item.dataset.page;
      navItems.forEach(n => n.classList.toggle("active", n === item));
      pages.forEach(p => p.classList.toggle("active", p.dataset.page === target));
    });
  });

  // ----- Toggles -----
  const toggles = document.querySelectorAll(".tgl");
  toggles.forEach(t => {
    t.addEventListener("click", () => {
      const next = !t.classList.contains("on");
      t.classList.toggle("on", next);
      setKey(t.dataset.key, next);
    });
  });

  // ----- Hitbox segmented -----
  const segOpts = document.querySelectorAll("#aim-hitbox .seg-opt");
  segOpts.forEach(o => {
    o.addEventListener("click", () => {
      segOpts.forEach(x => x.classList.toggle("active", x === o));
      setKey("aim.hitbox", parseInt(o.dataset.val, 10));
      markCustomIfUser();
    });
  });

  // ----- Preset select -----
  const presetSel = document.getElementById("aim-preset");
  presetSel.addEventListener("change", () => {
    const name = presetSel.value;
    const opt  = presetSel.options[presetSel.selectedIndex];
    presetSel.setAttribute("data-risk", opt.dataset.risk);
    if (name === "custom") {
      document.getElementById("preset-hint").textContent = "Custom — manual tuning";
      return;
    }
    applyPreset(name);
  });

  // ----- Aim key select -----
  const aimKeySel = document.getElementById("aim-key");
  AIM_KEYS.forEach(k => {
    const op = document.createElement("option");
    op.value = String(k.vk);
    op.textContent = k.name;
    aimKeySel.appendChild(op);
  });
  aimKeySel.addEventListener("change", () => {
    setKey("aim.aimKey", parseInt(aimKeySel.value, 10));
  });

  // ----- Trigger key select -----
  const trigKeySel = document.getElementById("trig-key");
  TRIG_KEYS.forEach(k => {
    const op = document.createElement("option");
    op.value = String(k.vk);
    op.textContent = k.name;
    trigKeySel.appendChild(op);
  });
  trigKeySel.addEventListener("change", () => {
    setKey("trig.key", parseInt(trigKeySel.value, 10));
  });

  // ----- Trigger hitbox segmented -----
  const trigSegOpts = document.querySelectorAll("#trig-hitbox .seg-opt");
  trigSegOpts.forEach(o => {
    o.addEventListener("click", () => {
      trigSegOpts.forEach(x => x.classList.toggle("active", x === o));
      setKey("trig.hitbox", parseInt(o.dataset.val, 10));
    });
  });

  // ----- Sliders -----
  const sliders = document.querySelectorAll('input[type=range]');
  // Keys que afectan riesgo de deteccion (auto-Custom al tocarlos).
  const RISK_KEYS = new Set(["aim.fov", "aim.speed", "aim.sens"]);
  sliders.forEach(s => {
    const key = s.dataset.key;
    const valSpan = document.querySelector('[data-val-for="' + key + '"]');
    const fmt = (v) => {
      const n = parseFloat(v);
      return (s.step && parseFloat(s.step) < 1) ? n.toFixed(1) : String(Math.round(n));
    };
    s.addEventListener("input", () => {
      if (valSpan) valSpan.textContent = fmt(s.value);
      if (RISK_KEYS.has(key)) markCustomIfUser();
    });
    s.addEventListener("change", () => {
      setKey(key, parseFloat(s.value));
    });
  });

  // ----- C++ -> JS: apply state -----
  window.applyState = function(st) {
    // Toggles
    const map = {
      "esp.enabled":   st.esp && st.esp.enabled,
      "esp.boxes":     st.esp && st.esp.boxes,
      "esp.hpBar":     st.esp && st.esp.hpBar,
      "esp.name":      st.esp && st.esp.name,
      "esp.snaplines": st.esp && st.esp.snaplines,
      "esp.bones":     st.esp && st.esp.bones,
      "esp.boneDots":  st.esp && st.esp.boneDots,
      "esp.teamCheck": st.esp && st.esp.teamCheck,
      "aim.enabled":   st.aim && st.aim.enabled,
      "aim.visCheck":  st.aim && st.aim.visCheck,
      "aim.pawnOcclusion": st.aim && st.aim.pawnOcclusion,
      "radar.enabled": st.radar && st.radar.enabled,
      "radar.rotate":  st.radar && st.radar.rotate,
      "off.enabled":    st.off && st.off.enabled,
      "nades.enabled":   st.nades && st.nades.enabled,
      "nades.enemyOnly": st.nades && st.nades.enemyOnly,
      "nades.showAoe":   st.nades && st.nades.showAoe,
      "nades.preview":   st.nades && st.nades.preview,
      "nadepred.enabled": st.nadepred && st.nadepred.enabled,
      "nadepred.bounces": st.nadepred && st.nadepred.bounces,
      "nadepred.endMark": st.nadepred && st.nadepred.endMark,
      "rcs.enabled":    st.rcs && st.rcs.enabled,
      "rcs.requireAimKey": st.rcs && st.rcs.requireAimKey,
      "trig.enabled":   st.trig && st.trig.enabled,
      "trig.visCheck":  st.trig && st.trig.visCheck
    };
    document.querySelectorAll(".tgl").forEach(t => {
      const k = t.dataset.key;
      if (k in map) t.classList.toggle("on", !!map[k]);
    });

    // Hitbox
    if (st.aim && typeof st.aim.hitbox === "number") {
      segOpts.forEach(o => o.classList.toggle("active", parseInt(o.dataset.val, 10) === st.aim.hitbox));
    }

    // Aim key
    if (st.aim && typeof st.aim.aimKey === "number") {
      aimKeySel.value = String(st.aim.aimKey);
    }

    // Trigger hitbox
    if (st.trig && typeof st.trig.hitbox === "number") {
      trigSegOpts.forEach(o => o.classList.toggle("active",
        parseInt(o.dataset.val, 10) === st.trig.hitbox));
    }
    // Trigger key
    if (st.trig && typeof st.trig.key === "number") {
      trigKeySel.value = String(st.trig.key);
    }

    // Sliders
    const sl = {
      "aim.fov":          st.aim && st.aim.fov,
      "aim.speed":        st.aim && st.aim.speed,
      "aim.sens":         st.aim && st.aim.sens,
      "aim.leadMs":       st.aim && st.aim.leadMs,
      "aim.kd":           st.aim && st.aim.kd,
      "aim.boneSmooth":   st.aim && st.aim.boneSmooth,
      "aim.pawnBlockerRadius": st.aim && st.aim.pawnBlockerRadius,
      "radar.range":      st.radar && st.radar.range,
      "nadepred.lineWidth": st.nadepred && st.nadepred.lineWidth,
      "rcs.strength":     st.rcs && st.rcs.strength,
      "rcs.fov":          st.rcs && st.rcs.fov,
      "rcs.sens":         st.rcs && st.rcs.sens,
      "trig.tolerance":   st.trig && st.trig.tolerance,
      "trig.reactionMs":  st.trig && st.trig.reactionMs,
      "trig.burstMs":     st.trig && st.trig.burstMs,
      "trig.cooldownMs":  st.trig && st.trig.cooldownMs
    };
    sliders.forEach(s => {
      const k = s.dataset.key;
      if (k in sl && typeof sl[k] === "number") {
        s.value = String(sl[k]);
        const valSpan = document.querySelector('[data-val-for="' + k + '"]');
        if (valSpan) {
          const n = parseFloat(sl[k]);
          valSpan.textContent = (s.step && parseFloat(s.step) < 1) ? n.toFixed(1) : String(Math.round(n));
        }
      }
    });

    // Detectar si matchea algun preset conocido. Comparacion con tolerancia
    // porque los floats viajan por snprintf con 1-2 decimales y pueden volver
    // con ruido de redondeo (ej. 5.5 -> 5.5 exacto pero 1.2 -> 1.2000001).
    const EPS = 0.05;
    const matches = (a, b) => Math.abs(a - b) < EPS;
    let matched = null;
    if (st.aim) {
      for (const [name, p] of Object.entries(AIM_PRESETS)) {
        if (matches(p.fov,   st.aim.fov)   &&
            matches(p.speed, st.aim.speed) &&
            matches(p.sens,  st.aim.sens)  &&
            p.hitbox === st.aim.hitbox) {
          matched = name;
          break;
        }
      }
    }
    const sel = document.getElementById("aim-preset");
    if (matched) {
      sel.value = matched;
      sel.setAttribute("data-risk", sel.options[sel.selectedIndex].dataset.risk);
      document.getElementById("preset-hint").textContent = AIM_PRESETS[matched].hint;
    } else {
      sel.value = "custom";
      sel.setAttribute("data-risk", "custom");
      document.getElementById("preset-hint").textContent = "Custom — manual tuning";
    }
  };

  // ----- Live telemetry push from host -----
  const TEAM_NAMES = { 0: "SPEC", 1: "SPEC", 2: "T", 3: "CT" };
  const setText = (id, v) => { const el = document.getElementById(id); if (el) el.textContent = v; };
  window.applyTelemetry = function(t) {
    if (!t) return;
    setText("t-fps",     (t.fps     != null) ? t.fps     : "--");
    setText("t-hz",      (t.hz      != null) ? t.hz      : "--");
    setText("t-snapage", (t.snapAgeMs != null) ? t.snapAgeMs + " ms" : "--");
    setText("t-players", (t.players != null) ? t.players : "--");
    setText("t-enemies", (t.enemies != null) ? t.enemies : "--");
    setText("t-visible", (t.visible != null) ? t.visible : "--");
    setText("t-hp",      (t.localHp != null) ? t.localHp : "--");
    setText("t-team",    (t.localTeam != null) ? (TEAM_NAMES[t.localTeam] || t.localTeam) : "--");
    setText("t-state",   (t.localAlive != null) ? (t.localAlive ? "ALIVE" : "DEAD") : "--");
  };

  // Avisar al host que el DOM esta listo para recibir el estado.
  send("ready");
</script>
</body>
</html>)HTMLDOC";

} // namespace menu_ui

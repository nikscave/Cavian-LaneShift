#!/usr/bin/env python3
"""Generate Cavian LaneShift custom Rack SVG assets (jacks, knobs, button, screws)."""
from pathlib import Path
import math

ROOT = Path(__file__).resolve().parent.parent / "res"


def write(path: Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content.strip() + "\n", encoding="utf-8")
    print("wrote", path.relative_to(ROOT.parent))


# ---------------------------------------------------------------------------
# Color-coded jack nuts (23.7 px, matching VCV's standard port footprint)
# ---------------------------------------------------------------------------
JACKS = {
    # file: (light highlight, mid color, dark edge, deep shadow)
    "gate":      ("#ffe0a6", "#ffb347", "#d27612", "#5a2d00"),
    "out1":      ("#f5ffad", "#d7f24a", "#98b62a", "#37430a"),
    "out2":      ("#c7e6ff", "#66b3ff", "#2d77c9", "#0d2c4f"),
    "clock-in":  ("#ffc2ca", "#ff6b7a", "#c4334c", "#4c0c19"),
    "clock-out": ("#c7f8ff", "#4fe4ff", "#1b93ba", "#063243"),
    "reset-in":  ("#fff9b5", "#f2e65a", "#aa9824", "#494208"),
    "reset-out": ("#c3ffd1", "#5fe07b", "#238f41", "#0a3918"),
}

for name, (hi, mid, edge, deep) in JACKS.items():
    svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="23.7px" height="23.7px" viewBox="0 0 24 24">
  <defs>
    <radialGradient id="nut" cx="34%" cy="28%" r="76%">
      <stop offset="0" stop-color="{hi}"/>
      <stop offset="0.32" stop-color="{mid}"/>
      <stop offset="0.72" stop-color="{edge}"/>
      <stop offset="1" stop-color="{deep}"/>
    </radialGradient>
    <radialGradient id="steel" cx="35%" cy="28%" r="78%">
      <stop offset="0" stop-color="#fbfcfd"/>
      <stop offset="0.30" stop-color="#b7bec5"/>
      <stop offset="0.64" stop-color="#5a636c"/>
      <stop offset="0.88" stop-color="#252b31"/>
      <stop offset="1" stop-color="#0c0f12"/>
    </radialGradient>
    <radialGradient id="hole" cx="42%" cy="38%" r="64%">
      <stop offset="0" stop-color="#040506"/>
      <stop offset="0.55" stop-color="#0a0c0f"/>
      <stop offset="1" stop-color="#1c2127"/>
    </radialGradient>
  </defs>
  <!-- shadow -->
  <circle cx="12" cy="12" r="11.4" fill="#050607" opacity="0.55"/>
  <!-- colored nut -->
  <circle cx="12" cy="12" r="10.7" fill="url(#nut)" stroke="{deep}" stroke-width="0.55"/>
  <!-- machined highlight -->
  <circle cx="12" cy="12" r="9.35" fill="none" stroke="{hi}" stroke-opacity="0.55" stroke-width="0.45"/>
  <!-- steel inner bushing -->
  <circle cx="12" cy="12" r="7.45" fill="url(#steel)" stroke="{deep}" stroke-width="0.4"/>
  <!-- socket hole -->
  <circle cx="12" cy="12" r="4.9" fill="url(#hole)" stroke="#060708" stroke-width="0.55"/>
  <!-- inner lip highlight -->
  <path d="M 7.9 11.0 A 4.6 4.6 0 0 1 15.2 8.6" fill="none" stroke="#ffffff" stroke-opacity="0.42" stroke-width="0.55" stroke-linecap="round"/>
  <circle cx="12" cy="12" r="4.9" fill="none" stroke="{hi}" stroke-opacity="0.18" stroke-width="0.35"/>
</svg>'''
    write(ROOT / "ports" / f"{name}.svg", svg)


# ---------------------------------------------------------------------------
# Custom knobs (rotating front SVG)
# ---------------------------------------------------------------------------
def knob_svg(size: int, big: bool) -> str:
    c = size / 2.0
    r = size * 0.455
    rim = size * 0.405
    cap = size * 0.30
    # pointer starts near the upper rim and points to top
    p_top = c - r * 0.86
    p_bot = c - r * 0.22
    pointer_w = size * (0.065 if big else 0.075)
    accent = "#d7f24a" if big else "#e8e4db"
    glow = "#f0ff9f" if big else "#ffffff"
    ticks = []
    # decorative tick ring around bezel
    for i in range(24):
        a = math.radians(-135 + i * (270 / 23))
        x1 = c + math.cos(a) * (r + size * 0.045)
        y1 = c + math.sin(a) * (r + size * 0.045)
        x2 = c + math.cos(a) * (r + size * 0.075)
        y2 = c + math.sin(a) * (r + size * 0.075)
        ticks.append(f'<line x1="{x1:.2f}" y1="{y1:.2f}" x2="{x2:.2f}" y2="{y2:.2f}" stroke="#6c7780" stroke-opacity="0.55" stroke-width="0.45"/>')
    tick_svg = "\n  ".join(ticks)
    return f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{size}px" height="{size}px" viewBox="0 0 {size} {size}">
  <defs>
    <radialGradient id="body" cx="34%" cy="26%" r="78%">
      <stop offset="0" stop-color="#606a73"/>
      <stop offset="0.28" stop-color="#343b42"/>
      <stop offset="0.64" stop-color="#1a1f23"/>
      <stop offset="0.92" stop-color="#0b0e10"/>
      <stop offset="1" stop-color="#050607"/>
    </radialGradient>
    <radialGradient id="bezel" cx="35%" cy="28%" r="74%">
      <stop offset="0" stop-color="#5f6972"/>
      <stop offset="0.55" stop-color="#23292e"/>
      <stop offset="1" stop-color="#090b0d"/>
    </radialGradient>
    <linearGradient id="ptr" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="{glow}"/>
      <stop offset="1" stop-color="{accent}"/>
    </linearGradient>
  </defs>
  <!-- shadow / bezel -->
  <circle cx="{c:.2f}" cy="{c + size*0.025:.2f}" r="{r + size*0.02:.2f}" fill="#030405" opacity="0.55"/>
  <circle cx="{c:.2f}" cy="{c:.2f}" r="{r:.2f}" fill="url(#bezel)" stroke="#75818b" stroke-opacity="0.55" stroke-width="0.55"/>
  <!-- knob body -->
  <circle cx="{c:.2f}" cy="{c:.2f}" r="{rim:.2f}" fill="url(#body)" stroke="#080a0c" stroke-width="0.55"/>
  <!-- brushed highlight -->
  <path d="M {c - rim*0.62:.2f} {c - rim*0.48:.2f} A {rim*0.78:.2f} {rim*0.78:.2f} 0 0 1 {c + rim*0.25:.2f} {c - rim*0.76:.2f}" fill="none" stroke="#ffffff" stroke-opacity="0.24" stroke-width="{0.7 if big else 0.6}" stroke-linecap="round"/>
  <!-- center cap -->
  <circle cx="{c:.2f}" cy="{c:.2f}" r="{cap:.2f}" fill="none" stroke="#0b0e10" stroke-width="0.6" opacity="0.7"/>
  <!-- pointer -->
  <line x1="{c:.2f}" y1="{p_bot:.2f}" x2="{c:.2f}" y2="{p_top:.2f}" stroke="url(#ptr)" stroke-width="{pointer_w:.2f}" stroke-linecap="round"/>
  <circle cx="{c:.2f}" cy="{p_top:.2f}" r="{pointer_w*0.55:.2f}" fill="{glow}"/>
  <!-- tick ring -->
  {tick_svg}
</svg>'''


write(ROOT / "knobs" / "knob-big.svg", knob_svg(32, True))
write(ROOT / "knobs" / "knob-small.svg", knob_svg(20, False))


# ---------------------------------------------------------------------------
# Custom run button (two SvgSwitch frames) + LED + screws
# ---------------------------------------------------------------------------
for state in (0, 1):
    dark = "#2a3138" if state == 0 else "#d7f24a"
    mid = "#161b1f" if state == 0 else "#9fbb2b"
    glyph = "#d7f24a" if state == 0 else "#131700"
    if state == 0:
        icon = '<path d="M 8.0 6.4 L 15.6 10.2 L 8.0 14.0 Z" fill="%s"/>' % glyph
    else:
        icon = '<rect x="7.2" y="6.8" width="7.6" height="6.8" rx="1.2" fill="%s"/>' % glyph
    svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="21px" height="21px" viewBox="0 0 20 20">
  <defs>
    <radialGradient id="btn" cx="35%" cy="28%" r="80%">
      <stop offset="0" stop-color="{dark}"/>
      <stop offset="0.5" stop-color="{mid}"/>
      <stop offset="1" stop-color="#080b0d"/>
    </radialGradient>
  </defs>
  <circle cx="10" cy="10.2" r="9.2" fill="#030405" opacity="0.55"/>
  <circle cx="10" cy="10" r="9.0" fill="url(#btn)" stroke="#6e7a85" stroke-opacity="0.7" stroke-width="0.7"/>
  <circle cx="10" cy="10" r="7.7" fill="none" stroke="#ffffff" stroke-opacity="0.14" stroke-width="0.5"/>
  {icon}
</svg>'''
    write(ROOT / "buttons" / f"run-{state}.svg", svg)

screw = '''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="15px" height="15px" viewBox="0 0 15 15">
  <defs>
    <radialGradient id="s" cx="34%" cy="28%" r="78%">
      <stop offset="0" stop-color="#a9b1b8"/>
      <stop offset="0.4" stop-color="#646d75"/>
      <stop offset="0.78" stop-color="#2d3339"/>
      <stop offset="1" stop-color="#111417"/>
    </radialGradient>
  </defs>
  <circle cx="7.5" cy="7.7" r="7.0" fill="#030405" opacity="0.5"/>
  <circle cx="7.5" cy="7.5" r="6.65" fill="url(#s)" stroke="#0e1114" stroke-width="0.6"/>
  <circle cx="7.5" cy="7.5" r="5.2" fill="none" stroke="#ffffff" stroke-opacity="0.14" stroke-width="0.5"/>
  <path d="M 4.2 9.0 L 10.8 6.0" stroke="#121518" stroke-width="1.35" stroke-linecap="round"/>
  <path d="M 4.2 8.4 L 10.8 5.4" stroke="#d5dbe0" stroke-opacity="0.35" stroke-width="0.5" stroke-linecap="round"/>
</svg>'''
write(ROOT / "screws" / "screw.svg", screw)

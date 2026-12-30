#!/usr/bin/env python3
"""Generate the Cavian LaneShift VCV panel SVG (24 HP, 121.92 x 128.5 mm).

All lettering is drawn at runtime by NanoVG overlay widgets so it renders
reliably in VCV Rack (nanosvg does not support SVG <text>).
"""
from pathlib import Path

W, H = 121.92, 128.5
OUT = Path(__file__).resolve().parent.parent / "res" / "CavianLaneShift.svg"

# Bottom patch-bay jack centres
ROW1_Y = 108.0
ROW2_Y = 121.2
ROW1_X = [11.0, 31.0, 51.0, 71.0, 91.0, 111.0]      # clk in, reset in, clk out, reset out, out 1, out 2
ROW2_X = [12.0 + 13.6 * i for i in range(8)]        # gate 1 .. gate 8

parts = [f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{W}mm" height="{H}mm" viewBox="0 0 {W} {H}">
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#11161a"/>
      <stop offset="0.5" stop-color="#0c1013"/>
      <stop offset="1" stop-color="#080a0c"/>
    </linearGradient>
    <linearGradient id="accent" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0" stop-color="#d7f24a"/>
      <stop offset="0.62" stop-color="#d7f24a"/>
      <stop offset="1" stop-color="#66b3ff"/>
    </linearGradient>
    <linearGradient id="well" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#090c0f"/>
      <stop offset="1" stop-color="#06080a"/>
    </linearGradient>
  </defs>

  <rect x="0" y="0" width="{W}" height="{H}" fill="url(#bg)"/>
  <rect x="0" y="0" width="{W}" height="1.1" fill="url(#accent)" opacity="0.92"/>
  <rect x="2.8" y="2.8" width="{W-5.6}" height="{H-5.6}" rx="1.3" fill="none" stroke="#1f262c" stroke-width="0.25"/>

  <!-- header divider -->
  <line x1="4" y1="19.8" x2="118" y2="19.8" stroke="#232b31" stroke-width="0.3"/>

  <!-- sequencer block -->
  <rect x="3.8" y="22.2" width="79.6" height="74.5" rx="2.0" fill="url(#well)" stroke="#20272d" stroke-width="0.35"/>
  <rect x="3.8" y="89.4" width="79.6" height="7.3" rx="1.4" fill="#070a0c" stroke="#1b2228" stroke-width="0.3"/>
  <rect x="4.6" y="23.4" width="12.8" height="65.0" rx="1.2" fill="#0a0e11" stroke="#1b2329" stroke-width="0.25"/>
  <rect x="17.7" y="23.4" width="65.0" height="65.0" rx="1.2" fill="#070a0c" stroke="#1b2329" stroke-width="0.25"/>

  <!-- lane editor block -->
  <rect x="85.4" y="22.2" width="33.1" height="74.5" rx="2.0" fill="url(#well)" stroke="#20272d" stroke-width="0.35"/>
  <rect x="86.2" y="87.2" width="31.5" height="8.7" rx="1.4" fill="#070a0c" stroke="#1b2328" stroke-width="0.3"/>

  <!-- note strip bed -->
  <rect x="86.2" y="43.2" width="31.5" height="22.0" rx="1.2" fill="#070a0c" stroke="#1b2329" stroke-width="0.25"/>

  <!-- top accent strips -->
  <rect x="4.0" y="70.5" width="0.8" height="14.5" rx="0.4" fill="#d7f24a" opacity="0.65"/>
  <rect x="4.0" y="23.5" width="0.8" height="44.5" rx="0.4" fill="#d7f24a" opacity="0.25"/>

  <!-- faint 8x8 cell guides -->
''']
for i in range(1, 8):
    x = 17.7 + i * 8.0
    y = 23.4 + i * 8.0
    parts.append(f'  <line x1="{x:.2f}" y1="23.4" x2="{x:.2f}" y2="88.4" stroke="#11171c" stroke-width="0.18"/>')
    parts.append(f'  <line x1="17.7" y1="{y:.2f}" x2="82.7" y2="{y:.2f}" stroke="#11171c" stroke-width="0.18"/>')

# subtle LaneShift braid in the corridor between sequencer and lane editor
braid_a = []
braid_b = []
y0, y1 = 24.0, 92.0
steps = 80
for i in range(steps + 1):
    t = i / steps
    y = y0 + (y1 - y0) * t
    off = 0.55 * __import__('math').sin(t * 2 * __import__('math').pi * 4.0)
    braid_a.append((84.4 + off, y))
    braid_b.append((84.4 - off, y))
for pts in (braid_a, braid_b):
    d = "M " + " L ".join(f"{x:.3f} {y:.3f}" for x, y in pts)
    parts.append(f'  <path d="{d}" fill="none" stroke="#d7f24a" stroke-opacity="0.24" stroke-width="0.22" stroke-linecap="round"/>')
for i, y in enumerate((28.0, 44.0, 60.0, 76.0, 92.0)):
    parts.append(f'  <circle cx="84.4" cy="{y}" r="0.42" fill="#0b0e11" stroke="#d7f24a" stroke-opacity="0.55" stroke-width="0.18"/>')

parts.append(f"""
  <!-- patch-bay section divider -->
  <line x1="4" y1="97.6" x2="118" y2="97.6" stroke="#232b31" stroke-width="0.3"/>

  <!-- input section accent (dim lime), gate section (amber), audio section (blue) -->
  <rect x="4.5" y="99.0" width="45.5" height="0.65" rx="0.32" fill="#d7f24a" opacity="0.55"/>
  <rect x="53.0" y="99.0" width="64.0" height="0.65" rx="0.32" fill="#ffae3d" opacity="0.75"/>
  <rect x="85.0" y="99.0" width="33.0" height="0.65" rx="0.32" fill="#66b3ff" opacity="0.85"/>
""")

for x in ROW1_X:
    parts.append(f'  <circle cx="{x}" cy="{ROW1_Y}" r="4.85" fill="none" stroke="#1a2126" stroke-width="0.3"/>')
for x in ROW2_X:
    parts.append(f'  <circle cx="{x}" cy="{ROW2_Y}" r="4.85" fill="none" stroke="#1a2126" stroke-width="0.3"/>')

parts.append('</svg>\n')
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text("\n".join(parts), encoding="utf-8")
print(f"wrote {OUT} ({OUT.stat().st_size} bytes)")

#!/usr/bin/env python3
"""Generate the Cavian LaneShift VCV panel SVG (34 HP, 172.72 x 128.5 mm)."""
from pathlib import Path
import html

W, H = 172.72, 128.5
OUT = Path(__file__).resolve().parent.parent / "res" / "CavianLaneShift.svg"

labels = [
    ("RESET IN", 11.0), ("CLK IN", 22.5), ("CLK OUT", 34.0), ("RESET OUT", 45.5),
    ("GATE 1", 57.0), ("GATE 2", 68.5), ("GATE 3", 80.0), ("GATE 4", 91.5),
    ("GATE 5", 103.0), ("GATE 6", 114.5), ("GATE 7", 126.0), ("GATE 8", 137.5),
    ("AUDIO L", 149.0), ("AUDIO R", 160.5),
]

def text(x, y, s, size=2.4, fill="#9aa3aa", anchor="middle", weight="600", spacing="0.06em"):
    return (f'<text x="{x}" y="{y}" font-family="DejaVu Sans, Barlow, sans-serif" '
            f'font-size="{size}" font-weight="{weight}" letter-spacing="{spacing}" '
            f'fill="{fill}" text-anchor="{anchor}">{html.escape(s)}</text>')

parts = [f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="{W}mm" height="{H}mm" viewBox="0 0 {W} {H}">
  <defs>
    <linearGradient id="bg" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#11161a"/>
      <stop offset="1" stop-color="#080a0c"/>
    </linearGradient>
    <linearGradient id="accent" x1="0" y1="0" x2="1" y2="0">
      <stop offset="0" stop-color="#d7f24a"/>
      <stop offset="1" stop-color="#66b3ff"/>
    </linearGradient>
  </defs>
  <rect x="0" y="0" width="{W}" height="{H}" fill="url(#bg)"/>
  <rect x="0" y="0" width="{W}" height="1.1" fill="url(#accent)" opacity="0.9"/>
  <rect x="3" y="3" width="{W-6}" height="{H-6}" rx="1.2" fill="none" stroke="#1f262c" stroke-width="0.25"/>
''']

# header
parts.append(text(8, 11.2, "CAVIAN", size=5.6, fill="#ece9e1", anchor="start", weight="700", spacing="0.08em"))
parts.append(text(39.5, 11.2, "LANESHIFT", size=5.6, fill="#d7f24a", anchor="start", weight="700", spacing="0.08em"))
parts.append(text(165, 8.7, "YOURMODULESMAYVARY", size=2.35, fill="#9aa3aa", anchor="end", spacing="0.12em"))
parts.append(text(165, 12.2, "@yourmodulesmayvary", size=2.1, fill="#6b757c", anchor="end", spacing="0.06em"))

# grid well
parts.append('<rect x="5.4" y="19.4" width="83.2" height="79.2" rx="2.2" fill="#07090b" stroke="#232a30" stroke-width="0.35"/>')
parts.append('<rect x="5.9" y="19.9" width="82.2" height="78.2" rx="1.8" fill="none" stroke="#141a1f" stroke-width="0.25"/>')

# control labels
for x, lab in [(104, "BPM"), (130, "RUN / STOP")]:
    parts.append(text(x, 23.0, lab, size=2.4))
parts.append(text(103, 49.0, "GROUP", size=2.35))
parts.append(text(126, 49.0, "PRESET", size=2.35))
parts.append(text(149, 49.0, "CHANNEL", size=2.35))

parts.append('<text x="104" y="23.0" font-family="DejaVu Sans, sans-serif" font-size="2.1" fill="#6b757c" text-anchor="middle"></text>')
# display well
parts.append('<rect x="92.7" y="70.2" width="74.1" height="25.6" rx="2.2" fill="#07090b" stroke="#232a30" stroke-width="0.35"/>')

# port grouping accent lines
parts.append('<rect x="51.0" y="99.4" width="92.0" height="0.7" rx="0.35" fill="#ffae3d" opacity="0.75"/>')
parts.append('<rect x="142.5" y="99.4" width="23.5" height="0.7" rx="0.35" fill="#66b3ff" opacity="0.85"/>')
parts.append('<rect x="5.5" y="99.4" width="45.0" height="0.7" rx="0.35" fill="#d7f24a" opacity="0.55"/>')

# bottom jack labels + subtle jack rings
for name, x in labels:
    color = "#9aa3aa"
    if name.startswith("GATE"):
        color = "#ffae3d"
    elif name.startswith("AUDIO"):
        color = "#66b3ff"
    parts.append(text(x, 103.6, name, size=1.72, fill=color, spacing="0.02em"))
    parts.append(f'<circle cx="{x}" cy="114" r="4.7" fill="none" stroke="#1a2025" stroke-width="0.3"/>')

# footer brand line
parts.append(text(8, 125.2, "8 LANES  ·  8 STEPS  ·  8 BANKS  ·  STANDALONE + ESP32", size=1.8, fill="#5f6972", anchor="start", spacing="0.08em"))
parts.append(text(165, 125.2, "GPL-3.0  ·  VCV RACK", size=1.8, fill="#5f6972", anchor="end", spacing="0.08em"))
parts.append('</svg>\n')

OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text("\n".join(parts), encoding="utf-8")
print(f"wrote {OUT} ({OUT.stat().st_size} bytes)")

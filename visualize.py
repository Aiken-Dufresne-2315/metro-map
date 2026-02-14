import json
from pathlib import Path
import matplotlib.pyplot as plt
import numpy as np
import sys
from collections import defaultdict

# Paths
ROOT = Path(__file__).resolve().parent

# Allow command line argument for input file
if len(sys.argv) > 1:
    INPUT_JSON = Path(sys.argv[1])
    OUTPUT_SVG = INPUT_JSON.with_suffix(".svg")
else:
    INPUT_JSON = ROOT / "input" / "bvg.input.json"
    OUTPUT_SVG = ROOT / "map.svg"

# Visual params
SMALL_RADIUS = 4      # points for deg 1-2 (solid)
BIG_RADIUS_BASE = 6   # base size for hollow nodes deg>=3
BIG_RADIUS_STEP = 1   # size growth per extra degree
EDGE_WIDTH = 1.5
OFFSET_DISTANCE = 0.006  # Distance between parallel lines for shared segments

# Load data
with INPUT_JSON.open("r", encoding="utf-8") as f:
    data = json.load(f)

nodes = data.get("nodes", [])
edges = data.get("edges", [])
lines = data.get("lines", [])
sections = data.get("sections", [])

# Build line color map
line_color = {line.get("id", ""): line.get("color", "#888888") for line in lines}

# Build node info
coords = {}
deg = {}
for node in nodes:
    nid = node["id"]
    meta = node.get("metadata", {})
    coords[nid] = (meta.get("x", 0.0), meta.get("y", 0.0))
    deg[nid] = 0

# Build edges and degree
edge_draw_list = []
for e in edges:
    s = e.get("source")
    t = e.get("target")
    if s not in coords or t not in coords:
        continue
    deg[s] = deg.get(s, 0) + 1
    deg[t] = deg.get(t, 0) + 1
    
    # Get all lines for this edge
    meta = e.get("metadata", {})
    lines_meta = meta.get("lines", [])
    if not isinstance(lines_meta, list):
        lines_meta = []
    
    edge_draw_list.append((s, t, lines_meta))

fig, ax = plt.subplots(figsize=(12, 10))

# Draw edges with offset for shared segments (multiple lines on same edge)
for s, t, edge_lines in edge_draw_list:
    x1, y1 = coords[s]
    x2, y2 = coords[t]
    
    num_lines = len(edge_lines)
    if num_lines == 0:
        # No line info, draw single gray line
        ax.plot([x1, x2], [y1, y2], color="#888888", linewidth=EDGE_WIDTH, solid_capstyle="round")
        continue
    
    # Calculate perpendicular direction for offset
    dx = x2 - x1
    dy = y2 - y1
    length = np.sqrt(dx*dx + dy*dy)
    
    if length > 0:
        # Perpendicular unit vector
        perp_x = -dy / length
        perp_y = dx / length
        
        # Draw each line with offset
        for i, line_id in enumerate(edge_lines):
            # Calculate offset: center the group of lines
            offset = (i - (num_lines - 1) / 2) * OFFSET_DISTANCE
            
            x_start = x1 + offset * perp_x
            y_start = y1 + offset * perp_y
            x_end = x2 + offset * perp_x
            y_end = y2 + offset * perp_y
            
            color = line_color.get(str(line_id), "#888888")
            ax.plot([x_start, x_end], [y_start, y_end], color=color, linewidth=EDGE_WIDTH, solid_capstyle="round")
    else:
        # Zero-length edge, just draw a point
        for line_id in edge_lines:
            color = line_color.get(str(line_id), "#888888")
            ax.scatter([x1], [y1], s=EDGE_WIDTH**2, color=color)

# Draw nodes
for nid, (x, y) in coords.items():
    d = deg.get(nid, 0)
    color = "#888888"  # Default color
    for edge in edge_draw_list:
        if nid in edge[:2]:
            for line_id in edge[2]:
                color = line_color.get(str(line_id), "#888888")
                break
        if color != "#888888":
            break

    if d <= 2:
        ax.scatter([x], [y], s=SMALL_RADIUS**2, color=color, edgecolors="none", zorder=5)
    else:
        size = (BIG_RADIUS_BASE + (d - 3) * BIG_RADIUS_STEP) ** 2
        ax.scatter([x], [y], s=size, facecolors="#f8f8f8", edgecolors="black", linewidths=1.2, zorder=6)

ax.set_aspect("equal")
ax.axis("off")
plt.tight_layout()
plt.savefig(OUTPUT_SVG, format="svg", bbox_inches="tight")
print(f"Saved: {OUTPUT_SVG}")


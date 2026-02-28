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
SMALL_RADIUS = 8            # points for deg 1-2 (solid)
BIG_RADIUS_BASE = 14        # base size for hollow nodes deg>=3
BIG_RADIUS_STEP = 2         # size growth per extra degree
EDGE_WIDTH = 5
OFFSET_DISTANCE = 5  # Distance between parallel lines for shared segments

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
    
    # Get polyline points (if available), otherwise fall back to endpoints
    polyline = e.get("polyline", None)
    if polyline and len(polyline) >= 2:
        poly_pts = [(p["x"], p["y"]) for p in polyline]
    else:
        poly_pts = [coords[s], coords[t]]
    
    edge_draw_list.append((s, t, lines_meta, poly_pts))

fig, ax = plt.subplots(figsize=(12, 10))

# Draw edges with offset for shared segments (multiple lines on same edge)
for s, t, edge_lines, poly_pts in edge_draw_list:
    num_lines = len(edge_lines)
    
    if num_lines == 0:
        xs = [p[0] for p in poly_pts]
        ys = [p[1] for p in poly_pts]
        ax.plot(xs, ys, color="#888888", linewidth=EDGE_WIDTH, solid_capstyle="round")
        continue
    
    # For each sub-line, draw polyline segments with per-segment perpendicular offset
    for i, line_id in enumerate(edge_lines):
        offset = (i - (num_lines - 1) / 2) * OFFSET_DISTANCE
        color = line_color.get(str(line_id), "#888888")
        
        ox, oy = [], []
        for k in range(len(poly_pts)):
            px, py = poly_pts[k]
            if k + 1 < len(poly_pts):
                dx = poly_pts[k + 1][0] - px
                dy = poly_pts[k + 1][1] - py
            elif k > 0:
                dx = px - poly_pts[k - 1][0]
                dy = py - poly_pts[k - 1][1]
            else:
                dx, dy = 1.0, 0.0
            seg_len = np.sqrt(dx * dx + dy * dy)
            if seg_len > 1e-12:
                perp_x = -dy / seg_len
                perp_y = dx / seg_len
            else:
                perp_x, perp_y = 0.0, 0.0
            ox.append(px + offset * perp_x)
            oy.append(py + offset * perp_y)
        
        ax.plot(ox, oy, color=color, linewidth=EDGE_WIDTH, solid_capstyle="round")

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
ax.set_xlabel("X", fontsize=10)
ax.set_ylabel("Y", fontsize=10)
ax.tick_params(axis="both", labelsize=8)
ax.spines["top"].set_visible(False)
ax.spines["right"].set_visible(False)
plt.tight_layout()
plt.savefig(OUTPUT_SVG, format="svg", bbox_inches="tight")
print(f"Saved: {OUTPUT_SVG}")


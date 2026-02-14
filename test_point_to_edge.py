#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""Test point-to-edge distance constraint by checking distances in output."""

import json
import math

def point_to_line_segment_distance(px, py, x1, y1, x2, y2):
    """Calculate the minimum distance from point (px, py) to line segment (x1,y1)-(x2,y2)."""
    # Vector from (x1,y1) to (x2,y2)
    dx = x2 - x1
    dy = y2 - y1
    
    # If segment is a point
    if dx == 0 and dy == 0:
        return math.sqrt((px - x1)**2 + (py - y1)**2)
    
    # Parameter t for projection of point onto line
    # t=0 at (x1,y1), t=1 at (x2,y2)
    t = ((px - x1) * dx + (py - y1) * dy) / (dx * dx + dy * dy)
    
    # Clamp t to [0, 1] to stay within segment
    t = max(0, min(1, t))
    
    # Closest point on segment
    closest_x = x1 + t * dx
    closest_y = y1 + t * dy
    
    # Distance from point to closest point
    return math.sqrt((px - closest_x)**2 + (py - closest_y)**2)

def check_point_to_edge_distances(json_path, threshold=0.015):
    """Check if any nodes are too close to edges of non-shared lines."""
    
    with open(json_path, 'r', encoding='utf-8') as f:
        data = json.load(f)
    
    # Build node coordinate map
    node_coords = {}
    for node in data['nodes']:
        node_coords[node['id']] = (node['metadata']['x'], node['metadata']['y'])
    
    # Build node-to-lines mapping
    node_lines = {}
    for edge in data['edges']:
        source = edge['source']
        target = edge['target']
        lines = edge['metadata']['lines']
        for line in lines:
            node_lines.setdefault(source, set()).add(line)
            node_lines.setdefault(target, set()).add(line)
    
    # Build section-to-line mapping
    section_lines = {}
    for section in data['sections']:
        # Extract line ID from section ID (format: "U8_sec_0")
        section_id = section['id']
        if '_sec_' in section_id:
            line_id = section_id.split('_sec_')[0]
            section_lines[section_id] = line_id
        else:
            section_lines[section_id] = section.get('lineID', '')
    
    # Get line colors
    line_colors = {line['id']: line['color'] for line in data['lines']}
    
    print("=" * 80)
    print(f"检查点到边的距离 (阈值 = {threshold})")
    print("=" * 80)
    
    violations = []
    
    # Check each node against each section
    for node in data['nodes']:
        node_id = node['id']
        node_x, node_y = node_coords[node_id]
        node_line_set = node_lines.get(node_id, set())
        
        for section in data['sections']:
            source_id = section['sourceID']
            target_id = section['targetID']
            section_id = section['id']
            # Extract line ID from section ID
            if '_sec_' in section_id:
                section_line = section_id.split('_sec_')[0]
            else:
                section_line = section.get('lineID', '')
            
            # Skip if node is an endpoint of this section
            if node_id == source_id or node_id == target_id:
                continue
            
            # Skip if node shares a line with this section
            if section_line and section_line in node_line_set:
                continue
            
            # Get section endpoints
            if source_id not in node_coords or target_id not in node_coords:
                continue
            
            sx, sy = node_coords[source_id]
            tx, ty = node_coords[target_id]
            
            # Calculate distance
            dist = point_to_line_segment_distance(node_x, node_y, sx, sy, tx, ty)
            
            if dist < threshold:
                violations.append({
                    'node_id': node_id,
                    'node_label': node.get('label', ''),
                    'node_lines': sorted(node_line_set),
                    'section_id': section['id'],
                    'section_line': section_line,
                    'section_endpoints': (source_id, target_id),
                    'distance': dist
                })
    
    if not violations:
        print(f"\n✓ 所有点到边的距离都 >= {threshold}")
    else:
        print(f"\n⚠️  发现 {len(violations)} 个违反约束的情况：\n")
        
        # Sort by distance
        violations.sort(key=lambda v: v['distance'])
        
        for i, v in enumerate(violations[:20], 1):  # Show top 20
            print(f"{i}. 节点: {v['node_label']} (ID: {v['node_id']})")
            node_lines_str = ', '.join([f"{l}({line_colors.get(l, '?')})" 
                                       for l in v['node_lines']]) if v['node_lines'] else '无线路'
            print(f"   线路: {node_lines_str}")
            print(f"   过近的section: {v['section_id']}")
            section_line_str = f"{v['section_line']}({line_colors.get(v['section_line'], '?')})" if v['section_line'] else '未知'
            print(f"   Section线路: {section_line_str}")
            print(f"   距离: {v['distance']:.8f}")
            print()
        
        if len(violations) > 20:
            print(f"... 还有 {len(violations) - 20} 个违反约束的情况\n")
    
    print("=" * 80)
    print(f"总结: {len(violations)} 个点到边距离 < {threshold}")
    print("=" * 80)

if __name__ == '__main__':
    check_point_to_edge_distances('output/octilinear_optimized.json', threshold=0.015)

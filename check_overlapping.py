#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""Check for overlapping nodes in the optimized output."""

import json
from collections import defaultdict

def check_overlapping_nodes(json_path):
    """Check for nodes with identical coordinates."""
    
    with open(json_path, 'r', encoding='utf-8') as f:
        data = json.load(f)
    
    # Build coordinate map: (x, y) -> list of node info
    coord_map = defaultdict(list)
    
    for node in data['nodes']:
        x = node['metadata']['x']
        y = node['metadata']['y']
        coord = (round(x, 6), round(y, 6))  # Round to avoid floating point issues
        coord_map[coord].append({
            'id': node['id'],
            'label': node['label']
        })
    
    # Find lines associated with each node
    node_lines = defaultdict(set)
    for edge in data['edges']:
        source = edge['source']
        target = edge['target']
        lines = edge['metadata']['lines']
        for line in lines:
            node_lines[source].add(line)
            node_lines[target].add(line)
    
    # Get line colors
    line_colors = {}
    for line in data['lines']:
        line_colors[line['id']] = line['color']
    
    # Find overlapping nodes
    print("=" * 80)
    print("检查站点重合情况")
    print("=" * 80)
    
    overlapping = []
    for coord, nodes in coord_map.items():
        if len(nodes) > 1:
            overlapping.append((coord, nodes))
    
    if not overlapping:
        print("\n✓ 没有发现重合站点！")
        return
    
    print(f"\n发现 {len(overlapping)} 个位置有重合站点：\n")
    
    # Check specifically for red (U2) and dark blue (U8) lines
    red_blue_overlap = []
    
    for coord, nodes in overlapping:
        print(f"坐标 ({coord[0]:.6f}, {coord[1]:.6f}) 有 {len(nodes)} 个站点重合：")
        
        lines_at_location = set()
        for node in nodes:
            node_id = node['id']
            lines = node_lines.get(node_id, set())
            lines_at_location.update(lines)
            
            lines_str = ', '.join(sorted(lines)) if lines else '无线路'
            colors_str = ', '.join([f"{line}({line_colors.get(line, '?')})" 
                                   for line in sorted(lines)]) if lines else ''
            
            print(f"  - {node['label']} (ID: {node_id})")
            print(f"    线路: {colors_str}")
        
        # Check if both U2 (red) and U8 (dark blue) are at this location
        if 'U2' in lines_at_location and 'U8' in lines_at_location:
            red_blue_overlap.append((coord, nodes, lines_at_location))
            print("    ⚠️  红色线路(U2)和深蓝色线路(U8)重合！")
        
        print()
    
    # Summary for red and blue lines
    print("=" * 80)
    print("红色线路(U2)与深蓝色线路(U8)重合检查")
    print("=" * 80)
    
    if red_blue_overlap:
        print(f"\n⚠️  发现 {len(red_blue_overlap)} 个位置红色和深蓝色线路重合：\n")
        for coord, nodes, lines in red_blue_overlap:
            print(f"位置 ({coord[0]:.6f}, {coord[1]:.6f}):")
            for node in nodes:
                print(f"  - {node['label']} (ID: {node_id})")
    else:
        print("\n✓ 红色线路(U2)和深蓝色线路(U8)没有重合！")
    
    print("\n" + "=" * 80)

if __name__ == '__main__':
    check_overlapping_nodes('output/octilinear_optimized.json')

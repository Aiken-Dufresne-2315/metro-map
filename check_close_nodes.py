#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""Check for overlapping or very close nodes in the optimized output."""

import json
import math
from collections import defaultdict

def distance(p1, p2):
    """Calculate Euclidean distance between two points."""
    return math.sqrt((p1[0] - p2[0])**2 + (p1[1] - p2[1])**2)

def chebyshev_distance(p1, p2):
    """Calculate Chebyshev distance (L-infinity norm)."""
    return max(abs(p1[0] - p2[0]), abs(p1[1] - p2[1]))

def check_close_nodes(json_path, threshold=0.001):
    """Check for nodes that are very close to each other."""
    
    with open(json_path, 'r', encoding='utf-8') as f:
        data = json.load(f)
    
    # Build node info map
    nodes_info = []
    for node in data['nodes']:
        x = node['metadata']['x']
        y = node['metadata']['y']
        nodes_info.append({
            'id': node['id'],
            'label': node['label'],
            'x': x,
            'y': y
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
    
    print("=" * 80)
    print(f"检查站点距离 (阈值 = {threshold})")
    print("=" * 80)
    
    # Check pairwise distances
    close_pairs = []
    exact_overlaps = []
    red_blue_issues = []
    
    for i in range(len(nodes_info)):
        for j in range(i + 1, len(nodes_info)):
            node1 = nodes_info[i]
            node2 = nodes_info[j]
            
            p1 = (node1['x'], node1['y'])
            p2 = (node2['x'], node2['y'])
            
            euclidean_dist = distance(p1, p2)
            chebyshev_dist = chebyshev_distance(p1, p2)
            
            if euclidean_dist < threshold:
                lines1 = node_lines.get(node1['id'], set())
                lines2 = node_lines.get(node2['id'], set())
                
                pair_info = {
                    'node1': node1,
                    'node2': node2,
                    'euclidean': euclidean_dist,
                    'chebyshev': chebyshev_dist,
                    'lines1': lines1,
                    'lines2': lines2
                }
                
                if euclidean_dist < 1e-8:
                    exact_overlaps.append(pair_info)
                else:
                    close_pairs.append(pair_info)
                
                # Check for red (U2) and blue (U8) overlap
                all_lines = lines1.union(lines2)
                if 'U2' in all_lines and 'U8' in all_lines:
                    red_blue_issues.append(pair_info)
    
    # Report exact overlaps
    if exact_overlaps:
        print(f"\n⚠️  发现 {len(exact_overlaps)} 对完全重合的站点：\n")
        for pair in exact_overlaps:
            print(f"站点1: {pair['node1']['label']} (ID: {pair['node1']['id']})")
            print(f"  位置: ({pair['node1']['x']:.8f}, {pair['node1']['y']:.8f})")
            print(f"  线路: {', '.join(sorted(pair['lines1']))}")
            
            print(f"站点2: {pair['node2']['label']} (ID: {pair['node2']['id']})")
            print(f"  位置: ({pair['node2']['x']:.8f}, {pair['node2']['y']:.8f})")
            print(f"  线路: {', '.join(sorted(pair['lines2']))}")
            print(f"  欧几里得距离: {pair['euclidean']:.10f}")
            print(f"  切比雪夫距离: {pair['chebyshev']:.10f}")
            print()
    else:
        print("\n✓ 没有完全重合的站点")
    
    # Report close pairs
    if close_pairs:
        print(f"\n⚠️  发现 {len(close_pairs)} 对非常接近的站点（距离 < {threshold}）：\n")
        for pair in sorted(close_pairs, key=lambda p: p['euclidean']):
            print(f"站点1: {pair['node1']['label']} (ID: {pair['node1']['id']})")
            print(f"  位置: ({pair['node1']['x']:.8f}, {pair['node1']['y']:.8f})")
            print(f"  线路: {', '.join(sorted(pair['lines1']))}")
            
            print(f"站点2: {pair['node2']['label']} (ID: {pair['node2']['id']})")
            print(f"  位置: ({pair['node2']['x']:.8f}, {pair['node2']['y']:.8f})")
            print(f"  线路: {', '.join(sorted(pair['lines2']))}")
            print(f"  欧几里得距离: {pair['euclidean']:.10f}")
            print(f"  切比雪夫距离: {pair['chebyshev']:.10f}")
            print()
    else:
        print(f"\n✓ 没有非常接近的站点（距离 < {threshold}）")
    
    # Report red/blue issues
    print("\n" + "=" * 80)
    print("红色线路(U2)与深蓝色线路(U8)距离检查")
    print("=" * 80)
    
    if red_blue_issues:
        print(f"\n⚠️  发现 {len(red_blue_issues)} 对涉及红色和深蓝色线路的接近站点：\n")
        for pair in red_blue_issues:
            print(f"站点1: {pair['node1']['label']} (ID: {pair['node1']['id']})")
            print(f"  位置: ({pair['node1']['x']:.8f}, {pair['node1']['y']:.8f})")
            lines1_str = ', '.join([f"{line}({line_colors.get(line, '?')})" 
                                   for line in sorted(pair['lines1'])])
            print(f"  线路: {lines1_str}")
            
            print(f"站点2: {pair['node2']['label']} (ID: {pair['node2']['id']})")
            print(f"  位置: ({pair['node2']['x']:.8f}, {pair['node2']['y']:.8f})")
            lines2_str = ', '.join([f"{line}({line_colors.get(line, '?')})" 
                                   for line in sorted(pair['lines2'])])
            print(f"  线路: {lines2_str}")
            print(f"  欧几里得距离: {pair['euclidean']:.10f}")
            print(f"  切比雪夫距离: {pair['chebyshev']:.10f}")
            print()
    else:
        print("\n✓ 红色线路(U2)和深蓝色线路(U8)相关站点没有过近问题")
    
    print("=" * 80)
    print(f"\n总结:")
    print(f"  - 完全重合: {len(exact_overlaps)} 对")
    print(f"  - 非常接近(< {threshold}): {len(close_pairs)} 对")
    print(f"  - 红蓝线路过近: {len(red_blue_issues)} 对")
    print("=" * 80)

if __name__ == '__main__':
    check_close_nodes('output/octilinear_optimized.json', threshold=0.01)

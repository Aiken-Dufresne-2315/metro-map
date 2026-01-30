import json

# Load both files
with open('input/bvg.input.json', 'r', encoding='utf-8') as f:
    old = json.load(f)
with open('output/optimized.json', 'r', encoding='utf-8') as f:
    new = json.load(f)

print('=== Node Count ===')
print(f'Original: {len(old.get("nodes", []))} nodes')
print(f'Optimized: {len(new.get("nodes", []))} nodes')

print('\n=== Edge Count ===')
print(f'Original: {len(old.get("edges", []))} edges')
print(f'Optimized: {len(new.get("edges", []))} edges')

print('\n=== Line Count ===')
print(f'Original: {len(old.get("lines", []))} lines')
print(f'Optimized: {len(new.get("lines", []))} lines')

# Check node IDs
old_node_ids = set(n['id'] for n in old.get('nodes', []))
new_node_ids = set(n['id'] for n in new.get('nodes', []))
missing_nodes = old_node_ids - new_node_ids
extra_nodes = new_node_ids - old_node_ids
print('\n=== Node ID Comparison ===')
if missing_nodes:
    print(f'Missing nodes: {missing_nodes}')
if extra_nodes:
    print(f'Extra nodes: {extra_nodes}')
if not missing_nodes and not extra_nodes:
    print('Node IDs match perfectly [OK]')

# Check edges (source-target pairs)
def edge_key(e):
    s, t = e['source'], e['target']
    return tuple(sorted([s, t]))

old_edges = {}
for e in old.get('edges', []):
    key = edge_key(e)
    lines = e.get('metadata', {}).get('lines', [])
    old_edges[key] = set(lines)

new_edges = {}
for e in new.get('edges', []):
    key = edge_key(e)
    lines = e.get('metadata', {}).get('lines', [])
    new_edges[key] = set(lines)

print('\n=== Edge Topology Comparison ===')
missing_edges = set(old_edges.keys()) - set(new_edges.keys())
extra_edges = set(new_edges.keys()) - set(old_edges.keys())
if missing_edges:
    print(f'Missing edges: {len(missing_edges)}')
    for e in list(missing_edges)[:5]:
        print(f'  {e}')
if extra_edges:
    print(f'Extra edges: {len(extra_edges)}')
    for e in list(extra_edges)[:5]:
        print(f'  {e}')
if not missing_edges and not extra_edges:
    print('Edge connections match perfectly [OK]')

# Check line assignments on edges
print('\n=== Line Assignment Comparison ===')
line_diff = 0
for key in old_edges:
    if key in new_edges:
        if old_edges[key] != new_edges[key]:
            line_diff += 1
            if line_diff <= 3:
                print(f'  Edge {key}: old={old_edges[key]}, new={new_edges[key]}')
if line_diff == 0:
    print('All edge line assignments match [OK]')
else:
    print(f'Total {line_diff} edges have different line assignments')

print('\n=== Summary ===')
if not missing_nodes and not extra_nodes and not missing_edges and not extra_edges and line_diff == 0:
    print('[OK] Topology is identical, only coordinates changed')
else:
    print('[WARNING] Topology has differences')
